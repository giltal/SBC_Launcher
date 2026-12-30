/*
 * Gorgewing HD: a jet fighter run down a canyon, drawn by the GPU at 640 x 480 or more. A fork of Gorgewing (see gw.h).
 *
 * Controls, as in the original: the stick (or D-pad) steers, up climbs; X or R2 = more throttle, Y or L2 = less; A or R1 = cannon,
 * B or L1 = missile; START = pause.
 *
 * Settings and records: /sd/data/gorgewing_hd.
 *
 * Arguments: size N = N lines (480, 600, 768, 960), also more than the board offers; auto = the computer flies (no records); fly = straight into a game; god = nothing hurts; evening; fps; nosound; log; secs N;
 *            for pictures: skip N = N seconds have been flown at the start, still = and time stands; over
 */
#include "hd.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

PAPP_MANIFEST(.id = "giltal.gorgewing_hd", .name = "Gorgewing HD", .version = PAPP_APP_VERSION, .main_stack = 262144);

#define DATA "/sd/data/gorgewing_hd"
static bool s_invert, s_evening, s_log, s_pause; static int s_sel; static float s_st; static int s_built = -1;
static void settings_io(bool save)
{
    if (save) { mkdir("/sd/data", 0777); mkdir(DATA, 0777); }
    FILE *f = fopen(DATA "/settings.txt", save ? "w" : "r"); if (!f) return;
    if (save) fprintf(f, "invert=%d\nsound=%d\nmusic=%d\nevening=%d\nfps=%d\nlines=%d\n", s_invert, g_sound_on, g_music_on, s_evening, g_show_fps, g_size < 0 ? 0 : k_size[g_size].h);
    else { char l[64], k[24]; int v; while (fgets(l, sizeof l, f)) if (sscanf(l, "%23[a-z]=%d", k, &v) == 2) { if (!strcmp(k, "invert")) s_invert = v; else if (!strcmp(k, "sound")) g_sound_on = v; else if (!strcmp(k, "music")) g_music_on = v; else if (!strcmp(k, "evening")) s_evening = v; else if (!strcmp(k, "fps")) g_show_fps = v; else if (!strcmp(k, "lines")) g_size = gl_size_of(v); } }
    fclose(f);
}
void records_io(bool save)
{
    if (save) { mkdir("/sd/data", 0777); mkdir(DATA, 0777); }
    FILE *f = fopen(DATA "/records.txt", save ? "w" : "r"); if (!f) return;
    if (save) fprintf(f, "GORGEWING 1 score %d dist %d\n", g_hi, g_best_dist); else { int s, d; if (fscanf(f, "GORGEWING 1 score %d dist %d", &s, &d) == 2 && s >= 0 && d >= 0) { g_hi = s; g_best_dist = d; } }
    fclose(f);
}
void rumble(int s, int w, int ms) { if ((g_state == ST_PLAY || g_state == ST_DOWN) && !g_auto) papp_input_rumble(0, (uint16_t)s, (uint16_t)w, (uint32_t)ms); }

/* ── input ── */
typedef struct { input_t g; bool ok, back; int dx, dy; } in_t; static uint32_t s_prev;
static float curve(int raw) { float v = clampf((float)raw / 30000.f, -1, 1), m = fabsf(v), u; if (m <= 0.14f) return 0; u = (m - 0.14f) / 0.86f; u *= 0.35f + 0.65f * u; return v < 0 ? -u : u; }
static in_t input(float dt)
{
    in_t a = { 0 }; papp_gamepad_t p = { 0 }; uint32_t h = papp_input_gamepad(0, &p) ? p.buttons : 0, pr = h & ~s_prev; s_prev = h; float sx = (float)!!(h & PAPP_BTN_RIGHT) - (float)!!(h & PAPP_BTN_LEFT), sy = (float)!!(h & PAPP_BTN_UP) - (float)!!(h & PAPP_BTN_DOWN); if (sx == 0) sx = curve(p.lx); if (sy == 0) sy = -curve(p.ly);
    static int last; static float rep; int d = sy > 0.6f ? -1 : sy < -0.6f ? 1 : sx > 0.6f ? 2 : sx < -0.6f ? -2 : 0; rep -= dt; if (d && (d != last || rep <= 0)) { if (d == 2 || d == -2) a.dx = d / 2; else a.dy = d; rep = d != last ? 0.40f : 0.12f; } last = d;
    a.g.thr_set = -1; a.g.sx = sx; a.g.sy = s_invert ? -sy : sy; if (h & (PAPP_BTN_X | PAPP_BTN_R2)) a.g.dthr += 0.7f; else if (p.rt > 3000) a.g.dthr += 0.9f * (float)p.rt / 65535.f; if (h & (PAPP_BTN_Y | PAPP_BTN_L2)) a.g.dthr -= 0.7f; else if (p.lt > 3000) a.g.dthr -= 0.9f * (float)p.lt / 65535.f;
    a.g.gun = h & (PAPP_BTN_A | PAPP_BTN_R1); a.g.msl = pr & (PAPP_BTN_B | PAPP_BTN_L1); a.g.start = a.ok = pr & PAPP_BTN_A; a.back = pr & PAPP_BTN_B; a.g.pause = pr & (PAPP_BTN_START | PAPP_BTN_SELECT); return a;
}

static void loading(const char *s, float k) { glClearColor(0.05f, 0.03f, 0.02f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); if (g_tex[T_FX]) { ui_begin(); ui_text(320, 210, 24, s, 0xFFE8D0, 1, 0, true); ui_skew(170, 250, 300, 8, 3, 0x3A2A20, 1); ui_skew(170, 250, 300 * k, 8, 3, 0xFF8C28, 1); ui_end(); } gl_show(); }
static bool build(void)                                /* the sun is in the stone: another time of day is another canyon */
{
    if (s_built == s_evening) return true;
    loading("CARVING THE CANYON", 0.4f); int64_t a = papp_time_us(); g_evening = s_evening; render_look(); world_free(); if (!world_build()) return false; int64_t b = papp_time_us(); tex_sky(); s_built = s_evening; papp_log("gorgewing: canyon %d ms, sky %d ms\n", (int)((b - a) / 1000), (int)((papp_time_us() - b) / 1000)); return true;
}
static void title(void) { g_state = ST_TITLE; g_state_t = 0; reset_jet(g_jet.x); g_jet.fuel = g_jet.hull = 100; g_jet.msl = START_MSL; g_jet.lives = 3; render_cam_reset(); }
static void game(void) { new_game(); render_cam_reset(); papp_log("gorgewing: a new game\n"); }

/* ── settings and pause ── */
static void menu(const in_t *in, bool *run)
{
    enum { RESUME, RESTART, PITCH, LIGHT, SOUND, MUSIC, FPS, SIZE, EXIT, N }; bool t = g_state == ST_TITLE; static const char *const onoff[2] = { "OFF", "ON" }; const char *const rows[N] = { t ? "BACK" : "RESUME", t ? "FLY" : "START AGAIN", "PITCH", "LIGHT", "SOUND", "MUSIC", "SHOW FPS", "RESOLUTION", "EXIT GAME" }; const bool one = g_nsizes < 2; if (in->dy) { do s_sel = (s_sel + in->dy + N) % N; while (one && s_sel == SIZE); sfx(520, 520, 45, WAVE_SQUARE, 0.08f); } int s = s_sel;
    if ((in->dx || in->ok) && s >= PITCH && s <= SIZE) { bool *const v[] = { &s_invert, &s_evening, &g_sound_on, &g_music_on, &g_show_fps }; if (s == SIZE) g_size = (g_size + (in->dx ? in->dx : 1) + g_nsizes) % g_nsizes; else *v[s - PITCH] = !*v[s - PITCH]; sfx(660, 660, 50, WAVE_SQUARE, 0.08f); settings_io(true); }
    const char *const vals[N] = { NULL, NULL, s_invert ? "UP DIVES" : "UP CLIMBS", s_evening ? "EVENING" : "DAY", onoff[g_sound_on], onoff[g_music_on], onoff[g_show_fps], k_size[g_size].name, NULL }; const char *r[N], *v[N]; int n = 0, on = 0; for (int i = 0; i < N; i++) { if (one && i == SIZE) continue; if (i == s) on = n; r[n] = rows[i]; v[n++] = vals[i]; } ui_begin(); ui_menu(t ? "SETTINGS" : "PAUSED", r, v, n, on, s_st); ui_end();
    bool close = in->back || in->g.pause || (in->ok && s == RESUME), again = in->ok && s == RESTART; if (in->ok && s == EXIT) *run = false; if (close || again) { s_pause = false; if (s_built != s_evening) { gl_show(); build(); } if (again) game(); }
}
static void engine(void)
{
    const jet_t *j = &g_jet; float s = (j->v - V_MIN) / (V_MAX - V_MIN), q = g_state == ST_TITLE ? 0.5f : 1; bool on = j->alive && j->fuel > 0; if (s_pause) q = 0; audio_engine(on ? 150 + 230 * s + 70 * j->thr : 90, (on ? 0.05f + 0.06f * j->thr : 0) * q, (j->alive ? on ? 0.10f + 0.17f * j->thr : 0.05f : 0) * q); audio_scene(g_state == ST_PLAY || g_state == ST_DOWN);
}

int main(int argc, char **argv)
{
    settings_io(false); records_io(false); int secs = 0, skip = 0, at = 40; bool nosound = false, fly = false, still = false, parts = false, over = false; srand((unsigned)papp_time_us());
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i]; int n = i + 1 < argc ? atoi(argv[i + 1]) : 0;
        if (!strcmp(a, "auto")) g_auto = fly = true; else if (!strcmp(a, "pausemenu")) { fly = s_pause = true; } else if (!strcmp(a, "fly")) fly = true; else if (!strcmp(a, "god")) g_god = true; else if (!strcmp(a, "evening")) s_evening = true; else if (!strcmp(a, "day")) s_evening = false; else if (!strcmp(a, "fps")) g_show_fps = true; else if (!strcmp(a, "log")) s_log = true; else if (!strcmp(a, "nosound")) nosound = true; else if (!strcmp(a, "still")) still = true; else if (!strcmp(a, "over")) over = true; else if (!strcmp(a, "nocull")) g_cull = false; else if (!strcmp(a, "parts")) { parts = still = true; g_swap = 0; }
        else if (!strcmp(a, "samples")) { g_samples = n; i++; } else if (!strcmp(a, "size")) { g_try = gl_size_of(n) > 0 ? gl_size_of(n) : 0; if (n == 480) g_size = 0; i++; } else if (!strcmp(a, "aniso")) { g_aniso = (float)n; i++; } else if (!strcmp(a, "near")) { g_near = n; i++; } else if (!strcmp(a, "fine")) { g_fine = n; i++; } else if (!strcmp(a, "mid")) { g_mid = n; i++; } else if (!strcmp(a, "secs")) { secs = n; i++; } else if (!strcmp(a, "skip")) { skip = n; i++; } else if (!strcmp(a, "at")) { at = n; i++; } else if (!strcmp(a, "seed")) { srand((unsigned)n); i++; }
    }
    int64_t t0 = papp_time_us(); if (!gl_open()) { papp_log("gorgewing: no OpenGL ES 2.0 here\n"); return 1; }
    loading("", 0); models_make(); int64_t t1 = papp_time_us(); tex_fixed(); papp_log("gorgewing: models %d ms, pictures %d ms\n", (int)((t1 - t0) / 1000), (int)((papp_time_us() - t1) / 1000)); if (!build()) { papp_log("gorgewing: out of memory\n"); gl_close(); return 1; } loading("READY", 1);
    reset_jet((float)at); g_spawn_x = (float)at + 260.f; g_fuel_x = (float)at + 300.f; title(); if (fly) { new_game(); if (at != 40) { reset_jet((float)at); g_spawn_x = (float)at + 260.f; g_fuel_x = (float)at + 300.f; } render_cam_reset(); }
    for (int i = 0; i < skip * 60; i++) { input_t in = { .thr_set = -1 }; update(&in, 1 / 60.f); render_cam_follow(1 / 60.f); part_step(1 / 60.f); } if (over) { g_state = ST_OVER; g_state_t = 3; }
    if (!nosound) audio_start();
    int64_t start = papp_time_us(), last = start, st = start; int fr = 0, slow = 0; double sum = 0, wait = 0; int worst = 0; bool run = true;
    while (run && !papp_exit_requested()) {
        gl_size(); int64_t t = papp_time_us(); float dt = fminf((float)(t - last) * 1e-6f, 0.05f); last = t; if (secs > 0 && t - start > (int64_t)secs * 1000000) break;
        if (fabsf(dt - 1 / 60.f) < 0.003f) dt = 1 / 60.f; if (still) dt = 0;
        s_st += dt; in_t in = input(fmaxf(dt, 0.001f)); bool was = s_pause;
        if (!s_pause) {
            if (in.g.pause) { s_pause = true; s_sel = 0; s_st = 0; sfx(660, 880, 120, WAVE_TRI, 0.12f); }
            else if (g_state == ST_TITLE && in.ok && g_state_t > 0.3f) { sfx(660, 1320, 200, WAVE_TRI, 0.18f); game(); in.g.gun = false; }
            else if (g_state == ST_OVER && (g_auto ? g_state_t > 3 : in.ok && g_state_t > 2)) { if (g_auto) game(); else title(); }
        }
        if (!s_pause && !still) { bool down = g_state == ST_DOWN; update(&in.g, dt); if (down && g_state == ST_PLAY) render_cam_reset(); render_cam_follow(dt); }
        engine(); if (parts) render_scene(0); render_scene(s_pause || still ? 0 : dt);
        if (s_pause) { menu(was ? &in : &(in_t){ 0 }, &run); if (!s_pause) last = papp_time_us(); } else { ui_begin(); if (g_state == ST_TITLE) ui_title(still ? 3 : g_state_t); else { hud_play(dt); if (g_state == ST_OVER) ui_over(g_state_t); } ui_end(); }
        int us = (int)(papp_time_us() - t); sum += us; if (us > worst) worst = us; g_ms_draw = us / 1000; int64_t w0 = papp_time_us(); if (!gl_show()) break;
        int64_t e = papp_time_us(); wait += (double)(e - w0); fr++; if (e - t > 20000) slow++;
        if (e - st > (parts ? 1500000 : 2000000)) {
            g_fps = (float)fr * 1e6f / (float)(e - st); papp_log("gorgewing: %.1f pictures/s, %d late, processor %.1f ms (at most %.1f), %d triangles, %d calls\n", (double)g_fps, slow, sum / fr / 1000, worst / 1000.0, g_tris, g_calls); if (s_log) { char l[120]; int n = 0; for (int i = 0; i < PR_COUNT; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %d", g_by[i]); papp_log("gorgewing: x %.0f, %.1f km, state %d, score %d, hull %.0f, fuel %.0f, lives %d; triangles by kind%s\n", (double)g_jet.x, (double)g_dist / 1000, g_state, g_score, (double)g_jet.hull, (double)g_jet.fuel, g_jet.lives, l); }
            if (parts) { static const int m[] = { 0, 0, 1 << PR_WORLD, 1 << PR_MODEL, 1 << PR_TEX, 1 << PR_WATER, 1 << PR_FAR, 0xFFF, 0 }; static int k; papp_log("gorgewing: part %d left out: %.2f ms a picture, processor %.1f, present %.1f\n", g_off, (double)(e - st) / 1000 / fr, sum / fr / 1000, wait / fr / 1000); if (++k >= (int)(sizeof m / sizeof *m)) run = false; else g_off = m[k]; }
            st = e; fr = slow = worst = 0; sum = wait = 0;
        }
    }
    audio_stop(); world_free(); models_free(); tex_free(); gl_close(); return 0;
}
