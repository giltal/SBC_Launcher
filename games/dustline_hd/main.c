/*
 * Dustline HD: a rally stage against the clock, drawn by the GPU at 640 x 480 or more. A fork of Dustline (see dl.h).
 *
 * Controls, as in the original: the stick (or left / right) steers; R2 or UP = gas; A, B or L2 = brake, held at a stop it reverses; DOWN = reverse;
 * X, L1 or R1 = handbrake; Y = back on the road; SELECT = camera; START = pause. In the menu: twin sticks, or a steering wheel with force feedback.
 *
 * Records, ghosts, the saved race and settings: /sd/data/dustline_hd.
 *
 * Arguments: size N = N lines (480, 600, 768, 960), also more than the board offers; auto = the computer drives (rec: and its times count); race = straight into a race; stage N, laps N; evening, day; cam N; fps; nosound; secs N;
 *            for pictures: skip N = N seconds of the race are over at the start, still = and time stands; at N = the car at sample N; icon (angle N = seen from there); menu; pausemenu
 */
#include "dl.h"
#include <stdio.h>
#include <stdlib.h>

PAPP_MANIFEST(.id = "giltal.dustline_hd", .name = "Dustline HD", .version = PAPP_APP_VERSION, .main_stack = 262144);

static int s_built = -1, s_menu, s_sel; static bool s_eve, s_run = true; static float s_mt, s_fps_now; static int s_ms;      /* s_menu: 0 none, 1 the title's, 2 pause */
static void loading(const char *s, float k) { glViewport(0, 0, W, H); glClearColor(0.05f, 0.035f, 0.02f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); if (g_tex[T_FX]) { ui_begin(); ui_text(320, 206, 26, s, 0xFFE8C0, 1, 0, true); ui_skew(170, 250, 300, 8, 3, 0x40342A, 1); ui_skew(170, 250, 300 * k, 8, 3, 0xF6A01C, 1); ui_end(); } gl_show(); }
/* course, land and pictures for g_stage and g_evening */
static bool build(void)
{
    if (s_built == g_stage && s_eve == g_evening) return true; int64_t a = papp_time_us(); loading(k_stage[g_stage].name, 0.05f); g_st = &k_stage[g_stage]; render_look();
    if (s_built != g_stage) { free_props(); build_track(); if (!place_props()) return false; make_notes(); ui_map_make(); } loading(g_st->name, 0.15f); if (!world_build()) return false; loading(g_st->name, 0.6f); int64_t b = papp_time_us(); tex_stage(); s_built = g_stage; s_eve = g_evening; papp_log("dustline_hd: %s%s: land %d ms, pictures %d ms\n", g_st->name, g_evening ? " (evening)" : "", (int)((b - a) / 1000), (int)((papp_time_us() - b) / 1000)); loading(g_st->name, 1); return true;
}
static void to_title(void) { g_state = ST_TITLE; g_state_t = 0; g_laps = RACE_LAPS; race_reset(); render_reset(); }
static void start(void) { g_laps = RACE_LAPS; new_race(); render_reset(); }
static void motors_off(void) { if (g_ctrl == CTRL_WHEEL) wheel_ffb_off(); else pad_rumble_off(); }
static void set_ctrl(int c) { if (c == g_ctrl) return; motors_off(); if (c == CTRL_WHEEL || g_ctrl == CTRL_WHEEL) wheel_set_mode(c == CTRL_WHEEL); g_ctrl = c; }

/* ── menus ── */
typedef struct { int dx, dy; bool ok, back; } nav_t;
static nav_t nav(float dt)
{
    papp_gamepad_t p = { 0 }; uint32_t h = papp_input_gamepad(0, &p) ? p.buttons : 0, pr = h & ~s_prev_btn; s_prev_btn = h; static int last; static float rep; nav_t n = { 0 }; int d = (h & PAPP_BTN_UP) || p.ly < -18000 ? -1 : (h & PAPP_BTN_DOWN) || p.ly > 18000 ? 1 : (h & PAPP_BTN_LEFT) || (p.lx < -18000 && g_ctrl != CTRL_WHEEL) ? -2 : (h & PAPP_BTN_RIGHT) || (p.lx > 18000 && g_ctrl != CTRL_WHEEL) ? 2 : 0; rep -= dt; if (d && (d != last || rep <= 0)) { if (abs(d) == 2) n.dx = d / 2; else n.dy = d; rep = d != last ? 0.40f : 0.12f; } last = d; n.ok = pr & (PAPP_BTN_A | PAPP_BTN_X); n.back = pr & (PAPP_BTN_B | PAPP_BTN_START | PAPP_BTN_SELECT); return n;
}
enum { M_CONT, M_NEW, M_STAGE, M_TIME, M_CTRL, M_SWAP, M_ROT, M_CAM, M_GHOST, M_NOTES, M_SOUND, M_MUSIC, M_SIZE, M_FPS, M_SAVE, M_SAVEX, M_AGAIN, M_QUIT, M_EXIT };
static const char *const k_row[] = { "CONTINUE", "NEW RACE", "STAGE", "TIME OF DAY", "CONTROLS", "SWAP L2 R2", "WHEEL TURN", "CAMERA", "GHOST", "PACE NOTES", "SOUND", "MUSIC", "RESOLUTION", "SHOW FPS", "SAVE RACE", "SAVE AND EXIT", "RESTART", "QUIT RACE", "EXIT GAME" };
static int s_stage;
static int menu_rows(int *r)
{
    int n = 0; if (s_menu == 1) { if (g_save_lap >= 0 && s_stage == g_stage) r[n++] = M_CONT; r[n++] = M_NEW; r[n++] = M_STAGE; r[n++] = M_TIME; r[n++] = M_CTRL; r[n++] = M_SWAP; if (g_ctrl == CTRL_WHEEL) r[n++] = M_ROT; r[n++] = M_SOUND; r[n++] = M_MUSIC; if (g_nsizes > 1) r[n++] = M_SIZE; r[n++] = M_EXIT; return n; }
    bool rc = g_state == ST_RACE || g_state == ST_COUNT; r[n++] = M_CONT; r[n++] = M_CAM; r[n++] = M_GHOST; r[n++] = M_NOTES; r[n++] = M_SOUND; r[n++] = M_MUSIC; if (g_nsizes > 1) r[n++] = M_SIZE; r[n++] = M_FPS; if (rc) { r[n++] = M_SAVE; r[n++] = M_SAVEX; } r[n++] = M_AGAIN; r[n++] = M_QUIT; return n;
}
static void menu_open(int m) { motors_off(); s_menu = m; s_sel = 0; s_mt = 0; s_stage = g_stage; g_state_t = m == 1 ? 1 : g_state_t; }
static void menu_shut(void) { s_menu = 0; s_prev_btn = ~0u; settings_io(true); }
static bool stage_ready(void) { bool ch = s_stage != g_stage; g_stage = s_stage; if (!build()) return false; if (ch) stage_files(); return true; }
static void menu(float dt)
{
    int r[16], n = menu_rows(r); s_mt += dt; nav_t v = nav(dt); if (s_mt < 0.2f) v = (nav_t){ 0 }; if (v.dy) { s_sel = (s_sel + v.dy + n) % n; sfx(520, 520, 30, WAVE_SQUARE, 0.06f); } int row = r[s_sel], d = v.dx ? v.dx : v.ok ? 1 : 0;
    if (d && row >= M_STAGE && row <= M_FPS) {
        switch (row) { case M_STAGE: s_stage = (s_stage + d + NSTAGES) % NSTAGES; break; case M_TIME: g_evening = !g_evening; break; case M_CTRL: set_ctrl((g_ctrl + d + NCTRL_MODES) % NCTRL_MODES); break; case M_SWAP: g_swap_trig = !g_swap_trig; break; case M_ROT: { int k = 0; while (k < NWHEEL_ROT && k_wheel_rot[k] != g_wheel_rot) k++; g_wheel_rot = k_wheel_rot[(k + d + NWHEEL_ROT) % NWHEEL_ROT]; wheel_set_mode(true); break; } case M_CAM: g_cam = (g_cam + d + 3) % 3; break; case M_GHOST: g_ghost_on = !g_ghost_on; break; case M_NOTES: g_notes_on = !g_notes_on; break; case M_SOUND: g_sound_on = !g_sound_on; break; case M_MUSIC: g_music_on = !g_music_on; break; case M_SIZE: g_size = (g_size + d + g_nsizes) % g_nsizes; break; case M_FPS: g_show_fps = !g_show_fps; break; }
        sfx(660, 660, 40, WAVE_SQUARE, 0.08f); n = menu_rows(r); for (int i = 0; i < n; i++) if (r[i] == row) s_sel = i;
    } else if (v.back) { bool title = s_menu == 1; menu_shut(); if (title) { if (!stage_ready()) s_run = false; to_title(); } return; }
    else if (v.ok) {
        bool title = s_menu == 1; sfx(880, 1320, 160, WAVE_TRI, 0.16f); menu_shut(); switch (row) {
        case M_CONT: if (title) { if (!stage_ready()) s_run = false; else if (load_race()) render_reset(); else { start(); note("SAVE DAMAGED"); } } return; case M_NEW: if (!stage_ready()) s_run = false; else start(); return;
        case M_SAVE: note(save_race() ? "RACE SAVED" : "COULD NOT SAVE"); return; case M_SAVEX: if (save_race()) s_run = false; else note("COULD NOT SAVE"); return; case M_AGAIN: start(); return; case M_QUIT: to_title(); return; case M_EXIT: s_run = false; return; }
    }
    static const char *const onoff[2] = { "OFF", "ON" }, *const cams[3] = { "CHASE", "FAR", "BONNET" }; const char *rows[16], *vals[16]; char rot[20], ct[32]; snprintf(rot, sizeof rot, "%d DEG", g_wheel_rot); snprintf(ct, sizeof ct, "CONTINUE  LAP %d", g_save_lap + 1);
    for (int i = 0; i < n; i++) { int k = r[i]; rows[i] = k == M_CONT ? (s_menu == 2 ? "RESUME" : ct) : k_row[k]; vals[i] = k == M_STAGE ? k_stage[s_stage].name : k == M_TIME ? (g_evening ? "EVENING" : "DAY") : k == M_CTRL ? ctrl_name[g_ctrl] : k == M_SWAP ? onoff[g_swap_trig] : k == M_ROT ? rot : k == M_CAM ? cams[g_cam] : k == M_GHOST ? onoff[g_ghost_on] : k == M_NOTES ? onoff[g_notes_on] : k == M_SOUND ? onoff[g_sound_on] : k == M_MUSIC ? onoff[g_music_on] : k == M_SIZE ? k_size[g_size].name : k == M_FPS ? onoff[g_show_fps] : NULL; }
    ui_menu(s_menu == 1 ? "DUSTLINE" : "PAUSED", rows, vals, n, s_sel, s_mt);
}

int main(int argc, char **argv)
{
    settings_io(false); int secs = 0, skip = 0, at = -1, laps = 0; bool nosound = false, now = false, still = false, parts = false, menu1 = false, menu2 = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i]; int n = i + 1 < argc ? atoi(argv[i + 1]) : 0;
        if (!strcmp(a, "auto")) g_auto = now = true; else if (!strcmp(a, "race")) now = true; else if (!strcmp(a, "rec")) g_auto_rec = true; else if (!strcmp(a, "fps")) g_show_fps = true; else if (!strcmp(a, "evening")) g_evening = true; else if (!strcmp(a, "day")) g_evening = false; else if (!strcmp(a, "nosound")) nosound = true; else if (!strcmp(a, "still")) still = true; else if (!strcmp(a, "icon")) g_icon = still = true; else if (!strcmp(a, "menu")) menu1 = true; else if (!strcmp(a, "pausemenu")) menu2 = now = true; else if (!strcmp(a, "nocull")) g_cull = false; else if (!strcmp(a, "parts")) { parts = still = true; g_swap = 0; }
        else if (i + 1 < argc) { i++; if (!strcmp(a, "secs")) secs = n; else if (!strcmp(a, "skip")) skip = n; else if (!strcmp(a, "at")) at = n; else if (!strcmp(a, "angle")) g_angle = (float)n; else if (!strcmp(a, "cam")) g_cam = abs(n) % 3; else if (!strcmp(a, "samples")) g_samples = n; else if (!strcmp(a, "aniso")) g_aniso = n; else if (!strcmp(a, "size")) { for (int k = 0; k < NSIZES; k++) if (k_size[k].h == n) g_try = k; } else if (!strcmp(a, "laps")) laps = (int)clampf((float)n, 1, 9); else if (!strcmp(a, "stage")) g_stage = abs(n) % NSTAGES; else i--; }
    }
    srand((unsigned)papp_time_us()); papp_joystick_t joy; if (g_ctrl < 0) g_ctrl = papp_input_joystick(0, &joy) && (joy.flags & PAPP_JOY_FORCE) ? CTRL_WHEEL : CTRL_PAD; if (g_ctrl == CTRL_WHEEL) wheel_set_mode(true);
    g_st = &k_stage[g_stage]; int64_t t0 = papp_time_us(); if (!gl_open()) { papp_log("dustline_hd: no OpenGL ES 2.0 here\n"); return 1; } loading("", 0); build_track(); models_make(); int64_t t1 = papp_time_us(); tex_fixed(); papp_log("dustline_hd: models %d ms, pictures %d ms\n", (int)((t1 - t0) / 1000), (int)((papp_time_us() - t1) / 1000)); if (!build()) { papp_log("dustline_hd: out of memory\n"); gl_close(); return 1; }
    if (!nosound) audio_start(); stage_files(); to_title(); if (now) start(); if (laps) g_laps = laps; if (g_icon || at >= 0) { g_state = ST_RACE; g_car.idx = at >= 0 ? at % g_ns : 100; car_place(&g_car, g_car.idx, 0); g_cam_h = g_car.h; if (g_icon) { g_car.steer = 0.3f; g_car.roll = -3; } render_reset(); }
    if (skip) for (int i = 0; i < skip * 60; i++) { actions_t a = { 0 }; update(&a, 1 / 60.f); render_step(1 / 60.f); } if (menu1) menu_open(1); if (menu2) menu_open(2);
    int64_t t_start = papp_time_us(), last = t_start, st = t_start; int fr = 0, slow = 0, worst = 0; double sum = 0, wait = 0; actions_t act = { 0 };
    while (s_run && !papp_exit_requested()) {
        gl_size(); int64_t t = papp_time_us(); float dt = fminf((float)(t - last) * 1e-6f, 0.05f); last = t; if (secs > 0 && t - t_start > (int64_t)secs * 1000000) break; bool paused = s_menu == 2; if (g_msg_t > 0) g_msg_t -= dt;
        if (!s_menu) {
            act = read_input(dt); if (g_state == ST_TITLE) { if ((act.start || act.pause) && g_state_t > 0.2f) { sfx(660, 1320, 200, WAVE_TRI, 0.18f); menu_open(1); } } else if (act.pause) { menu_open(2); sfx(520, 390, 120, WAVE_TRI, 0.12f); } else if (g_state == ST_FINISH && ((act.start && g_state_t > 2) || (g_auto && g_state_t > 6))) { if (g_auto) start(); else to_title(); continue; }
        } else { act = (actions_t){ 0 }; }
        paused = s_menu == 2; audio_scene(paused ? 2 : g_state == ST_TITLE ? 0 : 1); static float tt; tt += dt;
        if (!paused && !still) { update(&act, dt); if (g_ctrl == CTRL_WHEEL) wheel_ffb(dt); else pad_rumble(dt); render_step(dt); } else if (still) render_step(g_icon && fr < 40 ? 1 / 60.f : 0);
        if (parts) render_scene(tt); render_scene(tt); ui_begin(); if (!g_icon) { if (g_state == ST_TITLE) { if (!s_menu) ui_title(tt); } else if (s_menu != 2) { if (g_state == ST_FINISH && g_state_t > 1) ui_finish(); else ui_hud(&act, s_fps_now, s_ms); } } if (s_menu) menu(dt); ui_end();
        if (s_built != g_stage) last = papp_time_us();
        int us = (int)(papp_time_us() - t); sum += us; if (us > worst) worst = us; s_ms = us / 1000; int64_t w0 = papp_time_us(); if (!gl_show()) break; wait += (double)(papp_time_us() - w0);
        fr++; int64_t e = papp_time_us(); if (e - t > 20000) { slow++; if (!parts && !g_icon && fr > 1) g_far = fmaxf(0.5f, g_far - 0.03f); } else g_far = fminf(1, g_far + 0.0012f); if (e - st > (parts ? 1200000 : 2000000)) { s_fps_now = (float)fr * 1e6f / (float)(e - st); papp_log("dustline_hd: %.1f pictures/s, %d late, processor %.1f ms (at most %.1f), %d triangles, %d calls; far %.2f, at %d, %s\n", (double)s_fps_now, slow, sum / fr / 1000, worst / 1000.0, g_tris, g_calls, (double)g_far, g_car.idx, surf_name[g_car.surf]); { char l[160]; int n = 0; for (int i = 0; i < PR_COUNT; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %d", g_by[i]); if (parts || g_show_fps) papp_log("dustline_hd: triangles by shader:%s\n", l); }
            if (parts) { static const int m[] = { 0, 0, 0, 0, 0x1000, 0x2000, 3, 0xC, 1 << PR_CARD, 1 << PR_MODEL, 1 << PR_TEX, 1 << PR_GLOW, 1 << PR_SKY, 0 }; static int k; papp_log("dustline_hd: part %x left out: %.2f ms a picture, processor %.1f, present %.1f\n", g_off, (double)(e - st) / 1000 / fr, sum / fr / 1000, wait / fr / 1000); if (++k >= (int)(sizeof m / sizeof *m)) s_run = false; else g_off = m[k]; } wait = 0; st = e; fr = slow = worst = 0; sum = 0; }
    }
    motors_off(); if (g_ctrl == CTRL_WHEEL) wheel_set_mode(false); settings_io(!now && at < 0 && !g_icon && !g_try); audio_stop(); world_free(); free_props(); models_free(); tex_free(); gl_close(); return 0;
}
