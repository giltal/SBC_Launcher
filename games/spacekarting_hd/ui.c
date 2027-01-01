/* Space Karting HD: texts, the display during a race, menus. Pixels of 640 x 480, y down. */
#include "hd.h"
#include "net.h"
#include "papp/fonts/font_types.h"
#include "papp/fonts/ui_fonts.h"
#include <stdio.h>

static fv_t s_v[1600 * 4]; static int s_n, s_now; static m4 s_vp;
typedef struct { float u, v, w, h; } gl_t; static gl_t s_g[2][95]; static const cf_font_t *const k_f[2] = { &F_MED, &F_LARGE };
#define AW 1024
#define AH 512
static const uint32_t k_item[IT_COUNT] = { 0, 0x30E0FF, 0xFF4030, 0x4C90FF, 0xFFE030, 0xFF60C0, 0xFFA020, 0xB040FF, 0xC0FFF0 };
uint32_t item_rgb(int t) { return k_item[t < IT_COUNT ? t : 0]; }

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
void ui_icon(float x, float y, float s, int it, float a) { if (it <= 0) return; it--; float u = (float)(it & 3) * 0.25f, w = (float)(it >> 2) * 0.5f; fv_t *v = quad(T_ICON); corner(v, x, y, u, w, 0xFFFFFF, a, 0); corner(v + 1, x + s, y, u + 0.25f, w, 0xFFFFFF, a, 0); corner(v + 2, x + s, y + s, u + 0.25f, w + 0.5f, 0xFFFFFF, a, 0); corner(v + 3, x, y + s, u, w + 0.5f, 0xFFFFFF, a, 0); }
float ui_width(float size, const char *s) { int f = size > 26; float k = size / (float)k_f[f]->height, w = 0; for (; *s; s++) { int c = (uint8_t)*s - 32; if (c >= 0 && c < 95) w += (float)k_f[f]->g[c].adv * k; } return w; }
float ui_text(float x, float y, float size, const char *s, uint32_t rgb, float a, int al, bool slant)
{
    int f = size > 26; float k = size / (float)k_f[f]->height, w = ui_width(size, s), sl = slant ? 0.20f : 0, sh = size > 26 ? 1.8f : 1.2f; if (al == 0) x -= w * 0.5f; else if (al > 0) x -= w;
    for (int pass = 0; pass < 2; pass++) { float X = x + (pass ? 0 : sh), Y = y + (pass ? 0 : sh); for (const char *p = s; *p; p++) { int c = (uint8_t)*p - 32; if (c < 0 || c >= 95) continue; const cf_glyph_t *g = &k_f[f]->g[c]; const gl_t *q = &s_g[f][c]; if (g->w) { float x0 = X + (float)g->x * k, y0 = Y + (float)g->y * k, x1 = x0 + (float)g->w * k, y1 = y0 + (float)g->h * k, base = Y + (float)k_f[f]->ascent * k, d0 = (base - y0) * sl, d1 = (base - y1) * sl; fv_t *v = quad(T_FONT); uint32_t col = pass ? rgb : 0x05070C; float al2 = pass ? a : a * 0.75f; corner(v, x0 + d0, y0, q->u, q->v, col, al2, 0); corner(v + 1, x1 + d0, y0, q->u + q->w, q->v, col, al2, 0); corner(v + 2, x1 + d1, y1, q->u + q->w, q->v + q->h, col, al2, 0); corner(v + 3, x0 + d1, y1, q->u, q->v + q->h, col, al2, 0); } X += (float)g->adv * k; } }
    return w;
}
/* ── the logo, once: the large letters blown up, with a rim, a glow and metal ── */
static float letter(float x, float y, uint32_t *which)                /* cover at x, y in font pixels along the text */
{
    static const char t[] = "SPACE KARTING"; float X = 0; for (int i = 0; t[i]; i++) { const cf_glyph_t *g = &F_LARGE.g[t[i] - 32]; if (x < X + (float)g->adv + 1 && x > X - 1 && g->w) { float u = x - X - (float)g->x - 0.5f, v = y - (float)g->y - 0.5f; int iu = (int)floorf(u), iv = (int)floorf(v); float fu = u - (float)iu, fv = v - (float)iv; float c = lerpf(lerpf((float)nib(&F_LARGE, g, iu, iv), (float)nib(&F_LARGE, g, iu + 1, iv), fu), lerpf((float)nib(&F_LARGE, g, iu, iv + 1), (float)nib(&F_LARGE, g, iu + 1, iv + 1), fu), fv) / 255.f; if (c > 0) { *which = i > 5; return c; } } X += (float)g->adv; } return 0;
}
static float s_lw;
static void logo_row(int y, void *ctx)
{
    uint8_t *px = (uint8_t *)ctx + y * 1024 * 4; const float k = s_lw / 940.f; for (int x = 0; x < 1024; x++) {
        float Y = ((float)y - 40.f) * k * 0.9f + 4, X = ((float)x - 42.f - (150.f - (float)y) * 0.22f) * k; uint32_t w = X > s_lw * 0.42f; float c = letter(X, Y, &w), rim = c, glow = 0; for (int i = 0; i < 16; i++) { float a = PI2 * (float)i / 16.f, r = letter(X + 2.1f * cosf(a), Y + 2.1f * sinf(a), &w), g; rim = fmaxf(rim, r); g = letter(X + 5.f * cosf(a), Y + 5.f * sinf(a), &w); glow += g / 16.f; }
        c = stepf(0.42f, 0.58f, c); rim = stepf(0.42f, 0.58f, rim); float v = clampf((Y - 12.f) / 31.f, 0, 1), top = letter(X, Y - 1.1f, &w) < 0.5f ? 1 : 0; uint32_t hi = w ? 0xFFF0B0 : 0xE8FFFF, lo = w ? 0xFF7A10 : 0x18A8F0, fill = v < 0.5f ? mix_rgb(hi, lo, v * 0.9f) : mix_rgb(shade_rgb(lo, 0.55f), mix_rgb(lo, 0xFFFFFF, 0.35f), (v - 0.5f) * 2); if (top) fill = mix_rgb(fill, 0xFFFFFF, 0.6f);
        uint32_t col = mix_rgb(mix_rgb(lo, 0, 0.2f), 0x0A1020, rim); col = mix_rgb(col, fill, c); float a = fmaxf(rim, glow * 0.75f); px[4 * x] = (uint8_t)(col >> 16); px[4 * x + 1] = (uint8_t)(col >> 8); px[4 * x + 2] = (uint8_t)col; px[4 * x + 3] = (uint8_t)(255 * clampf(a, 0, 1));
    }
}
void ui_logo(uint8_t *px, int w, int h) { (void)w; s_lw = 0; for (const char *t = "SPACE KARTING"; *t; t++) s_lw += (float)F_LARGE.g[*t - 32].adv; par_for(h, logo_row, px); }

void fmt_time(char *o, int n, float t) { if (t < 0) t = 0; int c = (int)(t * 100.f + 0.5f); snprintf(o, (size_t)n, "%d:%02d.%02d", c / 6000, (c / 100) % 60, c % 100); }
const char *place_name(int p) { static const char *const k[5] = { "", "1ST", "2ND", "3RD", "4TH" }; return p >= 1 && p <= 4 ? k[p] : ""; }
static uint32_t place_rgb(int p) { return p == 1 ? 0xFFD030 : p == 2 ? 0xD8E0EA : p == 3 ? 0xE89050 : 0xB0B8C4; }
static void arc(float x, float y, float r0, float r1, float a0, float a1, uint32_t c0, float al0, uint32_t c1, float al1) { float p[4][2] = { { x + r0 * cosf(a0), y + r0 * sinf(a0) }, { x + r1 * cosf(a0), y + r1 * sinf(a0) }, { x + r1 * cosf(a1), y + r1 * sinf(a1) }, { x + r0 * cosf(a1), y + r0 * sinf(a1) } }; solid((const float (*)[2])p, c0, al0, c1, al1); }

void hud_race(const hud_t *hu)
{
    const kart_t *k = &g_w.k[hu->view]; char b[48], t[16]; bool boost = k->boost_t > 0; static float lines, place_t; static int last_place; lines += ((boost ? 0.55f + 0.5f * k->boost_lv : clampf((k->v - 66.f) / 60.f, 0, 0.25f)) - lines) * 0.12f; if (last_place != k->place) { last_place = k->place; place_t = 1; } place_t *= 0.92f;
    /* speed lines from the middle outwards */
    if (lines > 0.03f) for (int i = 0; i < 44; i++) { float s = hu->t * 2.6f + (float)i * 0.377f, u = s - floorf(s), a = (float)i * 2.399f + floorf(s) * 1.7f, ca = cosf(a), sa = sinf(a), r0 = 175 + 260 * u * u, r1 = r0 + 40 + 190 * u, w = 0.8f + 2.8f * u, uv[4]; fx_cell(FX_STREAK, uv); fv_t *v = quad(T_FX); float al = lines * 0.55f * stepf(0, 0.25f, u) * stepf(1, 0.7f, u); uint32_t c = boost ? 0xA8ECFF : 0xFFFFFF; const float X = 320, Y = 225; corner(v, X + ca * r0 - sa * w, Y + sa * r0 + ca * w, uv[0], uv[1], c, al, 1); corner(v + 1, X + ca * r1 - sa * w * 2, Y + sa * r1 + ca * w * 2, uv[2], uv[1], c, al, 1); corner(v + 2, X + ca * r1 + sa * w * 2, Y + sa * r1 - ca * w * 2, uv[2], uv[3], c, al, 1); corner(v + 3, X + ca * r0 + sa * w, Y + sa * r0 - ca * w, uv[0], uv[3], c, al, 1); }
    /* darker corners; red when hit, blue when boosting */
    { uint32_t c = k->hit_t > 0 ? 0xB01010 : k->phase_t > 0 ? 0x2090A0 : 0; float a = k->hit_t > 0 ? 0.65f * k->hit_t : k->phase_t > 0 ? 0.45f : 0.30f; ui_grad(0, 0, 90, H, c, a, 0); ui_grad(W - 90, 0, 90, H, c, 0, a); }
    /* place */ ui_side(-1);
    ui_skew(14, 14, 118, 62, 12, 0x0A0F1A, 0.55f); ui_skew(14, 74, 118, 3, 1, place_rgb(k->place), 0.95f); snprintf(b, sizeof b, "%d", k->place); float z = 64 * (1 + 0.5f * place_t); ui_text(50, 42 - z * 0.52f, z, b, place_rgb(k->place), 1, 0, true); ui_text(72, 20, 22, place_name(k->place) + 1, place_rgb(k->place), 1, -1, true); snprintf(b, sizeof b, "/ %d", g_w.nk); ui_text(74, 45, 20, b, 0xC8D0DC, 0.9f, -1, true);
    /* lap and times */ ui_side(1);
    int lap = k->lap < 0 ? 1 : k->lap + 1; if (lap > g_w.laps) lap = g_w.laps; ui_skew(W - 158, 14, 140, 74, -12, 0x0A0F1A, 0.55f); ui_skew(W - 158, 86, 140, 3, -1, 0x30D0FF, 0.9f); snprintf(b, sizeof b, "LAP %d/%d", lap, g_w.laps); ui_text(W - 26, 16, 26, b, 0xFFFFFF, 1, 1, true);
    float rt = k->done ? k->finish_t : g_w.race_t; fmt_time(t, sizeof t, g_w.state >= RS_RACE ? rt : 0); ui_text(W - 26, 41, 24, t, 0xE0F4FF, 1, 1, true); if (k->best_lap > 0) { fmt_time(t, sizeof t, k->best_lap); snprintf(b, sizeof b, "BEST %s", t); ui_text(W - 26, 67, 16, b, 0x90FFC0, 1, 1, true); } else if (k->lap >= 0) { fmt_time(t, sizeof t, g_w.race_t - k->lap_start); snprintf(b, sizeof b, "LAP %s", t); ui_text(W - 26, 67, 16, b, 0xB0BCCC, 1, 1, true); }
    /* the field along the lap */ ui_side(0);
    ui_skew(190, 24, 260, 5, 0, 0x0A0F1A, 0.6f); ui_skew(190, 26, 260, 1, 0, 0xC8D4E4, 0.55f); for (int i = 0; i < 6; i++) ui_rect(450 + 3 * (float)(i & 1), 20 + 2.2f * (float)i, 3, 2.2f, 0xFFFFFF, 0.9f);
    for (int n = 0; n <= g_w.nk; n++) { int i = n == g_w.nk ? hu->view : n; if (i == hu->view && n < g_w.nk) continue; const kart_t *q = &g_w.k[i]; float f = q->done ? 1.f : q->prog < 0 ? 0.f : kart_prog_lap(q), x = 190 + 258 * f, r = i == hu->view ? 7 : 5; ui_cell(x - r * 2, 26.5f - r * 2, r * 4, r * 4, FX_GLOW, k_drivers[q->kind].body, 0.8f, 1); if (i == hu->view) ui_cell(x - r - 2, 24.5f - r, 2 * r + 4, 2 * r + 4, FX_SPARK, 0xFFFFFF, 1, 0); ui_cell(x - r, 26.5f - r, 2 * r, 2 * r, FX_SPARK, k_drivers[q->kind].body, 1, 0); }
    /* speed: an arc of cells, the number inside */ ui_side(-1);
    { float cx = 82, cy = 408, v = clampf(k->v / V_MAX, 0, 1); ui_cell(cx - 78, cy - 78, 156, 156, FX_SMOKE, 0x05080E, 0.0f, 0); ui_cell(cx - 80, cy - 80, 160, 160, FX_GLOW, 0x04070C, 0.9f, 0); for (int i = 0; i < 30; i++) { float a = (140.f + 260.f * (float)i / 30.f) * RAD, u = (float)i / 30.f; bool on = u < v; uint32_t c = boost ? mix_rgb(0x30B0FF, 0xFFFFFF, u * 0.8f) : u < 0.60f ? mix_rgb(0x28C8FF, 0x70FFB0, u / 0.6f) : mix_rgb(0xFFD030, 0xFF4020, (u - 0.6f) / 0.4f); arc(cx, cy, 50, 62, a, a + 6.4f * RAD, on ? c : 0x8090A4, on ? 0.75f : 0.22f, on ? c : 0x8090A4, on ? 1.f : 0.30f); }
        snprintf(b, sizeof b, "%d", (int)(k->v * 3.6f + 0.5f)); ui_text(cx, cy - 23, 40, b, boost ? 0x90ECFF : 0xFFFFFF, 1, 0, true); ui_text(cx, cy + 16, 15, "km/h", 0xA8B4C4, 1, 0, true); if (k->rings > 1) { snprintf(b, sizeof b, "HOOPS x%d", k->rings); ui_text(cx, cy + 36, 17, b, 0x60F0FF, 1, 0, true); } }
    /* the bonuses: the picked one large */ ui_side(1);
    for (int i = 0, s = MAX_HELD - 1; s >= 0; s--, i++) { bool sel = s == k->sel && s < k->nheld, has = s < k->nheld; float w = sel ? 66 : 48, x = W - 24 - 58.f * (float)(i + 1) - (sel ? 6 : 0), y = H - 26 - w; uint32_t c = has ? item_rgb(k->held[s]) : 0x607080; ui_skew(x, y, w - 4, w, 6, 0x0A0F1A, has ? 0.62f : 0.35f); ui_skew(x - 1, y + w, w - 4, sel ? 4 : 2, 1, c, has ? 1 : 0.5f); if (has) { if (sel) ui_cell(x - 14, y - 14, w + 28, w + 28, FX_GLOW, c, 0.45f + 0.1f * sinf(hu->t * 5), 1); ui_icon(x + 2, y + 3, w - 6, k->held[s], sel ? 1 : 0.75f); } }
    if (k->nheld > 0) ui_text(W - 26, H - 24, 15, k_items[k->held[k->sel < k->nheld ? k->sel : 0]].name, 0xE8F0FA, 0.95f, 1, true);
    /* start, warnings, messages */ ui_side(0);
    if (g_w.state == RS_COUNT) { float q = -g_w.race_t, f = q - floorf(q); snprintf(b, sizeof b, "%d", (int)ceilf(q) < 1 ? 1 : (int)ceilf(q)); float s = 110 + 90 * f * f * f; ui_text(320, 165 - s * 0.5f, s, b, 0xFFE040, 0.35f + 0.65f * stepf(1, 0.7f, 1 - f + 0.7f), 0, true); } else if (g_w.state == RS_RACE && g_w.race_t < 1.1f && !k->done) { float s = 120 + 90 * g_w.race_t; ui_text(320, 165 - s * 0.5f, s, "GO!", 0x50FF80, stepf(1.1f, 0.6f, g_w.race_t), 0, true); }
    for (int n = 0; n < MAX_OBJ; n++) { const obj_t *o = &g_w.obj[n]; if (o->on && o->type == OB_SEEKER && o->target == hu->view) { float a = 0.5f + 0.5f * sinf(hu->t * 18); ui_skew(222, 52, 196, 24, 6, 0xC01010, 0.35f + 0.45f * a); ui_text(320, 53, 20, "SEEKER BEHIND YOU", 0xFFFFFF, 1, 0, true); break; } }
    if (k->phase_t > 0) ui_text(320, 82, 22, "PHASE", 0xB0FFF0, 1, 0, true); else if (k->stall_t > 0) ui_text(320, 82, 24, "ENGINE STALLED", 0xFFA020, 1, 0, true);
    if (hu->msg_t > 0) { float in = clampf((hu->msg_t0 - hu->msg_t) * 7, 0, 1), s = 34 + 26 * (1 - in); ui_text(320, 124 - s * 0.5f, s, hu->msg, hu->msg_col, fminf(in, clampf(hu->msg_t * 4, 0, 1)), 0, true); }
    if (hu->show_fps) { snprintf(b, sizeof b, "%.0f fps  %s  %d ms  %dk tri  %d calls", (double)hu->fps, k_size[g_size].name, hu->ms_draw, g_tris / 1000, g_calls); ui_text(320, H - 20, 14, b, 0x80FF80, 1, 0, false); }
}
static void logo(float y, float w, float a) { float h = w / 4; fv_t *v = quad(T_LOGO); float x = 320 - w * 0.5f; corner(v, x, y, 0, 0, 0xFFFFFF, a, 0); corner(v + 1, x + w, y, 1, 0, 0xFFFFFF, a, 0); corner(v + 2, x + w, y + h, 1, 1, 0xFFFFFF, a, 0); corner(v + 3, x, y + h, 0, 1, 0xFFFFFF, a, 0); }
void ui_title(float t, const char *r1, const char *r2)
{
    float in = stepf(0, 0.9f, t); ui_grad(0, 0, W, 200, 0x02040A, 0.42f, 0.42f); logo(26 - 30 * (1 - in), 560 + 60 * (1 - in), in); float g = 320 + 420 * (fmodf(t, 5.f) - 1.2f) / 1.2f; if (g < 640) ui_cell(g - 60, 40, 120, 110, FX_STAR, 0xFFFFFF, 0.4f, 1);
    ui_skew(526, 138, 58, 28, 6, 0xFF8018, 0.95f); ui_text(556, 138, 26, "HD", 0xFFFFFF, 1, 0, true);
    ui_grad(0, 372, W, 108, 0x02040A, 0.55f, 0.55f); if (fmodf(t, 1.2f) < 0.8f) ui_text(320, 384, 26, "PRESS A", 0xFFFFFF, 1, 0, true); ui_text(320, 416, 16, r1, 0x90FFC0, 1, 0, false); ui_text(320, 440, 15, r2, 0xB8C4D4, 1, 0, false);
}
int ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t)
{
    float in = stepf(0, 0.25f, t), x = -260 + 292 * in, rh = n > 12 ? 27 : n > 10 ? 29 : n > 9 ? 31 : 35, y = 92; ui_grad(0, 0, 400, H, 0x03060E, 0.82f, 0); ui_text(x, 34, 40, title, 0xFFFFFF, 1, -1, true); ui_skew(x - 2, 80, 250, 3, 1, 0x30D0FF, 1);
    for (int i = 0; i < n; i++) { bool on = i == sel; float yy = y + rh * (float)i, xx = x + (on ? 8 : 0); ui_skew(xx - 6, yy, 268, rh - 5, 7, on ? 0x1C8CD8 : 0x101828, on ? 0.85f : 0.60f); if (on) ui_skew(xx - 12, yy, 4, rh - 5, 7, 0xFFE040, 1); ui_text(xx + 10, yy + (rh - 5) * 0.5f - 11, 20, rows[i], on ? 0xFFFFFF : 0xC4D0E0, 1, -1, true); if (vals[i]) { ui_text(xx + 252, yy + (rh - 5) * 0.5f - 10, 18, vals[i], on ? 0xFFF0A0 : 0x90B8D8, 1, 1, true); } }
    ui_text(x, 452, 15, "A  choose     LEFT RIGHT  change     B  back", 0x98A8BC, 1, -1, false); return 0;
}
void ui_results(int human, bool lr, bool rr, float t)
{
    float in = stepf(0, 0.4f, t), x = 130 + 500 * (1 - in), y = 128; char b[48]; ui_rect(0, 0, W, H, 0x02040A, 0.35f * in); ui_text(320 + 500 * (1 - in), 74, 44, "RESULTS", 0xFFFFFF, 1, 0, true); int o[MAX_KARTS]; for (int i = 0; i < g_w.nk; i++) o[g_w.k[i].place - 1] = i;
    for (int r = 0; r < g_w.nk; r++) { const kart_t *k = &g_w.k[o[r]]; bool me = o[r] == human; float yy = y + 46 * (float)r; ui_skew(x, yy, 372, 40, 9, me ? 0x1C6CB0 : 0x0C1220, me ? 0.88f : 0.72f); ui_skew(x - 1, yy, 6, 40, 9, k_drivers[k->kind].body, 1); ui_text(x + 40, yy + 5, 28, place_name(r + 1), place_rgb(r + 1), 1, 0, true); ui_text(x + 84, yy + 7, 24, k_drivers[k->kind].name, me ? 0xFFF0A0 : 0xE0E8F2, 1, -1, true); if (k->done) fmt_time(b, sizeof b, k->finish_t); else snprintf(b, sizeof b, "--"); ui_text(x + 360, yy + 7, 24, b, 0xFFFFFF, 1, 1, true); }
    if ((rr || lr) && fmodf(t, 0.6f) < 0.42f) ui_text(320, 330, 26, rr ? "NEW RACE RECORD" : "NEW LAP RECORD", 0x60FF90, 1, 0, true); if (t > 2) ui_text(320, 372, 22, "PRESS A", 0xFFFFFF, 1, 0, true);
}

static void player(float x, float y, const net_player_t *p, bool me, bool host)
{
    const driver_def_t *D = &k_drivers[p->kind & 3]; ui_skew(x, y, 372, 36, 8, me ? 0x1C6CB0 : 0x0C1220, me ? 0.88f : 0.72f); ui_skew(x - 1, y, 6, 36, 8, D->body, 1);
    ui_text(x + 26, y + 6, 22, D->name, me ? 0xFFF0A0 : 0xE0E8F2, 1, -1, true); ui_text(x + 360, y + 8, 18, me ? host ? "YOU, HOST" : "YOU" : host ? "HOST" : "PLAYER", 0x90B8D8, 1, 1, true);
}
void ui_lobby(int *sel, float t, const hud_t *hu)
{
    static const char *const lev[3] = { "EASY", "NORMAL", "HARD" }; int role = net_role(); bool blink = fmodf(hu->t, 1.f) < 0.6f; char b[80]; const float x = 130; const char *foot = "B  back"; float in = stepf(0, 0.25f, t);
    ui_rect(0, 0, W, H, 0x02040A, 0.55f * in); ui_text(320, 34, 40, role == NR_HOST ? "YOUR RACE" : role == NR_SEARCH ? "JOIN A RACE" : "JOINED", 0xFFFFFF, 1, 0, true); ui_skew(195, 82, 250, 3, 1, 0x30D0FF, 1);
    if (role == NR_HOST) {
        const net_lobby_t *l = net_offered(); net_player_t pl[4]; int n = net_host_players(pl), ai = l->ai < MAX_KARTS - n ? l->ai : MAX_KARTS - n; snprintf(b, sizeof b, "%s     %d LAP%s     %s", k_tracks[l->track].name, l->laps, l->laps == 1 ? "" : "S", lev[l->level % 3]); ui_text(320, 96, 20, b, 0x90FFC0, 1, 0, true);
        for (int i = 0; i < n; i++) player(x, 134 + 42 * (float)i, &pl[i], i == 0, i == 0);
        snprintf(b, sizeof b, "+ %d COMPUTER DRIVER%s", ai, ai == 1 ? "" : "S"); ui_text(320, 310, 20, b, 0xC4D0E0, 1, 0, true); if (n > 1) ui_text(320, 352, 26, "A  START THE RACE", 0x60FF90, blink ? 1 : 0.6f, 0, true); else if (blink) ui_text(320, 352, 24, "WAITING FOR PLAYERS", 0xFFFFFF, 1, 0, true); foot = n > 1 ? "A  start     LEFT RIGHT  computer drivers     B  back" : "A  race alone     LEFT RIGHT  computer drivers     B  back";
    } else if (role == NR_SEARCH) {
        net_lobby_t l[NET_MAX_HOSTS]; int n = net_found(l, NET_MAX_HOSTS); if (*sel >= n) *sel = n ? n - 1 : 0; if (!n && blink) ui_text(320, 200, 24, "LOOKING FOR RACES", 0xFFFFFF, 1, 0, true);
        for (int i = 0; i < n; i++) { bool on = i == *sel; float y = 116 + 58 * (float)i; ui_skew(100, y, 432, 52, 9, on ? 0x1C8CD8 : 0x101828, on ? 0.85f : 0.65f); if (on) ui_skew(94, y, 4, 52, 9, 0xFFE040, 1); ui_text(122, y + 4, 22, k_drivers[l[i].pl[0].kind & 3].name, 0xFFFFFF, 1, -1, true); snprintf(b, sizeof b, "%s, %d LAP%s", k_tracks[l[i].track % k_ntracks].name, l[i].laps, l[i].laps == 1 ? "" : "S"); ui_text(122, y + 29, 16, b, 0xB8D0E8, 1, -1, true); snprintf(b, sizeof b, "%s%d / 4", l[i].racing ? "RACING  " : "", l[i].np); ui_text(518, y + 14, 20, b, l[i].racing ? 0xFFA040 : 0x90FFC0, 1, 1, true); }
        if (n) foot = "A  join     B  back";
    } else {
        const net_lobby_t *l = net_joined(); if (!l) { if (blink) ui_text(320, 200, 24, "ASKING THE HOST", 0xFFFFFF, 1, 0, true); }
        else { snprintf(b, sizeof b, "%s     %d LAP%s", k_tracks[l->track % k_ntracks].name, l->laps, l->laps == 1 ? "" : "S"); ui_text(320, 96, 20, b, 0x90FFC0, 1, 0, true); for (int i = 0; i < l->np; i++) player(x, 134 + 42 * (float)i, &l->pl[i], l->pl[i].id == net_my_id(), i == 0); if (blink) ui_text(320, 352, 22, l->racing ? "THEY ARE RACING: YOU ARE IN THE NEXT ONE" : "WAITING FOR THE HOST TO START", 0xFFFFFF, 1, 0, true); }
    }
    if (hu->msg_t > 0) ui_text(320, 396, 24, hu->msg, hu->msg_col, clampf(hu->msg_t * 4, 0, 1), 0, true); ui_text(320, 432, 15, foot, 0xB8C4D4, 1, 0, false); snprintf(b, sizeof b, "ESP-NOW     %s", net_status()); ui_text(320, 454, 14, b, 0x8090A4, 1, 0, false);
}
