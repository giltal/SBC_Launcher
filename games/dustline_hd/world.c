/* Dustline HD: the land around the course: hills, road, light and shade seen from above, forest, water, what stands beside the road.
 * Heights are for the eye only (see dl.h). Everything is worked out when a stage is built. */
#include "dl.h"
#include <stdlib.h>

#define RIMW 420.f                                     /* land beyond the course, on each side */
#define GC 4.f                                         /* the grid of distances to the road */
static float *s_gap, *s_dark; static int s_nx, s_nz; static float s_x0, s_z0, s_lake_y;
static float N(float x, float z, float size, uint32_t s) { return noise2(x / size + 64, z / size + 64, 256, 256, s); }
static float grid_at(const float *g, float x, float z)
{
    float u = clampf((x - s_x0) / GC, 0, (float)s_nx - 1.01f), v = clampf((z - s_z0) / GC, 0, (float)s_nz - 1.01f); int i = (int)u, j = (int)v; u -= (float)i; v -= (float)j; const float *p = g + j * s_nx + i; return lerpf(lerpf(p[0], p[1], u), lerpf(p[s_nx], p[s_nx + 1], u), v);
}
static float gap_at(float x, float z) { return grid_at(s_gap, x, z); }
static float base_h(float x, float z)
{
    float a = g_st->hills == HILLS_MOUNTAINS ? 8.f : g_st->hills == HILLS_MESAS ? 4.5f : 6.5f; return a * N(x, z, 210, 301) + 0.32f * a * N(x, z, 92, 302) + 0.55f * N(x, z, 47, 303);
}
float ground_h(float x, float z)
{
    float g = gap_at(x, z), h = base_h(x, z), f = stepf(16, 190, g), k = N(x, z, 240, 304) * 0.5f + 0.5f, r = N(x, z, 34, 305);
    if (g_st->hills == HILLS_MOUNTAINS) { float q = 1 - fabsf(N(x, z, 170, 306)); h += f * (22 + 62 * q * q * k + 9 * (1 - fabsf(N(x, z, 60, 307)))) ; }
    else if (g_st->hills == HILLS_MESAS) { float q = N(x, z, 150, 306) + 0.25f * N(x, z, 50, 307); h += f * (5 * k + 6 + 17 * stepf(0.16f, 0.30f, q) + 14 * stepf(0.42f, 0.54f, q)); }
    else h += f * (14 + 40 * k * k + 7 * N(x, z, 85, 307));
    h += r * 0.9f * stepf(5, 26, g);
    float d = lake_dist(x, z, 1.f); if (d < 2.6f) { float w = stepf(2.6f, 1.25f, d); h = lerpf(h, s_lake_y + 0.55f, w); h -= 1.5f * stepf(1.12f, 0.72f, d); }
    return h;
}
void ground_n(float x, float z, float n[3])
{
    const float e = 1.2f; float a = ground_h(x - e, z) - ground_h(x + e, z), b = ground_h(x, z - e) - ground_h(x, z + e), l = 1.f / sqrtf(a * a + b * b + 4 * e * e); n[0] = a * l; n[1] = 2 * e * l; n[2] = b * l;
}
static void gap_row(int j, void *ctx) { (void)ctx; for (int i = 0; i < s_nx; i++) s_gap[j * s_nx + i] = road_gap(s_x0 + GC * (float)i, s_z0 + GC * (float)j); }

/* ── light: open sky and sun, 2048 x 2048 over the course ── */
#define LS 2048
static uint8_t *s_lm; static float s_lx, s_lz, s_lw, s_lh;
typedef struct { float x, y, z, s, rot, sun; uint8_t kind, var, prop; } tree_t;      /* kind: OBJ_* */
#define MAXTREE 7000
static tree_t *s_tree; static int s_ntree;
static float *s_hs; static int s_mw;                   /* heights, 4 m apart like s_gap, for the hills' own shadows */
static void hs_row(int j, void *ctx) { (void)ctx; for (int i = 0; i < s_nx; i++) s_hs[j * s_nx + i] = ground_h(s_x0 + GC * (float)i, s_z0 + GC * (float)j); }
static void dark_row(int j, void *ctx)
{
    (void)ctx; float q = 1.f / hypotf(g_sun[0], g_sun[2]), dx = g_sun[0] * q, dz = g_sun[2] * q, up = g_sun[1] * q;
    for (int i = 0; i < s_nx; i++) { float x = s_x0 + GC * (float)i, z = s_z0 + GC * (float)j, h = s_hs[j * s_nx + i] + 0.4f, v = 1; for (float t = 8; t < 420; t += 6 + t * 0.04f) { float c = h + up * t - grid_at(s_hs, x + dx * t, z + dz * t); v = fminf(v, 0.5f + c / (t * 0.05f + 0.6f)); if (v <= 0) { v = 0; break; } } s_dark[j * s_nx + i] = clampf(v, 0, 1); }
}
static void light_row(int j, void *ctx) { (void)ctx; for (int i = 0; i < LS; i++) { uint8_t *o = s_lm + 2 * (j * LS + i); o[0] = 255; o[1] = (uint8_t)(255 * grid_at(s_dark, s_lx + s_lw * ((float)i + 0.5f) / LS, s_lz + s_lh * ((float)j + 0.5f) / LS)); } }
static void spot(int ch, float x, float z, float r, float k, float soft)      /* multiplies a disc by 1 - k */
{
    float X = (x - s_lx) / s_lw * LS, Y = (z - s_lz) / s_lh * LS, rx = r / s_lw * LS, ry = r / s_lh * LS; int x0 = (int)fmaxf(1, X - rx - 1), x1 = (int)fminf(LS - 2, X + rx + 1), y0 = (int)fmaxf(1, Y - ry - 1), y1 = (int)fminf(LS - 2, Y + ry + 1);
    for (int b = y0; b <= y1; b++) for (int a = x0; a <= x1; a++) { float u = ((float)a + 0.5f - X) / rx, v = ((float)b + 0.5f - Y) / ry, d = u * u + v * v; if (d >= 1) continue; uint8_t *o = s_lm + 2 * (b * LS + a) + ch; float q = 1 - k * stepf(1, 1 - soft, sqrtf(d)); int n = (int)((float)*o * q); *o = (uint8_t)n; }
}
/* a shadow lies on the ground from x, z away from the sun: r0 wide at height h0, r1 at h1 */
static void cast(float x, float z, float h0, float r0, float h1, float r1, float k, uint32_t seed)
{
    float sx = -g_sun[0] / g_sun[1], sz = -g_sun[2] / g_sun[1], l = hypotf(sx, sz) * (h1 - h0), st = fmaxf(0.28f, fminf(r0, fmaxf(r1, 0.2f)) * 0.5f); int n = (int)(l / st) + 1; if (n > 160) n = 160;
    for (int i = 0; i <= n; i++) { float t = (float)i / (float)n, h = lerpf(h0, h1, t), r = lerpf(r0, r1, t); seed = seed * 1664525u + 1013904223u; float j = ((float)(seed >> 16 & 255) / 255.f - 0.5f) * r * 0.9f, j2 = ((float)(seed >> 24) / 255.f - 0.5f) * r * 0.9f; spot(1, x + sx * h + j * sz * 0.6f, z + sz * h - j * sx * 0.6f, r * (0.75f + 0.4f * fabsf(j2) / r), k, 0.5f); }
}
static void light_make(void)
{
    s_lx = g_bx0 - 80; s_lz = g_bz0 - 80; s_lw = g_bx1 - g_bx0 + 160; s_lh = g_bz1 - g_bz0 + 160; par_for(s_nz, dark_row, NULL); par_for(LS, light_row, NULL); int fl = g_st->flora;
    for (int i = 0; i < s_ntree; i++) {
        tree_t *t = &s_tree[i]; float s = t->s; t->sun = grid_at(s_dark, t->x, t->z); uint32_t sd = (uint32_t)i * 7919u + 13u; if (t->x < s_lx - 30 || t->x > s_lx + s_lw + 30 || t->z < s_lz - 30 || t->z > s_lz + s_lh + 30) continue;
        switch (t->kind) {
        case OBJ_PINE: if (fl == FLORA_DESERT) { spot(0, t->x, t->z, 1.4f * s, 0.35f, 0.9f); cast(t->x, t->z, 0, 0.42f * s, 4.4f * s, 0.34f * s, 0.55f, sd); break; } spot(0, t->x, t->z, 3.6f * s, 0.45f, 0.95f); cast(t->x, t->z, 0, 0.3f, 1.4f * s, 0.3f, 0.5f, sd); cast(t->x, t->z, 1.2f * s, 2.0f * s, 8.6f * s, 0.25f, 0.38f, sd); break;
        case OBJ_BIRCH: spot(0, t->x, t->z, 3.0f * s, 0.32f, 0.95f); cast(t->x, t->z, 0, 0.2f, 3.0f * s, 0.2f, 0.5f, sd); cast(t->x, t->z, fl == FLORA_DESERT ? 4.2f * s : 2.6f * s, 1.5f * s, (fl == FLORA_DESERT ? 5.0f : 7.6f) * s, 1.1f * s, fl == FLORA_SNOW ? 0.22f : 0.34f, sd); break;
        case OBJ_ROCK: spot(0, t->x, t->z, 1.9f * s, 0.5f, 0.6f); cast(t->x, t->z, 0, 1.15f * s, 1.0f * s, 0.6f * s, 0.6f, sd); break;
        case OBJ_BUSH: spot(0, t->x, t->z, 1.2f * s, 0.35f, 0.9f); cast(t->x, t->z, 0, 0.8f * s, 0.8f * s, 0.4f * s, 0.35f, sd); break;
        case OBJ_HAY: spot(0, t->x, t->z, 1.5f, 0.5f, 0.6f); cast(t->x, t->z, 0, 0.75f, 0.9f, 0.7f, 0.5f, sd); break;
        case OBJ_FAN: spot(0, t->x, t->z, 0.6f, 0.4f, 0.9f); break;
        case OBJ_PILLAR: spot(0, t->x, t->z, 1.3f, 0.5f, 0.8f); cast(t->x, t->z, 0, 0.45f, 5.4f, 0.45f, 0.6f, sd); break;
        }
    }
    { const samp_t *t = &g_tr[0]; float rx, rz; samp_right(t, &rx, &rz); for (float d = -t->hw - 1.2f; d <= t->hw + 1.2f; d += 0.35f) cast(t->x + rx * d, t->z + rz * d, 4.7f, 0.35f, 5.9f, 0.35f, 0.32f, 5); }      /* the gantry's beam */
    if (g_tex[T_LIGHT]) glDeleteTextures(1, &g_tex[T_LIGHT]);
    for (int i = 0; i < LS; i++) for (int e = 0; e < 4; e++) { uint8_t *o = s_lm + 2 * (e == 0 ? i : e == 1 ? (LS - 1) * LS + i : e == 2 ? i * LS : i * LS + LS - 1); o[0] = 255; o[1] = 255; }
    g_tex[T_LIGHT] = gl_tex(TX_LA, LS, LS, s_lm, false, true);
}
float sun_at(float x, float z)
{
    if (!s_lm) return 1; int i = (int)((x - s_lx) / s_lw * LS), j = (int)((z - s_lz) / s_lh * LS); if (i < 2 || j < 2 || i >= LS - 2 || j >= LS - 2) return 1; int s = 0; for (int b = -2; b <= 2; b += 2) for (int a = -2; a <= 2; a += 2) s += s_lm[2 * ((j + b) * LS + i + a) + 1]; return (float)s / (9 * 255.f);
}

/* ── meshes ── */
typedef struct { mesh_t m[2]; float x, y, z, r; int surf; bool lap; float near_; } piece_t;
#define MAXPIECE 900
static piece_t s_land[MAXPIECE], s_road[260], s_green[MAXPIECE], s_grass[MAXPIECE]; static int s_nland, s_nroad, s_ngreen, s_ngrass;
static mesh_t s_thing[MAX_CHUNKS][2], s_cloth[MAX_CHUNKS], s_lake; static float s_tc[MAX_CHUNKS][4]; static int s_nch;
typedef struct { float x, y, z, rot, s; int col; } fan_t; static fan_t s_fan[120]; static int s_nfan;
static int8_t s8(float v) { return (int8_t)lrintf(clampf(v, -1, 1) * 127.f); }
static uint8_t b8(float v) { return (uint8_t)(clampf(v, 0, 1) * 255.f + 0.5f); }
static void tint(float x, float z, float h, const float n[3], float gap, uint8_t c[4])
{
    float a = N(x, z, 60, 311), b = N(x, z, 19, 312), f = stepf(9, 30, gap), k = 0.5f * (1 + 0.14f * a + 0.10f * b); float q[3] = { k, k, k }, st = stepf(0.86f, 0.70f, n[1]);
    switch (g_st->flora) {
    case FLORA_FOREST: { float d = clampf(0.5f * a + 0.35f * b, -0.5f, 0.6f) * f; q[0] *= 1 + 0.35f * d; q[1] *= 1 + 0.05f * d; q[2] *= 1 - 0.15f * d; float w = stepf(30, 90, gap) * 0.45f; q[0] *= 1 - w * 0.85f; q[1] *= 1 - w * 0.55f; q[2] *= 1 - w * 0.65f; break; }
    case FLORA_SNOW: k = st * f; q[0] = lerpf(q[0], 0.23f + 0.05f * b, k); q[1] = lerpf(q[1], 0.24f + 0.05f * b, k); q[2] = lerpf(q[2], 0.27f + 0.05f * b, k); break;
    default: { float l = 0.5f + 0.5f * sinf(h * 0.9f + 1.5f * b), t = stepf(0.93f, 0.80f, n[1]) * f; q[0] *= 1 - 0.10f * t - 0.12f * t * l; q[1] *= 1 - 0.38f * t - 0.10f * t * l; q[2] *= 1 - 0.50f * t; break; }
    }
    for (int i = 0; i < 3; i++) c[i] = b8(q[i]); c[3] = 255;
}
static float sink(float g) { return 0.5f * (1 - stepf(1.5f, 5.5f, g)); }
typedef struct { float x0, z0, size; int cells; wv_t *v[2]; int nv[2], ni[2]; uint16_t *ix[2]; float lo, hi; } land_t;
/* the two halves of a square of the grid: which way its diagonal goes */
#define SPLIT(a, b) (((a) + (b)) & 1)
static void land_job(int i, void *ctx)
{
    land_t *L = (land_t *)ctx + i; L->lo = 1e9f; L->hi = -1e9f;
    for (int l = 0; l < 2; l++) {
        int n = L->cells >> l, w = n + 1, nv = 0; float c = L->size / (float)n; wv_t *v = L->v[l] = malloc((size_t)(w * w + 4 * w) * sizeof *v); L->ix[l] = malloc((size_t)(n * n + 4 * n) * 12);
        for (int b = 0; b < w; b++) for (int a = 0; a < w; a++) { float x = L->x0 + c * (float)a, z = L->z0 + c * (float)b, g = gap_at(x, z), nn[3], h = ground_h(x, z); ground_n(x, z, nn); wv_t *q = &v[nv++]; *q = (wv_t){ { x, h - sink(g) - (l ? 0.03f : 0), z }, { s8(nn[0]), s8(nn[1]), s8(nn[2]), 127 }, { 0 }, { 0, 0 } }; tint(x, z, h, nn, g, q->c); L->lo = fminf(L->lo, h); L->hi = fmaxf(L->hi, h); }
        L->nv[l] = nv;
    }
    { int n = L->cells, w = n + 1, W2 = n / 2 + 1; const wv_t *q = L->v[1]; for (int b = 0; b < w; b++) for (int a = 0; a < w; a++) {      /* the way to the coarser land */
        int k = (b >> 1) * W2 + (a >> 1), p = k, r = k; if (a & 1 && b & 1) { if (SPLIT(a >> 1, b >> 1)) r = k + W2 + 1; else { p = k + 1; r = k + W2; } } else if (a & 1) r = k + 1; else if (b & 1) r = k + W2; L->v[0][b * w + a].t[0] = (q[p].p[1] + q[r].p[1]) * 0.5f - L->v[0][b * w + a].p[1]; } }
    for (int l = 0; l < 2; l++) {
        int n = L->cells >> l, w = n + 1, nv = L->nv[l], ni = 0; float c = L->size / (float)n; wv_t *v = L->v[l]; uint16_t *ix = L->ix[l];
        for (int b = 0; b < n; b++) for (int a = 0; a < n; a++) { int k = b * w + a; const uint16_t q[2][6] = { { (uint16_t)k, (uint16_t)(k + w), (uint16_t)(k + 1), (uint16_t)(k + 1), (uint16_t)(k + w), (uint16_t)(k + w + 1) }, { (uint16_t)k, (uint16_t)(k + w), (uint16_t)(k + w + 1), (uint16_t)k, (uint16_t)(k + w + 1), (uint16_t)(k + 1) } }; memcpy(ix + ni, q[SPLIT(a, b)], 12); ni += 6; }
        for (int e = 0; e < 4; e++) {                  /* an apron downwards hides the cracks between fine and coarse */
            int s = nv; for (int a = 0; a < w; a++) { int k = e == 0 ? a : e == 1 ? n * w + n - a : e == 2 ? (n - a) * w : a * w + n; v[nv] = v[k]; v[nv++].p[1] -= c * 0.5f; if (a) { int k0 = e == 0 ? a - 1 : e == 1 ? n * w + n - a + 1 : e == 2 ? (n - a + 1) * w : (a - 1) * w + n; const uint16_t q[6] = { (uint16_t)k0, (uint16_t)k, (uint16_t)(s + a), (uint16_t)k0, (uint16_t)(s + a), (uint16_t)(s + a - 1) }; memcpy(ix + ni, q, 12); ni += 6; } }
        }
        L->nv[l] = nv; L->ni[l] = ni;
    }
}
static void land_make(void)
{
    land_t *L = calloc(MAXPIECE, sizeof *L); int n = 0; const float B = 192; int nx = (int)((g_bx1 - g_bx0 + 2 * RIMW) / B) + 1, nz = (int)((g_bz1 - g_bz0 + 2 * RIMW) / B) + 1; float x0 = (g_bx0 + g_bx1) * 0.5f - (float)nx * B * 0.5f, z0 = (g_bz0 + g_bz1) * 0.5f - (float)nz * B * 0.5f;
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
        float x = x0 + B * (float)i, z = z0 + B * (float)j; bool near = false; for (int a = 0; a < 4; a++) { float g = gap_at(x + B * (0.25f + 0.5f * (float)(a & 1)), z + B * (0.25f + 0.5f * (float)(a >> 1))); near |= g < 150; }
        if (!near) { if (n < MAXPIECE) L[n++] = (land_t){ .x0 = x, .z0 = z, .size = B, .cells = 16 }; } else for (int a = 0; a < 4; a++) { float X = x + B * 0.5f * (float)(a & 1), Z = z + B * 0.5f * (float)(a >> 1), g = gap_at(X + B * 0.25f, Z + B * 0.25f); if (n < MAXPIECE) L[n++] = (land_t){ .x0 = X, .z0 = Z, .size = B * 0.5f, .cells = g < 72 ? 16 : 8 }; }
    }
    par_for(n, land_job, L);
    for (int i = 0; i < n; i++) { piece_t *p = &s_land[i]; for (int l = 0; l < 2; l++) { p->m[l] = gl_mesh(L[i].v[l], (size_t)L[i].nv[l] * sizeof(wv_t), L[i].ix[l], L[i].ni[l]); free(L[i].v[l]); free(L[i].ix[l]); } p->x = L[i].x0 + L[i].size * 0.5f; p->z = L[i].z0 + L[i].size * 0.5f; p->y = (L[i].lo + L[i].hi) * 0.5f; p->r = hypotf(L[i].size * 0.71f, (L[i].hi - L[i].lo) * 0.5f); p->near_ = L[i].size * 0.71f; }
    s_nland = n; free(L);
}

/* the road: rows across it */
static float road_y(float hw, int surf, float off) { float a = fabsf(off); if (a > hw + 1.4f) return lerpf(0, -0.32f, clampf((a - hw - 1.4f) / 2.8f, 0, 1)); return surf == SURF_TARMAC ? 0.05f * (1 - a * a / (hw * hw + 14)) : 0.03f; }
float top_h(float x, float z, int k) { const samp_t *t = &g_tr[k]; float o = lateral(k, x, z), hw = t->surf == SURF_TARMAC ? 4.8f : 4.3f, h = ground_h(x, z); return fabsf(o) < hw + 4.2f ? fmaxf(h + road_y(hw, t->surf, o), h - sink(gap_at(x, z))) : h; }
static piece_t road_piece(int k0, int k1, int surf, bool lap)
{
    static wv_t v[2000]; static uint16_t ix[12000]; piece_t p = { .surf = surf, .lap = lap }; float per = g_track_len / roundf(g_track_len / 12.f), lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }, vb = floorf((float)k0 * STEP / per);
    for (int l = 0; l < 2; l++) {
        int nv = 0, ni = 0, st = l ? 2 : 1, nc = l ? 7 : 11, rows = 0; for (int k = k0;; k += st) {
            if (k > k1) k = k1; const samp_t *t = &g_tr[k % g_ns]; float rx, rz, hw = surf == SURF_TARMAC ? 4.8f : 4.3f; samp_right(t, &rx, &rz); const float o11[11] = { -hw - 4.2f, -hw - 2.6f, -hw - 1.4f, -hw, -hw * 0.5f, 0, hw * 0.5f, hw, hw + 1.4f, hw + 2.6f, hw + 4.2f }, o7[7] = { -hw - 4.2f, -hw - 1.4f, -hw * 0.6f, 0, hw * 0.6f, hw + 1.4f, hw + 4.2f }, *o = l ? o7 : o11;
            for (int i = 0; i < nc; i++) {
                float x = t->x + rx * o[i], z = t->z + rz * o[i], n[3], y = ground_h(x, z) + road_y(hw, surf, o[i]) + (lap ? 0.02f : 0); ground_n(x, z, n); uint8_t c[4]; tint(x, z, y, n, 0, c); float al = lap ? stepf(0, 1, (float)(k - k0) / (float)(k1 - k0)) : 1;
                v[nv++] = (wv_t){ { x, y, z }, { s8(n[0]), s8(n[1]), s8(n[2]), 64 }, { b8(rx * 0.5f + 0.5f), b8(rz * 0.5f + 0.5f), c[1], b8(al) }, { 0.5f + o[i] / (2 * (hw + 4.2f)), (float)k * STEP * (g_track_len / ((float)g_ns * STEP)) / per - vb } }; lo[0] = fminf(lo[0], x); hi[0] = fmaxf(hi[0], x); lo[1] = fminf(lo[1], y); hi[1] = fmaxf(hi[1], y); lo[2] = fminf(lo[2], z); hi[2] = fmaxf(hi[2], z);
            }
            if (rows++) for (int i = 0; i + 1 < nc; i++) { int a = nv - 2 * nc + i, b = nv - nc + i; const uint16_t q[6] = { (uint16_t)a, (uint16_t)(a + 1), (uint16_t)(b + 1), (uint16_t)a, (uint16_t)(b + 1), (uint16_t)b }; memcpy(ix + ni, q, 12); ni += 6; }
            if (k == k1) break;
        }
        p.m[l] = gl_mesh(v, (size_t)nv * sizeof *v, ix, ni);
    }
    p.x = (lo[0] + hi[0]) * 0.5f; p.y = (lo[1] + hi[1]) * 0.5f; p.z = (lo[2] + hi[2]) * 0.5f; p.r = 0.5f * hypotf(hypotf(hi[0] - lo[0], hi[2] - lo[2]), hi[1] - lo[1]); p.near_ = p.r; return p;
}
static void road_make(void)
{
    s_nroad = 0; for (int k = 0; k < g_ns;) { int e = k + 1, s = g_tr[k].surf; while (e < g_ns && e - k < CHUNK && g_tr[e].surf == s) e++; if (s_nroad < 250) s_road[s_nroad++] = road_piece(k, e, s, false); k = e; }
    for (int k = 0; k < g_ns; k++) { int s = g_tr[(k + 1) % g_ns].surf; if (g_tr[k].surf != s && s_nroad < 258) s_road[s_nroad++] = road_piece((k + 1 - 6 + g_ns) % g_ns, (k + 1 - 6 + g_ns) % g_ns + 6, s, true); }      /* the new surface begins on the old one */
}

/* ── plants ── */
static wv_t *s_cv2; static uint16_t *s_ci; static int s_cn, s_cni;
#define MAXCV 60000
/* a sheet: middle of its lower edge, half its width along (ax, az), up; colour at the bottom and top */
static bool s_face;       /* far trees: one sheet that turns to the camera (k_vs_card): aP is the middle, aN.x how far to the side, in 8 m */
static void part(int cell, const float o[3], float ax, float az, float h, float fx, float fz, float t0, float t1, float sun, float sway, float g, float v0, float v1, float w0, float w1)
{   /* the piece of the sheet from v0 to v1 of its height, w0 of its width there, w1 at its top: what is not drawn costs nothing */
    if (s_cn + 4 > MAXCV) return; float uv[4]; card_cell(cell, uv); for (int i = 0; i < 4; i++) {
        float sx = i == 0 || i == 3 ? -1.f : 1.f, up = i >= 2 ? v1 : v0, w = sx * (i >= 2 ? w1 : w0), nx = ax * sx + fx, nz = az * sx + fz, l = hypotf(ax, az) + 1e-3f, t = lerpf(t0, t1, up); nx /= l * 1.5f; nz /= l * 1.5f; float ny = lerpf(0.25f, 0.75f, up), q = 1.f / sqrtf(nx * nx + ny * ny + nz * nz);
        s_cv2[s_cn + i] = (wv_t){ { o[0] + ax * w, o[1] + h * up, o[2] + az * w }, { s8(nx * q), s8(ny * q), s8(nz * q), s8(sun) }, { b8(0.5f * t), b8(0.5f * t * g), b8(0.5f * t * (g > 1 ? 2 - g : g)), b8(sway * up) }, { lerpf(uv[0], uv[2], 0.5f + 0.5f * w), lerpf(uv[3], uv[1], up) } };
        if (s_face) { wv_t *v = &s_cv2[s_cn + i]; v->p[0] = o[0]; v->p[2] = o[2]; v->n[0] = s8(w * l / 8); v->n[1] = s8(ny); v->n[2] = 0; }
    }
    const uint16_t q[6] = { (uint16_t)s_cn, (uint16_t)(s_cn + 1), (uint16_t)(s_cn + 2), (uint16_t)s_cn, (uint16_t)(s_cn + 2), (uint16_t)(s_cn + 3) }; memcpy(s_ci + s_cni, q, 12); s_cn += 4; s_cni += 6;
}
static void sheet(int cell, const float o[3], float ax, float az, float h, float fx, float fz, float t0, float t1, float sun, float sway, float g)
{
#define PART(v0, v1, w0, w1) part(cell, o, ax, az, h, fx, fz, t0, t1, sun, sway, g, v0, v1, w0, w1)
    if (cell == CD_TREE_A || cell == CD_TREE_B) { PART(0, 0.10f, 0.08f, 0.08f); PART(0.05f, 0.52f, 1, 0.62f); PART(0.52f, 0.985f, 0.62f, 0.07f); }
    else if (cell == CD_BIRCH_A || cell == CD_BIRCH_B) { if (g_st->flora == FLORA_DESERT) { PART(0, 0.56f, 0.10f, 0.45f); PART(0.56f, 0.73f, 0.98f, 0.98f); } else { PART(0, 0.24f, 0.12f, 0.12f); PART(0.24f, 0.95f, 0.96f, 0.96f); } }
    else PART(0, cell == CD_GRASS ? 0.55f : cell == CD_GRASS2 ? 0.80f : 0.85f, 1, 0.9f);
}
static void flat_sheet(float x, float y, float z, float r, float a, float t, float sun)      /* a pine's branches seen from above: a low tent */
{
    if (s_cn + 5 > MAXCV) return; float uv[4], m[2]; card_cell(CD_TOP, uv); m[0] = (uv[0] + uv[2]) * 0.5f; m[1] = (uv[1] + uv[3]) * 0.5f; s_cv2[s_cn] = (wv_t){ { x, y + r * 0.30f, z }, { 0, 127, 0, s8(sun) }, { b8(t * 0.5f), b8(t * 0.5f), b8(t * 0.5f), 0 }, { m[0], m[1] } };
    for (int i = 0; i < 4; i++) { float b = a + PI_F * 0.5f * (float)i, c = cosf(b), s = sinf(b); s_cv2[s_cn + 1 + i] = (wv_t){ { x + c * r * 1.3f, y - r * 0.12f, z + s * r * 1.3f }, { s8(c * 0.6f), s8(0.8f), s8(s * 0.6f), s8(sun) }, { b8(t * 0.55f), b8(t * 0.55f), b8(t * 0.55f), 0 }, { i == 0 || i == 3 ? uv[0] : uv[2], i < 2 ? uv[1] : uv[3] } }; const uint16_t q[3] = { (uint16_t)s_cn, (uint16_t)(s_cn + 1 + i), (uint16_t)(s_cn + 1 + (i + 1) % 4) }; memcpy(s_ci + s_cni, q, 6); s_cni += 3; }
    s_cn += 5;
}
static void plant(const tree_t *t, bool far)
{
    float s = t->s, o[3] = { t->x, t->y - 0.12f, t->z }, u = 0.88f + 0.24f * (float)(t->var & 15) / 15.f, g = 0.94f + 0.10f * (float)(t->var >> 4) / 15.f, a = t->rot; int fl = g_st->flora, n = s_face ? 1 : 2;
    if (t->kind == OBJ_PINE && fl != FLORA_DESERT) {
        float h = 9.2f * s, w = 2.55f * s; int c = t->var & 1 ? CD_TREE_B : CD_TREE_A; if (!far) for (int k = 0; k < 2; k++) { float f = 0.24f + 0.28f * (float)k; flat_sheet(t->x, t->y + h * f, t->z, w * powf(1 - f, 0.85f) * 0.92f, a + (float)k, u * (0.62f + 0.16f * (float)k), t->sun); }
        for (int k = 0; k < n; k++) { float b = a + PI_F * (float)k / (float)n; sheet(c, o, cosf(b) * w, sinf(b) * w, h, -sinf(b) * 0.2f, cosf(b) * 0.2f, u * 0.62f, u * 1.12f, t->sun, 0.45f, g); }
    } else if (t->kind == OBJ_BIRCH) { float h = (fl == FLORA_DESERT ? 7.4f : 8.4f) * s, w = (fl == FLORA_DESERT ? 3.9f : 2.3f) * s; for (int k = 0; k < n; k++) { float b = a + PI_F * (float)k / (float)n; sheet(t->var & 1 ? CD_BIRCH_B : CD_BIRCH_A, o, cosf(b) * w, sinf(b) * w, h, 0, 0, u * 0.78f, u * 1.10f, t->sun, fl == FLORA_DESERT ? 0.3f : 0.8f, g); } }
    else if (t->kind == OBJ_BUSH) for (int k = 0; k < n; k++) { float b = a + PI_F * (float)k / (float)n; sheet(CD_BUSH, o, cosf(b) * 0.85f * s, sinf(b) * 0.85f * s, 1.35f * s, 0, 0, u * 0.72f, u * 1.1f, t->sun, 0.25f, g); }
}
static mesh_t card_end(void) { mesh_t m = { 0 }; if (s_cni) m = gl_mesh(s_cv2, (size_t)s_cn * sizeof(wv_t), s_ci, s_cni); s_cn = s_cni = 0; return m; }
static uint32_t s_r; static float rr(void) { s_r = s_r * 1664525u + 1013904223u; return (float)(s_r >> 8) * (1.f / 16777216.f); }
static void trees_find(void)
{
    s_ntree = s_nfan = 0; s_r = 4711; for (int i = 0; i < g_nprops; i++) { const prop_t *p = &g_prop[i]; if (p->kind == OBJ_POST) continue; float y = ground_h(p->x, p->z); s_tree[s_ntree++] = (tree_t){ p->x, y, p->z, p->s, p->rot, 1, p->kind, (uint8_t)(rr() * 255), 1 }; if (p->kind == OBJ_FAN && s_nfan < 120) s_fan[s_nfan++] = (fan_t){ p->x, y, p->z, p->rot, p->s, (int)(p->rot * 10) % 6 }; }
    int want = g_st->flora == FLORA_FOREST ? 60000 : g_st->flora == FLORA_SNOW ? 34000 : 6000; for (int i = 0; i < want && s_ntree < (g_st->flora == FLORA_SNOW ? 5200 : MAXTREE) - 1; i++) {
        float x = lerpf(g_bx0 - 230, g_bx1 + 230, rr()), z = lerpf(g_bz0 - 230, g_bz1 + 230, rr()), g = gap_at(x, z), q = rr(), v = rr(); if (g < 26 || g > 235 || lake_dist(x, z, 1.3f) < 1) continue; if (q > (g_st->flora == FLORA_DESERT ? 0.4f : 0.20f + 0.9f * stepf(-0.15f, 0.25f, N(x, z, 70, 331))) * (g < 110 ? 1.f : 0.38f)) continue;
        if (g_st->flora == FLORA_SNOW) { float n[3]; ground_n(x, z, n); if (n[1] < 0.80f) continue; }
        int k = g_st->flora == FLORA_DESERT ? (v < 0.35f ? OBJ_PINE : v < 0.5f ? OBJ_BIRCH : v < 0.8f ? OBJ_BUSH : OBJ_ROCK) : v < 0.80f ? OBJ_PINE : v < 0.97f ? OBJ_BIRCH : OBJ_ROCK; s_tree[s_ntree++] = (tree_t){ x, ground_h(x, z), z, 0.85f + 0.75f * rr(), rr() * PI2, 1, (uint8_t)k, (uint8_t)(rr() * 255), 0 };
    }
}
#define GCELL 72.f
static void green_make(void)
{
    s_cv2 = malloc(MAXCV * sizeof *s_cv2); s_ci = malloc(MAXCV * 6); s_cn = s_cni = 0; s_ngreen = s_ngrass = 0; float x0 = g_bx0 - 240, z0 = g_bz0 - 240; int nx = (int)((g_bx1 - g_bx0 + 480) / GCELL) + 1, nz = (int)((g_bz1 - g_bz0 + 480) / GCELL) + 1; int *head = malloc((size_t)(nx * nz) * 4), *next = malloc((size_t)s_ntree * 4); memset(head, -1, (size_t)(nx * nz) * 4);
    for (int i = 0; i < s_ntree; i++) { int a = (int)((s_tree[i].x - x0) / GCELL), b = (int)((s_tree[i].z - z0) / GCELL); if (a < 0 || b < 0 || a >= nx || b >= nz) { next[i] = -1; continue; } next[i] = head[b * nx + a]; head[b * nx + a] = i; }
    for (int c = 0; c < nx * nz && s_ngreen < MAXPIECE; c++) {
        float lo = 1e9f, hi = -1e9f; piece_t p = { .x = x0 + GCELL * ((float)(c % nx) + 0.5f), .z = z0 + GCELL * ((float)(c / nx) + 0.5f) }; for (int l = 0; l < 2; l++) { for (int i = head[c]; i >= 0; i = next[i]) { if (l && s_tree[i].kind == OBJ_BUSH) continue; s_face = l; plant(&s_tree[i], l || (!s_tree[i].prop && gap_at(s_tree[i].x, s_tree[i].z) > 45)); lo = fminf(lo, s_tree[i].y); hi = fmaxf(hi, s_tree[i].y + 12); } p.m[l] = card_end(); s_face = false; }
        if (!p.m[0].ni) continue; p.y = (lo + hi) * 0.5f; p.r = hypotf(GCELL * 0.71f + 3, (hi - lo) * 0.5f); p.near_ = GCELL * 0.71f; s_green[s_ngreen++] = p;
    }
    /* grass at the road's edges, 32 m of road at a time */
    s_r = 99; for (int c = 0; c < s_nch && s_ngrass < MAXPIECE; c++) {
        piece_t p = { .x = s_tc[c][0], .y = s_tc[c][1], .z = s_tc[c][2], .r = s_tc[c][3], .near_ = s_tc[c][3] }; int n = g_st->flora == FLORA_FOREST ? 125 : g_st->flora == FLORA_SNOW ? 34 : 46; for (int i = 0; i < n; i++) {
            const samp_t *t = &g_tr[(c * CHUNK + (int)(rr() * CHUNK)) % g_ns]; float rx, rz, q = rr(), off = (t->hw + 1.15f + 9.f * q * q) * (rr() < 0.5f ? -1.f : 1.f), al = (rr() - 0.5f) * 2, x, z; samp_right(t, &rx, &rz); x = t->x + rx * off + t->tx * al; z = t->z + rz * off + t->tz * al; if (road_gap(x, z) < 1.0f || lake_dist(x, z, 1.05f) < 1) continue;
            float g = road_gap(x, z), h = (0.30f + 0.42f * rr()) * (g < 1.8f ? 0.65f : 1), o[3] = { x, ground_h(x, z) - 0.03f - (g > 1.4f && g < 4.2f ? 0.06f : 0), z }, a = rr() * PI2, u = 0.85f + 0.3f * rr(), w = h * 1.0f, sn = sun_at(x, z); int cell = rr() < 0.6f ? CD_GRASS : CD_GRASS2; for (int k = 0; k < 2; k++) sheet(cell, o, cosf(a + 1.57f * (float)k) * w, sinf(a + 1.57f * (float)k) * w, h * 2, 0, 0, u * 0.7f, u * 1.05f, sn, 0.35f, 1);
        }
        p.m[0] = card_end(); if (p.m[0].ni) s_grass[s_ngrass++] = p;
    }
    free(head); free(next); free(s_cv2); free(s_ci); s_cv2 = NULL; s_ci = NULL;
}

/* ── what stands beside the road, 32 m at a time ── */
static uint32_t s_rk0, s_rk1; static void rock_paint(const float p[3], float u, float v) { (void)u; (void)v; float k = 0.5f + 0.5f * sinf(p[0] * 5.1f + p[1] * 9 + p[2] * 3.7f); g_mat(mix_rgb(s_rk0, s_rk1, k * 0.7f + 0.3f * clampf(p[1], 0, 1)), 0.04f, 0); }
static void stone(const tree_t *t, bool far)
{
    int nu = far ? 4 : 7, nv = far ? 6 : 11; float P[96 * 3], r = 1.15f * t->s; uint32_t s = (uint32_t)(t->rot * 1000) + 1; for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) { float a = PI_F * ((float)i / (float)nu - 0.5f), b = PI2 * (float)(j % nv) / (float)nv, x = cosf(a) * cosf(b), y = sinf(a), z = cosf(a) * sinf(b), k = 1 + 0.42f * noise2(x * 1.3f + 20, y * 1.3f + z * 1.1f + 20, 64, 64, s) + 0.16f * noise2(x * 3 + 20, y * 3 + z * 2.7f + 20, 64, 64, s + 1), *o = P + 3 * (i * (nv + 1) + j); k = roundf(k * 7) / 7 * 0.5f + k * 0.5f; o[0] = x * k * r * 1.1f; o[1] = y * k * r * 0.85f + 0.12f * r; o[2] = z * k * r; }
    m4 m = m4_move(t->x, t->y, t->z), q = m4_rot(1, t->rot); m = m4_mul(&m, &q); g_xf(&m); g_paint(rock_paint); const float in[3] = { 0, 0.1f * r, 0 }; g_grid(nu, nv, P, in); g_paint(NULL); g_xf(NULL);
    if (g_st->flora == FLORA_SNOW && !far) { m = m4_move(t->x, t->y + 0.62f * r, t->z); g_xf(&m); g_mat(0xF0F4FA, 0.05f, 0); g_sq(0, 0, 0, 0.75f * r, 0.32f * r, 0.7f * r, 1, 1, 5, 9); g_xf(NULL); }
}
static float s_bu0, s_bu1, s_bv0, s_bv1, s_bo[3], s_bd[2], s_bl, s_bh;
static void board_uv(const float p[3], const float n[3], float t[2]) { (void)n; float a = ((p[0] - s_bo[0]) * s_bd[0] + (p[2] - s_bo[2]) * s_bd[1]) / s_bl; t[0] = lerpf(s_bu0, s_bu1, clampf(a, 0, 1)); t[1] = lerpf(s_bv1, s_bv0, clampf((p[1] - s_bo[1]) / s_bh, 0, 1)); }
/* cloth from a to b (both on the ground), from height y0 to y1; the text reads right from the side of `look` */
static void cloth(const float a[3], const float b[3], float y0, float y1, float u0, float u1, float v0, float v1)
{
    s_bu0 = u0; s_bu1 = u1; s_bv0 = v0; s_bv1 = v1; memcpy(s_bo, a, 12); s_bo[1] += y0; s_bl = hypotf(b[0] - a[0], b[2] - a[2]); s_bd[0] = (b[0] - a[0]) / s_bl; s_bd[1] = (b[2] - a[2]) / s_bl; s_bh = y1 - y0; g_skin(board_uv); g_mat(0xFFFFFF, 0.05f, 0);
    float nx = -s_bd[1] * 0.02f, nz = s_bd[0] * 0.02f; for (int s = -1; s <= 1; s += 2) { const float P[12] = { a[0] + nx * (float)s, a[1] + y0, a[2] + nz * (float)s, b[0] + nx * (float)s, b[1] + y0, b[2] + nz * (float)s, a[0] + nx * (float)s, a[1] + y1, a[2] + nz * (float)s, b[0] + nx * (float)s, b[1] + y1, b[2] + nz * (float)s }, in[3] = { (a[0] + b[0]) * 0.5f - nx * 40 * (float)s, a[1] + y0, (a[2] + b[2]) * 0.5f - nz * 40 * (float)s }; g_grid(1, 1, P, in); } g_skin(NULL);
}
static void things_make(void)
{
    static const uint32_t rc[3][2] = { { 0x5E5C56, 0x9A968A }, { 0x54585E, 0x9298A0 }, { 0x8A5034, 0xC08058 } }; s_rk0 = rc[g_st->flora][0]; s_rk1 = rc[g_st->flora][1];
    for (int c = 0; c < s_nch; c++) for (int l = 0; l < 2; l++) {
        g_begin(); int k0 = c * CHUNK, k1 = k0 + CHUNK > g_ns ? g_ns : k0 + CHUNK;
        for (int i = 0; i < g_nprops; i++) {
            const prop_t *p = &g_prop[i]; if (p->chunk != c) continue; tree_t t = { p->x, ground_h(p->x, p->z), p->z, p->s, p->rot, 1, p->kind, 0, 1 }; m4 m = m4_move(t.x, t.y, t.z), q;
            if (p->kind == OBJ_ROCK) stone(&t, l);
            else if (p->kind == OBJ_POST && !l) { m.m[13] -= 0.05f; g_xf(&m); const float pr[4][2] = { { 0, 0.055f }, { 1.02f, 0.05f }, { 1.08f, 0.03f }, { 1.09f, 0 } }; g_mat(0xF2F2EE, 0.25f, 0); g_lathe(pr, 4, 7, 1, true); g_mat(0xE02A1C, 0.25f, 0.12f); const float b[2][2] = { { 0.74f, 0.058f }, { 0.92f, 0.056f } }; g_lathe(b, 2, 7, 1, true); g_xf(NULL); }
            else if (p->kind == OBJ_PINE && g_st->flora == FLORA_DESERT) {     /* a cactus */
                q = m4_rot(1, p->rot); m = m4_mul(&m, &q); q = m4_scale(p->s, p->s, p->s); m = m4_mul(&m, &q); g_xf(&m); g_mat(l ? 0x4C6E38 : 0x54783C, 0.10f, 0); int sg = l ? 5 : 11; const float a[4][3] = { { 0, -0.3f, 0 }, { 0.03f, 1.5f, 0 }, { 0, 3.0f, 0.03f }, { 0, 4.3f, 0 } }; g_tube(a, 4, 0.34f, 0.27f, sg); const float b[5][3] = { { 0, 1.5f, 0 }, { 0.6f, 1.55f, 0 }, { 0.82f, 1.85f, 0 }, { 0.85f, 2.4f, 0 }, { 0.84f, 3.0f, 0 } }, d[5][3] = { { 0, 2.1f, 0 }, { -0.5f, 2.15f, 0.05f }, { -0.70f, 2.4f, 0.06f }, { -0.72f, 2.9f, 0.06f }, { -0.70f, 3.4f, 0.05f } }; g_tube(b, 5, 0.19f, 0.17f, sg); g_tube(d, 5, 0.17f, 0.15f, sg);
                if (!l) { g_mat(0x9AA868, 0.02f, 0); for (int k = 0; k < 9; k++) { float an = PI2 * (float)k / 9, x = cosf(an), z = sinf(an); const float r[3][3] = { { x * 0.335f, 0.1f, z * 0.335f }, { x * 0.315f, 2.2f, z * 0.315f }, { x * 0.265f, 4.2f, z * 0.265f } }; g_tube(r, 3, 0.03f, 0.02f, 3); } } g_xf(NULL);
            } else if (p->kind == OBJ_HAY) {                                         /* a round bale's square brother, tied twice */
                q = m4_rot(1, -p->rot); m = m4_mul(&m, &q); g_xf(&m); g_mat(0xC8A650, 0.03f, 0); g_sq(0, 0.43f, 0, 0.92f, 0.46f, 0.50f, 0.22f, 0.22f, l ? 3 : 8, l ? 4 : 12); if (!l) { g_mat(0x9C7C34, 0, 0); for (int k = -1; k <= 1; k += 2) g_sq(0.42f * (float)k, 0.43f, 0, 0.03f, 0.475f, 0.515f, 0.22f, 0.22f, 6, 12); g_mat(0xE8D088, 0.02f, 0); for (int k = 0; k < 26; k++) { uint32_t h = (uint32_t)(k * 7919 + i * 31); float x = ((float)(h % 97) / 97 - 0.5f) * 1.8f, z = ((float)(h % 89) / 89 - 0.5f) * 0.9f, a = (float)(h % 61); const float w[2][3] = { { x, 0.885f, z }, { x + 0.16f * cosf(a), 0.94f, z + 0.16f * sinf(a) } }; g_tube(w, 2, 0.012f, 0.008f, 3); } } g_xf(NULL);
            }
        }
        /* kerbs at sharp bends of the tarmac */
        for (int k = k0; k < k1; k++) { const samp_t *t = &g_tr[k], *b = &g_tr[(k + 1) % g_ns]; if (t->surf != SURF_TARMAC || b->surf != SURF_TARMAC || fabsf(t->curv) < 1.f / 70.f) continue; for (int s = -1; s <= 1; s += 2) for (int h = 0; h < (l ? 1 : 2); h++) { float P[4 * 2 * 3], f0 = l ? 0 : (float)h * 0.5f, f1 = l ? 1 : f0 + 0.5f; static const float of[4] = { 0.02f, 0.10f, 0.62f, 0.75f }, up[4] = { 0.0f, 0.075f, 0.10f, -0.05f }; for (int e = 0; e < 2; e++) { float f = e ? f1 : f0, ra, rb, sa, sb; samp_right(t, &ra, &rb); samp_right(b, &sa, &sb); float x = lerpf(t->x, b->x, f), z = lerpf(t->z, b->z, f), X = lerpf(ra, sa, f), Z = lerpf(rb, sb, f); for (int j = 0; j < 4; j++) { float o = (t->hw + of[j]) * (float)s, *w = P + 3 * (e * 4 + j); w[0] = x + X * o; w[2] = z + Z * o; w[1] = ground_h(w[0], w[2]) + up[j]; } } const float in[3] = { P[0], P[1] - 40, P[2] }; g_mat((l ? k : k * 2 + h) & 1 ? 0xC8281C : 0xE6E4DC, 0.12f, 0); g_grid(1, 3, P, in); } }
        s_thing[c][l] = g_end();
    }
    /* boards on the outside of sharp bends; tape in front of the people */
    int last = -100; for (int c = 0; c < s_nch; c++) {
        g_begin(); for (int k = c * CHUNK; k < (c + 1) * CHUNK && k < g_ns; k++) {
            const samp_t *t = &g_tr[k]; float rx, rz; samp_right(t, &rx, &rz);
            if (fabsf(t->curv) > 1.f / 60.f && k - last >= 3 && k % 3 == 1) { last = k; float s = t->curv > 0 ? -1.f : 1.f, o = (t->hw + VERGE_W + 3.3f) * s; const samp_t *b = &g_tr[(k + 2) % g_ns]; float sx, sz; samp_right(b, &sx, &sz); float A[3] = { t->x + rx * o, 0, t->z + rz * o }, B[3] = { b->x + sx * o, 0, b->z + sz * o }; if (road_gap(A[0], A[2]) < 3.5f || road_gap(B[0], B[2]) < 3.5f) continue; A[1] = ground_h(A[0], A[2]); B[1] = ground_h(B[0], B[2]); float q = (float)(k / 3 % 4) * 0.25f; bool tape = k % 4 == 1; const float *L = s < 0 ? A : B, *R = s < 0 ? B : A; if (tape) cloth(L, R, 0.86f, 0.94f, 0, 1, 0.52f, 0.72f); else cloth(L, R, 0.12f, 0.95f, q + 0.004f, q + 0.246f, 0.255f, 0.495f); g_mat(0x5A4632, 0.05f, 0); m4 m = m4_move(A[0], A[1], A[2]); g_xf(&m); const float w[2][3] = { { 0, -0.2f, 0 }, { 0, 1.02f, 0 } }; g_tube(w, 2, 0.05f, 0.05f, 5); g_xf(NULL); }
        }
        if (c == 0) for (int s = -1; s <= 1; s += 2) for (int j = -3; j < 3; j++) { const samp_t *t = &g_tr[(j * 3 + g_ns) % g_ns], *b = &g_tr[(j * 3 + 3 + g_ns) % g_ns]; float rx, rz, sx, sz, o = (t->hw + VERGE_W + 2.6f) * (float)s; samp_right(t, &rx, &rz); samp_right(b, &sx, &sz); float A[3] = { t->x + rx * o, 0, t->z + rz * o }, B[3] = { b->x + sx * o, 0, b->z + sz * o }; A[1] = ground_h(A[0], A[2]); B[1] = ground_h(B[0], B[2]); float q = (float)((j + 8) % 4) * 0.25f; cloth(s < 0 ? A : B, s < 0 ? B : A, 0.1f, 0.95f, q + 0.004f, q + 0.246f, 0.255f, 0.495f); }
        s_cloth[c] = g_end();
    }
}
static void lake_make(void)
{
    enum { R = 9, S = 48 }; wv_t v[(R + 1) * (S + 1)]; uint16_t ix[R * S * 6]; int n = 0; for (int i = 0; i <= R; i++) for (int j = 0; j <= S; j++) { float a = PI2 * (float)j / S, r = 1.22f * (float)i / R, x = g_st->lake_x + cosf(a) * g_st->lake_rx * r, z = g_st->lake_z + sinf(a) * g_st->lake_rz * r, d = s_lake_y - ground_h(x, z); v[i * (S + 1) + j] = (wv_t){ { x, s_lake_y, z }, { 0, 127, 0, 127 }, { b8(0.5f + 0.5f * N(x, z, 20, 341)), 0, 0, b8(d * (g_st->flora == FLORA_SNOW ? 3.f : 1.6f)) }, { x / 14, z / 14 } }; }
    for (int i = 0; i < R; i++) for (int j = 0; j < S; j++) { uint16_t a = (uint16_t)(i * (S + 1) + j), b = (uint16_t)(a + S + 1); const uint16_t q[6] = { a, (uint16_t)(a + 1), (uint16_t)(b + 1), a, (uint16_t)(b + 1), b }; memcpy(ix + n, q, 12); n += 6; } s_lake = gl_mesh(v, sizeof v, ix, n);
}

bool world_build(void)
{
    int64_t t0 = papp_time_us(); world_free(); s_x0 = g_bx0 - RIMW - 8; s_z0 = g_bz0 - RIMW - 8; s_nx = (int)((g_bx1 - g_bx0 + 2 * RIMW + 16) / GC) + 2; s_nz = (int)((g_bz1 - g_bz0 + 2 * RIMW + 16) / GC) + 2; s_mw = s_nx; size_t n = (size_t)(s_nx * s_nz) * 4;
    s_gap = malloc(n); s_dark = malloc(n); s_hs = malloc(n); s_lm = malloc(LS * LS * 2); s_tree = malloc(MAXTREE * sizeof *s_tree); if (!s_gap || !s_dark || !s_hs || !s_lm || !s_tree) return false;
    par_for(s_nz, gap_row, NULL); s_lake_y = base_h(g_st->lake_x, g_st->lake_z) - 0.6f; par_for(s_nz, hs_row, NULL); trees_find(); int64_t t1 = papp_time_us(); light_make(); int64_t t2 = papp_time_us();
    s_nch = (g_ns + CHUNK - 1) / CHUNK; for (int c = 0; c < s_nch; c++) { float x = 0, z = 0, y = 0, r = 0; int m = 0; for (int k = c * CHUNK; k <= (c + 1) * CHUNK && k <= g_ns; k++, m++) { x += g_tr[k % g_ns].x; z += g_tr[k % g_ns].z; } x /= (float)m; z /= (float)m; y = ground_h(x, z); for (int k = c * CHUNK; k <= (c + 1) * CHUNK && k <= g_ns; k++) r = fmaxf(r, hypotf(g_tr[k % g_ns].x - x, g_tr[k % g_ns].z - z)); s_tc[c][0] = x; s_tc[c][1] = y; s_tc[c][2] = z; s_tc[c][3] = r + 16; }
    land_make(); road_make(); int64_t t3 = papp_time_us(); green_make(); things_make(); gantry_make(); lake_make(); free(s_hs); s_hs = NULL;
    papp_log("dustline_hd: %s: heights %d ms, light %d ms, land %d ms, plants %d ms; %d trees, %d pieces of land, %d of road\n", g_st->name, (int)((t1 - t0) / 1000), (int)((t2 - t1) / 1000), (int)((t3 - t2) / 1000), (int)((papp_time_us() - t3) / 1000), s_ntree, s_nland, s_nroad); return true;
}
static void pieces_free(piece_t *p, int *n) { for (int i = 0; i < *n; i++) { gl_mesh_free(&p[i].m[0]); gl_mesh_free(&p[i].m[1]); } *n = 0; }
void world_free(void)
{
    pieces_free(s_land, &s_nland); pieces_free(s_road, &s_nroad); pieces_free(s_green, &s_ngreen); pieces_free(s_grass, &s_ngrass); for (int c = 0; c < s_nch; c++) { gl_mesh_free(&s_thing[c][0]); gl_mesh_free(&s_thing[c][1]); gl_mesh_free(&s_cloth[c]); } s_nch = 0; gl_mesh_free(&s_lake); free(s_gap); free(s_dark); free(s_hs); free(s_lm); free(s_tree); s_gap = s_dark = s_hs = NULL; s_lm = NULL; s_tree = NULL;
}

/* ── drawing ── */
static float s_pl[5][4];
static void planes(const m4 *v) { for (int i = 0; i < 5; i++) { float s = i & 1 ? -1.f : 1.f, l = 0; int r = i < 2 ? 0 : i < 4 ? 1 : 2; for (int k = 0; k < 4; k++) s_pl[i][k] = v->m[k * 4 + 3] + s * v->m[k * 4 + r]; for (int k = 0; k < 3; k++) l += s_pl[i][k] * s_pl[i][k]; l = 1.f / sqrtf(l); for (int k = 0; k < 4; k++) s_pl[i][k] *= l; } }
static bool seen(float x, float y, float z, float r) { for (int i = 0; i < 5; i++) if (s_pl[i][0] * x + s_pl[i][1] * y + s_pl[i][2] * z + s_pl[i][3] < -r) return false; return true; }
static float flat(const piece_t *p, const float c[3]) { return hypotf(p->x - c[0], p->z - c[2]) - p->near_; }
float g_far = 1;
#define ROADREL 90.f                                   /* stones, ruts and ripples of the road up to here: they must not appear in front of the car */
#define TREES 340.f
void world_draw(const m4 *vp, const float cam[3], float heading, float t)
{
    (void)heading; planes(vp); static const float tile = 1 / 5.f; const float lm[4] = { 1 / s_lw, 1 / s_lh, -s_lx / s_lw, -s_lz / s_lh }; gl_bind(3, GL_TEXTURE_2D, g_tex[T_LIGHT]);
    /* the road first: it hides much of the land. Near pieces with relief */
    gl_bind(2, GL_TEXTURE_2D, g_tex[T_GROUND_A]); for (int far = 0; far < 2; far++) {
        int p = far ? PR_ROADFAR : PR_ROAD, tex = -1; gl_use(p); glUniform4f(UN(p, U_MORPH), 1e6f, 1, ROADREL * 0.4f, 1.f / (ROADREL * 0.6f)); glUniform4fv(UN(p, U_LMAP), 1, lm); glUniform4f(UN(p, U_SCALE), tile, tile, 0, 0);
        for (int lap = 0; lap < 2; lap++) { if (lap) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1, -2); } for (int i = 0; i < s_nroad; i++) { const piece_t *q = &s_road[i]; float d = flat(q, cam); if (q->lap != lap || (d > (g_off & 0x2000 ? -99 : ROADREL)) != far || d > 1100 || !seen(q->x, q->y, q->z, q->r)) continue; if (tex != q->surf) { tex = q->surf; gl_bind(0, GL_TEXTURE_2D, g_tex[T_ROAD0 + 2 * tex]); if (!far) gl_bind(1, GL_TEXTURE_2D, g_tex[T_ROAD0 + 2 * tex + 1]); glUniform1f(UN(p, U_VIS), tex == SURF_ICE ? 1.2f : tex == SURF_TARMAC ? 0.45f : tex == SURF_SNOW ? 0.35f : 0.18f); } gl_draw_world(&q->m[d > 90]); } if (lap) { glDisable(GL_BLEND); glDisable(GL_POLYGON_OFFSET_FILL); } }
    }
    /* the land, nearest first: what a hill hides is then not coloured in */
    const float fine = 60 + 40 * g_far, rel = 14 + 14 * g_far; int nl = 0; static struct { float d; int i; } ol[MAXPIECE]; for (int i = 0; i < s_nland; i++) { const piece_t *q = &s_land[i]; if (!seen(q->x, q->y, q->z, q->r)) continue; float d = flat(q, cam); int k = nl++; while (k && ol[k - 1].d > d) { ol[k] = ol[k - 1]; k--; } ol[k].d = d; ol[k].i = i; }
    gl_bind(0, GL_TEXTURE_2D, g_tex[T_GROUND_A]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_GROUND_D]); for (int far = 0; far < 2; far++) {
        int p = far ? PR_GROUNDFAR : PR_GROUND; gl_use(p); glUniform4f(UN(p, U_MORPH), fine * 0.55f, 1.f / (fine * 0.45f), rel * 0.4f, 1.f / (rel * 0.6f)); glUniform4fv(UN(p, U_LMAP), 1, lm); glUniform4f(UN(p, U_SCALE), tile, tile, tile, tile); glUniform1f(UN(p, U_VIS), g_st->flora == FLORA_SNOW ? 0.3f : 0.12f); for (int i = 0; i < nl; i++) { const piece_t *q = &s_land[ol[i].i]; float d = ol[i].d; if ((d > (g_off & 0x2000 ? -999 : rel)) != far) continue; gl_draw_world(&q->m[d > fine]); }
    }
    const float grass = 24 + 24 * g_far;
    /* plants: both sides of a sheet are seen */
    glDisable(GL_CULL_FACE); gl_use(PR_CARD); gl_bind(0, GL_TEXTURE_2D, g_tex[T_CARDS]); glUniform1f(UN(PR_CARD, U_TIME), t); if (g_samples >= 4 && !(g_off & 0x1000)) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glUniform4f(UN(PR_CARD, U_EMIS), 0, 0, 1, 0); glUniform4f(UN(PR_CARD, U_MORPH), 0.9f, 0, grass * 0.6f, 1.f / (grass * 0.4f)); for (int i = 0; i < s_ngrass; i++) { const piece_t *q = &s_grass[i]; if (flat(q, cam) < grass && seen(q->x, q->y, q->z, q->r)) gl_draw_world(&q->m[0]); }
    glUniform4f(UN(PR_CARD, U_MORPH), 13, 0, TREES * 0.75f * g_far, 4.f / (TREES * g_far)); int n = 0; static struct { float d; int i; } o[MAXPIECE]; for (int i = 0; i < s_ngreen; i++) { const piece_t *q = &s_green[i]; float d = flat(q, cam); if (d > TREES * g_far || !seen(q->x, q->y, q->z, q->r)) continue; int k = n++; while (k && o[k - 1].d > d) { o[k] = o[k - 1]; k--; } o[k].d = d; o[k].i = i; } bool face = false; float rx = vp->m[0], rz = vp->m[8], rl = 1.f / (hypotf(rx, rz) + 1e-6f); for (int i = 0; i < n; i++) { if (!face && o[i].d > 58 * g_far) { face = true; glUniform4f(UN(PR_CARD, U_EMIS), rx * rl, rz * rl, 0, 0); } gl_draw_world(&s_green[o[i].i].m[face]); }
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); if (g_cull) glEnable(GL_CULL_FACE);
}
void light_at(float x, float z) { float s = sun_at(x, z); gl_use(PR_MODEL); glUniform1f(UN(PR_MODEL, U_VIS), s); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0); glUniform1f(UN(PR_MODEL, U_DIRT), 0); }
void model_put(const mesh_t *m, const m4 *at) { glUniformMatrix4fv(UN(PR_MODEL, U_M), 1, GL_FALSE, at->m); gl_draw_model(m); }
void world_things(const m4 *vp, const float cam[3], float heading, float t)
{
    (void)vp; (void)heading; m4 id = m4_id(); gl_use(PR_MODEL); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env); gl_bind(1, GL_TEXTURE_2D, g_tex[T_WHITE]); glUniform1f(UN(PR_MODEL, U_VIS), 0.9f); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0); glUniform1f(UN(PR_MODEL, U_DIRT), 0);
    for (int c = 0; c < s_nch; c++) { float d = hypotf(s_tc[c][0] - cam[0], s_tc[c][2] - cam[2]) - s_tc[c][3]; if (d > 330 * g_far || !seen(s_tc[c][0], s_tc[c][1], s_tc[c][2], s_tc[c][3] + 25)) continue; model_put(&s_thing[c][d > 38 * g_far], &id); }
    for (int i = 0; i < s_nfan; i++) { const fan_t *f = &s_fan[i]; float d = hypotf(f->x - cam[0], f->z - cam[2]); if (d > 130 * g_far || !seen(f->x, f->y + 1, f->z, 1.5f)) continue; float cx = g_car.x - f->x, cz = g_car.z - f->z, cd = hypotf(cx, cz), wild = stepf(60, 25, cd), ph = t * (5.5f + (float)(i % 5) * 0.4f) + (float)i, hop = wild * 0.22f * fmaxf(0, sinf(ph)), h = cd < 90 ? atan2f(cz, cx) : f->rot; light_at(f->x, f->z); m4 m = m4_move(f->x, f->y + hop, f->z), r = m4_rot(1, -h); m = m4_mul(&m, &r); r = m4_scale(f->s, f->s, f->s); m = m4_mul(&m, &r); model_put(&g_m_fan[d > 20][wild > 0.2f && sinf(ph * 0.5f + 1) > -0.3f][f->col % 6], &m); }
    gl_bind(1, GL_TEXTURE_2D, g_tex[T_BANNER]); glUniform1f(UN(PR_MODEL, U_VIS), 0.9f); for (int c = 0; c < s_nch; c++) { float d = hypotf(s_tc[c][0] - cam[0], s_tc[c][2] - cam[2]) - s_tc[c][3]; if (d < 200 * g_far && s_cloth[c].ni && seen(s_tc[c][0], s_tc[c][1], s_tc[c][2], s_tc[c][3] + 5)) model_put(&s_cloth[c], &id); }
    { const samp_t *s = &g_tr[0]; float y = ground_h(s->x, s->z); if (hypotf(s->x - cam[0], s->z - cam[2]) < 420 && seen(s->x, y + 3, s->z, 9)) { m4 m = m4_move(s->x, y, s->z), r = m4_rot(1, -atan2f(s->tz, s->tx)); m = m4_mul(&m, &r); model_put(&g_m_gantry, &m); } }
    /* water, last: it mirrors the sky */
    if (seen(g_st->lake_x, s_lake_y, g_st->lake_z, fmaxf(g_st->lake_rx, g_st->lake_rz) * 1.25f)) { bool ice = g_st->flora == FLORA_SNOW; float c[3]; rgbf(g_evening ? mix_rgb(g_st->water[0], 0x6A4A50, 0.35f) : g_st->water[0], c); gl_use(PR_WATER); gl_bind(1, GL_TEXTURE_2D, g_tex[T_WATER]); glUniform3f(UN(PR_WATER, U_TINT), c[0] * (ice ? 0.95f : 0.6f), c[1] * (ice ? 0.95f : 0.6f), c[2] * (ice ? 0.95f : 0.6f)); glUniform1f(UN(PR_WATER, U_VIS), ice ? 0.05f : 0.22f); glUniform1f(UN(PR_WATER, U_TIME), ice ? 0 : t); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); gl_draw_world(&s_lake); glDepthMask(GL_TRUE); glDisable(GL_BLEND); }
}
void sky_draw(const m4 *vp, const float cam[3])
{
    static mesh_t s; if (!s.ni) { enum { S = 48, R = 6 }; wv_t v[(S + 1) * (R + 1)]; uint16_t ix[S * R * 6]; int n = 0; for (int j = 0; j <= R; j++) for (int i = 0; i <= S; i++) { float a = PI2 * (float)i / S, e = (-3 + 44.f * (float)j / R) * RAD; if (j == 0) e = -14 * RAD; v[j * (S + 1) + i] = (wv_t){ { cosf(a) * cosf(e) * 500, sinf(e) * 500, sinf(a) * cosf(e) * 500 }, { 0 }, { 0 }, { (float)i / S, j == 0 ? 0.002f : (float)j / R } }; if (j == 1) v[(S + 1) + i].p[1] = sinf(-2.9f * RAD) * 500; }
        for (int j = 0; j < R; j++) for (int i = 0; i < S; i++) { uint16_t a = (uint16_t)(j * (S + 1) + i), b = (uint16_t)(a + S + 1); const uint16_t q[6] = { a, (uint16_t)(a + 1), (uint16_t)(b + 1), a, (uint16_t)(b + 1), b }; memcpy(ix + n, q, 12); n += 6; } for (int i = 0; i <= S; i++) v[(S + 1) + i].t[1] = 0.003f; s = gl_mesh(v, sizeof v, ix, n); }
    m4 m = m4_move(cam[0], cam[1], cam[2]); m = m4_mul(vp, &m); gl_use(PR_SKY); glUniformMatrix4fv(UN(PR_SKY, U_VP), 1, GL_FALSE, m.m); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); glDisable(GL_CULL_FACE); glDepthMask(GL_FALSE); glDepthFunc(GL_LEQUAL); gl_draw_world(&s); glDepthMask(GL_TRUE); if (g_cull) glEnable(GL_CULL_FACE);
}
