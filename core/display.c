/* What is on the screen: one picture, the app's or the launcher's own. Buffers go
 * wait (in order) -> pend (committed) -> cur (on the screen) -> released.
 * With swap interval 0 a new picture, once the GPU has finished it, replaces those that still wait. */
#include "core.h"
#include <stdlib.h>
#include <sys/mman.h>

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
enum { XR24 = FOURCC('X','R','2','4'), RG16 = FOURCC('R','G','1','6'), AR24 = FOURCC('A','R','2','4') };

int g_disp_w, g_disp_h, g_disp_hz;
unsigned long g_frames, g_replaced;
uint64_t g_present_us;
int64_t g_menu_asked, g_menu_us;
static const backend_t *be;
static fb_t *all;
typedef struct { fb_t *b; rect_t to; int fence, interval; int64_t asked_us; } show_t;
static show_t wait_[LX_MAX_BUFFERS + 1], pend, cur; static int waiting;

rect_t scale_rect(int w, int h, int scale, int max_up)
{
	int W = g_disp_w, H = g_disp_h; int64_t rw = w, rh = h;
	switch (scale) {
	case 1: {                                                     /* PAPP_SCALE_INTEGER */
		int f = W / w < H / h ? W / w : H / h;
		if (f >= 1) { rw = (int64_t)w * f; rh = (int64_t)h * f; break; }
	}	__attribute__((fallthrough));                         /* larger than the screen */
	default:                                                      /* PAPP_SCALE_FIT_ASPECT */
		if ((int64_t)w * H > (int64_t)h * W) { rw = W; rh = ((int64_t)h * W + w / 2) / w; } else { rh = H; rw = ((int64_t)w * H + h / 2) / h; }
		break;
	case 2: rw = W; rh = H; break;                                /* PAPP_SCALE_STRETCH */
	case 3: if (w > W || h > H) return scale_rect(w, h, 0, max_up); break;     /* PAPP_SCALE_NONE */
	}
	if (rw > (int64_t)w * max_up) rw = (int64_t)w * max_up;       /* lx-run doubles pixels before it comes to this */
	if (rh > (int64_t)h * max_up) rh = (int64_t)h * max_up;
	if (rw < 1) rw = 1;
	if (rh < 1) rh = 1;
	return (rect_t){ (W - rw) / 2, (H - rh) / 2, rw, rh };
}

/* The launcher's own pictures, drawn by ui.c in its own memory and copied here: two buffers each, so none is changed while it is shown */
static void queue(fb_t *b, rect_t to, int fence, int interval);
static void kick(void);
static fb_t own[2][2]; static rect_t stale[2][2]; static int newest[2]; static bool native;      /* native: this display does not scale */
static rect_t over_part; static int64_t over_since;
static fb_t *over_now, *over_cur, *over_want;             /* the menu's plane: in the last commit, on the screen, wanted. NULL = off */

static rect_t join(rect_t a, rect_t b)
{
	if (a.w <= 0) return b;
	if (b.w <= 0) return a;
	int x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y, r = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w, d = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
	return (rect_t){ x, y, r - x, d - y };
}
static bool own_busy(const fb_t *b) 
{
	if (b == cur.b || b == pend.b || b == over_cur || b == over_now || b == over_want) return true;
	for (int i = 0; i < waiting; i++) if (wait_[i].b == b) return true;
	return false;
}

static int own_alloc(int k, uint32_t w, uint32_t h)
{
	for (int i = 0; i < 2; i++) {
		own[k][i] = (fb_t){ .w = w, .h = h, .format = k == UI_MENU && !native ? AR24 : XR24 };
		if (be->alloc(&own[k][i])) return -1;
		stale[k][i] = (rect_t){ 0, 0, UI_W, UI_H };
	}
	return 0;
}

int display_init(const backend_t *b)
{
	be = b;
	int r = be->init(&g_disp_w, &g_disp_h, &g_disp_hz);
	if (r) return r;
	if (own_alloc(UI_HOME, UI_W, UI_H)) return -1;
	for (int i = 0; i < 2; i++) for (size_t k = 0; k < own[0][i].map_len / 4; k++) ((uint32_t *)own[0][i].map)[k] = 0x0B1630;
	display_home();
	if (!pend.b) {                                         /* no scaling here: the picture is made larger by hand */
		for (int i = 0; i < 2; i++) be->release(&own[UI_HOME][i]);
		native = true;
		if (own_alloc(UI_HOME, g_disp_w, g_disp_h)) return -1;
		display_home();
	}
	/* without a second plane there is no HOME menu, but what an app asks for is still shown: in place of its picture */
	if (native ? own_alloc(UI_MENU, g_disp_w, g_disp_h) : be->has_menu() && own_alloc(UI_MENU, UI_W, UI_H)) return -1;
	return pend.b ? 0 : -1;
}
bool display_has_menu(void) { return !native && own[UI_MENU][0].map != NULL; }

/* May a new picture be drawn now? For home: not once an app has shown its first */
bool display_ui_ready(int k)
{
	if (k == UI_HOME) {
		if ((cur.b && cur.b->from_app) || (pend.b && pend.b->from_app)) return false;
		for (int i = 0; i < waiting; i++) if (wait_[i].b->from_app) return false;
	}
	return !own_busy(&own[k][0]) || !own_busy(&own[k][1]);
}
void display_ui_frame(int k, const uint32_t *px, rect_t d)
{
	int i = own_busy(&own[k][0]); fb_t *b = &own[k][i];
	for (int n = 0; n < 2; n++) stale[k][n] = join(stale[k][n], d);
	d = stale[k][i]; stale[k][i] = (rect_t){0};
	if (native) for (uint32_t y = 0; y < b->h; y++) {
		uint32_t *o = (uint32_t *)(b->map + y * b->stride); const uint32_t *s = px + (size_t)(y * UI_H / b->h) * UI_W;
		if (k == UI_HOME) for (uint32_t x = 0; x < b->w; x++) o[x] = s[x * UI_W / b->w];
		else for (uint32_t x = 0; x < b->w; x++) { uint32_t c = s[x * UI_W / b->w], a = c >> 24; o[x] = ((c & 0xFF00FF) * a >> 8 & 0xFF00FF) | ((c & 0xFF00) * a >> 8 & 0xFF00); }
	} else for (int y = d.y; y < d.y + d.h; y++) {
		uint32_t *o = (uint32_t *)(b->map + (size_t)y * b->stride) + d.x; const uint32_t *s = px + (size_t)y * UI_W + d.x;
		if (k == UI_HOME) { memcpy(o, s, d.w * 4); continue; }
		for (int x = 0; x < d.w; x++) {                /* the display wants the colours multiplied by alpha */
			uint32_t c = s[x], a = c >> 24;
			if (a != 255) { uint32_t rb = (c & 0xFF00FF) * a + 0x800080, g = (c & 0xFF00) * a + 0x8000; rb = (rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF; g = (g + (g >> 8 & 0xFF00)) >> 8 & 0xFF00; c = a << 24 | rb | g; }
			o[x] = c;
		}
	}
	newest[k] = i;
	if (k == UI_HOME || native) queue(b, (rect_t){ 0, 0, g_disp_w, g_disp_h }, -1, 1); else { b->part = over_part; over_want = b; over_since = now_us(); kick(); }
}
void display_menu_off(void) { over_want = NULL; kick(); }
void display_menu_part(rect_t p) { over_part = p; }
void display_menu_due(void) { kick(); }
/* The same picture again takes the display for a refresh, and the app's next one would have to wait for it. */
static bool over_due(void)
{
	if (over_want == over_now) return false;
	return !(over_want && over_now && over_want->part.w && over_now->part.w && now_us() - over_since < 200000);
}

static bool in_use(const fb_t *b)
{
	for (int i = 0; i < waiting; i++) if (wait_[i].b == b) return true;
	return b == cur.b || b == pend.b;
}
static void sweep(void)
{
	for (fb_t **p = &all; *p;) {
		fb_t *b = *p;
		if (b->dropped && !in_use(b)) { *p = b->next; be->release(b); free(b); } else p = &b->next;
	}
}
static void unqueue(int i);
static void let_go(fb_t *b)
{
	if (b && b->from_app && !b->dropped && !in_use(b)) app_buffer_released(b->id, b->shown_us);
}

/* A picture is only given to the display once the GPU has finished it: a GPU that hangs must not hold up the menu */
static bool done(const show_t *s) { struct pollfd p = { s->fence, POLLIN, 0 }; return s->fence < 0 || poll(&p, 1, 0) != 0; }
int display_fence(struct pollfd *p)
{
	/* The one that kick() found unfinished. Not asked again here: it may have finished since, and then poll() must say so */
	int i = pend.b ? 1 : 0;
	*p = (struct pollfd){ waiting > i && (!i || !wait_[i].interval) ? wait_[i].fence : -1, POLLIN, 0 };
	return 1;
}
void display_fence_done(void) { kick(); }

static void kick(void)
{
	while (waiting > 1 && !wait_[1].interval && done(&wait_[1])) unqueue(0);      /* interval 0: the newest finished one wins */
	while (!pend.b) {
		/* interval 2 and more: the picture before it stays that long. The same one again counts the time */
		bool held = waiting && cur.b && cur.b->from_app && wait_[0].interval > 1 && now_us() - cur.b->shown_us < (wait_[0].interval * 100 - 125) * 10000LL / g_disp_hz;
		bool fresh = waiting && !held && done(&wait_[0]); show_t n = cur;             /* only the menu changes: the same picture again */
		if (!fresh && !held && !(cur.b && over_due())) break;
		if (fresh) { n = wait_[0]; memmove(wait_, wait_ + 1, --waiting * sizeof *wait_); } else n.fence = -1;
		int r = be->commit(n.b, n.to, n.fence, over_want);
		if (r && fresh && over_want && over_want->part.w && over_want != over_now) { over_want = over_now; r = be->commit(n.b, n.to, n.fence, over_want); }      /* rather no speed display than no picture */
		if (r == 0) { pend = n; over_now = over_want; }
		else if (held) wait_[0].interval = 1;             /* then it does not wait */
		else if (!fresh) { over_want = over_now; break; } /* no menu, then */
		else let_go(n.b);                                 /* the picture before it stays */
		if (n.fence >= 0) close(n.fence);
	}
	sweep();
}

void display_flipped(int64_t t)
{
	fb_t *old = cur.b; static bool any;
	if (!any) { any = true; ctl_first_picture(); }
	cur = pend; pend = (show_t){0};
	over_cur = over_now;
	if (over_cur && !over_cur->part.w && g_menu_asked) { g_menu_us = t - g_menu_asked; g_menu_asked = 0; }
	if (cur.b && old != cur.b) cur.b->shown_us = t;
	if (cur.b && old != cur.b && cur.b->from_app) { g_frames++; if (t > cur.asked_us) g_present_us += t - cur.asked_us; }
	if (old != cur.b) let_go(old);
	kick(); sweep();
}

static void unqueue(int i)
{
	show_t old = wait_[i];
	memmove(wait_ + i, wait_ + i + 1, (--waiting - i) * sizeof *wait_);
	if (old.fence >= 0) close(old.fence);
	if (old.b->from_app) g_replaced++;
	let_go(old.b);
}
static void queue(fb_t *b, rect_t to, int fence, int interval)
{
	for (int i = waiting; i-- > 0;) if (wait_[i].b->dropped) unqueue(i);      /* of a surface that is gone: only shown if nothing newer comes */
	if (waiting > LX_MAX_BUFFERS) unqueue(waiting - 1);       /* only an app that ignores RELEASED gets here */
	wait_[waiting++] = (show_t){ b, to, fence, interval, now_us() };
	kick();
}

void display_present(fb_t *b, int w, int h, int scale, int interval, int fence)
{
	int up = g_profile.max_upscale;
	rect_t r = scale_rect(w, h, scale, up * ((int)b->w / w > 1 ? (int)b->w / w : 1));
	queue(b, r, fence, interval);
}

void display_next_app(void)
{
	for (fb_t *b = all; b; b = b->next) b->dropped = true;
	while (waiting) unqueue(waiting - 1);
	over_want = NULL;
	kick();
	sweep();
}
void display_home(void)
{
	for (fb_t *b = all; b; b = b->next) b->dropped = true;
	while (waiting) unqueue(waiting - 1);
	over_want = NULL;
	fb_t *h = &own[UI_HOME][newest[UI_HOME]];
	if ((pend.b ? pend.b : cur.b) != h) queue(h, (rect_t){ 0, 0, g_disp_w, g_disp_h }, -1, 1);
	kick();
	sweep();
}

fb_t *display_add(uint32_t id, uint32_t w, uint32_t h, uint32_t stride, uint32_t offset, uint32_t format, int fd)
{
	uint32_t bpp = format == RG16 ? 2 : format == XR24 ? 4 : 0;
	if (!bpp || !w || !h || w > 4096 || h > 4096 || stride < w * bpp || stride > 32768 || offset || display_find(id)) { errno = EINVAL; return NULL; }
	fb_t *b = calloc(1, sizeof *b);
	if (!b) return NULL;
	*b = (fb_t){ .w = w, .h = h, .stride = stride, .offset = offset, .format = format, .id = id, .from_app = true };
	if (be->import(b, fd)) { int e = errno; free(b); errno = e; return NULL; }
	b->next = all; all = b;
	return b;
}
fb_t *display_find(uint32_t id)
{
	for (fb_t *b = all; b; b = b->next) if (b->id == id && !b->dropped) return b;
	return NULL;
}
int display_app_buffers(void) { int n = 0; for (fb_t *b = all; b; b = b->next) n++; return n; }
void display_drop(fb_t *b) { b->dropped = true; sweep(); }

bool display_app_visible(void) { return cur.b && cur.b->from_app && !cur.b->dropped; }
int  display_app_fd(void) { return be->app_fd(); }
int  display_pollfd(struct pollfd *p) { *p = (struct pollfd){ be->fd(), POLLIN, 0 }; return 1; }
void display_dispatch(void) { be->dispatch(); }

void display_close(void)
{
	while (all) { fb_t *b = all; all = b->next; be->release(b); free(b); }
	for (int k = 0; k < 2; k++) for (int i = 0; i < 2; i++) be->release(&own[k][i]);
	be->close();
}

static int shot_write(const fb_t *b, const uint8_t *menu, const char *path)
{
	uint32_t *o = calloc((size_t)g_disp_w * g_disp_h, 4);
	if (!o) return -1;
	for (int y = 0; y < cur.to.h; y++) {
		const uint8_t *s = b->map + b->offset + (size_t)((int64_t)y * b->h / cur.to.h) * b->stride;
		uint32_t *d = o + (size_t)(cur.to.y + y) * g_disp_w + cur.to.x;
		for (int x = 0; x < cur.to.w; x++) {
			int sx = (int64_t)x * b->w / cur.to.w;
			if (b->format == RG16) {
				uint32_t c = ((const uint16_t *)s)[sx], r = c >> 11, g = c >> 5 & 63, l = c & 31;
				d[x] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (l << 3 | l >> 2);
			} else d[x] = ((const uint32_t *)s)[sx];
		}
	}
	rect_t v = menu && over_cur->part.w ? over_cur->part : (rect_t){ 0, 0, UI_W, UI_H };
	for (int y = v.y * g_disp_h / UI_H; menu && y < (v.y + v.h) * g_disp_h / UI_H; y++) for (int x = v.x * g_disp_w / UI_W; x < (v.x + v.w) * g_disp_w / UI_W; x++) {
		uint32_t m = ((const uint32_t *)(menu + (size_t)(y * UI_H / g_disp_h) * over_cur->stride))[x * UI_W / g_disp_w], a = 255 - (m >> 24), *d = &o[(size_t)y * g_disp_w + x], c = 0;
		for (int k = 0; k < 24; k += 8) { uint32_t v = (m >> k & 255) + (*d >> k & 255) * a / 255; c |= (v > 255 ? 255 : v) << k; }
		*d = c;
	}
	int r = png_write(path, o, g_disp_w, g_disp_h);
	free(o);
	return r;
}

/* Copies the picture and leaves the slow part to a child process: writing the PNG here would hold up the app's frames. */
pid_t display_shot(const char *path, bool with_menu)
{
	fb_t *b = cur.b, c;
	if (!b || !b->map) { errno = ENODATA; return -1; }
	size_t len = (size_t)b->stride * b->h; uint8_t *copy = malloc(len);
	if (!copy) return -1;
	memcpy(copy, b->map + b->offset, len);
	uint8_t *menu = with_menu && over_cur ? malloc((size_t)over_cur->stride * UI_H) : NULL;
	if (menu) memcpy(menu, over_cur->map, (size_t)over_cur->stride * UI_H);
	pid_t p = fork();
	if (!p) { c = *b; c.map = copy; c.offset = 0; _exit(shot_write(&c, menu, path) ? 1 : 0); }
	free(copy); free(menu);
	return p;
}
