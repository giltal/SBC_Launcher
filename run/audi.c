/* AUDI: the app's side of a sound stream. Frames go straight into memory shared with lx-core's mixer. */
#include "run.h"
#include <fcntl.h>
#include <linux/futex.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>

struct papp_audio_stream { lx_ring_t *r; size_t len; uint32_t id, cap; uint8_t ch, bytes; bool u8; };
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static struct papp_audio_stream *s_all[LX_MAX_STREAMS];
static uint32_t s_id;

static uint32_t output_rate(void) { return g_cfg.audio_rate; }

static papp_audio_stream_t *open_(const papp_audio_cfg_t *c)
{
	if (!g_cfg.audio_rate || !c || c->rate < 4000 || c->rate > 192000 || (c->channels != 1 && c->channels != 2) || (c->format != PAPP_AUDIO_S16 && c->format != PAPP_AUDIO_U8)) return NULL;
	int ms = !c->latency_ms ? 100 : c->latency_ms < 20 ? 20 : c->latency_ms > 2000 ? 2000 : c->latency_ms, i = 0, fd = -1;
	papp_audio_stream_t *s = calloc(1, sizeof *s);
	if (!s) return NULL;
	s->cap = (uint64_t)c->rate * ms / 1000; s->ch = c->channels; s->u8 = c->format == PAPP_AUDIO_U8; s->bytes = s->ch * (s->u8 ? 1 : 2);
	s->len = sizeof(lx_ring_t) + (size_t)s->cap * 4;
	pthread_mutex_lock(&s_mx);
	while (i < LX_MAX_STREAMS && s_all[i]) i++;
	if (i == LX_MAX_STREAMS || (fd = memfd_create("sound", MFD_CLOEXEC | MFD_ALLOW_SEALING)) < 0 || ftruncate(fd, s->len) || fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW) ||
	    (s->r = mmap(NULL, s->len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) { free(s); s = NULL; goto out; }
	s->r->gain = 256; s->id = ++s_id;
	lx_msg_t m = { .type = LX_AUDIO_OPEN, .audio = { .id = s->id, .rate = c->rate, .frames = s->cap } };
	if (core_send(&m, fd)) { munmap(s->r, s->len); free(s); s = NULL; goto out; }
	s_all[i] = s;
out:	pthread_mutex_unlock(&s_mx);
	if (fd >= 0) close(fd);
	return s;
}
static void close__(papp_audio_stream_t *s)
{
	if (!s) return;
	pthread_mutex_lock(&s_mx);
	for (int i = 0; i < LX_MAX_STREAMS; i++) if (s_all[i] == s) {
		lx_msg_t m = { .type = LX_AUDIO_CLOSE, .audio = { .id = s->id } };
		core_send(&m, -1);
		munmap(s->r, s->len); free(s); s_all[i] = NULL;
	}
	pthread_mutex_unlock(&s_mx);
}

static size_t write_(papp_audio_stream_t *s, const void *data, size_t frames, uint32_t timeout_ms)
{
	if (!s || !data) return 0;
	const uint8_t *p = data; size_t done = 0; int64_t end = 0;
	while (done < frames) {
		uint32_t head = s->r->head, tail = __atomic_load_n(&s->r->tail, __ATOMIC_ACQUIRE), room = s->cap - (head - tail);
		if (!room) {
			struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
			int64_t now = t.tv_sec * 1000LL + t.tv_nsec / 1000000;
			if (!timeout_ms || atomic_load(&g_exit)) break;
			if (!end) end = now + timeout_ms;
			if (now >= end) break;
			int64_t w = timeout_ms != PAPP_WAIT_FOREVER && end - now < 20 ? end - now : 20;      /* short: the exit request has no wake-up of its own here */
			struct timespec d = { 0, w * 1000000 };
			syscall(SYS_futex, &s->r->tail, FUTEX_WAIT, tail, &d, NULL, 0);
			if (timeout_ms == PAPP_WAIT_FOREVER) end = now + 1000;
			continue;
		}
		uint32_t n = frames - done < room ? frames - done : room;
		for (uint32_t i = 0; i < n; i++, p += s->bytes) {
			int16_t *d = s->r->pcm[(head + i) % s->cap], v[2];
			if (s->u8) { v[0] = (p[0] - 128) * 256; v[1] = (p[s->ch - 1] - 128) * 256; }
			else { memcpy(v, p, 2); memcpy(v + 1, p + (s->ch - 1) * 2, 2); }
			d[0] = v[0]; d[1] = v[1];
		}
		__atomic_store_n(&s->r->head, head + n, __ATOMIC_RELEASE);
		done += n;
	}
	return done;
}
static void pause_(papp_audio_stream_t *s, bool on) { if (s) s->r->paused = on; }
static void set_gain(papp_audio_stream_t *s, int pc) { if (s) s->r->gain = (pc < 0 ? 0 : pc > 100 ? 100 : pc) * 256 / 100; }
static void clear(papp_audio_stream_t *s)
{
	if (!s) return;
	s->r->clear_at = s->r->head;
	__atomic_add_fetch(&s->r->clear_req, 1, __ATOMIC_RELEASE);
}
static void stats(papp_audio_stream_t *s, papp_audio_stats_t *o)
{
	memset(o, 0, sizeof *o);
	if (!s) return;
	uint32_t from = __atomic_load_n(&s->r->clear_ack, __ATOMIC_ACQUIRE) != s->r->clear_req ? s->r->clear_at : __atomic_load_n(&s->r->tail, __ATOMIC_ACQUIRE);
	*o = (papp_audio_stats_t){ .queued_frames = s->r->head - from, .capacity_frames = s->cap, .underruns = s->r->underruns, .played_frames = s->r->played };
}
const papp_if_audi_t g_if_audi = { { PAPP_IF_AUDI, PAPP_IF_AUDI_VER, sizeof(papp_if_audi_t) }, output_rate, open_, close__, write_, pause_, set_gain, clear, stats };
