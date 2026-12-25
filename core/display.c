/* What is on the screen: one picture, the app's or the launcher's own. Buffers go
 * wait (in order) -> pend (committed) -> cur (on the screen) -> released.
 * With swap interval 0 a new picture replaces the last waiting one instead of queueing behind it. */
#include "core.h"
#include <stdlib.h>
#include <sys/mman.h>
#include "papp/fonts/ui_fonts.h"

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
enum { XR24 = FOURCC('X','R','2','4'), RG16 = FOURCC('R','G','1','6') };

int g_disp_w, g_disp_h, g_disp_hz;
unsigned long g_frames, g_replaced;
uint64_t g_present_us;
static const backend_t *be;
static fb_t *all, home;
typedef struct { fb_t *b; rect_t to; int fence; int64_t asked_us; } show_t;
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

const char *g_home_text;
static void queue(fb_t *b, rect_t to, int fence);
static void draw_text(const cf_font_t *f, const char *s, int y0, uint32_t col)      /* one line, in the middle */
{
	int w = 0, x0;
	for (const char *c = s; *c; c++) if (*c >= 32 && *c - 32 < f->n) w += f->g[*c - 32].adv;
	x0 = ((int)home.w - w) / 2;
	for (const char *c = s; *c; c++) {
		if (*c < 32 || *c - 32 >= f->n) continue;
		const cf_glyph_t *g = &f->g[*c - 32];
		for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) {
			int X = x0 + g->x + x, Y = y0 + g->y + y; uint32_t a = f->px[g->off + y * ((g->w + 1) / 2) + x / 2];
			a = x & 1 ? a & 15 : a >> 4;
			if (!a || X < 0 || Y < 0 || X >= (int)home.w || Y >= (int)home.h) continue;
			uint32_t *p = (uint32_t *)(home.map + (size_t)Y * home.stride) + X, o = 0;
			for (int k = 0; k < 24; k += 8) o |= (((*p >> k & 255) * (15 - a) + (col >> k & 255) * a) / 15) << k;
			*p = o;
		}
		x0 += g->adv;
	}
}

static void draw_home(void)          /* Phase 3 brings the real one */
{
	for (uint32_t y = 0; y < home.h; y++) {
		uint32_t *p = (uint32_t *)(home.map + y * home.stride), c = 0x101828 + (y * 24 / home.h) * 0x010101;
		for (uint32_t x = 0; x < home.w; x++) p[x] = c;
	}
	uint32_t s = home.h / 12, x0 = home.w / 2 - s * 2, y0 = home.h / 2 - s;
	static const uint32_t col[4] = { 0x2F80ED, 0x27AE60, 0xF2994A, 0xEB5757 };
	for (int i = 0; i < 4; i++)
		for (uint32_t y = s / 8; y < s * 7 / 8; y++) {
			uint32_t *p = (uint32_t *)(home.map + (y0 + y) * home.stride);
			for (uint32_t x = s / 8; x < s * 7 / 8; x++) p[x0 + i * s + x] = col[i];
		}
	FILE *f = g_home_text ? fopen(g_home_text, "re") : NULL; char l[100];
	for (int i = 0; f && i < 6 && fgets(l, sizeof l, f); i++) { l[strcspn(l, "\n")] = 0; draw_text(i ? &F_MED : &F_LARGE, l, home.h * 2 / 3 + (i ? 30 + i * 44 : 0), i ? 0xA0AEC0 : 0xFFFFFF); }
	if (f) fclose(f);
}
void display_home_changed(void)
{
	draw_home();
	if (!waiting && !pend.b && cur.b == &home) queue(&home, (rect_t){ 0, 0, home.w, home.h }, -1);      /* some displays only look at a buffer when told */
}

int display_init(const backend_t *b)
{
	be = b;
	int r = be->init(&g_disp_w, &g_disp_h, &g_disp_hz);
	if (r) return r;
	home = (fb_t){ .w = g_disp_w, .h = g_disp_h, .format = XR24 };
	if (be->alloc(&home)) return -1;
	draw_home();
	display_home();
	return pend.b ? 0 : -1;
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
static void let_go(fb_t *b)
{
	if (b && b->from_app && !b->dropped && !in_use(b)) app_buffer_released(b->id, b->shown_us);
}

static void kick(void)
{
	while (waiting && !pend.b) {
		show_t n = wait_[0]; memmove(wait_, wait_ + 1, --waiting * sizeof *wait_);
		if (be->commit(n.b, n.to, n.fence) == 0) pend = n;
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
	if (cur.b) cur.b->shown_us = t;
	if (cur.b && cur.b->from_app) { g_frames++; if (t > cur.asked_us) g_present_us += t - cur.asked_us; }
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
static void queue(fb_t *b, rect_t to, int fence)
{
	for (int i = waiting; i-- > 0;) if (wait_[i].b->dropped) unqueue(i);      /* of a surface that is gone: only shown if nothing newer comes */
	if (waiting > LX_MAX_BUFFERS) unqueue(waiting - 1);       /* only an app that ignores RELEASED gets here */
	wait_[waiting++] = (show_t){ b, to, fence, now_us() };
	kick();
}

void display_present(fb_t *b, int w, int h, int scale, int interval, int fence)
{
	int up = g_profile.max_upscale;
	rect_t r = scale_rect(w, h, scale, up * ((int)b->w / w > 1 ? (int)b->w / w : 1));
	if (!interval && waiting) unqueue(waiting - 1);
	queue(b, r, fence);
}

void display_home(void)
{
	for (fb_t *b = all; b; b = b->next) b->dropped = true;
	while (waiting) unqueue(waiting - 1);
	if ((pend.b ? pend.b : cur.b) != &home) queue(&home, (rect_t){ 0, 0, home.w, home.h }, -1);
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

bool display_app_visible(void) { return cur.b && cur.b->from_app; }
int  display_app_fd(void) { return be->app_fd(); }
int  display_pollfd(struct pollfd *p) { *p = (struct pollfd){ be->fd(), POLLIN, 0 }; return 1; }
void display_dispatch(void) { be->dispatch(); }

void display_close(void)
{
	while (all) { fb_t *b = all; all = b->next; be->release(b); free(b); }
	be->release(&home);
	be->close();
}

static int shot_write(const fb_t *b, const char *path)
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
	int r = png_write(path, o, g_disp_w, g_disp_h);
	free(o);
	return r;
}

/* Copies the picture and leaves the slow part to a child process: writing the PNG here would hold up the app's frames. */
pid_t display_shot(const char *path)
{
	fb_t *b = cur.b, c;
	if (!b || !b->map) { errno = ENODATA; return -1; }
	size_t len = (size_t)b->stride * b->h; uint8_t *copy = malloc(len);
	if (!copy) return -1;
	memcpy(copy, b->map + b->offset, len);
	pid_t p = fork();
	if (!p) { c = *b; c.map = copy; c.offset = 0; _exit(shot_write(&c, path) ? 1 : 0); }
	free(copy);
	return p;
}
