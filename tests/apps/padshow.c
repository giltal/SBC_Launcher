/* A pad on the screen, for a person with a pad in the hands: every control lights up and has a tone of its own.
 * L1 sounds left, R1 right; the triggers shake the pad. HOME ends it. Prints what was pressed. */
#include "papp/papp.h"
#include <math.h>
#include <string.h>
PAPP_MANIFEST(.id = "test.padshow", .name = "Pad test", .version = PAPP_APP_VERSION);
enum { W = 640, H = 360, RATE = 48000, N = 800 };
static papp_surface_t *S; static uint16_t *px; static int st;
static void box(int x, int y, int w, int h, uint16_t c) { for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++) for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++) px[j * st + i] = c; }
static void text(int x, int y, int k, uint16_t c, const char *s)
{
	static const uint16_t f[] = { 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED, 0x6B6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD, 0x5A92, 0x72A7 },
		d[] = { 0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF };
	for (; *s; s++, x += 4 * k) { int g = *s >= 'A' && *s <= 'Z' ? f[*s - 'A'] : *s >= '0' && *s <= '9' ? d[*s - '0'] : *s == '-' ? 0x01C0 : 0; for (int i = 0; i < 15; i++) if (g >> (14 - i) & 1) box(x + i % 3 * k, y + i / 3 * k, k, k, c); }
}
static const struct { int bit, x, y, w, h; const char *name; } B[] = {
	{ 0, 500, 200, 40, 40, "A" }, { 1, 545, 155, 40, 40, "B" }, { 2, 455, 155, 40, 40, "X" }, { 3, 500, 110, 40, 40, "Y" },
	{ 4, 60, 50, 100, 24, "L1" }, { 5, 480, 50, 100, 24, "R1" }, { 6, 60, 20, 100, 24, "L2" }, { 7, 480, 20, 100, 24, "R2" },
	{ 8, 235, 130, 60, 26, "SELECT" }, { 9, 345, 130, 60, 26, "START" }, { 10, 170, 262, 80, 80, "" }, { 11, 390, 262, 80, 80, "" },
	{ 16, 100, 110, 40, 40, "UP" }, { 17, 100, 200, 40, 40, "DN" }, { 18, 55, 155, 40, 40, "LE" }, { 19, 145, 155, 40, 40, "RI" } };
int main(void)
{
	papp_surface_cfg_t c = { .width = W, .height = H, .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 2 };
	papp_audio_cfg_t a = { .rate = RATE, .channels = 2, .format = PAPP_AUDIO_S16, .latency_ms = 50 };
	S = papp_if_disp()->surface_create(&c); papp_audio_stream_t *au = papp_audio_open(&a);
	if (!S || !au) return 1;
	static float ph[20], vol[20]; uint32_t seen = 0, before = 0; int rum = 0;
	while (!papp_exit_requested()) {
		papp_gamepad_t g; bool on = papp_input_gamepad(0, &g); uint32_t b = on ? g.buttons : 0;
		for (int i = 0; i < 16; i++) if ((b & ~before) >> B[i].bit & 1) papp_log("pressed %s\n", B[i].bit == 10 ? "L3" : B[i].bit == 11 ? "R3" : B[i].name);
		before = b; seen |= b;
		if (on && (g.lt > 3000 || g.rt > 3000)) { papp_if_inpt()->rumble(0, g.lt, g.rt, 200); rum = 1; } else if (rum) { papp_if_inpt()->rumble(0, 0, 0, 0); rum = 0; }
		px = papp_if_disp()->lock(S, &st); if (!px) break;
		box(0, 0, W, H, 0x10A4);
		if (!on) text(150, 170, 6, 0xFFE0, "SWITCH ON THE PAD");
		else for (int i = 0; i < 16; i++) {
			bool dn = b >> B[i].bit & 1; uint16_t k = dn ? 0xFFE0 : seen >> B[i].bit & 1 ? 0x2589 : 0x4A8B; int l = strlen(B[i].name), s = B[i].w > 50 && l > 2 ? 2 : 4;
			box(B[i].x, B[i].y, B[i].w, B[i].h, k); text(B[i].x + (B[i].w - (l * 4 - 1) * s) / 2, B[i].y + (B[i].h - 5 * s) / 2, s, dn ? 0 : 0xFFFF, B[i].name);
		}
		if (on) {
			box(60, 20, 100 * g.lt / 65535, 5, 0xF800); box(480, 20, 100 * g.rt / 65535, 5, 0xF800);
			box(202 + g.lx * 32 / 32768, 294 + g.ly * 32 / 32768, 16, 16, 0xF800); box(422 + g.rx * 32 / 32768, 294 + g.ry * 32 / 32768, 16, 16, 0xF800);
			text(250, 60, 3, 0x9CD3, "HOME ENDS"); text(263, 200, 2, 0x9CD3, "GREEN - IT WORKED");
		}
		if (papp_disp_present(S)) break;
		static int16_t pcm[N * 2]; papp_audio_stats_t q; papp_audio_stats(au, &q);
		int n = q.capacity_frames - q.queued_frames; if (n > N) n = N;
		for (int f = 0; f < n; f++) {
			float l = 0, r = 0;
			for (int i = 0; i < 16; i++) {
				bool dn = b >> B[i].bit & 1; vol[i] += ((dn ? 0.15f : 0) - vol[i]) * 0.003f;
				if (vol[i] < 0.0005f) continue;
				float v = sinf(ph[i]) * vol[i]; ph[i] += 6.2831853f * 220 * powf(2, i / 12.f * 1.5f) / RATE; if (ph[i] > 6.2831853f) ph[i] -= 6.2831853f;
				if (B[i].bit != 5) l += v;
				if (B[i].bit != 4) r += v;
			}
			pcm[f * 2] = l * 20000; pcm[f * 2 + 1] = r * 20000;
		}
		papp_audio_write(au, pcm, n, 0);
	}
	papp_log("seen %05x\n", (unsigned)seen);
	return 0;
}
