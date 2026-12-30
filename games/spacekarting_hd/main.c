/*
 * Space Karting HD: flying kart races through a canyon, drawn by the GPU at 640 x 480 or more. A fork of Space Karting (see sk.h).
 *
 * Controls, as in the original: the stick (or D-pad) steers and climbs; A or R2 = gas, L2 = air brake; B, X or Y = use the bonus
 * picked, with L2 backwards; L1 / R1 = pick a bonus; START = pause.
 *
 * Settings and records: /sd/data/spacekarting_hd.
 *
 * Arguments: size N = N lines (480, 600, 768, 960), also more than the board offers; auto = the computer flies your kart too (no records); race = straight into a race; fps; nosound; log; secs N;
 *            track N, laps N, rivals N, level N, driver N; for pictures: skip N = N seconds of the race are over at the start,
 *            still = and time stands; host N = offers a race and starts it with N players; join = joins the first one found; show N = the choice of driver N; title
 */
#include "hd.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

PAPP_MANIFEST(.id = "giltal.spacekarting_hd", .name = "Space Karting HD", .version = PAPP_APP_VERSION, .main_stack = 262144);

#define DATA "/sd/data/spacekarting_hd"
static int s_track, s_driver, s_rivals = 3, s_laps = 3, s_level = 1; static bool s_invert, s_fps, s_auto, s_log;
static float s_best_lap[8], s_best_race[8];
static const struct { const char *key; int *v; int lo, hi; } k_set[] = { { "track", &s_track, 0, 1 }, { "driver", &s_driver, 0, 3 }, { "rivals", &s_rivals, 0, 3 }, { "laps", &s_laps, 1, 5 }, { "level", &s_level, 0, 2 } };
static void settings_io(bool save)
{
    if (save) { mkdir("/sd/data", 0777); mkdir(DATA, 0777); }
    FILE *f = fopen(DATA "/settings.txt", save ? "w" : "r"); if (!f) return;
    if (save) { for (int i = 0; i < 5; i++) fprintf(f, "%s=%d\n", k_set[i].key, *k_set[i].v); fprintf(f, "invert=%d\nsound=%d\nmusic=%d\nfps=%d\nlines=%d\n", s_invert, g_sound_on, g_music_on, s_fps, g_size < 0 ? 0 : k_size[g_size].h); }
    else { char l[64], k[24]; int v; while (fgets(l, sizeof l, f)) if (sscanf(l, "%23[a-z]=%d", k, &v) == 2) { for (int i = 0; i < 5; i++) if (!strcmp(k, k_set[i].key) && v >= k_set[i].lo && v <= k_set[i].hi) *k_set[i].v = v; if (!strcmp(k, "invert")) s_invert = v; else if (!strcmp(k, "sound")) g_sound_on = v; else if (!strcmp(k, "music")) g_music_on = v; else if (!strcmp(k, "fps")) s_fps = v; else if (!strcmp(k, "lines")) g_size = gl_size_of(v); } }
    fclose(f);
}
static void records_io(bool save)
{
    if (save) { mkdir("/sd/data", 0777); mkdir(DATA, 0777); }
    FILE *f = fopen(DATA "/records.txt", save ? "w" : "r"); if (!f) return;
    if (save) { fprintf(f, "SPACEKARTING 1\n"); for (int t = 0; t < k_ntracks; t++) fprintf(f, "track %d lap %d race %d\n", t, (int)(s_best_lap[t] * 100 + 0.5f), (int)(s_best_race[t] * 100 + 0.5f)); }
    else { char l[80]; int t, a, b; while (fgets(l, sizeof l, f)) if (sscanf(l, "track %d lap %d race %d", &t, &a, &b) == 3 && t >= 0 && t < k_ntracks && a >= 0 && b >= 0) { s_best_lap[t] = (float)a / 100; s_best_race[t] = (float)b / 100; } }
    fclose(f);
}

/* ── states ── */
enum { ST_TITLE, ST_MENU, ST_RACE, ST_PAUSE, ST_LOBBY };
static int s_state, s_human = -1, s_view, s_sel; static float s_t, s_st, s_done, s_vt, s_show_t; static bool s_lap_rec, s_race_rec; static hud_t s_hud; static int s_built = -1;
static void note(const char *s, uint32_t c, float secs) { snprintf(s_hud.msg, sizeof s_hud.msg, "%s", s); s_hud.msg_col = c; s_hud.msg_t = s_hud.msg_t0 = secs; }
static void go(int st) { s_state = st; s_st = 0; s_sel = 0; }
static bool build(int t)
{
    if (t == s_built) return true;
    int64_t a = papp_time_us(); world_free(); trk_set(t); render_look(); if (!world_build()) return false; int64_t b = papp_time_us(); tex_track(); ai_build_line(); s_built = t; papp_log("spacekarting: %s: ground %d ms, sky %d ms\n", g_trk->name, (int)((b - a) / 1000), (int)((papp_time_us() - b) / 1000)); return true;
}
static void demo(void) { sim_reset(s_built, 4, 99, -1, -1, (uint32_t)papp_time_us() | 1u); s_human = -1; for (int i = 0; i < g_w.nk; i++) g_w.k[i].ai_lvl = 2; ai_reset(); s_view = 0; s_vt = 0; render_cam_reset(0); go(ST_TITLE); }
static void race(void)
{
    build(s_track); uint32_t seed = (uint32_t)papp_time_us() | 1u; papp_random(&seed, sizeof seed); int nk = 1 + s_rivals; s_human = nk - 1; sim_reset(s_track, nk, s_laps, s_human, s_driver, seed | 1u);
    for (int i = 0; i < nk; i++) g_w.k[i].ai_lvl = i == s_human ? 2 : s_level; ai_reset(); s_view = s_human; render_cam_reset(s_view); s_done = 0; s_lap_rec = s_race_rec = false; s_hud.msg_t = 0; go(ST_RACE); papp_log("spacekarting: race on %s, %d laps, %d karts, level %d, seed %08lx\n", g_trk->name, s_laps, nk, s_level, (unsigned long)seed);
}

/* ── input ── */
typedef struct { kart_input_t k; bool pause, ok, back; int dx, dy; } in_t; static uint32_t s_prev;
static float curve(int raw) { float v = clampf((float)raw / 30000.f, -1, 1), m = fabsf(v), u; if (m <= 0.12f) return 0; u = (m - 0.12f) / 0.88f; u *= 0.35f + 0.65f * u; return v < 0 ? -u : u; }
static in_t input(float dt)
{
    in_t a = { 0 }; papp_gamepad_t p = { 0 }; uint32_t h = papp_input_gamepad(0, &p) ? p.buttons : 0, pr = h & ~s_prev; s_prev = h; float sx = (float)!!(h & PAPP_BTN_RIGHT) - (float)!!(h & PAPP_BTN_LEFT), sy = (float)!!(h & PAPP_BTN_UP) - (float)!!(h & PAPP_BTN_DOWN);
    if (sx == 0) sx = curve(p.lx); if (sy == 0) sy = -curve(p.ly);
    static int last; static float rep; int d = sy > 0.6f ? -1 : sy < -0.6f ? 1 : sx > 0.6f ? 2 : sx < -0.6f ? -2 : 0; rep -= dt; if (d && (d != last || rep <= 0)) { if (d == 2 || d == -2) a.dx = d / 2; else a.dy = d; rep = d != last ? 0.40f : 0.12f; } last = d;
    float gas = h & (PAPP_BTN_A | PAPP_BTN_R2) ? 1 : p.rt > 3000 ? (float)p.rt / 65535.f : 0; bool brake = (h & PAPP_BTN_L2) || p.lt > 20000; if (s_invert) sy = -sy;
    a.k.steer = (int8_t)(clampf(sx, -1, 1) * 127); a.k.climb = (int8_t)(clampf(sy, -1, 1) * 127); a.k.thr = (uint8_t)(clampf(gas, 0, 1) * 255);
    a.k.btn = (uint8_t)((pr & (PAPP_BTN_B | PAPP_BTN_X | PAPP_BTN_Y) ? KI_USE : 0) | (brake ? KI_BACK | KI_BRAKE : 0) | (pr & PAPP_BTN_R1 ? KI_NEXT : 0) | (pr & PAPP_BTN_L1 ? KI_PREV : 0) | (gas >= 0.99f ? KI_GAS : 0)); a.ok = pr & PAPP_BTN_A; a.back = pr & PAPP_BTN_B; a.pause = pr & (PAPP_BTN_START | PAPP_BTN_SELECT); return a;
}

/* ── what happened: sounds, messages, the pad's motors, sparks ── */
static void rumble(int s, int w, int ms) { if (s_human >= 0 && s_state == ST_RACE) papp_input_rumble(0, (uint16_t)s, (uint16_t)w, (uint32_t)ms); }
static void events(void)
{
    char b[40]; bool rc = s_state == ST_RACE; for (int n = 0; n < g_w.nev; n++) {
        const event_t *e = &g_w.ev[n]; const kart_t *q = &g_w.k[e->kart], *v = &g_w.k[s_view]; bool me = e->kart == s_view, near = hypotf(wrapx(q->x - v->x), q->z - v->z) < 120; if (s_log && e->type != EV_WALL && e->type != EV_PASS && e->type != EV_BUMP) papp_log("spacekarting: t %.2f event %d kart %d (%s) a %d b %d\n", (double)g_w.race_t, e->type, e->kart, k_drivers[q->kind].name, e->a, e->b); if (near) render_event(e, s_view);
        switch (e->type) {
        case EV_BEEP: if (rc) { sfx(440, 440, 220, WAVE_SQUARE, 0.20f); sfx(220, 220, 220, WAVE_TRI, 0.2f); } break;
        case EV_GO: if (rc) { sfx(880, 880, 600, WAVE_SQUARE, 0.22f); sfx(440, 440, 600, WAVE_TRI, 0.2f); sfx(200, 1200, 900, WAVE_NOISE, 0.2f); } break;
        case EV_PICK: if (me) { sfx(660, 1320, 160, WAVE_TRI, 0.2f); sfx_at(990, 1760, 200, WAVE_TRI, 0.16f, 90); sfx_at(1320, 2640, 260, WAVE_TRI, 0.10f, 170); if (rc) note(k_items[e->a].name, item_rgb(e->a), 1.2f); } break;
        case EV_USE: if (near) switch (e->a) { case IT_SEEKER: sfx(300, 1400, 380, WAVE_TRI, 0.2f); sfx(300, 2600, 500, WAVE_NOISE, 0.24f); break; case IT_FLARES: for (int k = 0; k < 3; k++) { sfx_at(1200, 260, 160, WAVE_SQUARE, 0.12f, k * 60); sfx_at(3000, 400, 200, WAVE_NOISE, 0.15f, k * 60); } break; case IT_MINE: case IT_WELL: sfx(200, 60, 420, WAVE_TRI, 0.26f); break; case IT_SHIELD: sfx(300, 900, 500, WAVE_TRI, 0.18f); sfx(603, 1806, 500, WAVE_TRI, 0.08f); break; case IT_BOOST: sfx(200, 1500, 900, WAVE_NOISE, 0.35f); sfx(80, 240, 700, WAVE_BOOM, 0.25f); break; case IT_MAGNET: sfx(110, 220, 700, WAVE_SQUARE, 0.12f); break; case IT_PHASE: sfx(1600, 300, 800, WAVE_TRI, 0.14f); break; } break;
        case EV_HIT: if (me) { sfx(260, 40, 900, WAVE_BOOM, 0.7f); sfx(2500, 200, 500, WAVE_NOISE, 0.25f); rumble(50000, 30000, 350); if (rc) note(e->b == 255 ? "ZAPPED" : "HIT!", 0xFF4030, 1.2f); } else if (e->a == s_view && rc) { snprintf(b, sizeof b, "HIT %s", k_drivers[q->kind].name); note(b, 0x60FF80, 1.2f); sfx(500, 1000, 200, WAVE_SQUARE, 0.14f); } else if (near) sfx(180, 50, 500, WAVE_BOOM, 0.35f); break;
        case EV_BLOCK: if (me) { if (rc) note("BLOCKED", 0x80C0FF, 1); sfx(1400, 500, 400, WAVE_TRI, 0.22f); } break;
        case EV_STALL: if (me) { if (rc) note("EMP", 0xFFA020, 1); sfx(900, 40, 1000, WAVE_SQUARE, 0.2f); rumble(30000, 20000, 500); } break;
        case EV_RING: if (me) { float k = powf(2, (float)(v->rings > 1 ? v->rings - 1 : 0) / 6.f); sfx(520 * k, 1040 * k, 260, WAVE_TRI, 0.2f); sfx(300, 2400, 420, WAVE_NOISE, 0.2f); rumble(0, 15000, 120); } break;
        case EV_WALL: if (me) { sfx(700, 300, 160, WAVE_NOISE, 0.22f); rumble(20000, 0, 120); } break;
        case EV_BUMP: if (me || e->a == s_view) { sfx(150, 60, 260, WAVE_BOOM, 0.45f); rumble(30000, 10000, 150); } break;
        case EV_LASER: if (near) sfx(2400, 300, 320, WAVE_SQUARE, me ? 0.2f : 0.07f); break;
        case EV_DOOR: if (me) { sfx(110, 35, 700, WAVE_BOOM, 0.6f); rumble(60000, 30000, 300); if (rc) note("DOOR", 0xFFA020, 1); } break;
        case EV_WELL: if (me) sfx(90, 260, 700, WAVE_TRI, 0.18f); break;
        case EV_LAP: if (me && rc) { if (e->a == g_w.laps - 1) note("FINAL LAP", 0xFFE040, 2); else { snprintf(b, sizeof b, "LAP %d", e->a + 1); note(b, 0xFFFFFF, 1.5f); } sfx(660, 660, 180, WAVE_TRI, 0.2f); sfx_at(880, 880, 320, WAVE_TRI, 0.2f, 130); } break;
        case EV_FINISH: if (me && rc) { snprintf(b, sizeof b, "FINISHED %s", place_name(e->a)); note(b, e->a == 1 ? 0xFFD030 : 0xFFFFFF, 3); static const float mel[6] = { 523, 659, 784, 1047, 784, 1047 }; for (int k = 0; k < 6; k++) { sfx_at(mel[k], mel[k], 340, WAVE_TRI, 0.22f, k * 140); sfx_at(mel[k] * 0.5f, mel[k] * 0.5f, 340, WAVE_SQUARE, 0.08f, k * 140); } } break;
        case EV_PASS: if (me && rc && e->a < e->b) sfx(700, 1000, 140, WAVE_TRI, 0.12f); break;
        }
    } g_w.nev = 0;
}
static void records(void)
{
    if (s_human < 0 || s_auto) return;
    const kart_t *k = &g_w.k[s_human]; int t = g_w.track; bool save = false; if (k->best_lap > 0 && (s_best_lap[t] <= 0 || k->best_lap < s_best_lap[t])) { s_best_lap[t] = k->best_lap; s_lap_rec = save = true; }
    if (k->done && g_w.laps == 3 && !s_race_rec && (s_best_race[t] <= 0 || k->finish_t < s_best_race[t])) { s_best_race[t] = k->finish_t; s_race_rec = save = true; } if (save) records_io(true);
}
static void engine(void) { const kart_t *k = &g_w.k[s_view]; bool rc = s_state == ST_RACE, on = k->stall_t <= 0; float s = clampf(k->v / V_TOP, 0, 1.7f); if (s_state == ST_MENU) audio_engine(120, 0.05f, 0.02f); else if (s_state == ST_PAUSE) audio_engine(80, 0, 0); else audio_engine(on ? 120 + 330 * s + (k->boost_t > 0 ? 150 : 0) : 60, (on ? 0.10f + 0.12f * s : 0.03f) * (rc ? 1 : 0.5f), (0.05f + 0.14f * s + (k->boost_t > 0 ? 0.16f : 0)) * (rc ? 1 : 0.5f)); audio_scene(trk_in_tunnel(k->x) && s_state != ST_MENU, rc); }

/* ── menus ── */
static int cyc(int v, int d, int lo, int hi) { v += d; return v < lo ? hi : v > hi ? lo : v; }
static bool s_mp, s_net_ok; static float s_acc; static void lobby_open(bool host), lobby_leave(void), host_start(void);        /* s_mp: this race is with other consoles */
static bool menu(const in_t *in, bool *run)
{
    enum { RACE, HOST, JOIN, TRACK, DRIVER, RIVALS, LAPS, LEVEL, PITCH, SOUND, MUSIC, SIZE, EXIT, N }; static const char *const rows[N] = { "RACE", "HOST A RACE", "JOIN A RACE", "TRACK", "DRIVER", "RIVALS", "LAPS", "LEVEL", "PITCH", "SOUND", "MUSIC", "RESOLUTION", "EXIT" }, *const lev[3] = { "EASY", "NORMAL", "HARD" }, *const onoff[2] = { "OFF", "ON" }; char rv[4], lp[4]; int off = s_net_ok ? 0 : JOIN; if (!s_net_ok && s_sel <= JOIN) s_sel = s_sel == RACE ? RACE : TRACK;       /* without ESP-NOW those two are not there */
    if (in->dy) { do s_sel = cyc(s_sel, in->dy, 0, N - 1); while ((off && (s_sel == HOST || s_sel == JOIN)) || (g_nsizes < 2 && s_sel == SIZE)); sfx(520, 520, 45, WAVE_SQUARE, 0.08f); }
    int d = in->dx ? in->dx : in->ok ? 1 : 0; if (d && s_sel >= TRACK && s_sel != EXIT) { switch (s_sel) { case TRACK: s_track = cyc(s_track, d, 0, k_ntracks - 1); break; case DRIVER: s_driver = cyc(s_driver, d, 0, 3); s_show_t = 0; break; case RIVALS: s_rivals = cyc(s_rivals, d, 0, 3); break; case LAPS: s_laps = cyc(s_laps, d, 1, 5); break; case LEVEL: s_level = cyc(s_level, d, 0, 2); break; case PITCH: s_invert = !s_invert; break; case SOUND: g_sound_on = !g_sound_on; break; case MUSIC: g_music_on = !g_music_on; break; case SIZE: g_size = cyc(g_size, d, 0, g_nsizes - 1); break; } sfx(660, 660, 50, WAVE_SQUARE, 0.08f); settings_io(true); }
    else if (in->ok || in->pause) { sfx(880, 1320, 160, WAVE_TRI, 0.16f); if (in->ok && s_sel == EXIT) *run = false; else if (in->ok && (s_sel == HOST || s_sel == JOIN)) { lobby_open(s_sel == HOST); return false; } else { race(); return false; } } else if (in->back) { build(s_track); demo(); return false; }
    snprintf(rv, sizeof rv, "%d", s_rivals); snprintf(lp, sizeof lp, "%d", s_laps); const char *vals[N] = { NULL, NULL, NULL, k_tracks[s_track].name, k_drivers[s_driver].name, rv, lp, lev[s_level], s_invert ? "INVERTED" : "NORMAL", onoff[g_sound_on], onoff[g_music_on], k_size[g_size].name, NULL }; const char *names[N]; int n = 0, at = 0; for (int i = 0; i < N; i++) { if ((off && (i == HOST || i == JOIN)) || (g_nsizes < 2 && i == SIZE)) continue; if (i == s_sel) at = n; names[n] = rows[i]; vals[n++] = vals[i]; }
    render_showroom(s_driver, s_show_t, true); ui_begin(); ui_menu("SPACE KARTING", names, vals, n, at, s_st); if (s_hud.msg_t > 0) ui_text(616, 340, 22, s_hud.msg, s_hud.msg_col, 1, 1, true);
    const driver_def_t *D = &k_drivers[s_driver]; ui_text(616, 40, 34, D->name, 0xFFFFFF, 1, 1, true); ui_text(616, 78, 20, D->kart, D->body, 1, 1, true); static const char *const st[3] = { "SPEED", "POWER", "TURNING" }; const float val[3] = { (D->top - 0.90f) / 0.16f, (D->accel - 0.88f) / 0.2f, (D->turn - 0.90f) / 0.18f };
    for (int i = 0; i < 3; i++) { float y = 392 + 22 * (float)i; ui_text(470, y - 5, 16, st[i], 0xC0CCDC, 1, 1, true); for (int k = 0; k < 10; k++) { bool on = (float)k < val[i] * 10; ui_skew(482 + 13.4f * (float)k, y, 10, 11, 3, on ? D->body : 0x283040, on ? 1 : 0.8f); } } ui_end(); return true;
}
static void pause_menu(const in_t *in, bool *run)
{
    enum { RESUME, RESTART, PITCH, SOUND, MUSIC, FPS, SIZE, QUIT, EXIT, N }; static const char *const rows[N] = { "RESUME", "RESTART RACE", "PITCH", "SOUND", "MUSIC", "SHOW FPS", "RESOLUTION", "QUIT RACE", "EXIT GAME" }, *const onoff[2] = { "OFF", "ON" }; bool one = g_nsizes < 2; if (in->dy) { do s_sel = cyc(s_sel, in->dy, 0, N - 1); while (one && s_sel == SIZE); sfx(520, 520, 45, WAVE_SQUARE, 0.08f); } bool ch = in->dx || in->ok; int s = s_sel;
    if (ch && s >= PITCH && s <= SIZE) { bool *const v[] = { &s_invert, &g_sound_on, &g_music_on, &s_fps }; if (s == SIZE) g_size = cyc(g_size, in->dx ? in->dx : 1, 0, g_nsizes - 1); else *v[s - PITCH] = !*v[s - PITCH]; s_hud.show_fps = s_fps; settings_io(true); }
    bool guest = s_mp && net_role() != NR_RACE_HOST; const char *const vals[N] = { NULL, guest ? "HOST ONLY" : NULL, s_invert ? "INVERTED" : "NORMAL", onoff[g_sound_on], onoff[g_music_on], onoff[s_fps], k_size[g_size].name, NULL, NULL }; const char *r[N], *v[N]; int n = 0, on = 0; for (int i = 0; i < N; i++) { if (one && i == SIZE) continue; if (i == s) on = n; r[n] = rows[i]; v[n++] = vals[i]; } ui_begin(); ui_menu(s_mp ? "RACE GOES ON" : "PAUSED", r, v, n, on, s_st); ui_end();
    if (in->back || in->pause || (in->ok && s == RESUME)) { s_state = ST_RACE; s_st = 9; } else if (in->ok && s == RESTART) { if (!s_mp) race(); else if (!guest) { net_back_to_lobby(); host_start(); } } else if (in->ok && s == QUIT) { if (s_mp) lobby_leave(); else demo(); } else if (in->ok && s == EXIT) *run = false;
}
/* ── racing other consoles: net.h ── */
static bool s_join; static int s_need, s_pick;                /* s_need: `host N` */
static void loading(const char *s, float k);
static void lobby(void) { s_mp = false; demo(); go(ST_LOBBY); s_pick = 0; }
static void lobby_open(bool host)
{
    if (!net_open()) { note("NO ESP-NOW HERE", 0xFF4030, 3); return; }
    if (host) { if (s_built != s_track) { loading("CARVING THE CANYON", 0.5f); build(s_track); } net_host_begin(s_track, s_laps, s_level, s_rivals, s_driver); } else net_search_begin(s_driver);
    lobby();
}
static void lobby_leave(void) { net_close(); s_mp = false; demo(); }
static void race_mp(const net_start_t *st)
{
    int t = st->track % k_ntracks; unsigned humans = 0; if (t != s_built) { loading("CARVING THE CANYON", 0.5f); build(t); } for (int i = 0; i < st->nk; i++) if (st->owner[i]) humans |= 1u << i;
    sim_reset_slots(t, st->nk, st->laps, st->kind, humans, st->seed); s_human = net_my_slot(); for (int i = 0; i < g_w.nk; i++) g_w.k[i].ai_lvl = humans >> i & 1 ? 2 : st->level % 3; ai_reset(); s_mp = true; s_view = s_human; render_cam_reset(s_view); s_done = s_acc = 0; s_lap_rec = s_race_rec = false; s_hud.msg_t = 0; go(ST_RACE);
    papp_log("spacekarting: race %d with others on %s, %d laps, %d karts, slot %d (%s)\n", st->race_no, g_trk->name, st->laps, st->nk, s_human, net_role() == NR_RACE_HOST ? "host" : "client");
}
static void host_start(void) { net_start_t st; net_host_start(&st); race_mp(&st); }
/* every picture, while ESP-NOW is on */
static void net_frame(const in_t *in)
{
    net_start_t st; net_poll(); if (net_start_received(&st)) race_mp(&st);
    int role = net_role();
    if (s_state == ST_LOBBY) {
        if (in->back) { if (role == NR_JOINED) { net_leave_host(); net_search_begin(s_driver); s_pick = 0; s_st = 0; } else lobby_leave(); return; }
        if (role == NR_HOST) {
            net_player_t pl[4]; int n = net_host_players(pl); if (in->dx) { s_rivals = (s_rivals + in->dx + 4) % 4; settings_io(true); sfx(660, 660, 50, WAVE_SQUARE, 0.08f); net_host_begin(s_track, s_laps, s_level, s_rivals, s_driver); }
            if (in->ok || (s_need && n >= s_need && s_st > 2)) { sfx(880, 1320, 160, WAVE_TRI, 0.16f); host_start(); }
        } else if (role == NR_SEARCH) {
            net_lobby_t l[NET_MAX_HOSTS]; int n = net_found(l, NET_MAX_HOSTS); if (in->dy) { s_pick = (int)clampf((float)(s_pick + in->dy), 0, (float)(n ? n - 1 : 0)); sfx(520, 520, 45, WAVE_SQUARE, 0.08f); }
            if (n && (in->ok || (s_join && s_st > 1))) { sfx(660, 1320, 200, WAVE_TRI, 0.18f); net_join(l[s_pick < n ? s_pick : 0].host); }
        } else if (role == NR_JOINED) { const net_lobby_t *l = net_joined(); if (l && l->track < k_ntracks && l->track != s_built) { loading("CARVING THE CANYON", 0.5f); build(l->track); demo(); go(ST_LOBBY); s_st = 1; } }      /* before the race, not at its start */
    } else if (s_mp) {
        if (role == NR_JOINED || role == NR_SEARCH) { bool left = role == NR_SEARCH; lobby(); if (left) note("THE HOST HAS LEFT", 0xFFA020, 3); }
        else if (role == NR_RACE_CLIENT && !net_client_sync()) { net_leave_host(); net_search_begin(s_driver); lobby(); note("THE HOST IS GONE", 0xFFA020, 3); papp_log("spacekarting: the host is gone\n"); }
    }
}
static void loading(const char *s, float k) { glClearColor(0.02f, 0.03f, 0.06f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); if (g_tex[T_FX]) { ui_begin(); ui_text(320, 210, 24, s, 0xD0E8FF, 1, 0, true); ui_skew(170, 250, 300, 8, 3, 0x203040, 1); ui_skew(170, 250, 300 * k, 8, 3, 0x30D0FF, 1); ui_end(); } gl_show(); }

static double s_wait; static bool s_told;
int main(int argc, char **argv)
{
    settings_io(false); records_io(false); int secs = 0, skip = 0, show = -1; bool nosound = false, now = false, still = false, title = false, parts = false, pm = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i]; int n = i + 1 < argc ? atoi(argv[i + 1]) : 0;
        if (!strcmp(a, "auto")) s_auto = now = true; else if (!strcmp(a, "race")) now = true; else if (!strcmp(a, "join")) s_join = true; else if (!strcmp(a, "host")) { s_need = (int)clampf((float)n, 1, 4); i++; } else if (!strcmp(a, "fps")) s_fps = true; else if (!strcmp(a, "log")) s_log = true; else if (!strcmp(a, "nosound")) nosound = true; else if (!strcmp(a, "still")) still = true; else if (!strcmp(a, "title")) title = true; else if (!strcmp(a, "nocull")) g_cull = false; else if (!strcmp(a, "parts")) { parts = still = true; g_swap = 0; } else if (!strcmp(a, "samples")) { g_samples = n; i++; } else if (!strcmp(a, "size")) { g_try = gl_size_of(n) > 0 ? gl_size_of(n) : 0; if (n == 480) g_size = 0; i++; } else if (!strcmp(a, "pausemenu")) pm = now = true; else if (!strcmp(a, "menu")) show = 0; else if (!strcmp(a, "aniso")) { g_aniso = (float)n; i++; } else if (!strcmp(a, "near")) { g_near = n; i++; } else if (!strcmp(a, "fine")) { g_fine = n; i++; } else if (!strcmp(a, "secs")) { secs = n; i++; } else if (!strcmp(a, "skip")) { skip = n; i++; } else if (!strcmp(a, "show")) { show = n & 3; i++; } else if (!strcmp(a, "track")) { s_track = abs(n) % k_ntracks; i++; } else if (!strcmp(a, "laps")) { s_laps = (int)clampf((float)n, 1, 9); i++; } else if (!strcmp(a, "rivals")) { s_rivals = (int)clampf((float)n, 0, 3); i++; } else if (!strcmp(a, "level")) { s_level = (int)clampf((float)n, 0, 2); i++; } else if (!strcmp(a, "driver")) { s_driver = n & 3; i++; }
    }
    s_hud.show_fps = s_fps; int64_t t0 = papp_time_us(); if (!gl_open()) { papp_log("spacekarting: no OpenGL ES 2.0 here\n"); return 1; }
    loading("", 0); models_make(); int64_t t1 = papp_time_us(); tex_fixed(); papp_log("spacekarting: models %d ms, pictures %d ms\n", (int)((t1 - t0) / 1000), (int)((papp_time_us() - t1) / 1000)); loading("CARVING THE CANYON", 0.4f); if (!build(s_track)) { gl_close(); return 1; } loading("READY", 1);
    if (!nosound) audio_start();
    s_net_ok = net_present(); papp_log("spacekarting: ESP-NOW %s\n", s_net_ok ? "there" : "not there"); demo(); if (s_need || s_join) lobby_open(s_need > 0); else if (now) race(); if (show >= 0) { s_driver = show; go(ST_MENU); s_sel = 2; } if (title) go(ST_TITLE); if (pm) go(ST_PAUSE);
    int64_t start = papp_time_us(), last = start, st = start; int fr = 0, slow = 0; double sum = 0; int worst = 0; bool run = true;
    if (skip) { for (int i = 0; i < skip * TICK_HZ; i++) { kart_input_t ki[MAX_KARTS]; for (int k = 0; k < g_w.nk; k++) ai_think(k, &ki[k]); sim_step(ki); if (i % 2 == 0) render_cam_follow(s_view, 2 * TICK_DT); if (i > (skip * TICK_HZ) - 60) events(); g_w.nev = 0; } last = papp_time_us(); }
    while (run && !papp_exit_requested()) {
        gl_size(); int64_t t = papp_time_us(); float dt = fminf((float)(t - last) * 1e-6f, 0.1f); last = t; if (secs > 0 && t - start > (int64_t)secs * 1000000) break;
        if (still) dt = 1 / 60.f;
        s_t += dt; s_st += dt; s_hud.t = s_t; if (s_state == ST_MENU) s_show_t += dt; if (s_state != ST_PAUSE && s_hud.msg_t > 0) s_hud.msg_t -= dt;
        in_t in = input(dt); if (s_st < 0.25f) in.ok = in.back = in.pause = false;
        if (s_state == ST_TITLE && (in.ok || in.pause)) { sfx(660, 1320, 200, WAVE_TRI, 0.18f); go(ST_MENU); s_show_t = 0; in = (in_t){ 0 }; }
        if (s_state == ST_RACE && in.pause) { go(ST_PAUSE); in = (in_t){ 0 }; }
        if (net_role() != NR_OFF) net_frame(&in);
        bool done = s_human >= 0 && g_w.k[s_human].done; if (s_state == ST_RACE && done) { if (s_mp && s_done == 0) s_told = false; s_done += dt; if (s_done > 2 && in.ok) { if (s_mp) { net_back_to_lobby(); lobby(); } else demo(); continue; } if (s_auto && s_done > 6) { if (!s_mp) race(); else if (net_role() == NR_RACE_HOST && g_w.state == RS_DONE) { net_back_to_lobby(); host_start(); } } }
        if (s_mp && g_w.state == RS_DONE && !s_told) { s_told = true; for (int i = 0; i < g_w.nk; i++) papp_log("spacekarting: result %d %s %.2f\n", g_w.k[i].place, k_drivers[g_w.k[i].kind].name, (double)g_w.k[i].finish_t); }
        if (s_state != ST_MENU && (s_state != ST_PAUSE || s_mp) && !still) {
            if (s_mp && net_role() == NR_RACE_CLIENT) { s_acc += net_clock_adjust(); if (net_waiting()) { s_acc = -dt; if (s_hud.msg_t < 0.2f) note("WAITING FOR THE HOST", 0xFFE040, 0.5f); } }
            s_acc += dt; int n = 0; while (s_acc >= TICK_DT && n < 14) {
                kart_input_t ki[MAX_KARTS]; if (s_mp) { kart_input_t mine = in.k; if (s_auto || s_state == ST_PAUSE) ai_think(s_human, &mine); else if (n) mine.btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV); net_step_inputs(ki, &mine); }      /* a race with others does not wait: the computer flies during the menu */
                else for (int i = 0; i < g_w.nk; i++) { if (i == s_human && !s_auto && !g_w.k[i].done) { ki[i] = in.k; if (n) ki[i].btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV); } else ai_think(i, &ki[i]); }
                sim_step(ki); s_acc -= TICK_DT; n++;
            }
            if (n >= 14) s_acc = s_mp ? fminf(s_acc, 0.3f) : 0;
            events(); records();
            if ((s_state == ST_TITLE || s_state == ST_LOBBY) && (s_vt += dt) > 9) { s_view = (s_view + 1) % g_w.nk; s_vt = 0; render_cam_reset(s_view); }
            render_cam_follow(s_view, dt);
        }
        engine();
        if (s_state == ST_MENU) { if (!menu(&in, &run)) continue; }
        else {
            if (parts) render_scene(s_view, 1, dt);                 /* twice: below 16.7 ms the display would hide the difference */
            render_scene(s_view, still ? 1 : clampf(s_acc / TICK_DT, 0, 1), s_state == ST_PAUSE && !s_mp ? 0 : dt);
            if (s_state == ST_PAUSE) { pause_menu(&in, &run); if (s_state != ST_PAUSE) { last = papp_time_us(); } }
            else { ui_begin(); if (s_state == ST_TITLE) { char a[80], b[16], c[16]; int k = s_built; fmt_time(b, sizeof b, s_best_lap[k]); fmt_time(c, sizeof c, s_best_race[k]); snprintf(a, sizeof a, "%s     BEST LAP  %s     BEST RACE  %s", g_trk->name, s_best_lap[k] > 0 ? b : "-", s_best_race[k] > 0 ? c : "-"); ui_title(s_st, a, "STICK steer and climb     A gas     L2 brake     B bonus     L1 R1 pick"); } else if (s_state == ST_LOBBY) ui_lobby(&s_pick, s_st, &s_hud); else { s_hud.view = s_view; hud_race(&s_hud); if (done && s_done > 1.2f) ui_results(s_human, s_lap_rec, s_race_rec, s_done - 1.2f); } ui_end(); }
        }
        if (net_role() != NR_OFF) net_after_frame();
        int us = (int)(papp_time_us() - t); sum += us; if (us > worst) worst = us; s_hud.ms_draw = us / 1000; int64_t w0 = papp_time_us(); bool shown = gl_show(); s_wait += (double)(papp_time_us() - w0); if (!shown) break;
        fr++; int64_t e = papp_time_us(); if (e - t > 20000) slow++; if (e - st > (parts ? 1500000 : 2000000)) { s_hud.fps = (float)fr * 1e6f / (float)(e - st); papp_log("spacekarting: %.1f pictures/s, %d late, processor %.1f ms (at most %.1f), %d triangles, %d calls\n", (double)s_hud.fps, slow, sum / fr / 1000, worst / 1000.0, g_tris, g_calls); static int told; if (s_mp && ++told % 3 == 0) net_log_stats(); if (s_log) { char l[120]; int n = 0; for (int i = 0; i < PR_COUNT; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %d", g_by[i]); papp_log("spacekarting: triangles by shader:%s\n", l); } if (parts) { static const int m[] = { 0, 0, 1 << PR_MODEL, 1 << PR_TUNNEL, 0xFFF, 0 }; static int at; papp_log("spacekarting: part %d left out: %.2f ms a picture, processor %.1f, present %.1f\n", g_off, (double)(e - st) / 1000 / fr, sum / fr / 1000, s_wait / fr / 1000); s_wait = 0; if (++at >= (int)(sizeof m / sizeof *m)) run = false; else g_off = m[at]; g_near = g_off & 0x800 ? 3 : g_off & 0x1000 ? 1 : g_off & 0x2000 ? -9 : g_near; g_fine = g_off & 0x100 ? -9 : g_fine; } st = e; fr = slow = worst = 0; sum = 0; }
    }
    net_close(); audio_stop(); world_free(); models_free(); tex_free(); gl_close(); return 0;
}
