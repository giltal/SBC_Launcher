/* The GPU, OpenGL ES 2.0: every board has it. All tests draw into a picture of a fixed size that is not shown, so neither the TV nor its 60 Hz counts. */
#include "bench.h"
#include "papp/gpu.h"
#include <GLES2/gl2.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static papp_gl_t *s_gl; static papp_gpu_info_t s_in; static GLuint s_show, s_showtex, s_quad; static int s_showw, s_showh;
const char *gpu_name(void) { return s_in.renderer; }

static GLuint shader(GLenum t, const char *s) { GLint ok; char l[400]; GLuint h = glCreateShader(t); glShaderSource(h, 1, &s, NULL); glCompileShader(h); glGetShaderiv(h, GL_COMPILE_STATUS, &ok); if (!ok) { glGetShaderInfoLog(h, sizeof l, NULL, l); papp_log("bench: shader: %s\n", l); } return h; }
static GLuint program(const char *v, const char *f)
{
	GLuint p = glCreateProgram(), a = shader(GL_VERTEX_SHADER, v), b = shader(GL_FRAGMENT_SHADER, f); GLint ok; glAttachShader(p, a); glAttachShader(p, b); glBindAttribLocation(p, 0, "a"); glBindAttribLocation(p, 1, "n"); glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok); glDeleteShader(a); glDeleteShader(b);
	if (!ok) papp_log("bench: program does not link\n"); glUseProgram(p); glUniform1i(glGetUniformLocation(p, "s"), 0); return p;
}
#define V_QUAD "attribute vec2 a; uniform vec4 r; varying vec2 t; void main() { t = a; gl_Position = vec4(r.xy + a * r.zw, 0.0, 1.0); }"
#define FP "precision mediump float; varying vec2 t; uniform sampler2D s; uniform vec4 c; "
static GLint s_r, s_c; static void use(GLuint p) { glUseProgram(p); s_r = glGetUniformLocation(p, "r"); s_c = glGetUniformLocation(p, "c"); glUniform4f(s_r, -1, -1, 2, 2); glUniform4f(s_c, 0.5f, 0.5f, 0.5f, 0.5f); glBindBuffer(GL_ARRAY_BUFFER, s_quad); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL); glEnableVertexAttribArray(0); glDisableVertexAttribArray(1); }
static void quad(void) { glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
static GLuint texture(int w, int h, GLenum fmt, GLenum type, const void *px, GLenum filter) { GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter == GL_NEAREST ? GL_NEAREST : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, type, px); return t; }

/* a picture to draw into */
typedef struct { GLuint fb, tex, z; int w, h; } tgt_t;
static bool target(tgt_t *t, int w, int h)
{
	t->w = w; t->h = h; t->tex = texture(w, h, GL_RGBA, GL_UNSIGNED_BYTE, NULL, GL_LINEAR); glGenRenderbuffers(1, &t->z); glBindRenderbuffer(GL_RENDERBUFFER, t->z); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
	glGenFramebuffers(1, &t->fb); glBindFramebuffer(GL_FRAMEBUFFER, t->fb); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t->z);
	bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE; if (!ok) papp_log("bench: no picture of %dx%d to draw into\n", w, h); glViewport(0, 0, w, h); return ok;
}
static void target_free(tgt_t *t) { glBindFramebuffer(GL_FRAMEBUFFER, 0); glDeleteFramebuffers(1, &t->fb); glDeleteRenderbuffers(1, &t->z); glDeleteTextures(1, &t->tex); }

/* draws pictures for at least 1.5 s and waits until the GPU is done; `n` is the amount in one picture, made so large that a picture takes 10 ms or more. Units a second, best of 2 */
static double s_ms; typedef void (*draw_t)(int n);
static double rate(draw_t d, int n, int most)
{
	for (;;) { glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); d(n); glFinish(); int64_t t = papp_time_us(); for (int i = 0; i < 2; i++) { glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); d(n); glFlush(); } glFinish(); t = (papp_time_us() - t) / 2; if (t >= 10000 || n >= most) break; n = n * 2 > most ? most : n * 2; }
	double best = 0;
	for (int k = 0; k < 2; k++) { int f = 0; int64_t t = papp_time_us(), now; do { for (int i = 0; i < 4; i++, f++) { glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); d(n); glFlush(); } glFinish(); now = papp_time_us(); } while (now - t < (g_brief ? 20000 : 1500000) && !stopped()); double r = (double)f * n * 1e6 / (double)(now - t); if (r > best) { best = r; s_ms = (double)(now - t) / 1000 / f; } }
	return best;
}

/* ── one property each */
static void d_layers(int n) { for (int i = 0; i < n; i++) quad(); }                       /* n layers over the whole picture, each mixed with the one below: none can be left out */
static void d_calls(int n) { for (int i = 0; i < n; i++) { glUniform4f(s_r, -1 + (float)(i % 100) * 0.02f, -1 + (float)(i / 100 % 100) * 0.02f, 0.01f, 0.01f); quad(); } }
static int s_tris; static GLuint s_vb, s_ib; static void d_grid(int n) { for (int i = 0; i < n; i++) glDrawElements(GL_TRIANGLES, s_tris * 3, GL_UNSIGNED_SHORT, NULL); }
static uint8_t *s_px; static void d_upload(int n) { for (int i = 0; i < n; i++) { s_px[i * 64 % 4096]++; glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 640, 480, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, s_px); quad(); } }

/* ── a scene as a game has it: 60 rings with a texture, light from one side and a shine, fog, a floor, a sky. 92 160 triangles, 61 draw calls */
#define RINGS 60
#define RU 48
#define RV 16
static GLuint s_scene, s_rvb, s_rib, s_stex; static GLint s_um, s_uvp, s_ucol; static bool s_ready;
static void mul(const float *a, const float *b, float *o) { for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3]; }
static void scene_make(void)
{
	if (s_ready) return; s_ready = true;
	s_scene = program("attribute vec4 a; attribute vec4 n; uniform mat4 m, vp; varying vec2 t; varying vec3 N; varying vec4 f; void main() { vec4 p = m * vec4(a.xyz, 1.0); t = vec2(a.w, n.w); N = mat3(m[0].xyz, m[1].xyz, m[2].xyz) * n.xyz; gl_Position = vp * p; f = vec4(clamp(gl_Position.w * 0.022 - 0.1, 0.0, 1.0)); }",
		"precision mediump float; varying vec2 t; varying vec3 N; varying vec4 f; uniform sampler2D s; uniform vec4 c; void main() { vec3 n = normalize(N); float d = max(dot(n, vec3(0.48, 0.64, 0.6)), 0.0); float h = max(dot(n, vec3(0.26, 0.35, 0.9)), 0.0); h *= h; h *= h; h *= h; vec3 k = texture2D(s, t).rgb * c.rgb * (0.25 + 0.85 * d) + h * 0.5; gl_FragColor = vec4(mix(k, vec3(0.42, 0.55, 0.72), f.x), 1.0); }");
	s_um = glGetUniformLocation(s_scene, "m"); s_uvp = glGetUniformLocation(s_scene, "vp"); s_ucol = glGetUniformLocation(s_scene, "c");
	static float v[(RU + 1) * (RV + 1) + 4][8]; static uint16_t ix[RU * RV * 6 + 6]; int n = 0, q = 0;
	for (int i = 0; i <= RU; i++) for (int j = 0; j <= RV; j++) { float a = (float)i / RU * 6.2831853f, b = (float)j / RV * 6.2831853f, r = 1 + 0.36f * cosf(b); float *o = v[n++]; o[0] = r * cosf(a); o[1] = r * sinf(a); o[2] = 0.36f * sinf(b); o[3] = (float)i / RU * 6; o[4] = cosf(b) * cosf(a); o[5] = cosf(b) * sinf(a); o[6] = sinf(b); o[7] = (float)j / RV * 2; }
	for (int i = 0; i < RU; i++) for (int j = 0; j < RV; j++) { int a = i * (RV + 1) + j, b = a + RV + 1; ix[q++] = (uint16_t)a; ix[q++] = (uint16_t)b; ix[q++] = (uint16_t)(a + 1); ix[q++] = (uint16_t)(a + 1); ix[q++] = (uint16_t)b; ix[q++] = (uint16_t)(b + 1); }
	static const float fl[4][8] = { { -60, -4, -60, 0, 0, 1, 0, 0 }, { 60, -4, -60, 30, 0, 1, 0, 0 }, { -60, -4, 60, 0, 0, 1, 0, 30 }, { 60, -4, 60, 30, 0, 1, 0, 30 } }; memcpy(v[n], fl, sizeof fl); static const int fi[6] = { 0, 2, 1, 1, 2, 3 }; for (int i = 0; i < 6; i++) ix[q++] = (uint16_t)(n + fi[i]);
	glGenBuffers(1, &s_rvb); glBindBuffer(GL_ARRAY_BUFFER, s_rvb); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW); glGenBuffers(1, &s_rib); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_rib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof ix, ix, GL_STATIC_DRAW);
	uint8_t *p = malloc(256 * 256 * 3); for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) { int k = ((x >> 5) ^ (y >> 5)) & 1, e = (x & 31) < 2 || (y & 31) < 2; uint8_t g = (uint8_t)((e ? 90 : k ? 235 : 165) + ((x * 37 ^ y * 91) & 15)); uint8_t *o = p + (y * 256 + x) * 3; o[0] = g; o[1] = g; o[2] = (uint8_t)(g - 10); }
	s_stex = texture(256, 256, GL_RGB, GL_UNSIGNED_BYTE, p, GL_LINEAR_MIPMAP_LINEAR); glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT); free(p);
}
static void scene(float t, float aspect)
{
	glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glClearColor(0.42f, 0.55f, 0.72f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glUseProgram(s_scene); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, s_stex);
	glBindBuffer(GL_ARRAY_BUFFER, s_rvb); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_rib); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, NULL); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16); glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
	float f = 1.6f, zn = 0.5f, zf = 100, pr[16] = { f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (zf + zn) / (zn - zf), -1, 0, 0, 2 * zf * zn / (zn - zf), 0 }, a = t * 0.25f, c = cosf(a), s = sinf(a), vw[16] = { c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 0, -0.6f, -17, 1 }, vp[16]; mul(pr, vw, vp); glUniformMatrix4fv(s_uvp, 1, GL_FALSE, vp);
	for (int i = 0; i < RINGS; i++) {
		float h = (float)i * 2.399963f, d = 1.7f * sqrtf((float)i + 0.6f), u = t * (0.6f + (float)(i % 7) * 0.13f) + (float)i, cu = cosf(u), su = sinf(u), y = sinf(t * 0.8f + (float)i * 0.7f) * 1.5f, m[16] = { cu, 0, -su, 0, su * 0.6f, 0.8f, cu * 0.6f, 0, su * 0.8f, -0.6f, cu * 0.8f, 0, d * cosf(h), y, d * sinf(h), 1 };
		glUniformMatrix4fv(s_um, 1, GL_FALSE, m); glUniform4f(s_ucol, 0.55f + 0.45f * cosf(h), 0.55f + 0.45f * cosf(h + 2.1f), 0.55f + 0.45f * cosf(h + 4.2f), 1); glDrawElements(GL_TRIANGLES, RU * RV * 6, GL_UNSIGNED_SHORT, NULL);
	}
	static const float id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; glUniformMatrix4fv(s_um, 1, GL_FALSE, id); glUniform4f(s_ucol, 0.5f, 0.6f, 0.45f, 1); glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (void *)(RU * RV * 6 * sizeof(uint16_t))); glDisable(GL_DEPTH_TEST);
}
static float s_aspect; static void d_scene(int n) { static int k; for (int i = 0; i < n; i++) scene((float)k++ / 60, s_aspect); }

/* the last picture of a test on the screen, so that the user sees something; and it must not be empty */
static bool peek(tgt_t *t, const char *what)
{
	uint8_t p[4][4]; glBindFramebuffer(GL_FRAMEBUFFER, t->fb); for (int i = 0; i < 4; i++) glReadPixels(t->w * (i * 2 + 1) / 8, t->h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p[i]); GLenum e = glGetError(); bool all0 = true; for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) if (p[i][k]) all0 = false;
	if (e || all0) { papp_log("bench: %s: GL error %x, %s: no result\n", what, e, all0 ? "nothing was drawn" : "drawn"); return false; } return true;
}
static void present_target(tgt_t *t)
{
	glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, 1280, 720); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t->tex); use(s_show); glUniform4f(s_r, -1, -1, 2, 2); quad(); papp_gpu()->present(s_gl, 0); glBindFramebuffer(GL_FRAMEBUFFER, t->fb); glViewport(0, 0, t->w, t->h);
}

bool gpu_open(void)
{
	papp_gpu_cfg_t c = { .width = 1280, .height = 720, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_RGB565, .depth_bits = 16, .swap_interval = 1 };
	if (!papp_gpu() || papp_gpu()->info(&s_in) != PAPP_E_OK || papp_gpu()->create(&c, NULL, &s_gl) != PAPP_E_OK) return false;
	static const float q[] = { 0, 0, 1, 0, 0, 1, 1, 1 }; glGenBuffers(1, &s_quad); glBindBuffer(GL_ARRAY_BUFFER, s_quad); glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW); s_show = program(V_QUAD, FP "void main() { gl_FragColor = vec4(texture2D(s, t).rgb, 1.0); }"); return true;
}
void gpu_close(void) { if (s_gl) papp_gpu()->destroy(s_gl); s_gl = NULL; }
bool gpu_show(const uint16_t *px, int w, int h)
{
	glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, 1280, 720); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glActiveTexture(GL_TEXTURE0);
	if (!s_showtex) { s_showtex = texture(w, h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, px, GL_NEAREST); s_showw = w; s_showh = h; } else { glBindTexture(GL_TEXTURE_2D, s_showtex); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, s_showw, s_showh, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, px); }
	use(s_show); glUniform4f(s_r, -1, 1, 2, -2); quad(); return papp_gpu()->present(s_gl, 0) == PAPP_E_OK;
}

void gpu_run(void)
{
	tgt_t t; if (!step("GPU", "filling with colour")) return; if (!target(&t, 1280, 720)) { target_free(&t); return; } const double mpix = 1280 * 720 / 1e6; glClearColor(0.1f, 0.1f, 0.1f, 1);
	GLuint col = program(V_QUAD, FP "void main() { gl_FragColor = c; }"), tx = program(V_QUAD, FP "void main() { gl_FragColor = texture2D(s, t) * c; }");
	/* 32 rounds of four multiply-adds, and nothing else to wait for */
	GLuint alu = program(V_QUAD, FP "void main() { vec4 v = vec4(t, 1.0 - t) * 0.5 + 0.2, k = c * 0.8 + 0.05; "
		"v = v * k + t.xyxy; v = v * k.yzwx + 0.11; v = v * k + v.wxyz * 0.3; v = v * k.wxyz + 0.07; v = v * k + t.yxyx; v = v * k.yzwx + 0.13; v = v * k + v.zwxy * 0.3; v = v * k.wxyz + 0.05; "
		"v = v * k + t.xyxy; v = v * k.yzwx + 0.12; v = v * k + v.wxyz * 0.3; v = v * k.wxyz + 0.08; v = v * k + t.yxyx; v = v * k.yzwx + 0.14; v = v * k + v.zwxy * 0.3; v = v * k.wxyz + 0.06; "
		"v = v * k + t.xyxy; v = v * k.yzwx + 0.10; v = v * k + v.wxyz * 0.3; v = v * k.wxyz + 0.09; v = v * k + t.yxyx; v = v * k.yzwx + 0.15; v = v * k + v.zwxy * 0.3; v = v * k.wxyz + 0.04; gl_FragColor = vec4(fract(v.xyz), 0.5); }");
	uint8_t *p = malloc(1024 * 1024 * 4); for (int i = 0; i < 1024 * 1024; i++) { uint32_t x = (uint32_t)i * 2654435761u; memcpy(p + i * 4, &x, 4); p[i * 4 + 3] = 128; } GLuint t1 = texture(1024, 1024, GL_RGBA, GL_UNSIGNED_BYTE, p, GL_LINEAR); s_px = p;
	glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); double r;
	use(col); r = rate(d_layers, 8, 256) * mpix; if (peek(&t, "fill")) res_set("gpu.fill", r, "Mpixel/s"); present_target(&t);
	if (!step("GPU", "filling with a texture")) goto out; glBindFramebuffer(GL_FRAMEBUFFER, t.fb); glViewport(0, 0, t.w, t.h); glBindTexture(GL_TEXTURE_2D, t1); glEnable(GL_BLEND); use(tx); r = rate(d_layers, 8, 256) * mpix; if (peek(&t, "texture")) res_set("gpu.texture", r, "Mpixel/s"); present_target(&t);
	if (!step("GPU", "calculating")) goto out; glBindFramebuffer(GL_FRAMEBUFFER, t.fb); glViewport(0, 0, t.w, t.h); glEnable(GL_BLEND); use(alu); r = rate(d_layers, 1, 64) * mpix; if (peek(&t, "shader")) res_set("gpu.shader", r, "Mpixel/s"); present_target(&t);
	if (!step("GPU", "triangles")) goto out;
	{
		enum { N = 128 }; float (*v)[4] = malloc(N * N * sizeof *v); uint16_t *ix = malloc((N - 1) * (N - 1) * 6 * 2); int q = 0; for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) { float *o = v[y * N + x]; o[0] = (float)x / (N - 1) * 1.8f - 0.9f; o[1] = (float)y / (N - 1) * 1.8f - 0.9f; o[2] = 0.5f * sinf((float)x * 0.1f) * cosf((float)y * 0.1f); o[3] = 1; }
		for (int y = 0; y < N - 1; y++) for (int x = 0; x < N - 1; x++) { int a = y * N + x; ix[q++] = (uint16_t)a; ix[q++] = (uint16_t)(a + 1); ix[q++] = (uint16_t)(a + N); ix[q++] = (uint16_t)(a + N); ix[q++] = (uint16_t)(a + 1); ix[q++] = (uint16_t)(a + N + 1); } s_tris = q / 3;
		GLuint g = program("attribute vec4 a; uniform mat4 m; varying vec4 c; void main() { gl_Position = m * a; float d = a.z + 0.5; c = vec4(d, 1.0 - d, 0.6, 1.0); }", "precision mediump float; varying vec4 c; void main() { gl_FragColor = c; }"); static const float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
		glGenBuffers(1, &s_vb); glGenBuffers(1, &s_ib); glBindBuffer(GL_ARRAY_BUFFER, s_vb); glBufferData(GL_ARRAY_BUFFER, N * N * 16, v, GL_STATIC_DRAW); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, q * 2, ix, GL_STATIC_DRAW); free(v); free(ix);
		glBindFramebuffer(GL_FRAMEBUFFER, t.fb); glViewport(0, 0, t.w, t.h); glDisable(GL_BLEND); glUniformMatrix4fv(glGetUniformLocation(g, "m"), 1, GL_FALSE, m); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, NULL); glEnableVertexAttribArray(0); glDisableVertexAttribArray(1);
		r = rate(d_grid, 1, 64) * s_tris / 1e6; if (peek(&t, "triangles")) res_set("gpu.triangles", r, "Mtriangles/s"); present_target(&t); glDeleteBuffers(1, &s_vb); glDeleteBuffers(1, &s_ib); glDeleteProgram(g); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}
	if (!step("GPU", "draw calls")) goto out; glBindFramebuffer(GL_FRAMEBUFFER, t.fb); glViewport(0, 0, t.w, t.h); glDisable(GL_BLEND); glClearColor(0.1f, 0.1f, 0.1f, 1); use(col); r = rate(d_calls, 500, 20000) / 1000; if (peek(&t, "draw calls")) res_set("gpu.calls", r, "thousand/s"); present_target(&t);
	if (!step("GPU", "new pictures from memory")) goto out; { GLuint u = texture(640, 480, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, p, GL_LINEAR); glBindFramebuffer(GL_FRAMEBUFFER, t.fb); glViewport(0, 0, t.w, t.h); glDisable(GL_BLEND); use(s_show); r = rate(d_upload, 1, 1) * 640 * 480 * 2 / 1e6; if (peek(&t, "upload")) res_set("gpu.upload", r, "MB/s"); present_target(&t); glDeleteTextures(1, &u); }
	target_free(&t); glDeleteTextures(1, &t1); t1 = 0; scene_make();
	static const int k_s[3][2] = { { 640, 480 }, { 1280, 720 }, { 1920, 1080 } };
	for (int i = 0; i < 3; i++) {
		char w[40], k[40]; snprintf(w, sizeof w, "a game's scene at %d x %d", k_s[i][0], k_s[i][1]); if (!step("GPU", w)) break; if (s_in.max_texture < k_s[i][0]) continue; tgt_t g; if (!target(&g, k_s[i][0], k_s[i][1])) { target_free(&g); continue; }
		s_aspect = (float)g.w / (float)g.h; r = rate(d_scene, 1, 1); snprintf(k, sizeof k, "gpu.scene.%d", k_s[i][1]); if (peek(&g, w)) res_set(k, r, "frames/s"); present_target(&g); target_free(&g);
	}
	free(p); glDeleteProgram(col); glDeleteProgram(tx); glDeleteProgram(alu); return;
out: target_free(&t); glDeleteTextures(1, &t1); free(p); glDeleteProgram(col); glDeleteProgram(tx); glDeleteProgram(alu);
}

/* the heat test's picture: the scene at 1280 x 720, on the screen, as fast as it goes */
static tgt_t s_ht; void heat_begin(void) { scene_make(); target(&s_ht, 1280, 720); } void heat_end(void) { target_free(&s_ht); }
bool heat_frame(float t) { glBindFramebuffer(GL_FRAMEBUFFER, s_ht.fb); glViewport(0, 0, 1280, 720); scene(t, 1280.f / 720); glFinish(); return !stopped(); }
void heat_show(void) { present_target(&s_ht); }
