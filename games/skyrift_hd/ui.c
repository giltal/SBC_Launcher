/* Skyrift HD: texts, the display during a race, menus. Pixels of 640 x 480, y down. */
#include "sr.h"
#include "papp/fonts/font_types.h"
#include "papp/fonts/ui_fonts.h"
#include <stdio.h>

static fv_t s_v[1800 * 4]; static int s_n, s_now; static m4 s_vp;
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
static fv_t *quad(int tex) { if (tex != s_now || s_n >= 1800) { ui_end(); s_now = tex; } return &s_v[4 * s_n++]; }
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
/* ── the logo, once: steel letters cut in two by a slanting rift with light in it ── */
static void logo_row(int y, void *ctx)
{
    uint8_t *px = (uint8_t *)ctx + y * 1024 * 4; static const char t[] = "SKYRIFT"; const float L = ui_width(1, t), hh = 900.f / L;
    for (int x = 0; x < 1024; x++) {
        float yy = ((float)y - 128) / hh, xx = ((float)x - 60 - (128 - (float)y) * 0.26f) / hh, cut = yy - 0.02f + 0.055f * (xx / L - 0.5f) * 2, sh = cut < 0 ? 0.035f : -0.035f, Y = yy * 0.92f + 0.5f, X = xx + sh, c = ui_letter(t, X, Y), rim = c, glow = 0; for (int i = 0; i < 16; i++) { float a = PI2 * (float)i / 16.f; rim = fmaxf(rim, ui_letter(t, X + 0.036f * cosf(a), Y + 0.036f * sinf(a))); glow += ui_letter(t, X + 0.11f * cosf(a), Y + 0.11f * sinf(a)) / 16.f; }
        float gap = stepf(0.012f, 0.026f, fabsf(cut)); c = stepf(0.42f, 0.58f, c) * gap; rim = stepf(0.42f, 0.58f, rim); float v = clampf((Y - 0.22f) / 0.56f, 0, 1), gl = stepf(0.03f, 0, fabsf(v - 0.20f + 0.3f * (xx / L) * 0.2f)); uint32_t f = cut < 0 ? mix_rgb(0xFFFFFF, 0x9CC8F0, v * 1.9f) : mix_rgb(0x3C74D8, 0x8CF0FF, clampf((v - 0.5f) * 2, 0, 1)); f = mix_rgb(f, 0xFFFFFF, gl * 0.5f);
        uint32_t col = mix_rgb(0x0A1C48, 0x060A18, rim); col = mix_rgb(col, f, c); float in = stepf(-0.25f, 0.2f, xx) * stepf(L + 0.25f, L - 0.2f, xx), ray = expf(-cut * cut * 5200) * in, hz = expf(-cut * cut * 130) * in * 0.55f; col = mix_rgb(col, 0xFF50B8, clampf(hz * (1 - c), 0, 1)); col = mix_rgb(col, 0xFFFFFF, clampf(ray * 1.1f, 0, 1)); float a = clampf(fmaxf(fmaxf(rim, glow * 0.75f), fmaxf(ray, hz * 0.8f)), 0, 1);
        px[4 * x] = (uint8_t)(col >> 16); px[4 * x + 1] = (uint8_t)(col >> 8); px[4 * x + 2] = (uint8_t)col; px[4 * x + 3] = (uint8_t)(255 * a);
    }
}
void ui_logo(uint8_t *px, int w, int h) { (void)w; par_for(h, logo_row, px); }
void fmt_time(char *out, int n, float t) { if (t <= 0) { snprintf(out, (size_t)n, "-:--.--"); return; } int c = (int)(t * 100.f + 0.5f); snprintf(out, (size_t)n, "%d:%02d.%02d", c / 6000, (c / 100) % 60, c % 100); }
static void arc(float x, float y, float r0, float r1, float a0, float a1, uint32_t c0, float al0, uint32_t c1, float al1) { float p[4][2] = { { x + r0 * cosf(a0), y + r0 * sinf(a0) }, { x + r1 * cosf(a0), y + r1 * sinf(a0) }, { x + r1 * cosf(a1), y + r1 * sinf(a1) }, { x + r0 * cosf(a1), y + r0 * sinf(a1) } }; solid((const float (*)[2])p, c0, al0, c1, al1); }
static void seg(float x0, float y0, float x1, float y1, float w, uint32_t c, float a) { float dx = x1 - x0, dy = y1 - y0, l = w * 0.5f / (hypotf(dx, dy) + 1e-4f), nx = -dy * l, ny = dx * l; const float p[4][2] = { { x0 + nx, y0 + ny }, { x1 + nx, y1 + ny }, { x1 - nx, y1 - ny }, { x0 - nx, y0 - ny } }; solid(p, c, a, c, a); }


#define GLASS 0x070B16
/* a dark glass plate with a line of light below */
static void plate(float x, float y, float w, float h, float d, uint32_t line) { ui_skew(x, y, w, h, d, GLASS, 0.58f); ui_skew(x, y, w, 1.2f, 0.2f, 0x8090B0, 0.35f); if (line) ui_skew(x - d * 0.12f, y + h, w, 2.6f, 0.6f, line, 1); }

/* ── the course from above ── */
#define MAPN 200
static float s_mp[MAPN + 1][2]; static int s_mpn; static float s_mk, s_mx, s_mz;
#define MAP_X 520.f
#define MAP_Y 88.f
#define MAP_W 104.f
#define MAP_H 78.f
static void map_xy(float x, float z, float o[2]) { o[0] = MAP_X + MAP_W * 0.5f + (x - s_mx) * s_mk; o[1] = MAP_Y + MAP_H * 0.5f + (z - s_mz) * s_mk; }
void ui_map_make(void) { s_mk = fminf((MAP_W - 14) / (g_bx1 - g_bx0), (MAP_H - 14) / (g_bz1 - g_bz0)); s_mx = (g_bx0 + g_bx1) * 0.5f; s_mz = (g_bz0 + g_bz1) * 0.5f; s_mpn = g_ns < MAPN ? g_ns : MAPN; for (int i = 0; i <= s_mpn; i++) { int k = i * g_ns / s_mpn % g_ns; map_xy(g_tr[k].p[0], g_tr[k].p[2], s_mp[i]); } }
static uint32_t team_rgb(int t) { return t == 4 ? k_team[4].sec : k_team[t].prim; }
static void draw_map(void)
{
    for (int p = 0; p < 2; p++) for (int i = 0; i < s_mpn; i++) seg(s_mp[i][0], s_mp[i][1], s_mp[i + 1][0], s_mp[i + 1][1], p ? 2.2f : 4.6f, p ? 0xE0E8F4 : 0x05070E, p ? 0.95f : 0.55f);
    float o[2]; map_xy(g_tr[0].p[0], g_tr[0].p[2], o); seg(o[0] - g_tr[0].r[0] * 6, o[1] - g_tr[0].r[2] * 6, o[0] + g_tr[0].r[0] * 6, o[1] + g_tr[0].r[2] * 6, 2.4f, g_td->neon2, 1);
    for (int i = NSHIPS - 1; i >= 0; i--) { const ship_t *s = &g_ship[i]; if (s->dead) continue; map_xy(s->pos[0], s->pos[2], o); float r = i ? 5 : 7; ui_cell(o[0] - r - 2, o[1] - r - 2, 2 * r + 4, 2 * r + 4, FX_SPARK, i ? 0x05070E : 0xFFFFFF, 1, 0); ui_cell(o[0] - r, o[1] - r, 2 * r, 2 * r, FX_SPARK, team_rgb(s->team), 1, 0); }
}
static const char *ordinal(int n) { static const char *const o[] = { "", "1ST", "2ND", "3RD", "4TH", "5TH", "6TH" }; return n >= 1 && n <= 6 ? o[n] : ""; }
static void weapon_icon(int w, float x, float y, float r, uint32_t c, float t)
{
    switch (w) {
    case WPN_ROCKET: { const float p[4][2] = { { x - r * 0.55f, y - r * 0.18f }, { x + r * 0.35f, y - r * 0.18f }, { x + r * 0.35f, y + r * 0.18f }, { x - r * 0.55f, y + r * 0.18f } }, q[4][2] = { { x + r * 0.35f, y - r * 0.18f }, { x + r * 0.9f, y }, { x + r * 0.9f, y }, { x + r * 0.35f, y + r * 0.18f } }, f[4][2] = { { x - r * 0.75f, y - r * 0.5f }, { x - r * 0.2f, y - r * 0.18f }, { x - r * 0.2f, y + r * 0.18f }, { x - r * 0.75f, y + r * 0.5f } }; solid(f, c, 0.7f, c, 1); solid(p, 0xFFFFFF, 1, 0xFFFFFF, 1); solid(q, c, 1, c, 1); break; }
    case WPN_MINES: for (int i = -1; i <= 1; i++) { float X = x + r * 0.62f * (float)i, Y = y + r * 0.25f * (float)(i & 1 ? 1 : -1); ui_cell(X - r * 0.36f, Y - r * 0.36f, r * 0.72f, r * 0.72f, FX_SPARK, c, 1, 0); ui_cell(X - r * 0.18f, Y - r * 0.18f, r * 0.36f, r * 0.36f, FX_SPARK, 0xFFFFFF, 1, 0); } break;
    case WPN_TURBO: for (int i = 0; i < 3; i++) { float X = x - r * 0.75f + r * 0.5f * (float)i, k = 0.45f + 0.55f * fmodf(t * 2 + 1 - (float)i * 0.3f, 1); seg(X, y - r * 0.5f, X + r * 0.42f, y, r * 0.22f, c, k); seg(X + r * 0.42f, y, X, y + r * 0.5f, r * 0.22f, c, k); } break;
    default: ui_cell(x - r, y - r, 2 * r, 2 * r, FX_RING, c, 1, 0); ui_cell(x - r * 0.5f, y - r * 0.5f, r, r, FX_GLOW, 0xFFFFFF, 0.9f, 0); break; }
}

/* ── the race display ── */
static void results(float in)
{
    char b[64], tm[16]; float x = 128 + 420 * (1 - in), y = 74; ui_rect(0, 0, W, H, 0x03050C, 0.38f * in); ui_skew(x, y, 384, 318, 0, GLASS, 0.84f); ui_rect(x, y, 384, 4, g_td->neon, 1); ui_rect(x, y + 316, 384, 2, g_td->neon2, 1); ui_text(x + 192, y + 9, 36, "RESULTS", 0xFFFFFF, 1, 0, true); ui_text(x + 192, y + 50, 16, g_td->name, g_td->neon, 1, 0, true);
    for (int i = 0; i < NSHIPS; i++) { const ship_t *s = &g_ship[g_order[i]]; float yy = y + 76 + 29 * (float)i; bool me = g_order[i] == 0; if (s->finished) fmt_time(tm, sizeof tm, s->finish_t); else snprintf(tm, sizeof tm, "%s", s->dead ? "OUT" : "--"); ui_skew(x + 14, yy, 356, 25, 5, me ? mix_rgb(g_td->neon, 0x101828, 0.55f) : 0x141A2A, me ? 0.95f : 0.75f); ui_skew(x + 14, yy, 6, 25, 5, team_rgb(s->team), 1); snprintf(b, sizeof b, "%d", i + 1); ui_text(x + 42, yy + 2, 20, b, me ? 0xFFFFFF : 0xB0BCD0, 1, 0, true); ui_text(x + 68, yy + 2, 20, k_team[s->team].name, me ? 0xFFFFFF : 0xC8D2E2, 1, -1, true); if (me) ui_text(x + 206, yy + 4, 14, "YOU", g_td->neon, 1, -1, true); ui_text(x + 356, yy + 2, 20, tm, s->dead ? 0xFF6050 : me ? 0xFFFFFF : 0xC8D2E2, 1, 1, true); }
    fmt_time(tm, sizeof tm, PLAYER->best_lap); snprintf(b, sizeof b, "YOUR BEST LAP  %s", tm); ui_text(x + 192, y + 258, 18, b, 0xFFE070, 1, 0, true); if ((g_new_race_rec || g_new_lap_rec) && fmodf(g_state_t, 0.7f) < 0.5f) ui_text(x + 192, y + 284, 20, g_new_race_rec ? "NEW RACE RECORD" : "NEW LAP RECORD", 0xFF70B8, 1, 0, true); if (g_state_t > 1 && fmodf(g_state_t, 1.2f) < 0.8f) ui_text(320, 408, 24, "PRESS A", 0xFFFFFF, 1, 0, true);
}
void ui_hud(float fps, int ms, float dt)
{
    const ship_t *p = PLAYER; char b[64], t[16]; static float tt, s_en = 100, s_pl; tt += dt; s_en += (p->energy - s_en) * fminf(1, dt * 5); static int pl; if (pl != p->place) { pl = p->place; s_pl = 1; } s_pl = fmaxf(0, s_pl - dt * 3); const uint32_t neon = g_td->neon;
    ui_grad(0, 0, 70, H, 0, 0.20f, 0); ui_grad(W - 70, 0, 70, H, 0, 0, 0.20f); if (p->hit_t > 0) { float a = p->hit_t * 1.2f; ui_grad(0, 0, 130, H, 0xC01808, a, 0); ui_grad(W - 130, 0, 130, H, 0xC01808, 0, a); } if (p->energy < 25 && !p->dead && g_state == ST_RACE) { float a = 0.16f + 0.14f * sinf(tt * 8); ui_grad(0, 0, 90, H, 0xC01808, a, 0); ui_grad(W - 90, 0, 90, H, 0xC01808, 0, a); }
    if (g_state == ST_RESULTS) { results(stepf(0, 0.45f, g_state_t)); return; }
    /* lap and times */ ui_side(-1);
    int lap = p->lap + 1 > g_laps ? g_laps : p->lap + 1; plate(16, 14, 152, 76, 10, neon); ui_text(30, 15, 14, "LAP", 0x9AA8C0, 1, -1, true); snprintf(b, sizeof b, "%d", lap); float w = ui_text(28, 27, 35, b, 0xFFFFFF, 1, -1, true); snprintf(b, sizeof b, "/%d", g_laps); ui_text(30 + w, 39, 20, b, 0x9AA8C0, 1, -1, true);
    if (g_state == ST_COUNT && g_race_t == 0) snprintf(t, sizeof t, "0:00.00"); else fmt_time(t, sizeof t, p->finished ? p->last_lap : fmaxf(g_race_t - p->lap_start, 0.001f)); ui_text(156, 24, 22, t, 0xFFFFFF, 1, 1, true); fmt_time(t, sizeof t, p->best_lap); ui_text(154, 48, 14, p->best_lap > 0 ? t : "", neon, 1, 1, true); if (p->best_lap > 0) ui_text(101, 50, 12, "BEST", 0x9AA8C0, 1, 1, true); fmt_time(t, sizeof t, fmaxf(g_race_t, 0.001f)); snprintf(b, sizeof b, "RACE  %s", t); ui_text(24, 68, 14, b, 0xC0CCE0, 1, -1, true);
    /* place, and the course */ ui_side(1);
    plate(516, 14, 108, 68, 10, neon); snprintf(b, sizeof b, "%d", p->place); { float s = 58 + 22 * s_pl * s_pl; ui_text(566, 44 - s * 0.53f, s, b, p->place == 1 ? 0xFFD850 : 0xFFFFFF, 1, 0, true); } snprintf(b, sizeof b, "%s", ordinal(p->place)); ui_text(594, 20, 18, b + (b[0] ? 1 : 0), 0xC0CCE0, 1, -1, true); snprintf(b, sizeof b, "/%d", NSHIPS); ui_text(590, 48, 22, b, 0x9AA8C0, 1, -1, true); draw_map();
    /* the weapon */ ui_side(0);
    if (p->weapon != WPN_NONE && !p->dead) { static const uint32_t wc[NWPN] = { 0, 0xFF9030, 0xFF4838, 0xFF58D0, 0x50D8FF }; uint32_t c = wc[p->weapon]; plate(228, 12, 184, 52, 9, c); weapon_icon(p->weapon, 262, 38, 19, c, tt); ui_text(292, 13, 24, wpn_name[p->weapon], 0xFFFFFF, 1, -1, true); ui_text(290, 41, 13, "B FIRE   X ABSORB", 0xA8B4CA, 1, -1, true); }
    if (p->shield_t > 0) { float x = 240, wd = 160; ui_text(320, 74, 16, "SHIELD", 0x70E0FF, 0.7f + 0.3f * sinf(p->shield_t * 18), 0, true); ui_skew(x, 94, wd, 4, 1, 0x182438, 0.8f); ui_skew(x, 94, wd * clampf(p->shield_t / 5, 0, 1), 4, 1, 0x70E0FF, 1); }
    /* energy: twenty cells */ ui_side(-1);
    { float en = s_en / 100, x = 20, y = 440; uint32_t c = en > 0.5f ? 0x50F090 : en > 0.25f ? 0xFFC838 : 0xFF4030; bool low = p->energy <= 25 && fmodf(tt, 0.34f) < 0.17f; ui_skew(x - 4, y - 24, 214, 46, 9, GLASS, 0.55f); ui_text(x + 10, y - 22, 14, "ENERGY", 0x9AA8C0, 1, -1, true); snprintf(b, sizeof b, "%d", (int)ceilf(p->energy)); ui_text(x + 206, y - 24, 18, b, low ? 0xFFFFFF : c, 1, 1, true); for (int i = 0; i < 20; i++) { float f = clampf(en * 20 - (float)i, 0, 1); ui_skew(x + 3 + 10 * (float)i, y, 7.6f, 14, 2.8f, 0x26304A, 0.85f); if (f > 0) ui_skew(x + 3 + 10 * (float)i, y, 7.6f, 14, 2.8f, low ? 0xFFFFFF : c, 0.25f + 0.75f * f); } if (g_state == ST_RACE && in_charge(p->u) && p->x < -2) ui_text(x + 80, y - 22, 14, "CHARGING", 0x50F090, 0.6f + 0.4f * sinf(tt * 14), -1, true); }
    /* speed: a fan of bars, the figures below it */ ui_side(1);
    { float sp = clampf(p->va / (g_cl->vmax * 1.3f), 0, 1), cx = 540, cy = 420; ui_cell(cx - 96, cy - 84, 192, 160, FX_GLOW, 0x04060E, 0.85f, 0); for (int i = 0; i < 32; i++) { float f = (float)i / 31, a = (180 + 180 * f) * RAD, r1 = 66 + 8 * f; bool on = f <= sp && p->va > 1; uint32_t c = f > 0.77f ? 0xFF5080 : mix_rgb(neon, 0xFFFFFF, f * 0.35f); arc(cx, cy, 52, r1, a, a + 4.1f * RAD, on ? c : 0x4A5670, on ? 0.7f : 0.30f, on ? c : 0x4A5670, on ? 1 : 0.38f); }
        snprintf(b, sizeof b, "%d", (int)(fmaxf(p->va, 0) * SPEED_KMH)); ui_text(cx, cy - 37, 44, b, 0xFFFFFF, 1, 0, true); ui_text(cx, cy + 10, 14, "KM/H", 0x9AA8C0, 1, 0, true); if (p->boost_t > 0) { bool tb = p->turbo_t > 0; ui_text(cx, cy + 27, 20, tb ? "TURBO" : "BOOST", tb ? 0xFF70D8 : 0xFFB050, 0.75f + 0.25f * sinf(tt * 30), 0, true); }
        for (int s = -1; s <= 1; s += 2) { bool on = s < 0 ? p->ab_l : p->ab_r; float x = cx + (float)s * 86; seg(x - 5 * (float)s, cy - 24, x + 4 * (float)s, cy - 14, 4, on ? 0xFF6048 : 0x4A5670, on ? 1 : 0.6f); seg(x + 4 * (float)s, cy - 14, x - 5 * (float)s, cy - 4, 4, on ? 0xFF6048 : 0x4A5670, on ? 1 : 0.6f); } }
    /* the middle: countdown, messages */ ui_side(0);
    if (g_state == ST_COUNT) { int n = 3 - (int)g_state_t; if (n < 1) n = 1; float f = g_state_t - floorf(g_state_t), s = 118 + 90 * (1 - stepf(0, 0.22f, f)); snprintf(b, sizeof b, "%d", n); ui_text(320, 168 - s * 0.5f, s, b, n == 1 ? 0xFFC838 : 0xFF5050, stepf(1, 0.7f, f), 0, true); snprintf(b, sizeof b, "%s   %s CLASS   %d LAP%s", g_td->name, g_cl->name, g_laps, g_laps > 1 ? "S" : ""); ui_text(320, 238, 17, b, 0xD0DCF0, 1, 0, true); }
    else if (g_msg_t > 0) { bool go = !strcmp(g_msg, "GO"); if (go) { float s = 130 + 80 * (1 - g_msg_t); ui_text(320, 168 - s * 0.5f, s, "GO", 0x60FF90, stepf(0, 0.6f, g_msg_t), 0, true); } else ui_text(320, 122, 32, g_msg, 0xFFFFFF, clampf(g_msg_t * 3, 0, 1), 0, true); }
    if (g_state == ST_FINISH) { float in = 0.5f + 0.5f * stepf(0, 0.25f, g_state_t); ui_skew(320 - 210 * in, 156, 420 * in, 76, 12, GLASS, 0.72f); if (p->dead) ui_text(320, 166, 50, "ELIMINATED", 0xFF5040, in, 0, true); else { snprintf(b, sizeof b, "FINISHED %s", ordinal(p->place)); ui_text(320, 168, 46, b, p->place == 1 ? 0xFFD850 : 0xFFFFFF, in, 0, true); } }
    if (g_show_fps) { snprintf(b, sizeof b, "%.0f fps  %s  %d ms  %dk tri  %d calls", (double)fps, k_size[g_size].name, ms, g_tris / 1000, g_calls); ui_text(320, H - 18, 14, b, 0x80FF80, 1, 0, false); }
}
static void logo(float y, float w, float a) { float h = w / 4; fv_t *v = quad(T_LOGO); float x = 320 - w * 0.5f; corner(v, x, y, 0, 0, 0xFFFFFF, a, 0); corner(v + 1, x + w, y, 1, 0, 0xFFFFFF, a, 0); corner(v + 2, x + w, y + h, 1, 1, 0xFFFFFF, a, 0); corner(v + 3, x, y + h, 0, 1, 0xFFFFFF, a, 0); }
static void fall(float y0, float y1, float a0, float a1) { const float l = -ui_edge(), r = W - l, p[4][2] = { { l, y0 }, { l, y1 }, { r, y1 }, { r, y0 } }; solid(p, 0x04060E, a0, 0x04060E, a1); }      /* a shade, a0 above to a1 below */
void ui_title(float t)
{
    float in = stepf(0, 0.8f, t); char b[96], p[16], q[16]; fall(0, 200, 0.62f, 0); logo(16, 520 + 70 * (1 - in), in); ui_skew(498, 120, 60, 29, 7, 0x2C68D8, 0.95f); ui_text(531, 120, 27, "HD", 0xFFFFFF, 1, 0, true); ui_text(300, 150, 17, "ANTI-GRAVITY RACING LEAGUE", mix_rgb(g_td->neon, 0xFFFFFF, 0.72f), in, 0, true);
    fall(330, 400, 0, 0.66f); fall(400, H, 0.66f, 0.72f); if (fmodf(t, 1.2f) < 0.8f) ui_text(320, 366, 27, "PRESS A TO RACE", 0xFFFFFF, 1, 0, true); snprintf(b, sizeof b, "%s     %s CLASS     %d LAP%s", g_td->name, g_cl->name, g_laps, g_laps > 1 ? "S" : ""); ui_text(320, 400, 18, b, mix_rgb(g_td->neon, 0xFFFFFF, 0.35f), 1, 0, true); fmt_time(p, sizeof p, g_rec[g_track_i][g_class][0]); fmt_time(q, sizeof q, g_rec[g_track_i][g_class][1]); snprintf(b, sizeof b, "BEST LAP  %s     BEST RACE  %s", p, q); ui_text(320, 423, 16, b, 0xFFE070, 1, 0, false); if (g_save_lap >= 0) { snprintf(b, sizeof b, "SAVED RACE IN LAP %d", g_save_lap + 1); ui_text(320, 344, 16, b, 0x80FFB0, 1, 0, true); }
    ui_text(320, 450, 14, g_autothrust ? "STICK steers    L1 R1 airbrakes    B fire    X absorb" : "STICK steers    A or R2 thrust    L1 R1 airbrakes    B fire    X absorb", 0xC0CCE0, 1, 0, false);
}
void ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t)
{
    float in = stepf(0, 0.25f, t), x = -300 + 334 * in, rh = n > 12 ? 27 : n > 10 ? 29 : n > 9 ? 32 : 36, y = 90; ui_grad(0, 0, 460, H, 0x04060E, 0.86f, 0); ui_text(x, 30, 40, title, 0xFFFFFF, 1, -1, true); ui_skew(x - 2, 78, 316, 3, 1, g_td->neon, 1);
    for (int i = 0; i < n; i++) { bool on = i == sel; float yy = y + rh * (float)i, xx = x + (on ? 8 : 0); ui_skew(xx - 6, yy, 340, rh - 5, 7, on ? mix_rgb(g_td->neon, 0x102040, 0.55f) : 0x10162A, on ? 0.92f : 0.66f); if (on) ui_skew(xx - 12, yy, 4, rh - 5, 7, g_td->neon2, 1); ui_text(xx + 10, yy + (rh - 5) * 0.5f - 11, 20, rows[i], on ? 0xFFFFFF : 0xC0CCE0, 1, -1, true); if (vals[i]) ui_text(xx + 322, yy + (rh - 5) * 0.5f - 10, 18, vals[i], on ? 0xFFFFFF : mix_rgb(g_td->neon, 0xFFFFFF, 0.3f), 1, 1, true); }
    ui_text(x, 456, 15, "A  choose     LEFT RIGHT  change     B  back", 0x9AA8C0, 1, -1, false);
}
