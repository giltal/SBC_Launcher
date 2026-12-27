/* retro_core.c - a libretro core for testing sdk/libretro/host.c. The game is a text file: pixel format (0, 1, 2 as in libretro.h),
 * rotation (0 to 3), width, height, aspect ratio in hundredths. The picture has a red corner top left, green top right, blue
 * bottom left, white bottom right as the player sees it, and grey elsewhere. Built with gl=1 it draws the same with the GPU, but only for every
 * second picture it reports, as Rice (Nintendo 64) does, and looks whether the host leaves its GL alone. The battery memory counts the starts. */
#include "libretro.h"
#include "emu_cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static retro_environment_t env; static retro_video_refresh_t video; static retro_audio_sample_batch_t sound; static retro_input_poll_t poll_; static retro_input_state_t state;
static int fmt, rot, w, h, asp; static unsigned n; static unsigned char ram[16]; static unsigned char *px; static retro_log_printf_t say;
void retro_set_environment(retro_environment_t f)
{
	static const struct retro_variable v[] = { { "test_speed", "Speed; slow|fast|faster" }, { "test_colour", "Colour; red|blue" }, { 0, 0 } }; struct retro_log_callback l;
	env = f; env(RETRO_ENVIRONMENT_SET_VARIABLES, (void *)v); if (env(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &l)) say = l.log;
}
void retro_set_video_refresh(retro_video_refresh_t f) { video = f; }
void retro_set_audio_sample(retro_audio_sample_t f) { (void)f; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t f) { sound = f; }
void retro_set_input_poll(retro_input_poll_t f) { poll_ = f; }
void retro_set_input_state(retro_input_state_t f) { state = f; }
void retro_init(void) {}
void retro_deinit(void) {}
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_get_system_info(struct retro_system_info *i) { *i = (struct retro_system_info){ .library_name = "Test core", .library_version = "1", .valid_extensions = "tst" }; }
void retro_get_system_av_info(struct retro_system_av_info *i) { *i = (struct retro_system_av_info){ { w, h, w, h, asp / 100.f }, { 60, 48000 } }; }
void retro_set_controller_port_device(unsigned p, unsigned d) { (void)p; (void)d; }
void retro_reset(void) { n = 0; }
static void corner(int x, int y, int r, int g, int b)
{
	int bits = fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2; unsigned char *p = px + (y * (w + 8) + x) * bits;      /* 8 more in a line than are seen */
	if (bits == 4) *(unsigned *)p = 0x5A000000u | r << 16 | g << 8 | b; else *(unsigned short *)p = fmt == RETRO_PIXEL_FORMAT_RGB565 ? (r >> 3) << 11 | (g >> 2) << 5 | b >> 3 : (r >> 3) << 10 | (g >> 3) << 5 | b >> 3;
}
#if EMU_GL
#include <GLES2/gl2.h>
static struct retro_hw_render_callback hw;
static void context(void) {}
static void gl_corner(int x, int y, float r, float g, float b) { glScissor(x, y, w / 4, h / 4); glClearColor(r, g, b, 1); glClear(GL_COLOR_BUFFER_BIT); }
static void gl_run(void)
{
	static const GLenum ask[] = { GL_FRAMEBUFFER_BINDING, GL_CURRENT_PROGRAM, GL_ARRAY_BUFFER_BINDING, GL_ACTIVE_TEXTURE, GL_TEXTURE_BINDING_2D, GL_VIEWPORT, GL_SCISSOR_BOX, GL_SCISSOR_TEST, GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_COLOR_WRITEMASK };
	enum { ASKS = sizeof ask / sizeof *ask }; GLint was[ASKS][4] = {{0}}, is[ASKS][4] = {{0}}, a, b; static GLuint t; static GLfloat v[8]; static int told; void *q;
	glBindFramebuffer(GL_FRAMEBUFFER, hw.get_current_framebuffer()); glEnable(GL_SCISSOR_TEST);
	if (!(n & 1)) {
		glScissor(0, 0, w, h); glClearColor(96 / 255.f, 96 / 255.f, 112 / 255.f, 1); glClear(GL_COLOR_BUFFER_BIT);
		gl_corner(0, h - h / 4, 1, 0, 0); gl_corner(w - w / 4, h - h / 4, 0, 1, 0); gl_corner(0, 0, 0, 0, 1); gl_corner(w - w / 4, 0, 1, 1, 1);
	}
	if (!t) glGenTextures(1, &t);
	glActiveTexture(GL_TEXTURE1); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t); glActiveTexture(GL_TEXTURE1); glEnable(GL_CULL_FACE); glEnable(GL_BLEND); glViewport(3, 4, 50, 60); glScissor(5, 6, 7, 8);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, v); for (int i = 0; i < ASKS; i++) glGetIntegerv(ask[i], was[i]);
	video(RETRO_HW_FRAME_BUFFER_VALID, w, h, 0);
	for (int i = 0; i < ASKS; i++) glGetIntegerv(ask[i], is[i]);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &a); glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &b); glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &q);
	for (int i = 0; i < ASKS; i++) if (memcmp(was[i], is[i], sizeof is[i]) && told++ < 5) say(RETRO_LOG_INFO, "GL changed: %x\n", ask[i]);
	if ((a != 3 || b != 16 || q != v) && told++ < 5) say(RETRO_LOG_INFO, "GL changed: attribute 0\n");
	if (glGetError() && told++ < 5) say(RETRO_LOG_INFO, "GL error\n");
}
#endif
void retro_run(void)
{
#if EMU_GL
	static short q[800][2]; poll_(); gl_run(); sound(q[0], 800); n++; return;
#endif
	int seen_w = rot & 1 ? h : w, seen_h = rot & 1 ? w : h; poll_();
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		int sx = rot == 0 ? x : rot == 1 ? y : rot == 2 ? w - 1 - x : h - 1 - y, sy = rot == 0 ? y : rot == 1 ? w - 1 - x : rot == 2 ? h - 1 - y : x;
		int top = sy < seen_h / 4, end = sy >= seen_h * 3 / 4, left = sx < seen_w / 4, right = sx >= seen_w * 3 / 4;
		if (top && left) corner(x, y, 255, 0, 0); else if (top && right) corner(x, y, 0, 255, 0); else if (end && left) corner(x, y, 0, 0, 255); else if (end && right) corner(x, y, 255, 255, 255);
		else corner(x, y, 96, 96, 96 + (n & 31));
	}
	video(px, w, h, (w + 8) * (fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2));
	static short s[800][2]; sound(s[0], 800); n++;
	if (n == 5) ram[0]++, say(RETRO_LOG_INFO, "start %d, A %d\n", ram[0], state(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B));
}
size_t retro_serialize_size(void) { return sizeof n; }
bool retro_serialize(void *d, size_t k) { (void)k; memcpy(d, &n, sizeof n); return true; }
bool retro_unserialize(const void *d, size_t k) { if (k != sizeof n) return false; memcpy(&n, d, sizeof n); say(RETRO_LOG_INFO, "back at picture %u\n", n); return true; }
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned i, bool e, const char *c) { (void)i; (void)e; (void)c; }
bool retro_load_game(const struct retro_game_info *g)
{
	char b[64] = {0}; struct retro_variable v = { "test_speed", 0 }, c = { "test_colour", 0 }; if (!g || !g->data || g->size > 63) return false;
	memcpy(b, g->data, g->size); if (sscanf(b, "%d %d %d %d %d", &fmt, &rot, &w, &h, &asp) != 5) return false;
	enum retro_pixel_format f = fmt; unsigned r = rot; if (!env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &f) || !env(RETRO_ENVIRONMENT_SET_ROTATION, &r)) return false;
#if EMU_GL
	hw = (struct retro_hw_render_callback){ .context_type = RETRO_HW_CONTEXT_OPENGLES2, .context_reset = context, .context_destroy = context, .bottom_left_origin = true }; if (!env(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw)) return false;
#endif
	env(RETRO_ENVIRONMENT_GET_VARIABLE, &v); env(RETRO_ENVIRONMENT_GET_VARIABLE, &c); say(RETRO_LOG_INFO, "options %s %s\n", v.value, c.value); return (px = calloc((w + 8) * h, 4)) != 0;
}
bool retro_load_game_special(unsigned t, const struct retro_game_info *i, size_t k) { (void)t; (void)i; (void)k; return false; }
void retro_unload_game(void) { free(px); }
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
void *retro_get_memory_data(unsigned i) { return i == RETRO_MEMORY_SAVE_RAM ? ram : 0; }
size_t retro_get_memory_size(unsigned i) { return i == RETRO_MEMORY_SAVE_RAM ? sizeof ram : 0; }
