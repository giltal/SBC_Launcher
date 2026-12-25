/* THRD v2: threads, locks, queues, and which core a thread runs on */
#include "run.h"
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#ifdef __aarch64__
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif
#include <sys/resource.h>
#include <sys/syscall.h>

_Static_assert(sizeof(papp_cpu_info_t) == 144, "papp_cpu_info_t");

/* -- cores, fastest first -- */
static papp_cpu_info_t s_cpu; static int s_kcpu[PAPP_MAX_CPUS];
static pthread_t s_main;

static long rd(const char *root, int c, const char *f)
{
	char p[256]; long v = -1; snprintf(p, sizeof p, "%s/cpu%d/%s", root, c, f);
	FILE *h = fopen(p, "r"); if (h) { if (fscanf(h, "%li", &v) != 1) v = -1; fclose(h); }
	return v;
}
int cpu_scan(const char *root, papp_cpu_info_t *o, int k[PAPP_MAX_CPUS])
{
	long max = 1, raw[PAPP_MAX_CPUS]; memset(o, 0, sizeof *o);
	for (int c = 0; c < 64 && o->count < PAPP_MAX_CPUS; c++) {
		long khz = rd(root, c, "cpufreq/cpuinfo_max_freq"), cap = rd(root, c, "cpu_capacity"), midr = rd(root, c, "regs/identification/midr_el1"), cl = rd(root, c, "topology/cluster_id"), core = rd(root, c, "topology/core_id");
		if (khz < 0 && cap < 0 && core < 0) continue;
		if (cl < 0) cl = rd(root, c, "topology/physical_package_id");
		papp_cpu_t t = { .part = midr < 0 ? 0 : midr >> 4 & 0xfff, .max_mhz = khz < 0 ? 0 : khz / 1000, .cluster = cl < 0 ? 0 : cl };
		if (cap <= 0) {          /* a vendor kernel without cpu_capacity: core type times clock */
			int w = t.part == 0xd0b ? 4 : t.part == 0xd05 || t.part == 0xd03 ? 2 : 3;
			cap = w * (long)(t.max_mhz ? t.max_mhz : 1000);
		}
		if (cap > max) max = cap;
		int i = o->count++;
		for (; i && raw[i - 1] < cap; i--) { raw[i] = raw[i - 1]; o->cpu[i] = o->cpu[i - 1]; k[i] = k[i - 1]; }
		raw[i] = cap; o->cpu[i] = t; k[i] = c;
	}
	for (int i = 0; i < o->count; i++) {
		o->cpu[i].capacity = raw[i] * 1024 / max;
		o->cpu[i].kind = o->cpu[i].capacity >= 870 ? PAPP_CPU_PERFORMANCE : PAPP_CPU_EFFICIENCY;
		*(o->cpu[i].kind ? &o->efficiency_mask : &o->performance_mask) |= 1u << i;
	}
#ifdef __aarch64__
	unsigned long h = getauxval(AT_HWCAP);                     /* the kernel lists only what every core has */
	o->features = (h & HWCAP_ASIMD ? PAPP_CPU_NEON : 0) | (h & HWCAP_ATOMICS ? PAPP_CPU_LSE : 0) | (h & HWCAP_ASIMDHP ? PAPP_CPU_FP16 : 0) | (h & HWCAP_ASIMDDP ? PAPP_CPU_DOTPROD : 0);
#endif
	return o->count ? 0 : -1;
}
static uint32_t all_mask(void) { return s_cpu.count >= 32 ? ~0u : (1u << s_cpu.count) - 1; }
static uint32_t mask_for(int core)
{
	if (core >= 0 && core < s_cpu.count) return 1u << core;
	if (core == PAPP_CORE_PERFORMANCE) return s_cpu.performance_mask;
	if (core == PAPP_CORE_EFFICIENCY && s_cpu.efficiency_mask) return s_cpu.efficiency_mask;
	return all_mask();
}
static int apply(pthread_t t, uint32_t m)
{
	cpu_set_t s; CPU_ZERO(&s);
	for (int i = 0; i < s_cpu.count; i++) if (m >> i & 1) CPU_SET(s_kcpu[i], &s);
	return CPU_COUNT(&s) && !pthread_setaffinity_np(t, sizeof s, &s) ? 0 : -1;
}
void thrd_init(void)
{
	s_main = pthread_self();
	if (cpu_scan("/sys/devices/system/cpu", &s_cpu, s_kcpu)) return;
	if (s_cpu.efficiency_mask) apply(s_main, s_cpu.performance_mask);
}
static int cpu_info(papp_cpu_info_t *o) { if (!o) return PAPP_E_ARG; if (!s_cpu.count) return PAPP_E_UNSUPPORTED; *o = s_cpu; return PAPP_E_OK; }

/* -- threads -- */
enum { THREAD_MAGIC = 0x54485244, MIN_STACK = 256 * 1024 };
static const int s_nice[] = { 5, 0, -10 };                         /* LOW, NORMAL, HIGH */
struct papp_thread {
	uint32_t magic; pthread_t t; papp_thread_fn_t fn; void *arg; int code, nice; char name[16];
	jmp_buf out; bool done; pthread_mutex_t mx; pthread_cond_t cv;
};
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static papp_thread_t *s_threads[PAPP_MAX_THREADS];
static __thread papp_thread_t *t_self; static __thread void *t_tls;

static void cond_init(pthread_cond_t *c)
{
	pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(c, &a); pthread_condattr_destroy(&a);
}
/* Waits on c until *deadline (NULL = for ever); false when the time is up */
static bool wait_on(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t)
{
	return t ? pthread_cond_timedwait(c, m, t) != ETIMEDOUT : (pthread_cond_wait(c, m), true);
}
#define UNTIL(ms) (ms) == PAPP_WAIT_FOREVER ? NULL : &(struct timespec[1]){ deadline(ms) }[0]

static void *entry(void *p)
{
	papp_thread_t *t = p; t_self = t;
	pthread_setname_np(pthread_self(), t->name);
	if (t->nice) setpriority(PRIO_PROCESS, syscall(SYS_gettid), t->nice);        /* refused = normal priority, no more */
	static __thread char alt[16384];                               /* so that a stack overflow here is reported too */
	stack_t st = { .ss_sp = alt, .ss_size = sizeof alt }; sigaltstack(&st, NULL);
	if (!setjmp(t->out)) t->code = t->fn(t->arg);
	pthread_mutex_lock(&t->mx); t->done = true; pthread_cond_broadcast(&t->cv); pthread_mutex_unlock(&t->mx);
	return NULL;
}
static papp_thread_t *thread_create(const papp_thread_cfg_t *cfg, papp_thread_fn_t fn, void *arg)
{
	static const papp_thread_cfg_t none = { .core = PAPP_CORE_ANY, .prio = PAPP_PRIO_LOW };
	const papp_thread_cfg_t *c = cfg ? cfg : &none;
	papp_thread_t *t = fn ? calloc(1, sizeof *t) : NULL; int slot = 0;
	if (!t) return NULL;
	t->magic = THREAD_MAGIC; t->fn = fn; t->arg = arg; t->nice = s_nice[c->prio <= PAPP_PRIO_HIGH ? c->prio : PAPP_PRIO_NORMAL];
	snprintf(t->name, sizeof t->name, "%s", c->name ? c->name : "papp_thr");
	pthread_mutex_init(&t->mx, NULL); cond_init(&t->cv);
	pthread_attr_t a; pthread_attr_init(&a);
	size_t stack = (size_t)c->stack_size * 2;                      /* 64-bit code and glibc need more than the P4's sizes */
	pthread_attr_setstacksize(&a, stack < MIN_STACK ? MIN_STACK : (stack + 65535) & ~(size_t)65535);
	pthread_mutex_lock(&s_mx);
	while (slot < PAPP_MAX_THREADS && s_threads[slot]) slot++;
	int r = slot == PAPP_MAX_THREADS ? -1 : pthread_create(&t->t, &a, entry, t);
	if (!r) { s_threads[slot] = t; apply(t->t, mask_for(c->core)); }      /* always set: else it inherits its creator's cores */
	pthread_mutex_unlock(&s_mx);
	pthread_attr_destroy(&a);
	if (r) { pthread_cond_destroy(&t->cv); free(t); return NULL; }
	return t;
}
static int slot_of(papp_thread_t *t)                                       /* under s_mx; a stale handle is not looked into */
{
	for (int i = 0; t && i < PAPP_MAX_THREADS; i++) if (s_threads[i] == t) return i;
	return -1;
}
static bool thread_join(papp_thread_t *t, uint32_t ms, int *code)
{
	pthread_mutex_lock(&s_mx); int s = slot_of(t); pthread_mutex_unlock(&s_mx);
	if (s < 0 || t == t_self) return false;
	const struct timespec *u = UNTIL(ms);
	pthread_mutex_lock(&t->mx);
	while (!t->done) if (!wait_on(&t->cv, &t->mx, u)) break;
	bool done = t->done;
	pthread_mutex_unlock(&t->mx);
	if (!done) return false;
	pthread_join(t->t, NULL);
	if (code) *code = t->code;
	pthread_mutex_lock(&s_mx); s_threads[s] = NULL; pthread_mutex_unlock(&s_mx);
	pthread_cond_destroy(&t->cv); pthread_mutex_destroy(&t->mx); t->magic = 0; free(t);
	return true;
}
static void app_exit(int code) { exit(code); }
static void thread_exit(int code) { if (!t_self) exit(code); t_self->code = code; longjmp(t_self->out, 1); }
static papp_thread_t *thread_self(void) { return t_self; }
static void yield(void) { sched_yield(); }
static void **tls_slot(void) { return &t_tls; }
static int set_affinity(papp_thread_t *t, uint32_t m)
{
	if (!s_cpu.count) return PAPP_E_UNSUPPORTED;
	if (!(m & all_mask())) return PAPP_E_ARG;
	int r = PAPP_E_ARG;
	pthread_mutex_lock(&s_mx);
	if (!t || slot_of(t) >= 0) r = apply(t ? t->t : s_main, m & all_mask()) ? PAPP_E_ARG : PAPP_E_OK;
	pthread_mutex_unlock(&s_mx);
	return r;
}

/* -- locks, semaphores, queues; whatever the app leaves goes with the process -- */
enum { MUTEX = 0x4D545831, SEM = 0x53454D31, QUEUE = 0x51554531 };
struct papp_mutex { uint32_t magic; pthread_mutex_t mx; };
struct papp_sem   { uint32_t magic, n, max; pthread_mutex_t mx; pthread_cond_t cv; };
struct papp_queue { uint32_t magic, len, size, n, head; pthread_mutex_t mx; pthread_cond_t in, out; uint8_t data[]; };
#define OK(o, m) ((o) && (o)->magic == (m))

static papp_mutex_t *mutex_create(bool rec)
{
	papp_mutex_t *m = calloc(1, sizeof *m); if (!m) return NULL;
	pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, rec ? PTHREAD_MUTEX_RECURSIVE : PTHREAD_MUTEX_NORMAL);
	pthread_mutex_init(&m->mx, &a); m->magic = MUTEX;
	return m;
}
static void mutex_destroy(papp_mutex_t *m) { if (OK(m, MUTEX)) { m->magic = 0; free(m); } }
static bool mutex_lock(papp_mutex_t *m, uint32_t ms)
{
	if (!OK(m, MUTEX)) return false;
	if (ms == PAPP_WAIT_FOREVER) return !pthread_mutex_lock(&m->mx);
	if (!pthread_mutex_trylock(&m->mx)) return true;
	if (!ms) return false;
	struct timespec t = deadline(ms);
	return !pthread_mutex_clocklock(&m->mx, CLOCK_MONOTONIC, &t);
}
static void mutex_unlock(papp_mutex_t *m) { if (OK(m, MUTEX)) pthread_mutex_unlock(&m->mx); }

static papp_sem_t *sem_create(uint32_t n, uint32_t max)
{
	papp_sem_t *s = max && n <= max ? calloc(1, sizeof *s) : NULL; if (!s) return NULL;
	*s = (papp_sem_t){ .magic = SEM, .n = n, .max = max }; pthread_mutex_init(&s->mx, NULL); cond_init(&s->cv);
	return s;
}
static void sem_destroy(papp_sem_t *s) { if (OK(s, SEM)) { s->magic = 0; free(s); } }
static bool sem_take(papp_sem_t *s, uint32_t ms)
{
	if (!OK(s, SEM)) return false;
	const struct timespec *u = UNTIL(ms);
	pthread_mutex_lock(&s->mx);
	while (!s->n) if (!wait_on(&s->cv, &s->mx, u)) break;
	bool r = s->n > 0; if (r) s->n--;
	pthread_mutex_unlock(&s->mx);
	return r;
}
static void sem_give(papp_sem_t *s)
{
	if (!OK(s, SEM)) return;
	pthread_mutex_lock(&s->mx); if (s->n < s->max) { s->n++; pthread_cond_signal(&s->cv); } pthread_mutex_unlock(&s->mx);
}

static papp_queue_t *queue_create(uint32_t len, uint32_t size)
{
	size_t bytes; papp_queue_t *q = NULL;
	if (!len || __builtin_mul_overflow((size_t)len, (size_t)size, &bytes) || bytes > g_cfg.mem_limit || !(q = calloc(1, sizeof *q + bytes))) return NULL;
	q->magic = QUEUE; q->len = len; q->size = size; pthread_mutex_init(&q->mx, NULL); cond_init(&q->in); cond_init(&q->out);
	return q;
}
static void queue_destroy(papp_queue_t *q) { if (OK(q, QUEUE)) { q->magic = 0; free(q); } }
static bool queue_send(papp_queue_t *q, const void *item, uint32_t ms)
{
	if (!OK(q, QUEUE)) return false;
	const struct timespec *u = UNTIL(ms);
	pthread_mutex_lock(&q->mx);
	while (q->n == q->len) if (!wait_on(&q->out, &q->mx, u)) break;
	bool r = q->n < q->len;
	if (r) { memcpy(q->data + (size_t)((q->head + (uint64_t)q->n) % q->len) * q->size, item, q->size); q->n++; pthread_cond_signal(&q->in); }
	pthread_mutex_unlock(&q->mx);
	return r;
}
static bool queue_recv(papp_queue_t *q, void *item, uint32_t ms)
{
	if (!OK(q, QUEUE)) return false;
	const struct timespec *u = UNTIL(ms);
	pthread_mutex_lock(&q->mx);
	while (!q->n) if (!wait_on(&q->in, &q->mx, u)) break;
	bool r = q->n > 0;
	if (r) { memcpy(item, q->data + (size_t)q->head * q->size, q->size); q->head = (q->head + 1) % q->len; q->n--; pthread_cond_signal(&q->out); }
	pthread_mutex_unlock(&q->mx);
	return r;
}
static uint32_t queue_count(papp_queue_t *q) { if (!OK(q, QUEUE)) return 0; pthread_mutex_lock(&q->mx); uint32_t n = q->n; pthread_mutex_unlock(&q->mx); return n; }

const papp_if_thrd_t g_if_thrd = { { PAPP_IF_THRD, PAPP_IF_THRD_VER, sizeof(papp_if_thrd_t) }, thread_create, thread_join, thread_exit, thread_self, yield, tls_slot, app_exit,
	mutex_create, mutex_destroy, mutex_lock, mutex_unlock, sem_create, sem_destroy, sem_take, sem_give,
	queue_create, queue_destroy, queue_send, queue_recv, queue_count, cpu_info, set_affinity };
