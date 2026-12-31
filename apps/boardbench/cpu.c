/* The processor: one fast core, one small core, all cores. */
#include "bench.h"
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

papp_cpu_info_t g_cpu; int g_small = -1;
const char *const g_kind[3] = { "fast", "small", "all" };
int cores_of(int kind, int8_t *c)
{
	if (kind == 0) { c[0] = 0; return 1; }
	if (kind == 1) { if (g_small < 0) return 0; c[0] = (int8_t)g_small; return 1; }
	int n = g_cpu.count < MAX_T - 1 ? g_cpu.count : MAX_T - 1; for (int i = 0; i < n; i++) c[i] = (int8_t)i; return n;
}

/* ── threads that start together and count what they did in a fixed time: so a fast core is not kept waiting by a slow one */
typedef struct { work_t w; void *st; double *out; atomic_int *ready, *go; int n, warm, ms, times; } job_t;
static int worker(void *a)
{
	job_t *j = a; for (int64_t e = papp_time_us() + j->warm * 1000; papp_time_us() < e;) j->w(j->st);          /* the clock goes up */
	for (int k = 0; k < j->times; k++) {
		atomic_fetch_add(j->ready, 1); while (atomic_load(j->ready) < j->n * (k + 1)) papp_yield();
		int64_t t = papp_time_us(), e = t + j->ms * 1000, now; double u = 0; do u += j->w(j->st); while ((now = papp_time_us()) < e); j->out[k] = u * 1e6 / (double)(now - t);
	}
	return 0;
}
double measure(work_t w, void *const *st, const int8_t *cores, int n, int warm, int ms, int times)
{
	if (g_brief) { warm = 5; ms = 10; } static double out[MAX_T][8]; job_t j[MAX_T]; papp_thread_t *t[MAX_T]; atomic_int ready = 0; memset(out, 0, sizeof out); double best = 0;
	for (int i = 0; i < n; i++) {
		j[i] = (job_t){ w, st ? st[i] : NULL, out[i], &ready, NULL, n, warm, ms, times }; papp_thread_cfg_t c = { .name = "bench", .stack_size = 131072, .prio = PAPP_PRIO_NORMAL, .core = cores[i] };
		t[i] = papp_thread_create(worker, &j[i], &c); if (!t[i]) { papp_log("no thread %d\n", i); papp_exit(3); }
	}
	for (int i = 0; i < n; i++) papp_thread_join(t[i], PAPP_WAIT_FOREVER, NULL);
	for (int k = 0; k < times; k++) { double s = 0; for (int i = 0; i < n; i++) s += out[i][k]; if (s > best) best = s; }
	return best;
}

/* ── the true clock: additions that each wait for the one before take one cycle each on every core we know */
static double w_clock(void *st)
{
	uint64_t x = 1; (void)st;
	for (int i = 0; i < 200; i++) {
#if defined __aarch64__
		__asm__ volatile(".rept 512\n add %0, %0, #1\n .endr" : "+r"(x));
#elif defined __x86_64__
		__asm__ volatile(".rept 512\n imul $3, %0, %0\n .endr" : "+r"(x) :: "cc");          /* 3 cycles; an addition may take none there */
#endif
	}
#if defined __aarch64__
	return 200 * 512 / 1e6;
#else
	return 200 * 512 * 3 / 1e6;
#endif
}

/* ── a small made-up processor, as an emulator has one: a jump for each instruction, small memory, conditions.
 * Two programs for it. "interp": loops of 8 to 20 instructions, each run 8 to 23 times, as real programs have them. "jumps": 1024 instructions in a random order without loops, so that
 * no core can guess where the next jump goes; until version 1 this was called the interpreter. Counted by the cores themselves: an A72 guesses 0.92 of these jumps wrong, 0.17 with loops. */
typedef struct { uint8_t mem[4096]; uint32_t r[8]; uint32_t code[1024]; int pc; uint32_t again; bool loops; } vm_t;
static void vm_init(vm_t *v) { memset(v, 0, sizeof *v); uint32_t x = 12345; for (int i = 0; i < 1024; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v->code[i] = x; } for (int i = 0; i < 8; i++) v->r[i] = (uint32_t)i * 77 + 1; }
static uint32_t rnd(uint32_t *x) { *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x; }
static void vm_loops(vm_t *v)
{
	vm_init(v); v->loops = true; uint32_t x = 12345;
	for (int at = 0, len; at < 1024; at += len + 1) {
		len = 8 + (int)(rnd(&x) % 13); if (at + len + 1 > 1023) len = 1023 - at;
		for (int i = 0; i < len; i++) { uint32_t c = rnd(&x); if ((c & 15) == 10) c ^= 1; if ((c & 15) == 11 && i > len - 3) c ^= 4; v->code[at + i] = (c & 15) == 11 ? (c & 0xFFFFu) | 1u << 16 : c; }      /* the conditional jump leaves out one */
		v->code[at + len] = 10 | (uint32_t)(len + 1) << 16 | (8 + rnd(&x) % 16) << 24;
	}
}
static void vm_steps(vm_t *v, int n)
{
	uint32_t *r = v->r; int pc = v->pc;
	while (n--) {
		uint32_t c = v->code[pc], a = c >> 4 & 7, b = c >> 7 & 7, d = c >> 10 & 7, k = c >> 16; pc = (pc + 1) & 1023;
		switch (c & 15) {
		case 0: r[a] = r[b] + r[d]; break;       case 1: r[a] = r[b] - r[d]; break;       case 2: r[a] = r[b] ^ r[d]; break;       case 3: r[a] = r[b] & (r[d] | k); break;
		case 4: r[a] = r[b] << (k & 7) | 1; break; case 5: r[a] = r[b] >> (k & 7); break; case 6: r[a] = r[b] * (k | 1); break;    case 7: r[a] = k; break;
		case 8: r[a] = v->mem[(r[b] + k) & 4095]; break;                                  case 9: v->mem[(r[b] + k) & 4095] = (uint8_t)r[a]; break;
		case 10: if (v->loops) { if (++v->again < k >> 8) pc = (pc - (int)(k & 255)) & 1023; else v->again = 0; } else if (r[a] & 1) pc = (pc + (k & 7)) & 1023; break;                        case 11: if (r[a] > r[b]) pc = (pc + (k & 3)) & 1023; break;
		case 12: { uint32_t m; memcpy(&m, v->mem + ((r[b] + k) & 4092), 4); r[a] += m; break; } case 13: memcpy(v->mem + ((r[b] + k) & 4092), &r[a], 4); break;
		case 14: r[a] = (r[a] << 8 | r[a] >> 24) + 1; break;                             default: r[a] = (uint32_t)((int32_t)r[b] < (int32_t)r[d]); break;
		}
	}
	v->pc = pc;
}
static double w_vm(void *st) { vm_steps(st, 20000); return 20000 / 1e6; }
static uint32_t vm_sum(void (*init)(vm_t *)) { vm_t *v = malloc(sizeof *v); init(v); vm_steps(v, 1000000); uint32_t h = (uint32_t)v->pc; for (int i = 0; i < 8; i++) h = h * 31 + v->r[i]; for (int i = 0; i < 4096; i++) h = h * 31 + v->mem[i]; free(v); return h; }
static bool vm_check(void) { uint32_t a = vm_sum(vm_loops), b = vm_sum(vm_init); papp_log("bench: interpreter check %08x %08x\n", (unsigned)a, (unsigned)b); return a == 0x26BC31B0u && b == 0xDC2E800Eu; }

/* ── the sun and four planets, in double precision: the known n-body program, plain C */
typedef struct { double x[3], v[3], m; } body_t;
typedef struct { body_t b[5]; } nb_t;
static void nb_init(nb_t *s)
{
	const double PI2 = 4 * M_PI * M_PI, D = 365.24;
	static const double k[5][7] = { { 0, 0, 0, 0, 0, 0, 1 },
		{ 4.84143144246472090e+00, -1.16032004402742839e+00, -1.03622044471123109e-01, 1.66007664274403694e-03, 7.69901118419740425e-03, -6.90460016972063023e-05, 9.54791938424326609e-04 },
		{ 8.34336671824457987e+00, 4.12479856412430479e+00, -4.03523417114321381e-01, -2.76742510726241190e-03, 4.99852801234917238e-03, 2.30417297573763929e-05, 2.85885980666130812e-04 },
		{ 1.28943695621391310e+01, -1.51111514016986312e+01, -2.23307578892655734e-01, 2.96460137564761618e-03, 2.37847173959480950e-03, -2.96589568540237556e-05, 4.36624404335156298e-05 },
		{ 1.53796971148509165e+01, -2.59193146099879641e+01, 1.79258772950371181e-01, 2.68067772490389322e-03, 1.62824170038242295e-03, -9.51592254519715870e-05, 5.15138902046611451e-05 } };
	double p[3] = { 0 }; for (int i = 0; i < 5; i++) { for (int j = 0; j < 3; j++) { s->b[i].x[j] = k[i][j]; s->b[i].v[j] = k[i][3 + j] * D; } s->b[i].m = k[i][6] * PI2; for (int j = 0; j < 3; j++) p[j] += s->b[i].v[j] * s->b[i].m; }
	for (int j = 0; j < 3; j++) s->b[0].v[j] = -p[j] / PI2;
}
static void nb_step(nb_t *s, double dt)
{
	for (int i = 0; i < 5; i++) { body_t *a = &s->b[i]; for (int j = i + 1; j < 5; j++) { body_t *b = &s->b[j]; double d0 = a->x[0] - b->x[0], d1 = a->x[1] - b->x[1], d2 = a->x[2] - b->x[2], q = d0 * d0 + d1 * d1 + d2 * d2, g = dt / (q * sqrt(q));
		a->v[0] -= d0 * b->m * g; a->v[1] -= d1 * b->m * g; a->v[2] -= d2 * b->m * g; b->v[0] += d0 * a->m * g; b->v[1] += d1 * a->m * g; b->v[2] += d2 * a->m * g; } }
	for (int i = 0; i < 5; i++) for (int k = 0; k < 3; k++) s->b[i].x[k] += dt * s->b[i].v[k];
}
static double w_nb(void *st) { for (int i = 0; i < 1000; i++) nb_step(st, 0.01); return 1000 / 1e6; }
static double nb_energy(const nb_t *s) { double e = 0; for (int i = 0; i < 5; i++) { const body_t *a = &s->b[i]; e += 0.5 * a->m * (a->v[0] * a->v[0] + a->v[1] * a->v[1] + a->v[2] * a->v[2]); for (int j = i + 1; j < 5; j++) { const body_t *b = &s->b[j]; double d = 0; for (int k = 0; k < 3; k++) d += (a->x[k] - b->x[k]) * (a->x[k] - b->x[k]); e -= a->m * b->m / sqrt(d); } } return e; }

/* ── the most the vector unit can do: 4 single-precision multiply-adds an instruction, 16 of them independent */
static double w_fma(void *st)
{
	(void)st; long n = 2000;
#if defined __aarch64__
	__asm__ volatile("movi v0.2d, #0\n movi v1.2d, #0\n movi v2.2d, #0\n movi v3.2d, #0\n movi v4.2d, #0\n movi v5.2d, #0\n movi v6.2d, #0\n movi v7.2d, #0\n"
		"movi v16.2d, #0\n movi v17.2d, #0\n movi v18.2d, #0\n movi v19.2d, #0\n movi v20.2d, #0\n movi v21.2d, #0\n movi v22.2d, #0\n movi v23.2d, #0\n fmov v24.4s, #0.5\n fmov v25.4s, #1.0\n"
		"1:\n fmla v0.4s, v24.4s, v25.4s\n fmla v1.4s, v24.4s, v25.4s\n fmla v2.4s, v24.4s, v25.4s\n fmla v3.4s, v24.4s, v25.4s\n fmla v4.4s, v24.4s, v25.4s\n fmla v5.4s, v24.4s, v25.4s\n fmla v6.4s, v24.4s, v25.4s\n fmla v7.4s, v24.4s, v25.4s\n"
		"fmla v16.4s, v24.4s, v25.4s\n fmla v17.4s, v24.4s, v25.4s\n fmla v18.4s, v24.4s, v25.4s\n fmla v19.4s, v24.4s, v25.4s\n subs %0, %0, #1\n fmla v20.4s, v24.4s, v25.4s\n fmla v21.4s, v24.4s, v25.4s\n fmla v22.4s, v24.4s, v25.4s\n fmla v23.4s, v24.4s, v25.4s\n b.ne 1b"
		: "+r"(n) :: "cc", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25");
#else
	typedef float v4 __attribute__((vector_size(16))); v4 a[16] = { 0 }, x = { .5f, .5f, .5f, .5f }; for (long i = 0; i < n; i++) { for (int k = 0; k < 16; k++) a[k] = a[k] * x + x; __asm__ volatile("" :: "r"(a) : "memory"); }
#endif
	return 2000 * 16 * 8 / 1e9;
}

/* ── CoreMark */
extern int coremark_main(int argc, char **argv); extern double cm_iter_per_sec; extern int cm_valid; extern const int8_t *cm_cores; extern uint32_t default_num_contexts; extern volatile int32_t seed4_volatile;
static int cm_thread(void *a) { (void)a; char *v[] = { "coremark", NULL }; return coremark_main(1, v); }
static double coremark(int kind)
{
	int8_t c[MAX_T]; int n = cores_of(kind, c); cm_cores = c; default_num_contexts = (uint32_t)n; cm_iter_per_sec = 0; cm_valid = 0; seed4_volatile = g_brief ? 300 : 0;
	/* it finds out how long to run on one core: a small one, or the small ones would take half a minute with all */
	papp_thread_cfg_t t = { .name = "coremark", .stack_size = 262144, .prio = PAPP_PRIO_NORMAL, .core = c[n - 1] }; papp_thread_t *h = papp_thread_create(cm_thread, NULL, &t); if (!h) return 0; papp_thread_join(h, PAPP_WAIT_FOREVER, NULL);
	if (!cm_valid && !g_brief) { papp_log("bench: CoreMark's result is not valid\n"); return 0; } return cm_iter_per_sec;
}

void cpu_run(void)
{
	nb_t *nb = calloc(MAX_T, sizeof *nb); vm_t *vm = calloc(MAX_T, sizeof *vm), *vj = calloc(MAX_T, sizeof *vj); void *sn[MAX_T], *sv[MAX_T], *sj[MAX_T]; for (int i = 0; i < MAX_T; i++) { nb_init(sn[i] = &nb[i]); vm_loops(sv[i] = &vm[i]); vm_init(sj[i] = &vj[i]); }
	double e0 = nb_energy(nb); for (int i = 0; i < 1000; i++) nb_step(nb, 0.01); papp_log("bench: n-body energy %.9f, then %.9f\n", e0, nb_energy(nb)); if (!vm_check()) res_set("cpu.wrong", 1, "the interpreter calculates wrongly");
	static const char *const where[3] = { "one fast core", "one small core", "all cores" };
	for (int k = 0; k < 3; k++) {
		int8_t c[MAX_T]; int n = cores_of(k, c); if (!n) continue; char key[40], what[64];
		#define ONE(name, label, unit, expr) do { snprintf(what, sizeof what, "%s, %s", label, where[k]); if (!step("Processor", what)) goto out; snprintf(key, sizeof key, "cpu.%s.%s", g_kind[k], name); res_set(key, expr, unit); } while (0)
		if (k < 2) ONE("mhz", "clock", "MHz", measure(w_clock, NULL, c, n, 300, 200, 3));
		ONE("coremark", "CoreMark", "iterations/s", coremark(k));
		ONE("interp", "interpreter", "M instructions/s", measure(w_vm, sv, c, n, 300, 400, 3));
		ONE("jumps", "jumps that cannot be guessed", "M instructions/s", measure(w_vm, sj, c, n, 300, 400, 3));
		ONE("nbody", "n-body", "M steps/s", measure(w_nb, sn, c, n, 300, 400, 3));
		ONE("simd", "vector unit", "GFLOPS", measure(w_fma, NULL, c, n, 300, 400, 3));
	}
out: free(nb); free(vm); free(vj);
}

/* ── load for the heat test: the interpreter on every core, until stopped */
typedef struct { atomic_bool end; atomic_long n; int nt; papp_thread_t *t[MAX_T]; vm_t vm[MAX_T]; struct busy_arg { void *b; int i; } a[MAX_T]; } busy_t;
static int busy(void *p) { struct busy_arg *a = p; busy_t *b = a->b; while (!atomic_load(&b->end)) { vm_steps(&b->vm[a->i], 100000); atomic_fetch_add(&b->n, 1); } return 0; }
void *keep_busy_start(void) { busy_t *b = calloc(1, sizeof *b); int8_t c[MAX_T]; b->nt = cores_of(2, c); for (int i = 0; i < b->nt; i++) { vm_loops(&b->vm[i]); b->a[i].b = b; b->a[i].i = i; papp_thread_cfg_t t = { .name = "heat", .stack_size = 65536, .prio = PAPP_PRIO_LOW, .core = c[i] }; b->t[i] = papp_thread_create(busy, &b->a[i], &t); } return b; }
double keep_busy_units(void *p) { return (double)atomic_load(&((busy_t *)p)->n) * 0.1; }
void keep_busy_stop(void *p) { busy_t *b = p; atomic_store(&b->end, true); for (int i = 0; i < b->nt; i++) if (b->t[i]) papp_thread_join(b->t[i], PAPP_WAIT_FOREVER, NULL); free(b); }
