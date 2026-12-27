/* Space Karting HD: the canyon. 128 pieces of 32 m, each in three finenesses that pass into each other; the light of the sun is worked out once per corner. */
#include "hd.h"
#include <stdlib.h>

#define ROWS 16                                        /* up a wall, and two more over the edge */
typedef struct { mesh_t rock[3], sand[3], metal, neon, water; float zc; } chunk_t;
static chunk_t s_c[NCH]; static float s_river[NCH + 1];

/* ── shapes ── */
#define LN(m) ((int)(LOOP_L / (m)))                    /* noise that fits the lap */
static float bump(float x, float y, int side)
{
    uint32_t s = side < 0 ? 200 : 300; float q = noise2(x / 64, 0.5f, LN(64), 1, s + 1), w = noise2(x / 32, y / 26, LN(32), 64, s), g = 1.f - fabsf(noise2(x / 16 + 0.25f * w, y / 60 + 3, LN(16), 64, s + 2)), l = noise2(x / 128, (y + 5.f * q) / 6.5f, LN(128), 64, 250), d = noise2(x / 4, y / 3, LN(4), 64, s + 3);
    float b = 1.7f + 2.3f * w + 3.4f * g * g * g * g + 1.9f * stepf(-0.12f, 0.12f, l) + 0.55f * d + 1.4f * noise2(x / 8, y / 9, LN(8), 64, s + 4);
    return fmaxf(b, 0.1f) * (0.12f + 0.88f * stepf(0, 7, y));
}
static float rim(float x, int side) { return RIM + 4 + 13.f * noise2(x / 64, 0.5f, LN(64), 1, side < 0 ? 210 : 310) + 6.f * noise2(x / 16, 0.5f, LN(16), 1, side < 0 ? 211 : 311); }
static float river_c(float x) { return 9.f * sinf(x * PI2 * 9.f / LOOP_L) + 4.f * sinf(x * PI2 * 23.f / LOOP_L); }
static float river_w(float x) { return 4.6f + 1.6f * sinf(x * PI2 * 31.f / LOOP_L); }
static float river_k(float x) { float q = wrap_pos(x) / CH_LEN; int c = (int)q; return lerpf(s_river[c % NCH], s_river[c % NCH + 1], q - (float)c); }
static float floor_y(float x, float lat, float hw)
{
    float k = river_k(x), d = fabsf(lat - river_c(x)), w = river_w(x), n = noise2(x / 8, lat / 7 + 50, LN(8), 128, 401), y = 0.10f * n;
    y -= 1.25f * k * (1.f - stepf(w * 0.55f, w + 1.6f, d + 0.45f * n)); y += (1.0f + 0.9f * noise2(x / 16, lat / 9 + 50, LN(16), 128, 402)) * stepf(hw - 5.f, hw + 1.2f, fabsf(lat)); return y;
}
/* the wall of an open piece or of a tunnel's mouth, v = 0 at the bottom .. 1 at the top, then over the edge */
typedef struct { int c, side; float x0; } at_t;
static void wall_f(float u, float v, const at_t *a, float p[3])
{
    float x = a->x0 + u * CH_LEN, w, lean = LEAN, top = rim(x, a->side), y, out = 0, k = 1; bool mouth = g_tr.chunk_kind[a->c] == CK_MOUTH; trk_canyon(x, NULL, &w, NULL, NULL);
    if (mouth) { float t; float xm = clampf(x, (float)a->c * CH_LEN + 0.01f, (float)a->c * CH_LEN + CH_LEN - 0.01f); trk_bell(xm, &w, &lean, &t); float s = stepf(0, 1, u); k = 1 - s; if (k < 0.02f) k = 0.02f; top = lerpf(top, t + 0.3f, stepf(0, 0.12f, u)); }
    float vv = v; if (vv > 1) { out = vv - 1; vv = 1; } y = top * (0.35f * vv + 0.65f * vv * vv) ; if (vv < 1) y = lerpf(y, top * vv, 0.55f);
    float lat = w + y * lean + bump(x, y, a->side) * k; if (out > 0) { lat += out * out * 34.f + out * 3.f; y += 1.5f * out + 3.f * out * noise2(x / 32, 0.5f, LN(32), 1, 77); }
    p[0] = x; p[1] = y - (v <= 0 ? 0.6f : 0); p[2] = trk_z(x, (float)a->side * lat);
}
static void roof_f(float u, float v, const at_t *a, float p[3])      /* a mouth's ceiling, v across */
{
    float x = a->x0 + u * CH_LEN, w, lean, t, s = stepf(0, 1, u), q = v * 2 - 1; trk_bell(clampf(x, (float)a->c * CH_LEN + 0.01f, (float)(a->c + 1) * CH_LEN - 0.01f), &w, &lean, &t);
    p[0] = x; p[1] = t + (1 - s) * (5.f * (1 - q * q) + 2.f * noise2(x / 8, q * 3 + 9, LN(8), 64, 78)); p[2] = trk_z(x, q * (w + lean * t + 0.5f + 5.f * (1 - s)));
}
static void face_f(float u, float v, const at_t *a, float p[3])       /* the rock over a mouth; u across, v up */
{
    float q = u * 2 - 1, r[3], hw; at_t b = *a; roof_f(0, u, &b, r); trk_canyon(a->x0, NULL, &hw, NULL, NULL); float top = rim(a->x0, q < 0 ? -1 : 1) + 8.f * (1 - q * q), y = lerpf(r[1] - 0.2f, top, v);
    p[0] = a->x0 - 0.2f + (v > 0.05f ? 1.f : 0.f) * (1.6f * noise2(q * 5 + 9, y / 9, 64, 64, 79) + 1.4f * stepf(-0.1f, 0.1f, noise2(0.5f, y / 6.5f, 1, 64, 250)) + 5.f * v * v); p[1] = y; p[2] = trk_z(a->x0, q * (hw + y * LEAN + 7.f));
}
static const arch_t *s_arch;
static void arch_f(float u, float v, const at_t *a, float p[3])       /* u across the canyon, v around the stone */
{
    float q = (u * 2 - 1) * 1.35f, e = clampf(q, -1.08f, 1.08f), an = v * PI2, c = cosf(an), s = sinf(an), yb = arch_yb(q), yt = 41.f + 4.f * (1 - e * e) + 5.f * e * e * e * e, m = (yb + yt) * 0.5f, h = (yt - yb) * 0.5f, x = s_arch->x + c * (3.6f + 1.2f * noise2(q * 5 + 9, s * 2 + 9, 64, 64, 81) + 3.f * e * e * e * e); (void)a;
    p[0] = x; p[1] = m + s * h + fmaxf(s, 0) * 1.6f * noise2(q * 6 + 20, c * 2 + 9, 64, 64, 82); p[2] = trk_z(s_arch->x, q * (ARCH_SPAN(s_arch->hw) + 1.f));
}

/* ── the sun ── */
float sun_at(float x, float y, float z)
{
    float open = 9, sl = 1; int k0 = g_tr.chunk_kind[(int)(wrap_pos(x) / CH_LEN) % NCH]; if (k0 == CK_TUBE) return 0;
    for (float s = 1.f; s < 130.f; s += sl) {
        float X = x + g_sun[0] * s, Y = y + g_sun[1] * s, Z = z + g_sun[2] * s, hw; if (Y > RIM + 14) break; sl = fminf(sl * 1.12f, 5.f);
        int c = (int)(wrap_pos(X) / CH_LEN) % NCH; if (g_tr.chunk_kind[c] != CK_OPEN) { float w, l, t; trk_bell(wrap_pos(X), &w, &l, &t); if (Y > t || g_tr.chunk_kind[c] == CK_TUBE) return 0; }
        float lat = fabsf(trk_lat(X, Z, &hw)), top = rim(X, Z > 0 ? 1 : -1); if (Y > top) continue;
        open = fminf(open, (hw + Y * LEAN + 2.2f + 3.5f * expf(-s * 0.2f) - lat) / (0.6f + s * 0.035f));
        for (int i = 0; i < g_tr.narch; i++) { const arch_t *a = &g_tr.arch[i]; float dx = fabsf(wrapx(a->x - X)); if (dx > 6) continue; float q = lat / ARCH_SPAN(a->hw), yb = arch_yb(q), d = fmaxf(dx - 3.6f, fmaxf(yb - Y, Y - 45.f)); open = fminf(open, d / (0.3f + s * 0.03f)); }
        if (open < -1) return 0;
    }
    return stepf(-0.9f, 0.9f, open);
}
float tunnel_k(float x)
{
    float k = 0; x = wrap_pos(x); for (int i = 0; i < g_tr.ntun; i++) { float m = (g_tr.tun[i].x0 + g_tr.tun[i].x1) * 0.5f, h = (g_tr.tun[i].x1 - g_tr.tun[i].x0) * 0.5f; k = fmaxf(k, stepf(-14, 10, h - fabsf(wrapx(x - m)))); } return k;
}

/* ── building ── */
typedef struct { wv_t *v; uint16_t *ix; int nv, ni; } wb_t;
static __thread wb_t *B;
static void b_clear(void) { B->nv = B->ni = 0; }
static wv_t *vert(void) { wv_t *v = &B->v[B->nv++]; memset(v->q, 0, sizeof v->q); return v; }
/* what has no coarser self stays as it is */
static void still(int a) { for (; a < B->nv; a++) { memcpy(B->v[a].qn, B->v[a].n, 4); memcpy(B->v[a].qc, B->v[a].c, 4); } }
/* where each corner of a grid lies in the grid of half as many: on that one's corners, edges or diagonal */
static void morph(int b0, int nu, int nv)
{
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        int a = i & 1, b = j & 1, w = nv + 1; wv_t *v = B->v + b0 + i * w + j; const wv_t *p = v - a * w - b, *q = v + a * w + b;
        for (int k = 0; k < 3; k++) v->q[k] = (int16_t)lrintf(clampf(((p->p[k] + q->p[k]) * 0.5f - v->p[k]) * 256, -32000, 32000)); for (int k = 0; k < 4; k++) { v->qn[k] = (int8_t)((p->n[k] + q->n[k]) / 2); v->qc[k] = (uint8_t)((p->c[k] + q->c[k]) / 2); }
    }
}
static void quad(int a, int b, int c, int d) { uint16_t *i = B->ix + B->ni; i[0] = (uint16_t)a; i[1] = (uint16_t)b; i[2] = (uint16_t)c; i[3] = (uint16_t)a; i[4] = (uint16_t)c; i[5] = (uint16_t)d; B->ni += 6; }
static void set_n(wv_t *v, const float n[3], float open) { float l = 127.f / (sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f); for (int k = 0; k < 3; k++) v->n[k] = (int8_t)lrintf(n[k] * l); v->n[3] = (int8_t)(127.f * clampf(open, 0, 1)); }
static void set_c(wv_t *v, uint32_t c, float sun) { v->c[0] = (uint8_t)(c >> 16); v->c[1] = (uint8_t)(c >> 8); v->c[2] = (uint8_t)c; v->c[3] = (uint8_t)(255.f * clampf(sun, 0, 1)); }
typedef void (*shape_t)(float, float, const at_t *, float *);
static uint32_t rock_rgb(float x, float y) { float f = clampf((y + 7.f * noise2(x / 128, 0.5f, LN(128), 1, 501) + 2.5f * noise2(x / 32, y / 14, LN(32), 64, 502)) / 13.f, 0, 4.99f); int i = (int)f; return mix_rgb(g_trk->band[i], g_trk->band[i + 1], stepf(0.35f, 0.65f, f - (float)i)); }
/* a grid over a shape; the side that shows: sg. Stone colours, sun, how open to the sky */
static void sheet(shape_t f, const at_t *a, int nu, int nv, float v1, float sg, float open, bool wrap)
{
    int b0 = B->nv; float org = (float)a->c * CH_LEN;
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float u = (float)i / (float)nu, v = v1 * (float)j / (float)nv, p[3], q[3], r[3], n[3]; const float e = 0.012f; f(u, v, a, p); f(u + e, v, a, q); f(u, v + e, a, r); float q2[3], r2[3]; f(u - e, v, a, q2); f(u, v - e, a, r2); (void)wrap;
        for (int k = 0; k < 3; k++) { q[k] -= q2[k]; r[k] -= r2[k]; } n[0] = sg * (q[1] * r[2] - q[2] * r[1]); n[1] = sg * (q[2] * r[0] - q[0] * r[2]); n[2] = sg * (q[0] * r[1] - q[1] * r[0]);
        wv_t *w = vert(); w->p[0] = p[0] - org; w->p[1] = p[1]; w->p[2] = p[2]; float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f; set_n(w, n, open * (0.42f + 0.58f * stepf(-4, 46, p[1]))); (void)l;
        float ls = n[0] * g_sun[0] + n[1] * g_sun[1] + n[2] * g_sun[2]; float t = (float)((a->c & 3) * 32); if (fabsf(n[0]) > 0.75f * l) { w->t[0] = p[2]; } else w->t[0] = t + p[0] - org; w->t[1] = p[1];
        set_c(w, rock_rgb(p[0], p[1]), ls > 0 ? sun_at(p[0], p[1], p[2]) : 0);
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = b0 + i * (nv + 1) + j; if (sg > 0) quad(k, k + nv + 1, k + nv + 2, k + 1); else quad(k, k + 1, k + nv + 2, k + nv + 1); }
    still(b0); if (!(nu & 1) && !(nv & 1)) morph(b0, nu, nv);
}
/* edges of a piece hang back a little, so that no gap shows between a fine and a coarse one */
static void skirts(int b0, int nu, int nv, float side)
{
    for (int e = 0; e < 2; e++) { int s = B->nv, i = e ? nu : 0; for (int j = 0; j <= nv; j++) { wv_t *w = vert(); *w = B->v[b0 + i * (nv + 1) + j]; w->p[0] += e ? 0.4f : -0.4f; if (side != 0) w->p[2] += side * 4.5f; else w->p[1] -= 0.8f; } for (int j = 0; j < nv; j++) { int a = b0 + i * (nv + 1) + j; quad(a, s + j, s + j + 1, a + 1); quad(a, a + 1, s + j + 1, s + j); } }
}
static void stone(int c, float x, float lat, float r, int nu, int nv, uint32_t seed)
{
    int b0 = B->nv; float cz = trk_z(x, lat), sun = sun_at(x, r * 1.2f, cz), org = (float)c * CH_LEN; (void)seed;
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float a = PI_F * ((float)i / (float)nu - 0.5f), b = PI2 * (float)(j % nv) / (float)nv, d[3] = { cosf(a) * cosf(b), sinf(a), cosf(a) * sinf(b) }, k = r * (1.f + 0.45f * noise2(d[0] * 1.7f + 30, d[1] * 1.7f + d[2] * 1.3f + 30, 64, 64, seed)); wv_t *w = vert();
        w->p[0] = x - org + d[0] * k * 1.2f; w->p[1] = d[1] * k * 0.8f + r * 0.25f; w->p[2] = cz + d[2] * k; set_n(w, d, 0.35f + 0.3f * (d[1] + 1)); w->t[0] = w->p[0] + w->p[2]; w->t[1] = w->p[1] + d[0]; set_c(w, mix_rgb(g_trk->scree[0], g_trk->band[seed % 6], 0.5f), sun);
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = b0 + i * (nv + 1) + j; quad(k, k + nv + 1, k + nv + 2, k + 1); }
    still(b0); if (nu == 4 && r < 1.3f) for (int k = b0; k < B->nv; k++) { wv_t *w = B->v + k; w->q[0] = (int16_t)((x - org - w->p[0]) * 256); w->q[1] = (int16_t)((-0.3f - w->p[1]) * 256); w->q[2] = (int16_t)((cz - w->p[2]) * 256); }      /* pebbles sink into the sand */
}
/* the ground */
static void ground(int c, int nu, int nv)
{
    int b0 = B->nv; float x0 = (float)c * CH_LEN; bool open = g_tr.chunk_kind[c] == CK_OPEN;
    for (int i = 0; i <= nu; i++) {
        float x = x0 + CH_LEN * (float)i / (float)nu, hw, w, lean, top; trk_canyon(x, NULL, &hw, NULL, NULL); w = hw; if (!open) { trk_bell(clampf(x, x0 + 0.01f, x0 + CH_LEN - 0.01f), &w, &lean, &top); }
        for (int j = 0; j <= nv; j++) {
            float lat = (w + 2.5f) * (2.f * (float)j / (float)nv - 1), rc = river_c(x), rk = river_k(x), t = (float)j / (float)nv; if (rk > 0) { /* more corners at the banks */ float q = (t * 2 - 1), pull = expf(-(q * (w + 2.5f) - rc) * (q * (w + 2.5f) - rc) / 260.f) * 0.32f * rk; lat = lerpf(lat, rc, pull); }
            float y = floor_y(x, lat, w), n[3] = { floor_y(x - 0.5f, lat, w) - floor_y(x + 0.5f, lat, w), 1, floor_y(x, lat - 0.5f, w) - floor_y(x, lat + 0.5f, w) }, z = trk_z(x, lat); wv_t *v = vert(); v->p[0] = x - x0; v->p[1] = y; v->p[2] = z;
            float k = stepf(w - 7, w, fabsf(lat) + 3.f * noise2(x / 8, lat / 6 + 50, LN(8), 128, 403)), wet = rk * stepf(-0.02f, -0.35f, y), nn = noise2(x / 32, lat / 20 + 50, LN(32), 128, 404); uint32_t col = mix_rgb(mix_rgb(g_trk->sand[0], g_trk->sand[1], 0.5f + nn), g_trk->scree[0], k); col = mix_rgb(col, shade_rgb(g_trk->sand[1], 0.45f), wet);
            set_n(v, n, 0.80f - 0.42f * stepf(w - 9, w + 1, fabsf(lat))); v->t[0] = (float)((c & 3) * 32) + x - x0; v->t[1] = z; set_c(v, col, sun_at(x, y + 0.2f, z));
        }
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = b0 + i * (nv + 1) + j; quad(k, k + 1, k + nv + 2, k + nv + 1); }
    still(b0); if (!(nu & 1)) morph(b0, nu, nv); skirts(b0, nu, nv, 0);
}
static void river(int c)
{
    int nu = 12, nv = 4; float x0 = (float)c * CH_LEN; if (g_tr.chunk_kind[c] != CK_OPEN || (s_river[c] <= 0 && s_river[c + 1] <= 0)) return;
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float x = x0 + CH_LEN * (float)i / (float)nu, hw, rc = river_c(x), w = river_w(x) + 2.f, lat = rc + w * (2.f * (float)j / (float)nv - 1), z = trk_z(x, lat); trk_canyon(x, NULL, &hw, NULL, NULL); wv_t *v = vert(); v->p[0] = x - x0; v->p[1] = -0.30f; v->p[2] = z; const float n[3] = { 0, 1, 0 }; set_n(v, n, 1);
        v->t[0] = ((float)((c & 3) * 32) + x - x0) / 8.f; v->t[1] = z / 8.f; float s = sun_at(x, 0, z), d = stepf(0.02f, 0.45f, -0.30f - floor_y(x, lat, hw)) * 0.93f; if (j == 0 || j == nv) d = 0; set_c(v, (uint32_t)(255 * s) << 16, d);
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = i * (nv + 1) + j; quad(k, k + 1, k + nv + 2, k + nv + 1); }
}
/* a tunnel: its walls and roof, frames every 8 m, a deck; light of the two neon lines and of daylight worked in */
static const float k_prof[6][2] = { { -14.05f, -0.1f }, { -14.05f, 16.4f }, { -11.6f, 19.05f }, { 11.6f, 19.05f }, { 14.05f, 16.4f }, { 14.05f, -0.1f } };
static void tun_v(int c, float x, float lat, float y, const float n[3], float tu, float tv, float bright, uint32_t base)
{
    wv_t *v = vert(); v->p[0] = x; v->p[1] = y; v->p[2] = trk_z((float)c * CH_LEN + x, lat); set_n(v, n, 0.9f); v->t[0] = tu; v->t[1] = tv; float d = fabsf(fabsf(lat) - 14.f), near = expf(-((y - 3.2f) * (y - 3.2f) + d * d) / 14.f), roof = expf(-fabsf(19.f - y) / 7.f) * expf(-lat * lat / 60.f), X = (float)c * CH_LEN + x, day = 0;
    for (int i = 0; i < g_tr.ntun; i++) { if (X >= g_tr.tun[i].x0 - 1 && X <= g_tr.tun[i].x1 + 1) day = expf(-(g_tr.tun[i].x1 - X) / 14.f) * 0.9f + expf(-(X - g_tr.tun[i].x0) / 11.f) * 0.7f; }
    uint32_t col = mix_rgb(base, g_trk->tun_glow, 0.50f * near); col = shade_rgb(col, bright * (0.62f + 1.5f * near + 0.55f * roof + 1.1f * day)); set_c(v, col, 0);
}
static void tunnel(int c)
{
    uint32_t base = mix_rgb(g_trk->tun_wall, 0x909AA8, 0.45f); float s = 0; const float cx = (float)c * CH_LEN;
    for (int k = 0; k < 5; k++) {
        float a0 = k_prof[k][0], b0 = k_prof[k][1], a1 = k_prof[k + 1][0], b1 = k_prof[k + 1][1], len = hypotf(a1 - a0, b1 - b0), n[3] = { 0, -(a1 - a0) / len, (b1 - b0) / len }; int nv = len > 10 ? 6 : 1, q = B->nv; if (k == 0 || k == 4) n[1] = 0;
        n[1] = k == 0 || k == 4 ? 0 : -fabsf(a1 - a0) / len; n[2] = (a0 + a1) < -1 ? fabsf(b1 - b0) / len : (a0 + a1) > 1 ? -fabsf(b1 - b0) / len : 0;
        for (int i = 0; i <= 8; i++) for (int j = 0; j <= nv; j++) { float t = (float)j / (float)nv; tun_v(c, 4.f * (float)i, lerpf(a0, a1, t), lerpf(b0, b1, t), n, 4.f * (float)i, s + len * t, 1, base); }
        for (int i = 0; i < 8; i++) for (int j = 0; j < nv; j++) { int e = q + i * (nv + 1) + j; quad(e, e + nv + 1, e + nv + 2, e + 1); } s += len;
    }
    for (int r = 0; r < 4; r++) {                      /* frames */
        float x = 8.f * (float)r + 0.2f, wd = r == 0 ? 1.5f : 0.9f, in = r == 0 ? 0.85f : 0.6f; uint32_t fc = mix_rgb(g_trk->tun_wall, 0xC8D0DC, 0.6f);
        for (int k = 0; k < 5; k++) {
            float P[2][2], Q[2][2]; for (int e = 0; e < 2; e++) { P[e][0] = k_prof[k + e][0]; P[e][1] = k_prof[k + e][1]; Q[e][0] = P[e][0] * (1 - in / 14.f); Q[e][1] = P[e][1] > 1 ? P[e][1] - in : P[e][1]; }
            const float nf[3] = { -1, 0, 0 }, ni[3] = { 0, k == 0 || k == 4 ? 0 : -1, k < 2 ? 1 : k > 2 ? -1 : 0 }; int q = B->nv; for (int e = 0; e < 2; e++) { tun_v(c, x, P[e][0], P[e][1], nf, P[e][0] * 0.25f, P[e][1], 0.9f, fc); tun_v(c, x, Q[e][0], Q[e][1], nf, Q[e][0] * 0.25f + 0.2f, Q[e][1], 1.2f, fc); } quad(q, q + 1, q + 3, q + 2);
            q = B->nv; for (int e = 0; e < 2; e++) { tun_v(c, x, Q[e][0], Q[e][1], ni, 0.1f, Q[e][0] + Q[e][1], 1.1f, fc); tun_v(c, x + wd, Q[e][0], Q[e][1], ni, 0.1f + wd * 0.5f, Q[e][0] + Q[e][1], 1.1f, fc); } quad(q, q + 1, q + 3, q + 2);
        }
    }
    (void)cx;
}
static void deck(int c)
{
    const float n[3] = { 0, 1, 0 }; for (int i = 0; i <= 8; i++) for (int j = 0; j <= 14; j++) { float lat = 2.f * (float)j - 14.f; tun_v(c, 4.f * (float)i, lat, 0.02f, n, 4.f * (float)i, lat + 4.f, 1.25f, mix_rgb(g_trk->tun_floor, 0x909AA8, 0.45f)); }
    for (int i = 0; i < 8; i++) for (int j = 0; j < 14; j++) { int k = i * 15 + j; quad(k, k + 1, k + 16, k + 15); }
}
static mesh_t w_end(void) { return B->ni ? gl_mesh(B->v, (size_t)B->nv * sizeof(wv_t), B->ix, B->ni) : (mesh_t){ 0, 0, 0 }; }
/* light tubes; made with the shapes of geo.c, so on the main thread */
static void neon(chunk_t *q, int c)
{
    float x0 = (float)c * CH_LEN; g_begin(); g_lod = 1; g_mat(0xFFFFFF, 0, 1);
    if (g_tr.chunk_kind[c] == CK_TUBE) {
        for (int s = -1; s <= 1; s += 2) { float p[9][3]; for (int i = 0; i < 9; i++) { p[i][0] = 4.f * (float)i; p[i][1] = 3.2f; p[i][2] = trk_z(x0 + p[i][0], 13.75f * (float)s); } g_tube(p, 9, 0.17f, 0.17f, 6); }
        for (int r = 0; r < 4; r += 2) { float p[6][3]; for (int k = 0; k < 6; k++) { p[k][0] = 8.f * (float)r + 0.1f; p[k][1] = k_prof[k][1] > 1 ? k_prof[k][1] - 0.4f : 0.1f; p[k][2] = trk_z(x0 + p[k][0], k_prof[k][0] * 0.975f); } g_mat(r ? 0xFFFFFF : 0xFFFFFF, 0, 1); for (int k = 0; k < 5; k++) { const float e[2][3] = { { p[k][0], p[k][1], p[k][2] }, { p[k + 1][0], p[k + 1][1], p[k + 1][2] } }; g_tube(e, 2, r ? 0.07f : 0.15f, r ? 0.07f : 0.15f, 5); } }
    } else if (g_tr.chunk_kind[c] == CK_OPEN) for (int s = -1; s <= 1; s += 2) { float x = 16, hw, z; trk_canyon(x0 + x, NULL, &hw, NULL, NULL); z = trk_z(x0 + x, (hw - 1.2f) * (float)s); g_sq(x, 3.3f, z, 0.16f, 0.45f, 0.16f, 0.5f, 1, 6, 8); }
    if (s_c[c].neon.ib == 0) q->neon = g_end();
}
static void post(int c)                                /* the lamp posts' stems */
{
    for (int s = -1; s <= 1; s += 2) { float x = 16, hw, X = (float)c * CH_LEN + x; trk_canyon(X, NULL, &hw, NULL, NULL); float z = trk_z(X, (hw - 1.2f) * (float)s), sun = sun_at(X, 1.5f, z); int q = B->nv; for (int i = 0; i < 2; i++) for (int j = 0; j <= 8; j++) { float a = PI2 * (float)j / 8.f, n[3] = { cosf(a), 0, sinf(a) }; wv_t *v = vert(); v->p[0] = x + n[0] * (i ? 0.11f : 0.24f); v->p[1] = i ? 2.95f : -0.5f; v->p[2] = z + n[2] * (i ? 0.11f : 0.24f); set_n(v, n, 0.8f); v->t[0] = 0.15f; v->t[1] = 0.2f; set_c(v, 0xA0A8B4, sun); } for (int j = 0; j < 8; j++) quad(q + j, q + 9 + j, q + 10 + j, q + 1 + j); }
}
typedef struct { wb_t b[6]; int c; } job_t;
static void piece(int i, void *ctx)
{
    job_t *J = ctx; int c = J->c, k = g_tr.chunk_kind[c]; float x0 = (float)c * CH_LEN; B = &J->b[i]; b_clear();
    if (i < 3 && k != CK_TUBE) {
        int nu = 12 >> i, nv = ROWS >> i; float v1 = k == CK_MOUTH ? 1.f : 1.9f;
        for (int s = -1; s <= 1; s += 2) { at_t a = { c, s, x0 }; int b0 = B->nv; sheet(wall_f, &a, nu, nv, v1, s > 0 ? -1.f : 1.f, 1, false); skirts(b0, nu, nv, (float)s); }
        if (k == CK_MOUTH) { at_t a = { c, 1, x0 }; sheet(roof_f, &a, 10, 12, 1, 1, 0.45f, false); sheet(face_f, &a, 14, 7, 1, -1, 1, false); }
        for (int n = 0; n < g_tr.narch; n++) if (g_tr.arch[n].chunk == c) { s_arch = &g_tr.arch[n]; at_t a = { c, 1, x0 }; sheet(arch_f, &a, i ? 16 : 32, i ? 8 : 16, 1, 1, 0.9f, true); }
        if (k == CK_OPEN) for (uint32_t n = 0; n < 8; n++) { uint32_t h = (uint32_t)c * 7919u + n * 104729u; h ^= h >> 7; h *= 2654435761u; h ^= h >> 13; float x = x0 + 2.f + 28.f * (float)(h & 255) / 255.f, r = 0.45f + 1.5f * powf((float)(h >> 8 & 255) / 255.f, 3), hw; if (i && r < 1.3f) continue; trk_canyon(x, NULL, &hw, NULL, NULL); stone(c, x, (h >> 16 & 1 ? 1.f : -1.f) * (hw - 2.6f + r + 1.5f * (float)(h >> 17 & 127) / 127.f), r, r > 1.1f && !i ? 6 : 4, r > 1.1f && !i ? 9 : 6, h >> 4); }
    } else if (i >= 3) {
        if (k == CK_TUBE) { if (i == 3) { deck(c); still(0); } } else ground(c, 12 >> (i - 3), 20 >> (i - 3));
    }
}
bool world_build(void)
{
    static job_t J; for (int i = 0; i < 6; i++) if (!J.b[i].v) { J.b[i].v = malloc(8192 * sizeof(wv_t)); J.b[i].ix = malloc(8192 * 12); if (!J.b[i].v || !J.b[i].ix) return false; }
    for (int c = 0; c < NCH; c++) s_river[c] = g_tr.chunk_kind[c] == CK_OPEN && g_tr.chunk_kind[(c + NCH - 1) % NCH] == CK_OPEN && (c + 1) % NCH != 1 ? 1.f : 0.f;
    s_river[NCH] = s_river[0]; int tri = 0;
    for (int c = 0; c < NCH; c++) {
        chunk_t *q = &s_c[c]; J.c = c; par_for(6, piece, &J); trk_canyon(((float)c + 0.5f) * CH_LEN, &q->zc, NULL, NULL, NULL);
        for (int i = 0; i < 3; i++) { B = &J.b[i]; q->rock[i] = w_end(); B = &J.b[3 + i]; q->sand[i] = w_end(); } tri += (q->rock[0].ni + q->sand[0].ni) / 3;
        B = &J.b[0]; b_clear(); if (g_tr.chunk_kind[c] == CK_TUBE) tunnel(c); else if (g_tr.chunk_kind[c] == CK_OPEN) post(c); still(0); q->metal = w_end(); b_clear(); river(c); q->water = w_end(); neon(q, c);
    }
    papp_log("spacekarting: %s: %d triangles of ground and rock\n", g_trk->name, tri); return true;
}
void world_free(void) { for (int c = 0; c < NCH; c++) { chunk_t *q = &s_c[c]; for (int i = 0; i < 3; i++) { gl_mesh_free(&q->rock[i]); gl_mesh_free(&q->sand[i]); } gl_mesh_free(&q->metal); gl_mesh_free(&q->neon); gl_mesh_free(&q->water); } }

/* ── drawing ── */
uint32_t hue_rgb(float h) { h -= floorf(h); float r = clampf(fabsf(h * 6 - 3) - 1, 0, 1), g = clampf(2 - fabsf(h * 6 - 2), 0, 1), b = clampf(2 - fabsf(h * 6 - 4), 0, 1); return (uint32_t)(255 * r) << 16 | (uint32_t)(255 * g) << 8 | (uint32_t)(255 * b); }
void light_at(float x, float y, float z)
{
    float t = tunnel_k(x), s = sun_at(x, y, z), a[3], b[3], glow[3]; rgbf(g_trk->tun_glow, glow); gl_use(PR_MODEL);
    for (int k = 0; k < 3; k++) { a[k] = lerpf(g_look.sky[k], 0.62f + 0.12f * glow[k], t); b[k] = lerpf(g_look.gnd[k], 0.16f + 0.60f * glow[k], t); }
    glUniform3fv(UN(PR_MODEL, U_SKY), 1, a); glUniform3fv(UN(PR_MODEL, U_GND), 1, b); glUniform1f(UN(PR_MODEL, U_VIS), s); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env[t > 0.5f]);
}
void model_put(const mesh_t *m, const m4 *a) { gl_use(PR_MODEL); glUniformMatrix4fv(UN(PR_MODEL, U_M), 1, GL_FALSE, a->m); gl_draw_model(m); }
void glow_put(const mesh_t *m, const m4 *a, uint32_t rgb, float white, float k) { float c[3]; rgbf(rgb, c); gl_use(PR_GLOW); glUniformMatrix4fv(UN(PR_GLOW, U_M), 1, GL_FALSE, a->m); glUniform4f(UN(PR_GLOW, U_TINT), c[0] * k, c[1] * k, c[2] * k, white); gl_draw_model(m); }
static float s_h, s_cx, s_cz, s_tan = 0.8f;
static bool seen(float x, float z, float r)            /* x already near the camera */
{
    float dx = x - s_cx, dz = z - s_cz, f = dx * cosf(s_h) + dz * sinf(s_h), l = fabsf(-dx * sinf(s_h) + dz * cosf(s_h)); return f > -r && f < g_view_d && l < f * s_tan + r * 1.35f + 4.f;
}
static float near_x(float x) { return s_cx + wrapx(x - s_cx); }
static void emis(float k, float r, float g, float b) { glUniform4f(UN(PR_MODEL, U_EMIS), k, r, g, b); }
/* the sky, where nothing else is */
void sky_draw(const m4 *vp, const float cam[3], float turn)
{
    gl_use(PR_SKY); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); static mesh_t dome; if (!dome.ni) {
        static fv_t v[49 * 4]; static uint16_t ix[48 * 18]; static wv_t w[49 * 4]; int n2 = 0; (void)v; for (int i = 0; i <= 48; i++) for (int j = 0; j < 4; j++) { static const float el[4] = { -89, -2.8f, 40.8f, 89 }; float a = PI2 * (float)i / 48.f, e = el[j] * RAD; wv_t *q = &w[i * 4 + j]; q->p[0] = 100 * cosf(e) * cosf(a); q->p[1] = 100 * sinf(e); q->p[2] = 100 * cosf(e) * sinf(a); q->t[0] = (float)i / 48.f; q->t[1] = clampf((el[j] + 3.f) / 44.f, 0.002f, 0.998f); }
        for (int i = 0; i < 48; i++) for (int j = 0; j < 3; j++) { int k = i * 4 + j; const int q[6] = { k, k + 4, k + 5, k, k + 5, k + 1 }; for (int e = 0; e < 6; e++) ix[n2++] = (uint16_t)q[e]; } dome = gl_mesh(w, sizeof w, ix, n2);
    }
    m4 sv = m4_move(cam[0], cam[1], cam[2]), ro = m4_rot(1, -turn); sv = m4_mul(&sv, &ro); sv = m4_mul(vp, &sv); glUniformMatrix4fv(UN(PR_SKY, U_VP), 1, GL_FALSE, sv.m); glDepthFunc(GL_LEQUAL); gl_draw_world(&dome);
}
void world_draw(const m4 *vp, const float cam[3], float h, float t)
{
    s_tan = 1.05f / sqrtf(vp->m[0] * vp->m[0] + vp->m[4] * vp->m[4] + vp->m[8] * vp->m[8]) + 0.03f; int c0 = (int)floorf(cam[0] / CH_LEN), n = (int)(g_view_d / CH_LEN) + 1, vis[64], nv = 0; s_h = h; s_cx = cam[0]; s_cz = cam[2];
    for (int i = -2; i <= n && nv < 64; i++) { int c = ((c0 + i) % NCH + NCH) % NCH; if (seen((float)(c0 + i) * CH_LEN + 16, s_c[c].zc, 46)) vis[nv++] = i; }
    /* inside a tunnel, what lies beyond its end is hidden by the bend or seen through the hole: drawn all the same */
    float glow[3], ts[3], tg[3]; rgbf(g_trk->tun_glow, glow); for (int k = 0; k < 3; k++) { ts[k] = 0.80f + 0.10f * glow[k]; tg[k] = 0.42f + 0.25f * glow[k]; }
#define OFF(P, i) glUniform3f(UN(P, U_OFF), (float)(c0 + (i)) * CH_LEN, 0, 0)
    /* far away the relief is not to be seen, and costs */
#define FAR(k, fl, sc) int pr = vis[k] > g_near ? PR_FAR : PR_WORLD; gl_use(pr); if (pr == PR_FAR) { glUniform1f(UN(pr, U_FLOOR), fl); glUniform4f(UN(pr, U_SCALE), 1.f / sc, 1.f / sc, 1, 1); }
    /* tunnels first: from inside, they hide the canyon */
#define MORPH(P, k) do { bool fine_ = vis[k] <= g_fine; float e_ = CH_LEN * (float)(fine_ ? g_fine : g_mid), l_ = e_ * (fine_ ? 0.5f : 0.35f), n_ = CH_LEN * (float)g_near; if (vis[k] > g_mid) e_ = 1e6f; glUniform4f(UN(P, U_MORPH), e_ - l_, 1.f / l_, n_ * 0.45f, 1.f / (n_ * 0.55f)); } while (0)
#define LOD(k) (vis[k] <= g_fine ? 0 : vis[k] <= g_mid ? 1 : 2)
    gl_use(PR_TUNNEL); glUniform4f(UN(PR_TUNNEL, U_MORPH), 1e6f, 1, 1e6f, 1);
    glUniform1f(UN(PR_TUNNEL, U_FLOOR), 1);
    glUniform3fv(UN(PR_TUNNEL, U_SKY), 1, ts); glUniform3fv(UN(PR_TUNNEL, U_GND), 1, tg); glUniform3f(UN(PR_TUNNEL, U_EMIS), glow[0] * 0.9f, glow[1] * 0.9f, glow[2] * 0.9f); glUniform4f(UN(PR_TUNNEL, U_SCALE), 1.f / 16, 1.f / 16, 1.f / 8, 1.f / 8); gl_bind(0, GL_TEXTURE_2D, g_tex[T_DECK_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_DECK_D]);
    for (int k = 0; k < nv; k++) { int c = ((c0 + vis[k]) % NCH + NCH) % NCH; if (g_tr.chunk_kind[c] == CK_TUBE) { OFF(PR_TUNNEL, vis[k]); gl_draw_world(&s_c[c].sand[0]); } }
    glUniform1f(UN(PR_TUNNEL, U_FLOOR), 0); gl_bind(0, GL_TEXTURE_2D, g_tex[T_PANEL_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_PANEL_D]);
    for (int k = 0; k < nv; k++) { int c = ((c0 + vis[k]) % NCH + NCH) % NCH; if (g_tr.chunk_kind[c] == CK_TUBE) { OFF(PR_TUNNEL, vis[k]); gl_draw_world(&s_c[c].metal); } }
    gl_use(PR_WORLD);
    glUniform1f(UN(PR_WORLD, U_FLOOR), 0); glUniform4f(UN(PR_WORLD, U_SCALE), 1.f / 64, 1.f / 64, 1.f / 8, 1.f / 8); gl_bind(0, GL_TEXTURE_2D, g_tex[T_ROCK_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_ROCK_D]);
    for (int k = 0; k < nv; k++) { chunk_t *q = &s_c[((c0 + vis[k]) % NCH + NCH) % NCH]; mesh_t *m = &q->rock[LOD(k)]; if (m->ni) { FAR(k, 0, 64); MORPH(pr, k); OFF(pr, vis[k]); gl_draw_world(m); } }
    gl_use(PR_WORLD); glUniform1f(UN(PR_WORLD, U_FLOOR), 1); glUniform4f(UN(PR_WORLD, U_SCALE), 1.f / 32, 1.f / 32, 1.f / 4, 1.f / 4); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SAND_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_SAND_D]);
    for (int k = 0; k < nv; k++) { int c = ((c0 + vis[k]) % NCH + NCH) % NCH; if (g_tr.chunk_kind[c] == CK_TUBE) continue; FAR(k, 1, 32); MORPH(pr, k); OFF(pr, vis[k]); gl_draw_world(&s_c[c].sand[LOD(k)]); }
    gl_use(PR_TUNNEL); glUniform1f(UN(PR_TUNNEL, U_FLOOR), 0); glUniform4f(UN(PR_TUNNEL, U_SCALE), 1.f / 16, 1.f / 16, 1.f / 8, 1.f / 8); gl_bind(0, GL_TEXTURE_2D, g_tex[T_PANEL_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_PANEL_D]);
    glUniform3fv(UN(PR_TUNNEL, U_SKY), 1, g_look.sky); glUniform3fv(UN(PR_TUNNEL, U_GND), 1, g_look.gnd); glUniform3f(UN(PR_TUNNEL, U_EMIS), 0, 0, 0);
    for (int k = 0; k < nv; k++) { int c = ((c0 + vis[k]) % NCH + NCH) % NCH; if (vis[k] < 12 && g_tr.chunk_kind[c] == CK_OPEN) { OFF(PR_TUNNEL, vis[k]); gl_draw_world(&s_c[c].metal); } }
    for (int k = 0; k < nv; k++) { int c = ((c0 + vis[k]) % NCH + NCH) % NCH; if (s_c[c].neon.ni && (vis[k] < 18)) { m4 m = m4_move((float)(c0 + vis[k]) * CH_LEN, 0, 0); glow_put(&s_c[c].neon, &m, g_trk->tun_glow, 0.75f, 1.f); } }

    /* what stands in the canyon */
    gl_use(PR_MODEL); emis(1, 0, 0, 0);
    { float x = near_x(0), z = trk_z(0, 0), hw; if (seen(x, z, 40)) { trk_canyon(0, NULL, &hw, NULL, NULL); m4 m = m4_pose(x, 0, z, trk_dir(0), 0, 0), s = m4_scale(1, 1, hw / 29.f); m = m4_mul(&m, &s); light_at(0, 20, z); model_put(&g_m_gantry, &m); } }
    for (int i = 0; i < g_tr.nring; i++) {
        const ring_t *r = &g_tr.ring[i]; float x = near_x(r->x); if (!seen(x, r->z, 8) || x - s_cx > 460) continue; m4 m = m4_pose(x, r->y, r->z, trk_dir(r->x), 0, 0), s = m4_rot(0, t * 0.25f + (float)i); s = m4_mul(&m, &s); light_at(r->x, r->y, r->z); if (x - s_cx < 34) model_put(&g_m_frame, &s); glow_put(x - s_cx < 90 ? &g_m_hoop : &g_m_hoop2, &m, hue_rgb(0.52f + 0.07f * (float)i), 0.8f, 1.15f * stepf(460, 330, x - s_cx));
    }
    for (int i = 0; i < g_tr.npod; i++) {
        const pod_t *p = &g_tr.pod[i]; float x = near_x(p->x), k = g_w.pod_t[i] > 0 ? clampf(1 - g_w.pod_t[i] * 2.f, 0, 1) : 1; if (k <= 0 || !seen(x, p->z, 4)) continue; float c[3]; rgbf(hue_rgb((float)i * 0.21f + 0.1f), c); m4 m = m4_pose(x, p->y + 0.25f * sinf(t * 2 + (float)i), p->z, t * 1.6f + (float)i, 0, 0), s = m4_scale(k, k, k); m = m4_mul(&m, &s); light_at(p->x, p->y, p->z); emis(1, c[0] * 0.55f, c[1] * 0.55f, c[2] * 0.55f); model_put(&g_m_gem, &m); emis(1, 0, 0, 0);
    }
    for (int i = 0; i < g_tr.ndoor; i++) { const door_t *d = &g_tr.door[i]; float x = near_x(d->x); if (!seen(x, d->z, 16) || x - s_cx > 420) continue; float g = trk_door_gap(d, t); m4 m = m4_pose(x, 0, d->z, trk_dir(d->x), 0, 0), o = m4_move(0, 0, g), a = m4_mul(&m, &o); light_at(d->x, 6, d->z); model_put(&g_m_door, &a); o = m4_scale(1, 1, -1); m = m4_mul(&m, &o); o = m4_move(0, 0, g); a = m4_mul(&m, &o); glFrontFace(GL_CW); model_put(&g_m_door, &a); glFrontFace(GL_CCW); }     /* mirrored: its triangles turn the other way */
    for (int i = 0; i < g_tr.nlaser; i++) { const laser_t *l = &g_tr.laser[i]; float x = near_x(l->x); if (!seen(x, l->z, 34) || x - s_cx > 420) continue; for (int b = 0; b < LASER_YS; b++) for (int s = -1; s <= 1; s += 2) { float lat = l->hw + k_laser_y[b] * LEAN - 0.2f; m4 m = m4_pose(x, k_laser_y[b], trk_z(l->x, (float)s * lat), trk_dir(l->x) + (s > 0 ? PI_F : 0), 0, 0); light_at(l->x, k_laser_y[b], trk_z(l->x, (float)s * lat * 0.95f)); model_put(&g_m_emit, &m); } }
    for (int i = 0; i < g_tr.nvent; i++) { const vent_t *v = &g_tr.vent[i]; float x = near_x(v->x), hw; if (!seen(x, v->z, 5)) continue; trk_canyon(v->x, NULL, &hw, NULL, NULL); m4 m = m4_pose(x, 0.05f, v->z, 0, 0, 0); light_at(v->x, 1, v->z); model_put(&g_m_vent, &m); }
    if (g_trk != &k_tracks[0]) for (int k = 0; k < nv; k++) {        /* crystals grow in the rift */
        int c = ((c0 + vis[k]) % NCH + NCH) % NCH; if (g_tr.chunk_kind[c] != CK_OPEN || (c * 7) % 3 == 0 || vis[k] > 18) continue; float x = ((float)c + 0.18f + 0.6f * (float)((c * 37) % 17) / 17.f) * CH_LEN, hw; trk_canyon(x, NULL, &hw, NULL, NULL); float sd = (c * 13) & 1 ? 1.f : -1.f, z = trk_z(x, sd * (hw + 0.4f)), s = 0.8f + 0.09f * (float)((c * 29) % 11), cc[3]; rgbf(hue_rgb(0.48f + 0.42f * (float)((c * 5) % 7) / 7.f), cc);
        m4 m = m4_pose(near_x(x), 0, z, (float)c, 0, sd * 0.22f), q = m4_scale(s, s, s); m = m4_mul(&m, &q); light_at(x, 3, z); emis(0, cc[0] * 0.55f, cc[1] * 0.55f, cc[2] * 0.55f); model_put(&g_m_cryst, &m); emis(1, 0, 0, 0);
    }
    sky_draw(vp, cam, 0);
    /* the river, over its bed */
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); gl_use(PR_WATER); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env[0]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_WATER]); glUniform1f(UN(PR_WATER, U_TIME), fmodf(t, 400.f)); float rv[3]; rgbf(g_trk->river[0], rv); glUniform3fv(UN(PR_WATER, U_TINT), 1, rv);
    for (int k = nv - 1; k >= 0; k--) { mesh_t *m = &s_c[((c0 + vis[k]) % NCH + NCH) % NCH].water; if (m->ni) { OFF(PR_WATER, vis[k]); gl_draw_world(m); } }
}
/* the light around things */
void world_fx(const float cam[3], float h, float t)
{
    (void)cam; (void)h;
    for (int i = 0; i < g_tr.nring; i++) {
        const ring_t *r = &g_tr.ring[i]; float x = near_x(r->x); if (!seen(x, r->z, 8) || x - s_cx > 460) continue; float d = trk_dir(r->x), sx = -sinf(d), cz = cosf(d), q[4][3]; uint32_t c = hue_rgb(0.52f + 0.07f * (float)i);
        for (int pass = 0; pass < 2; pass++) { float R = pass ? 5.2f : 7.7f, a = pass ? t * 1.3f + (float)i : 0; for (int k = 0; k < 4; k++) { float b = a + PI_F / 4 + PI_F / 2 * (float)k, u = R * 1.4142f * cosf(b), v = R * 1.4142f * sinf(b); q[k][0] = x + sx * u; q[k][1] = r->y + v; q[k][2] = r->z + cz * u; } float far = stepf(6, 40, x - s_cx) * stepf(460, 330, x - s_cx); fx_quad((const float (*)[3])q, pass ? FX_SWIRL : FX_HALO, c, (pass ? 0.13f : 0.55f) * (0.15f + 0.85f * far), 1); }
    }
    for (int i = 0; i < g_tr.npod; i++) { const pod_t *p = &g_tr.pod[i]; float x = near_x(p->x); if (g_w.pod_t[i] > 0.5f || !seen(x, p->z, 4)) continue; uint32_t c = hue_rgb((float)i * 0.21f + 0.1f); fx_bill(x, p->y, p->z, 3.4f, FX_GLOW, c, 0.55f, 1); fx_bill(x, p->y, p->z, 2.1f + 0.15f * sinf(t * 5 + (float)i), FX_HALO, c, 0.35f, 1); }
    for (int i = 0; i < g_tr.nlaser; i++) {
        const laser_t *l = &g_tr.laser[i]; float x = near_x(l->x); if (!seen(x, l->z, 34) || x - s_cx > 420) continue; for (int b = 0; b < LASER_YS; b++) { bool on = trk_laser_on(l, b, t); float y = k_laser_y[b], lat = l->hw + y * LEAN - 0.7f, p[3] = { x, y, trk_z(l->x, -lat) }, q[3] = { x, y, trk_z(l->x, lat) }, j = 0.92f + 0.08f * sinf(t * 90 + (float)b); if (on) { fx_line(p, q, 2.4f * j, FX_STREAK, 0xFF1828, 0.75f); fx_line(p, q, 0.6f, FX_STREAK, 0xFFC0B8, 1.0f); fx_bill(p[0], p[1], p[2], 3.2f, FX_STAR, 0xFF4040, 0.9f, 1); fx_bill(q[0], q[1], q[2], 3.2f, FX_STAR, 0xFF4040, 0.9f, 1); } else fx_line(p, q, 0.16f, FX_STREAK, 0xFF3030, 0.28f); }
    }
    for (int i = 0; i < g_tr.nvent; i++) { const vent_t *v = &g_tr.vent[i]; float x = near_x(v->x); if (!seen(x, v->z, 8)) continue; for (int k = 0; k < 6; k++) { float u = t * 0.9f + (float)k / 6.f; u -= floorf(u); float y = 0.5f + 30.f * u, r = 2.6f + 1.6f * u, q[4][3]; for (int e = 0; e < 4; e++) { float a = PI_F / 4 + PI_F / 2 * (float)e + t * 2 + (float)k; q[e][0] = x + r * 1.4f * cosf(a); q[e][1] = y; q[e][2] = v->z + r * 1.4f * sinf(a); } fx_quad((const float (*)[3])q, FX_SWIRL, 0xBFE8FF, 0.30f * (1 - u) * stepf(0, 0.1f, u), 1); } fx_bill(x, 1.f, v->z, 4.5f, FX_GLOW, 0xFFD080, 0.35f, 1); }
    for (int i = 0; i < g_tr.ntun; i++) for (float x = g_tr.tun[i].x0; x < g_tr.tun[i].x1; x += 16) { float X = near_x(x), z = trk_z(x, 0); if (!seen(X + 8, z, 18) || X - s_cx > 420) continue; for (int s = -1; s <= 1; s += 2) { float p[3] = { X, 3.2f, trk_z(x, 13.5f * (float)s) }, q[3] = { X + 16, 3.2f, trk_z(x + 16, 13.5f * (float)s) }; if (X + 16 > s_cx + 2) fx_line(p, q, 2.6f, FX_STREAK, g_trk->tun_glow, 0.30f * stepf(420, 200, X - s_cx)); } }
    for (int i = -1; i < 18; i++) { int c = (((int)floorf(s_cx / CH_LEN) + i) % NCH + NCH) % NCH; if (g_tr.chunk_kind[c] != CK_OPEN) continue; float x = (float)c * CH_LEN + 16, hw, X = near_x(x); trk_canyon(x, NULL, &hw, NULL, NULL); for (int s = -1; s <= 1; s += 2) { float z = trk_z(x, (hw - 1.2f) * (float)s); if (seen(X, z, 2)) fx_bill(X, 3.3f, z, 2.2f, FX_GLOW, g_trk->tun_glow, 0.65f * stepf(560, 260, X - s_cx), 1); } }
}
