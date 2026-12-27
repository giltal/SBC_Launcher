/* Gorgewing HD: the canyon. 192 pieces of 32 m, each in three finenesses that pass into each other; the light of the sun is worked out once per corner. */
#include "hd.h"
#include <stdlib.h>

#define ROWS 16                                        /* up a wall, and two more over the edge */
typedef struct { mesh_t rock[3], sand[3], flora, water; float zc; } chunk_t;
static chunk_t s_c[NCH]; static int s_pil[NCH], s_arc[NCH];      /* the spire and the arch of a piece, -1 = none */
const uint32_t k_band[7] = { 0x7A3420, 0x9C4628, 0xBC6438, 0xCF8450, 0xB45C36, 0xD8A068, 0xC47C4C }, k_sand[2] = { 0xB48E66, 0xA27A52 }, k_scree = 0xA46A44;

/* ── shapes ── */
#define LN(m) ((int)(LOOP_L / (m)))                    /* noise that fits the loop */
static float bump(float x, float y, int side)
{
    uint32_t s = side < 0 ? 200 : 300; float q = noise2(x / 64, 0.5f, LN(64), 1, s + 1), w = noise2(x / 32, y / 26, LN(32), 64, s), g = 1.f - fabsf(noise2(x / 16 + 0.25f * w, y / 60 + 3, LN(16), 64, s + 2)), l = noise2(x / 128, (y + 5.f * q) / 6.5f, LN(128), 64, 250), d = noise2(x / 4, y / 3, LN(4), 64, s + 3);
    float b = 1.7f + 2.3f * w + 3.4f * g * g * g * g + 1.9f * stepf(-0.12f, 0.12f, l) + 0.55f * d + 1.4f * noise2(x / 8, y / 9, LN(8), 64, s + 4);
    return fmaxf(b, 0.1f) * (0.12f + 0.88f * stepf(0, 7, y));
}
static float rim(float x, int side) { return RIM + 6 + 13.f * noise2(x / 64, 0.5f, LN(64), 1, side < 0 ? 210 : 310) + 6.f * noise2(x / 16, 0.5f, LN(16), 1, side < 0 ? 211 : 311); }
static float river_c(float x, float hw) { return 0.3f * hw * sinf(x * PI2 * 17.f / LOOP_L); }
static float river_w(float x) { return 3.9f + 1.5f * sinf(x * PI2 * 41.f / LOOP_L); }
static float floor_y(float x, float lat, float hw)
{
    float d = fabsf(lat - river_c(x, hw)), w = river_w(x), n = noise2(x / 8, lat / 7 + 50, LN(8), 128, 401), y = 0.10f * n;
    y -= 1.25f * (1.f - stepf(w * 0.55f, w + 1.6f, d + 0.45f * n)); y += (1.0f + 0.9f * noise2(x / 16, lat / 9 + 50, LN(16), 128, 402)) * stepf(hw - 5.f, hw + 1.2f, fabsf(lat)); return y;
}
float ground_y(float x, float lat) { float hw; canyon(x, NULL, &hw, NULL, NULL); return floor_y(x, lat, hw); }
typedef struct { int c, side; float x0; const arch_t *ar; const pillar_t *pi; } at_t;
static __thread float s_t[2];                          /* a shape that winds around says itself where its picture lies */
/* the wall, v = 0 at the bottom .. 1 at the top, then over the edge */
static void wall_f(float u, float v, const at_t *a, float p[3])
{
    float x = a->x0 + u * CH_LEN, hw, top = rim(x, a->side), y, out = 0, vv = v; canyon(x, NULL, &hw, NULL, NULL); if (vv > 1) { out = vv - 1; vv = 1; }
    y = top * (0.35f * vv + 0.65f * vv * vv); if (vv < 1) y = lerpf(y, top * vv, 0.55f);
    float lat = hw + y * LEAN + bump(x, y, a->side); if (out > 0) { lat += out * out * 34.f + out * 3.f; y += 1.5f * out + 3.f * out * noise2(x / 32, 0.5f, LN(32), 1, 77); }
    p[0] = x; p[1] = y - (v <= 0 ? 0.6f : 0); p[2] = z_of(x, (float)a->side * lat);
}
static void arch_f(float u, float v, const at_t *a, float p[3])       /* u across the canyon, v around the stone */
{
    float q = (u * 2 - 1) * 1.35f, e = clampf(q, -1.08f, 1.08f), an = v * PI2, c = cosf(an), s = sinf(an), yb = arch_yb(q), yt = 39.f + 4.f * (1 - e * e) + 5.f * e * e * e * e, m = (yb + yt) * 0.5f, h = (yt - yb) * 0.5f; const arch_t *A = a->ar;
    p[0] = A->x + c * (3.5f + 1.1f * noise2(q * 5 + 9, s * 2 + 9, 64, 64, 81) + 3.f * e * e * e * e); p[1] = m + s * h + fmaxf(s, 0) * 1.6f * noise2(q * 6 + 20, c * 2 + 9, 64, 64, 82) - 0.8f * noise2(q * 9 + 20, c + s + 9, 64, 64, 83); p[2] = z_of(A->x, q * (arch_span(A->hw) + 1.f)); s_t[0] = p[2]; s_t[1] = v * 24.f;
}
/* a spire of layered stone; the hard layers stand out, the top is a cap */
static void spire_f(float u, float v, const at_t *a, float p[3])
{
    const pillar_t *P = a->pi; float an = u * PI2 + 0.4f, y = v < 0.92f ? v / 0.92f : 1 + 0.35f * (v - 0.92f) / 0.08f * 0.1f, Y = P->h * fminf(y, 1) + (v > 0.92f ? 1.f * (v - 0.92f) / 0.08f : 0); uint32_t s = 600u + (uint32_t)P->chunk;
    float l = noise2(0.5f, Y / 5.5f + (float)P->chunk, 1, 256, 250), r = P->r * (1.10f - 0.20f * y + 0.55f * expf(-Y / 3.5f) + 0.13f * stepf(-0.1f, 0.12f, l) - 0.10f * stepf(0.78f, 0.84f, y) + 0.12f * stepf(0.86f, 0.90f, y)) + 0.9f * noise2(cosf(an) * 1.3f + 9, Y / 9 + sinf(an) * 1.3f + 9, 64, 64, s) + 0.35f * noise2(cosf(an) * 3 + 9, Y / 3 + sinf(an) * 3 + 9, 64, 64, s + 1);
    if (v > 0.92f) r *= sqrtf(fmaxf(0, 1 - (v - 0.92f) / 0.08f)); p[0] = P->x + r * cosf(an); p[1] = Y - (v <= 0 ? 0.6f : 0); p[2] = P->z + r * sinf(an); s_t[0] = u * 24.f; s_t[1] = Y;
}

/* ── the sun ── */
float sun_at(float x, float y, float z)
{
    float open = 9, sl = 1;
    for (float s = 1.f; s < 130.f; s += sl) {
        float X = x + g_sun[0] * s, Y = y + g_sun[1] * s, Z = z + g_sun[2] * s, hw; if (Y > RIM + 16) break; sl = fminf(sl * 1.12f, 5.f); float lat = fabsf(lat_of(X, Z, &hw)), top = rim(X, Z > 0 ? 1 : -1); if (Y > top) continue;
        open = fminf(open, (hw + Y * LEAN + 2.2f + 3.5f * expf(-s * 0.2f) - lat) / (0.6f + s * 0.035f)); int c = (int)(wrap_pos(X) / CH_LEN) % NCH;
        for (int k = -1; k <= 1; k++) { int e = (c + k + NCH) % NCH, i = s_arc[e], j = s_pil[e];
            if (i >= 0) { const arch_t *a = &g_arch[i]; float dx = fabsf(wrapx(a->x - X)); if (dx < 6) { float q = lat / arch_span(a->hw), d = fmaxf(dx - 3.5f, fmaxf(arch_yb(q) - Y, Y - 43.f)); open = fminf(open, d / (0.3f + s * 0.03f)); } }
            if (j >= 0) { const pillar_t *q = &g_pil[j]; if (Y < q->h) { float dx = wrapx(q->x - X), dz = q->z - Z; open = fminf(open, (sqrtf(dx * dx + dz * dz) - q->r) / (0.3f + s * 0.03f)); } }
        }
        if (open < -1) return 0;
    }
    return stepf(-0.9f, 0.9f, open);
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
static uint32_t rock_rgb(float x, float y) { float f = clampf((y + 7.f * noise2(x / 128, 0.5f, LN(128), 1, 501) + 2.5f * noise2(x / 32, y / 14, LN(32), 64, 502)) / 12.f, 0, 5.99f); int i = (int)f; return mix_rgb(k_band[i], k_band[i + 1], stepf(0.35f, 0.65f, f - (float)i)); }
/* a grid over a shape; the side that shows: sg. Stone colours, sun, how open to the sky; round: closed in one direction */
static void sheet(shape_t f, const at_t *a, int nu, int nv, float v1, float sg, float open, bool round)
{
    int b0 = B->nv; float org = (float)a->c * CH_LEN;
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float u = (float)i / (float)nu, v = v1 * (float)j / (float)nv, p[3], q[3], r[3], n[3], q2[3], r2[3], t[2]; const float e = 0.012f; f(u, v, a, p); t[0] = s_t[0]; t[1] = s_t[1]; f(u + e, v, a, q); f(u, v + e, a, r); f(u - e, v, a, q2); f(u, v - e, a, r2);
        for (int k = 0; k < 3; k++) { q[k] -= q2[k]; r[k] -= r2[k]; } n[0] = sg * (q[1] * r[2] - q[2] * r[1]); n[1] = sg * (q[2] * r[0] - q[0] * r[2]); n[2] = sg * (q[0] * r[1] - q[1] * r[0]);
        wv_t *w = vert(); w->p[0] = p[0] - org; w->p[1] = p[1]; w->p[2] = p[2]; float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-6f || !isfinite(l)) { n[0] = n[2] = 0; n[1] = 1; } set_n(w, n, open * (0.42f + 0.58f * stepf(-4, 46, p[1])));
        float ls = n[0] * g_sun[0] + n[1] * g_sun[1] + n[2] * g_sun[2]; if (round) { w->t[0] = t[0]; w->t[1] = t[1]; } else { w->t[0] = (float)((a->c & 1) * 32) + p[0] - org; w->t[1] = p[1]; }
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
    int b0 = B->nv; float cz = z_of(x, lat), sun = sun_at(x, r * 1.2f, cz), org = (float)c * CH_LEN;
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float a = PI_F * ((float)i / (float)nu - 0.5f), b = PI2 * (float)(j % nv) / (float)nv, d[3] = { cosf(a) * cosf(b), sinf(a), cosf(a) * sinf(b) }, k = r * (1.f + 0.45f * noise2(d[0] * 1.7f + 30, d[1] * 1.7f + d[2] * 1.3f + 30, 64, 64, seed)); wv_t *w = vert();
        w->p[0] = x - org + d[0] * k * 1.2f; w->p[1] = d[1] * k * 0.8f + r * 0.25f; w->p[2] = cz + d[2] * k; set_n(w, d, 0.35f + 0.3f * (d[1] + 1)); w->t[0] = w->p[0] + w->p[2]; w->t[1] = w->p[1] + d[0]; set_c(w, mix_rgb(k_scree, k_band[seed % 6], 0.5f), sun);
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = b0 + i * (nv + 1) + j; quad(k, k + nv + 1, k + nv + 2, k + 1); }
    still(b0); if (nu == 4 && r < 1.3f) for (int k = b0; k < B->nv; k++) { wv_t *w = B->v + k; w->q[0] = (int16_t)((x - org - w->p[0]) * 256); w->q[1] = (int16_t)((-0.3f - w->p[1]) * 256); w->q[2] = (int16_t)((cz - w->p[2]) * 256); }      /* pebbles sink into the sand */
}
/* the ground: sand, a green rim along the river, scree at the walls' feet */
static void ground(int c, int nu, int nv)
{
    int b0 = B->nv; float x0 = (float)c * CH_LEN;
    for (int i = 0; i <= nu; i++) {
        float x = x0 + CH_LEN * (float)i / (float)nu, w; canyon(x, NULL, &w, NULL, NULL); float rc = river_c(x, w), rw = river_w(x);
        for (int j = 0; j <= nv; j++) {
            float q = 2.f * (float)j / (float)nv - 1, lat = (w + 2.5f) * q, d = lat - rc; lat = lerpf(lat, rc, expf(-d * d / 200.f) * 0.34f);      /* more corners at the banks */
            float y = floor_y(x, lat, w), n[3] = { floor_y(x - 0.5f, lat, w) - floor_y(x + 0.5f, lat, w), 1, floor_y(x, lat - 0.5f, w) - floor_y(x, lat + 0.5f, w) }, z = z_of(x, lat); wv_t *v = vert(); v->p[0] = x - x0; v->p[1] = y; v->p[2] = z;
            float k = stepf(w - 7, w, fabsf(lat) + 3.f * noise2(x / 8, lat / 6 + 50, LN(8), 128, 403)), wet = stepf(-0.02f, -0.35f, y), nn = noise2(x / 32, lat / 20 + 50, LN(32), 128, 404), g = stepf(rw + 7.5f + 5 * nn, rw + 2.5f, fabsf(lat - rc) + 1.5f * noise2(x / 4, lat / 4 + 50, LN(4), 128, 405)); uint32_t col = mix_rgb(mix_rgb(k_sand[0], k_sand[1], 0.5f + nn), k_scree, k); col = mix_rgb(col, 0x6E8440, 0.72f * g); col = mix_rgb(col, shade_rgb(k_sand[1], 0.45f), wet);
            set_n(v, n, 0.80f - 0.42f * stepf(w - 9, w + 1, fabsf(lat))); v->t[0] = (float)((c & 1) * 32) + x - x0; v->t[1] = z; set_c(v, col, sun_at(x, y + 0.2f, z));
        }
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = b0 + i * (nv + 1) + j; quad(k, k + 1, k + nv + 2, k + nv + 1); }
    still(b0); if (!(nu & 1)) morph(b0, nu, nv); skirts(b0, nu, nv, 0);
}
static void river(int c)
{
    int nu = 12, nv = 4; float x0 = (float)c * CH_LEN;
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float x = x0 + CH_LEN * (float)i / (float)nu, hw; canyon(x, NULL, &hw, NULL, NULL); float rc = river_c(x, hw), w = river_w(x) + 2.f, lat = rc + w * (2.f * (float)j / (float)nv - 1), z = z_of(x, lat); wv_t *v = vert(); v->p[0] = x - x0; v->p[1] = -0.30f; v->p[2] = z; const float n[3] = { 0, 1, 0 }; set_n(v, n, 1);
        v->t[0] = ((float)((c & 1) * 32) + x - x0) / 8.f; v->t[1] = z / 8.f; float s = sun_at(x, 0, z), d = stepf(0.02f, 0.45f, -0.30f - floor_y(x, lat, hw)) * 0.93f; if (j == 0 || j == nv) d = 0; set_c(v, (uint32_t)(255 * s) << 16, d);
    }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = i * (nv + 1) + j; quad(k, k + 1, k + nv + 2, k + nv + 1); }
}

/* ── what grows here: saguaros on the sand, palms and bushes by the river. Far away each sinks into the ground before it is left out ── */
static float s_px, s_pz, s_ps;
static void plant(float x, float z, float y) { s_px = x; s_pz = z; s_ps = sun_at(x + 0.0f, y + 2, z); }
static void rod(const float (*p)[3], const float *r, int n, int seg, uint32_t c, float rib)
{
    int b0 = B->nv; for (int i = 0; i < n; i++) { int a = i ? i - 1 : 0, b = i + 1 < n ? i + 1 : i; float d[3] = { p[b][0] - p[a][0], p[b][1] - p[a][1], p[b][2] - p[a][2] }, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-6f; for (int k = 0; k < 3; k++) d[k] /= l; float u[3] = { d[1], -d[0], 0 }; l = hypotf(u[0], u[1]); if (l < 0.05f) { u[0] = 0; u[1] = d[2]; u[2] = -d[1]; l = hypotf(u[1], u[2]); } for (int k = 0; k < 3; k++) u[k] /= l; float v[3] = { d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0] };
        for (int j = 0; j <= seg; j++) { float an = PI2 * (float)j / (float)seg, N[3]; for (int k = 0; k < 3; k++) N[k] = u[k] * cosf(an) + v[k] * sinf(an); wv_t *w = vert(); float R = r[i] * (j & 1 ? 1 : 1 - rib); w->p[0] = p[i][0] + N[0] * R; w->p[1] = p[i][1] + N[1] * R; w->p[2] = p[i][2] + N[2] * R; set_n(w, N, 0.75f); w->t[0] = 3 + (float)j * 0.6f; w->t[1] = p[i][1] + p[i][0] * 0.3f; set_c(w, shade_rgb(c, j & 1 ? 1.1f : 0.8f), s_ps); } }
    for (int i = 0; i + 1 < n; i++) for (int j = 0; j < seg; j++) { int k = b0 + i * (seg + 1) + j; quad(k, k + 1, k + seg + 2, k + seg + 1); }
}
static void saguaro(float x, float z, float y, float h, float a)
{
    plant(x, z, y); const uint32_t c = 0x5C7A3C; const float t[5][3] = { { x, y - 0.3f, z }, { x, y + h * 0.3f, z }, { x, y + h * 0.85f, z }, { x, y + h * 0.97f, z }, { x, y + h, z } }, r[5] = { 0.34f, 0.42f, 0.40f, 0.26f, 0.02f }; rod(t, r, 5, 8, c, 0.2f);
    for (int s = -1; s <= 1; s += 2) { float ca = cosf(a) * (float)s, sa = sinf(a) * (float)s, b = y + h * (s > 0 ? 0.42f : 0.55f), e = h * (s > 0 ? 0.34f : 0.26f); const float m[5][3] = { { x + ca * 0.25f, b, z + sa * 0.25f }, { x + ca * 1.0f, b + 0.1f, z + sa * 1.0f }, { x + ca * 1.2f, b + 0.5f, z + sa * 1.2f }, { x + ca * 1.2f, b + e, z + sa * 1.2f }, { x + ca * 1.2f, b + e + 0.35f, z + sa * 1.2f } }, q[5] = { 0.22f, 0.25f, 0.27f, 0.25f, 0.02f }; rod(m, q, 5, 6, c, 0.18f); }
}
static void palm(float x, float z, float y, float h, uint32_t s)
{
    plant(x, z, y); float la = (float)(s & 255) * 0.0245f, lx = cosf(la) * h * 0.18f, lz = sinf(la) * h * 0.18f, t[5][3], r[5]; for (int i = 0; i < 5; i++) { float k = (float)i / 4; t[i][0] = x + lx * k * k; t[i][1] = y - 0.3f + (h + 0.3f) * k; t[i][2] = z + lz * k * k; r[i] = 0.30f - 0.13f * k; } rod(t, r, 5, 5, 0x8A6A48, 0);
    for (int f = 0; f < 7; f++) {                      /* fronds: two halves with a fold, seen from both sides */
        float a = PI2 * ((float)f + 0.3f * (float)(s >> f & 1)) / 7.f, ca = cosf(a), sa = sinf(a), up = 0.5f + 0.35f * (float)(f % 3), len = h * 0.42f; int b0 = B->nv; uint32_t c = f & 1 ? 0x5E8A34 : 0x47762C;
        for (int i = 0; i < 4; i++) { float k = (float)i / 3, X = len * k, Y = up * X * 0.8f - 0.20f * X * X * (1.6f / len * 2), wd = 0.62f * sinf(PI_F * (0.12f + 0.85f * k)); for (int j = 0; j < 3; j++) { wv_t *w = vert(); float o = (float)(j - 1) * wd; w->p[0] = t[4][0] + ca * X - sa * o; w->p[1] = t[4][1] + Y - fabsf(o) * 0.45f; w->p[2] = t[4][2] + sa * X + ca * o; const float n[3] = { -ca * 0.3f - sa * 0.35f * (float)(j - 1), 1, -sa * 0.3f + ca * 0.35f * (float)(j - 1) }; set_n(w, n, 0.9f); w->t[0] = X; w->t[1] = o + (float)f; set_c(w, shade_rgb(c, 0.75f + 0.5f * k), s_ps); } }
        for (int i = 0; i < 3; i++) for (int j = 0; j < 2; j++) { int k = b0 + i * 3 + j; quad(k, k + 3, k + 4, k + 1); quad(k, k + 1, k + 4, k + 3); }
    }
}
static void bush(float x, float z, float y, float r, uint32_t s)
{
    plant(x, z, y); int b0 = B->nv, nu = 3, nv = 6; for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) { float a = PI_F * 0.5f * (float)i / (float)nu, b = PI2 * (float)(j % nv) / (float)nv + (float)s, d[3] = { cosf(a) * cosf(b), sinf(a), cosf(a) * sinf(b) }, k = r * (1 + 0.35f * noise2(d[0] * 2 + 9, d[2] * 2 + d[1] + 9, 64, 64, s)); wv_t *w = vert(); w->p[0] = x + d[0] * k; w->p[1] = y - 0.1f + d[1] * k * 0.8f; w->p[2] = z + d[2] * k; set_n(w, d, 0.5f + 0.4f * d[1]); w->t[0] = w->p[0] * 2; w->t[1] = w->p[1] * 2; set_c(w, shade_rgb(s & 1 ? 0x6A8038 : 0x86864A, 0.7f + 0.5f * d[1]), s_ps); }
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = b0 + i * (nv + 1) + j; quad(k, k + nv + 1, k + nv + 2, k + 1); }
}
static uint32_t rnd32(uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static float rndf(uint32_t *s) { return (float)(rnd32(s) >> 8) / 16777216.f; }
static void flora(int c)
{
    uint32_t s = (uint32_t)c * 2654435761u ^ 0x5bd1e995u; if (!s) s = 1; bool oasis = c % 9 == 4 || c % 9 == 5; float x0 = (float)c * CH_LEN; int np = oasis ? 5 : 0, nc = oasis ? 0 : 1 + (int)(rnd32(&s) >> 8) % 3, nb = oasis ? 9 : 5;
    for (int i = 0; i < np + nc + nb; i++) {
        float x = x0 + 1 + 30 * rndf(&s), hw, sd = rndf(&s) < 0.5f ? -1.f : 1.f, lat; canyon(x, NULL, &hw, NULL, NULL); float rc = river_c(x, hw), rw = river_w(x); bool wet = i < np || (i >= np + nc && (i & 1)); int b0 = B->nv;
        lat = wet ? rc + sd * (rw + 2.2f + 4.5f * rndf(&s)) : sd * hw * (0.35f + 0.52f * rndf(&s)); if (fabsf(lat - rc) < rw + 1.5f || fabsf(lat) > hw - 3) continue; float z = z_of(x, lat), y = floor_y(x, lat, hw); int j = s_pil[c]; if (j >= 0 && hypotf(g_pil[j].x - x, g_pil[j].z - z) < g_pil[j].r + 4) continue;
        if (i < np) palm(x, z, y, 6.f + 4.f * rndf(&s), rnd32(&s)); else if (i < np + nc) saguaro(x, z, y, 3.6f + 3.2f * rndf(&s), PI2 * rndf(&s)); else bush(x, z, y, 0.5f + 0.7f * rndf(&s), rnd32(&s) >> 8);
        still(b0); for (int k = b0; k < B->nv; k++) { wv_t *w = B->v + k; w->q[0] = (int16_t)clampf((x - w->p[0]) * 230, -32000, 32000); w->q[1] = (int16_t)clampf((y - 0.4f - w->p[1]) * 256, -32000, 32000); w->q[2] = (int16_t)clampf((z - w->p[2]) * 230, -32000, 32000); w->p[0] -= x0; }
    }
}

static mesh_t w_end(void) { return B->ni ? gl_mesh(B->v, (size_t)B->nv * sizeof(wv_t), B->ix, B->ni) : (mesh_t){ 0, 0, 0 }; }
typedef struct { wb_t b[8]; int c; } job_t;
static void piece(int i, void *ctx)
{
    job_t *J = ctx; int c = J->c; float x0 = (float)c * CH_LEN; B = &J->b[i]; b_clear();
    if (i < 3) {
        int nu = 12 >> i, nv = ROWS >> i; at_t a = { c, 1, x0, s_arc[c] >= 0 ? &g_arch[s_arc[c]] : NULL, s_pil[c] >= 0 ? &g_pil[s_pil[c]] : NULL };
        for (int s = -1; s <= 1; s += 2) { a.side = s; int b0 = B->nv; sheet(wall_f, &a, nu, nv, 1.9f, s > 0 ? -1.f : 1.f, 1, false); skirts(b0, nu, nv, (float)s); }
        if (a.ar) sheet(arch_f, &a, 32 >> i, 16 >> i, 1, 1, 0.9f, true);
        if (a.pi) sheet(spire_f, &a, 16 >> i, i ? 24 >> i : 24, 1, -1, 1, true);
        for (uint32_t n = 0; n < 8; n++) { uint32_t h = (uint32_t)c * 7919u + n * 104729u; h ^= h >> 7; h *= 2654435761u; h ^= h >> 13; float x = x0 + 2.f + 28.f * (float)(h & 255) / 255.f, r = 0.5f + 1.9f * powf((float)(h >> 8 & 255) / 255.f, 3), hw; if (i && r < 1.3f) continue; canyon(x, NULL, &hw, NULL, NULL); stone(c, x, (h >> 16 & 1 ? 1.f : -1.f) * (hw - 2.6f + r + 1.5f * (float)(h >> 17 & 127) / 127.f), r, r > 1.1f && !i ? 5 : 4, r > 1.1f && !i ? 8 : 6, h >> 4); }
    } else if (i < 6) ground(c, 12 >> (i - 3), 20 >> (i - 3)); else if (i == 6) { river(c); still(0); } else flora(c);
}
bool world_build(void)
{
    static job_t J; for (int i = 0; i < 8; i++) if (!J.b[i].v) { J.b[i].v = malloc(8192 * sizeof(wv_t)); J.b[i].ix = malloc(8192 * 12); if (!J.b[i].v || !J.b[i].ix) return false; }
    place_features(); for (int c = 0; c < NCH; c++) s_pil[c] = s_arc[c] = -1; for (int i = 0; i < g_npil; i++) s_pil[g_pil[i].chunk] = i; for (int i = 0; i < g_narch; i++) s_arc[g_arch[i].chunk] = i; int tri[3] = { 0 };
    for (int c = 0; c < NCH; c++) {
        chunk_t *q = &s_c[c]; J.c = c; par_for(8, piece, &J); canyon(((float)c + 0.5f) * CH_LEN, &q->zc, NULL, NULL, NULL);
        for (int i = 0; i < 3; i++) { B = &J.b[i]; q->rock[i] = w_end(); B = &J.b[3 + i]; q->sand[i] = w_end(); } B = &J.b[6]; q->water = w_end(); B = &J.b[7]; q->flora = w_end(); tri[0] += q->rock[0].ni / 3; tri[1] += q->sand[0].ni / 3; tri[2] += q->flora.ni / 3;
    }
    papp_log("gorgewing: %d triangles of rock, %d of ground, %d of plants, %d arches, %d spires\n", tri[0], tri[1], tri[2], g_narch, g_npil); return true;
}
void world_free(void) { for (int c = 0; c < NCH; c++) { chunk_t *q = &s_c[c]; for (int i = 0; i < 3; i++) { gl_mesh_free(&q->rock[i]); gl_mesh_free(&q->sand[i]); } gl_mesh_free(&q->flora); gl_mesh_free(&q->water); } }

/* ── drawing ── */
void light_at(float x, float y, float z) { gl_use(PR_MODEL); glUniform3fv(UN(PR_MODEL, U_SKY), 1, g_look.sky); glUniform3fv(UN(PR_MODEL, U_GND), 1, g_look.gnd); glUniform1f(UN(PR_MODEL, U_VIS), sun_at(x, y, z)); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env); }
void model_put(const mesh_t *m, const m4 *a) { gl_use(PR_MODEL); glUniformMatrix4fv(UN(PR_MODEL, U_M), 1, GL_FALSE, a->m); gl_draw_model(m); }
void glow_put(const mesh_t *m, const m4 *a, uint32_t rgb, float white, float k) { float c[3]; rgbf(rgb, c); gl_use(PR_GLOW); glUniformMatrix4fv(UN(PR_GLOW, U_M), 1, GL_FALSE, a->m); glUniform4f(UN(PR_GLOW, U_TINT), c[0] * k, c[1] * k, c[2] * k, white); gl_draw_model(m); }
static float s_h, s_cx, s_cz, s_tan = 0.8f;
bool in_view(float x, float z, float r)
{
    float dx = x - s_cx, dz = z - s_cz, f = dx * cosf(s_h) + dz * sinf(s_h), l = fabsf(-dx * sinf(s_h) + dz * cosf(s_h)); return f > -r && f < (float)g_view_d && l < f * s_tan + r * 1.35f + 4.f;
}
/* the sky, where nothing else is */
static void sky_draw(const m4 *vp, const float cam[3])
{
    gl_use(PR_SKY); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); static mesh_t dome; if (!dome.ni) {
        static uint16_t ix[48 * 18]; static wv_t w[49 * 4]; int n2 = 0; for (int i = 0; i <= 48; i++) for (int j = 0; j < 4; j++) { static const float el[4] = { -89, -2.8f, 40.8f, 89 }; float a = PI2 * (float)i / 48.f, e = el[j] * RAD; wv_t *q = &w[i * 4 + j]; q->p[0] = 100 * cosf(e) * cosf(a); q->p[1] = 100 * sinf(e); q->p[2] = 100 * cosf(e) * sinf(a); q->t[0] = (float)i / 48.f; q->t[1] = clampf((el[j] + 3.f) / 44.f, 0.002f, 0.998f); }
        for (int i = 0; i < 48; i++) for (int j = 0; j < 3; j++) { int k = i * 4 + j; const int q[6] = { k, k + 4, k + 5, k, k + 5, k + 1 }; for (int e = 0; e < 6; e++) ix[n2++] = (uint16_t)q[e]; } dome = gl_mesh(w, sizeof w, ix, n2);
    }
    m4 sv = m4_move(cam[0], cam[1], cam[2]); sv = m4_mul(vp, &sv); glUniformMatrix4fv(UN(PR_SKY, U_VP), 1, GL_FALSE, sv.m); glDepthFunc(GL_LEQUAL); gl_draw_world(&dome);
}
#define FLORA 9                                        /* pieces ahead with plants */
void world_draw(const m4 *vp, const float cam[3], float h, float t)
{
    s_tan = 1.05f / sqrtf(vp->m[0] * vp->m[0] + vp->m[4] * vp->m[4] + vp->m[8] * vp->m[8]) + 0.03f; int c0 = (int)floorf(cam[0] / CH_LEN), n = (int)((float)g_view_d / CH_LEN) + 1, vis[64], nv = 0; s_h = h; s_cx = cam[0]; s_cz = cam[2];
#define PIECE(i) s_c[((c0 + (i)) % NCH + NCH) % NCH]
    for (int i = -2; i <= n && nv < 64; i++) if (in_view((float)(c0 + i) * CH_LEN + 16, PIECE(i).zc, 56)) vis[nv++] = i;
#define OFF(P, i) glUniform3f(UN(P, U_OFF), (float)(c0 + (i)) * CH_LEN, 0, 0)
    /* far away the relief is not to be seen, and costs */
#define FAR(k, fl, sc) int pr = vis[k] > g_near ? PR_FAR : PR_WORLD; gl_use(pr); if (pr == PR_FAR) { glUniform1f(UN(pr, U_FLOOR), fl); glUniform4f(UN(pr, U_SCALE), 1.f / sc, 1.f / sc, 1, 1); }
#define MORPH(P, k) do { bool fine_ = vis[k] <= g_fine; float e_ = CH_LEN * (float)(fine_ ? g_fine : g_mid), l_ = e_ * (fine_ ? 0.5f : 0.35f), n_ = CH_LEN * (float)g_near; if (vis[k] > g_mid) e_ = 1e6f; glUniform4f(UN(P, U_MORPH), e_ - l_, 1.f / l_, n_ * 0.45f, 1.f / (n_ * 0.55f)); } while (0)
#define LOD(k) (vis[k] <= g_fine ? 0 : vis[k] <= g_mid ? 1 : 2)
    gl_use(PR_WORLD); glUniform1f(UN(PR_WORLD, U_FLOOR), 0); glUniform4f(UN(PR_WORLD, U_SCALE), 1.f / 64, 1.f / 64, 1.f / 8, 1.f / 8); gl_bind(0, GL_TEXTURE_2D, g_tex[T_ROCK_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_ROCK_D]);
    for (int k = 0; k < nv; k++) { FAR(k, 0, 64); MORPH(pr, k); OFF(pr, vis[k]); gl_draw_world(&PIECE(vis[k]).rock[LOD(k)]); }
    gl_use(PR_WORLD); glUniform1f(UN(PR_WORLD, U_FLOOR), 1); glUniform4f(UN(PR_WORLD, U_SCALE), 1.f / 32, 1.f / 32, 1.f / 4, 1.f / 4); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SAND_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_SAND_D]);
    for (int k = 0; k < nv; k++) { FAR(k, 1, 32); MORPH(pr, k); OFF(pr, vis[k]); gl_draw_world(&PIECE(vis[k]).sand[LOD(k)]); }
    gl_use(PR_FAR); glUniform1f(UN(PR_FAR, U_FLOOR), 0); glUniform4f(UN(PR_FAR, U_SCALE), 1.f / 16, 1.f / 16, 1, 1); { float e = CH_LEN * (FLORA - 1); glUniform4f(UN(PR_FAR, U_MORPH), e - 110, 1.f / 110, 1e6f, 1); }
    for (int k = 0; k < nv; k++) if (vis[k] >= -1 && vis[k] < FLORA) { OFF(PR_FAR, vis[k]); gl_draw_world(&PIECE(vis[k]).flora); }
    sky_draw(vp, cam);
    /* the river, over its bed */
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); gl_use(PR_WATER); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env); gl_bind(1, GL_TEXTURE_2D, g_tex[T_WATER]); glUniform1f(UN(PR_WATER, U_TIME), fmodf(t, 400.f)); float rv[3]; rgbf(g_evening ? 0x34587C : 0x2E7C96, rv); glUniform3fv(UN(PR_WATER, U_TINT), 1, rv);
    for (int k = nv - 1; k >= 0; k--) { OFF(PR_WATER, vis[k]); gl_draw_world(&PIECE(vis[k]).water); }
}
