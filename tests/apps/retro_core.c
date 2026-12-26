/* retro_core.c - a libretro core for testing sdk/libretro/host.c. The game is a text file: pixel format (0, 1, 2 as in libretro.h),
 * rotation (0 to 3), width, height, aspect ratio in hundredths. The picture has a red corner top left, green top right, blue
 * bottom left, white bottom right as the player sees it, and grey elsewhere. The battery memory counts the starts. */
#include "libretro.h"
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
void retro_run(void)
{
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
	env(RETRO_ENVIRONMENT_GET_VARIABLE, &v); env(RETRO_ENVIRONMENT_GET_VARIABLE, &c); say(RETRO_LOG_INFO, "options %s %s\n", v.value, c.value); return (px = calloc((w + 8) * h, 4)) != 0;
}
bool retro_load_game_special(unsigned t, const struct retro_game_info *i, size_t k) { (void)t; (void)i; (void)k; return false; }
void retro_unload_game(void) { free(px); }
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
void *retro_get_memory_data(unsigned i) { return i == RETRO_MEMORY_SAVE_RAM ? ram : 0; }
size_t retro_get_memory_size(unsigned i) { return i == RETRO_MEMORY_SAVE_RAM ? sizeof ram : 0; }
