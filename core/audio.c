/* The mixer, from the P4 Launcher (lx_audio.c): every stream is resampled (linear), mixed and clipped in blocks of
 * 5 ms by a thread of its own. An empty ring plays silence and never stalls. Without a working output a clock takes
 * its place, so apps run at the right speed with the TV unplugged. */
#include "core.h"
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>

enum { BLOCK = AUDIO_BLOCK, RATE = AUDIO_RATE };
typedef struct {
	lx_ring_t *r; size_t len; uint32_t id, cap, tail, clear_ack, step, frac, underruns; uint64_t played;
	bool playing; int32_t prev[2], cur[2];
} stream_t;

static stream_t s_st[LX_MAX_STREAMS];
static pthread_mutex_t s_mx; static pthread_t s_thread; static bool s_up, s_quit, s_hold;
static int s_volume = 100;
static const audio_out_t *s_out; static bool s_out_ok; static unsigned s_lost;
static int32_t s_mix[BLOCK * 2];
static struct { int16_t *pcm; uint32_t n, cap; char path[256]; } s_rec; static int s_rec_fd = -1;

static void render(stream_t *s)
{
	uint32_t head = __atomic_load_n(&s->r->head, __ATOMIC_ACQUIRE), gain = s->r->gain;
	if (gain > 256) gain = 256;
	if (head - s->tail > s->cap) head = s->tail + s->cap;         /* nonsense from the app stays inside its ring */
	for (int i = 0; i < BLOCK; i++) {
		while (s->frac >= 0x10000) {
			if (s->tail == head) { if (s->playing) { s->underruns++; s->playing = false; } return; }
			const int16_t *f = s->r->pcm[s->tail % s->cap];
			for (int c = 0; c < 2; c++) { s->prev[c] = s->cur[c]; s->cur[c] = f[c]; }
			s->tail++; s->played++; s->playing = true;
			s->frac -= 0x10000;
		}
		int32_t t = s->frac >> 1;                             /* 15 bits: difference * t fits */
		for (int c = 0; c < 2; c++) s_mix[i * 2 + c] += ((s->prev[c] + (((s->cur[c] - s->prev[c]) * t) >> 15)) * (int32_t)gain) >> 8;
		s->frac += s->step;
	}
}

static void one_block(int16_t *out)
{
	memset(s_mix, 0, sizeof s_mix);
	pthread_mutex_lock(&s_mx);
	for (int i = 0; i < LX_MAX_STREAMS; i++) {
		stream_t *s = &s_st[i];
		if (!s->r) continue;
		uint32_t before = s->tail, req = __atomic_load_n(&s->r->clear_req, __ATOMIC_ACQUIRE);
		if (req != s->clear_ack) {
			uint32_t n = s->r->clear_at - s->tail;
			s->tail += n <= s->cap ? n : 0; s->playing = false; s->clear_ack = req;
		}
		if (!s_hold && !s->r->paused) render(s);
		if (s->clear_ack == req) __atomic_store_n(&s->r->clear_ack, req, __ATOMIC_RELEASE);
		s->r->underruns = s->underruns; s->r->played = s->played;
		__atomic_store_n(&s->r->tail, s->tail, __ATOMIC_RELEASE);
		if (s->tail != before) syscall(SYS_futex, &s->r->tail, FUTEX_WAKE, 64, NULL, NULL, 0);
	}
	int32_t vol = s_volume * s_volume;                            /* percent, the way ears hear it */
	for (int i = 0; i < BLOCK * 2; i++) {
		int32_t v = vol == 10000 ? s_mix[i] : (int32_t)((int64_t)s_mix[i] * vol / 10000);
		out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
	}
	if (s_rec.pcm && s_rec.n < s_rec.cap) {
		memcpy(s_rec.pcm + s_rec.n * 2, out, BLOCK * 4);
		if ((s_rec.n += BLOCK) >= s_rec.cap) { uint64_t one = 1; if (write(s_rec_fd, &one, 8) < 0) {} }
	}
	pthread_mutex_unlock(&s_mx);
}

static void *mixer(void *arg)
{
	(void)arg;
	struct sched_param p = { .sched_priority = 10 };
	if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &p)) setpriority(PRIO_PROCESS, syscall(SYS_gettid), -15);
	int16_t out[BLOCK * 2]; int64_t next = now_us(), retry = 0;
	while (!__atomic_load_n(&s_quit, __ATOMIC_RELAXED)) {
		if (s_out && !s_out_ok && now_us() >= retry) {
			s_out_ok = s_out->open() == 0; retry = now_us() + 1000000;
			if (s_out_ok) logf_("sound: %s", s_out->name);
		}
		one_block(out);
		if (s_out_ok) {
			int r = s_out->write(out);
			next = now_us();
			if (r >= 0) { s_lost += r; continue; }
			logf_("sound: %s stopped working; trying again every second", s_out->name);
			s_out->close(); s_out_ok = false; retry = next + 1000000;
		}
		next += BLOCK * 1000000LL / RATE;
		int64_t now = now_us();
		if (next < now - 200000) next = now;                  /* the PC slept */
		struct timespec t = { next / 1000000, next % 1000000 * 1000 };
		while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {}
	}
	if (s_out_ok) s_out->close();
	return NULL;
}

int audio_init(const audio_out_t *out)
{
	pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_setprotocol(&a, PTHREAD_PRIO_INHERIT);
	pthread_mutex_init(&s_mx, &a);
	s_out = out; s_rec_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	if (s_rec_fd < 0 || pthread_create(&s_thread, NULL, mixer, NULL)) { logf_("sound: no mixer"); return -1; }
	s_up = true;
	return 0;
}
void audio_quit(void) { if (!s_up) return; __atomic_store_n(&s_quit, true, __ATOMIC_RELAXED); pthread_join(s_thread, NULL); s_up = false; }

int audio_open(uint32_t id, uint32_t rate, uint32_t cap, int fd)
{
	struct stat st; int seals = fcntl(fd, F_GET_SEALS), i = 0;
	size_t len = sizeof(lx_ring_t) + (size_t)cap * 4;
	if (rate < 4000 || rate > 192000 || !cap || cap > LX_MAX_RING || seals < 0 || !(seals & F_SEAL_SHRINK) || fstat(fd, &st) || (uint64_t)st.st_size < len) return -1;
	while (i < LX_MAX_STREAMS && s_st[i].r) i++;
	if (i == LX_MAX_STREAMS) return -1;
	lx_ring_t *r = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, 0);
	if (r == MAP_FAILED) return -1;
	pthread_mutex_lock(&s_mx);
	s_st[i] = (stream_t){ .r = r, .len = len, .id = id, .cap = cap, .step = ((uint64_t)rate << 16) / RATE, .frac = 0x10000 };
	pthread_mutex_unlock(&s_mx);
	return 0;
}
static void drop(stream_t *s)
{
	pthread_mutex_lock(&s_mx); stream_t o = *s; *s = (stream_t){0}; pthread_mutex_unlock(&s_mx);
	if (o.r) munmap(o.r, o.len);
}
void audio_close(uint32_t id) { for (int i = 0; i < LX_MAX_STREAMS; i++) if (s_st[i].r && s_st[i].id == id) drop(&s_st[i]); }
void audio_close_all(void) { for (int i = 0; i < LX_MAX_STREAMS; i++) drop(&s_st[i]); }
void audio_hold(bool on) { pthread_mutex_lock(&s_mx); s_hold = on; pthread_mutex_unlock(&s_mx); }
void audio_volume(int percent) { pthread_mutex_lock(&s_mx); s_volume = percent < 0 ? 0 : percent > 100 ? 100 : percent; pthread_mutex_unlock(&s_mx); }
void audio_status(char *b, size_t n)
{
	int k = 0; for (int i = 0; i < LX_MAX_STREAMS; i++) k += s_st[i].r != NULL;
	snprintf(b, n, "sound %s streams %d lost %u volume %d", s_out_ok ? s_out->name : "clock", k, s_lost, s_volume);
}

/* -- a recording of what goes to the output, for tests -- */
int audio_record(const char *path, int seconds)
{
	if (s_rec.pcm) { errno = EBUSY; return -1; }
	if (seconds < 1 || seconds > 30 || strlen(path) >= sizeof s_rec.path) { errno = EINVAL; return -1; }
	uint32_t cap = seconds * RATE / BLOCK * BLOCK; int16_t *b = calloc(cap, 4);
	if (!b) return -1;
	pthread_mutex_lock(&s_mx); strcpy(s_rec.path, path); s_rec.n = 0; s_rec.cap = cap; s_rec.pcm = b; pthread_mutex_unlock(&s_mx);
	return 0;
}
int audio_pollfd(struct pollfd *p) { *p = (struct pollfd){ s_rec_fd, POLLIN, 0 }; return 1; }
pid_t audio_recorded(void)                                              /* writes the WAV in a child, as a screenshot */
{
	uint64_t v; if (read(s_rec_fd, &v, 8) != 8) return 0;
	pthread_mutex_lock(&s_mx); int16_t *b = s_rec.pcm; uint32_t len = s_rec.n * 4; s_rec.pcm = NULL; pthread_mutex_unlock(&s_mx);
	pid_t p = fork();
	if (!p) {
		struct { char riff[4]; uint32_t size; char wave[8]; uint32_t fl; uint16_t fmt, ch; uint32_t rate, bps; uint16_t al, bits; char data[4]; uint32_t n; } h =
			{ {'R','I','F','F'}, len + 36, {'W','A','V','E','f','m','t',' '}, 16, 1, 2, RATE, RATE * 4, 4, 16, {'d','a','t','a'}, len };
		FILE *f = fopen(s_rec.path, "wb");
		_exit(!f || fwrite(&h, sizeof h, 1, f) != 1 || fwrite(b, 1, len, f) != len || fclose(f));
	}
	free(b);
	return p;
}
