/* For a game that is played by touch only, on a board without a touch screen: a cross on the picture, moved with the D-pad, the left
 * stick or a mouse; A or a click taps there. PAD_TOUCH_ON (games.py): when it is there, in the words of the function that calls
 * papp_disp_touch(). Outside of that the game's own buttons are enough, and A must not press what the cross happens to be on. */
#pragma once
#include "game.h"
#include <string.h>
static struct { float x, y, v; int w, h, stride; uint32_t was; bool on; uint16_t *px; } s_pt;

static papp_surface_t *pad_touch_create(const papp_surface_cfg_t *c)
{
	s_pt.w = c->width; s_pt.h = c->height; s_pt.x = c->width / 2; s_pt.y = c->height / 2;
	return e3d_gl_surface_create(c);
}
static int pad_touch_read(papp_surface_t *s, papp_touch_point_t *p, int max, bool on)
{
	papp_gamepad_t g; papp_mouse_t m; int n = e3d_gl_touch(s, p, max);
	memset(&g, 0, sizeof g); memset(&m, 0, sizeof m); papp_input_gamepad(0, &g); papp_input_mouse(&m);
	uint32_t press = g.buttons & ~s_pt.was; s_pt.was = g.buttons;
	bool fresh = on && !s_pt.on; s_pt.on = on;
	if (!on) return n;
	float dx = !!(g.buttons & PAPP_BTN_RIGHT) - !!(g.buttons & PAPP_BTN_LEFT), dy = !!(g.buttons & PAPP_BTN_DOWN) - !!(g.buttons & PAPP_BTN_UP);
	bool keys = dx != 0 || dy != 0;
	if (!keys) { if (g.lx > 5000 || g.lx < -5000) dx = g.lx / 32767.f; if (g.ly > 5000 || g.ly < -5000) dy = g.ly / 32767.f; }
	s_pt.v = !keys ? 1.f : s_pt.v < 0.4f ? 0.4f : s_pt.v < 1.f ? s_pt.v + 0.06f : 1.f;       /* a short press is a small step */
	float step = s_pt.w / 60.f * s_pt.v; if (!keys && dx == 0 && dy == 0) s_pt.v = 0;
	s_pt.x += dx * step + m.dx * 0.5f; s_pt.y += dy * step + m.dy * 0.5f;
	if (s_pt.x < 0) s_pt.x = 0;
	if (s_pt.x > s_pt.w - 1) s_pt.x = s_pt.w - 1;
	if (s_pt.y < 0) s_pt.y = 0;
	if (s_pt.y > s_pt.h - 1) s_pt.y = s_pt.h - 1;
	if (n > 0 || fresh || max < 1 || !((press & PAPP_BTN_A) || (m.clicks & PAPP_MOUSE_LEFT))) return n;
	memset(p, 0, sizeof *p); p->x = (int)s_pt.x; p->y = (int)s_pt.y;
	return 1;
}
static void *pad_touch_lock(papp_surface_t *s, int *stride) { int n = 0; s_pt.px = e3d_gl_lock(s, &n); s_pt.stride = n; if (stride) *stride = n; return s_pt.px; }
static int pad_touch_present(papp_surface_t *s)
{
	for (int d = -9; s_pt.on && s_pt.px && d <= 9; d++) for (int k = -2; k <= 2; k++) {
		if (d > -3 && d < 3) continue;                          /* open in the middle; white with a black edge */
		uint16_t c = k > -2 && k < 2 && d > -9 && d < 9 ? 0xffff : 0x0000; int x = (int)s_pt.x, y = (int)s_pt.y;
		if (x + d >= 0 && x + d < s_pt.w && y + k >= 0 && y + k < s_pt.h) s_pt.px[(y + k) * s_pt.stride + x + d] = c;
		if (x + k >= 0 && x + k < s_pt.w && y + d >= 0 && y + d < s_pt.h) s_pt.px[(y + d) * s_pt.stride + x + k] = c;
	}
	return e3d_gl_present(s);
}
#undef papp_disp_surface_create
#undef papp_disp_touch
#undef papp_disp_lock
#undef papp_disp_present
#define papp_disp_surface_create     pad_touch_create
#define papp_disp_touch(s, p, max)   pad_touch_read(s, p, max, PAD_TOUCH_ON)
#define papp_disp_lock               pad_touch_lock
#define papp_disp_present            pad_touch_present
