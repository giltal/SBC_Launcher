/* DISP: the app draws into ordinary memory; present() copies the frame into a buffer the display can read
 * and hands lx-core its number. Scaling is the display's work, up to its limit; above it pixels are multiplied here. */
#include "run.h"
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#define RG16 (PAPP_FOURCC('R', 'G', '1', '6'))
enum { BUFS = 3, MAX_SURFACES = 4 };
struct buf { uint32_t id, handle, stride; uint8_t *map; size_t len; bool busy; };
struct papp_surface { uint16_t w, h; uint8_t scale, bufs, cur; int mul; uint16_t *px[2]; struct buf b[BUFS]; };

static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER;
static papp_surface_t *s_surf[MAX_SURFACES];
static atomic_uint s_id;
uint32_t disp_new_id(void) { return ++s_id; }

static int buf_new(struct buf *b, uint32_t w, uint32_t h)
{
	int fd;
	if (g_cfg.drm >= 0) {
		struct drm_mode_create_dumb c = { .width = w, .height = h, .bpp = 16 };
		if (ioctl(g_cfg.drm, DRM_IOCTL_MODE_CREATE_DUMB, &c)) return -1;
		b->handle = c.handle; b->stride = c.pitch; b->len = c.size;
		struct drm_mode_map_dumb m = { .handle = c.handle };
		struct drm_prime_handle p = { .handle = c.handle, .flags = DRM_CLOEXEC | DRM_RDWR };
		if (ioctl(g_cfg.drm, DRM_IOCTL_MODE_MAP_DUMB, &m) || ioctl(g_cfg.drm, DRM_IOCTL_PRIME_HANDLE_TO_FD, &p)) return -1;
		fd = p.fd;
		b->map = mmap(NULL, b->len, PROT_READ | PROT_WRITE, MAP_SHARED, g_cfg.drm, m.offset);
	} else {
		b->stride = (w * 2 + 63) & ~63u; b->len = (size_t)b->stride * h;
		if ((fd = memfd_create("frame", MFD_CLOEXEC | MFD_ALLOW_SEALING)) < 0) return -1;
		if (ftruncate(fd, b->len) || fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW)) { close(fd); return -1; }
		b->map = mmap(NULL, b->len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	}
	if (b->map == MAP_FAILED) { b->map = NULL; close(fd); return -1; }
	lx_msg_t m = { .type = LX_BUFFER_ADD, .add = { .id = disp_new_id(), .width = w, .height = h, .stride = b->stride, .format = RG16 } };
	b->id = m.add.id;
	int r = core_send(&m, fd);
	close(fd);
	return r;
}
static void buf_free(struct buf *b)
{
	if (b->id) { lx_msg_t m = { .type = LX_BUFFER_DROP, .buf = { b->id } }; core_send(&m, -1); }
	if (b->map) munmap(b->map, b->len);
	if (b->handle) { struct drm_mode_destroy_dumb d = { b->handle }; ioctl(g_cfg.drm, DRM_IOCTL_MODE_DESTROY_DUMB, &d); }
	*b = (struct buf){0};
}

static void info(papp_disp_info_t *o) { *o = (papp_disp_info_t){ .width = g_cfg.w, .height = g_cfg.h, .refresh_hz = g_cfg.hz }; }

static void surface_free(papp_surface_t *s) { for (int i = 0; i < BUFS; i++) buf_free(&s->b[i]); free(s->px[0]); free(s->px[1]); free(s); }

static papp_surface_t *surface_create(const papp_surface_cfg_t *c)
{
	if (!c || c->format != PAPP_PIXFMT_RGB565 || c->scale > PAPP_SCALE_NONE || !c->width || !c->height || c->width > 4096 || c->height > 4096) return NULL;
	papp_surface_t *s = calloc(1, sizeof *s); if (!s) return NULL;
	s->w = c->width; s->h = c->height; s->scale = c->scale; s->bufs = c->buffers >= 2 ? 2 : 1;
	double fx = (double)g_cfg.w / s->w, fy = (double)g_cfg.h / s->h, f = s->scale == PAPP_SCALE_STRETCH ? (fx > fy ? fx : fy) : fx < fy ? fx : fy;
	s->mul = 1;
	if (s->scale != PAPP_SCALE_NONE) while (f > (double)g_cfg.max_up * s->mul && s->w * (s->mul + 1) <= 4096 && s->h * (s->mul + 1) <= 4096) s->mul++;
	size_t len = (size_t)s->w * s->h * 2; bool ok = true;
	for (int i = 0; i < s->bufs; i++) {
		void *p; if (posix_memalign(&p, PAPP_CACHE_LINE, (len + PAPP_CACHE_LINE - 1) & ~(size_t)(PAPP_CACHE_LINE - 1))) { ok = false; break; }
		s->px[i] = memset(p, 0, len);
	}
	pthread_mutex_lock(&s_mx);
	int k = 0; while (k < MAX_SURFACES && s_surf[k]) k++;
	for (int i = 0; ok && k < MAX_SURFACES && i < BUFS; i++) ok = !buf_new(&s->b[i], s->w * s->mul, s->h * s->mul);
	if (ok && k < MAX_SURFACES) s_surf[k] = s; else { surface_free(s); s = NULL; }
	pthread_mutex_unlock(&s_mx);
	return s;
}
static void surface_destroy(papp_surface_t *s)
{
	pthread_mutex_lock(&s_mx);
	for (int i = 0; s && i < MAX_SURFACES; i++) if (s_surf[i] == s) { s_surf[i] = NULL; surface_free(s); break; }
	pthread_mutex_unlock(&s_mx);
}

static void *lock(papp_surface_t *s, int *stride)
{
	if (!s) return NULL;
	if (stride) *stride = s->w;
	return s->px[s->cur];
}

void disp_released(uint32_t id)
{
	pthread_mutex_lock(&s_mx);
	for (int i = 0; i < MAX_SURFACES; i++) for (int k = 0; s_surf[i] && k < BUFS; k++) if (s_surf[i]->b[k].id == id) s_surf[i]->b[k].busy = false;
	pthread_cond_broadcast(&s_cv);
	pthread_mutex_unlock(&s_mx);
}
void disp_wake(void) { pthread_mutex_lock(&s_mx); pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx); }

static void copy(const papp_surface_t *s, const struct buf *b, const uint16_t *src)
{
	if (s->mul == 1) {
		for (int y = 0; y < s->h; y++) memcpy(b->map + (size_t)y * b->stride, src + (size_t)y * s->w, s->w * 2);
		return;
	}
	uint16_t line[4096]; int m = s->mul;
	for (int y = 0; y < s->h; y++) {
		for (int x = 0, n = 0; x < s->w; x++) for (int i = 0; i < m; i++) line[n++] = src[(size_t)y * s->w + x];
		for (int i = 0; i < m; i++) memcpy(b->map + (size_t)(y * m + i) * b->stride, line, s->w * m * 2);
	}
}
static int show(papp_surface_t *s, const uint16_t *px)
{
	struct buf *b = NULL;
	if (!s || !px) return PAPP_E_ARG;
	pthread_mutex_lock(&s_mx);
	while (!atomic_load(&g_exit)) {                                /* the wait for the display is here: 60 frames a second */
		for (int i = 0; i < BUFS && !b; i++) if (!s->b[i].busy) b = &s->b[i];
		if (b) break;
		pthread_cond_wait(&s_cv, &s_mx);
	}
	if (b) b->busy = true;
	pthread_mutex_unlock(&s_mx);
	if (!b) return -1;                                             /* asked to end; the P4 answers the same */
	copy(s, b, px);
	lx_msg_t m = { .type = LX_PRESENT, .present = { .id = b->id, .width = s->w, .height = s->h, .scale = s->scale, .interval = 1 } };
	return core_send(&m, -1) ? PAPP_E_IO : 0;
}
static int present(papp_surface_t *s, uint32_t flags)
{
	(void)flags;
	int r = s ? show(s, s->px[s->cur]) : PAPP_E_ARG;
	if (!r && s->bufs == 2) s->cur ^= 1;
	return r;
}
static int present_ext(papp_surface_t *s, const void *px, uint32_t flags) { (void)flags; return show(s, px); }
static int touch_read(papp_surface_t *s, papp_touch_point_t *p, int max)      /* there is no touch screen; see PAPP_BTN_MENU */
{
	papp_gamepad_t g; (void)s;
	if (!p || max < 1 || !g_if_inpt.gamepad(0, &g) || !(g.buttons & PAPP_BTN_MENU)) return 0;
	*p = (papp_touch_point_t){ .x = 0, .y = g_cfg.h / 2 }; return 1;
}

/* -- the P4 does these with its picture engine, here the CPU does -- */
typedef struct { int r, g, b, a; } px_t;
static inline px_t from565(uint32_t c) { int r = c >> 11, g = c >> 5 & 63, b = c & 31; return (px_t){ r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, 255 }; }
static inline uint16_t to565(px_t p) { return (p.r & 0xF8) << 8 | (p.g & 0xFC) << 3 | p.b >> 3; }
static inline px_t fetch(const papp_blit_t *b, int stride, int x, int y)
{
	x = x < 0 ? 0 : x >= b->w ? b->w - 1 : x; y = y < 0 ? 0 : y >= b->h ? b->h - 1 : y;
	size_t i = (size_t)y * stride + x;
	if (b->format == PAPP_BLIT_RGB565) return from565(((const uint16_t *)b->pixels)[i]);
	if (b->format == PAPP_BLIT_A8) { px_t p = from565(b->color); p.a = ((const uint8_t *)b->pixels)[i]; return p; }
	uint32_t c = ((const uint32_t *)b->pixels)[i];
	return (px_t){ c >> 16 & 255, c >> 8 & 255, c & 255, c >> 24 };
}
static inline int lerp(int a, int b, int f) { return a + ((b - a) * f >> 8); }

static int blit(papp_surface_t *s, const papp_blit_t *b)
{
	if (!s || !b || !b->pixels || !b->w || !b->h || b->format > PAPP_BLIT_A8 || (b->stride && b->stride < b->w)) return PAPP_E_ARG;
	int sx = b->scale_x ? b->scale_x / 16 : 16, sy = b->scale_y ? b->scale_y / 16 : 16, rot = b->rotate & 3, stride = b->stride ? b->stride : b->w;
	if (sx < 1 || sx > 256 || sy < 1 || sy > 256) return PAPP_E_ARG;
	bool plain = sx == 16 && sy == 16;
	if (b->format == PAPP_BLIT_A8 && (!plain || rot || b->flags & (PAPP_BLIT_MIRROR_X | PAPP_BLIT_MIRROR_Y))) return PAPP_E_ARG;
	int sw = b->w * sx / 16, sh = b->h * sy / 16; if (sw < 1) sw = 1; if (sh < 1) sh = 1;
	int dw = rot & 1 ? sh : sw, dh = rot & 1 ? sw : sh, whole = b->flags & PAPP_BLIT_ALPHA ? b->alpha : 255;
	int x0 = b->x < 0 ? -b->x : 0, y0 = b->y < 0 ? -b->y : 0, x1 = b->x + dw > s->w ? s->w - b->x : dw, y1 = b->y + dh > s->h ? s->h - b->y : dh;
	for (int y = y0; y < y1; y++) {
		uint16_t *d = s->px[s->cur] + (size_t)(b->y + y) * s->w + b->x;
		if (plain && !rot && b->format == PAPP_BLIT_RGB565 && !b->flags) { memcpy(d + x0, (const uint16_t *)b->pixels + (size_t)y * stride + x0, x1 > x0 ? (x1 - x0) * 2 : 0); continue; }
		for (int x = x0; x < x1; x++) {
			int px = b->flags & PAPP_BLIT_MIRROR_X ? dw - 1 - x : x, py = b->flags & PAPP_BLIT_MIRROR_Y ? dh - 1 - y : y, u, v;
			switch (rot) {                                     /* counter-clockwise */
			default: u = px; v = py; break;
			case 1: u = sw - 1 - py; v = px; break;
			case 2: u = sw - 1 - px; v = sh - 1 - py; break;
			case 3: u = py; v = sh - 1 - px; break;
			}
			px_t p;
			if (plain) p = fetch(b, stride, u, v);
			else {                                             /* 24.8 fixed point, pixel centres */
				int fu = (2 * u + 1) * 2048 / sx - 128, fv = (2 * v + 1) * 2048 / sy - 128, iu = fu >> 8, iv = fv >> 8; fu &= 255; fv &= 255;
				px_t a = fetch(b, stride, iu, iv), e = fetch(b, stride, iu + 1, iv), f = fetch(b, stride, iu, iv + 1), g = fetch(b, stride, iu + 1, iv + 1);
				p = (px_t){ lerp(lerp(a.r, e.r, fu), lerp(f.r, g.r, fu), fv), lerp(lerp(a.g, e.g, fu), lerp(f.g, g.g, fu), fv),
					lerp(lerp(a.b, e.b, fu), lerp(f.b, g.b, fu), fv), lerp(lerp(a.a, e.a, fu), lerp(f.a, g.a, fu), fv) };
			}
			if (b->flags & PAPP_BLIT_COLORKEY && to565(p) == b->key) continue;
			int al = p.a * whole / 255;
			if (al == 255) d[x] = to565(p);
			else if (al) { px_t o = from565(d[x]); d[x] = to565((px_t){ (p.r * al + o.r * (255 - al)) / 255, (p.g * al + o.g * (255 - al)) / 255, (p.b * al + o.b * (255 - al)) / 255, 255 }); }
		}
	}
	return PAPP_E_OK;
}
static int fill(papp_surface_t *s, int x, int y, int w, int h, uint16_t c)
{
	if (!s) return PAPP_E_ARG;
	int64_t x1 = (int64_t)x + w, y1 = (int64_t)y + h;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x1 > s->w) x1 = s->w;
	if (y1 > s->h) y1 = s->h;
	for (; y < y1; y++) { uint16_t *d = s->px[s->cur] + (size_t)y * s->w; for (int i = x; i < x1; i++) d[i] = c; }
	return PAPP_E_OK;
}
static inline int clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int blit_yuv(papp_surface_t *s, const papp_yuv_t *f)
{
	if (!s || !f || !f->y || !f->u || !f->v || f->w < 2 || f->h < 2 || (f->w | f->h) & 1) return PAPP_E_ARG;
	int sx = f->scale_x ? f->scale_x / 16 : 16, sy = f->scale_y ? f->scale_y / 16 : 16, ys = f->stride_y ? f->stride_y : f->w, cs = f->stride_uv ? f->stride_uv : f->w / 2;
	if (sx < 1 || sx > 256 || sy < 1 || sy > 256) return PAPP_E_ARG;
	int dw = f->w * sx / 16, dh = f->h * sy / 16;
	if (f->dx < 0 || f->dy < 0 || f->dx + dw > s->w || f->dy + dh > s->h) return PAPP_E_ARG;
	static const int k[4][5] = { { 298, 409, 100, 208, 516 }, { 298, 459, 55, 136, 541 }, { 256, 359, 88, 183, 454 }, { 256, 403, 48, 120, 475 } };
	const int *c = k[(f->flags & PAPP_YUV_BT709 ? 1 : 0) + (f->flags & PAPP_YUV_FULL_RANGE ? 2 : 0)], off = f->flags & PAPP_YUV_FULL_RANGE ? 0 : 16;
	for (int y = 0; y < dh; y++) {                                 /* nearest pixel; the P4's engine smooths */
		uint16_t *d = s->px[s->cur] + (size_t)(f->dy + y) * s->w + f->dx; int v = y * 16 / sy;
		const uint8_t *Y = f->y + (size_t)v * ys, *U = f->u + (size_t)(v / 2) * cs, *V = f->v + (size_t)(v / 2) * cs;
		for (int x = 0; x < dw; x++) {
			int u = x * 16 / sx, l = (Y[u] - off) * c[0] + 128, cb = U[u / 2] - 128, cr = V[u / 2] - 128;
			d[x] = to565((px_t){ clamp((l + c[1] * cr) >> 8), clamp((l - c[2] * cb - c[3] * cr) >> 8), clamp((l + c[4] * cb) >> 8), 255 });
		}
	}
	return PAPP_E_OK;
}

const papp_if_disp_t g_if_disp = { { PAPP_IF_DISP, PAPP_IF_DISP_VER, sizeof(papp_if_disp_t) }, info, surface_create, surface_destroy, lock, present, touch_read,
	present_ext, blit, fill, blit_yuv };
