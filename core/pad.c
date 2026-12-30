/* See pad.h. The orders and rules for pads nobody knows by model are the P4 Launcher's (lx_pad_decode.c, lx_padmap.c),
 * so its gamepads.txt works here unchanged. */
#define _GNU_SOURCE
#include "pad.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { X = PAPP_AXIS_X, Y = PAPP_AXIS_Y, Z = PAPP_AXIS_Z, RX = PAPP_AXIS_RX, RY = PAPP_AXIS_RY, RZ = PAPP_AXIS_RZ, SLIDER = PAPP_AXIS_SLIDER,
	RUDDER = PAPP_AXIS_RUDDER, WHEEL = PAPP_AXIS_WHEEL, ACCEL = PAPP_AXIS_ACCEL, BRAKE = PAPP_AXIS_BRAKE };
/* ABS_X.. ABS_BRAKE. The kernel gives sliders and throttles one code */
static const uint8_t k_role[11] = { X, Y, Z, RX, RY, RZ, SLIDER, RUDDER, WHEEL, ACCEL, BRAKE };
static int role_code(int r) { for (int i = 0; i < 11; i++) if (k_role[i] == r) return i; return -1; }
static bool has(const pad_t *p, int role) { int c = role_code(role); return c >= 0 && bit_get(p->abs, c); }

bool pad_is_pad(const pad_t *p)
{
	bool btn = false;
	for (int c = BTN_JOYSTICK; c < BTN_DIGI; c++) btn |= bit_get(p->key, c);
	for (int c = BTN_WHEEL; c <= BTN_GEAR_UP; c++) btn |= bit_get(p->key, c);
	return btn && !bit_get(p->key, BTN_TOUCH) && !bit_get(p->key, BTN_TOOL_FINGER) && (bit_get(p->abs, ABS_X) || bit_get(p->abs, ABS_HAT0X) || bit_get(p->abs, ABS_Z) || bit_get(p->key, BTN_DPAD_UP) || bit_get(p->abs, ABS_WHEEL));
}

/* Button number of a device whose driver only counts them, from 0; -1 = none */
static int number(int c)
{
	if (c >= BTN_JOYSTICK && c < BTN_JOYSTICK + 16) return c - BTN_JOYSTICK;
	if (c >= BTN_GAMEPAD && c < BTN_GAMEPAD + 16) return c - BTN_GAMEPAD;
	if (c >= BTN_TRIGGER_HAPPY && c < BTN_TRIGGER_HAPPY + 16) return c - BTN_TRIGGER_HAPPY + 16;
	return -1;
}
static uint32_t named(const pad_t *p, int c)
{
	switch (c) {
	case BTN_SOUTH: return PAPP_BTN_A;
	case BTN_EAST:  return PAPP_BTN_B;
	/* The kernel's own rule: NORTH is the top one. xpad and hid-microsoft go by the letter X instead, which is the left one */
	case BTN_NORTH: return p->xbox_names ? PAPP_BTN_X : PAPP_BTN_Y;
	case BTN_WEST:  return p->xbox_names ? PAPP_BTN_Y : PAPP_BTN_X;
	case BTN_TL: return PAPP_BTN_L1;     case BTN_TR: return PAPP_BTN_R1;
	case BTN_TL2: return PAPP_BTN_L2;    case BTN_TR2: return PAPP_BTN_R2;
	case BTN_SELECT: return PAPP_BTN_SELECT; case BTN_START: return PAPP_BTN_START;
	case BTN_THUMBL: return PAPP_BTN_L3; case BTN_THUMBR: return PAPP_BTN_R3;
	case BTN_MODE: return PAPP_BTN_HOME; case BTN_Z: case KEY_RECORD: return PAPP_BTN_MISC;
	case BTN_DPAD_UP: return PAPP_BTN_UP;     case BTN_DPAD_DOWN: return PAPP_BTN_DOWN;
	case BTN_DPAD_LEFT: return PAPP_BTN_LEFT; case BTN_DPAD_RIGHT: return PAPP_BTN_RIGHT;
	}
	return 0;
}

void pad_setup(pad_t *p)
{
	static const char *const by_name[] = { "xpad", "microsoft", "playstation", "sony", "nintendo", "xpadneo", "steam", "" };
	p->by_name = false;
	for (size_t i = 0; i < sizeof by_name / sizeof *by_name; i++) if (!strcmp(p->driver, by_name[i])) p->by_name = true;
	if (!*p->driver && bit_get(p->key, BTN_JOYSTICK) && !bit_get(p->key, BTN_GAMEPAD)) p->by_name = false;      /* a joystick or wheel without a driver: its buttons have numbers only */
	p->xbox_names = !strcmp(p->driver, "xpad") || !strcmp(p->driver, "microsoft") || !strcmp(p->driver, "xpadneo") || (!*p->driver && (strcasestr(p->name, "x-box") || strcasestr(p->name, "xbox")));
	padmap_clear(&p->map);
	p->nbuttons = 0;
	for (int c = BTN_JOYSTICK; c < KEY_CNT; c++) if (bit_get(p->key, c) && number(c) >= p->nbuttons) p->nbuttons = number(c) + 1;

	bool stick = !bit_get(p->key, BTN_GAMEPAD), x = has(p, X), y = has(p, Y), z = has(p, Z), rx = has(p, RX), ry = has(p, RY), rz = has(p, RZ);
	p->kind = PAPP_PAD_GAMEPAD;
	if (p->by_name) return;
	if (has(p, WHEEL)) p->kind = PAPP_PAD_WHEEL;
	else if (has(p, ACCEL) || has(p, BRAKE)) p->kind = x && y && ((z && rz) || (rx && ry) || !stick) ? PAPP_PAD_GAMEPAD : PAPP_PAD_WHEEL;
	else if (!stick) return;
	else if (x && y && (has(p, SLIDER) || has(p, RUDDER))) p->kind = PAPP_PAD_FLIGHTSTICK;
	else if (!(x && y) && (has(p, SLIDER) || z)) p->kind = PAPP_PAD_THROTTLE;
	else if (x && y && !rx && !ry && z != rz) p->kind = PAPP_PAD_FLIGHTSTICK;      /* Z alone: a throttle; Rz alone: it twists */
}

void pad_event(pad_t *p, int type, int code, int v)
{
	if (type == EV_KEY) {
		uint32_t b; int n;
		if (p->by_name) b = named(p, code); else b = (n = number(code)) >= 0 ? 1u << n : 0;
		if (v) p->b |= b; else p->b &= ~b;
	} else if (type == EV_ABS && code < 11) {
		const struct input_absinfo *i = &p->info[code];
		int64_t span = (int64_t)i->maximum - i->minimum;
		if (span <= 0) return;
		int64_t a = ((int64_t)v - i->minimum) * 65535 / span - 32768;
		/* a stick whose middle has no number of its own (0..255) rests on the upper of the two */
		if (span < 1024 && (span & 1) && v == i->minimum + span / 2 + 1) a = 0;
		p->axis[k_role[code]] = a < -32768 ? -32768 : a > 32767 ? 32767 : a;
	} else if (type == EV_ABS && code == ABS_HAT0X) p->hx = v < 0 ? -1 : v > 0;
	else if (type == EV_ABS && code == ABS_HAT0Y) p->hy = v < 0 ? -1 : v > 0;
}

static uint16_t trig(int16_t v, bool inv) { return inv ? 32767 - v : v + 32768; }
static uint32_t dpad(int x, int y) { return (y < 0 ? PAPP_BTN_UP : y > 0 ? PAPP_BTN_DOWN : 0) | (x < 0 ? PAPP_BTN_LEFT : x > 0 ? PAPP_BTN_RIGHT : 0); }
static uint32_t stick_dpad(const pad_t *p) { return dpad(p->axis[X] < -16000 ? -1 : p->axis[X] > 16000, p->axis[Y] < -16000 ? -1 : p->axis[Y] > 16000); }

void pad_view(const pad_t *p, papp_gamepad_t *g, papp_joystick_t *j)
{
	static const uint32_t pads[] = { PAPP_BTN_X, PAPP_BTN_A, PAPP_BTN_B, PAPP_BTN_Y, PAPP_BTN_L1, PAPP_BTN_R1, PAPP_BTN_L2, PAPP_BTN_R2, PAPP_BTN_SELECT, PAPP_BTN_START, PAPP_BTN_L3, PAPP_BTN_R3, PAPP_BTN_HOME, PAPP_BTN_MISC, 1u << 14 };      /* the 15th means something only if a line says BIT14= */
	static const uint32_t sticks[] = { PAPP_BTN_A, PAPP_BTN_B, PAPP_BTN_X, PAPP_BTN_Y, PAPP_BTN_L1, PAPP_BTN_R1, PAPP_BTN_L2, PAPP_BTN_R2, PAPP_BTN_SELECT, PAPP_BTN_START, PAPP_BTN_L3, PAPP_BTN_R3, PAPP_BTN_MISC };
	const int16_t *a = p->axis; bool hat = bit_get(p->abs, ABS_HAT0X);
	uint32_t b = dpad(p->hx, p->hy);
	g->lx = g->ly = g->rx = g->ry = 0; g->lt = g->rt = 0;
	if (p->by_name) {
		b |= p->b;
		g->lx = a[X]; g->ly = a[Y]; g->rx = a[RX]; g->ry = a[RY];
		g->lt = has(p, Z) ? trig(a[Z], false) : b & PAPP_BTN_L2 ? 65535 : 0;
		g->rt = has(p, RZ) ? trig(a[RZ], false) : b & PAPP_BTN_R2 ? 65535 : 0;
		if (g->lt > 0x8080) b |= PAPP_BTN_L2;                 /* triggers are buttons too */
		if (g->rt > 0x8080) b |= PAPP_BTN_R2;
	} else {
		bool pad = p->kind == PAPP_PAD_GAMEPAD || p->kind == PAPP_PAD_WHEEL;
		for (int i = 0; i < (p->kind == PAPP_PAD_GAMEPAD ? 15 : pad ? 14 : 13); i++) if (p->b >> i & 1) b |= (pad ? pads : sticks)[i];
		if (p->kind == PAPP_PAD_FLIGHTSTICK || p->kind == PAPP_PAD_THROTTLE) {
			int t = has(p, SLIDER) ? SLIDER : has(p, Z) ? Z : -1; bool fs = p->kind == PAPP_PAD_FLIGHTSTICK;
			g->lx = a[fs ? X : RX]; g->ly = a[fs ? Y : RY]; g->rx = a[has(p, RZ) ? RZ : RUDDER];
			if (t >= 0) { g->ry = a[t]; g->rt = trig(a[t], true); }          /* pushed forward = low = up = full */
			if (fs && !hat) b |= stick_dpad(p);
		} else if (p->kind == PAPP_PAD_WHEEL) {
			int s = has(p, WHEEL) ? WHEEL : X;
			g->lx = a[s]; if (s != X) g->ly = a[Y];
			if (has(p, ACCEL)) g->rt = trig(a[ACCEL], false); else if (has(p, RZ)) g->rt = trig(a[RZ], true);
			if (has(p, BRAKE)) g->lt = trig(a[BRAKE], false); else if (s == X && has(p, Y) && has(p, RZ)) g->lt = trig(a[Y], true); else if (has(p, Z)) g->lt = trig(a[Z], true);
		} else {
			bool zrz = has(p, Z) && has(p, RZ), t = zrz && has(p, RX) && has(p, RY);
			if (!hat) b |= stick_dpad(p);
			g->lx = a[X]; g->ly = a[Y]; g->rx = a[zrz ? Z : RX]; g->ry = a[zrz ? RZ : RY];
			g->lt = has(p, BRAKE) ? trig(a[BRAKE], false) : t ? trig(a[RX], false) : 0;
			g->rt = has(p, ACCEL) ? trig(a[ACCEL], false) : t ? trig(a[RY], false) : 0;
		}
	}
	for (int i = 0; i < p->map.naxis; i++) {
		int r = p->map.axis[i].role;
		if (!has(p, r)) continue;
		int16_t v = a[r]; if (p->map.axis[i].inv) v = v == -32768 ? 32767 : -v;
		switch (p->map.axis[i].to) { case 0: g->lx = v; break; case 1: g->ly = v; break; case 2: g->rx = v; break; case 3: g->ry = v; break;
			case 4: g->lt = trig(a[r], p->map.axis[i].inv); break; case 5: g->rt = trig(a[r], p->map.axis[i].inv); break; }
	}
	g->buttons = b;

	memset(j, 0, offsetof(papp_joystick_t, name));
	j->kind = p->kind; j->hat[0] = j->hat[1] = -1;
	if (p->by_name) {
		static const uint8_t role[6] = { X, Y, RX, RY, PAPP_AXIS_LT, PAPP_AXIS_RT };
		int16_t v[6] = { g->lx, g->ly, g->rx, g->ry, g->lt - 32768, g->rt - 32768 };
		j->naxes = 6; j->nbuttons = 20; j->buttons = b; j->flags = PAPP_JOY_STD_BUTTONS;
		memcpy(j->role, role, 6); memcpy(j->axis, v, sizeof v);
	} else {
		for (int r = 0; r < PAD_ROLES && j->naxes < PAPP_JOY_AXES; r++) if (has(p, r)) { j->role[j->naxes] = r; j->axis[j->naxes++] = a[r]; }
		static const int8_t dir[3][3] = { { 7, 0, 1 }, { 6, -1, 2 }, { 5, 4, 3 } };
		j->nbuttons = p->nbuttons; j->buttons = p->b;
		if (hat) { j->nhats = 1; j->hat[0] = dir[p->hy + 1][p->hx + 1]; }
	}
}

uint32_t pad_mapped(const pad_t *p, uint32_t b)
{
	uint32_t o = 0;
	for (int i = 0; i < PAD_MAP_BITS; i++) if (b >> i & 1 && p->map.btn[i] < 32) o |= 1u << p->map.btn[i];
	return o & ~(3u << 14);                                       /* no such buttons for an app */
}
void padmap_late(padmap_t *own, const padmap_t *shared)
{
	uint8_t to = shared->btn[14];
	if (own->btn[14] != 14 || to >= PAD_MAP_BITS || to == 14) return;
	for (int i = 0; i < PAD_MAP_BITS; i++) if (own->btn[i] == to && i != 14) return;
	own->btn[14] = to;
}

/* -- gamepads.txt: VID:PID, then <button it reports>=<button it should be>, kind=, <axis>=[-]<stick>; # name -- */
static int find(const char *const *t, int n, const char *s, size_t len) { for (int i = 0; i < n; i++) if (t[i] && strlen(t[i]) == len && !strncasecmp(t[i], s, len)) return i; return -1; }
static const char *const btn[PAD_MAP_BITS] = { "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "SELECT", "START", "L3", "R3", "HOME", "MISC", "BIT14", "BIT15", "UP", "DOWN", "LEFT", "RIGHT" };
void padmap_clear(padmap_t *m) { m->kind = -1; m->naxis = 0; m->range = 0; m->spring = -1; for (int i = 0; i < PAD_MAP_BITS; i++) m->btn[i] = i; }
bool padmap_line(const char *l, uint16_t vid, uint16_t pid, padmap_t *m)
{
	static const char *const axis[PAD_ROLES] = { "X", "Y", "Z", "RX", "RY", "RZ", "SLIDER", "DIAL", "WHEEL", "THROTTLE", "RUDDER", "STEERING", "ACCEL", "BRAKE", "SLIDER2" };
	static const char *const stick[] = { "LX", "LY", "RX", "RY", "LT", "RT" }, *const kind[] = { "gamepad", "flightstick", "throttle", "wheel", NULL, NULL, "arcade" };
	unsigned v, p; int used = 0;
	if (sscanf(l, " %4x:%4x%n", &v, &p, &used) != 2 || v != vid || p != pid) return false;
	padmap_clear(m);
	for (const char *s = l + used;;) {
		while (*s == ' ' || *s == '\t') s++;
		if (!*s || *s == '#' || *s == '\r' || *s == '\n') return true;
		const char *e = s; while (*e && !isspace((unsigned char)*e) && *e != '#') e++;
		const char *eq = memchr(s, '=', e - s);
		if (eq) {
			const char *w = eq + 1; size_t kn = eq - s, vn = e - w; bool none = vn == 1 && *w == '-', inv = !none && *w == '-';
			int from = find(btn, PAD_MAP_BITS, s, kn), to = none ? 0xFF : find(btn, PAD_MAP_BITS, w, vn), a = find(axis, PAD_ROLES, s, kn), st = none ? 0xFF : find(stick, 6, w + inv, vn - inv);
			if (from >= 0 && to >= 0) m->btn[from] = to;             /* X and Y are buttons and axes: the value decides */
			else if (kn == 4 && !strncasecmp(s, "kind", 4)) m->kind = find(kind, 7, w, vn);
			else if (kn == 5 && !strncasecmp(s, "range", 5)) { int r = atoi(w); m->range = r <= 0 ? 0 : r < 40 ? 40 : r > 900 ? 900 : r; }
			else if (kn == 6 && !strncasecmp(s, "spring", 6)) { int r = atoi(w); m->spring = r < 0 ? 0 : r > 100 ? 100 : r; }
			else if (a >= 0 && st >= 0 && m->naxis < 8) {
				if (a == PAPP_AXIS_THROTTLE) a = SLIDER;         /* one code in the kernel, see k_role */
				if (a == PAPP_AXIS_DIAL) a = RUDDER;
				if (a == PAPP_AXIS_STEERING) a = WHEEL;
				m->axis[m->naxis].role = a; m->axis[m->naxis].to = st; m->axis[m->naxis++].inv = inv;
			}
		}
		s = e;
	}
}

/* What a line says besides buttons, as text */
static void others(const char *s, char *out, size_t cap)
{
	size_t n = 0; out[0] = 0;
	while (*s == ' ' || *s == '\t') s++;
	while (*s && !isspace((unsigned char)*s)) s++;                    /* VID:PID */
	for (;;) {
		while (*s == ' ' || *s == '\t') s++;
		if (!*s || *s == '#' || *s == '\r' || *s == '\n') return;
		const char *e = s; while (*e && !isspace((unsigned char)*e) && *e != '#') e++;
		const char *eq = memchr(s, '=', e - s);
		bool button = eq && find(btn, PAD_MAP_BITS, s, eq - s) >= 0 && ((e - eq == 2 && eq[1] == '-') || find(btn, PAD_MAP_BITS, eq + 1, e - eq - 1) >= 0);
		if (eq && !button && n + (e - s) + 2 < cap) n += snprintf(out + n, cap - n, " %.*s", (int)(e - s), s);
		s = e;
	}
}
static const char *next_line(const char *l) { const char *e = strchr(l, '\n'); return e ? e + 1 : l + strlen(l); }
size_t padmap_save(const char *old, const char *shared, uint16_t vid, uint16_t pid, const char *name, const uint8_t *map, char *out, size_t cap)
{
	padmap_t m; char mine[160] = "", db[160] = ""; bool had = false; size_t n = 0;
	for (const char *l = shared; *l; l = next_line(l)) if (padmap_line(l, vid, pid, &m)) { others(l, db, sizeof db); break; }
#define ADD(...) do { int put_ = snprintf(out + n, cap - n, __VA_ARGS__); if (put_ < 0 || (size_t)put_ >= cap - n) return 0; n += put_; } while (0)
	if (!*old) ADD("# Your controller mappings (Settings -> Controller). They win over gamepads.txt.\n");
	for (const char *l = old; *l; l = next_line(l)) {
		if (!padmap_line(l, vid, pid, &m)) { size_t k = next_line(l) - l; ADD("%.*s", (int)k, l); if (l[k - 1] != '\n') ADD("\n"); }
		else if (!had) { others(l, mine, sizeof mine); had = true; }
	}
	if (!had) strcpy(mine, db);
	if (map || strcmp(mine, db)) {                                      /* without buttons and with nothing of its own, a line would only hide the shared one */
		ADD("%04X:%04X ", vid, pid);
		for (int i = 0; map && i < PAD_MAP_BITS; i++) if (map[i] != i) ADD(" %s=%s", btn[i], map[i] < PAD_MAP_BITS ? btn[map[i]] : "-");
		ADD("%s  # ", mine);
		for (const char *c = *name ? name : "unnamed controller"; *c; c++) ADD("%c", (unsigned char)*c < 32 ? ' ' : *c);
		ADD("\n");
	}
	return n;
}

size_t padmap_wheel(const char *old, const char *shared, uint16_t vid, uint16_t pid, const char *name, int range, int spring, char *out, size_t cap)
{
	const char *line = NULL; padmap_t m; size_t n = 0, used = 0;
	for (const char *l = old; *l; l = next_line(l)) if (padmap_line(l, vid, pid, &m)) { line = l; break; }
	for (const char *l = shared; *l && !line; l = next_line(l)) if (padmap_line(l, vid, pid, &m)) { line = l; break; }
	if (!*old) ADD("# Your controller mappings (Settings -> Controller). They win over gamepads.txt.\n");
	for (const char *l = old; *l; l = next_line(l)) if (!padmap_line(l, vid, pid, &m)) { size_t k = next_line(l) - l; ADD("%.*s", (int)k, l); if (l[k - 1] != '\n') ADD("\n"); }
	ADD("%04X:%04X ", vid, pid);
	for (const char *s = line ? line : ""; *s && *s != '#' && *s != '\r' && *s != '\n'; s += used) {          /* its words but the two */
		while (*s == ' ' || *s == '\t') s++;
		used = strcspn(s, " \t#\r\n");
		if (used && s != line + strspn(line, " \t") && strncasecmp(s, "range=", 6) && strncasecmp(s, "spring=", 7)) ADD(" %.*s", (int)used, s);
	}
	ADD(" range=%d spring=%d  # ", range, spring);
	for (const char *c = *name ? name : "unnamed controller"; *c; c++) ADD("%c", (unsigned char)*c < 32 ? ' ' : *c);
	ADD("\n");
	return n;
}

wheel_t pad_wheel(const padmap_t *m, wheel_t a, int shake)
{
	int pct = m->spring < 0 ? 25 : m->spring, gain = pct ? 50 + pct * 2 : 0;       /* light: as asked; medium 1.5 times, strong twice that; off: none */
	int64_t s = a.spring >= 0 ? (int64_t)a.spring * gain / 100 : pct * 65535 / 100, f = (int64_t)a.force * gain / 100 + (int64_t)shake * gain / 100;
	return (wheel_t){ .range = a.range ? a.range : m->range ? m->range : 900, .spring = s > 65535 ? 65535 : s, .force = f > 32767 ? 32767 : f < -32767 ? -32767 : f };
}

/* -- keys: HID usage -> evdev code, as the kernel's hid-input has it -- */
static const uint8_t k_keys[0x74] = {
	0, 0, 0, 0, 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44, 2, 3,
	4, 5, 6, 7, 8, 9, 10, 11, 28, 1, 14, 15, 57, 12, 13, 26, 27, 43, 0, 39, 40, 41, 51, 52, 53, 58, 59, 60, 61, 62, 63, 64,
	65, 66, 67, 68, 87, 88, 99, 70, 119, 110, 102, 104, 111, 107, 109, 106, 105, 108, 103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71,
	72, 73, 82, 83, 86, 127, 116, 117, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194 };
static const uint8_t k_mods[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };
uint8_t key_usage(int code)
{
	if (code <= 0 || code > 255) return 0;
	for (int i = 0; i < 8; i++) if (k_mods[i] == code) return 0xE0 + i;
	for (int i = 4; i < 0x74; i++) if (k_keys[i] == code) return i;
	return 0;
}
uint16_t key_text(uint8_t u, uint16_t mods)
{
	static const char plain[] = "abcdefghijklmnopqrstuvwxyz1234567890\r\x1b\b\t -=[]\\#;'`,./", shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\r\x1b\b\t _+{}|~:\"~<>?";
	return u >= 4 && u < 4 + sizeof plain - 1 ? (uint8_t)(mods & (PAPP_MOD_LSHIFT | PAPP_MOD_RSHIFT) ? shifted : plain)[u - 4] : 0;
}

int pad_first(const bool *here, const bool *played, int n, bool app, int64_t gone, int *ms)
{
	int only = -1;
	if (here[0]) return -1;
	for (int i = 1; i < n; i++) if (here[i]) { if (only >= 0) return -1; only = i; }
	*ms = only >= 0 && app && played[only] && gone < PAD_BACK_MS ? PAD_BACK_MS - (int)gone : 0;
	return only;
}
