/* Checks what papp_abi_sbc.h promises about the GPU. Exit code = number of failed checks.
 *   gpu_test                          the checks
 *   gpu_test show 565|8888|gl21 [scale] [seconds]    a picture whose places are known, for tests/launcher.py to look at
 *   gpu_test hang                     shows a picture, then never answers again
 *   gpu_test busy [layers]            more work than the GPU can do in time, until it is stopped or killed
 *   gpu_test start                    one frame: how long does it take from main() to the screen? */
#include "papp/papp.h"
#include "papp/gpu.h"
#include <GLES2/gl2.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
PAPP_MANIFEST(.id = "test.gpu", .name = "GPU test", .version = PAPP_APP_VERSION, .flags = PAPP_MF_HIDDEN);
static int bad;
static const papp_if_gpu_t *G;
#define CHECK(c) do { if (!(c)) { papp_log("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static int open_files(void) { int n = 0; DIR *d = opendir("/proc/self/fd"); if (!d) return -1; while (readdir(d)) n++; closedir(d); return n; }
static bool at(int x, int y, int r, int g, int b)          /* from the top left, as on the screen */
{
	GLint v[4]; uint8_t p[4]; glGetIntegerv(GL_VIEWPORT, v);
	glReadPixels(x, v[3] - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
	bool ok = abs(p[0] - r) <= 8 && abs(p[1] - g) <= 8 && abs(p[2] - b) <= 8;
	if (!ok) papp_log("  at %d,%d: %d %d %d, not %d %d %d\n", x, y, p[0], p[1], p[2], r, g, b);
	return ok;
}
static GLuint shader(GLenum t, const char *s)
{
	GLint ok; char log[300]; GLuint h = glCreateShader(t); glShaderSource(h, 1, &s, NULL); glCompileShader(h); glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
	if (!ok) { glGetShaderInfoLog(h, sizeof log, NULL, log); papp_log("%s\n", log); }
	CHECK(ok); return h;
}
static GLint u_rect, u_col, u_z, u_tex;
static GLuint program(void)
{
	GLuint p = glCreateProgram(); GLint ok;
	glAttachShader(p, shader(GL_VERTEX_SHADER, "attribute vec2 a; uniform vec4 r; uniform float z; varying vec2 t; void main() { t = a; gl_Position = vec4(r.xy + a * r.zw, z, 1.0); }"));
	glAttachShader(p, shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 c; uniform float k; uniform sampler2D s; varying vec2 t; void main() { gl_FragColor = k > 0.5 ? texture2D(s, t) : c; }"));
	glBindAttribLocation(p, 0, "a"); glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok); CHECK(ok); glUseProgram(p);
	u_rect = glGetUniformLocation(p, "r"); u_col = glGetUniformLocation(p, "c"); u_z = glGetUniformLocation(p, "z"); u_tex = glGetUniformLocation(p, "k");
	static const float q[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, q); glEnableVertexAttribArray(0);
	return p;
}
static void rect(int x, int y, int w, int h, float r, float g, float b, float a)
{
	GLint v[4]; glGetIntegerv(GL_VIEWPORT, v);
	glUniform4f(u_rect, 2.0f * x / v[2] - 1, 1 - 2.0f * (y + h) / v[3], 2.0f * w / v[2], 2.0f * h / v[3]); glUniform4f(u_col, r, g, b, a);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
/* Yellow top left, magenta bottom right, a red, a green and a blue square, a white line at the top, on dark blue */
static void picture(int w, int h)
{
	glViewport(0, 0, w, h); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glUniform1f(u_tex, 0); glUniform1f(u_z, 0);
	glClearColor(0, 0, 0.5f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	rect(0, 0, w, 4, 1, 1, 1, 1); rect(0, 0, 32, 32, 1, 1, 0, 1); rect(w - 32, h - 32, 32, 32, 1, 0, 1, 1);
	rect(w / 2 - 100, h / 2 - 20, 40, 40, 1, 0, 0, 1); rect(w / 2 - 20, h / 2 - 20, 40, 40, 0, 1, 0, 1); rect(w / 2 + 60, h / 2 - 20, 40, 40, 0, 0, 1, 1);
}
static papp_gpu_cfg_t cfg(int w, int h) { return (papp_gpu_cfg_t){ .width = w, .height = h, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_RGB565, .depth_bits = 16, .swap_interval = 1 }; }

static papp_gl_t *worker_gl; static GLuint worker_tex; static papp_sem_t *sem;
static int worker(void *a)
{
	papp_gl_t *mine = a; int n = 0; uint32_t px[16]; for (int i = 0; i < 16; i++) px[i] = 0xFF00FFFF;             /* yellow */
	n += G->make_current(mine) != PAPP_E_OK; n += G->present(mine, 0) != PAPP_E_ARG; n += G->present(worker_gl, 0) != PAPP_E_ARG;
	glGenTextures(1, &worker_tex); glBindTexture(GL_TEXTURE_2D, worker_tex); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, px); n += glGetError() != 0; glFinish();
	n += G->make_current(NULL) != PAPP_E_OK;
	papp_sem_give(sem);
	return n;
}
static double rate(papp_gl_t *gl, int frames) { int64_t t = papp_time_us(); for (int i = 0; i < frames; i++) { glClear(GL_COLOR_BUFFER_BIT); rect(i * 8 % 600, 100, 40, 40, 1, 1, 1, 1); CHECK(G->present(gl, 0) == 0); } return frames * 1e6 / (papp_time_us() - t); }

static void fixed(void);
static int checks(void)
{
	papp_gpu_info_t in; int64_t t0 = papp_time_us(); CHECK(G->info(&in) == 0); CHECK(G->info(NULL) == PAPP_E_ARG);
	papp_log("%s: api mask %x, limits %x, texture %d, safe %dx%d, tier %d, samples %d, GL 2.1 by \"%s\", asked in %d ms\n", in.renderer, in.api_mask, in.limits, in.max_texture, in.safe_w, in.safe_h, in.tier, in.max_samples, in.gl21_provider, (int)(papp_time_us() - t0) / 1000);
	CHECK(PAPP_GL_HAS(&in, PAPP_GL_ES2) && in.max_texture >= 1024 && in.safe_w && in.safe_h && *in.renderer && in.max_samples >= 1); CHECK(PAPP_GL_HAS(&in, PAPP_GL_21) == !!*in.gl21_provider);

	/* what must be refused */
	papp_gl_t *gl = (void *)1, *g2; papp_gpu_cfg_t c = cfg(640, 480), b;
	#define REFUSED(change, why) b = c; b.change; gl = (void *)1; CHECK(G->create(&b, NULL, &gl) == why && !gl)
	REFUSED(width = 0, PAPP_E_ARG); REFUSED(height = 5000, PAPP_E_ARG); REFUSED(api = 0, PAPP_E_ARG); REFUSED(api = 4, PAPP_E_ARG); REFUSED(format = 3, PAPP_E_ARG); REFUSED(samples = 3, PAPP_E_ARG);
	REFUSED(scale = 4, PAPP_E_ARG); REFUSED(buffers = 4, PAPP_E_ARG); REFUSED(swap_interval = 3, PAPP_E_ARG); REFUSED(flags = 1, PAPP_E_ARG); REFUSED(depth_bits = 32, PAPP_E_ARG);
	if (!PAPP_GL_HAS(&in, PAPP_GL_ES3)) { REFUSED(api = PAPP_GL_ES3, PAPP_E_UNSUPPORTED); }
	CHECK(G->create(NULL, NULL, &gl) == PAPP_E_ARG && G->create(&c, NULL, NULL) == PAPP_E_ARG && G->present(NULL, 0) == PAPP_E_ARG && G->make_current(NULL) == 0);

	/* framebuffer 0 has what was asked for, and is current after create */
	CHECK(G->create(&c, NULL, &gl) == 0); if (!gl) return bad;
	GLint v[4], d, r; glGetIntegerv(GL_VIEWPORT, v); glGetIntegerv(GL_DEPTH_BITS, &d); glGetIntegerv(GL_RED_BITS, &r); CHECK(v[2] == 640 && v[3] == 480 && d >= 16 && r >= 5);
	papp_log("%s, %s, depth %d\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION), d);
	CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == 0);
	GLint pr[2], p; glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, pr, &p); CHECK((p < 16) == !!(in.limits & PAPP_GPU_FRAG_FP16));
	glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &p); CHECK((p == 0) == !!(in.limits & PAPP_GPU_NO_VERTEX_TEX));
	static const char *const some[] = { "glActiveTexture", "glBlendFuncSeparate", "glCompressedTexSubImage2D", "glDepthRangef", "glFramebufferTexture2D", "glReleaseShaderCompiler", "glVertexAttribPointer" };
	for (int i = 0; i < 7; i++) CHECK(G->get_proc(some[i]) != NULL);
	CHECK(!G->get_proc(NULL));

	program(); picture(640, 480);
	CHECK(at(16, 16, 255, 255, 0) && at(620, 470, 255, 0, 255) && at(240, 240, 255, 0, 0) && at(320, 240, 0, 255, 0) && at(400, 240, 0, 0, 255) && at(100, 2, 255, 255, 255) && at(100, 100, 0, 0, 128));
	CHECK(G->present(gl, 1) == PAPP_E_ARG && G->present(gl, 0) == 0 && glGetError() == 0);

	/* depth: the nearer one stays in front; blending; scissor */
	glEnable(GL_DEPTH_TEST); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glUniform1f(u_z, -0.5f); rect(100, 100, 100, 100, 1, 0, 0, 1); glUniform1f(u_z, 0.5f); rect(150, 100, 100, 100, 0, 1, 0, 1);
	CHECK(at(170, 150, 255, 0, 0) && at(220, 150, 0, 255, 0)); glDisable(GL_DEPTH_TEST); glUniform1f(u_z, 0);
	glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); rect(0, 0, 50, 50, 1, 1, 1, 0.5f); glDisable(GL_BLEND); CHECK(at(25, 25, 128, 128, 128));
	glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 10, 10); glClearColor(1, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); glDisable(GL_SCISSOR_TEST); CHECK(at(5, 475, 255, 0, 0) && at(15, 475, 0, 0, 0)); glClearColor(0, 0, 0, 1);
	/* a texture from a framebuffer object */
	GLuint fb, tex; glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glGenFramebuffers(1, &fb); glBindFramebuffer(GL_FRAMEBUFFER, fb); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0); CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
	glClearColor(0, 1, 1, 1); glClear(GL_COLOR_BUFFER_BIT); glBindFramebuffer(GL_FRAMEBUFFER, 0); glUniform1f(u_tex, 1); rect(300, 300, 64, 64, 0, 0, 0, 1); glUniform1f(u_tex, 0); CHECK(at(330, 330, 0, 255, 255)); glClearColor(0, 0, 0, 1);

	/* a second thread with a context of its own, which shares */
	papp_gl_t *w = NULL; CHECK(G->create_worker(NULL, &w) == PAPP_E_ARG && G->create_worker(gl, &w) == 0 && w); worker_gl = gl; sem = papp_sem_create(0, 1);
	papp_thread_t *th = papp_thread_create(worker, w, NULL); papp_sem_take(sem, PAPP_WAIT_FOREVER); int code = -1; papp_thread_join(th, PAPP_WAIT_FOREVER, &code); CHECK(code == 0);
	glBindTexture(GL_TEXTURE_2D, worker_tex); glUniform1f(u_tex, 1); rect(400, 300, 64, 64, 0, 0, 0, 1); glUniform1f(u_tex, 0); CHECK(at(430, 330, 255, 255, 0)); G->destroy(w); CHECK(G->present(gl, 0) == 0);
	CHECK(G->resize(w = NULL, 1, 1) == PAPP_E_ARG);

	/* dynamic resolution; the pictures of the old size are let go of (Mesa kept three for each change on the A733) */
	int held = 0;
	for (int i = 0; i < 30; i++) {
		int W = i & 1 ? 640 : 320 + i * 8, H = i & 1 ? 480 : 240 + i * 4; CHECK(G->resize(gl, W, H) == 0); picture(W, H);
		if (i == 4) CHECK(at(16, 16, 255, 255, 0) && at(W - 10, H - 10, 255, 0, 255));
		CHECK(G->present(gl, 0) == 0);
		if (i == 5) held = open_files();
	}
	papp_log("open files after 6 size changes: %d, after 30: %d\n", held, open_files()); CHECK(held > 0 && open_files() <= held + 4);
	CHECK(G->resize(gl, 0, 5) == PAPP_E_ARG && G->resize(gl, 640, 480) == 0); glViewport(0, 0, 640, 480); CHECK(glGetError() == 0);

	/* pace: every refresh, every second one, as fast as it goes */
	papp_disp_info_t di; papp_disp_info(&di); double f = rate(gl, 90), hz = di.refresh_hz; papp_gpu_stats_t st; CHECK(G->stats(gl, &st) == 0);
	papp_log("interval 1: %.1f frames per s, %d dropped, %d us to the screen, waited %d us\n", f, (int)st.dropped, (int)st.last_present_us, (int)st.wait_us);
	CHECK(f > hz * 0.97 && f < hz * 1.06 && st.frames >= 120 && st.last_present_us > 0 && st.last_present_us < 60000);
	/* a second context: the first keeps what it has, make_current goes back and forth */
	b = c; b.swap_interval = 2; b.buffers = 2; CHECK(G->create(&b, gl, &g2) == 0); if (!g2) return bad;
	program(); f = rate(g2, 40); G->stats(g2, &st); papp_log("interval 2: %.1f frames per s, %d dropped\n", f, (int)st.dropped); CHECK(f > hz * 0.47 && f < hz * 0.53 && !st.dropped);
	CHECK(G->make_current(gl) == 0 && G->present(g2, 0) == PAPP_E_ARG); glGetIntegerv(GL_VIEWPORT, v); CHECK(v[2] == 640); G->destroy(g2);
	b.swap_interval = 0; b.buffers = 3; b.width = 160; b.height = 120; CHECK(G->create(&b, NULL, &g2) == 0); if (!g2) return bad;
	program(); f = rate(g2, 600); G->stats(g2, &st); papp_log("interval 0: %.1f frames per s, %d of %d dropped\n", f, (int)st.dropped, (int)st.frames); CHECK(f > hz * 1.5 && st.dropped > 100 && st.dropped < st.frames - 60 * 600 / f / 2); G->destroy(g2);
	CHECK(G->make_current(gl) == 0); G->destroy(gl); G->destroy(gl);                 /* twice: not known any more */

	/* other formats */
	c.format = PAPP_PIXFMT_XRGB8888; c.depth_bits = 24; c.stencil_bits = 8; CHECK(G->create(&c, NULL, &gl) == 0);
	if (gl) { program(); picture(640, 480); glGetIntegerv(GL_RED_BITS, &r); glGetIntegerv(GL_STENCIL_BITS, &d); CHECK(r == 8 && d == 8 && at(320, 240, 0, 255, 0) && G->present(gl, 0) == 0);
		glEnable(GL_STENCIL_TEST); glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT); glStencilFunc(GL_ALWAYS, 1, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); rect(0, 0, 100, 100, 1, 0, 0, 1);
		glStencilFunc(GL_NOTEQUAL, 1, 255); rect(50, 50, 100, 100, 0, 1, 0, 1); CHECK(at(75, 75, 255, 0, 0) && at(125, 125, 0, 255, 0)); G->destroy(gl); }
	c = cfg(320, 240); c.samples = 4; int e = G->create(&c, NULL, &gl); CHECK(in.max_samples >= 4 ? e == 0 : e == PAPP_E_UNSUPPORTED);
	if (gl) { program(); picture(320, 240); glGetIntegerv(GL_SAMPLES, &p); CHECK(p == 4 && at(16, 16, 255, 255, 0) && G->present(gl, 0) == 0); G->destroy(gl); }
	/* nothing is left behind */
	int64_t t = papp_time_us(); for (int i = 0; i < 40; i++) { c = cfg(640, 480); CHECK(G->create(&c, NULL, &gl) == 0); if (!gl) break; glClear(GL_COLOR_BUFFER_BIT); CHECK(G->present(gl, 0) == 0); G->destroy(gl); }
	papp_log("40 contexts, one frame each: %d ms\n", (int)(papp_time_us() - t) / 1000);
	if (PAPP_GL_HAS(&in, PAPP_GL_21)) fixed();
	return bad;
}

/* -- OpenGL 2.1, by get_proc: this file is written against the ES header -- */
#define GLF(ret, n, ...) ret (*n)(__VA_ARGS__) = (ret (*)(__VA_ARGS__))G->get_proc(#n)
static void fixed_picture(int w, int h)
{
	GLF(void, glBegin, unsigned); GLF(void, glEnd, void); GLF(void, glColor3f, float, float, float); GLF(void, glVertex2i, int, int); GLF(void, glMatrixMode, unsigned); GLF(void, glLoadIdentity, void); GLF(void, glOrtho, double, double, double, double, double, double);
	glViewport(0, 0, w, h); glClearColor(0, 0, 0.5f, 1); glClear(GL_COLOR_BUFFER_BIT); glMatrixMode(0x1701); glLoadIdentity(); glOrtho(0, w, h, 0, -1, 1); glMatrixMode(0x1700); glLoadIdentity();
	const int q[6][7] = { { 0, 0, w, 4, 1, 1, 1 }, { 0, 0, 32, 32, 1, 1, 0 }, { w - 32, h - 32, 32, 32, 1, 0, 1 }, { w / 2 - 100, h / 2 - 20, 40, 40, 1, 0, 0 }, { w / 2 - 20, h / 2 - 20, 40, 40, 0, 1, 0 }, { w / 2 + 60, h / 2 - 20, 40, 40, 0, 0, 1 } };
	glBegin(7);                                                        /* GL_QUADS */
	for (int i = 0; i < 6; i++) { const int *r = q[i]; glColor3f(r[4], r[5], r[6]); glVertex2i(r[0], r[1]); glVertex2i(r[0] + r[2], r[1]); glVertex2i(r[0] + r[2], r[1] + r[3]); glVertex2i(r[0], r[1] + r[3]); }
	glEnd();
}
static void fixed(void)
{
	papp_gpu_cfg_t c = cfg(640, 480); papp_gl_t *gl; c.api = PAPP_GL_21; CHECK(G->create(&c, NULL, &gl) == 0); if (!gl) return;
	papp_log("GL 2.1: %s, GLSL %s\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
	fixed_picture(640, 480); CHECK(at(16, 16, 255, 255, 0) && at(620, 470, 255, 0, 255) && at(320, 240, 0, 255, 0) && at(100, 100, 0, 0, 128) && glGetError() == 0 && G->present(gl, 0) == 0);
	GLF(unsigned, glGenLists, int); GLF(void, glNewList, unsigned, unsigned); GLF(void, glEndList, void); GLF(void, glCallList, unsigned);
	GLuint l = glGenLists(1); glNewList(l, 0x1300); fixed_picture(640, 480); glEndList(); glClearColor(1, 1, 1, 1); glClear(GL_COLOR_BUFFER_BIT); glCallList(l); CHECK(at(16, 16, 255, 255, 0) && at(240, 240, 255, 0, 0) && glGetError() == 0 && G->present(gl, 0) == 0);
	G->destroy(gl);
}

int main(int argc, char **argv)
{
	const char *m = argc > 1 ? argv[1] : ""; int64_t t0 = papp_time_us(); papp_gl_t *gl;
	if (!(G = papp_gpu())) { papp_log("no GPU interface\n"); return 99; }
	if (!*m) { checks(); papp_log("gpu_test: %d failed\n", bad); return bad; }
	papp_gpu_cfg_t c = cfg(640, 480); bool old = argc > 2 && !strcmp(argv[2], "gl21");
	if (argc > 2 && !strcmp(argv[2], "8888")) c.format = PAPP_PIXFMT_XRGB8888;
	if (old) c.api = PAPP_GL_21;
	if (argc > 3) c.scale = atoi(argv[3]);
	int e = G->create(&c, NULL, &gl); if (e) { papp_log("create: %d\n", e); return 98; }
	if (!old) program();
	int layers = !strcmp(m, "busy") ? argc > 2 ? atoi(argv[2]) : 200 : 0; int64_t end = papp_time_us() + (argc > 4 ? atoi(argv[4]) : 3) * 1000000LL; int n = 0;
	for (;;) {
		if (old) fixed_picture(640, 480); else picture(640, 480);
		if (layers) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); for (int i = 0; i < layers; i++) rect(0, 0, 640, 480, 0.2f, 0.4f, 0.1f, 0.05f); }
		if ((e = G->present(gl, 0))) break;
		n++;
		if (n == 1) papp_log("first frame handed over %d ms after main()\n", (int)(papp_time_us() - t0) / 1000);
		if (!strcmp(m, "start") && n == 2) return 0;
		if (!strcmp(m, "hang") && n == 5) { papp_log("hanging on purpose\n"); for (volatile int i = 0;; i++); }
		if (!strcmp(m, "show") && papp_time_us() > end) break;
	}
	papp_log("%d frames, %d\n", n, e);
	return e == PAPP_E_EXIT ? 7 : e ? 97 : bad;
}
