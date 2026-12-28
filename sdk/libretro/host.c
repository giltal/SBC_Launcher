/* host.c - runs a libretro core as an app: the core is linked into it (sdk/libretro/build.py, docs/EMULATORS.md).
 *   (nothing)                      choose a game in the launcher's picker, play it, and choose again
 *   <game> [resume]                that game
 *   <game> speed <seconds> [option=value ...]    as fast as it can, without sound: how much is left; "play" instead of
 *                                  "speed": as in the game. The log then says how fast it was. Speed is counted in sound:
 *                                  some cores do not return for each picture
 * What differs from emulator to emulator is in emu_cfg (made by build.py from emus.py).
 *
 * The sound paces the game: the core runs on the main thread, and writing sound waits for room (not where a core keeps the
 * time itself: own_pace). Pictures drawn by the CPU
 * go to a thread of their own, so that the display never holds up the game; with the GPU the core draws into our frame. */
#include "papp/papp.h"
#include "papp/gpu.h"
#include "libretro.h"
#include "emu_cfg.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

PAPP_MANIFEST(.id = EMU_ID, .name = EMU_NAME, .version = PAPP_APP_VERSION, .main_stack = 8 << 20);

enum { MAX_OPTS = 400, PLAYERS = 4 };
static struct { char *key, *val; } s_opt[MAX_OPTS]; static int s_opts; static bool s_opt_new; static char **s_opt_arg;
static const char *s_game; static char s_state[320], s_sram[320], s_save_dir[200], s_sys[200];
static enum retro_pixel_format s_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
static struct retro_system_av_info s_av; static bool s_quit, s_mute;
static struct retro_hw_render_callback s_hw; static papp_gl_t *s_gl; static bool s_is_gl;
static int s_shown_w, s_shown_h; static unsigned s_rot;
static uint64_t s_pictures, s_doubles;

static void say(enum retro_log_level l, const char *f, ...)
{
	char b[600]; va_list v; if (l < RETRO_LOG_INFO) return;
	va_start(v, f); vsnprintf(b, sizeof b, f, v); va_end(v); papp_log("%s", b);
}
static const char *base(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static void make_dirs(const char *p) { char b[300]; snprintf(b, sizeof b, "%s", p); for (char *s = b + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(b, 0777); *s = '/'; } mkdir(b, 0777); }

/* -- options: the core tells its own with "text; default|other|..."; ours in emu_cfg win -- */
static void opt_set(const char *k, const char *v, size_t n)
{
	int i = 0; while (i < s_opts && strcmp(s_opt[i].key, k)) i++;
	if (i == MAX_OPTS) return;
	if (i == s_opts) { s_opt[i].key = strdup(k); s_opts++; }
	s_opt[i].val = strndup(v, n);                      /* the old one stays: the core may still look at it */
}
static void opts_told(const struct retro_variable *v)
{
	for (; v && v->key; v++) {
		const char *d = v->value ? strchr(v->value, ';') : NULL; if (!d) continue;
		d++; while (*d == ' ') d++;
		opt_set(v->key, d, strcspn(d, "|"));
		for (int i = 0; emu_opts[i][0]; i++) if (!strcmp(emu_opts[i][0], v->key)) {
			size_t n = strlen(emu_opts[i][1]); bool known = false;      /* a value the core does not have would be ignored in silence */
			for (const char *p = d; *p && !known; p += strcspn(p, "|"), p += *p == '|') known = strcspn(p, "|") == n && !strncmp(p, emu_opts[i][1], n);
			if (known) opt_set(v->key, emu_opts[i][1], n); else papp_log("option %s has no value %s: %s\n", v->key, emu_opts[i][1], d);
		}
	}
	for (char **a = s_opt_arg; a && *a; a++) { char *e = strchr(*a, '='); if (e) { *e = 0; opt_set(*a, e + 1, strlen(e + 1)); *e = '='; } }
	for (int i = 0; emu_opts[i][0]; i++) { int k = 0; while (k < s_opts && strcmp(s_opt[k].key, emu_opts[i][0])) k++; if (k == s_opts) papp_log("there is no option %s\n", emu_opts[i][0]); }
}

/* -- the picture, drawn by the CPU -- */
static papp_surface_t *s_surf; static int s_sw, s_sh;
static struct pic { uint16_t *px; int w, h; size_t room; } s_pic[3]; static int s_draw, s_ready = -1, s_show = 1; static bool s_vend;
static pthread_mutex_t s_vm = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t s_vc = PTHREAD_COND_INITIALIZER; static pthread_t s_vt;
static void *video(void *x)
{
	(void)x;
	for (;;) {
		pthread_mutex_lock(&s_vm); while (s_ready < 0 && !s_vend) pthread_cond_wait(&s_vc, &s_vm);
		if (s_vend) { pthread_mutex_unlock(&s_vm); return NULL; }
		int k = s_show; s_show = s_ready; s_ready = -1 - k - 1; pthread_mutex_unlock(&s_vm);      /* -2-k: free again, nothing new */
		struct pic *p = &s_pic[s_show];
		if (!s_surf || s_sw != p->w || s_sh != p->h) {
			if (s_surf) papp_disp_surface_destroy(s_surf);
			papp_surface_cfg_t c = { .width = s_sw = p->w, .height = s_sh = p->h, .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 2 };
			if (!(s_surf = papp_disp_surface_create(&c))) { papp_log("no surface of %dx%d\n", p->w, p->h); return NULL; }
		}
		papp_disp_present_ext(s_surf, p->px);
	}
}
/* The display makes square pixels of ours: a picture meant for 4:3 gets as many columns, or lines, as that takes */
static void shape(int w, int h, int *dw, int *dh)
{
	float a = s_av.geometry.aspect_ratio; *dw = w; *dh = h;
	if (EMU_SQUARE || a < 0.1f || a > 10) return;
	int n = h * a + 0.5f; if (n >= w) *dw = n < 4 * w ? n : w; else { n = w / a + 0.5f; *dh = n < 4 * h ? n : h; }
	if (*dw > 1920) *dw = 1920;
	if (*dh > 1080) *dh = 1080;
}
static uint16_t s_line[4096];
static const uint16_t *line565(const uint8_t *s, int w)
{
	if (s_fmt == RETRO_PIXEL_FORMAT_RGB565) return (const uint16_t *)s;
	if (s_fmt == RETRO_PIXEL_FORMAT_XRGB8888) { const uint32_t *p = (const uint32_t *)s; for (int x = 0; x < w; x++) { uint32_t c = p[x]; s_line[x] = (c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 31); } }
	else { const uint16_t *p = (const uint16_t *)s; for (int x = 0; x < w; x++) { uint16_t c = p[x]; s_line[x] = (c << 1 & 0xFFC0) | (c >> 4 & 32) | (c & 31); } }
	return s_line;
}
#if EMU_GL
#include <GLES2/gl2.h>
/* A core may say "here is the picture" without having drawn one, or draw only a part of it: in RetroArch its frame keeps what was in it.
 * The display's frames do not, each present() brings another one. For such cores (keep) the picture is drawn into one of ours and copied. */
static GLuint s_kfb, s_ktex, s_krb, s_kprog, s_kvb; static int s_kw, s_kh;
static bool keep_new(int w, int h)
{
	static const char *const src[2] = { "attribute vec2 p; uniform vec2 k; varying vec2 t; void main() { t = p * k; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }",
		"precision mediump float; varying vec2 t; uniform sampler2D s; void main() { gl_FragColor = vec4(texture2D(s, t).rgb, 1.0); }" };
	static const GLfloat q[] = { 0, 0, 1, 0, 0, 1, 1, 1 }; GLint ok = 0; s_kw = w; s_kh = h;
	glGenTextures(1, &s_ktex); glBindTexture(GL_TEXTURE_2D, s_ktex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glBindTexture(GL_TEXTURE_2D, 0);
	glGenRenderbuffers(1, &s_krb); glBindRenderbuffer(GL_RENDERBUFFER, s_krb); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h); glBindRenderbuffer(GL_RENDERBUFFER, 0);
	glGenFramebuffers(1, &s_kfb); glBindFramebuffer(GL_FRAMEBUFFER, s_kfb); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_ktex, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s_krb); if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
	glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	s_kprog = glCreateProgram(); for (int i = 0; i < 2; i++) { GLuint o = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER); glShaderSource(o, 1, &src[i], NULL); glCompileShader(o); glAttachShader(s_kprog, o); glDeleteShader(o); }
	glBindAttribLocation(s_kprog, 0, "p"); glLinkProgram(s_kprog); glGetProgramiv(s_kprog, GL_LINK_STATUS, &ok);
	glGenBuffers(1, &s_kvb); glBindBuffer(GL_ARRAY_BUFFER, s_kvb); glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0);
	return ok && !glGetError();
}
static void keep_copy(int w, int h)                    /* into the display's frame; the core finds its GL as it was */
{
	static const GLenum cap[] = { GL_BLEND, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_DITHER }; enum { CAPS = sizeof cap / sizeof *cap };
	GLint fb, prog, vb, unit, tex, vp[4], a[5]; GLboolean on[CAPS], mask[4]; void *ptr;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb); glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &vb); glGetIntegerv(GL_ACTIVE_TEXTURE, &unit); glGetIntegerv(GL_VIEWPORT, vp); glGetBooleanv(GL_COLOR_WRITEMASK, mask);
	glActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
	static const GLenum at[5] = { GL_VERTEX_ATTRIB_ARRAY_ENABLED, GL_VERTEX_ATTRIB_ARRAY_SIZE, GL_VERTEX_ATTRIB_ARRAY_TYPE, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, GL_VERTEX_ATTRIB_ARRAY_STRIDE }; GLint avb;
	for (int i = 0; i < 5; i++) glGetVertexAttribiv(0, at[i], &a[i]);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &avb); glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &ptr);
	for (int i = 0; i < CAPS; i++) { on[i] = glIsEnabled(cap[i]); glDisable(cap[i]); }
	glColorMask(1, 1, 1, 1); glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, w, h); glUseProgram(s_kprog); glBindTexture(GL_TEXTURE_2D, s_ktex);
	glUniform2f(glGetUniformLocation(s_kprog, "k"), (float)w / s_kw, (float)h / s_kh); glUniform1i(glGetUniformLocation(s_kprog, "s"), 0);
	glBindBuffer(GL_ARRAY_BUFFER, s_kvb); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindBuffer(GL_ARRAY_BUFFER, avb); glVertexAttribPointer(0, a[1], a[2], a[3], a[4], ptr); if (!a[0]) glDisableVertexAttribArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, vb); glUseProgram(prog); glBindTexture(GL_TEXTURE_2D, tex); glActiveTexture(unit); glViewport(vp[0], vp[1], vp[2], vp[3]); glColorMask(mask[0], mask[1], mask[2], mask[3]);
	for (int i = 0; i < CAPS; i++) if (on[i]) glEnable(cap[i]);
	glBindFramebuffer(GL_FRAMEBUFFER, fb);
}
/* look=1 after the seconds, for tests: every picture that goes to the display is looked at in 16 x 12 places. A flash is a picture unlike the one before it, while the next is like it again */
static bool s_look; static unsigned s_flashes, s_plain; static char s_light[121];      /* the last 60: how light, 00 to ff */
static void look_at(int w, int h)
{
	static uint8_t old[3][16 * 12 * 3]; static uint8_t *px; static int n; uint8_t *v = old[n % 3], *b = old[(n + 2) % 3], *a = old[(n + 1) % 3]; GLint fb; int sum = 0, d1 = 0, d2 = 0, lo = 255, hi = 0;
	if (!px && !(px = malloc(2048 * 12 * 4))) return;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb); glBindFramebuffer(GL_FRAMEBUFFER, 0); for (int i = 0; i < 12; i++) glReadPixels(0, (i * 2 + 1) * h / 24, w, 1, GL_RGBA, GL_UNSIGNED_BYTE, px + i * w * 4);
	glBindFramebuffer(GL_FRAMEBUFFER, fb);
	for (int i = 0; i < 16 * 12; i++) for (int c = 0; c < 3; c++) { int x = px[(i / 16 * w + (i % 16 * 2 + 1) * w / 32) * 4 + c]; sum += x; v[i * 3 + c] = x; if (x < lo) lo = x; if (x > hi) hi = x; d1 += abs(x - b[i * 3 + c]); d2 += abs(a[i * 3 + c] - b[i * 3 + c]) ; }
	int d3 = 0; for (int i = 0; i < 16 * 12 * 3; i++) d3 += abs(v[i] - a[i]);
	if (n++ > 2 && d1 / (16 * 12 * 3) > 24 && d2 / (16 * 12 * 3) > 24 && d3 / (16 * 12 * 3) < 10) s_flashes++;
	if (hi - lo < 4) s_plain++;
	if (!*s_light) memset(s_light, '.', 120);
	memmove(s_light, s_light + 2, 118); char t[3]; snprintf(t, sizeof t, "%02x", sum / (16 * 12 * 3)); memcpy(s_light + 118, t, 2);
}
static void spoil(void)                                /* the display's next frame may hold anything. Some drivers leave the old picture in it, which hides a fault: make it white */
{
	GLint fb; GLboolean m[4], sc = glIsEnabled(GL_SCISSOR_TEST); GLfloat c[4]; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb); glGetBooleanv(GL_COLOR_WRITEMASK, m); glGetFloatv(GL_COLOR_CLEAR_VALUE, c);
	glBindFramebuffer(GL_FRAMEBUFFER, 0); glDisable(GL_SCISSOR_TEST); glColorMask(1, 1, 1, 1); glClearColor(1, 1, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
	glClearColor(c[0], c[1], c[2], c[3]); glColorMask(m[0], m[1], m[2], m[3]); if (sc) glEnable(GL_SCISSOR_TEST); glBindFramebuffer(GL_FRAMEBUFFER, fb);
}
#endif
static void picture(const void *data, unsigned w, unsigned h, size_t pitch)
{
	s_pictures++;
	if (!data) { s_doubles++; return; }                /* the same picture again */
	if (data == RETRO_HW_FRAME_BUFFER_VALID) {
		if (!s_gl) return;
		if ((int)w != s_shown_w || (int)h != s_shown_h) papp_log("picture: %ux%u\n", s_shown_w = w, s_shown_h = h);
#if EMU_GL
		if (s_kfb) { if (w > (unsigned)s_kw) w = s_kw; if (h > (unsigned)s_kh) h = s_kh; if (EMU_GL_RESIZE && w && h) papp_gpu()->resize(s_gl, w, h); keep_copy(w, h); }
		if (s_look && w && h && w <= 2048 && h <= 2048) look_at(w, h);
#endif
		int r = papp_gpu()->present(s_gl, 0); if (r == PAPP_E_EXIT) s_quit = true; else if (r) papp_log("present: %d\n", r);
#if EMU_GL
		if (s_look) spoil();
#endif
		if (EMU_GL_RESIZE && !EMU_KEEP && w && h && w <= 2048 && h <= 2048) papp_gpu()->resize(s_gl, w, h);
		return;
	}
	if (!w || !h || w > 2048 || h > 2048) return;
	int ow = s_rot & 1 ? h : w, oh = s_rot & 1 ? w : h, dw, dh; shape(ow, oh, &dw, &dh); struct pic *p = &s_pic[s_draw];
	if ((int)w != s_shown_w || (int)h != s_shown_h) papp_log("picture: %ux%u, shown as %dx%d\n", s_shown_w = w, s_shown_h = h, dw, dh);
	if (p->room < (size_t)dw * dh) { free(p->px); p->room = (size_t)dw * dh; if (!(p->px = malloc(p->room * 2))) { p->room = 0; return; } }
	p->w = dw; p->h = dh;
	static uint16_t col[2048], turned[2048]; static int cw, cd; if (cw != ow || cd != dw) { cw = ow; cd = dw; for (int x = 0; x < dw; x++) col[x] = x * ow / dw; }
	for (int y = 0, had = -1; y < dh; y++) {
		int sy = y * oh / dh; uint16_t *o = p->px + (size_t)y * dw; const uint16_t *s;
		if (sy == had) { memcpy(o, o - dw, dw * 2); continue; }
		had = sy;
		if (s_rot & 1) {                                 /* turned by a quarter: a cabinet with its screen on end. 1: against the clock */
			int c = s_rot == 1 ? (int)w - 1 - sy : sy; const uint8_t *q = (const uint8_t *)data; bool four = s_fmt == RETRO_PIXEL_FORMAT_XRGB8888;
			static uint32_t b[2048]; for (int x = 0; x < ow; x++) { const uint8_t *r = q + pitch * (s_rot == 1 ? x : (int)h - 1 - x); if (four) b[x] = ((const uint32_t *)r)[c]; else ((uint16_t *)b)[x] = ((const uint16_t *)r)[c]; }
			s = line565((uint8_t *)b, ow);
		} else s = line565((const uint8_t *)data + pitch * (s_rot ? oh - 1 - sy : sy), w);
		if (s_rot == 2) { for (int x = 0; x < ow; x++) turned[x] = s[ow - 1 - x]; s = turned; }
		if (dw == ow) memcpy(o, s, dw * 2); else for (int x = 0; x < dw; x++) o[x] = s[col[x]];
	}
	pthread_mutex_lock(&s_vm);
	int spare = s_ready >= 0 ? s_ready : s_ready <= -2 ? -2 - s_ready : 2; s_ready = s_draw; s_draw = spare; pthread_cond_signal(&s_vc);
	pthread_mutex_unlock(&s_vm);
}

/* -- sound -- */
static papp_audio_stream_t *s_au; static uint32_t s_au_rate; static uint64_t s_sound;
static void sound_open(void)
{
	uint32_t r = s_av.timing.sample_rate + 0.5; if (s_au && r == s_au_rate) return;
	if (s_au) papp_audio_close(s_au);
	papp_audio_cfg_t c = { .rate = s_au_rate = r, .channels = 2, .format = PAPP_AUDIO_S16, .latency_ms = EMU_LATENCY };
	s_au = papp_audio_open(&c); if (!s_au) papp_log("no sound at %u Hz\n", r);
}
static size_t sound(const int16_t *d, size_t n) { s_sound += n; if (!s_mute && s_au) papp_audio_write(s_au, d, n, EMU_OWN_PACE ? 0 : 200); return n; }
static void sound1(int16_t l, int16_t r)
{
	static int16_t b[512][2]; static int n; b[n][0] = l; b[n][1] = r;
	if (++n == 512) { n = 0; sound(b[0], 512); }
}

/* -- pads -- */
static papp_gamepad_t s_pad[PLAYERS]; static bool s_on[PLAYERS]; static uint32_t s_was; static int s_want_menu;
static const struct { uint32_t papp; uint8_t retro, swapped; } k_btn[] = {      /* by where they are; swapped: by what is written on them, for Nintendo's */
	{ PAPP_BTN_A, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_A }, { PAPP_BTN_B, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B },
	{ PAPP_BTN_X, RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_X }, { PAPP_BTN_Y, RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y },
	{ PAPP_BTN_L1, RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_L }, { PAPP_BTN_R1, RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_R },
	{ PAPP_BTN_L2, RETRO_DEVICE_ID_JOYPAD_L2, RETRO_DEVICE_ID_JOYPAD_L2 }, { PAPP_BTN_R2, RETRO_DEVICE_ID_JOYPAD_R2, RETRO_DEVICE_ID_JOYPAD_R2 },
	{ PAPP_BTN_L3, RETRO_DEVICE_ID_JOYPAD_L3, RETRO_DEVICE_ID_JOYPAD_L3 }, { PAPP_BTN_R3, RETRO_DEVICE_ID_JOYPAD_R3, RETRO_DEVICE_ID_JOYPAD_R3 },
	{ PAPP_BTN_SELECT, RETRO_DEVICE_ID_JOYPAD_SELECT, RETRO_DEVICE_ID_JOYPAD_SELECT }, { PAPP_BTN_START, RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_START },
	{ PAPP_BTN_UP, RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_UP }, { PAPP_BTN_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN },
	{ PAPP_BTN_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT }, { PAPP_BTN_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT } };
static uint16_t s_bits[PLAYERS];
static void pads_read(void)
{
	for (int p = 0; p < PLAYERS; p++) {
		s_bits[p] = 0; if (!(s_on[p] = papp_input_gamepad(p, &s_pad[p]))) continue;
		uint32_t b = s_pad[p].buttons; const papp_gamepad_t *g = &s_pad[p];
		if (!p) {
			uint32_t hit = b & ~s_was; s_was = b;
			if (hit & PAPP_BTN_MENU) s_want_menu = 1;           /* from the HOME menu */
			b &= ~PAPP_BTN_MENU;
			if (EMU_XY_MENU) { if (hit & PAPP_BTN_X) s_want_menu = 1; if (hit & PAPP_BTN_Y) s_want_menu = 2; b &= ~(PAPP_BTN_X | PAPP_BTN_Y); }
			else if (b & PAPP_BTN_SELECT && b & PAPP_BTN_START) { if (hit) s_want_menu = 1; b &= ~(PAPP_BTN_SELECT | PAPP_BTN_START); }
		}
		for (unsigned i = 0; i < sizeof k_btn / sizeof *k_btn; i++) if (b & k_btn[i].papp) s_bits[p] |= 1 << (EMU_BY_LABEL ? k_btn[i].swapped : k_btn[i].retro);
		if (g->lt > 20000) s_bits[p] |= 1 << RETRO_DEVICE_ID_JOYPAD_L2;
		if (g->rt > 20000) s_bits[p] |= 1 << RETRO_DEVICE_ID_JOYPAD_R2;
		if (EMU_STICK_IS_PAD) {
			if (g->lx < -16000) s_bits[p] |= 1 << RETRO_DEVICE_ID_JOYPAD_LEFT;
			if (g->lx > 16000) s_bits[p] |= 1 << RETRO_DEVICE_ID_JOYPAD_RIGHT;
			if (g->ly < -16000) s_bits[p] |= 1 << RETRO_DEVICE_ID_JOYPAD_UP;
			if (g->ly > 16000) s_bits[p] |= 1 << RETRO_DEVICE_ID_JOYPAD_DOWN;
		}
	}
}
static int16_t pad(unsigned p, unsigned dev, unsigned i, unsigned id)
{
	if (p >= PLAYERS || !s_on[p]) return 0;
	const papp_gamepad_t *g = &s_pad[p]; dev &= RETRO_DEVICE_MASK;
	if (dev == RETRO_DEVICE_JOYPAD) return id == RETRO_DEVICE_ID_JOYPAD_MASK ? (int16_t)s_bits[p] : id < 16 ? s_bits[p] >> id & 1 : 0;
	if (dev != RETRO_DEVICE_ANALOG) return 0;
	if (i == RETRO_DEVICE_INDEX_ANALOG_LEFT) return id == RETRO_DEVICE_ID_ANALOG_X ? g->lx : g->ly;
	if (i == RETRO_DEVICE_INDEX_ANALOG_RIGHT) return id == RETRO_DEVICE_ID_ANALOG_X ? g->rx : g->ry;
	if (i == RETRO_DEVICE_INDEX_ANALOG_BUTTON) return id == RETRO_DEVICE_ID_JOYPAD_L2 && g->lt ? g->lt >> 1 : id == RETRO_DEVICE_ID_JOYPAD_R2 && g->rt ? g->rt >> 1 : id < 16 && s_bits[p] >> id & 1 ? 32767 : 0;
	return 0;
}
static uint16_t s_motor[PLAYERS][2];
static bool shake(unsigned p, enum retro_rumble_effect e, uint16_t v)
{
	if (p >= PLAYERS) return false;
	int k = e == RETRO_RUMBLE_WEAK; if (s_motor[p][k] == v) return true;
	s_motor[p][k] = v; return papp_input_rumble(p, s_motor[p][0], s_motor[p][1], v ? 2000 : 0);
}

/* -- what the core asks -- */
#if EMU_GL
static uintptr_t fb(void) { return s_kfb; }            /* 0: the frame that the display shows, no copy */
#else
static uintptr_t fb(void) { return 0; }
#endif
void *emu_gl_proc(const char *n) { return papp_gpu() ? (void *)papp_gpu()->get_proc(n) : NULL; }      /* include/EGL/egl.h too */
static retro_proc_address_t gl_proc(const char *n) { return (retro_proc_address_t)emu_gl_proc(n); }
static retro_time_t usec(void) { return papp_time_us(); }
static retro_perf_tick_t tick(void) { return papp_time_us() * 1000; }
static uint64_t cpu(void) { return RETRO_SIMD_NEON | RETRO_SIMD_ASIMD; }
static void perf(struct retro_perf_counter *c) { (void)c; }
static void perf_log(void) {}
static bool gl_new(void)
{
	const papp_if_gpu_t *g = papp_gpu(); papp_gpu_info_t in; if (!g || g->info(&in)) return false;
	papp_gpu_cfg_t c = { .width = s_av.geometry.base_width, .height = s_av.geometry.base_height, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_RGB565, .depth_bits = 24, .stencil_bits = 8, .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 3, .swap_interval = 0 };
	/* A GPU may have a stencil buffer only beside 32-bit pixels */
	if ((!s_hw.stencil || (g->create(&c, NULL, &s_gl) && (c.format = PAPP_PIXFMT_XRGB8888, g->create(&c, NULL, &s_gl)))) && !s_gl) { c.format = PAPP_PIXFMT_RGB565; c.depth_bits = 16; c.stencil_bits = 0; if (g->create(&c, NULL, &s_gl)) return false; }
	papp_log("GPU: %s, %ux%u, %s, depth %u stencil %u\n", in.renderer, c.width, c.height, c.format == PAPP_PIXFMT_RGB565 ? "16 bit" : "32 bit", c.depth_bits, c.stencil_bits);
#if EMU_GL
	if (EMU_KEEP) { int mw = s_av.geometry.max_width, mh = s_av.geometry.max_height; if (mw < c.width || mw > in.max_texture) mw = c.width; if (mh < c.height || mh > in.max_texture) mh = c.height; if (!keep_new(mw, mh)) { papp_log("no picture of %dx%d to keep\n", mw, mh); return false; } }
#endif
	return true;
}
static bool env(unsigned cmd, void *d)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: s_fmt = *(enum retro_pixel_format *)d; return s_fmt <= RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_SET_ROTATION: s_rot = *(unsigned *)d & 3; return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY: *(const char **)d = s_sys; return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = s_save_dir; return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)d)->log = say; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = d; v->value = NULL;
		for (int i = 0; v->key && i < s_opts; i++) if (!strcmp(s_opt[i].key, v->key)) v->value = s_opt[i].val;
		return v->value != NULL; }
	case RETRO_ENVIRONMENT_SET_VARIABLES: opts_told(d); return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)d = s_opt_new; s_opt_new = false; return true;
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned *)d = 0; return true;      /* then it tells them the old way */
	case RETRO_ENVIRONMENT_SET_HW_RENDER: {
		struct retro_hw_render_callback *h = d; papp_gpu_info_t in;
		if (h->context_type != RETRO_HW_CONTEXT_OPENGLES2 || !papp_gpu() || papp_gpu()->info(&in)) return false;
		h->get_current_framebuffer = fb; h->get_proc_address = gl_proc; s_hw = *h; s_is_gl = true; return true; }
	case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER: *(unsigned *)d = RETRO_HW_CONTEXT_OPENGLES2; return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY: s_av.geometry = *(struct retro_game_geometry *)d; return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: s_av = *(struct retro_system_av_info *)d; sound_open(); papp_log("now %.3f pictures a second\n", s_av.timing.fps); return true;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
	case RETRO_ENVIRONMENT_GET_INPUT_DEVICE_CAPABILITIES: *(uint64_t *)d = 1 << RETRO_DEVICE_JOYPAD | 1 << RETRO_DEVICE_ANALOG; return true;
	case RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS: *(unsigned *)d = PLAYERS; return true;
	case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE: ((struct retro_rumble_interface *)d)->set_rumble_state = shake; return true;
	case RETRO_ENVIRONMENT_GET_PERF_INTERFACE: *(struct retro_perf_callback *)d = (struct retro_perf_callback){ usec, cpu, tick, perf, perf, perf, perf_log }; return true;
	case RETRO_ENVIRONMENT_GET_LANGUAGE: *(unsigned *)d = RETRO_LANGUAGE_ENGLISH; return true;
	case RETRO_ENVIRONMENT_GET_USERNAME: *(const char **)d = NULL; return false;
	case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *(int *)d = 3; return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE: papp_log("%s\n", ((struct retro_message *)d)->msg); return true;
	case RETRO_ENVIRONMENT_SHUTDOWN: s_quit = true; return true;
	case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME: case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL: case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS: case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
	case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO: case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE: case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS: case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: return true;
	default: return false;
	}
}

/* -- saves -- */
static bool file_write(const char *p, const void *d, size_t n)      /* all or nothing: the old one stays until the new one is there */
{
	char t[340]; snprintf(t, sizeof t, "%s.new", p); FILE *f = fopen(t, "wb"); if (!f) return false;
	bool ok = fwrite(d, 1, n, f) == n && !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f);
	if (!ok || rename(t, p)) { unlink(t); return false; }
	return true;
}
static uint8_t *file_read(const char *p, size_t *n, size_t max)
{
	FILE *f = fopen(p, "rb"); if (!f) return NULL;
	fseek(f, 0, SEEK_END); long k = ftell(f); rewind(f); uint8_t *b = k > 0 && (size_t)k <= max ? malloc(k) : NULL;
	if (b && fread(b, 1, k, f) != (size_t)k) { free(b); b = NULL; }
	fclose(f); *n = b ? k : 0; return b;
}
static uint8_t *s_sram_was;
static void sram(bool load)                            /* the battery of the cartridge */
{
	size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM), k; void *m = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM); if (!n || !m) return;
	if (load) { uint8_t *b = file_read(s_sram, &k, 16 << 20); if (b) memcpy(m, b, k < n ? k : n); free(b); if ((s_sram_was = malloc(n))) memcpy(s_sram_was, m, n); return; }
	if (!s_sram_was || !memcmp(s_sram_was, m, n)) return;
	if (file_write(s_sram, m, n)) memcpy(s_sram_was, m, n); else papp_log("%s: %s\n", s_sram, strerror(errno));
}
static bool state(bool load)
{
	size_t n = retro_serialize_size(); bool ok = false; if (!n) return false;
	if (load) { size_t k; uint8_t *b = file_read(s_state, &k, 512u << 20); ok = b && retro_unserialize(b, k); free(b); }
	else { uint8_t *b = malloc(n); ok = b && retro_serialize(b, n) && file_write(s_state, b, n); free(b); }
	papp_log("state %s: %s\n", load ? "loaded" : "saved", ok ? "yes" : "no"); return ok;
}

/* -- the menu, as in the other emulators -- */
static void released(void) { for (int i = 0; i < 100; i++) { pads_read(); if (!s_on[0] || !(s_pad[0].buttons & ~(PAPP_BTN_HOME | PAPP_BTN_MENU))) break; papp_delay_ms(10); } s_want_menu = 0; }
static bool menu(void)                                 /* false: leave the game */
{
	enum { M_RESUME, M_SAVE, M_LOAD, M_RESTART, M_DELETE, M_VOLUME, M_EXIT }; const char *t[8], *note = NULL; int id[8], at = 0; char h[60]; bool stay = true, can = EMU_STATES && retro_serialize_size() > 0;
	released(); if (s_au) papp_audio_pause(s_au, true);
	for (bool again = true; again;) {
		struct stat st; bool have = can && !stat(s_state, &st); int n = 0; again = false;
		t[n] = "Resume game"; id[n++] = M_RESUME; if (can) { t[n] = "Save game"; id[n++] = M_SAVE; } if (have) { t[n] = "Load saved game"; id[n++] = M_LOAD; }
		t[n] = "Restart game"; id[n++] = M_RESTART; if (have) { t[n] = "Delete save"; id[n++] = M_DELETE; } t[n] = "Volume"; id[n++] = M_VOLUME; t[n] = "Exit game"; id[n++] = M_EXIT;
		snprintf(h, sizeof h, note ? "Game menu - %s" : "Game menu", note); int k = papp_ui_menu(h, t, n, at); at = k < 0 ? 0 : k; note = NULL;
		switch (k < 0 ? M_RESUME : id[k]) {
		case M_SAVE: note = state(false) ? "saved" : "could not save"; again = true; break;
		case M_LOAD: if (!state(true)) { note = "could not load"; again = true; } break;
		case M_RESTART: retro_reset(); break;
		case M_DELETE: unlink(s_state); note = "save deleted"; again = true; break;
		case M_VOLUME: papp_ui_volume(); at = 0; again = true; break;
		case M_EXIT: stay = false; break;
		}
		if (papp_exit_requested()) again = false;
	}
	released(); if (s_au) papp_audio_pause(s_au, false);
	return stay;
}

static bool load(const char *game)
{
	struct retro_system_info in = {0}; struct retro_game_info g = { .path = game }; struct stat st; size_t n = 0;
	if (stat(game, &st)) { papp_log("%s: %s\n", game, strerror(errno)); return false; }
	retro_set_environment(env); retro_get_system_info(&in);
	retro_set_video_refresh(picture); retro_set_audio_sample(sound1); retro_set_audio_sample_batch(sound); retro_set_input_poll(pads_read); retro_set_input_state(pad);
	retro_init();
	if (!in.need_fullpath && !(g.data = file_read(game, &n, 256u << 20))) { papp_log("%s cannot be read\n", game); return false; }
	g.size = n;
	int64_t t = papp_time_us(); if (!retro_load_game(&g)) return false;
	retro_get_system_av_info(&s_av); papp_log("%s %s: %s, %ux%u, %.3f pictures a second, sound %.0f Hz, loaded in %lld ms\n", in.library_name, in.library_version, base(game), s_av.geometry.base_width, s_av.geometry.base_height, s_av.timing.fps, s_av.timing.sample_rate, (long long)(papp_time_us() - t) / 1000);
	if (s_is_gl) { if (!gl_new()) { papp_log("no GPU context\n"); return false; } s_hw.context_reset(); }
	for (int i = 0; i < PLAYERS; i++) retro_set_controller_port_device(i, EMU_DEVICE);
	return true;
}
#ifdef EMU_PROFILE                                     /* build.py with EMU_DEBUG=1: where the time goes, 1000 looks a second of processor time -> <save folder>/profile.txt */
#include <signal.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <ucontext.h>
static struct { uintptr_t pc, lr; int tid; } s_look[200000]; static _Atomic int s_looks;
static void look(int sig, siginfo_t *i, void *u) { (void)sig; (void)i; int n = s_looks++; if (n < 200000) { s_look[n].pc = ((ucontext_t *)u)->uc_mcontext.pc; s_look[n].lr = ((ucontext_t *)u)->uc_mcontext.regs[30]; s_look[n].tid = syscall(SYS_gettid); } }
static void profile(bool on)
{
	struct itimerval t = {{0}}; if (on) { struct sigaction a = { .sa_sigaction = look, .sa_flags = SA_SIGINFO | SA_RESTART }; sigaction(SIGPROF, &a, NULL); t.it_interval.tv_usec = t.it_value.tv_usec = 1000; }
	setitimer(ITIMER_PROF, &t, NULL); if (on) return;
	char p[300], b[400]; snprintf(p, sizeof p, "%s/profile.txt", s_save_dir); FILE *f = fopen(p, "w"), *m = fopen("/proc/self/maps", "r"); if (!f || !m) return;
	while (fgets(b, sizeof b, m)) if (strstr(b, " r-xp ") || strstr(b, " rwxp ")) fputs(b, f);
	fclose(m); int n = s_looks < 200000 ? s_looks : 200000; for (int i = 0; i < n; i++) { snprintf(b, sizeof b, "/proc/self/task/%d/comm", s_look[i].tid); static int t0; static char c[32]; if (t0 != s_look[i].tid) { t0 = s_look[i].tid; FILE *g = fopen(b, "r"); strcpy(c, "?"); if (g) { if (!fgets(c, sizeof c, g)) strcpy(c, "?"); fclose(g); } c[strcspn(c, "\n")] = 0; } fprintf(f, "@ %lx %lx %s\n", (long)s_look[i].pc, (long)s_look[i].lr, c); }
	fclose(f);
}
#endif
static long cpu_ms(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int play(const char *game, bool resume, bool fast, int seconds)
{
	s_game = game; s_mute = fast;
	snprintf(s_save_dir, sizeof s_save_dir, "/sd/odroid/data/%s", EMU_DIR); make_dirs(s_save_dir);
	snprintf(s_state, sizeof s_state, "%s/%.90s" EMU_STATE_EXT, s_save_dir, base(game)); snprintf(s_sram, sizeof s_sram, "%s/%.90s.srm", s_save_dir, base(game));
	snprintf(s_sys, sizeof s_sys, "/sd/bios"); mkdir(s_sys, 0777);
	if (!load(game)) return 1;
	sram(true); if (!fast) sound_open();
	if (!s_is_gl) pthread_create(&s_vt, NULL, video, NULL);
	int64_t t0 = papp_time_us(), t1 = t0, now, longest = 0, saved = t0; long c1 = cpu_ms(); uint64_t n = 0, p1 = 0, d1 = 0, a1 = s_sound; uint32_t under = 0;
	while (!s_quit && !papp_exit_requested()) {
		int64_t a = papp_time_us(); retro_run(); now = papp_time_us(); n++; if (now - a > longest) longest = now - a;
		if (resume && n == EMU_STATE_AFTER) state(true);
#ifdef EMU_PROFILE
		static int prof; if (!prof && seconds && now - t0 > (seconds - 22) * 1000000LL) { prof = 1; profile(true); }
		if (prof == 1 && now - t0 > (seconds - 2) * 1000000LL) { prof = 2; profile(false); }
#endif
		if (now - t1 >= 5000000) {                         /* how it goes, for the log */
			papp_audio_stats_t as = {0}; if (s_au) papp_audio_stats(s_au, &as); long c = cpu_ms();
			papp_log("speed %.1f%%  %.1f pictures a second (%.1f new)  longest %.1f ms  processor %.0f%%  sound gaps %u\n", (s_sound - a1) * 1e8 / (now - t1) / s_av.timing.sample_rate, (s_pictures - p1) * 1e6 / (now - t1), (s_pictures - p1 - s_doubles + d1) * 1e6 / (now - t1), longest / 1e3, (c - c1) * 1e5 / (now - t1), as.underruns - under);
#if EMU_GL
			if (s_look) papp_log("flashes %u, plain pictures %u, light %.120s\n", s_flashes, s_plain, *s_light ? s_light : "-");
#endif
			t1 = now; a1 = s_sound; p1 = s_pictures; d1 = s_doubles; longest = 0; under = as.underruns; c1 = c;
		}
		if (now - saved > 10000000) { sram(false); saved = now; }
		if (seconds && now - t0 > seconds * 1000000LL) break;
		if (s_want_menu == 2) { released(); if (s_au) papp_audio_pause(s_au, true); papp_ui_volume(); if (s_au) papp_audio_pause(s_au, false); released(); }
		else if (s_want_menu == 1 && !menu()) break;
	}
	sram(false);
	if (!s_is_gl) { pthread_mutex_lock(&s_vm); s_vend = true; pthread_cond_signal(&s_vc); pthread_mutex_unlock(&s_vm); pthread_join(s_vt, NULL); }
	if (s_is_gl && s_hw.context_destroy && EMU_UNLOAD) s_hw.context_destroy();
	if (EMU_UNLOAD) retro_unload_game();
	return 0;
}

/* The picker shows full names if the game folder has a gamenames.txt. Ours comes from the core itself. One without our first line is the user's: it stays */
static void names_put(const char *root)
{
#ifdef EMU_NAMES
	static const char first[] = "# From " EMU_NAME " " PAPP_APP_VERSION ", which renews this file. Without this line it is left alone.\n";
	char p[300]; snprintf(p, sizeof p, "%s/gamenames.txt", root); size_t n = 0; char *b = (char *)file_read(p, &n, 4 << 20);
	bool there = b || !access(p, F_OK), ours = b && n > 7 && !memcmp(b, "# From ", 7), same = ours && n >= sizeof first - 1 && !memcmp(b, first, sizeof first - 1); free(b);
	if ((there && !ours) || same) return;
	size_t k = sizeof first - 1, m = sizeof emu_names - 1; char *o = malloc(k + m); if (!o) return;
	memcpy(o, first, k); memcpy(o + k, emu_names, m); if (!file_write(p, o, k + m)) papp_log("%s: %s\n", p, strerror(errno)); free(o);
#else
	(void)root;
#endif
}

int main(int argc, char **argv)
{
	if (argc > 1) {
		bool fast = argc > 2 && !strcmp(argv[2], "speed"), timed = fast || (argc > 2 && !strcmp(argv[2], "play"));
		if (timed && argc > 4) s_opt_arg = argv + 4;
#if EMU_GL
		for (int i = 4; timed && i < argc; i++) if (!strcmp(argv[i], "look=1")) s_look = true;
#endif
		return play(argv[1], argc > 2 && !strcmp(argv[2], "resume"), fast, timed ? argc > 3 ? atoi(argv[3]) : 30 : 0);
	}
	const char *root = emu_roots[0]; for (int i = 0; emu_roots[i]; i++) if (!access(emu_roots[i], R_OK)) { root = emu_roots[i]; break; }
	names_put(root);
	papp_pick_cfg_t c = { .title = EMU_NAME, .root = root, .extensions = EMU_EXT, .save_dir = EMU_STATES ? "/sd/odroid/data/" EMU_DIR : NULL, .save_ext = EMU_STATE_EXT, .flags = PAPP_PICK_EXCLUDE_F, .exclude = EMU_EXCLUDE };
	static papp_pick_result_t r; int a = papp_ui_pick_file(&c, &r);
	if (a == PAPP_PICK_CANCEL || papp_exit_requested()) return 0;
	if (play(r.path, a == PAPP_PICK_RESUME, false, 0) && !papp_exit_requested()) papp_ui_message("This game cannot be played", EMU_HELP[0] ? EMU_HELP : base(r.path));
	/* A core is made for one game per process: the next one is chosen in a new process of this app */
	if (!papp_exit_requested()) papp_ui_open_app(EMU_ID, NULL);
	return 0;
}
