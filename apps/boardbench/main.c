/* Board Benchmark: measures a board and shows what it can do. The result is also a file: /sd/data/boardbench/<board>.json; bench/compare.py puts several side by side.
 *
 * Arguments: auto = run at once and end; and what to run: cpu, mem, gpu, card, heat (default: all but heat); secs N = length of the heat test; page N = show a page of the last result, for pictures; brief = for the tests. */
#include "bench.h"
#include "papp/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "ref.h"

PAPP_MANIFEST(.id = "giltal.boardbench", .name = "Board Benchmark", .version = PAPP_APP_VERSION, .main_stack = 262144);

/* ── results ── */
res_t g_res[256]; int g_nres;
static res_t *find(const char *k) { for (int i = 0; i < g_nres; i++) if (!strcmp(g_res[i].key, k)) return &g_res[i]; return NULL; }
void res_set(const char *k, double v, const char *u) { if (!isfinite(v)) v = 0; res_t *r = find(k); if (!r) { if (g_nres == 256) return; r = &g_res[g_nres++]; snprintf(r->key, sizeof r->key, "%s", k); } r->v = v; r->unit = u; papp_log("bench: %-24s %.4g %s\n", k, v, u); }
double res_get(const char *k) { res_t *r = find(k); return r ? r->v : 0; }
static double ref(const char *k) { for (size_t i = 0; i < sizeof k_ref / sizeof *k_ref; i++) if (!strcmp(k_ref[i].key, k)) return k_ref[i].v; return 0; }
/* how many times the reference board, as a geometric mean: 100 = the same. 0: something is missing */
static double score(const char *const *keys) { double s = 0; int n = 0; for (; *keys; keys++, n++) { double v = res_get(*keys), r = ref(*keys); if (v <= 0 || r <= 0) return 0; s += log(v / r); } return n ? 100 * exp(s / n) : 0; }
static const char *const k_one[] = { "cpu.fast.coremark", "cpu.fast.interp", "cpu.fast.nbody", "cpu.fast.simd", NULL }, *const k_all[] = { "cpu.all.coremark", "cpu.all.interp", "cpu.all.nbody", "cpu.all.simd", NULL };
static const char *const k_mem[] = { "mem.fast.read", "mem.fast.write", "mem.fast.copy", "mem.all.copy", NULL }, *const k_gpu[] = { "gpu.fill", "gpu.texture", "gpu.shader", "gpu.triangles", "gpu.calls", "gpu.upload", "gpu.scene.480", "gpu.scene.720", NULL };
static void scores(void) { static const struct { const char *k; const char *const *of; } s[] = { { "score.one", k_one }, { "score.all", k_all }, { "score.memory", k_mem }, { "score.gpu", k_gpu } }; for (int i = 0; i < 4; i++) { double v = score(s[i].of); if (v > 0) res_set(s[i].k, v, "points"); } }

static char s_model[80]; static int s_mb;
static void about(void)
{
	FILE *f = fopen("/proc/device-tree/model", "r"); if (f) { size_t n = fread(s_model, 1, sizeof s_model - 1, f); s_model[n] = 0; fclose(f); } if (!*s_model) snprintf(s_model, sizeof s_model, "%s", papp_board_id()); for (char *p = s_model; *p; p++) if (*p == '"' || *p == '\\' || *p < ' ') *p = ' ';
	s_mb = (int)((double)sysconf(_SC_PHYS_PAGES) * (double)sysconf(_SC_PAGESIZE) / 1048576);
}
static void save(void)
{
	char p[100]; mkdir("/sd/data", 0777); mkdir("/sd/data/boardbench", 0777); snprintf(p, sizeof p, "/sd/data/boardbench/%s.json", g_brief ? "brief" : papp_board_id()); FILE *f = fopen(p, "w"); if (!f) { papp_log("bench: cannot write %s\n", p); return; }
	time_t t = time(NULL); struct tm m; localtime_r(&t, &m); fprintf(f, "{\n \"format\": 1, \"version\": \"%s\",\n \"board\": \"%s\", \"model\": \"%s\", \"memory_mb\": %d, \"gpu\": \"%s\",\n \"date\": \"%04d-%02d-%02d\",\n \"cores\": [", PAPP_APP_VERSION, papp_board_id(), s_model, s_mb, gpu_name(), m.tm_year + 1900, m.tm_mon + 1, m.tm_mday);
	for (int i = 0; i < g_cpu.count; i++) fprintf(f, "%s{\"kind\": \"%s\", \"part\": \"0x%03X\", \"max_mhz\": %d}", i ? ", " : "", g_cpu.cpu[i].kind == PAPP_CPU_PERFORMANCE ? "fast" : "small", g_cpu.cpu[i].part, g_cpu.cpu[i].max_mhz);
	fprintf(f, "],\n \"results\": {\n"); for (int i = 0; i < g_nres; i++) fprintf(f, "  \"%s\": %.6g%s\n", g_res[i].key, g_res[i].v, i + 1 < g_nres ? "," : ""); fprintf(f, " }\n}\n"); if (fclose(f)) papp_log("bench: %s is not complete\n", p); else papp_log("bench: written to %s\n", p);
}

/* ── the screen: 1280 x 720 drawn by the processor, shown by the GPU ── */
static uint16_t *s_px; static bool s_quit, s_stop; bool g_brief; static int s_step, s_steps = 1;
static void begin(void) { ui_target(s_px, UI_W); ui_fill(0, 0, UI_W, UI_H, UI_C_BG); }
static void end(void) { if (!gpu_show(s_px, UI_W, UI_H)) s_quit = true; }
enum { K_LEFT = 1, K_RIGHT = 2, K_UP = 4, K_DOWN = 8, K_OK = 16, K_BACK = 32 };
static int keys(void)              /* what was pressed since the last look */
{
	static uint32_t old = ~0u; uint32_t k = 0; papp_gamepad_t p = { 0 }; if (papp_input_gamepad(0, &p)) k = (p.buttons & PAPP_BTN_LEFT || p.lx < -18000 ? K_LEFT : 0) | (p.buttons & PAPP_BTN_RIGHT || p.lx > 18000 ? K_RIGHT : 0) | (p.buttons & PAPP_BTN_UP || p.ly < -18000 ? K_UP : 0) | (p.buttons & PAPP_BTN_DOWN || p.ly > 18000 ? K_DOWN : 0) | (p.buttons & PAPP_BTN_A ? K_OK : 0) | (p.buttons & PAPP_BTN_B ? K_BACK : 0);
	k |= (papp_input_key_down(0x50) ? K_LEFT : 0) | (papp_input_key_down(0x4F) ? K_RIGHT : 0) | (papp_input_key_down(0x52) ? K_UP : 0) | (papp_input_key_down(0x51) ? K_DOWN : 0) | (papp_input_key_down(0x28) ? K_OK : 0) | (papp_input_key_down(0x29) ? K_BACK : 0); int n = (int)(k & ~old); old = k; return n;
}
bool stopped(void) { if (papp_exit_requested()) s_quit = s_stop = true; if (keys() & K_BACK) s_stop = true; return s_stop; }
bool step(const char *group, const char *what)
{
	if (stopped()) return false; papp_log("bench: %s: %s\n", group, what); s_step++;
	for (int k = 0; k < 2 && !s_quit; k++) { begin(); ui_text_c(ui_large, 640, 250, group, UI_C_TEXT); ui_text_c(ui_med, 640, 330, what, UI_C_BLUE); ui_rrect(290, 400, 700, 14, 7, UI_C_PANEL); int w = 700 * s_step / (s_steps + 1); if (w > 700) w = 700; if (w > 14) ui_rrect(290, 400, w, 14, 7, UI_C_GREEN); ui_text_c(ui_small, 640, 470, "The picture stands still while it measures: drawing would cost time. Hold B to stop.", UI_C_DIM); end(); }
	papp_delay_ms(150); return !s_quit;
}

/* ── the heat test: every core and the GPU as busy as they can be ── */
static int s_heat_s = 180; static float s_hc[80], s_hf[80], s_ht[80]; static int s_hn;
static double temperature(void)       /* the hottest sensor of the processor, or the first there is */
{
	double best = -1, first = -1; for (int i = 0; i < 16; i++) { char p[80], t[40] = ""; long v = 0; snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/type", i); FILE *f = fopen(p, "r"); if (!f) break; if (fscanf(f, "%39s", t) != 1) t[0] = 0; fclose(f); snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/temp", i); if (!(f = fopen(p, "r"))) continue; if (fscanf(f, "%ld", &v) != 1) v = 0; fclose(f); double c = v / 1000.0; if (first < 0) first = c; if (strstr(t, "cpu") && c > best) best = c; }
	return best > 0 ? best : first;
}
static void heat_run(void)
{
	if (!step("Heat", "all cores and the GPU together: does it stay as fast?")) return; double t0 = temperature(); s_hn = 0; void *b = keep_busy_start(); heat_begin(); int64_t a = papp_time_us(), w = a, shown = a; double u0 = keep_busy_units(b); int fr = 0; double cs[2] = { 0 }, fs[2] = { 0 }; int win = s_heat_s / 20 > 0 ? (s_heat_s + 35) / 36 : 1; if (win > 5) win = 5;
	while (heat_frame((float)(papp_time_us() - a) * 1e-6f)) {
		int64_t t = papp_time_us(); fr++; if (t - shown > 100000) { heat_show(); shown = papp_time_us(); }
		if (t - w >= win * 1000000) { double u = keep_busy_units(b), s = (double)(t - w) * 1e-6; if (s_hn < 80) { s_hc[s_hn] = (float)((u - u0) / s); s_hf[s_hn] = (float)(fr / s); s_ht[s_hn] = (float)temperature(); papp_log("bench: heat %3d s: %.0f M instructions/s, %.1f frames/s, %.1f C\n", (int)((t - a) / 1000000), (double)s_hc[s_hn], (double)s_hf[s_hn], (double)s_ht[s_hn]); s_hn++; } u0 = u; fr = 0; w = papp_time_us(); if (t - a >= (int64_t)s_heat_s * 1000000) break; }
	}
	heat_end(); keep_busy_stop(b); if (s_hn < 4 || s_stop) return; int n = s_hn / 6 > 0 ? s_hn / 6 : 1; float hot = 0; for (int i = 0; i < n; i++) { cs[0] += s_hc[i] / n; cs[1] += s_hc[s_hn - 1 - i] / n; fs[0] += s_hf[i] / n; fs[1] += s_hf[s_hn - 1 - i] / n; } for (int i = 0; i < s_hn; i++) hot = fmaxf(hot, s_ht[i]);
	res_set("heat.cpu", 100 * cs[1] / cs[0], "% kept"); res_set("heat.gpu", 100 * fs[1] / fs[0], "% kept"); if (t0 > 0) { res_set("heat.from", t0, "C"); res_set("heat.to", hot, "C"); } res_set("heat.seconds", s_heat_s, "s");
}

/* a hot board is slower with all cores: measured, 10 % right after the heat test. So it waits until it is below 65 C, or no cooler than half a minute ago, five minutes at most */
static void cool_down(void)
{
	double t = temperature(), old = t; if (t <= 0 || g_brief) return; int64_t a = papp_time_us(), look = a;
	while (t > 65 && papp_time_us() - a < 300000000 && !stopped()) { char b[100]; snprintf(b, sizeof b, "%.0f C now: it waits for 65 C, so that every run starts alike", t); begin(); ui_text_c(ui_large, 640, 250, "Cooling down", UI_C_TEXT); ui_text_c(ui_med, 640, 330, b, UI_C_BLUE); end(); papp_delay_ms(500); t = temperature(); if (papp_time_us() - look > 30000000) { if (old - t < 0.5) break; old = t; look = papp_time_us(); } }
	if (!s_stop) { papp_log("bench: waited %d s\n", (int)((papp_time_us() - a) / 1000000)); res_set("start.temperature", t, "C"); }
}

enum { R_CPU = 1, R_MEM = 2, R_GPU = 4, R_CARD = 8, R_HEAT = 16 };
static void run(int what)
{
	s_step = 0; s_stop = false; int kinds = g_small < 0 ? 2 : 3; s_steps = (what & R_CPU ? kinds * 4 + kinds - 1 : 0) + (what & R_MEM ? kinds * 2 - 1 : 0) + (what & R_GPU ? 9 : 0) + (what & R_CARD ? 2 : 0) + (what & R_HEAT ? 1 : 0);
	cool_down(); if (what & R_CPU && !s_stop) cpu_run(); if (what & R_MEM && !s_stop) mem_run(); if (what & R_GPU && !s_stop) gpu_run(); if (what & R_CARD && !s_stop) card_run(); if (what & R_HEAT && !s_stop) heat_run();
	if (!s_stop) { scores(); save(); }
}

/* ── the pages ── */
static const char *num(char *b, double v, const char *none) { if (v <= 0) return none; snprintf(b, 32, v >= 100 ? "%.0f" : v >= 10 ? "%.1f" : "%.2f", v); return b; }
static void head(const char *t, int pg, int n) { char b[120]; ui_text_l(ui_large, 60, 60, t, UI_C_TEXT); snprintf(b, sizeof b, "%s, %d MB", s_model, s_mb); ui_text_r(ui_small, 1220, 60, b, UI_C_DIM); ui_fill(60, 100, 1160, 2, UI_C_BORDER); snprintf(b, sizeof b, "Page %d of %d: left and right        B: back", pg + 1, n); ui_text_c(ui_small, 640, 690, b, UI_C_DIM); }
static void row(int y, const char *l, const char *a, const char *b, const char *c, const char *u) { ui_text_l(ui_med, 80, y, l, UI_C_TEXT); ui_text_r(ui_med, 640, y, a, UI_C_GREEN); ui_text_r(ui_med, 800, y, b, UI_C_GREEN); ui_text_r(ui_med, 960, y, c, UI_C_GREEN); ui_text_l(ui_small, 990, y, u, UI_C_DIM); }
static void cols(const char *a, const char *b, const char *c) { ui_text_r(ui_small, 640, 135, a, UI_C_DIM); ui_text_r(ui_small, 800, 135, b, UI_C_DIM); ui_text_r(ui_small, 960, 135, c, UI_C_DIM); }
static const char *R(char *b, const char *fmt, const char *mid) { char k[40]; snprintf(k, sizeof k, fmt, mid); return num(b, res_get(k), "-"); }
static void page_all(void)
{
	static const struct { const char *k, *name, *text; } s[] = { { "score.one", "One core", "most games and emulators wait for one core" }, { "score.all", "All cores", "programs that share their work out" }, { "score.memory", "Memory", "large pictures, large levels" }, { "score.gpu", "GPU", "3D games, high resolutions" } };
	for (int i = 0; i < 4; i++) { int y = 170 + i * 110; double v = res_get(s[i].k); char b[32]; ui_text_l(ui_med, 80, y, s[i].name, UI_C_TEXT); ui_text_l(ui_small, 80, y + 36, s[i].text, UI_C_DIM); ui_rrect(620, y - 8, 440, 30, 8, UI_C_PANEL); double w = v / 200 * 440; if (w > 440) w = 440; if (w > 16) ui_rrect(620, y - 8, (int)w, 30, 8, UI_C_GREEN); if (v > 0) snprintf(b, sizeof b, "%.0f", v); else snprintf(b, sizeof b, "-"); ui_text_r(ui_large, 1200, y + 6, b, UI_C_TEXT); }
	ui_text_l(ui_small, 80, 620, "100 = an Orange Pi Zero 3W with 1 GB. Twice the number is twice as fast.", UI_C_DIM);
}
static void page_cpu(void)
{
	static const struct { const char *l, *k, *u; } r[] = { { "Clock, measured", "cpu.%s.mhz", "MHz" }, { "CoreMark", "cpu.%s.coremark", "iterations/s" }, { "Interpreter", "cpu.%s.interp", "M instructions/s" }, { "n-body, double", "cpu.%s.nbody", "M steps/s" }, { "Vector unit", "cpu.%s.simd", "GFLOPS" } }; char a[32], b[32], c[32], t[100];
	cols("one fast core", "one small core", "all cores"); for (int i = 0; i < 5; i++) row(185 + i * 62, r[i].l, R(a, r[i].k, "fast"), g_small < 0 ? "-" : R(b, r[i].k, "small"), R(c, r[i].k, "all"), r[i].u);
	int f = __builtin_popcount(g_cpu.performance_mask), e = __builtin_popcount(g_cpu.efficiency_mask); if (e) snprintf(t, sizeof t, "%d fast cores and %d small ones", f, e); else snprintf(t, sizeof t, "%d cores, all of one kind", f); ui_text_l(ui_small, 80, 520, t, UI_C_DIM); ui_text_l(ui_small, 80, 600, "CoreMark is a registered trademark of EEMBC.", UI_C_DIM); ui_text_l(ui_small, 80, 560, "CoreMark gives every core the same amount of work: with two kinds of cores the fast ones wait at the end.", UI_C_DIM);
}
static void page_mem(void)
{
	char a[32], b[32], c[32]; cols("one fast core", "one small core", "all cores"); static const char *const l[3][2] = { { "Read", "mem.%s.read" }, { "Write", "mem.%s.write" }, { "Copy", "mem.%s.copy" } }; for (int i = 0; i < 3; i++) row(175 + i * 42, l[i][0], R(a, l[i][1], "fast"), g_small < 0 ? "-" : R(b, l[i][1], "small"), R(c, l[i][1], "all"), "GB/s");
	const int X = 150, Y = 340, Wd = 1040, Ht = 260; ui_text_l(ui_small, 80, 310, "One access, by the size of what is in use", UI_C_TEXT); static const int tick[] = { 1, 3, 10, 30, 100, 300 };
	#define YY(ns) (Y + Ht - (int)(logf((float)(ns)) / logf(300) * Ht))
	for (int i = 0; i < 6; i++) { snprintf(a, 32, "%d ns", tick[i]); ui_text_r(ui_small, X - 12, YY(tick[i]), a, UI_C_DIM); ui_fill(X, YY(tick[i]), Wd, 1, UI_C_BORDER); }
	for (int i = 0; i < CURVE; i++) { int kb = 8 << i; snprintf(a, 32, kb < 1024 ? "%dK" : "%dM", kb < 1024 ? kb : kb >> 10); ui_text_c(ui_small, X + 30 + i * (Wd - 60) / (CURVE - 1), Y + Ht + 22, a, UI_C_DIM); }
	for (int k = 0; k < 2; k++) { float px = 0, py = 0; for (int i = 0; i < CURVE; i++) { char key[40]; snprintf(key, sizeof key, "cache.%s.ns.%d", g_kind[k], 8 << i); double v = res_get(key); if (v < 1) { if (v <= 0) continue; v = 1; } float x = (float)(X + 30 + i * (Wd - 60) / (CURVE - 1)), y = (float)YY(v); uint16_t col = k ? UI_C_ORANGE : UI_C_GREEN; if (px > 0) ui_line(px, py, x, y, 3, col); ui_disc(x, y, 5, col, 255); px = x; py = y; } }
	ui_text_r(ui_small, g_small < 0 ? 1190 : 1010, 310, "one fast core", UI_C_GREEN); if (g_small >= 0) ui_text_r(ui_small, 1190, 310, "one small core", UI_C_ORANGE);
}
static void line2(int y, const char *l, const char *k, const char *u) { char b[32]; ui_text_l(ui_med, 80, y, l, UI_C_TEXT); ui_text_r(ui_med, 900, y, num(b, res_get(k), "-"), UI_C_GREEN); ui_text_l(ui_small, 930, y, u, UI_C_DIM); }
static void page_gpu(void)
{
	ui_text_l(ui_small, 80, 130, gpu_name(), UI_C_DIM); static const char *const r[][3] = { { "Colour, mixed", "gpu.fill", "million points/s" }, { "Texture, mixed", "gpu.texture", "million points/s" }, { "Calculating (24 steps a point)", "gpu.shader", "million points/s" }, { "Triangles", "gpu.triangles", "million/s" }, { "Draw calls", "gpu.calls", "thousand/s" }, { "New pictures from memory", "gpu.upload", "MB/s" }, { "A game's scene at 640 x 480", "gpu.scene.480", "frames/s" }, { "at 1280 x 720", "gpu.scene.720", "frames/s" }, { "at 1920 x 1080", "gpu.scene.1080", "frames/s" } };
	for (int i = 0; i < 9; i++) line2(178 + i * 52, r[i][0], r[i][1], r[i][2]);
}
static void page_rest(void)
{
	line2(150, "Memory card, writing", "card.write", "MB/s"); line2(200, "Memory card, reading", "card.read", "MB/s"); line2(250, "Memory card, small pieces", "card.random", "4 KB reads/s"); ui_text_l(ui_small, 80, 290, "This is the card's speed as much as the board's.", UI_C_DIM);
	line2(360, "Heat: processor keeps", "heat.cpu", "% of its speed"); line2(410, "Heat: GPU keeps", "heat.gpu", "% of its speed"); line2(460, "Hottest", "heat.to", "C"); if (res_get("heat.cpu") <= 0) ui_text_l(ui_small, 80, 500, "The heat test was not run: it takes three minutes more.", UI_C_DIM);
}
static void pages(int only)
{
	static void (*const p[])(void) = { page_all, page_cpu, page_mem, page_gpu, page_rest }; static const char *const t[] = { "Result", "Processor", "Memory", "GPU", "Card and heat" }; int g = only < 0 ? 0 : only; keys();
	while (!s_quit && !papp_exit_requested()) { int k = keys(); if (k & (K_BACK | K_OK)) return; if (k & K_LEFT) g = (g + 4) % 5; if (k & K_RIGHT) g = (g + 1) % 5; begin(); head(t[g], g, 5); p[g](); end(); papp_delay_ms(20); }
}
static bool load(void)             /* the last result, from the file */
{
	char p[100], l[200], k[40]; double v; snprintf(p, sizeof p, "/sd/data/boardbench/%s.json", papp_board_id()); FILE *f = fopen(p, "r"); if (!f) return false; g_nres = 0; bool in = false;
	while (fgets(l, sizeof l, f)) { if (strstr(l, "\"results\"")) in = true; else if (in && sscanf(l, " \"%39[^\"]\": %lf", k, &v) == 2 && g_nres < 256) { snprintf(g_res[g_nres].key, sizeof g_res->key, "%s", k); g_res[g_nres].unit = ""; g_res[g_nres++].v = v; } } fclose(f); return g_nres > 0;
}

int main(int argc, char **argv)
{
	int what = 0, only = -1; bool now = false; for (int i = 1; i < argc; i++) { const char *a = argv[i]; if (!strcmp(a, "auto")) now = true; else if (!strcmp(a, "brief")) g_brief = true; else if (!strcmp(a, "cpu")) what |= R_CPU; else if (!strcmp(a, "mem")) what |= R_MEM; else if (!strcmp(a, "gpu")) what |= R_GPU; else if (!strcmp(a, "card")) what |= R_CARD; else if (!strcmp(a, "heat")) what |= R_HEAT; else if (!strcmp(a, "secs") && i + 1 < argc) s_heat_s = atoi(argv[++i]); else if (!strcmp(a, "page") && i + 1 < argc) only = atoi(argv[++i]) % 5; }
	if (s_heat_s < 4) s_heat_s = 4; if (!papp_if_thrd() || papp_if_thrd()->hdr.version < 2 || papp_if_thrd()->cpu_info(&g_cpu) != PAPP_E_OK || !g_cpu.count) { papp_log("bench: this launcher does not say which cores there are\n"); return 1; }
	for (int i = 0; i < g_cpu.count; i++) if (g_cpu.efficiency_mask >> i & 1) { g_small = i; break; }
	if (!(s_px = calloc(UI_W * UI_H, 2)) || !gpu_open()) { papp_log("bench: no OpenGL ES 2.0 here\n"); return 1; } about(); papp_log("bench: %s, %d MB, %d cores, %s\n", s_model, s_mb, g_cpu.count, gpu_name());
	if (now) { run(what ? what : R_CPU | R_MEM | R_GPU | R_CARD); gpu_close(); return s_stop ? 2 : 0; } bool have = load(); if (only >= 0) { pages(only); gpu_close(); return 0; }
	static const char *const m[] = { "Measure this board", "Measure, with heat test", "The last result", "Exit" }, *const d[] = { "About two and a half minutes", "Three minutes longer: does it stay fast when it is hot?", "", "" }; int sel = 0; keys();
	while (!s_quit && !papp_exit_requested()) {
		int k = keys(); if (k & K_BACK) break; if (k & K_UP) sel = (sel + 3) % 4; if (k & K_DOWN) sel = (sel + 1) % 4; if (sel == 2 && !have) sel = k & K_UP ? 1 : 3;
		if (k & K_OK) { if (sel == 3) break; if (sel < 2) { g_nres = 0; run((R_CPU | R_MEM | R_GPU | R_CARD) | (sel ? R_HEAT : 0)); if (s_quit) break; if (s_stop) { have = load(); continue; } have = true; } pages(-1); continue; }
		begin(); char b[140]; ui_text_l(ui_large, 60, 70, "Board Benchmark", UI_C_TEXT); snprintf(b, sizeof b, "%s, %d MB, %d cores, %s", s_model, s_mb, g_cpu.count, gpu_name()); ui_text_l(ui_small, 60, 125, b, UI_C_DIM);
		for (int i = 0; i < 4; i++) { int y = 180 + i * 105; bool on = i == sel; ui_rrect(60, y, 1160, 90, 12, on ? UI_C_BLUE : UI_C_PANEL); bool two = *d[i]; ui_text_l(ui_med, 90, y + (two ? 32 : 45), m[i], i == 2 && !have ? UI_C_FAINT : UI_C_TEXT); if (two) ui_text_l(ui_small, 90, y + 64, d[i], on ? UI_C_TEXT : UI_C_DIM); }
		ui_text_c(ui_small, 640, 650, "Close nothing, press nothing while it measures. A: choose, B: back", UI_C_DIM); end(); papp_delay_ms(15);
	}
	gpu_close(); return 0;
}
