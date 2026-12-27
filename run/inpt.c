/* INPT: reads the state lx-core keeps in shared memory; only rumble needs a message. Wheels with force feedback come later. */
#include "run.h"
#include <sched.h>
#include <sys/mman.h>

static const lx_input_shm_t *s_sh; static uint32_t s_ev; static lx_input_state_t s_seen;
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;

static void copy(void *to, size_t off, size_t n)
{
	for (int k = 0;; k++) {
		uint32_t a = __atomic_load_n(&s_sh->seq, __ATOMIC_ACQUIRE);
		if (!(a & 1)) {
			memcpy(to, (const char *)&s_sh->s + off, n);
			__atomic_thread_fence(__ATOMIC_ACQUIRE);
			if (__atomic_load_n(&s_sh->seq, __ATOMIC_RELAXED) == a) return;
		}
		if (k > 50) sched_yield();
	}
}
#define GET(to, field) copy(to, offsetof(lx_input_state_t, field), sizeof(*(to)))

int inpt_init(int fd)
{
	void *p = mmap(NULL, sizeof *s_sh, PROT_READ, MAP_SHARED, fd, 0);
	if (p == MAP_FAILED) return -1;
	s_sh = p; s_ev = __atomic_load_n(&s_sh->ev_head, __ATOMIC_ACQUIRE);     /* what came before is not this app's */
	copy(&s_seen, 0, sizeof s_seen);
	return 0;
}

static bool gamepad(int i, papp_gamepad_t *o)
{
	if (!o || i < 0 || i >= PAPP_MAX_PLAYERS) return false;
	GET(o, p[i].g); return o->connected;
}
static bool key_down(uint16_t u) { uint8_t k; if (u > 255) return false; copy(&k, offsetof(lx_input_state_t, key) + (u >> 3), 1); return k >> (u & 7) & 1; }
static uint16_t modifiers(void) { uint16_t m; GET(&m, mods); return m; }
static bool poll_event(papp_input_event_t *o)
{
	bool any = false;
	if (!o) return false;
	pthread_mutex_lock(&s_mx);
	for (;;) {
		uint32_t h = __atomic_load_n(&s_sh->ev_head, __ATOMIC_ACQUIRE);
		if (h == s_ev) break;
		if (h - s_ev > LX_EVENTS / 2) s_ev = h - LX_EVENTS / 2;          /* too slow: the oldest are lost */
		*o = s_sh->ev[s_ev % LX_EVENTS];
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		if (__atomic_load_n(&s_sh->ev_head, __ATOMIC_RELAXED) - s_ev >= LX_EVENTS) continue;     /* overwritten meanwhile */
		s_ev++; any = true; break;
	}
	pthread_mutex_unlock(&s_mx);
	return any;
}
static void flush_(void) { pthread_mutex_lock(&s_mx); s_ev = __atomic_load_n(&s_sh->ev_head, __ATOMIC_ACQUIRE); pthread_mutex_unlock(&s_mx); }
static int analog(int ch) { (void)ch; return -1; }
static bool keyboard(void) { uint8_t k; GET(&k, keyboard); return k; }
static bool joystick(int i, papp_joystick_t *o)
{
	if (!o) return false;
	if (i < 0 || i >= PAPP_MAX_PLAYERS) { memset(o, 0, sizeof *o); o->hat[0] = o->hat[1] = -1; return false; }
	GET(o, p[i].j); return o->connected;
}
static bool motion(int i, papp_motion_t *o)
{
	lx_player_t p;
	if (!o) return false;
	memset(o, 0, sizeof *o);
	if (i < 0 || i >= PAPP_MAX_PLAYERS) return false;
	GET(&p, p[i]);
	if (p.has_motion) *o = p.m;
	return p.has_motion;
}
static bool rumble(int i, uint16_t strong, uint16_t weak, uint32_t ms)
{
	uint8_t has;
	if (i < 0 || i >= PAPP_MAX_PLAYERS) return false;
	GET(&has, p[i].has_rumble);
	lx_msg_t m = { .type = LX_RUMBLE, .rumble = { .player = i, .strong = strong, .weak = weak, .ms = ms } };
	return has && core_send(&m, -1) == 0;
}
static bool wheel(int i, int what, int v)
{
	static int last[PAPP_MAX_PLAYERS][3]; static bool said[PAPP_MAX_PLAYERS][3]; static bool had[PAPP_MAX_PLAYERS];
	papp_joystick_t j;
	if (i < 0 || i >= PAPP_MAX_PLAYERS) return false;
	GET(&j, p[i].j);
	pthread_mutex_lock(&s_mx);
	bool ok = j.connected && j.flags & PAPP_JOY_FORCE;
	if (ok != had[i]) { had[i] = ok; memset(said[i], 0, sizeof said[i]); }          /* another one: it has been told nothing */
	bool send = ok && !(said[i][what] && last[i][what] == v);                       /* games say the same with every picture */
	if (send) { said[i][what] = true; last[i][what] = v; }
	pthread_mutex_unlock(&s_mx);
	if (send) { lx_msg_t m = { .type = LX_WHEEL, .wheel = { .player = i, .what = what, .value = v } }; core_send(&m, -1); }
	return ok;
}
static bool wheel_range(int i, uint16_t d) { return wheel(i, LX_WHEEL_RANGE, d == 0 ? 0 : d < 40 ? 40 : d > 900 ? 900 : d); }
static bool force(int i, int16_t f) { return wheel(i, LX_WHEEL_FORCE, f); }
static bool spring(int i, int32_t s) { return wheel(i, LX_WHEEL_SPRING, s < 0 ? -1 : s > 65535 ? 65535 : s); }
static int16_t sat(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static bool mouse(papp_mouse_t *o)
{
	lx_input_state_t n;
	if (!o) return false;
	memset(o, 0, sizeof *o);
	pthread_mutex_lock(&s_mx);
	copy(&n, 0, sizeof n);
	if (n.mouse) {
		*o = (papp_mouse_t){ .connected = 1, .buttons = n.mouse_buttons, .wheel = sat(n.wheel - s_seen.wheel), .hwheel = sat(n.hwheel - s_seen.hwheel), .dx = n.dx - s_seen.dx, .dy = n.dy - s_seen.dy };
		for (int i = 0; i < 5; i++) if (n.clicks[i] != s_seen.clicks[i]) o->clicks |= 1 << i;
	}
	s_seen = n;
	pthread_mutex_unlock(&s_mx);
	return n.mouse;
}
const papp_if_inpt_t g_if_inpt = { { PAPP_IF_INPT, PAPP_IF_INPT_VER, sizeof(papp_if_inpt_t) }, gamepad, key_down, modifiers, poll_event, flush_, analog,
	keyboard, joystick, motion, rumble, wheel_range, force, spring, mouse };
