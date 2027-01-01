/* Gorgewing HD: texts, the display in flight, menus. Pixels of 640 x 480, y down. */
#include "hd.h"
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
    static const char t[] = "GORGEWING"; float X = 0; for (int i = 0; t[i]; i++) { const cf_glyph_t *g = &F_LARGE.g[t[i] - 32]; if (x < X + (float)g->adv + 1 && x > X - 1 && g->w) { float u = x - X - (float)g->x - 0.5f, v = y - (float)g->y - 0.5f; int iu = (int)floorf(u), iv = (int)floorf(v); float fu = u - (float)iu, fv = v - (float)iv; float c = lerpf(lerpf((float)nib(&F_LARGE, g, iu, iv), (float)nib(&F_LARGE, g, iu + 1, iv), fu), lerpf((float)nib(&F_LARGE, g, iu, iv + 1), (float)nib(&F_LARGE, g, iu + 1, iv + 1), fu), fv) / 255.f; if (c > 0) { *which = i > 4; return c; } } X += (float)g->adv; } return 0;
}
static float s_lw;
static void logo_row(int y, void *ctx)
{
    uint8_t *px = (uint8_t *)ctx + y * 1024 * 4; const float k = s_lw / 940.f; for (int x = 0; x < 1024; x++) {
        float Y = ((float)y - 40.f) * k * 0.9f + 4, X = ((float)x - 42.f - (150.f - (float)y) * 0.22f) * k; uint32_t w = X > s_lw * 0.56f; float c = letter(X, Y, &w), rim = c, glow = 0; for (int i = 0; i < 16; i++) { float a = PI2 * (float)i / 16.f, r = letter(X + 2.1f * cosf(a), Y + 2.1f * sinf(a), &w), g; rim = fmaxf(rim, r); g = letter(X + 5.f * cosf(a), Y + 5.f * sinf(a), &w); glow += g / 16.f; }
        c = stepf(0.42f, 0.58f, c); rim = stepf(0.42f, 0.58f, rim); float v = clampf((Y - 12.f) / 31.f, 0, 1), top = letter(X, Y - 1.1f, &w) < 0.5f ? 1 : 0; uint32_t hi = w ? 0xF0FAFF : 0xFFE8A0, lo = w ? 0x4C90C8 : 0xE8641C, fill = v < 0.5f ? mix_rgb(hi, lo, v * 0.9f) : mix_rgb(shade_rgb(lo, 0.55f), mix_rgb(lo, 0xFFFFFF, 0.35f), (v - 0.5f) * 2); if (top) fill = mix_rgb(fill, 0xFFFFFF, 0.6f);
        uint32_t col = mix_rgb(mix_rgb(lo, 0, 0.2f), 0x0A1020, rim); col = mix_rgb(col, fill, c); float a = fmaxf(rim, glow * 0.75f); px[4 * x] = (uint8_t)(col >> 16); px[4 * x + 1] = (uint8_t)(col >> 8); px[4 * x + 2] = (uint8_t)col; px[4 * x + 3] = (uint8_t)(255 * clampf(a, 0, 1));
    }
}
void ui_logo(uint8_t *px, int w, int h) { (void)w; s_lw = 0; for (const char *t = "GORGEWING"; *t; t++) s_lw += (float)F_LARGE.g[*t - 32].adv; par_for(h, logo_row, px); }

static void logo(float y, float w, float a) { float h = w / 4; fv_t *v = quad(T_LOGO); float x = 320 - w * 0.5f; corner(v, x, y, 0, 0, 0xFFFFFF, a, 0); corner(v + 1, x + w, y, 1, 0, 0xFFFFFF, a, 0); corner(v + 2, x + w, y + h, 1, 1, 0xFFFFFF, a, 0); corner(v + 3, x, y + h, 0, 1, 0xFFFFFF, a, 0); }

float g_fps; bool g_show_fps; int g_ms_draw;
static uint32_t level_rgb(float v) { return v > 0.5f ? 0x50E088 : v > 0.25f ? 0xFFC030 : 0xFF4028; }
/* a row of cells that fills from the left */
static void cells(float x, float y, float w, float h, int n, float v, uint32_t c, bool blink) { float q = w / (float)n; for (int i = 0; i < n; i++) { bool on = (float)i + 0.5f < v * (float)n; ui_skew(x + q * (float)i, y, q - 2, h, 3, on ? c : 0x8090A4, on ? (blink ? 0.45f : 1.f) : 0.22f); } }
static void jet_icon(float x, float y, float s, uint32_t c, float a)       /* seen from above, nose up */
{
    const float body[4][2] = { { x, y - s }, { x + s * 0.16f, y - s * 0.4f }, { x + s * 0.16f, y + s * 0.9f }, { x, y + s * 0.9f } }, b2[4][2] = { { x, y - s }, { x, y + s * 0.9f }, { x - s * 0.16f, y + s * 0.9f }, { x - s * 0.16f, y - s * 0.4f } }; solid(body, c, a, c, a); solid(b2, c, a, c, a);
    for (int k = -1; k <= 1; k += 2) { float d = (float)k; const float w[4][2] = { { x + d * s * 0.1f, y - s * 0.25f }, { x + d * s * 0.95f, y + s * 0.42f }, { x + d * s * 0.95f, y + s * 0.62f }, { x + d * s * 0.1f, y + s * 0.5f } }, t[4][2] = { { x + d * s * 0.1f, y + s * 0.6f }, { x + d * s * 0.5f, y + s * 0.9f }, { x + d * s * 0.5f, y + s }, { x + d * s * 0.1f, y + s } }; solid(w, c, a, c, a); solid(t, c, a, c, a); }
}
static void brackets(float x, float y, float s, uint32_t c) { float l = s * 0.55f, w = 2; for (int i = 0; i < 4; i++) { float sx = i & 1 ? 1.f : -1.f, sy = i & 2 ? 1.f : -1.f, X = x + sx * s, Y = y + sy * s; ui_rect(sx > 0 ? X - l : X, Y - 1, l, w, c, 1); ui_rect(X - 1, sy > 0 ? Y - l : Y, w, l, c, 1); } }
void hud_play(float dt)
{
    const jet_t *j = &g_jet; char b[64]; static float shown; shown += ((float)g_score - shown) * fminf(1, dt * 9); if (fabsf(shown - (float)g_score) < 6 || shown > (float)g_score) shown = (float)g_score;
    /* darker sides; red when hit */
    { uint32_t c = g_hurt_t > 0 ? 0xC01408 : 0; float a = g_hurt_t > 0 ? fminf(0.8f, 0.35f + g_hurt_t * 1.5f) : 0.24f; ui_grad(0, 0, 90, H, c, a, 0); ui_grad(W - 90, 0, 90, H, c, 0, a); }
    float sx, sy, dep;
    if (j->alive && g_state == ST_PLAY) {
        float f[3]; jet_fwd(f); const float p[3] = { j->x + f[0] * 150.f, j->y + f[1] * 150.f, j->z + f[2] * 150.f }; if (render_project(p, &sx, &sy, &dep)) ui_cell(sx - 21, sy - 21, 42, 42, FX_CROSS, 0x70FF90, 0.9f, 0.5f);
        if (g_lock >= 0) { const ent_t *e = &g_ent[g_lock]; const float q[3] = { e->x, e->y, e->z }; if (render_project(q, &sx, &sy, &dep)) { float s = clampf(FOCAL * k_erad[e->type] * 1.5f / dep, 11, 68); uint32_t c = j->msl > 0 ? (fmodf(g_t, 0.25f) < 0.125f ? 0xFF3020 : 0xFFD040) : 0x9098A0; if (sx > s - ui_edge() && sx < W - s + ui_edge() && sy > s && sy < H - s) { brackets(sx, sy, s, c); if (j->msl > 0) ui_text(sx, sy + s + 2, 15, "LOCK", c, 1, 0, true); } } }
    }
    for (int i = 0; i < MAX_POP; i++) if (g_pop[i].t > 0 && render_project(g_pop[i].p, &sx, &sy, &dep) && sx > 30 - ui_edge() && sx < W - 30 + ui_edge() && sy > 60 && sy < H - 60) { snprintf(b, sizeof b, "+%d", g_pop[i].val); ui_text(sx, sy - 24, 22, b, 0xFFE040, clampf(g_pop[i].t * 2, 0, 1), 0, true); }
    /* score, best, lives, hull */ ui_side(-1);
    ui_skew(14, 12, 168, 50, 10, 0x0A0F1A, 0.55f); ui_skew(13, 61, 168, 3, 1, 0xFF8C28, 0.95f); ui_text(32, 14, 14, "SCORE", 0xB8C4D4, 1, -1, true); snprintf(b, sizeof b, "%06d", (int)(shown + 0.5f)); ui_text(28, 26, 32, b, 0xFFFFFF, 1, -1, true);
    ui_side(0); snprintf(b, sizeof b, "BEST %06d", g_score > g_hi ? g_score : g_hi); ui_text(320, 14, 17, b, g_score > g_hi && g_score > 0 ? 0x70FFA0 : 0xA8E0C8, 1, 0, true); snprintf(b, sizeof b, "SECTOR %d", g_sector); ui_text(320, 33, 15, b, 0xC0CAD8, 1, 0, true);
    ui_side(1); ui_skew(W - 182, 12, 168, 50, -10, 0x0A0F1A, 0.55f); ui_skew(W - 182, 61, 168, 3, -1, 0x4C9CE0, 0.95f); for (int i = 0; i < j->lives && i < 5; i++) jet_icon((float)(W - 38 - i * 25), 27, 11, 0xFFD060, 1); { float h = clampf(j->hull / 100.f, 0, 1); ui_text(W - 168, 41, 13, "HULL", 0xB8C4D4, 1, -1, true); cells(W - 130, 45, 104, 9, 20, h, level_rgb(h), h <= 0.25f && fmodf(g_t, 0.4f) < 0.2f); }
    /* fuel, throttle, speed */ ui_side(-1);
    { float f = clampf(j->fuel / 100.f, 0, 1); bool low = j->fuel < 20.f, bl = low && fmodf(g_t, 0.5f) < 0.25f; ui_skew(14, H - 66, 218, 52, 10, 0x0A0F1A, 0.55f); ui_text(28, H - 61, 14, "FUEL", bl ? 0xFF4028 : 0xB8C4D4, 1, -1, true); cells(76, H - 59, 116, 11, 22, f, j->fuel > 50 ? 0x50E088 : low ? 0xFF4028 : 0xFFC030, bl); snprintf(b, sizeof b, "%d", (int)(j->fuel + 0.5f)); ui_text(224, H - 62, 15, b, low ? 0xFF6040 : 0xFFFFFF, 1, 1, true);
      ui_text(24, H - 38, 14, "POWER", 0xB8C4D4, 1, -1, true); cells(76, H - 36, 116, 11, 22, j->thr, j->thr > 0.8f ? 0xFF9030 : 0x48B4FF, false); snprintf(b, sizeof b, "%d", (int)(j->thr * 100 + 0.5f)); ui_text(222, H - 39, 15, b, 0xFFFFFF, 1, 1, true); }
    ui_side(0); ui_grad(250, H - 42, 70, 28, 0x0A0F1A, 0, 0.5f); ui_grad(320, H - 42, 70, 28, 0x0A0F1A, 0.5f, 0); snprintf(b, sizeof b, "%d km/h", (int)(j->v * 3.6f + 0.5f)); ui_text(320, H - 43, 20, b, 0xFFFFFF, 1, 0, true); snprintf(b, sizeof b, "HEIGHT %d m", (int)(j->y + 0.5f)); ui_text(320, H - 22, 13, b, 0xB8C4D4, 1, 0, true);
    /* missiles */ ui_side(1);
    ui_skew(W - 212, H - 66, 198, 52, -10, 0x0A0F1A, 0.55f); ui_text(W - 26, H - 61, 14, "MISSILES", 0xB8C4D4, 1, 1, true); for (int i = 0; i < MSL_MAX; i++) { bool on = i < j->msl; float x = (float)(W - 64 - i * 16), y = H - 42; uint32_t c = on ? 0xE8EEF4 : 0x8090A4; float a = on ? 1 : 0.25f; ui_rect(x, y + 5, 5, 17, c, a); ui_rect(x + 1, y, 3, 5, on ? 0xFF4028 : c, a); ui_rect(x - 2, y + 17, 9, 4, c, a); } snprintf(b, sizeof b, "%d", j->msl); ui_text(W - 28, H - 46, 26, b, j->msl ? 0xFFFFFF : 0xFF4028, 1, 1, true);
    /* warnings and messages */ ui_side(0);
    if (g_state == ST_PLAY && j->y > CEIL - 1.f && fmodf(g_t, 0.66f) < 0.33f) ui_text(320, 74, 20, "CEILING", 0xFFA020, 1, 0, true);
    if (g_state == ST_PLAY && j->fuel < 20.f && j->fuel > 0 && g_msg_t <= 0 && fmodf(g_t, 1.f) < 0.5f) ui_text(320, 102, 34, "LOW FUEL", 0xFF4028, 1, 0, true);
    if (g_msg_t > 0) { float in = clampf((1.8f - g_msg_t) * 7, 0, 1), s = 32 + 24 * (1 - in); ui_text(320, 118 - s * 0.5f, s, g_msg, g_msg_col, fminf(in, clampf(g_msg_t * 3, 0, 1)), 0, true); }
    if (g_show_fps) { snprintf(b, sizeof b, "%.0f fps  %s  %d ms  %dk tri", (double)g_fps, k_size[g_size].name, g_ms_draw, g_tris / 1000); ui_text(320, H - 58, 13, b, 0x80FF80, 1, 0, false); }
}
void ui_title(float t)
{
    char b[80]; float in = stepf(0, 0.9f, t); ui_grad(0, 0, W, 196, 0x04060A, 0.38f, 0.38f); logo(24 - 30 * (1 - in), 560 + 60 * (1 - in), in); float g = 320 + 420 * (fmodf(t, 5.f) - 1.2f) / 1.2f; if (g < 640) ui_cell(g - 60, 38, 120, 110, FX_STAR, 0xFFFFFF, 0.4f, 1);
    ui_skew(526, 140, 58, 28, 6, 0xE8641C, 0.95f); ui_text(556, 140, 26, "HD", 0xFFFFFF, 1, 0, true); ui_text(300, 146, 19, "A JET FIGHTER RUN DOWN THE CANYON", 0xFFD890, in, 0, true);
    ui_grad(0, 344, W, 136, 0x04060A, 0.55f, 0.55f); if (fmodf(t, 1.2f) < 0.8f) ui_text(320, 354, 26, "PRESS A TO FLY", 0xFFFFFF, 1, 0, true); snprintf(b, sizeof b, "BEST SCORE  %06d      LONGEST FLIGHT  %d.%d km", g_hi, g_best_dist / 1000, g_best_dist % 1000 / 100); ui_text(320, 388, 16, b, 0x90FFC0, 1, 0, false);
    ui_text(320, 414, 15, "STICK steer and climb     R2 faster     L2 slower     A cannon     B missile", 0xC4D0DE, 1, 0, false); ui_text(320, 436, 15, "Fly into the green balloons: they are your fuel", 0x80F0A0, 1, 0, false); ui_text(320, 457, 14, "START settings", 0x98A8BC, 1, 0, false);
}
void ui_over(float t)
{
    char b[80]; float in = stepf(0, 0.4f, t), o = 420 * (1 - in); ui_rect(0, 0, W, H, 0x04060A, 0.35f * in); ui_skew(130 + o, 116, 380, 214, 24, 0x0A0F1A, 0.80f); ui_skew(128 + o, 330, 380, 4, 1, g_over_fuel ? 0xFFA020 : 0xFF4028, 1);
    ui_text(326 + o, 124, 46, g_over_fuel ? "OUT OF FUEL" : "GAME OVER", g_over_fuel ? 0xFFA020 : 0xFF4028, 1, 0, true); snprintf(b, sizeof b, "%06d", g_score); ui_text(322 + o, 176, 52, b, 0xFFFFFF, 1, 0, true); snprintf(b, sizeof b, "FLOWN %d.%d km     SECTOR %d", (int)g_dist / 1000, (int)g_dist % 1000 / 100, g_sector); ui_text(320 + o, 238, 19, b, 0xC4D0DE, 1, 0, true);
    snprintf(b, sizeof b, "BEST SCORE %06d", g_hi); ui_text(320 + o, 264, 19, b, 0x90FFC0, 1, 0, true); if (g_new_hi && fmodf(t, 0.6f) < 0.42f) ui_text(320 + o, 292, 28, "NEW BEST SCORE", 0x60FF90, 1, 0, true); if (t > 2) ui_text(320, 346, 22, "PRESS A", 0xFFFFFF, 1, 0, true);
}
void ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t)
{
    float in = stepf(0, 0.25f, t), x = -260 + 292 * in, rh = 37, y = 100; ui_grad(0, 0, 420, H, 0x05070C, 0.85f, 0); ui_text(x, 36, 42, title, 0xFFFFFF, 1, -1, true); ui_skew(x - 2, 86, 250, 3, 1, 0xFF8C28, 1);
    for (int i = 0; i < n; i++) { bool on = i == sel; float yy = y + rh * (float)i, xx = x + (on ? 8 : 0); ui_skew(xx - 6, yy, 280, rh - 5, 7, on ? 0xC85818 : 0x141A24, on ? 0.90f : 0.62f); if (on) ui_skew(xx - 12, yy, 4, rh - 5, 7, 0xFFE040, 1); ui_text(xx + 10, yy + (rh - 5) * 0.5f - 11, 20, rows[i], on ? 0xFFFFFF : 0xC4D0E0, 1, -1, true); if (vals[i]) ui_text(xx + 264, yy + (rh - 5) * 0.5f - 10, 18, vals[i], on ? 0xFFF0A0 : 0xE0B080, 1, 1, true); }
    ui_text(x, 452, 15, "A  choose     LEFT RIGHT  change     B  back", 0x98A8BC, 1, -1, false);
}
