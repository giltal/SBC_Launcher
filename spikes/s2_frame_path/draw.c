/* The "app": draws 640x480 RGB565 with the GPU and passes each frame on. Runs as nobody, without display rights.
 * draw <socket> <fence: 1 explicit, 0 implicit> <layers of overdraw> <spoil every n-th frame, 0 = never> */
#include "msg.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <errno.h>
#include <fcntl.h>
#include <gbm.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define W 640
#define H 480
#define DIE(...) do { fprintf(stderr, "draw: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)

static struct gbm_bo *bos[8];
static struct gbm_surface *surf;
static GLint u_rect, u_col, u_rot;

static void rect(float x, float y, float w, float h, float r, float g, float b, float a)
{
	glUniform4f(u_rect, x / W * 2 - 1, 1 - (y + h) / H * 2, w / W * 2, h / H * 2);
	glUniform4f(u_col, r, g, b, a);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static GLuint shader(GLenum t, const char *src)
{
	GLint ok; GLuint s = glCreateShader(t);
	glShaderSource(s, 1, &src, 0); glCompileShader(s); glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) DIE("shader");
	return s;
}

static void release(int sock, int wait)
{
	struct msg m; int fd;
	struct pollfd p = { sock, POLLIN, 0 };
	while (poll(&p, 1, wait ? -1 : 0) > 0) {
		if (msg_recv(sock, &m, &fd) <= 0) exit(0);
		if (m.type == RELEASED && m.index < 8 && bos[m.index]) gbm_surface_release_buffer(surf, bos[m.index]);
		wait = 0;
	}
}

int main(int argc, char **argv)
{
	if (argc < 5) DIE("arguments");
	int sock = atoi(argv[1]), explicit_fence = atoi(argv[2]), layers = atoi(argv[3]), spoil = atoi(argv[4]);
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) DIE("card0: %s", strerror(errno));

	/* Prove that this process cannot touch the display */
	int e1 = drmSetMaster(fd) ? errno : 0;
	drmModeRes *res = drmModeGetResources(fd);
	int e2 = res && res->count_crtcs && drmModeSetCrtc(fd, res->crtcs[0], 0, 0, 0, 0, 0, 0) ? errno : 0;
	fprintf(stderr, "draw: uid %d, become master: %s, switch display off: %s\n", getuid(),
		e1 ? strerror(e1) : "ALLOWED", e2 ? strerror(e2) : "ALLOWED");
	if (!e1 || !e2) DIE("this process has display rights");

	struct gbm_device *gbm = gbm_create_device(fd);
	if (!gbm) DIE("gbm");
	PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
	EGLDisplay d = gpd(EGL_PLATFORM_GBM_KHR, gbm, 0);
	if (!eglInitialize(d, 0, 0)) DIE("eglInitialize %x", eglGetError());
	eglBindAPI(EGL_OPENGL_ES_API);
	EGLConfig cfgs[128], cfg = 0; EGLint n = 0, v;
	static const EGLint ca[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
	eglChooseConfig(d, ca, cfgs, 128, &n);
	for (int i = 0; i < n && !cfg; i++)
		if (eglGetConfigAttrib(d, cfgs[i], EGL_NATIVE_VISUAL_ID, &v) && v == GBM_FORMAT_RGB565) cfg = cfgs[i];
	if (!cfg) DIE("no RGB565 config");
	surf = gbm_surface_create(gbm, W, H, GBM_FORMAT_RGB565, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
	if (!surf) DIE("gbm surface");
	static const EGLint xa[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext ctx = eglCreateContext(d, cfg, 0, xa);
	EGLSurface es = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)surf, 0);
	if (!eglMakeCurrent(d, es, es, ctx)) DIE("eglMakeCurrent %x", eglGetError());
	const char *ext = eglQueryString(d, EGL_EXTENSIONS);
	int have = strstr(ext, "EGL_ANDROID_native_fence_sync") != 0;
	fprintf(stderr, "draw: %s, fences to pass on: %s, using %s\n", glGetString(GL_RENDERER), have ? "yes" : "no",
		have && explicit_fence ? "explicit" : "implicit");
	PFNEGLCREATESYNCKHRPROC mk = (void *)eglGetProcAddress("eglCreateSyncKHR");
	PFNEGLDESTROYSYNCKHRPROC rm = (void *)eglGetProcAddress("eglDestroySyncKHR");
	PFNEGLDUPNATIVEFENCEFDANDROIDPROC dupf = (void *)eglGetProcAddress("eglDupNativeFenceFDANDROID");

	GLuint p = glCreateProgram();
	glAttachShader(p, shader(GL_VERTEX_SHADER, "attribute vec2 a; uniform vec4 r; uniform vec2 t;"
		"void main(){ vec2 q = r.xy + a*r.zw; if (t != vec2(0.0)) { q = (a-0.5)*0.9; q = vec2(q.x*t.x-q.y*t.y, (q.x*t.y+q.y*t.x)*1.333); }"
		"gl_Position = vec4(q,0,1); }"));
	glAttachShader(p, shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 c; void main(){ gl_FragColor = c; }"));
	glBindAttribLocation(p, 0, "a"); glLinkProgram(p); glUseProgram(p);
	u_rect = glGetUniformLocation(p, "r"); u_col = glGetUniformLocation(p, "c"); u_rot = glGetUniformLocation(p, "t");
	static const float quad[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, quad); glEnableVertexAttribArray(0);
	glDisable(GL_DITHER);                                       /* the corner numbers must arrive exactly */
	glViewport(0, 0, W, H);

	for (uint32_t frame = 1;; frame++) {
		release(sock, 0);
		while (!gbm_surface_has_free_buffers(surf)) release(sock, 1);

		glDisable(GL_BLEND);
		glClearColor(0.05f, 0.08f, 0.2f, 1); glClear(GL_COLOR_BUFFER_BIT);
		glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		for (int i = 0; i < layers; i++) rect(0, 0, W, H, 0.1f, 0.3f, 0.3f, 0.03f);
		glUniform2f(u_rot, cosf(frame * 0.02f), sinf(frame * 0.02f)); rect(0, 0, 1, 1, 0.9f, 0.6f, 0.1f, 1);
		glUniform2f(u_rot, 0, 0);
		rect(60, 30, 60, 60, 1, 0, 0, 1); rect(130, 30, 60, 60, 0, 1, 0, 1); rect(200, 30, 60, 60, 0, 0, 1, 1);
		rect(frame * 4 % (W + 24) - 24.0f, 0, 24, H, 1, 1, 1, 1);        /* a break in this bar would be tearing */
		/* Last: the frame number as a colour, in all four corners */
		uint32_t k = spoil && frame % spoil == 0 ? frame + 1 : frame;
		float r = (k >> 11 & 31) / 31.0f, g = (k >> 5 & 63) / 63.0f, b = (k & 31) / 31.0f;
		glDisable(GL_BLEND);
		rect(0, 0, 16, 16, r, g, b, 1); rect(W - 16, 0, 16, 16, r, g, b, 1);
		rect(0, H - 16, 16, 16, r, g, b, 1); rect(W - 16, H - 16, 16, 16, r, g, b, 1);

		int fence = -1;
		EGLSyncKHR sy = EGL_NO_SYNC_KHR;
		if (have && explicit_fence) sy = mk(d, EGL_SYNC_NATIVE_FENCE_ANDROID, 0);
		if (!eglSwapBuffers(d, es)) DIE("swap %x", eglGetError());
		if (sy != EGL_NO_SYNC_KHR) { fence = dupf(d, sy); rm(d, sy); }

		struct gbm_bo *bo = gbm_surface_lock_front_buffer(surf);
		if (!bo) DIE("no front buffer");
		int i = 0;
		while (i < 8 && bos[i] && bos[i] != bo) i++;
		if (i == 8) DIE("too many buffers");
		struct msg m = { .index = i, .width = W, .height = H, .format = GBM_FORMAT_RGB565, .frame = frame };
		if (!bos[i]) {
			bos[i] = bo;
			int b = gbm_bo_get_fd(bo);
			if (b < 0) DIE("export: %s", strerror(errno));
			m.type = BUFFER_ADD; m.stride = gbm_bo_get_stride(bo); m.offset = gbm_bo_get_offset(bo, 0);
			m.modifier = gbm_bo_get_modifier(bo);
			if (msg_send(sock, &m, b)) exit(0);
			close(b);
		}
		m.type = PRESENT;
		if (msg_send(sock, &m, fence)) exit(0);
		if (fence >= 0) close(fence);
	}
}
