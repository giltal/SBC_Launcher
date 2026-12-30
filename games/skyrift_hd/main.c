/*
 * Skyrift HD: anti-gravity racing over a sunset city and a bay at night, drawn by the GPU at 640 x 480 or more. A fork of Skyrift (see sr.h).
 *
 * Controls, as in the original: D-pad or stick steers; A, R2 or up = thrust; L1 / R1 = left / right airbrake (both, L2 or down = brake);
 * B = fire the weapon you picked up; X = absorb it for energy; START / SELECT = pause. A roller steers too, on a board that has one.
 *
 * Settings, records and the saved race: /sd/data/skyrift_hd.
 *
 * Arguments: size N = N lines (480, 600, 768, 960), also more than the board offers; auto = the computer flies (no records); race = straight into a race;
 *            track N, class N, laps N, team N; continue = the saved race; savetest = save after 10 s and end; title; fps; nosound; seed N; secs N;
 *            for pictures: skip N = N seconds have passed at the start, still = and time stands; at N = N m along the track; menu, pausemenu, row N = its row, icon, angle N;
 *            parts = what each part of the picture costs
 */
#include "sr.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

PAPP_MANIFEST(.id = "giltal.skyrift_hd", .name = "Skyrift HD", .version = PAPP_APP_VERSION, .main_stack = 262144);

#define DATA "/sd/data/skyrift_hd"
static bool s_run = true; static int s_menu, s_sel, s_built = -1; static float s_mt; static int s_steer = -1;

static void settings_io(bool save)
{
    if (save) { mkdir("/sd/data", 0777); mkdir(DATA, 0777); }
    FILE *f = fopen(DATA "/settings.txt", save ? "w" : "r");
    if (f && save) fprintf(f, "track=%d\nclass=%d\nlaps=%d\nroller=%d\nauto=%d\nteam=%d\nsound=%d\nmusic=%d\nfps=%d\nlines=%d\n", g_track_i, g_class, g_laps, s_steer < 0 ? -1 : g_roller, g_autothrust, g_team, g_sound_on, g_music_on, g_show_fps, g_size < 0 ? 0 : k_size[g_size].h);
    else if (f) { char l[64], k[24]; int v; while (fgets(l, sizeof l, f)) if (sscanf(l, "%23[a-z]=%d", k, &v) == 2) { if (!strcmp(k, "track") && v >= 0 && v < NTRACKS) g_track_i = v; else if (!strcmp(k, "class") && v >= 0 && v < NCLASSES) g_class = v; else if (!strcmp(k, "laps") && v >= 1 && v <= 5) g_laps = v; else if (!strcmp(k, "roller") && v >= 0) { g_roller = v; s_steer = v; } else if (!strcmp(k, "auto")) g_autothrust = v; else if (!strcmp(k, "team") && v >= 0 && v < NSHIPS) g_team = v; else if (!strcmp(k, "sound")) g_sound_on = v; else if (!strcmp(k, "music")) g_music_on = v; else if (!strcmp(k, "fps")) g_show_fps = v; else if (!strcmp(k, "lines")) g_size = gl_size_of(v); } }
    if (f) fclose(f);
    g_td = &k_track[g_track_i]; g_cl = &k_class[g_class];
}
static void loading(const char *s, float k)
{
    glClearColor(0.02f, 0.025f, 0.055f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); if (g_tex[T_FX]) { ui_begin(); ui_text(320, 206, 26, s, 0xE0ECFF, 1, 0, true); ui_skew(170, 250, 300, 7, 3, 0x1C2840, 1); ui_skew(170, 250, 300 * k, 7, 3, g_td->neon, 1); ui_end(); } gl_show();
}
/* everything that belongs to g_track_i */
static bool build(void)
{
    if (s_built == g_track_i) return true; g_td = &k_track[g_track_i]; int64_t a = papp_time_us(); loading(g_td->name, 0.05f); build_track(); place_pads(); ui_map_make(); tex_track(); loading(g_td->name, 0.55f); int64_t b = papp_time_us(); if (!world_build()) return false; s_built = g_track_i; papp_log("skyrift_hd: %s: pictures %d ms, course %d ms\n", g_td->name, (int)((b - a) / 1000), (int)((papp_time_us() - b) / 1000)); loading(g_td->name, 1); return true;
}
bool track_switch(int t) { g_track_i = t; return build(); }

/* ── menus ── */
typedef struct { int dx, dy; bool ok, back; } nav_t; static uint32_t s_btn = ~0u;
static nav_t nav(float dt)
{
    papp_gamepad_t p = { 0 }; uint32_t h = papp_input_gamepad(0, &p) ? p.buttons : 0, pr = h & ~s_btn; s_btn = h; static int last; static float rep; nav_t n = { 0 }; int d = (h & PAPP_BTN_UP) || p.ly < -18000 ? -1 : (h & PAPP_BTN_DOWN) || p.ly > 18000 ? 1 : (h & PAPP_BTN_LEFT) || p.lx < -18000 ? -2 : (h & PAPP_BTN_RIGHT) || p.lx > 18000 ? 2 : 0; rep -= dt; if (d && (d != last || rep <= 0)) { if (abs(d) == 2) n.dx = d / 2; else n.dy = d; rep = d != last ? 0.40f : 0.13f; } last = d; n.ok = pr & (PAPP_BTN_A | PAPP_BTN_X); n.back = pr & (PAPP_BTN_B | PAPP_BTN_START | PAPP_BTN_SELECT); return n;
}
enum { M_CONT, M_NEW, M_TRACK, M_CLASS, M_LAPS, M_TEAM, M_STEER, M_THRUST, M_SOUND, M_MUSIC, M_SIZE, M_FPS, M_SAVE, M_AGAIN, M_QUIT, M_EXIT };
static const char *const k_row[] = { "CONTINUE", "NEW RACE", "TRACK", "CLASS", "LAPS", "TEAM", "STEERING", "THRUST", "SOUND", "MUSIC", "RESOLUTION", "SHOW FPS", "SAVE RACE", "RESTART", "QUIT TO TITLE", "EXIT GAME" };
static int s_track; static bool s_has_roller;
static int menu_rows(int *r)
{
    int n = 0; if (s_menu == 1) { if (g_save_lap >= 0) r[n++] = M_CONT; r[n++] = M_NEW; r[n++] = M_TRACK; r[n++] = M_CLASS; r[n++] = M_LAPS; r[n++] = M_TEAM; } else { r[n++] = M_CONT; if (g_state == ST_RACE || g_state == ST_COUNT) r[n++] = M_SAVE; r[n++] = M_AGAIN; }
    if (s_has_roller) r[n++] = M_STEER; r[n++] = M_THRUST; r[n++] = M_SOUND; r[n++] = M_MUSIC; if (g_nsizes > 1) r[n++] = M_SIZE; r[n++] = M_FPS; if (s_menu == 2) r[n++] = M_QUIT; r[n++] = M_EXIT; return n;
}
static void menu_open(int m) { s_menu = m; s_sel = 0; s_mt = 0; s_track = g_track_i; s_btn = ~0u; }
static void menu_shut(void) { s_menu = 0; g_garage = -1; input_reset(); settings_io(true); }
static bool ready(void) { if (track_switch(s_track)) return true; s_run = false; return false; }
static void to_title(void) { start_attract(); render_reset(); }
static void start(void) { start_race(); render_reset(); }
static void menu(float dt)
{
    int r[16], n = menu_rows(r); s_mt += dt; nav_t v = nav(dt); if (s_mt < 0.2f) v = (nav_t){ 0 }; if (v.dy) { s_sel = (s_sel + v.dy + n) % n; sfx(520, 520, 30, WAVE_SQUARE, 0.06f); } int row = r[s_sel], d = v.dx ? v.dx : v.ok ? 1 : 0; g_garage = s_menu == 1 && row == M_TEAM ? g_team : -1;
    if (d && row >= M_TRACK && row <= M_FPS) {
        switch (row) { case M_TRACK: s_track = (s_track + d + NTRACKS) % NTRACKS; break; case M_CLASS: g_class = (g_class + d + NCLASSES) % NCLASSES; g_cl = &k_class[g_class]; break; case M_LAPS: g_laps = 1 + (g_laps - 1 + d + 5) % 5; break; case M_TEAM: g_team = (g_team + d + NSHIPS) % NSHIPS; g_garage = g_team; break; case M_STEER: g_roller = !g_roller; s_steer = g_roller; break; case M_THRUST: g_autothrust = !g_autothrust; break; case M_SOUND: g_sound_on = !g_sound_on; break; case M_MUSIC: g_music_on = !g_music_on; break; case M_SIZE: g_size = (g_size + d + g_nsizes) % g_nsizes; break; case M_FPS: g_show_fps = !g_show_fps; break; }
        sfx(660, 660, 40, WAVE_SQUARE, 0.08f);
    } else if (v.back) { bool t = s_menu == 1; menu_shut(); if (t && s_track != g_track_i) { if (ready()) { settings_io(true); to_title(); } } return; }
    else if (v.ok) {
        bool t = s_menu == 1; sfx(880, 1320, 160, WAVE_TRI, 0.16f); menu_shut(); switch (row) {
        case M_CONT: if (t && !load_race()) { save_peek(); note("SAVE DAMAGED", 2); } render_reset(); return; case M_NEW: if (ready()) { settings_io(true); start(); } return; case M_SAVE: note(save_race() ? "RACE SAVED" : "COULD NOT SAVE", 1.6f); return; case M_AGAIN: start(); return; case M_QUIT: to_title(); return; case M_EXIT: s_run = false; return; }
    }
    static const char *const onoff[2] = { "OFF", "ON" }; const char *rows[16], *vals[16]; char ct[32], lp[8]; snprintf(ct, sizeof ct, "CONTINUE  LAP %d", g_save_lap + 1); snprintf(lp, sizeof lp, "%d", g_laps);
    for (int i = 0; i < n; i++) { int k = r[i]; rows[i] = k == M_CONT ? (s_menu == 2 ? "RESUME" : ct) : k_row[k]; vals[i] = k == M_TRACK ? k_track[s_track].name : k == M_CLASS ? g_cl->name : k == M_LAPS ? lp : k == M_TEAM ? k_team[g_team].name : k == M_STEER ? (g_roller ? "ROLLER" : "PAD") : k == M_THRUST ? (g_autothrust ? "AUTOMATIC" : "BUTTON") : k == M_SOUND ? onoff[g_sound_on] : k == M_MUSIC ? onoff[g_music_on] : k == M_SIZE ? k_size[g_size].name : k == M_FPS ? onoff[g_show_fps] : NULL; }
    ui_menu(s_menu == 1 ? "SKYRIFT" : "PAUSED", rows, vals, n, s_sel, s_mt);
}

int main(int argc, char **argv)
{
    settings_io(false); int secs = 0, skip = 0, at = -1, seed = 0, row = 0; bool nosound = false, now = false, still = false, parts = false, menu1 = false, menu2 = false, cont = false, savetest = false, any = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i]; int n = i + 1 < argc ? atoi(argv[i + 1]) : 0; any = true;
        if (!strcmp(a, "auto")) g_auto = now = true; else if (!strcmp(a, "race")) now = true; else if (!strcmp(a, "title")) now = false; else if (!strcmp(a, "fps")) g_show_fps = true; else if (!strcmp(a, "nosound")) nosound = true; else if (!strcmp(a, "still")) still = true; else if (!strcmp(a, "icon")) g_icon = 1; else if (!strcmp(a, "menu")) menu1 = true; else if (!strcmp(a, "pausemenu")) menu2 = now = true; else if (!strcmp(a, "nocull")) g_cull = false; else if (!strcmp(a, "parts")) { parts = still = true; g_swap = 0; } else if (!strcmp(a, "continue")) cont = true; else if (!strcmp(a, "savetest")) g_auto = now = savetest = true;
        else if (i + 1 < argc) { i++; if (!strcmp(a, "secs")) secs = n; else if (!strcmp(a, "skip")) skip = n; else if (!strcmp(a, "at")) at = n; else if (!strcmp(a, "seed")) seed = n; else if (!strcmp(a, "angle")) g_angle = (float)n; else if (!strcmp(a, "samples")) g_samples = n; else if (!strcmp(a, "size")) { g_try = gl_size_of(n) > 0 ? gl_size_of(n) : 0; if (n == 480) g_size = 0; } else if (!strcmp(a, "laps")) g_laps = (int)clampf((float)n, 1, 9); else if (!strcmp(a, "track")) g_track_i = abs(n) % NTRACKS; else if (!strcmp(a, "class")) g_class = abs(n) % NCLASSES; else if (!strcmp(a, "team")) g_team = abs(n) % NSHIPS; else if (!strcmp(a, "row")) row = n; else i--; }
    }
    g_td = &k_track[g_track_i]; g_cl = &k_class[g_class]; srand(seed ? (unsigned)seed : (unsigned)papp_time_us()); s_has_roller = papp_input_analog(PAPP_ANALOG_PADDLE) >= 0; if (s_steer < 0) { g_roller = s_has_roller; if (g_roller) g_autothrust = true; } if (!s_has_roller) g_roller = false;
    int64_t t0 = papp_time_us(); if (!gl_open()) { papp_log("skyrift_hd: no OpenGL ES 2.0 here\n"); return 1; } loading("", 0); models_make(); int64_t t1 = papp_time_us(); tex_fixed(); papp_log("skyrift_hd: models %d ms, pictures %d ms\n", (int)((t1 - t0) / 1000), (int)((papp_time_us() - t1) / 1000)); if (!build()) { papp_log("skyrift_hd: out of memory\n"); gl_close(); return 1; }
    records_io(false); save_peek(); if (!nosound) audio_start(); if (!(cont && g_save_lap >= 0 && load_race())) { if (now) start(); else to_title(); }
    if (at >= 0) { g_state = ST_RACE; for (int i = 0; i < NSHIPS; i++) { ship_t *s = &g_ship[i]; s->dist = at - (double)i * 9; s->u = wrapu((float)s->dist); s->x = i & 1 ? 3.f : -2.f; s->va = 60; ship_pose(s, 0); } frame_t f; track_frame((float)at, &f); look_cam(f.t); }
    if (skip) { for (int i = 0; i < skip * 60; i++) { input_t a = { 0 }; update(&a, 1 / 60.f); render_step(1 / 60.f); } } if (menu1) menu_open(1); if (menu2) menu_open(2); s_sel = row; papp_log("skyrift_hd: running%s, %s, %s class, %d laps\n", g_auto ? " (auto)" : "", g_td->name, g_cl->name, g_laps);
    int64_t t_start = papp_time_us(), last = t_start, st = t_start; int fr = 0, slow = 0, worst = 0, ms = 0; double sum = 0, wait = 0; float tt = 0, fps = 0;
    while (s_run && !papp_exit_requested()) {
        gl_size(); int64_t t = papp_time_us(); float dt = fminf((float)(t - last) * 1e-6f, 0.05f); last = t; if (secs > 0 && t - t_start > (int64_t)secs * 1000000) break; if (fabsf(dt - 1 / 60.f) < 0.003f) dt = 1 / 60.f; tt += dt; const int was = s_built, stw = g_state;
        input_t in = { 0 }; if (!s_menu) {
            in = read_input(dt); if (g_state == ST_TITLE) { if (in.start || in.pause) { sfx(660, 1320, 200, WAVE_TRI, 0.18f); menu_open(1); } } else if (in.pause) { menu_open(2); sfx(520, 390, 120, WAVE_TRI, 0.12f); } else if (g_state == ST_RESULTS && ((in.start && g_state_t > 1) || (g_auto && g_state_t > 6))) { if (g_auto) start(); else to_title(); in = (input_t){ 0 }; }
        }
        const bool paused = s_menu == 2; audio_scene(paused ? 2 : g_state == ST_TITLE ? 0 : 1); if (savetest && g_state == ST_RACE && g_race_t > 10) { papp_log("skyrift_hd: savetest: %s\n", save_race() ? "saved" : "could not save"); break; }
        if (!paused && !still) { if (dt > 0) update(&in, dt); render_step(dt); } else if (still && fr < 2) render_step(1 / 60.f);
        if (g_state == ST_RESULTS && stw != ST_RESULTS) { char b[16]; fmt_time(b, sizeof b, PLAYER->finish_t); papp_log("skyrift_hd: race over: %s, place %d of %d\n", PLAYER->finished ? b : "out", PLAYER->place, NSHIPS); }
        render_scene(still ? 1.3f : tt); ui_begin(); if (!g_icon) { if (g_state == ST_TITLE) { if (!s_menu) ui_title(g_state_t); } else if (s_menu != 2) ui_hud(fps, ms, dt); } if (s_menu) menu(dt); ui_end(); if (s_built != was) last = papp_time_us();
        int us = (int)(papp_time_us() - t); sum += us; if (us > worst) worst = us; ms = us / 1000; int64_t w0 = papp_time_us(); if (!gl_show()) break; wait += (double)(papp_time_us() - w0);
        fr++; int64_t e = papp_time_us(); if (e - t > 20000) { slow++; if (!parts && !g_icon && fr > 1 && s_built == was) g_far = fmaxf(0.5f, g_far - 0.03f); } else g_far = fminf(1, g_far + 0.0012f);
        if (e - st > (parts ? 1200000 : 2000000)) {
            fps = (float)fr * 1e6f / (float)(e - st); papp_log("skyrift_hd: %.1f pictures/s, %d late, processor %.1f ms (at most %.1f), %d triangles, %d calls; far %.2f, state %d, lap %d, place %d, %.0f km/h, energy %.0f, at %.0f m\n", (double)fps, slow, sum / fr / 1000, worst / 1000.0, g_tris, g_calls, (double)g_far, g_state, PLAYER->lap + 1, PLAYER->place, (double)(PLAYER->va * SPEED_KMH), (double)PLAYER->energy, (double)PLAYER->u);
            if (parts || g_show_fps) { char l[160]; int n = 0; for (int i = 0; i < PR_COUNT; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %d", g_by[i]); papp_log("skyrift_hd: triangles by shader:%s\n", l); }
            if (parts) { static const int m[] = { 0, 0, 0, 0, 0x1000, 0x2000, 3, 4, 8, 1 << PR_LAND, 1 << PR_MIRROR, 1 << PR_MODEL, 1 << PR_TEX, 1 << PR_WATER, 1 << PR_SKY, 0 }; static int k; papp_log("skyrift_hd: part %x left out: %.2f ms a picture, processor %.1f, present %.1f\n", g_off, (double)(e - st) / 1000 / fr, sum / fr / 1000, wait / fr / 1000); if (++k >= NC(m)) s_run = false; else g_off = m[k]; } wait = 0; st = e; fr = slow = worst = 0; sum = 0;
        }
    }
    if (!any) settings_io(true); audio_stop(); world_free(); models_free(); tex_free(); gl_close(); return 0;
}
