/* GPU: OpenGL through EGL. On a board the app's frames are GBM buffers the display can read: eglSwapBuffers, then
 * lx-core gets the number and the fence. Without a display (tests on a PC) the picture is read back into memory files.
 * EGL is loaded on the first call, so that a 2D app costs nothing. */
#define EGL_NO_X11
#define MESA_EGL_NO_X11_HEADERS
#include "run.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#ifdef LX_KMS
#include <gbm.h>
#else
struct gbm_bo; struct gbm_surface; struct gbm_device;
#endif

#define XR24 PAPP_FOURCC('X', 'R', '2', '4')
#define RG16 PAPP_FOURCC('R', 'G', '1', '6')
enum { MAX_BUFS = 8, GPU_WAIT_MS = 10000 };

#define EGL_CALLS(X) X(eglGetError) X(eglInitialize) X(eglBindAPI) X(eglChooseConfig) X(eglGetConfigAttrib) X(eglCreateContext) X(eglDestroyContext) \
	X(eglCreateWindowSurface) X(eglCreatePbufferSurface) X(eglDestroySurface) X(eglMakeCurrent) X(eglSwapBuffers) X(eglQueryString) X(eglGetProcAddress)
#define GBM_CALLS(X) X(gbm_create_device) X(gbm_surface_create) X(gbm_surface_destroy) X(gbm_surface_lock_front_buffer) X(gbm_surface_release_buffer) \
	X(gbm_bo_get_fd) X(gbm_bo_get_stride) X(gbm_bo_get_offset) X(gbm_bo_get_modifier) X(gbm_bo_get_width) X(gbm_bo_get_height)
#define DECLARE(n) static __typeof__(n) *n##_;
EGL_CALLS(DECLARE)
#ifdef LX_KMS
GBM_CALLS(DECLARE)
#endif
static PFNEGLCREATESYNCKHRPROC mk_sync; static PFNEGLDESTROYSYNCKHRPROC rm_sync; static PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence;

struct buf { struct gbm_bo *bo; uint8_t *map; size_t len; uint32_t id, stride; bool out, back; int64_t asked, shown; };     /* out: lx-core has it. back: it has let go */
struct papp_gl { EGLContext ctx; EGLSurface es; EGLConfig ec; struct gbm_surface *gs; papp_gpu_cfg_t c; struct buf b[MAX_BUFS]; papp_gpu_stats_t st; papp_gl_t *next; };

static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;     /* the list and the buffers' out/back */
static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER;
static papp_gl_t *s_all;
static pthread_mutex_t s_start = PTHREAD_MUTEX_INITIALIZER;
static int s_state;                                         /* 0 = not tried yet, 1 = there, or PAPP_E_* */
static EGLDisplay s_dpy; static struct gbm_device *s_gbm; static bool s_fences;
static papp_gpu_info_t s_info;
static __thread papp_gl_t *t_cur;

static bool has(const char *list, const char *w) { size_t n = strlen(w); for (const char *p = list; p && (p = strstr(p, w)); p += n) if ((p == list || p[-1] == ' ') && (!p[n] || p[n] == ' ')) return true; return false; }

static int pick_api(const papp_gl_t *g) { return eglBindAPI_(g && g->c.api == PAPP_GL_21 ? EGL_OPENGL_API : EGL_OPENGL_ES_API); }
static bool use(papp_gl_t *g)
{
	if (!g) { if (!t_cur) return true; pick_api(t_cur); } else pick_api(g);
	if (!eglMakeCurrent_(s_dpy, g ? g->es : EGL_NO_SURFACE, g ? g->es : EGL_NO_SURFACE, g ? g->ctx : EGL_NO_CONTEXT)) return false;
	t_cur = g;
	return true;
}
static EGLContext context(int api, EGLConfig ec, EGLContext share)
{
	const EGLint es[] = { EGL_CONTEXT_CLIENT_VERSION, api == PAPP_GL_ES3 ? 3 : 2, EGL_NONE }, gl[] = { EGL_NONE };
	eglBindAPI_(api == PAPP_GL_21 ? EGL_OPENGL_API : EGL_OPENGL_ES_API);
	return eglCreateContext_(s_dpy, ec, share, api == PAPP_GL_21 ? gl : es);
}
/* The plainest configuration that has what is asked for, in exactly this pixel format (on a PC: or a better one) */
static EGLConfig config(int api, int format, int depth, int stencil, int samples)
{
	EGLConfig all[256]; EGLint n = 0, v; bool r565 = format == PAPP_PIXFMT_RGB565;
	const EGLint a[] = { EGL_SURFACE_TYPE, s_gbm ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
		api == PAPP_GL_21 ? EGL_OPENGL_BIT : api == PAPP_GL_ES3 ? EGL_OPENGL_ES3_BIT_KHR : EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, r565 ? 5 : 8, EGL_GREEN_SIZE, r565 ? 6 : 8, EGL_BLUE_SIZE, r565 ? 5 : 8,
		EGL_DEPTH_SIZE, depth, EGL_STENCIL_SIZE, stencil, EGL_SAMPLES, samples > 1 ? samples : 0, EGL_NONE };
	if (!eglChooseConfig_(s_dpy, a, all, 256, &n)) return NULL;
	EGLConfig any = NULL;
	for (int i = 0; i < n; i++) {
		EGLint s = 0, r = 0; eglGetConfigAttrib_(s_dpy, all[i], EGL_SAMPLES, &s); eglGetConfigAttrib_(s_dpy, all[i], EGL_RED_SIZE, &r);
		if ((s > 1 ? s : 1) != (samples > 1 ? samples : 1)) continue;
		if (s_gbm ? eglGetConfigAttrib_(s_dpy, all[i], EGL_NATIVE_VISUAL_ID, &v) && (uint32_t)v == (r565 ? RG16 : XR24) : r == (r565 ? 5 : 8)) return all[i];
		if (!any) any = all[i];
	}
	return s_gbm ? NULL : any;
}

/* What this GPU can do: asked, not assumed. Needs a context, so a small one is made for it */
static bool look(void)
{
	papp_gpu_info_t o = { .safe_w = g_cfg.safe_w, .safe_h = g_cfg.safe_h, .tier = g_cfg.tier, .max_samples = 1 };
	papp_gl_t *was = t_cur;
	for (int api = PAPP_GL_ES2; api <= PAPP_GL_21; api++) {
		papp_gl_t t = { .es = EGL_NO_SURFACE, .c.api = api };
		t.ec = config(api, PAPP_PIXFMT_RGB565, 0, 0, 0);
		if (!t.ec || (t.ctx = context(api, t.ec, EGL_NO_CONTEXT)) == EGL_NO_CONTEXT) continue;
		if (use(&t)) {
			__typeof__(glGetString) *str = (void *)eglGetProcAddress_("glGetString"); __typeof__(glGetIntegerv) *num = (void *)eglGetProcAddress_("glGetIntegerv");
			__typeof__(glGetShaderPrecisionFormat) *prec = (void *)eglGetProcAddress_("glGetShaderPrecisionFormat");
			const char *ver = (const char *)str(GL_VERSION); int maj = 0, min = 0;
			if (api != PAPP_GL_21 || (ver && sscanf(ver, "%d.%d", &maj, &min) == 2 && maj * 10 + min >= 21)) o.api_mask |= 1u << api;
			if (api == PAPP_GL_21 && PAPP_GL_HAS(&o, PAPP_GL_21)) snprintf(o.gl21_provider, sizeof o.gl21_provider, "mesa");
			if (api == PAPP_GL_ES2) {
				GLint r[2] = { 0 }, p = 0, v = 0, tex = 0; const char *ext = (const char *)str(GL_EXTENSIONS);
				prec(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, r, &p); num(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &v); num(GL_MAX_TEXTURE_SIZE, &tex);
				o.limits = (p < 16 ? PAPP_GPU_FRAG_FP16 : 0) | (v ? 0 : PAPP_GPU_NO_VERTEX_TEX) | (has(ext, "GL_OES_element_index_uint") ? 0 : PAPP_GPU_INDEX_16BIT) | (has(ext, "GL_OES_texture_npot") ? 0 : PAPP_GPU_NPOT_LIMITED);
				o.max_texture = tex > 65535 ? 65535 : tex;
				snprintf(o.renderer, sizeof o.renderer, "%s", (const char *)str(GL_RENDERER));
			}
			use(NULL);
		}
		eglDestroyContext_(s_dpy, t.ctx);
	}
	if (config(PAPP_GL_ES2, PAPP_PIXFMT_RGB565, 0, 0, 4)) o.max_samples = 4;
	use(was);
	s_info = o;
	return PAPP_GL_HAS(&o, PAPP_GL_ES2);
}

static bool gpu_there(void)          /* the driver may still be loading when an app starts with the board: its node is open to apps once it is */
{
	for (int i = 128; i < 136; i++) { char p[32]; snprintf(p, sizeof p, "/dev/dri/renderD%d", i); if (!access(p, R_OK | W_OK)) return true; }
	return false;
}
static int load(void)
{
	void *e = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
	if (!e) { fprintf(stderr, "GPU: %s\n", dlerror()); return PAPP_E_UNSUPPORTED; }
	#define LOAD(lib, n) if (!(n##_ = dlsym(lib, #n))) { fprintf(stderr, "GPU: no %s\n", #n); return PAPP_E_UNSUPPORTED; }
	#define LOAD_EGL(n) LOAD(e, n)
	EGL_CALLS(LOAD_EGL)
	PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (void *)eglGetProcAddress_("eglGetPlatformDisplayEXT");
	if (!gpd) return PAPP_E_UNSUPPORTED;
#ifdef LX_KMS
	if (g_cfg.drm >= 0) {
		void *g = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
		if (!g) { fprintf(stderr, "GPU: %s\n", dlerror()); return PAPP_E_UNSUPPORTED; }
		#define LOAD_GBM(n) LOAD(g, n)
		GBM_CALLS(LOAD_GBM)
		for (int ms = 0; !gpu_there(); ms += 50) { if (ms >= GPU_WAIT_MS || atomic_load(&g_exit)) { fprintf(stderr, "GPU: no driver\n"); return PAPP_E_UNSUPPORTED; } usleep(50000); }
		if (!(s_gbm = gbm_create_device_(g_cfg.drm))) { fprintf(stderr, "GPU: gbm: %s\n", strerror(errno)); return PAPP_E_UNSUPPORTED; }
		s_dpy = gpd(EGL_PLATFORM_GBM_KHR, s_gbm, NULL);
	} else
#endif
	s_dpy = gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	(void)gpu_there;
	if (!eglInitialize_(s_dpy, NULL, NULL)) { fprintf(stderr, "GPU: EGL does not start (%x)\n", eglGetError_()); return PAPP_E_UNSUPPORTED; }
	const char *ext = eglQueryString_(s_dpy, EGL_EXTENSIONS);
	if (!has(ext, "EGL_KHR_surfaceless_context")) { fprintf(stderr, "GPU: no contexts without a surface\n"); return PAPP_E_UNSUPPORTED; }
	if (has(ext, "EGL_ANDROID_native_fence_sync")) {
		mk_sync = (void *)eglGetProcAddress_("eglCreateSyncKHR"); rm_sync = (void *)eglGetProcAddress_("eglDestroySyncKHR"); dup_fence = (void *)eglGetProcAddress_("eglDupNativeFenceFDANDROID");
		s_fences = mk_sync && rm_sync && dup_fence;
	}
	return look() ? 1 : PAPP_E_UNSUPPORTED;
}
static int ready(void)
{
	pthread_mutex_lock(&s_start);
	if (!s_state) s_state = load();
	int r = s_state;
	pthread_mutex_unlock(&s_start);
	return r == 1 ? PAPP_E_OK : r;
}

static int info(papp_gpu_info_t *o)
{
	if (!o) return PAPP_E_ARG;
	int r = ready(); *o = s_info;
	return r;
}

/* -- buffers -- */
static void drop(struct buf *b)
{
	if (b->id) { lx_msg_t m = { .type = LX_BUFFER_DROP, .buf = { b->id } }; core_send(&m, -1); }
	if (b->map) munmap(b->map, b->len);
}
static void surface_end(papp_gl_t *g)
{
	struct buf b[MAX_BUFS];
	pthread_mutex_lock(&s_mx); memcpy(b, g->b, sizeof b); memset(g->b, 0, sizeof g->b); pthread_mutex_unlock(&s_mx);
	if (g->es != EGL_NO_SURFACE) eglDestroySurface_(s_dpy, g->es);
	for (int i = 0; i < MAX_BUFS; i++) {
		drop(&b[i]);
#ifdef LX_KMS
		if (b[i].bo && b[i].out) gbm_surface_release_buffer_(g->gs, b[i].bo);
#endif
	}
#ifdef LX_KMS
	if (g->gs) gbm_surface_destroy_(g->gs);
#endif
	g->gs = NULL; g->es = EGL_NO_SURFACE;
}
static bool surface_new(papp_gl_t *g)
{
#ifdef LX_KMS
	if (s_gbm) {
		g->gs = gbm_surface_create_(s_gbm, g->c.width, g->c.height, g->c.format == PAPP_PIXFMT_RGB565 ? GBM_FORMAT_RGB565 : GBM_FORMAT_XRGB8888, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
		if (g->gs) g->es = eglCreateWindowSurface_(s_dpy, g->ec, (EGLNativeWindowType)g->gs, NULL);
		return g->es != EGL_NO_SURFACE;
	}
#endif
	const EGLint a[] = { EGL_WIDTH, g->c.width, EGL_HEIGHT, g->c.height, EGL_NONE };
	g->es = eglCreatePbufferSurface_(s_dpy, g->ec, a);
	return g->es != EGL_NO_SURFACE;
}
static int room(const papp_gl_t *g) { return g->c.buffers == 2 ? 1 : g->c.swap_interval ? 2 : 3; }     /* so many may be with lx-core while the app draws the next */

void gpu_released(uint32_t id, int64_t shown)
{
	pthread_mutex_lock(&s_mx);
	for (papp_gl_t *g = s_all; g; g = g->next) for (int i = 0; i < MAX_BUFS; i++) if (g->b[i].id == id && g->b[i].out) { g->b[i].back = true; g->b[i].shown = shown; }
	pthread_cond_broadcast(&s_cv);
	pthread_mutex_unlock(&s_mx);
}
void gpu_wake(void) { pthread_mutex_lock(&s_mx); pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx); }

static int announce(struct buf *b, uint32_t w, uint32_t h, uint32_t offset, uint32_t format, uint64_t modifier, int fd)
{
	lx_msg_t m = { .type = LX_BUFFER_ADD, .add = { .id = disp_new_id(), .width = w, .height = h, .stride = b->stride, .offset = offset, .format = format, .modifier = modifier } };
	int r = core_send(&m, fd);
	close(fd);
	if (r) return PAPP_E_IO;
	pthread_mutex_lock(&s_mx); b->id = m.add.id; pthread_mutex_unlock(&s_mx);
	return PAPP_E_OK;
}

#ifdef LX_KMS
static int frame_gbm(papp_gl_t *g, struct buf **out, int *fence)
{
	EGLSyncKHR sy = s_fences ? mk_sync(s_dpy, EGL_SYNC_NATIVE_FENCE_ANDROID, NULL) : EGL_NO_SYNC_KHR;
	if (sy == EGL_NO_SYNC_KHR) ((__typeof__(glFinish) *)eglGetProcAddress_("glFinish"))();
	bool ok = eglSwapBuffers_(s_dpy, g->es);
	if (sy != EGL_NO_SYNC_KHR) { if (ok) *fence = dup_fence(s_dpy, sy); rm_sync(s_dpy, sy); }
	struct gbm_bo *bo = ok ? gbm_surface_lock_front_buffer_(g->gs) : NULL;
	if (!bo) return PAPP_E_IO;
	int i = 0;
	while (i < MAX_BUFS && g->b[i].bo && g->b[i].bo != bo) i++;
	if (i == MAX_BUFS) { gbm_surface_release_buffer_(g->gs, bo); return PAPP_E_IO; }
	struct buf *b = &g->b[i]; *out = b;
	if (b->bo) return PAPP_E_OK;
	uint64_t mod = gbm_bo_get_modifier_(bo); int fd = mod && mod != ((1ULL << 56) - 1) ? -1 : gbm_bo_get_fd_(bo);     /* only rows of pixels: lx-core reads them for screenshots */
	if (fd < 0) { gbm_surface_release_buffer_(g->gs, bo); return PAPP_E_IO; }
	b->bo = bo; b->stride = gbm_bo_get_stride_(bo);
	return announce(b, gbm_bo_get_width_(bo), gbm_bo_get_height_(bo), gbm_bo_get_offset_(bo, 0), g->c.format == PAPP_PIXFMT_RGB565 ? RG16 : XR24, 0, fd);
}
#endif
static int frame_copy(papp_gl_t *g, struct buf **out)
{
	int w = g->c.width, h = g->c.height, i = 0; bool r565 = g->c.format == PAPP_PIXFMT_RGB565;
	while (g->b[i].out) i++;                                       /* one is free: present() has seen to that */
	struct buf *b = &g->b[i]; *out = b;
	if (!b->map) {
		b->stride = (w * (r565 ? 2 : 4) + 63) & ~63u; b->len = (size_t)b->stride * h;
		int fd = memfd_create("frame", MFD_CLOEXEC | MFD_ALLOW_SEALING);
		if (fd < 0) return PAPP_E_NOMEM;
		if (ftruncate(fd, b->len) || fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW) || (b->map = mmap(NULL, b->len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) { b->map = NULL; close(fd); return PAPP_E_NOMEM; }
		int r = announce(b, w, h, 0, r565 ? RG16 : XR24, 0, fd);
		if (r) return r;
	}
	#define GL(n) ((__typeof__(n) *)eglGetProcAddress_(#n))
	uint8_t *px = malloc((size_t)w * h * 4); GLint fb = 0, al = 4, pbo = 0; bool es2 = g->c.api == PAPP_GL_ES2;
	if (!px) return PAPP_E_NOMEM;
	GL(glGetIntegerv)(GL_FRAMEBUFFER_BINDING, &fb); GL(glGetIntegerv)(GL_PACK_ALIGNMENT, &al);
	if (!es2) { GL(glGetIntegerv)(0x88ED, &pbo); GL(glBindBuffer)(0x88EB, 0); }                  /* GL_PIXEL_PACK_BUFFER */
	GL(glBindFramebuffer)(GL_FRAMEBUFFER, 0); GL(glPixelStorei)(GL_PACK_ALIGNMENT, 4);
	GL(glReadPixels)(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
	GL(glBindFramebuffer)(GL_FRAMEBUFFER, fb); GL(glPixelStorei)(GL_PACK_ALIGNMENT, al);
	if (!es2) GL(glBindBuffer)(0x88EB, pbo);
	for (int y = 0; y < h; y++) {
		const uint8_t *s = px + (size_t)(h - 1 - y) * w * 4; uint8_t *d = b->map + (size_t)y * b->stride;
		for (int x = 0; x < w; x++, s += 4) if (r565) ((uint16_t *)d)[x] = (s[0] >> 3) << 11 | (s[1] >> 2) << 5 | s[2] >> 3; else ((uint32_t *)d)[x] = (uint32_t)s[0] << 16 | s[1] << 8 | s[2];
	}
	free(px);
	return PAPP_E_OK;
}

/* Takes back what lx-core has let go of; with wait: until the app has a free buffer to draw into */
static void collect(papp_gl_t *g, bool wait)
{
	pthread_mutex_lock(&s_mx);
	for (;;) {
		int out = 0;
		for (int i = 0; i < MAX_BUFS; i++) {
			struct buf *b = &g->b[i];
			if (b->back) {
				b->out = b->back = false;
				if (b->shown < b->asked) g->st.dropped++; else g->st.last_present_us = b->shown - b->asked;
#ifdef LX_KMS
				if (b->bo) gbm_surface_release_buffer_(g->gs, b->bo);
#endif
			}
			out += b->out;
		}
		if (!wait || out <= room(g) || atomic_load(&g_exit)) break;
		pthread_cond_wait(&s_cv, &s_mx);
	}
	pthread_mutex_unlock(&s_mx);
}

static int present(papp_gl_t *g, uint32_t flags)
{
	struct buf *b = NULL; int fence = -1, r;
	if (!g || flags || g != t_cur || g->es == EGL_NO_SURFACE) return PAPP_E_ARG;
	if (atomic_load(&g_exit)) return PAPP_E_EXIT;
	collect(g, false);
#ifdef LX_KMS
	r = s_gbm ? frame_gbm(g, &b, &fence) : frame_copy(g, &b);
#else
	r = frame_copy(g, &b);
#endif
	if (r) { if (fence >= 0) close(fence); return r; }
	int64_t t0 = papp_now();
	pthread_mutex_lock(&s_mx); b->out = true; b->back = false; b->asked = t0; b->shown = 0; pthread_mutex_unlock(&s_mx);
	lx_msg_t m = { .type = LX_PRESENT, .present = { .id = b->id, .width = g->c.width, .height = g->c.height, .scale = g->c.scale, .interval = g->c.swap_interval } };
	r = core_send(&m, fence);
	if (fence >= 0) close(fence);
	if (r) return PAPP_E_IO;
	g->st.frames++;
	collect(g, true);                                              /* the wait for the display is here */
	g->st.wait_us = papp_now() - t0;
	return atomic_load(&g_exit) ? PAPP_E_EXIT : PAPP_E_OK;
}

/* -- contexts -- */
static void destroy(papp_gl_t *g)
{
	if (!g) return;
	pthread_mutex_lock(&s_mx);
	papp_gl_t **p = &s_all; while (*p && *p != g) p = &(*p)->next;
	bool known = *p; if (known) *p = g->next;
	pthread_mutex_unlock(&s_mx);
	if (!known) return;
	if (t_cur == g) use(NULL);
	surface_end(g);
	eglDestroyContext_(s_dpy, g->ctx);
	free(g);
}
static papp_gl_t *fresh(const papp_gpu_cfg_t *c)
{
	papp_gl_t *g = calloc(1, sizeof *g);
	if (g) { g->c = *c; g->es = EGL_NO_SURFACE; g->ctx = EGL_NO_CONTEXT; }
	return g;
}
static void enlist(papp_gl_t *g) { pthread_mutex_lock(&s_mx); g->next = s_all; s_all = g; pthread_mutex_unlock(&s_mx); }

static int create(const papp_gpu_cfg_t *c, papp_gl_t *share, papp_gl_t **out)
{
	if (!out) return PAPP_E_ARG;
	*out = NULL;
	if (!c || !c->width || !c->height || c->width > 4096 || c->height > 4096 || c->api < PAPP_GL_ES2 || c->api > PAPP_GL_21 || (c->format != PAPP_PIXFMT_RGB565 && c->format != PAPP_PIXFMT_XRGB8888) || c->depth_bits > 24
		|| c->stencil_bits > 8 || (c->samples > 1 && c->samples != 4) || c->scale > PAPP_SCALE_NONE || c->buffers == 1 || c->buffers > 3 || c->swap_interval > 2 || c->flags || (share && share->c.api != c->api)) return PAPP_E_ARG;
	int r = ready();
	if (r) return r;
	if (!PAPP_GL_HAS(&s_info, c->api) || c->width > s_info.max_texture || c->height > s_info.max_texture) return PAPP_E_UNSUPPORTED;
	papp_gl_t *g = fresh(c), *was = t_cur;
	if (!g) return PAPP_E_NOMEM;
	if (!(g->ec = config(c->api, c->format, c->depth_bits, c->stencil_bits, c->samples))) { free(g); return PAPP_E_UNSUPPORTED; }
	g->ctx = context(c->api, g->ec, share ? share->ctx : EGL_NO_CONTEXT);
	if (g->ctx == EGL_NO_CONTEXT || !surface_new(g) || !use(g)) {
		fprintf(stderr, "GPU: no context %ux%u (%x)\n", c->width, c->height, eglGetError_());
		use(was); surface_end(g);
		if (g->ctx != EGL_NO_CONTEXT) eglDestroyContext_(s_dpy, g->ctx);
		free(g);
		return PAPP_E_NOMEM;
	}
	enlist(g); *out = g;
	return PAPP_E_OK;
}
static int create_worker(papp_gl_t *share, papp_gl_t **out)
{
	if (!share || !out) return PAPP_E_ARG;
	*out = NULL;
	papp_gl_t *g = fresh(&share->c);
	if (!g) return PAPP_E_NOMEM;
	g->ec = share->ec; g->ctx = context(g->c.api, g->ec, share->ctx);
	if (g->ctx == EGL_NO_CONTEXT) { free(g); return PAPP_E_NOMEM; }
	enlist(g); *out = g;
	return PAPP_E_OK;
}
static int make_current(papp_gl_t *g) { return s_state != 1 ? (g ? PAPP_E_ARG : PAPP_E_OK) : use(g) ? PAPP_E_OK : PAPP_E_LIMIT; }     /* LIMIT: another thread has it */
static papp_gl_proc_t get_proc(const char *n) { return !n || ready() ? NULL : (papp_gl_proc_t)eglGetProcAddress_(n); }

static int resize(papp_gl_t *g, uint16_t w, uint16_t h)
{
	if (!g || g != t_cur || g->es == EGL_NO_SURFACE || !w || !h || w > 4096 || h > 4096) return PAPP_E_ARG;
	if (w > s_info.max_texture || h > s_info.max_texture) return PAPP_E_UNSUPPORTED;
	if (w == g->c.width && h == g->c.height) return PAPP_E_OK;
	papp_gl_t old = *g;
	g->c.width = w; g->c.height = h; g->gs = NULL; g->es = EGL_NO_SURFACE;
	if (!surface_new(g) || !use(g)) {                              /* the old size stays */
#ifdef LX_KMS
		if (g->es != EGL_NO_SURFACE) eglDestroySurface_(s_dpy, g->es);
		if (g->gs) gbm_surface_destroy_(g->gs);
#endif
		g->c = old.c; g->gs = old.gs; g->es = old.es; use(g);
		return PAPP_E_NOMEM;
	}
	EGLSurface es = g->es; struct gbm_surface *gs = g->gs;
	g->es = old.es; g->gs = old.gs; surface_end(g); g->es = es; g->gs = gs;
	return PAPP_E_OK;
}
static int stats(papp_gl_t *g, papp_gpu_stats_t *o) { if (!g || !o) return PAPP_E_ARG; pthread_mutex_lock(&s_mx); *o = g->st; pthread_mutex_unlock(&s_mx); return PAPP_E_OK; }

const papp_if_gpu_t g_if_gpu = { { PAPP_IF_GPU, PAPP_IF_GPU_VER, sizeof(papp_if_gpu_t) }, info, create, create_worker, destroy, make_current, get_proc, present, resize, stats };
