/* How fast is the GPU, and the way to it?  gpu_bench [seconds per part] [minutes to go on for]
 * Every part shows its frames with interval 1 and does more work per frame until 60 per second are no longer reached, so
 * the numbers are what a game can count on, not what a benchmark without a display gets. At the end of a long run: any GL error? */
#include "papp/papp.h"
#include "papp/gpu.h"
#include <GLES2/gl2.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
PAPP_MANIFEST(.id = "test.gpubench", .name = "GPU benchmark", .version = PAPP_APP_VERSION);
enum { W = 640, H = 480, TEX = 256, GRID = 64 };
static const papp_if_gpu_t *G; static papp_gl_t *gl; static GLuint prog, tex[2]; static GLint u_m, u_k; static float hz;
static uint16_t idx[GRID * GRID * 6]; static uint32_t *px;

static GLuint shader(GLenum t, const char *s) { GLuint h = glCreateShader(t); glShaderSource(h, 1, &s, NULL); glCompileShader(h); glAttachShader(prog, h); return h; }
static void quad(float x, float y, float w, float h) { glUniform4f(u_m, x, y, w, h); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
static void fill(int n) { glUniform1f(u_k, 0); glEnable(GL_BLEND); for (int i = 0; i < n; i++) quad(-1, -1, 2, 2); }
static void fill_tex(int n) { glUniform1f(u_k, 1); glEnable(GL_BLEND); for (int i = 0; i < n; i++) quad(-1, -1, 2, 2); }
static void draws(int n) { glUniform1f(u_k, 0); glDisable(GL_BLEND); for (int i = 0; i < n; i++) quad(i % 80 / 40.0f - 1, i / 80 % 60 / 30.0f - 1, 0.02f, 0.02f); }
static void draws_tex(int n) { glUniform1f(u_k, 1); glDisable(GL_BLEND); for (int i = 0; i < n; i++) { glBindTexture(GL_TEXTURE_2D, tex[i & 1]); quad(i % 80 / 40.0f - 1, i / 80 % 60 / 30.0f - 1, 0.02f, 0.02f); } }
static GLuint vb[2];
static void triangles(int n)       /* n thousand */
{
	glUniform1f(u_k, 0); glDisable(GL_BLEND); glUniform4f(u_m, -1, -1, 2, 2); glBindBuffer(GL_ARRAY_BUFFER, vb[1]); glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vb[0]);
	for (int left = n * 1000; left > 0; left -= GRID * GRID * 2) glDrawElements(GL_TRIANGLES, (left > GRID * GRID * 2 ? GRID * GRID * 2 : left) * 3, GL_UNSIGNED_SHORT, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}
static void upload(int n) { glUniform1f(u_k, 1); glDisable(GL_BLEND); for (int i = 0; i < n; i++) { px[i] = i; glBindTexture(GL_TEXTURE_2D, tex[i & 1]); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, TEX, TEX, GL_RGBA, GL_UNSIGNED_BYTE, px); quad(-1, -1, 0.5f, 0.5f); } }
static const float corners[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
static GLuint vq;

static int frame(void (*part)(int), int n)
{
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glBindBuffer(GL_ARRAY_BUFFER, vq); glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, 0); glBindTexture(GL_TEXTURE_2D, tex[0]);
	part(n);
	return G->present(gl, 0);
}
static bool keeps_up(void (*part)(int), int n, float secs)
{
	int f = 0; for (int i = 0; i < 5; i++) if (frame(part, n)) return false;
	int64_t t = papp_time_us(), e = t + secs * 1e6f; while (papp_time_us() < e) { if (frame(part, n)) return false; f++; }
	return f * 1e6f / (papp_time_us() - t) > hz * 0.98f;
}
int main(int argc, char **argv)
{
	static const struct { const char *name, *unit; void (*f)(int); int from; float mul; } parts[] = {
		{ "fill, blended", "million pixels per s", fill, 4, W * H / 1e6f }, { "fill, texture, blended", "million pixels per s", fill_tex, 4, W * H / 1e6f }, { "triangles", "thousand per s", triangles, 4, 1 },
		{ "draw calls", "per frame at 60 Hz", draws, 50, 0 }, { "draw calls, each another texture", "per frame at 60 Hz", draws_tex, 50, 0 }, { "texture upload", "MB per s", upload, 1, TEX * TEX * 4 / 1e6f } };
	float secs = argc > 1 ? atof(argv[1]) : 0.6f; int minutes = argc > 2 ? atoi(argv[2]) : 0;
	papp_gpu_cfg_t c = { .width = W, .height = H, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_RGB565, .depth_bits = 16, .swap_interval = 1 }; papp_gpu_info_t in; papp_disp_info_t di;
	if (!(G = papp_gpu()) || G->info(&in) || G->create(&c, NULL, &gl)) { papp_log("no GPU\n"); return 1; }
	papp_disp_info(&di); hz = di.refresh_hz; prog = glCreateProgram();
	shader(GL_VERTEX_SHADER, "attribute vec2 a; uniform vec4 m; varying vec2 t; void main() { t = a; gl_Position = vec4(m.xy + a * m.zw, 0.0, 1.0); }");
	shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform float k; uniform sampler2D s; varying vec2 t; void main() { gl_FragColor = k > 0.5 ? texture2D(s, t) : vec4(t, 0.3, 0.1); }");
	glBindAttribLocation(prog, 0, "a"); glLinkProgram(prog); glUseProgram(prog); u_m = glGetUniformLocation(prog, "m"); u_k = glGetUniformLocation(prog, "k"); glEnableVertexAttribArray(0); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	px = malloc(TEX * TEX * 4); for (int i = 0; i < TEX * TEX; i++) px[i] = 0x20000000u | (i * 2654435761u >> 8);
	glGenTextures(2, tex); for (int i = 0; i < 2; i++) { glBindTexture(GL_TEXTURE_2D, tex[i]); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TEX, TEX, 0, GL_RGBA, GL_UNSIGNED_BYTE, px); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); }
	static float v[(GRID + 1) * (GRID + 1) * 2]; int k = 0;
	for (int y = 0; y <= GRID; y++) for (int x = 0; x <= GRID; x++) { v[k++] = (float)x / GRID; v[k++] = (float)y / GRID; }
	for (int y = k = 0; y < GRID; y++) for (int x = 0; x < GRID; x++) { int a = y * (GRID + 1) + x, q[6] = { a, a + 1, a + GRID + 1, a + 1, a + GRID + 2, a + GRID + 1 }; for (int i = 0; i < 6; i++) idx[k++] = q[i]; }
	glGenBuffers(2, vb); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vb[0]); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); glBindBuffer(GL_ARRAY_BUFFER, vb[1]); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
	glGenBuffers(1, &vq); glBindBuffer(GL_ARRAY_BUFFER, vq); glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
	papp_log("%s, %dx%d\n", in.renderer, W, H); int best[6];
	for (int64_t e = papp_time_us() + 1000000; papp_time_us() < e;) if (frame(fill, 12)) return 7;      /* the clock of the GPU goes up first */
	for (int i = 0; i < 6; i++) {
		int lo = 0, hi = parts[i].from;                                    /* doubled until it is too much, then halved in between */
		while (hi < 100000 && keeps_up(parts[i].f, hi, secs)) { lo = hi; hi *= 2; }
		while (hi - lo > (lo > 10 ? lo / 10 : 1) && !papp_exit_requested()) { int m = (lo + hi) / 2; if (keeps_up(parts[i].f, m, secs)) lo = m; else hi = m; }
		if (papp_exit_requested()) return 7;
		best[i] = lo; papp_log("%-34s %8.0f %s\n", parts[i].name, parts[i].mul ? lo * parts[i].mul * hz : lo, parts[i].unit);
	}
	int64_t t = papp_time_us(), e = t + minutes * 60000000LL, tell = t + 60000000; long n = 0, late = 0; papp_gpu_stats_t st;
	for (int64_t was = t, now; papp_time_us() < e; was = now) {            /* everything at once, about a full load */
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glBindBuffer(GL_ARRAY_BUFFER, vq); glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, 0); glBindTexture(GL_TEXTURE_2D, tex[0]);
		upload(best[5] / 5 + 1); fill_tex(best[1] / 4); draws(best[3] / 5); draws_tex(best[4] / 5); triangles(best[2] / 4);
		int r = G->present(gl, 0); if (r) return r == PAPP_E_EXIT ? 7 : 2;
		n++; now = papp_time_us(); if (now - was > 1500000 / hz) late++;
		if (now > tell) { tell += 60000000; papp_log("%d min: %.1f frames per s, %ld late, GL error %x\n", (int)((now - t) / 60000000), n * 1e6 / (now - t), late, glGetError()); }
	}
	G->stats(gl, &st); int err = glGetError(); papp_log("GL error %x, %d frames\n", err, (int)st.frames); free(px);
	return err != 0;
}
