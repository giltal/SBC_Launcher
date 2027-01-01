/* Dustline HD: texts, the display during a race, menus. Pixels of 640 x 480, y down. */
#include "dl.h"
#include "papp/fonts/font_types.h"
#include "papp/fonts/ui_fonts.h"
#include <stdio.h>

static fv_t s_v[1600 * 4]; static int s_n, s_now; static m4 s_vp;
typedef struct { float u, v, w, h; } gl_t; static gl_t s_g[2][95]; static const cf_font_t *const k_f[2] = { &F_MED, &F_LARGE };
#define AW 1024
#define AH 512

static int nib(const cf_font_t *f, const cf_glyph_t *g, int x, int y) { if (x < 0 || y < 0 || x >= g->w || y >= g->h) return 0; int st = (g->w + 1) / 2; uint8_t b = f->px[g->off + (uint32_t)(y * st + x / 2)]; return (x & 1 ? b & 15 : b >> 4) * 17; }
void ui_font_atlas(uint8_t *la, int w, int h)
{
    for (int i = 0; i < w * h; i++) la[2 * i] = 255;
    int x = 2, y = 2, row = 0;
    for (int f = 1; f >= 0; f--) for (int c = 0; c < 95; c++) {
        const cf_glyph_t *g = &k_f[f]->g[c]; if (x + g->w + 3 > w) { x = 2; y += row + 3; row = 0; } if (y + g->h + 2 > h) return;
        for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) la[2 * ((y + j) * w + x + i) + 1] = (uint8_t)nib(k_f[f], g, i, j);
        s_g[f][c] = (gl_t){ (float)x / (float)w, (float)y / (float)h, (float)g->w / (float)w, (float)g->h / (float)h }; x += g->w + 3; if (g->h > row) row = g->h;
    }
}
static float s_ox; void ui_side(int s) { s_ox = (float)s * ui_edge(); }
/* what touches an edge of the display goes to the edge of the picture: a narrow shade moves there, a wide one grows */
static void edges(float *x, float *w) { float e = ui_edge(); bool l = *x <= 0, r = *x + *w >= W; if (*w <= 130) { *x += r ? e : l ? -e : 0; return; } if (l) { *x -= e; *w += e; } if (r) *w += e; }
void ui_begin(void)
{
    g_hud = true; s_n = 0; s_now = -1; ui_side(0); s_vp = (m4){ { 2.f / (W * g_wide), 0, 0, 0, 0, -2.f / H, 0, 0, 0, 0, 1, 0, -1 / g_wide, 1, 0, 1 } }; glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); gl_use(PR_TEX); glUniformMatrix4fv(UN(PR_TEX, U_VP), 1, GL_FALSE, s_vp.m);
}
void ui_end(void) { if (s_n) { gl_bind(0, GL_TEXTURE_2D, g_tex[s_now]); gl_fx(s_v, s_n); g_hud = false; } s_n = 0; }
static fv_t *quad(int tex) { if (tex != s_now || s_n >= 1600) { ui_end(); s_now = tex; } return &s_v[4 * s_n++]; }
static void corner(fv_t *v, float x, float y, float u, float w, uint32_t c, float a, float add) { v->p[0] = x + s_ox; v->p[1] = y; v->p[2] = 0; v->t[0] = u; v->t[1] = w; a = clampf(a, 0, 1); for (int e = 0; e < 3; e++) v->c[e] = (uint8_t)((float)(c >> (16 - 8 * e) & 255) * a); v->c[3] = (uint8_t)(255 * a * (1 - add)); }
static void solid(const float p[4][2], uint32_t c0, float a0, uint32_t c1, float a1) { float uv[4]; fx_cell(FX_SOLID, uv); float u = (uv[0] + uv[2]) * 0.5f, w = (uv[1] + uv[3]) * 0.5f; fv_t *v = quad(T_FX); corner(v, p[0][0], p[0][1], u, w, c0, a0, 0); corner(v + 1, p[1][0], p[1][1], u, w, c1, a1, 0); corner(v + 2, p[2][0], p[2][1], u, w, c1, a1, 0); corner(v + 3, p[3][0], p[3][1], u, w, c0, a0, 0); }
void ui_rect(float x, float y, float w, float h, uint32_t c, float a) { if (w >= W) edges(&x, &w); const float p[4][2] = { { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } }; solid(p, c, a, c, a); }
void ui_grad(float x, float y, float w, float h, uint32_t c, float a0, float a1) { edges(&x, &w); const float p[4][2] = { { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } }; solid(p, c, a0, c, a1); }
void ui_skew(float x, float y, float w, float h, float d, uint32_t c, float a) { const float p[4][2] = { { x + d, y }, { x + w + d, y }, { x + w, y + h }, { x, y + h } }; solid(p, c, a, c, a); }
void ui_cell(float x, float y, float w, float h, int k, uint32_t c, float a, float add) { float uv[4]; fx_cell(k, uv); fv_t *v = quad(T_FX); corner(v, x, y, uv[0], uv[1], c, a, add); corner(v + 1, x + w, y, uv[2], uv[1], c, a, add); corner(v + 2, x + w, y + h, uv[2], uv[3], c, a, add); corner(v + 3, x, y + h, uv[0], uv[3], c, a, add); }
float ui_width(float size, const char *s) { int f = size > 26 || size <= 1; float k = size / (float)k_f[f]->height, w = 0; for (; *s; s++) { int c = (uint8_t)*s - 32; if (c >= 0 && c < 95) w += (float)k_f[f]->g[c].adv * k; } return w; }
float ui_text(float x, float y, float size, const char *s, uint32_t rgb, float a, int al, bool slant)
{
    int f = size > 26; float k = size / (float)k_f[f]->height, w = ui_width(size, s), sl = slant ? 0.20f : 0, sh = size > 26 ? 1.8f : 1.2f; if (al == 0) x -= w * 0.5f; else if (al > 0) x -= w;
    for (int pass = 0; pass < 2; pass++) { float X = x + (pass ? 0 : sh), Y = y + (pass ? 0 : sh); for (const char *p = s; *p; p++) { int c = (uint8_t)*p - 32; if (c < 0 || c >= 95) continue; const cf_glyph_t *g = &k_f[f]->g[c]; const gl_t *q = &s_g[f][c]; if (g->w) { float x0 = X + (float)g->x * k, y0 = Y + (float)g->y * k, x1 = x0 + (float)g->w * k, y1 = y0 + (float)g->h * k, base = Y + (float)k_f[f]->ascent * k, d0 = (base - y0) * sl, d1 = (base - y1) * sl; fv_t *v = quad(T_FONT); uint32_t col = pass ? rgb : 0x05070C; float al2 = pass ? a : a * 0.75f; corner(v, x0 + d0, y0, q->u, q->v, col, al2, 0); corner(v + 1, x1 + d0, y0, q->u + q->w, q->v, col, al2, 0); corner(v + 2, x1 + d1, y1, q->u + q->w, q->v + q->h, col, al2, 0); corner(v + 3, x0 + d1, y1, q->u, q->v + q->h, col, al2, 0); } X += (float)g->adv * k; } }
    return w;
}
/* a text's letters as a picture: cover at x, y; the text is 1 high */
float ui_letter(const char *t, float x, float y)
{
    if (y < 0 || y > 1 || x < -0.1f) return 0; const float h = (float)F_LARGE.height; x *= h; y *= h; float X = 0;
    for (; *t; t++) { const cf_glyph_t *g = &F_LARGE.g[*t - 32]; if (x > X - 1 && x < X + (float)g->adv + 1 && g->w) { float u = x - X - (float)g->x - 0.5f, v = y - (float)g->y - 0.5f; int iu = (int)floorf(u), iv = (int)floorf(v); float fu = u - (float)iu, fv = v - (float)iv, c = lerpf(lerpf((float)nib(&F_LARGE, g, iu, iv), (float)nib(&F_LARGE, g, iu + 1, iv), fu), lerpf((float)nib(&F_LARGE, g, iu, iv + 1), (float)nib(&F_LARGE, g, iu + 1, iv + 1), fu), fv) / 255.f; if (c > 0) return c; } X += (float)g->adv; if (X > x + 1) break; }
    return 0;
}
/* ── the logo, once: large letters, slanted, white going to amber, worn away by dust at the back ── */
static void logo_row(int y, void *ctx)
{
    uint8_t *px = (uint8_t *)ctx + y * 1024 * 4; static const char t[] = "DUSTLINE"; const float L = ui_width(1, t), hh = 920.f / L; for (int x = 0; x < 1024; x++) {
        float Y = ((float)y - 128) / hh * 0.92f + 0.5f, X = ((float)x - 52 - (128 - (float)y) * 0.24f) / hh, c = ui_letter(t, X, Y), rim = c, glow = 0; for (int i = 0; i < 16; i++) { float a = PI2 * (float)i / 16.f; rim = fmaxf(rim, ui_letter(t, X + 0.040f * cosf(a), Y + 0.040f * sinf(a))); glow += ui_letter(t, X + 0.10f * cosf(a), Y + 0.10f * sinf(a)) / 16.f; }
        c = stepf(0.42f, 0.58f, c); rim = stepf(0.42f, 0.58f, rim); float v = clampf((Y - 0.22f) / 0.56f, 0, 1), n = fbm2(X * 9, Y * 9 + 5, 256, 256, 5, 401), str = noise2(X * 3, Y * 46 + 9, 256, 256, 402), wear = stepf(0.12f, 0.34f, n + 0.35f * str - 0.10f + 0.24f * (v - 0.5f)); uint32_t f = v < 0.52f ? mix_rgb(0xFFFFFF, 0xFFE8B0, v * 1.9f) : mix_rgb(0xF08418, 0xFFC040, (v - 0.52f) * 2.1f); f = mix_rgb(f, 0x7A3A14, wear * 0.75f);
        uint32_t col = mix_rgb(0x2A1206, 0x1A0E08, rim); col = mix_rgb(col, f, c); float dust = clampf(stepf(0.0f, 0.5f, n + 0.25f * str + 0.12f) * stepf(0.45f, 0.75f, Y) * stepf(1.2f, 0.8f, Y) * stepf(-0.4f, 0.3f, X) * stepf(L + 0.35f, L - 0.2f, X), 0, 1) * 0.65f; col = mix_rgb(col, 0xD8A468, dust * (1 - 0.75f * c)); float a = clampf(fmaxf(fmaxf(rim, glow * 0.6f), dust * 0.8f), 0, 1); px[4 * x] = (uint8_t)(col >> 16); px[4 * x + 1] = (uint8_t)(col >> 8); px[4 * x + 2] = (uint8_t)col; px[4 * x + 3] = (uint8_t)(255 * a);
    }
}
void ui_logo(uint8_t *px, int w, int h) { (void)w; par_for(h, logo_row, px); }
void fmt_time(char *out, int n, float t) { if (t <= 0) { snprintf(out, (size_t)n, "-:--.--"); return; } int c = (int)(t * 100.f + 0.5f); snprintf(out, (size_t)n, "%d:%02d.%02d", c / 6000, (c / 100) % 60, c % 100); }
static void arc(float x, float y, float r0, float r1, float a0, float a1, uint32_t c0, float al0, uint32_t c1, float al1) { float p[4][2] = { { x + r0 * cosf(a0), y + r0 * sinf(a0) }, { x + r1 * cosf(a0), y + r1 * sinf(a0) }, { x + r1 * cosf(a1), y + r1 * sinf(a1) }, { x + r0 * cosf(a1), y + r0 * sinf(a1) } }; solid((const float (*)[2])p, c0, al0, c1, al1); }
static void seg(float x0, float y0, float x1, float y1, float w, uint32_t c, float a) { float dx = x1 - x0, dy = y1 - y0, l = w * 0.5f / (hypotf(dx, dy) + 1e-4f), nx = -dy * l, ny = dx * l; const float p[4][2] = { { x0 + nx, y0 + ny }, { x1 + nx, y1 + ny }, { x1 - nx, y1 - ny }, { x0 - nx, y0 - ny } }; solid(p, c, a, c, a); }

/* ── the course from above ── */
#define MAPN 260
static float s_mp[MAPN + 1][2]; static uint8_t s_ms[MAPN + 1]; static int s_mpn; static float s_mk, s_mx, s_mz;
#define MAP_X 506.f
#define MAP_Y 16.f
#define MAP_W 118.f
#define MAP_H 100.f
static void map_xy(float x, float z, float o[2]) { o[0] = MAP_X + MAP_W * 0.5f + (z - s_mz) * s_mk; o[1] = MAP_Y + MAP_H * 0.5f - (x - s_mx) * s_mk; }      /* x, into the screen at the start, points up */
void ui_map_make(void) { s_mk = fminf((MAP_W - 16) / (g_bz1 - g_bz0), (MAP_H - 16) / (g_bx1 - g_bx0)); s_mx = (g_bx0 + g_bx1) * 0.5f; s_mz = (g_bz0 + g_bz1) * 0.5f; s_mpn = g_ns < MAPN ? g_ns : MAPN; for (int i = 0; i <= s_mpn; i++) { int k = i * g_ns / s_mpn % g_ns; map_xy(g_tr[k].x, g_tr[k].z, s_mp[i]); s_ms[i] = g_tr[k].surf; } }
static void draw_map(void)
{
    static const uint32_t col[NSURF] = { 0xD8DADE, 0xD0945C, 0xB8B4AC, 0, 0, 0xFFFFFF, 0x90D0F8, 0xF0C468, 0xE8DCC0 }; ui_rect(MAP_X, MAP_Y, MAP_W, MAP_H, 0x080A0E, 0.45f); for (int i = 0; i < s_mpn; i++) seg(s_mp[i][0], s_mp[i][1], s_mp[i + 1][0], s_mp[i + 1][1], 5.0f, 0x05060A, 0.7f); for (int i = 0; i < s_mpn; i++) seg(s_mp[i][0], s_mp[i][1], s_mp[i + 1][0], s_mp[i + 1][1], 2.6f, col[s_ms[i]], 1);
    float o[2], x, z, h; map_xy(g_tr[0].x, g_tr[0].z, o); float rx, rz; samp_right(&g_tr[0], &rx, &rz); seg(o[0] - rz * 6, o[1] + rx * 6, o[0] + rz * 6, o[1] - rx * 6, 2.5f, 0xFFFFFF, 1);
    if (g_ghost_on && g_state == ST_RACE && ghost_pose(g_lap_t, &x, &z, &h)) { map_xy(x, z, o); ui_cell(o[0] - 5, o[1] - 5, 10, 10, FX_SPARK, 0x60E8FF, 1, 0); } map_xy(g_car.x, g_car.z, o); ui_cell(o[0] - 9, o[1] - 9, 18, 18, FX_SPARK, 0x000000, 0.7f, 0); ui_cell(o[0] - 7, o[1] - 7, 14, 14, FX_SPARK, 0xFF3020, 1, 0);
}

/* ── pace notes: the original's signs and calls ── */
static uint32_t note_rgb(const note_t *n) { return n->grade <= 1 ? 0xFF4030 : n->grade <= 3 ? 0xFFA020 : 0xFFE040; }
static void note_arrow(float x0, float y0, float sz, const note_t *n, uint32_t c)
{
    static const float bend[7] = { 180, 110, 90, 70, 55, 40, 25 }; float th = bend[n->grade] * RAD, rad = n->grade == 0 ? sz * 0.20f : sz * 0.34f, d = (float)n->dir, x = x0 + sz * 0.5f - (n->grade == 0 ? d * rad : d * sz * 0.10f), y = y0 + sz, st = n->grade == 0 ? sz * 0.44f : sz * 0.30f, t = sz / 6.5f;
    seg(x, y, x, y - st - 0.5f, t, c, 1); y -= st; float px = x, py = y; int k = 4 + (int)(th * 5); for (int i = 1; i <= k; i++) { float h = th * (float)i / (float)k, X = x + d * (rad - rad * cosf(h)), Y = y - rad * sinf(h), ex = (X - px) * 0.12f, ey = (Y - py) * 0.12f; seg(px - ex, py - ey, X + ex, Y + ey, t, c, 1); px = X; py = Y; }
    float dx = d * sinf(th), dy = -cosf(th), hl = sz * 0.30f, hw = sz * 0.21f; const float p[4][2] = { { px + dx * hl, py + dy * hl }, { px - dy * hw, py + dx * hw }, { px, py }, { px + dy * hw, py - dx * hw } }; solid(p, c, 1, c, 1);
}
/* the co-driver's call when a sign shows: a glide up for right, down for left, then the grade (lower = tighter; the tightest twice) */
static void note_beep(const note_t *n) { float a = n->dir > 0 ? 700.f : 950.f, b = n->dir > 0 ? 950.f : 700.f, g = n->grade == 0 ? 400.f : 480.f + 90.f * (float)n->grade; sfx(a, b, 110, WAVE_TRI, 0.16f); sfx_at(g, g, 90, WAVE_TRI, 0.16f, 150); if (n->grade <= 1) sfx_at(g, g, 90, WAVE_TRI, 0.16f, 270); }
static void draw_note(void)
{
    static int shown = -1; static float in; int into, j = note_now(&into); if (j != shown) { in = 1; if (j >= 0) note_beep(&g_note[j]); } shown = j; in *= 0.86f; if (j < 0) return;
    const note_t *n = &g_note[j]; uint32_t c = note_rgb(n); float x = 236 - (into >= 0 ? 44.f : 0), y = 14 - 40 * in; char b[8]; ui_skew(x, y, 160, 74, 8, 0x0A0C10, 0.66f); ui_skew(x - 1, y + 74, 160, 4, 1, c, 1); note_arrow(x + 16, y + 9, 56, n, c);
    if (n->grade) snprintf(b, sizeof b, "%d", n->grade); else snprintf(b, sizeof b, "%s", n->dir > 0 ? "R" : "L"); ui_text(x + 118, y - 1, 48, b, c, 1, 0, true); ui_text(x + 116, y + 48, 18, n->grade == 0 ? "HAIRPIN" : n->dir > 0 ? "RIGHT" : "LEFT", 0xFFFFFF, 1, 0, true); if (n->lng) { ui_skew(x + 50, y + 80, 62, 20, 3, 0x0A0C10, 0.66f); ui_text(x + 82, y + 80, 16, "LONG", 0xFFFFFF, 1, 0, true); }
    if (into >= 0) { const note_t *m = &g_note[into]; uint32_t c2 = note_rgb(m); x += 174; ui_skew(x, y + 12, 84, 60, 7, 0x0A0C10, 0.60f); ui_skew(x - 1, y + 72, 84, 3, 1, c2, 1); ui_text(x + 46, y + 12, 14, "INTO", 0xB8C0CC, 1, 0, true); note_arrow(x + 10, y + 32, 34, m, c2); if (m->grade) snprintf(b, sizeof b, "%d", m->grade); else snprintf(b, sizeof b, "HP"); ui_text(x + 63, y + 32, m->grade ? 30 : 22, b, c2, 1, 0, true); }
}

/* ── the race display ── */
void ui_hud(const actions_t *act, float fps, int ms)
{
    const car_t *c = &g_car; char b[64], t[16]; ui_grad(0, 0, 80, H, 0, 0.22f, 0); ui_grad(W - 80, 0, 80, H, 0, 0, 0.22f); if (g_hit_t > 0) { float a = g_hit_t * 1.6f; ui_grad(0, 0, 120, H, 0xB01808, a, 0); ui_grad(W - 120, 0, 120, H, 0xB01808, 0, a); }
    /* times */ ui_side(-1);
    ui_skew(16, 14, 150, 86, 9, 0x0A0C10, 0.55f); ui_skew(15, 100, 150, 3, 1, 0xF6BE1C, 0.95f); snprintf(b, sizeof b, "LAP %d/%d", g_lap < g_laps ? g_lap + 1 : g_laps, g_laps); ui_text(28, 16, 18, b, 0xFFE080, 1, -1, true); if (g_race_t > 0) fmt_time(t, sizeof t, g_race_t); else snprintf(t, sizeof t, "0:00.00"); ui_text(27, 34, 30, t, 0xFFFFFF, 1, -1, true); if (g_lap_t > 0) fmt_time(t, sizeof t, g_lap_t); else snprintf(t, sizeof t, "0:00.00"); snprintf(b, sizeof b, "LAP  %s", t); ui_text(25, 65, 15, b, 0xC8D0DA, 1, -1, true); fmt_time(t, sizeof t, g_best_lap); snprintf(b, sizeof b, "BEST %s", t); ui_text(23, 81, 15, b, 0x90F0C0, 1, -1, true);
    if (g_delta_t > 0 && (g_state == ST_RACE || g_state == ST_FINISH)) { int cs = (int)(fabsf(g_delta) * 100 + 0.5f); bool ah = g_delta < 0; snprintf(b, sizeof b, "%c%d.%02d", ah ? '-' : '+', cs / 100, cs % 100); ui_skew(14, 108, 112, 32, 4, ah ? 0x0E5C30 : 0x7C1812, 0.8f); ui_text(70, 110, 26, b, 0xFFFFFF, 1, 0, true); }
    ui_side(1); draw_map();
    /* rev counter: gear in the middle, speed below */
    { float cx = 548, cy = 388, v = clampf(c->rpm / 8000.f, 0, 1); ui_cell(cx - 92, cy - 92, 184, 184, FX_GLOW, 0x040508, 1, 0); ui_cell(cx - 78, cy - 78, 156, 156, FX_SPARK, 0x06080C, 0.55f, 0); for (int i = 0; i < 36; i++) { float u = (float)i / 36, a = (135 + 270 * u) * RAD; bool on = u < v, red = u > 0.84f; uint32_t k = red ? 0xFF3020 : mix_rgb(0xFFFFFF, 0xFFB020, u * 1.1f); arc(cx, cy, 57, 68, a, a + 5.8f * RAD, on ? k : red ? 0x702018 : 0x7C8490, on ? 0.85f : 0.35f, on ? k : red ? 0x702018 : 0x7C8490, on ? 1 : 0.42f); }
        for (int i = 0; i <= 8; i++) { float a = (135 + 270 * (float)i / 8) * RAD; snprintf(b, sizeof b, "%d", i); ui_text(cx + 46 * cosf(a), cy + 46 * sinf(a) - 7, 13, b, i >= 7 ? 0xFF7060 : 0xA8B0BC, 0.9f, 0, false); } { float a = (135 + 270 * v) * RAD; seg(cx + 24 * cosf(a), cy + 24 * sinf(a), cx + 64 * cosf(a), cy + 64 * sinf(a), 3, 0xFF4020, 1); }
        snprintf(b, sizeof b, "%c", c->vf < -0.5f && act->d.rev > 0 ? 'R' : (char)('0' + c->gear)); ui_text(cx, cy - 20, 34, b, 0xFFC840, 1, 0, true); snprintf(b, sizeof b, "%d", (int)(hypotf(c->vx, c->vz) * 3.6f + 0.5f)); ui_text(cx - 4, cy + 28, 40, b, 0xFFFFFF, 1, 0, true); ui_text(cx, cy + 66, 14, "km/h", 0xB0B8C4, 1, 0, true); }
    /* what is under the wheels, steering, gas and brake */ ui_side(-1);
    { float x = 22, y = 420; ui_skew(x, y, 176, 42, 6, 0x0A0C10, 0.52f); ui_text(x + 12, y + 2, 16, c->surf == SURF_GRASS ? g_st->offroad : surf_name[c->surf], c->surf == SURF_TARMAC ? 0xD0D4DA : 0xFFB040, 1, -1, true); if (g_hand_held && g_state == ST_RACE) ui_text(x + 170, y + 3, 14, "HANDBRAKE", 0xFF5040, 1, 1, true); ui_rect(x + 12, y + 27, 100, 5, 0x3A4048, 0.9f); ui_rect(x + 61, y + 24, 2, 11, 0x9098A4, 1); float s = x + 62 + 47 * clampf(g_steer_show, -1, 1); ui_rect(s - 4, y + 23, 8, 13, 0xFFC840, 1);
        ui_rect(x + 122, y + 23, 46, 5, 0x3A4048, 0.9f); ui_rect(x + 122, y + 23, 46 * clampf(g_gas_show, 0, 1), 5, 0x40E070, 1); ui_rect(x + 122, y + 32, 46, 5, 0x3A4048, 0.9f); ui_rect(x + 122, y + 32, 46 * clampf(g_rev_show ? 1 : g_brake_show, 0, 1), 5, g_rev_show ? 0x50A0FF : 0xFF4030, 1); }
    ui_side(0); if (g_state == ST_RACE && g_notes_on) draw_note();
    if (g_state == ST_COUNT) { int n = 3 - (int)g_state_t; if (n < 1) n = 1; float f = g_state_t - floorf(g_state_t), s = 120 + 80 * (1 - stepf(0, 0.25f, f)); snprintf(b, sizeof b, "%d", n); ui_text(320, 170 - s * 0.5f, s, b, 0xFFD040, stepf(1, 0.75f, f), 0, true); if (g_lap == 0 && g_race_t == 0) snprintf(b, sizeof b, "GET READY"); else snprintf(b, sizeof b, "LAP %d", g_lap + 1); ui_text(320, 244, 26, b, 0xFFFFFF, 1, 0, true); ui_text(320, 100, 22, g_st->name, 0xFFE8B0, 1, 0, true); }
    else if (g_state == ST_RACE && g_state_t < 1 && g_race_t < 2) { float s = 130 + 90 * g_state_t; ui_text(320, 170 - s * 0.5f, s, "GO!", 0x60FF80, stepf(1, 0.5f, g_state_t), 0, true); }
    if (g_split_t > 0 && g_state == ST_RACE) { fmt_time(t, sizeof t, g_last_lap_t); snprintf(b, sizeof b, "LAP %s%s", t, g_new_lap_rec && g_last_lap_t == g_best_lap ? "  BEST" : ""); ui_text(320, 118, 30, b, 0x80F0FF, clampf(g_split_t * 3, 0, 1), 0, true); if (g_lap == g_laps - 1) ui_text(320, 152, 28, "FINAL LAP", 0xFFE040, clampf(g_split_t * 3, 0, 1), 0, true); }
    if (g_wrong_t > 1 && ((int)(g_t * 3) & 1)) { ui_skew(206, 178, 228, 46, 8, 0xB01008, 0.8f); ui_text(320, 182, 34, "WRONG WAY", 0xFFFFFF, 1, 0, true); }
    if (g_msg_t > 0 && g_msg) ui_text(320, 262, 24, g_msg, 0x90E8FF, clampf(g_msg_t * 3, 0, 1), 0, true); if (g_show_fps) { snprintf(b, sizeof b, "%.0f fps  %s  %d ms  %dk tri  %d calls", (double)fps, k_size[g_size].name, ms, g_tris / 1000, g_calls); ui_text(320, H - 18, 14, b, 0x80FF80, 1, 0, false); }
}
void ui_finish(void)
{
    float in = stepf(0, 0.45f, g_state_t), x = 170 + 480 * (1 - in), y = 96; char b[48], t[16]; ui_rect(0, 0, W, H, 0x04060A, 0.30f * in); ui_skew(x, y, 300, 262, 0, 0x0A0C10, 0.78f); ui_rect(x, y, 300, 5, 0xF6BE1C, 1); ui_text(x + 150, y + 12, 44, "FINISH", 0xFFD040, 1, 0, true); ui_text(x + 150, y + 60, 18, g_st->name, 0xC8D0DA, 1, 0, true); fmt_time(t, sizeof t, g_race_t); ui_text(x + 150, y + 80, 40, t, 0xFFFFFF, 1, 0, true);
    for (int i = 0; i < g_laps && i < 5; i++) { fmt_time(t, sizeof t, g_lap_times[i]); snprintf(b, sizeof b, "LAP %d", i + 1); bool best = g_lap_times[i] == g_best_lap; ui_text(x + 62, y + 130 + 21 * (float)i, 19, b, 0xA8B2C0, 1, -1, true); ui_text(x + 238, y + 130 + 21 * (float)i, 19, t, best ? 0x80FFB0 : 0xE8ECF2, 1, 1, true); } if ((g_new_race_rec || g_new_lap_rec) && fmodf(g_state_t, 0.7f) < 0.5f) ui_text(x + 150, y + 232, 22, g_new_race_rec ? "NEW RECORD" : "NEW BEST LAP", 0x70FF98, 1, 0, true); if (g_state_t > 2) ui_text(320, 376, 22, "PRESS A", 0xFFFFFF, 1, 0, true);
}
static void logo(float y, float w, float a) { float h = w / 4; fv_t *v = quad(T_LOGO); float x = 320 - w * 0.5f; corner(v, x, y, 0, 0, 0xFFFFFF, a, 0); corner(v + 1, x + w, y, 1, 0, 0xFFFFFF, a, 0); corner(v + 2, x + w, y + h, 1, 1, 0xFFFFFF, a, 0); corner(v + 3, x, y + h, 0, 1, 0xFFFFFF, a, 0); }
void ui_title(float t)
{
    float in = stepf(0, 0.8f, t); char b[96], p[16], q[16]; ui_grad(0, 0, W, 190, 0x05060A, 0.34f, 0.34f); logo(18, 540 + 60 * (1 - in), in); ui_skew(512, 126, 62, 30, 6, 0xE06A10, 0.95f); ui_text(544, 126, 28, "HD", 0xFFFFFF, 1, 0, true); ui_text(306, 154, 17, "A RALLY STAGE AGAINST THE CLOCK", 0xFFE4B0, in, 0, true);
    ui_grad(0, 366, W, 114, 0x05060A, 0.55f, 0.55f); if (fmodf(t, 1.2f) < 0.8f) ui_text(320, 374, 26, "PRESS A", 0xFFFFFF, 1, 0, true); fmt_time(p, sizeof p, g_best_lap); fmt_time(q, sizeof q, g_best_race); snprintf(b, sizeof b, "%s     BEST LAP  %s     BEST RACE  %s", g_st->name, p, q); ui_text(320, 407, 17, b, 0x90F0C0, 1, 0, false); if (g_save_lap >= 0) { snprintf(b, sizeof b, "SAVED RACE IN LAP %d", g_save_lap + 1); ui_text(320, 346, 16, b, 0x80FF90, 1, 0, true); }
    const char *gas = g_swap_trig ? "L2" : "R2", *br = g_swap_trig ? "R2" : "L2"; if (g_ctrl == CTRL_WHEEL) snprintf(b, sizeof b, "WHEEL steers     PEDALS gas and brake%s", g_swap_trig ? " (swapped)" : ""); else if (g_ctrl == CTRL_TWIN) snprintf(b, sizeof b, "RIGHT STICK steers     LEFT STICK up gas, down brake"); else snprintf(b, sizeof b, "STICK steers     %s gas     A or %s brake     DOWN reverse", gas, br); ui_text(320, 432, 15, b, 0xC4CCD8, 1, 0, false); ui_text(320, 454, 15, "X handbrake     Y back on the road     SELECT camera     START pause", 0xC4CCD8, 1, 0, false);
}
void ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t)
{
    float in = stepf(0, 0.25f, t), x = -300 + 334 * in, rh = n > 11 ? 28 : n > 9 ? 31 : 36, y = 94; ui_grad(0, 0, 440, H, 0x06070A, 0.85f, 0); ui_text(x, 34, 40, title, 0xFFFFFF, 1, -1, true); ui_skew(x - 2, 82, 300, 3, 1, 0xF6BE1C, 1);
    for (int i = 0; i < n; i++) { bool on = i == sel; float yy = y + rh * (float)i, xx = x + (on ? 8 : 0); ui_skew(xx - 6, yy, 330, rh - 5, 7, on ? 0xC8501C : 0x14161C, on ? 0.88f : 0.62f); if (on) ui_skew(xx - 12, yy, 4, rh - 5, 7, 0xFFE040, 1); ui_text(xx + 10, yy + (rh - 5) * 0.5f - 11, 20, rows[i], on ? 0xFFFFFF : 0xC4CCD6, 1, -1, true); if (vals[i]) ui_text(xx + 312, yy + (rh - 5) * 0.5f - 10, 18, vals[i], on ? 0xFFF0A0 : 0xE0A868, 1, 1, true); }
    ui_text(x, 452, 15, "A  choose     LEFT RIGHT  change     B  back", 0xA0A8B4, 1, -1, false);
}
