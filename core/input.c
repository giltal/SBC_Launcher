/* Pads, keyboards and mice: reads the kernel's event devices, keeps the players, and publishes the state in memory the
 * app can read but not change. Devices come and go by the kernel's own messages; there is no udev. */
#include "core.h"
#include "pad.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>

enum { MAX_DEVS = INPUT_MAX_FDS - 1, KEYBOARD = 1, MOUSE = 2, PAD = 4, MOTION = 8, POWER = 16, HOLD_US = 1000000, SETTLE_US = 300000, PRESS_US = 200000, SHAKE_US = 30000 };
typedef struct {
	int fd, num, kinds, player, effect; bool used, side, lost, own, bt;     /* side: half of a pad or a TV remote, counts once used; own: the user has mapped it */
	uint16_t vid, pid; char name[80], phys[64], uniq[64];
	uint8_t keys[KEY_CNT / 8 + 1]; uint8_t mbtn;
	pad_t *pad; struct input_absinfo mabs[6]; papp_motion_t m;
	bool wheel; wheel_t told;           /* a wheel with a motor, and what it was last told */
} dev_t_;
typedef struct {
	dev_t_ *d; papp_gamepad_t g; papp_joystick_t j; papp_motion_t m; bool has_motion;
	bool inj_on; papp_gamepad_t inj;
	uint32_t raw, shown, mask; int64_t chord; bool fired, played; uint16_t last_vid, last_pid;
	wheel_t app; int shake; int64_t shake_at, shake_end;       /* what the app asks of a wheel; rumble on a wheel: it is pushed to and fro */
} player_t;

static dev_t_ *s_dev[MAX_DEVS]; static player_t s_pl[PAPP_MAX_PLAYERS];
static lx_input_shm_t *s_sh; static lx_input_state_t s_st; static int s_shm_ro = -1, s_nl = -1;
static uint8_t s_count[256]; static int64_t s_gone;                                                   /* when player 1's pad went */
static bool s_focus, s_real, s_app;                   /* s_focus: an app has the input; else ui.c. s_app: one runs, maybe frozen */
 static int64_t s_usb_check;
static const input_ui_t *s_ui; static const char *s_maps[2];
static uint32_t s_dirty; static dev_t_ s_remote;                                 /* s_remote: a pad that only DevLink presses */

static uint32_t s_press; static int64_t s_press_end;                             /* input_press() */

/* -- publishing -- */
static void event(int type, int device, int code, int text)
{
	uint32_t h = s_sh->ev_head;
	s_sh->ev[h % LX_EVENTS] = (papp_input_event_t){ .type = type, .device = device, .code = code, .mods = s_st.mods, .text = text, .time_ms = now_us() / 1000 };
	__atomic_store_n(&s_sh->ev_head, h + 1, __ATOMIC_RELEASE);
}
static void publish(void)
{
	if (!s_dirty) return;
	s_dirty = 0;
	__atomic_store_n(&s_sh->seq, s_sh->seq + 1, __ATOMIC_RELAXED); __atomic_thread_fence(__ATOMIC_SEQ_CST);
	memcpy(&s_sh->s, &s_st, sizeof s_st);
	__atomic_store_n(&s_sh->seq, s_sh->seq + 1, __ATOMIC_RELEASE);
}

static bool player_refresh(int i)                                       /* true: this pad asks for HOME */
{
	player_t *p = &s_pl[i]; lx_player_t *o = &s_st.p[i]; papp_gamepad_t g = p->d ? p->g : p->inj; papp_joystick_t j = p->j;
	uint32_t b = (p->d ? pad_mapped(p->d->pad, p->g.buttons) : 0) | (p->inj_on ? p->inj.buttons : 0);
	bool fire = b & PAPP_BTN_HOME && !(p->raw & PAPP_BTN_HOME), on = p->d || p->inj_on || (!i && s_press);
	const uint32_t chord = PAPP_BTN_SELECT | PAPP_BTN_START;
	p->raw = b;
	if ((b & chord) != chord) { p->chord = 0; p->fired = false; }
	else if (!p->chord) p->chord = now_us();
	else if (!p->fired && now_us() - p->chord >= HOLD_US) p->fired = fire = true;

	p->mask &= b;                                                   /* held since before the app had the pad: not for it */
	uint32_t show = s_focus ? (b & ~p->mask) | (i ? 0 : s_press) : 0, diff = show ^ p->shown;
	for (int k = 0; k < 32; k++) if (diff >> k & 1) event(show >> k & 1 ? PAPP_EV_BUTTON_DOWN : PAPP_EV_BUTTON_UP, i, k, 0);
	p->shown = show; if (show && p->d) p->played = true;
	if (!p->d) {                                                    /* injected only */
		snprintf(g.name, sizeof g.name, "DevLink");
		pad_t v = { .by_name = true }; papp_gamepad_t t; pad_view(&v, &t, &j); j.buttons = show;
		int16_t a[6] = { g.lx, g.ly, g.rx, g.ry, g.lt - 32768, g.rt - 32768 }; memcpy(j.axis, a, sizeof a);
		snprintf(j.name, sizeof j.name, "DevLink");
	}
	if (!s_focus) { g.lx = g.ly = g.rx = g.ry = 0; g.lt = g.rt = 0; j.buttons = 0; j.hat[0] = j.hat[1] = -1; memset(j.axis, 0, sizeof j.axis); }
	g.buttons = show; g.connected = j.connected = on;
	*o = (lx_player_t){ .g = g, .j = j, .m = p->m, .has_motion = p->d && p->has_motion, .has_rumble = p->d && (p->d->effect != -2 || p->d->wheel) };
	if (p->d && p->d->wheel) o->j.flags |= PAPP_JOY_FORCE;
	if (o->has_rumble) o->j.flags |= PAPP_JOY_RUMBLE;
	if (o->has_motion) o->j.flags |= PAPP_JOY_MOTION;
	if (!on) { memset(o, 0, sizeof *o); o->j.hat[0] = o->j.hat[1] = -1; }
	s_dirty = 1;
	return fire;
}
static void refresh(int i)
{
	player_t *p = &s_pl[i]; bool fire = player_refresh(i);
	s_ui->pad(i, p->raw, p->d ? p->g.lx : p->inj.lx, p->d ? p->g.ly : p->inj.ly);
	if (fire) s_ui->home();
}

static void key_show(uint8_t u, bool down)
{
	bool was = bit_get(s_st.key, u);
	if (was == down) return;
	s_st.key[u >> 3] ^= 1 << (u & 7);
	if (u >= 0xE0) { if (down) s_st.mods |= 1 << (u - 0xE0); else s_st.mods &= ~(1 << (u - 0xE0)); }
	event(down ? PAPP_EV_KEY_DOWN : PAPP_EV_KEY_UP, 0xFF, u, down ? key_text(u, s_st.mods) : 0);
	s_dirty = 1;
}
static void key(uint8_t u, bool down)                                   /* several keyboards act as one */
{
	if (!u || (!down && !s_count[u])) return;
	s_count[u] += down ? 1 : -1;
	if (!s_focus && s_count[u] == down) {
		uint8_t m = 0; for (int i = 0; i < 8; i++) m |= !!s_count[0xE0 + i] << i;
		s_ui->key(u, down, down ? key_text(u, m) : 0);
	}
	if (down ? s_focus && s_count[u] == 1 : !s_count[u]) key_show(u, down);
}
static void mouse_buttons(void)
{
	uint32_t b = 0;
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i]) b |= s_dev[i]->mbtn;
	if (!s_focus) { static uint32_t was; if (b != was) s_ui->mouse(0, 0, 0, b); was = b; b = 0; }
	for (int k = 0; k < 5; k++) if ((b & ~s_st.mouse_buttons) >> k & 1) s_st.clicks[k]++;
	s_st.mouse_buttons = b; s_dirty = 1;
}
static void attached(void)                                              /* is there a keyboard, a mouse? */
{
	int k = 0;
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && (s_dev[i]->used || !s_dev[i]->side)) k |= s_dev[i]->kinds;
	if (!!(k & KEYBOARD) != s_st.keyboard) { s_st.keyboard = !!(k & KEYBOARD); event(s_st.keyboard ? PAPP_EV_DEVICE_ADDED : PAPP_EV_DEVICE_REMOVED, 0xFF, 0, 0); }
	s_st.mouse = !!(k & MOUSE); s_dirty = 1;
}

/* -- wheels: a steady push, a spring to the middle, and how far they turn. The kernel knows how to say it to each model -- */
static void wheel_tell(player_t *p)
{
	dev_t_ *d = p->d;
	if (!d || !d->wheel) return;
	static const wheel_t none = { 0, -1, 0 };
	wheel_t w = pad_wheel(&d->pad->map, s_focus ? p->app : none, p->shake);     /* in the menu nothing pushes */
	if (w.range != d->told.range) {
		char f[80], t[12]; snprintf(f, sizeof f, "/sys/class/input/event%d/device/device/range", d->num);
		int fd = open(f, O_WRONLY | O_CLOEXEC), n = snprintf(t, sizeof t, "%d", w.range);
		if (fd >= 0) { if (write(fd, t, n) < 0) logf_("input: %s: range %d: %s", d->name, w.range, strerror(errno)); close(fd); }
	}
	if (w.spring != d->told.spring) { struct input_event v = { .type = EV_FF, .code = FF_AUTOCENTER, .value = w.spring }; if (write(d->fd, &v, sizeof v) < 0) logf_("input: %s: spring: %s", d->name, strerror(errno)); }
	if (w.force / 256 != d->told.force / 256) {
		struct ff_effect e = { .type = FF_CONSTANT, .id = d->effect < 0 ? -1 : d->effect, .direction = 0x4000 }; bool first = d->effect < 0;
		e.u.constant.level = w.force;
		if (!ioctl(d->fd, EVIOCSFF, &e)) { d->effect = e.id; struct input_event v = { .type = EV_FF, .code = e.id, .value = 1 }; if (first && write(d->fd, &v, sizeof v) < 0) logf_("input: %s: force: %s", d->name, strerror(errno)); }
	}
	d->told = w;
}
void input_wheel(int i, int what, int v)
{
	if (i < 0 || i >= PAPP_MAX_PLAYERS) return;
	player_t *p = &s_pl[i];
	if (what == LX_WHEEL_RANGE) p->app.range = v <= 0 ? 0 : v < 40 ? 40 : v > 900 ? 900 : v;
	if (what == LX_WHEEL_FORCE) p->app.force = v < -32767 ? -32767 : v > 32767 ? 32767 : v;
	if (what == LX_WHEEL_SPRING) p->app.spring = v < 0 ? -1 : v > 65535 ? 65535 : v;
	wheel_tell(p);
}

/* -- rumble: the kernel's force feedback -- */
void input_rumble(int i, uint16_t strong, uint16_t weak, uint32_t ms)
{
	dev_t_ *d = i >= 0 && i < PAPP_MAX_PLAYERS ? s_pl[i].d : NULL;
	if (d && d->wheel) {
		player_t *p = &s_pl[i]; int a = (strong > weak ? strong : weak) / 2; int64_t now = now_us();
		p->shake_end = a ? now + (ms ? ms : 65535) * 1000LL : 0; p->shake_at = now + SHAKE_US; p->shake = p->shake < 0 ? -a : a;
		wheel_tell(p); return;
	}
	if (!d || d->effect == -2) return;
	struct ff_effect e = { .type = FF_RUMBLE, .id = d->effect, .replay = { .length = ms > 65535 ? 65535 : ms } };
	e.u.rumble.strong_magnitude = strong; e.u.rumble.weak_magnitude = weak;
	if (ioctl(d->fd, EVIOCSFF, &e) < 0) return;
	d->effect = e.id;
	struct input_event v = { .type = EV_FF, .code = e.id, .value = strong || weak };
	if (write(d->fd, &v, sizeof v) < 0) logf_("input: %s: rumble: %s", d->name, strerror(errno));
}

/* -- devices -- */
static void load_map(dev_t_ *d)
{
	pad_setup(d->pad); d->own = false;
	char l[256], p[300]; padmap_t m; static const char *const file[2] = { "gamepads_mine.txt", "gamepads.txt" };
	for (int f = 0; f < 2; f++) for (int k = 0; k < 2; k++) {       /* the user's own line wins wherever it is */
		if (!s_maps[k]) continue;
		snprintf(p, sizeof p, "%s/%s", s_maps[k], file[f]);
		FILE *fp = fopen(p, "re"); bool ok = false;
		while (fp && !ok && fgets(l, sizeof l, fp)) ok = padmap_line(l, d->vid, d->pid, &d->pad->map);
		if (fp) fclose(fp);
		if (!ok) continue;
		logf_("input: %s: mapped by %s", d->name, p); d->own = !f;
		for (int i = 0; !f && i < 2; i++) {                 /* the card's list, then the image's */
			if (!s_maps[i]) continue;
			snprintf(p, sizeof p, "%s/%s", s_maps[i], file[1]); bool in = false;
			if ((fp = fopen(p, "re"))) { while (!in && fgets(l, sizeof l, fp)) in = padmap_line(l, d->vid, d->pid, &m); fclose(fp); }
			if (in) padmap_late(&d->pad->map, &m);
		}
		if (d->pad->map.kind >= 0) d->pad->kind = d->pad->map.kind;
		return;
	}
}
static bool wheel_of(dev_t_ *d)                                         /* has a motor: a Logitech wheel is one also if no line says so */
{
	uint8_t ff[FF_CNT / 8 + 1] = {0}; ioctl(d->fd, EVIOCGBIT(EV_FF, sizeof ff), ff);
	if (!bit_get(ff, FF_CONSTANT)) return false;
	if (d->pad->map.kind < 0 && !strcmp(d->pad->driver, "logitech")) d->pad->kind = PAPP_PAD_WHEEL;
	return d->pad->kind == PAPP_PAD_WHEEL;
}
static void read_state(dev_t_ *d)                                       /* at the start, and after the kernel had to drop events */
{
	uint8_t k[KEY_CNT / 8 + 1] = {0}; ioctl(d->fd, EVIOCGKEY(sizeof k), k);
	if (d->kinds & KEYBOARD) for (int c = 1; c < 256; c++) if (bit_get(k, c) != bit_get(d->keys, c)) { d->keys[c >> 3] ^= 1 << (c & 7); key(key_usage(c), bit_get(k, c)); }
	if (d->kinds & MOUSE) { d->mbtn = 0; for (int c = 0; c < 5; c++) d->mbtn |= bit_get(k, BTN_LEFT + c) << c; mouse_buttons(); }
	if (d->pad) {
		d->pad->b = 0;
		for (int c = BTN_MISC; c < KEY_CNT; c++) if (bit_get(k, c)) pad_event(d->pad, EV_KEY, c, 1);
		for (int c = 0; c <= ABS_HAT0Y; c++) { struct input_absinfo a; if (bit_get(d->pad->abs, c) && !ioctl(d->fd, EVIOCGABS(c), &a)) pad_event(d->pad, EV_ABS, c, a.value); }
	}
}
static void pad_changed(dev_t_ *d)
{
	player_t *p = &s_pl[d->player];
	pad_view(d->pad, &p->g, &p->j);
	p->g.vid = p->j.vid = d->vid; p->g.pid = p->j.pid = d->pid;
	snprintf(p->g.name, sizeof p->g.name, "%.23s", d->name); memcpy(p->j.name, p->g.name, sizeof p->j.name);
	refresh(d->player);
}
static int seat(const dev_t_ *d)                                        /* the only pad is player 1; else back to its old place; else a new one */
{
	bool any = false;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) any |= s_pl[i].d != NULL;
	if (!any) return 0;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (!s_pl[i].d && s_pl[i].last_vid == d->vid && s_pl[i].last_pid == d->pid) return i;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (!s_pl[i].d && !s_pl[i].last_vid) return i;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (!s_pl[i].d) return i;
	return -1;
}
/* The pad that was player 1 is gone, and one is left: games listen to player 1. Not while something is pressed on it: that would be pressed once more */
static int64_t move_up(int64_t now)                                      /* microseconds until it has to be asked again, -1 = no need */
{
	bool here[PAPP_MAX_PLAYERS], played[PAPP_MAX_PLAYERS]; player_t *a = &s_pl[0], *b; int ms;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) { here[i] = s_pl[i].d || s_pl[i].inj_on; played[i] = s_pl[i].played; }
	int k = pad_first(here, played, PAPP_MAX_PLAYERS, s_app, (now - s_gone) / 1000, &ms); if (k < 0 || !s_pl[k].d) return -1;
	if (ms) return ms * 1000LL;
	if (s_pl[k].raw) return -1;
	b = &s_pl[k];
	a->d = b->d; a->g = b->g; a->j = b->j; a->m = b->m; a->has_motion = b->has_motion; a->last_vid = b->last_vid; a->last_pid = b->last_pid; a->raw = a->mask = 0; a->played = false;
	b->d = NULL; b->has_motion = b->played = false; b->last_vid = b->last_pid = 0; b->shake_end = 0; memset(&b->g, 0, sizeof b->g);
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && s_dev[i]->player == k && s_dev[i]->kinds & (PAD | MOTION)) s_dev[i]->player = 0;
	event(PAPP_EV_DEVICE_REMOVED, k, 0, 0); refresh(k); event(PAPP_EV_DEVICE_ADDED, 0, 0, 0); refresh(0); wheel_tell(a);
	logf_("input: %s is player 1 now", a->d->name);
	return -1;
}
static bool same_usb(const dev_t_ *a, const dev_t_ *b)
{
	const char *s = strrchr(a->phys, '/'); size_t n = s ? (size_t)(s - a->phys) + 1 : 0;
	return n && !strncmp(a->phys, "usb-", 4) && !strncmp(a->phys, b->phys, n);
}
static void sides(void)
{
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && s_dev[i]->kinds & (KEYBOARD | MOUSE))
		for (int k = 0; k < MAX_DEVS; k++) if (s_dev[k] && s_dev[k]->kinds & PAD && same_usb(s_dev[k], s_dev[i])) s_dev[i]->side = true;
	attached();
}
static void close_dev(int i)
{
	dev_t_ *d = s_dev[i]; s_dev[i] = NULL;
	for (int c = 1; c < 256; c++) if (bit_get(d->keys, c)) key(key_usage(c), false);
	mouse_buttons();
	if (d->kinds & PAD) {
		player_t *p = &s_pl[d->player];
		if (!d->player) s_gone = now_us();
		p->d = NULL; p->has_motion = false; memset(&p->g, 0, sizeof p->g);
		event(PAPP_EV_DEVICE_REMOVED, d->player, 0, 0); refresh(d->player);
	}
	if (d->kinds & MOTION && s_pl[d->player].d) { s_pl[d->player].has_motion = false; refresh(d->player); }
	logf_("input: %s is gone", d->name);
	close(d->fd); free(d->pad); free(d);
	attached();
}
static void open_dev(int num)
{
	char path[64], link[256]; int slot = 0;
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && s_dev[i]->num == num) return;
	while (slot < MAX_DEVS && s_dev[slot]) slot++;
	snprintf(path, sizeof path, "/dev/input/event%d", num);
	int fd = slot < MAX_DEVS ? open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC) : -1;
	if (fd < 0) return;
	dev_t_ *d = calloc(1, sizeof *d); pad_t *p = calloc(1, sizeof *p);
	if (!d || !p) { free(d); free(p); close(fd); return; }
	struct input_id id = {0}; uint8_t rel[REL_CNT / 8 + 1] = {0}, prop[INPUT_PROP_CNT / 8 + 1] = {0}, ff[FF_CNT / 8 + 1] = {0};
	d->fd = fd; d->num = num; d->player = -1; d->effect = -2; d->pad = p;
	ioctl(fd, EVIOCGID, &id); ioctl(fd, EVIOCGNAME(sizeof d->name - 1), d->name); ioctl(fd, EVIOCGPHYS(sizeof d->phys - 1), d->phys); ioctl(fd, EVIOCGUNIQ(sizeof d->uniq - 1), d->uniq);
	ioctl(fd, EVIOCGBIT(EV_KEY, sizeof p->key), p->key); ioctl(fd, EVIOCGBIT(EV_ABS, sizeof p->abs), p->abs);
	ioctl(fd, EVIOCGBIT(EV_REL, sizeof rel), rel); ioctl(fd, EVIOCGPROP(sizeof prop), prop); ioctl(fd, EVIOCGBIT(EV_FF, sizeof ff), ff);
	d->vid = id.vendor; d->pid = id.product; d->side = id.bustype == BUS_CEC || id.bustype == BUS_HOST; d->bt = id.bustype == BUS_BLUETOOTH;
	for (int c = 0; c < ABS_CNT; c++) if (bit_get(p->abs, c)) ioctl(fd, EVIOCGABS(c), &p->info[c]);

	if (bit_get(prop, INPUT_PROP_ACCELEROMETER)) {                  /* the motion half of a pad: its other half is a device of its own */
		for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && s_dev[i]->kinds & PAD && s_dev[i]->vid == d->vid && s_dev[i]->pid == d->pid && !strcmp(s_dev[i]->uniq, d->uniq) && (*d->uniq || same_usb(s_dev[i], d) || !*d->phys)) d->player = s_dev[i]->player;
		if (d->player >= 0) { d->kinds = MOTION; memcpy(d->mabs, p->info, sizeof d->mabs); }
	} else if (pad_is_pad(p)) {
		if ((d->player = seat(d)) >= 0) d->kinds = PAD;
	} else {
		bool letters = bit_get(p->key, KEY_ENTER); for (int c = KEY_Q; c <= KEY_P; c++) letters &= bit_get(p->key, c);
		if (letters) d->kinds |= KEYBOARD;
		if (bit_get(rel, REL_X) && bit_get(rel, REL_Y) && bit_get(p->key, BTN_LEFT)) d->kinds |= MOUSE;
		if (!d->kinds && id.bustype == BUS_HOST && bit_get(p->key, KEY_POWER) && !bit_get(p->key, KEY_OK) && !bit_get(p->key, KEY_ENTER)) d->kinds = POWER;      /* a button on the board. Not the one of a keyboard or of the TV's remote */
	}
	if (!d->kinds) { close(fd); free(p); free(d); return; }
	int clk = 1; ioctl(fd, EVIOCSCLOCKID, &clk);                    /* CLOCK_MONOTONIC */
	if (d->kinds & KEYBOARD) ioctl(fd, EVIOCGRAB, 1);               /* or every key also reaches the text console */
	s_dev[slot] = d;
	if (d->kinds & PAD) {
		player_t *pl = &s_pl[d->player];
		snprintf(path, sizeof path, "/sys/class/input/event%d/device/device/driver", num);
		ssize_t n = readlink(path, link, sizeof link - 1);
		if (n > 0) { link[n] = 0; snprintf(p->driver, sizeof p->driver, "%.31s", strrchr(link, '/') + 1); }
		if (!strncmp(d->name, "Generic X-Box", 13)) {           /* given to xpad by us: the pad itself knows its name */
			snprintf(path, sizeof path, "/sys/class/input/event%d/device/device/../product", num);
			FILE *f = fopen(path, "re"); if (f) { if (fgets(link, sizeof d->name, f) && *link != '\n') { link[strcspn(link, "\n")] = 0; strcpy(d->name, link); } fclose(f); }
		}
		memcpy(p->name, d->name, sizeof p->name);
		load_map(d);
		d->wheel = wheel_of(d); d->told = (wheel_t){ -1, -1, 0 };
		if (d->wheel || bit_get(ff, FF_RUMBLE)) d->effect = -1;
		pl->app = (wheel_t){ 0, -1, 0 }; pl->shake = 0; pl->shake_end = 0;
		pl->d = d; pl->last_vid = d->vid; pl->last_pid = d->pid; pl->has_motion = pl->played = false; pl->raw = pl->mask = 0;
		read_state(d);
		event(PAPP_EV_DEVICE_ADDED, d->player, 0, 0); pad_changed(d); wheel_tell(pl);
		input_rumble(d->player, 0x5000, 0x5000, 120);           /* as on the P4: this one is alive */
	} else { free(p); d->pad = NULL; read_state(d); }
	logf_("input: %s (%04x:%04x)%s%s%s", d->name, d->vid, d->pid, d->kinds & KEYBOARD ? " keyboard" : "", d->kinds & MOUSE ? " mouse" : "", d->kinds & PAD ? " pad" : d->kinds & MOTION ? " motion sensors" : d->kinds & POWER ? " power button" : "");
	if (d->kinds & PAD) logf_("input: it is player %d, driver %s", d->player + 1, *p->driver ? p->driver : "none");
	sides(); publish();
}

static void motion(dev_t_ *d, int code, int v)
{
	if (code > ABS_RZ) return;
	int res = d->mabs[code].resolution ? d->mabs[code].resolution : code < 3 ? 8192 : 1024;
	int64_t x = (int64_t)v * (code < 3 ? 4096 : 16) / res;
	(code < 3 ? d->m.accel : d->m.gyro)[code % 3] = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
}
static void read_dev(int i)
{
	dev_t_ *d = s_dev[i]; struct input_event e[64]; ssize_t n;
	while ((n = read(d->fd, e, sizeof e)) > 0) for (size_t k = 0; k < n / sizeof *e; k++) {
		int t = e[k].type, c = e[k].code, v = e[k].value;
		if (t == EV_SYN && c == SYN_DROPPED) { d->lost = true; continue; }
		if (d->lost) { if (t != EV_SYN || c != SYN_REPORT) continue; d->lost = false; read_state(d); }
		if (!d->used && t != EV_SYN && t != EV_ABS && t != EV_MSC) { d->used = true; attached(); }
		if (d->kinds & POWER) { if (t == EV_KEY && c == KEY_POWER && v == 1) { logf_("input: the power button"); if (s_ui->power) s_ui->power(); } continue; }
		if (d->kinds & KEYBOARD && t == EV_KEY && c < 256 && v < 2 && v != bit_get(d->keys, c)) { d->keys[c >> 3] ^= 1 << (c & 7); key(key_usage(c), v); }
		if (d->kinds & MOUSE) {
			if (t == EV_KEY && c >= BTN_LEFT && c <= BTN_BACK) {
				static const uint8_t b[7] = { PAPP_MOUSE_LEFT, PAPP_MOUSE_RIGHT, PAPP_MOUSE_MIDDLE, PAPP_MOUSE_BACK, PAPP_MOUSE_FORWARD, PAPP_MOUSE_FORWARD, PAPP_MOUSE_BACK };
				if (v) d->mbtn |= b[c - BTN_LEFT]; else d->mbtn &= ~b[c - BTN_LEFT];
				mouse_buttons();
			}
			if (t == EV_REL && !s_focus) s_ui->mouse(c == REL_X ? v : 0, c == REL_Y ? v : 0, c == REL_WHEEL ? v : 0, ~0u);
			else if (t == EV_REL) {
				uint32_t *o = c == REL_X ? &s_st.dx : c == REL_Y ? &s_st.dy : c == REL_WHEEL ? &s_st.wheel : c == REL_HWHEEL ? &s_st.hwheel : NULL;
				if (o) { *o += v; s_dirty = 1; }
			}
		}
		if (d->kinds & PAD) { if (t == EV_SYN) pad_changed(d); else pad_event(d->pad, t, c, v); }
		if (d->kinds & MOTION) {
			if (t == EV_ABS) motion(d, c, v);
			else if (t == EV_SYN && s_pl[d->player].d) { player_t *p = &s_pl[d->player]; d->m.valid = PAPP_MOTION_ACCEL | PAPP_MOTION_GYRO; d->m.ir_x = d->m.ir_y = 0xFFFF; d->m.time_ms = now_us() / 1000; p->m = d->m; p->has_motion = true; refresh(d->player); }
		}
	}
	if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) close_dev(i);
	publish();
}

/* Pads that speak Xbox 360 but whose number the kernel does not know: its driver takes them once told */
static void usb_check(void)
{
	static const char root[] = "/sys/bus/usb/devices"; DIR *d = opendir(root); struct dirent *e;
	while (d && (e = readdir(d))) {
		char p[400], v[3][8] = { "", "", "" }, id[2][8] = { "", "" }; static const char *const f[3] = { "bInterfaceClass", "bInterfaceSubClass", "bInterfaceProtocol" };
		char *colon = strchr(e->d_name, ':');
		if (!colon) continue;
		for (int i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/%.60s/%s", root, e->d_name, f[i]); FILE *fp = fopen(p, "re"); if (fp) { if (fscanf(fp, "%7s", v[i]) != 1) *v[i] = 0; fclose(fp); } }
		if (strcmp(v[0], "ff") || strcmp(v[1], "5d") || (strcmp(v[2], "01") && strcmp(v[2], "81"))) continue;
		snprintf(p, sizeof p, "%s/%.60s/driver", root, e->d_name);
		if (!access(p, F_OK)) continue;
		for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s/%.*s/%s", root, (int)(colon - e->d_name), e->d_name, i ? "idProduct" : "idVendor"); FILE *fp = fopen(p, "re"); if (fp) { if (fscanf(fp, "%7s", id[i]) != 1) *id[i] = 0; fclose(fp); } }
		int fd = open("/sys/bus/usb/drivers/xpad/new_id", O_WRONLY | O_CLOEXEC), n = snprintf(p, sizeof p, "%s %s ff", id[0], id[1]);
		bool ok = fd >= 0 && write(fd, p, n) == n;
		logf_("input: an Xbox style pad the kernel does not know, %s:%s: %s", id[0], id[1], ok ? "given to xpad" : strerror(errno));
		if (fd >= 0) close(fd);
	}
	if (d) closedir(d);
}
static void read_uevents(void)
{
	char b[8192]; ssize_t n; struct sockaddr_nl a; socklen_t al = sizeof a;
	while ((n = recvfrom(s_nl, b, sizeof b - 1, MSG_DONTWAIT, (void *)&a, &al)) > 0) {
		b[n] = 0; al = sizeof a;
		if (a.nl_pid || strncmp(b, "add@", 4)) continue;        /* from the kernel only; what goes away says so by itself */
		const char *dev = NULL; bool usb = false;
		for (char *s = b; s < b + n; s += strlen(s) + 1) { if (!strncmp(s, "DEVNAME=input/event", 19)) dev = s + 19; if (!strcmp(s, "DEVTYPE=usb_interface")) usb = true; }
		if (dev) open_dev(atoi(dev));
		if (usb) s_usb_check = now_us() + SETTLE_US;            /* its driver has not looked at it yet */
	}
}

/* -- the rest of lx-core -- */
int input_init(bool devices, const char *own, const char *shipped, const input_ui_t *ui)
{
	int fd = memfd_create("input", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	s_ui = ui; s_maps[0] = own; s_maps[1] = shipped;
	if (fd < 0 || ftruncate(fd, sizeof *s_sh)) return -1;
	s_sh = mmap(NULL, sizeof *s_sh, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	/* from here on the file can neither change size nor be mapped for writing by anyone else */
	if (s_sh == MAP_FAILED || fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_FUTURE_WRITE | F_SEAL_SEAL)) return -1;
	s_shm_ro = fd;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) refresh(i);
	publish();
	if (!(s_real = devices)) return 0;
	struct sockaddr_nl a = { .nl_family = AF_NETLINK, .nl_groups = 1 };
	s_nl = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
	int sz = 1 << 20;
	if (s_nl < 0 || bind(s_nl, (void *)&a, sizeof a)) { logf_("input: new devices will not be seen: %s", strerror(errno)); if (s_nl >= 0) close(s_nl); s_nl = -1; }
	else setsockopt(s_nl, SOL_SOCKET, SO_RCVBUFFORCE, &sz, sizeof sz);
	usb_check();
	DIR *d = opendir("/dev/input"); struct dirent *e;
	while (d && (e = readdir(d))) if (!strncmp(e->d_name, "event", 5)) open_dev(atoi(e->d_name + 5));
	if (d) closedir(d);
	return 0;
}
void input_reload(void)                      /* the card came after the pads */
{
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && s_dev[i]->kinds & PAD) { load_map(s_dev[i]); if (s_dev[i]->wheel) wheel_of(s_dev[i]); wheel_tell(&s_pl[s_dev[i]->player]); }
	if (s_remote.pad) load_map(&s_remote);
}

/* -- Settings -> Controller -- */
static dev_t_ *pad_of(int i)
{
	static pad_t p = { .by_name = true };
	if (i < 0 || i >= PAPP_MAX_PLAYERS) return NULL;
	if (s_pl[i].d) return s_pl[i].d;
	if (!s_pl[i].inj_on) return NULL;
	if (!s_remote.pad) { s_remote.pad = &p; strcpy(s_remote.name, "DevLink"); s_remote.bt = getenv("LX_REMOTE_BT") != NULL; load_map(&s_remote); }
	return &s_remote;
}
bool input_pad(int i, input_pad_t *o)
{
	dev_t_ *d = pad_of(i);
	if (!d) return false;
	*o = (input_pad_t){ .vid = d->vid, .pid = d->pid, .own = d->own, .bt = d->bt, .kind = d->pad->kind, .raw = s_pl[i].d ? s_pl[i].g.buttons : s_pl[i].inj.buttons };
	wheel_t w = pad_wheel(&d->pad->map, (wheel_t){ 0, -1, 0 }, 0); o->wheel = d->wheel; o->range = w.range; o->spring = d->pad->map.spring < 0 ? 25 : d->pad->map.spring;
	snprintf(o->name, sizeof o->name, "%s", d->name);
	return true;
}
static size_t slurp(const char *dir, const char *name, char *b, size_t cap)
{
	char p[300]; snprintf(p, sizeof p, "%s/%s", dir, name);
	FILE *f = dir ? fopen(p, "re") : NULL; size_t n = f ? fread(b, 1, cap - 1, f) : 0;
	if (f) fclose(f);
	b[n] = 0;
	return n;
}
static bool known(const char *t, const dev_t_ *d) { padmap_t m; for (; *t; t = strchr(t, '\n') ? strchr(t, '\n') + 1 : "") if (padmap_line(t, d->vid, d->pid, &m)) return true; return false; }
static pid_t map_write(int i, const uint8_t *btn, int range, int spring)      /* the child that writes it: ends with 0, 1 = cannot be written, 2 = no card */
{
	enum { MOST = 65536 };
	dev_t_ *d = pad_of(i);
	if (!d) return -1;
	if (btn) memcpy(d->pad->map.btn, btn, PAD_MAP_BITS);     /* at once, also if it cannot be kept */
	pid_t c = fork();
	if (c) return c;
	no_rights(); umask(0);
	static char old[MOST], db[MOST], out[MOST + 1024]; char p[300], t[310]; const char *dir = s_maps[0], *file = "gamepads_mine.txt";
	mkdir(dir, 0777);
	snprintf(p, sizeof p, "%s/%s", dir, file); snprintf(t, sizeof t, "%s.new", p);
	if (slurp(dir, file, old, MOST) == MOST - 1) _exit(1);         /* longer than this is not ours: leave it alone */
	if (!slurp(dir, "gamepads.txt", db, MOST) || !known(db, d)) slurp(s_maps[1], "gamepads.txt", db, MOST);
	size_t n = range ? padmap_wheel(old, db, d->vid, d->pid, d->name, range, spring, out, sizeof out) : padmap_save(old, db, d->vid, d->pid, d->name, btn, out, sizeof out);
	FILE *f = fopen(t, "we");
	if (!f) _exit(errno == EROFS || errno == ENOENT ? 2 : 1);
	int bad = !n || fwrite(out, 1, n, f) != n || fflush(f) || fsync(fileno(f));
	_exit(bad || rename(t, p) ? 1 : 0);
}
pid_t input_pad_map(int i, const uint8_t *btn) { return map_write(i, btn, 0, 0); }
pid_t input_pad_wheel(int i, int range, int spring)
{
	dev_t_ *d = pad_of(i);
	if (!d || !d->wheel) return -1;
	d->pad->map.range = range; d->pad->map.spring = spring; wheel_tell(&s_pl[i]);
	return map_write(i, NULL, range, spring);
}
int input_shm(void) { return s_shm_ro; }
int input_pollfds(struct pollfd *p)
{
	int n = 0;
	if (s_nl >= 0) p[n++] = (struct pollfd){ s_nl, POLLIN, 0 };
	for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i]) p[n++] = (struct pollfd){ s_dev[i]->fd, POLLIN, 0 };
	return n;
}
void input_dispatch(const struct pollfd *p, int n)
{
	for (int k = 0; k < n; k++) if (p[k].revents) {
		if (p[k].fd == s_nl) { read_uevents(); continue; }
		for (int i = 0; i < MAX_DEVS; i++) if (s_dev[i] && s_dev[i]->fd == p[k].fd) { read_dev(i); break; }
	}
}
int input_tick(void)
{
	int64_t now = now_us(), next = -1;
	if (s_usb_check) { if (now >= s_usb_check) { s_usb_check = 0; usb_check(); } else next = s_usb_check - now; }
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (s_pl[i].chord && !s_pl[i].fired) {
		int64_t left = s_pl[i].chord + HOLD_US - now;
		if (left <= 0) refresh(i); else if (next < 0 || left < next) next = left;
	}
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (s_pl[i].shake_end) {
		player_t *p = &s_pl[i];
		if (!p->d || now >= p->shake_end) { p->shake = 0; p->shake_end = 0; wheel_tell(p); continue; }
		if (now >= p->shake_at) { p->shake = -p->shake; p->shake_at = now + SHAKE_US; wheel_tell(p); }
		int64_t left = (p->shake_at < p->shake_end ? p->shake_at : p->shake_end) - now; if (next < 0 || left < next) next = left;
	}
	if (s_press) { int64_t left = s_press_end - now; if (left <= 0) { s_press = 0; refresh(0); } else if (next < 0 || left < next) next = left; }
	int64_t up = move_up(now); if (up >= 0 && (next < 0 || up < next)) next = up;
	publish();
	return next < 0 ? -1 : next / 1000 + 1;
}
void input_focus(bool on)                                               /* off: the app sees everything let go */
{
	if (on == s_focus) return;
	s_focus = on; s_press = 0; if (on) s_app = true;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) { if (on) s_pl[i].mask = s_pl[i].raw; refresh(i); wheel_tell(&s_pl[i]); }
	if (!on) for (int u = 0; u < 256; u++) key_show(u, false);
	mouse_buttons(); publish();
}
void input_press(uint32_t b) { if (!s_focus || !b) return; s_press = b; s_press_end = now_us() + PRESS_US; refresh(0); publish(); }
void input_app_ended(void) { s_app = false; for (int i = 0; i < PAPP_MAX_PLAYERS; i++) s_pl[i].played = false; for (int i = 0; i < PAPP_MAX_PLAYERS; i++) s_pl[i].app = (wheel_t){ 0, -1, 0 }; for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (s_pl[i].d && s_pl[i].d->effect >= 0) input_rumble(i, 0, 0, 0); for (int i = 0; i < PAPP_MAX_PLAYERS; i++) wheel_tell(&s_pl[i]); input_focus(false); }
bool input_keyboard(void) { return s_st.keyboard; }
int input_pads(void) { int n = 0; for (int i = 0; i < PAPP_MAX_PLAYERS; i++) n += s_pl[i].d || s_pl[i].inj_on; return n; }

/* Input by command, for tests and DevLink: pad <1-4> <buttons, hex>|off [lx ly rx ry lt rt]; key <usage> 0|1; mouse <dx> <dy> <wheel> <buttons>; power */
int input_inject(int c, char **a)
{
	static dev_t_ *m;
	if (c >= 3 && !strcmp(a[0], "pad")) {
		int i = atoi(a[1]) - 1, v[6] = {0};
		if (i < 0 || i >= PAPP_MAX_PLAYERS) return -EINVAL;
		player_t *p = &s_pl[i]; bool on = strcmp(a[2], "off"), was = p->inj_on;
		for (int k = 0; k < 6 && k + 3 < c; k++) v[k] = atoi(a[k + 3]);
		p->inj_on = on; p->inj = (papp_gamepad_t){ .buttons = on ? strtoul(a[2], NULL, 16) : 0, .lx = v[0], .ly = v[1], .rx = v[2], .ry = v[3], .lt = v[4], .rt = v[5] };
		if (on != was && !p->d) event(on ? PAPP_EV_DEVICE_ADDED : PAPP_EV_DEVICE_REMOVED, i, 0, 0);
		refresh(i);
	} else if (c >= 3 && !strcmp(a[0], "key")) {
		int u = strtol(a[1], NULL, 0);
		if (u < 4 || u > 255) return -EINVAL;
		key(u, atoi(a[2]));
	} else if (c >= 5 && !strcmp(a[0], "mouse")) {
		if (!m) { int i = 0; while (i < MAX_DEVS && s_dev[i]) i++; if (i == MAX_DEVS || !(m = calloc(1, sizeof *m))) return -ENOSPC; m->fd = -1; m->num = -1; m->kinds = MOUSE; m->used = true; strcpy(m->name, "DevLink"); s_dev[i] = m; attached(); }
		if (s_focus) { s_st.dx += atoi(a[1]); s_st.dy += atoi(a[2]); s_st.wheel += atoi(a[3]); } else s_ui->mouse(atoi(a[1]), atoi(a[2]), atoi(a[3]), ~0u);
		m->mbtn = atoi(a[4]); mouse_buttons();
	} else if (c == 1 && !strcmp(a[0], "power")) { if (s_ui->power) s_ui->power(); }
	else return -EINVAL;
	publish();
	return 0;
}
void input_status(char *b, size_t n)
{
	size_t k = 0; b[0] = 0;
	for (int i = 0; i < PAPP_MAX_PLAYERS && k < n; i++) if (s_pl[i].d || s_pl[i].inj_on) k += snprintf(b + k, n - k, "player %d %s; ", i + 1, s_pl[i].d ? s_pl[i].d->name : "DevLink");
	if (k < n) snprintf(b + k, n - k, "keyboard %d mouse %d", s_st.keyboard, s_st.mouse);
}
