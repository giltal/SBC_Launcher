/* Skyrift HD: the course's surroundings. The track in pieces of 32 m, what stands on it, houses, land or water; all of it built when a course is chosen, its light worked out once.
   For the eye only: nothing here is hit by a ship. */
#include "sr.h"
#include <stdlib.h>

#define NLOD 3
typedef struct { mesh_t road[NLOD], kit[NLOD]; float c[3], r; } chunk_t;
typedef struct { mesh_t face[2], land[NLOD]; float c[3], r; bool any; } cell_t;
static chunk_t s_ch[MAX_CHUNKS]; static int s_nch;
#define FARN 4
static struct { mesh_t road, kit; float c[3], r; } s_fa[MAX_CHUNKS / FARN + 1]; static int s_nfa;      /* four pieces in one, coarse: for far away, so that the GPU gets fewer calls */
#define CELL 256.f
#define MAX_CELLS 160
static cell_t s_ce[MAX_CELLS]; static int s_nx, s_nz; static float s_ox, s_oz;
static mesh_t s_signs, s_water;
typedef struct { float p[3]; uint8_t kind; } lamp_t; enum { L_MAST, L_BEACON, L_ARCH };
#define MAX_LAMPS 420
static lamp_t s_lamp[MAX_LAMPS]; static int s_nlamp;
int g_view_d = 1000;

static uint32_t s_seed; static float rnd(void) { s_seed = s_seed * 1664525u + 1013904223u; return (float)(s_seed >> 8) * (1.f / 16777216.f); }
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const float *a, const float *b, float *o) { float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0]; o[0] = x; o[1] = y; o[2] = z; }
static void norm3(float *a) { float l = 1.f / (sqrtf(dot3(a, a)) + 1e-9f); for (int k = 0; k < 3; k++) a[k] *= l; }
static const samp_t *samp(int k) { return &g_tr[((k % g_ns) + g_ns) % g_ns]; }

/* how far the nearest part of the track is, its height there; from sample k0 on, span samples either side are left out */
static float track_dist(float x, float z, float *lowest)
{
    float d = 1e9f, y = 1e9f; for (int k = 0; k < g_ns; k += 3) { const samp_t *s = &g_tr[k]; float q = hypotf(s->p[0] - x, s->p[2] - z) - s->hw; if (q < d) d = q; if (q < 34 && s->p[1] < y) y = s->p[1]; } if (lowest) *lowest = y; return d;
}
/* another part of the track over or under sample k within r: its height, or 1e9 */
static float crossing(int k0, float x, float z, float r, bool above)
{
    float y0 = samp(k0)->p[1], best = 1e9f; for (int k = 0; k < g_ns; k += 2) { int d = abs(k - k0); if (d > g_ns / 2) d = g_ns - d; if (d < 24) continue; const samp_t *s = &g_tr[k]; if (hypotf(s->p[0] - x, s->p[2] - z) < s->hw + r && (above ? s->p[1] > y0 : s->p[1] < y0) && fabsf(s->p[1] - y0) < fabsf(best - y0)) best = s->p[1]; } return best;
}

/* ── houses ── */
typedef struct { float x, z, w, d, h, y, rot, c, s; uint8_t style, tint; uint32_t seed; } bld_t;
#define MAX_BLD 330
static bld_t s_b[MAX_BLD]; static int s_nb;
#define TILE 64.f
#define NTILE 64
static uint8_t s_tile[NTILE][NTILE];                   /* night: where a quay is */
static bool quay(float x, float z) { int i = (int)floorf((x - s_ox) / TILE), j = (int)floorf((z - s_oz) / TILE); return i >= 0 && j >= 0 && i < NTILE && j < NTILE && s_tile[i][j]; }
static float land_h(float x, float z)
{
    if (g_td->night) return quay(x, z) ? -26.f : FLOOR_Y; float low, d = track_dist(x, z, &low), n = fbm2(x / 170 + 40, z / 170 + 40, 80, 80, 5, 1001), r = 1 - fabsf(noise2(x / 260 + 40, z / 260 + 40, 80, 80, 1002)), h = FLOOR_Y + 24.f * n + 7.f * fbm2(x / 38 + 90, z / 38 + 90, 180, 180, 3, 1003);
    h += stepf(90, 520, d) * (30 + 105.f * r * r * r + 55.f * n) - 9.f * stepf(80, 10, d); if (low < 1e8f && h > low - 9) h = low - 9; return h;
}
static void place_houses(void)
{
    s_nb = 0; const bool nt = g_td->night; int want = nt ? 300 : 150; memset(s_tile, 0, sizeof s_tile); s_seed = nt ? 777 : 4242;
    for (int t = 0; t < 9000 && s_nb < want; t++) {
        bld_t b = { 0 }; bool near = s_nb < want * 6 / 10; float q = rnd();
        if (near) { const samp_t *s = samp((int)(rnd() * (float)g_ns)); float a = 18 + 95 * q * q, sd = rnd() < 0.5f ? -1.f : 1.f; b.x = s->p[0] + s->r[0] * sd * (s->hw + a); b.z = s->p[2] + s->r[2] * sd * (s->hw + a); b.rot = atan2f(s->t[2], s->t[0]) + (rnd() < 0.2f ? 0.5f : 0); }
        else { b.x = lerpf(g_bx0 - 480, g_bx1 + 480, rnd()); b.z = lerpf(g_bz0 - 480, g_bz1 + 480, rnd()); b.rot = (float)(int)(rnd() * 4) * 0.39f; }
        b.w = 13 + 17 * rnd(); b.d = 13 + 17 * rnd(); float d = track_dist(b.x, b.z, NULL), rad = hypotf(b.w, b.d) * 0.62f; if (d < rad + 5) continue; float y = land_h(b.x, b.z); if (!nt && y > 34) continue;
        b.h = (nt ? 34 : 30) + (nt ? 120 : 92) * powf(rnd(), 1.8f) + (d > 120 ? 22 : 0); if (d < 40) b.h = fminf(b.h, 30 + 62 * rnd()); bool ok = true; for (int i = 0; i < s_nb && ok; i++) ok = hypotf(s_b[i].x - b.x, s_b[i].z - b.z) > (rad + hypotf(s_b[i].w, s_b[i].d) * 0.62f) * 0.86f + 2; if (!ok) continue;
        b.y = nt ? -26.f : y - 5; if (!nt) b.h += 5; b.c = cosf(b.rot); b.s = sinf(b.rot); b.style = (uint8_t)(rnd() * 5); b.tint = (uint8_t)(rnd() * 6); b.seed = s_seed; s_b[s_nb++] = b;
        if (nt) for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) { int u = (int)floorf((b.x + (float)i * rad - s_ox) / TILE), v = (int)floorf((b.z + (float)j * rad - s_oz) / TILE); if (u >= 0 && v >= 0 && u < NTILE && v < NTILE) s_tile[u][v] = 1; }
    }
}

/* ── the sun ── */
typedef struct { float a[3], b[3], r; } seg_t;
#define MAX_SEG 420
static seg_t s_seg[MAX_SEG]; static int s_nseg;
static void shade_seg(const float a[3], const float b[3], float r) { if (s_nseg < MAX_SEG) { seg_t *s = &s_seg[s_nseg++]; memcpy(s->a, a, 12); memcpy(s->b, b, 12); s->r = r; } }
float sun_at(const float p[3])
{
    const float *L = g_look.sun; float k = 1; 
    for (int i = 0; i < g_ns; i += 4) { const samp_t *s = &g_tr[i]; bool tun = s->fl & CF_TUNNEL; float dy = s->p[1] - p[1] + (tun ? 3 : 0); if (dy < 1.6f) continue; float t = dy / L[1], x = p[0] + L[0] * t - s->p[0], z = p[2] + L[2] * t - s->p[2]; if (x * x + z * z > 170) continue; float al = x * s->t[0] + z * s->t[2]; if (fabsf(al) > 4.2f) continue; float la = fabsf(x * s->r[0] + z * s->r[2]) - s->hw - (tun ? 3.0f : 0.4f); k = fminf(k, stepf(-0.7f, 0.5f, la)); if (k <= 0) return 0; }
    for (int i = 0; i < s_nb; i++) {
        const bld_t *b = &s_b[i]; float x = p[0] - b->x, z = p[2] - b->z, along = -(x * L[0] + z * L[2]), top = b->y + b->h - p[1]; if (along < -30 || top < 0 || top < (along - 24) / 2.92f * L[1]) continue; float side = fabsf(x * L[2] - z * L[0]); if (side > 24) continue;
        float lx = x * b->c + z * b->s, lz = -x * b->s + z * b->c, dx = L[0] * b->c + L[2] * b->s, dz = -L[0] * b->s + L[2] * b->c, hw = b->w * 0.5f, hd = b->d * 0.5f, t0 = 0, t1 = 1e9f; float q0 = (-hw - lx) / (dx + 1e-7f), q1 = (hw - lx) / (dx + 1e-7f), r0 = (-hd - lz) / (dz + 1e-7f), r1 = (hd - lz) / (dz + 1e-7f); t0 = fmaxf(t0, fmaxf(fminf(q0, q1), fminf(r0, r1))); t1 = fminf(fmaxf(q0, q1), fmaxf(r0, r1)); if (t0 < 0.5f || t0 >= t1) continue; float c = (top - t0 * L[1]) * 0.5f; if (c > 0) k = fminf(k, 1 - fminf(fminf(c, (t1 - t0) * 0.7f), 1)); if (k <= 0) return 0;
    }
    for (int i = 0; i < s_nseg; i++) {
        const seg_t *s = &s_seg[i]; float d2[3], r[3]; for (int e = 0; e < 3; e++) { d2[e] = s->b[e] - s->a[e]; r[e] = p[e] - s->a[e]; } if (r[0] * r[0] + r[2] * r[2] > 6400) continue; float e = dot3(d2, d2), f = dot3(d2, r), c = dot3(L, r), b = dot3(L, d2), den = e - b * b, t = den > 1e-5f ? clampf((b * f - c * e) / den, 0, 90) : 0, u = clampf((b * t + f) / e, 0, 1); t = fmaxf(b * u - c, 0); if (t < 0.3f) continue;
        float q[3]; for (int m = 0; m < 3; m++) q[m] = r[m] + L[m] * t - d2[m] * u; float w = 0.10f + t * 0.012f; k = fminf(k, stepf(s->r - w, s->r + w, sqrtf(dot3(q, q))));
    }
    return k;
}
float tunnel_k(float u)
{
    int k = (int)(wrapu(u) / STEP), in = 0; for (int i = -5; i <= 5; i++) in += samp(k + i)->fl & CF_TUNNEL ? 1 : 0; return (float)in / 11.f;
}
/* light of the lamps on masts */
float lamps_at(const float p[3])
{
    float l = 0; for (int i = 0; i < s_nlamp; i++) { const lamp_t *a = &s_lamp[i]; if (a->kind == L_BEACON) continue; float x = a->p[0] - p[0], y = a->p[1] - p[1], z = a->p[2] - p[2], d = x * x + y * y + z * z; if (d < 1600 && y > -2) l += 58.f / (34 + d) * stepf(1600, 500, d); } return fminf(l, 1);
}

/* ── building ── */
typedef struct { wv_t *v; uint16_t *ix; int nv, ni; } wb_t;
#define BV 30000
static wb_t s_wb[3], *B;
static bool b_init(void) { for (int i = 0; i < 3; i++) if (!s_wb[i].v) { s_wb[i].v = malloc(BV * sizeof(wv_t)); s_wb[i].ix = malloc(BV * 6 * 2); if (!s_wb[i].v || !s_wb[i].ix) return false; } return true; }
static void b_free(void) { for (int i = 0; i < 3; i++) { free(s_wb[i].v); free(s_wb[i].ix); s_wb[i] = (wb_t){ 0 }; } }
static void b_use(int i) { B = &s_wb[i]; B->nv = B->ni = 0; }
static mesh_t b_end(void) { if (B->nv >= BV) papp_log("skyrift_hd: a piece is too large\n"); return B->ni ? gl_mesh(B->v, (size_t)B->nv * sizeof(wv_t), B->ix, B->ni) : (mesh_t){ 0, 0, 0 }; }
static uint32_t s_tint = 0x808080; static float s_open = 1, s_lampk = -1, s_sunk = -1;      /* below 0: worked out */
static int vert(const float p[3], const float n[3], const float g[3], float u, float v)
{
    if (B->nv >= BV) return 0; wv_t *w = &B->v[B->nv]; memcpy(w->p, p, 12); for (int k = 0; k < 3; k++) { w->n[k] = (int8_t)lrintf(n[k] * 127); w->g[k] = (int8_t)lrintf(g[k] * 127); w->c[k] = (uint8_t)(s_tint >> (16 - 8 * k)); } w->t[0] = u; w->t[1] = v;
    w->n[3] = (int8_t)(127 * clampf(s_open, 0, 1)); w->g[3] = (int8_t)(127 * clampf(s_lampk >= 0 ? s_lampk : (g_td->night ? lamps_at(p) : 0), 0, 1)); float s = s_sunk; if (s < 0) { s = 0; if (dot3(n, g_look.sun) > 0) { float q[3]; for (int k = 0; k < 3; k++) q[k] = p[k] + n[k] * 0.25f; s = sun_at(q); } } w->c[3] = (uint8_t)(255 * s); return B->nv++;
}
static void tri(int a, int b, int c) { if (B->ni + 3 <= BV * 6) { uint16_t *i = B->ix + B->ni; i[0] = (uint16_t)a; i[1] = (uint16_t)b; i[2] = (uint16_t)c; B->ni += 3; } }
/* the side that shows is the one the normal points to */
static void quad(int a, int b, int c, int d)
{
    if (d == a) { quad(a, b, c, c); return; } const wv_t *v = B->v; float x[3], y[3], n[3]; for (int k = 0; k < 3; k++) { x[k] = v[c].p[k] - v[a].p[k]; y[k] = v[d].p[k] - v[b].p[k]; } cross(x, y, n); float s = n[0] * v[a].n[0] + n[1] * v[a].n[1] + n[2] * v[a].n[2]; if (s > 0) { tri(a, b, c); if (d != c) tri(a, c, d); } else { tri(a, c, b); if (d != c) tri(a, d, c); }
}
/* four corners, flat; the picture from (u0, v0) at the first to (u1, v1) at the third; u goes from the first to the second */
static void quad4(const float a[3], const float b[3], const float c[3], const float d[3], float u0, float v0, float u1, float v1, const float want[3])
{
    float g[3], h[3], n[3]; for (int k = 0; k < 3; k++) { g[k] = b[k] - a[k]; h[k] = d[k] - a[k]; } cross(g, h, n); norm3(n); norm3(g); if (want && dot3(n, want) < 0) for (int k = 0; k < 3; k++) n[k] = -n[k]; int q = vert(a, n, g, u0, v0); vert(b, n, g, u1, v0); vert(c, n, g, u1, v1); vert(d, n, g, u0, v1); quad(q, q + 1, q + 2, q + 3);
}
/* a beam from a to b with a rectangle across: right and up directions, half sizes at each end; a strip of the kit's picture on its sides */
static void beam(const float a[3], const float b[3], const float r[3], const float u[3], float w0, float h0, float w1, float h1, float t0, float t1, bool ends)
{
    float c[2][4][3], mid[3], len = 0; static const float q[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }; for (int k = 0; k < 3; k++) { mid[k] = (a[k] + b[k]) * 0.5f; len += (b[k] - a[k]) * (b[k] - a[k]); } len = sqrtf(len);
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) { c[0][i][k] = a[k] + r[k] * w0 * q[i][0] + u[k] * h0 * q[i][1]; c[1][i][k] = b[k] + r[k] * w1 * q[i][0] + u[k] * h1 * q[i][1]; }
    for (int i = 0; i < 4; i++) { int j = (i + 1) & 3; float w[3]; for (int k = 0; k < 3; k++) w[k] = (c[0][i][k] + c[0][j][k] + c[1][i][k] + c[1][j][k]) * 0.25f - mid[k]; quad4(c[0][i], c[0][j], c[1][j], c[1][i], t0, 0, t1, len / 16.f, w); }
    if (ends) for (int e = 0; e < 2; e++) { float w[3]; for (int k = 0; k < 3; k++) w[k] = (e ? b[k] - a[k] : a[k] - b[k]); quad4(c[e][0], c[e][1], c[e][2], c[e][3], t0, 0.05f, t1, 0.10f, w); }
}
static void on_track(int k, float x, float h, float al, float o[3]) { const samp_t *s = samp(k); for (int e = 0; e < 3; e++) o[e] = s->p[e] + s->r[e] * x + s->u[e] * h + s->t[e] * al; }

/* the road: 5 corners across; how light it is comes from the map */
static void road(int k0, int k1, int step)
{
    int row = 0, q0 = B->nv;
    for (int k = k0;; k += step) {
        if (k > k1) k = k1; const samp_t *s = samp(k); for (int i = 0; i < 5; i++) { float x = ((float)i * 0.5f - 1) * s->hw, p[3]; samp_point(k, x, 0, p); s_open = (float)i * 0.25f; s_lampk = 0; s_sunk = (float)(k - k0) / (float)(k1 - k0); vert(p, s->u, s->r, 0.5f + ((float)i * 0.5f - 1) * 0.5f, (float)(k - k0) * STEP / 32.f); } if (row) for (int i = 0; i < 4; i++) { int a = q0 + row * 5 + i; quad(a - 5, a - 4, a + 1, a); } row++; if (k == k1) break; }
    s_open = 1; s_lampk = s_sunk = -1;
}
/* a strip along the track, its cross-section a line from (x0, h0) to (x1, h1), x counted from the road's edge outwards */
static void strip(int k0, int k1, int step, float sd, float x0, float h0, float x1, float h1, float u0, float u1, float open, float lampk, bool in)
{
    int q0 = B->nv, row = 0; float o0 = s_open;
    for (int k = k0;; k += step) {
        if (k > k1) k = k1; const samp_t *s = samp(k); float n[3], g[3], dx = x1 - x0, dh = h1 - h0, l = 1.f / sqrtf(dx * dx + dh * dh); for (int e = 0; e < 3; e++) { g[e] = (s->r[e] * sd * dx + s->u[e] * dh) * l; n[e] = (s->r[e] * sd * dh - s->u[e] * dx) * l * (in ? -1.f : 1.f); }
        for (int i = 0; i < 2; i++) { float p[3]; samp_point(k, sd * (s->hw + (i ? x1 : x0)), i ? h1 : h0, p); s_open = open; float lk = s_lampk; if (lampk >= 0) s_lampk = lampk; vert(p, n, g, i ? u1 : u0, (float)(k - k0) * STEP / 16.f); s_lampk = lk; } if (row) { int a = q0 + row * 2; quad(a - 2, a - 1, a + 1, a); } row++; if (k == k1) break; }
    s_open = o0;
}
static void kit(int c, int step, int lod)
{
    int k0 = c * CHUNK, k1 = k0 + CHUNK < g_ns ? k0 + CHUNK : g_ns; const bool nt = g_td->night; s_tint = 0x808080;
    for (int s = -1; s <= 1; s += 2) {
        float sd = (float)s; strip(k0, k1, step, sd, 0, 0, 0.12f, WALL_H, KIT_WALL0, KIT_WALL1, 0.8f, -1, true); strip(k0, k1, step, sd, 0.12f, WALL_H, 0.46f, WALL_H, KIT_CAP0, KIT_CAP1, 1, -1, false); strip(k0, k1, step, sd, 0.46f, WALL_H, 0.66f, 0.1f, KIT_OUT0, lerpf(KIT_OUT0, KIT_OUT1, 0.5f), 0.9f, nt ? 0.12f : 0, false); strip(k0, k1, step, sd, 0.66f, 0.1f, 0.30f, -SLAB, lerpf(KIT_OUT0, KIT_OUT1, 0.5f), KIT_OUT1, 0.6f, 0, false);
        int n = 0; for (int k = k0;; k += step) { if (k > k1) k = k1; const samp_t *q = samp(k); float p[3], nn[3]; for (int e = 0; e < 3; e++) nn[e] = -q->u[e]; s_open = 0.45f; s_lampk = nt ? 0.10f : 0.02f; samp_point(k, sd * (q->hw + 0.30f), -SLAB, p); int a = vert(p, nn, q->r, KIT_UND0, (float)(k - k0) * STEP / 16.f); samp_point(k, 0, -SLAB - 0.45f, p); vert(p, nn, q->r, KIT_UND1, (float)(k - k0) * STEP / 16.f); s_open = 1; s_lampk = -1; if (n++) quad(a - 2, a - 1, a + 1, a); if (k == k1) break; }
    }
    /* tunnels */
    for (int k = k0; k < k1;) {
        if (!(samp(k)->fl & CF_TUNNEL)) { k++; continue; } int e = k; while (e < k1 && samp(e)->fl & CF_TUNNEL) e++;
        for (int s = -1; s <= 1; s += 2) {
            float sd = (float)s; int st = step > 4 ? 4 : step; s_sunk = 0; strip(k, e, st, sd, 0.46f, WALL_H, 0.60f, 4.4f, KIT_OUT0, KIT_OUT1, 0.25f, 0.42f, true); int q = B->nv, n = 0; static const float cx[3] = { 1, 0.62f, 0 }, ch[3] = { 4.4f, TUN_H - 0.2f, TUN_H + 0.35f }, cu[3] = { 0.86f, 0.45f, 0.0f };
            for (int i = k;; i += st) { if (i > e) i = e; const samp_t *m = samp(i); for (int j = 0; j < 3; j++) { float p[3], nn[3]; samp_point(i, sd * (j ? m->hw * cx[j] : m->hw + 0.6f), ch[j], p); for (int f = 0; f < 3; f++) nn[f] = -m->u[f] * (j ? 0.95f : 0.5f) - m->r[f] * sd * (j == 2 ? 0 : j ? 0.3f : 0.86f); s_open = 0.22f; s_lampk = j == 1 ? 0.62f : 0.42f; vert(p, nn, m->r, lerpf(KIT_UND0, KIT_UND1, cu[j]), (float)(i - k) * STEP / 16.f); } if (n++) for (int j = 0; j < 2; j++) { int a = q + (n - 1) * 3 + j; quad(a - 3, a - 2, a + 1, a); } if (i == e) break; }
            s_open = 1; s_lampk = -1; s_sunk = -1;
            /* light along the edge of its roof */
            for (int i = k; i < e; i += st) { int j = i + st < e ? i + st : e; const samp_t *a = samp(i), *b = samp(j); float p[4][3]; samp_point(i, sd * (a->hw * 0.66f + 0.10f), TUN_H - 0.36f, p[0]); samp_point(i, sd * (a->hw * 0.66f - 0.22f), TUN_H - 0.30f, p[1]); samp_point(j, sd * (b->hw * 0.66f - 0.22f), TUN_H - 0.30f, p[2]); samp_point(j, sd * (b->hw * 0.66f + 0.10f), TUN_H - 0.36f, p[3]); const float dn[3] = { 0, -1, 0 }; quad4(p[0], p[1], p[2], p[3], KIT_LIT4, 0, KIT_LIT5, 0.1f, dn); }
            /* outside: a shell */
            strip(k, e, st, sd, 0.66f, 0.1f, 1.7f, 4.8f, KIT_OUT0, KIT_OUT1, 0.9f, 0.1f, false); q = B->nv; n = 0; static const float ox[3] = { 1.7f, -2.2f, 0 }, oh[3] = { 4.8f, TUN_H + 1.1f, TUN_H + 1.7f };
            for (int i = k;; i += st) { if (i > e) i = e; const samp_t *m = samp(i); for (int j = 0; j < 3; j++) { float p[3], nn[3]; samp_point(i, j == 2 ? 0 : sd * (m->hw + ox[j]), oh[j], p); for (int f = 0; f < 3; f++) nn[f] = m->u[f] * (j ? 0.9f : 0.5f) + m->r[f] * sd * (j == 2 ? 0 : j ? 0.42f : 0.86f); vert(p, nn, m->r, lerpf(KIT_MET0, KIT_MET1, (float)j * 0.5f), (float)(i - k) * STEP / 16.f); } if (n++) for (int j = 0; j < 2; j++) { int a = q + (n - 1) * 3 + j; quad(a - 3, a - 2, a + 1, a); } if (i == e) break; }
        }
        /* hoops of light every 8 m; at each end a frame */
        for (int i = k; i <= e; i++) {
            bool end = (i == k && !(samp(i - 1)->fl & CF_TUNNEL)) || (i == e && !(samp(i)->fl & CF_TUNNEL)); if (!end && ((i - k0) & 3 || lod > 1 || i == e)) continue; const samp_t *m = samp(i); float hw = m->hw; const float P[6][2] = { { -hw - 0.5f, WALL_H }, { -hw - 0.55f, 4.3f }, { -hw * 0.62f, TUN_H - 0.25f }, { hw * 0.62f, TUN_H - 0.25f }, { hw + 0.55f, 4.3f }, { hw + 0.5f, WALL_H } };
            if (!end) { for (int j = 0; j < 5; j++) { float a[4][3], w[3]; for (int e2 = 0; e2 < 4; e2++) { const float *q = P[j + (e2 == 1 || e2 == 2)]; on_track(i, q[0] * 0.985f, q[1] - 0.05f * (q[1] > 5 ? 1 : 0), e2 < 2 ? -0.11f : 0.11f, a[e2]); } for (int f = 0; f < 3; f++) w[f] = samp(i)->p[f] + samp(i)->u[f] * 3 - a[0][f]; quad4(a[0], a[1], a[2], a[3], (i - k0) & 7 ? KIT_LIT2 : KIT_LIT0, 0, (i - k0) & 7 ? KIT_LIT3 : KIT_LIT1, 0.05f, w); } continue; }
            float f = i == k ? -1.f : 1.f; for (int j = -1; j < 6; j++) { float in[2][2], ou[2][2], a[4][3], w[3]; for (int e2 = 0; e2 < 2; e2++) { int q = j + e2; float x = q < 0 ? -hw - 0.5f : q > 5 ? hw + 0.5f : P[q][0], h = q < 0 || q > 5 ? -0.8f : P[q][1]; in[e2][0] = x; in[e2][1] = h; float sx = x < 0 ? -1.f : 1.f; ou[e2][0] = h > 5 ? x * 1.16f : x + sx * 1.9f; ou[e2][1] = h > 5 ? h + 2.0f : h > 3 ? h + 1.0f : h; }
                for (int q = 0; q < 3; q++) w[q] = m->t[q] * f; on_track(i, in[0][0], in[0][1], f * 0.5f, a[0]); on_track(i, in[1][0], in[1][1], f * 0.5f, a[1]); on_track(i, ou[1][0], ou[1][1], f * 0.5f, a[2]); on_track(i, ou[0][0], ou[0][1], f * 0.5f, a[3]); quad4(a[3], a[0], a[1], a[2], KIT_MET0, 0, KIT_MET1, 0.3f, w); float b[4][3]; for (int q = 0; q < 2; q++) { float x = lerpf(in[q][0], ou[q][0], 0.12f), h = lerpf(in[q][1], ou[q][1], 0.12f), x2 = lerpf(in[q][0], ou[q][0], 0.30f), h2 = lerpf(in[q][1], ou[q][1], 0.30f); on_track(i, x, h, f * 0.55f, b[q ? 1 : 0]); on_track(i, x2, h2, f * 0.55f, b[q ? 2 : 3]); } if (j >= 0 && j < 5) quad4(b[3], b[0], b[1], b[2], KIT_LIT0, 0, KIT_LIT1, 0.1f, w);
                float d[4][3]; on_track(i, in[0][0], in[0][1], f * 0.5f, d[0]); on_track(i, in[1][0], in[1][1], f * 0.5f, d[1]); on_track(i, in[1][0], in[1][1], 0, d[2]); on_track(i, in[0][0], in[0][1], 0, d[3]); for (int q = 0; q < 3; q++) w[q] = m->p[q] + m->u[q] * 3 - d[0][q]; quad4(d[0], d[1], d[2], d[3], KIT_MET0, 0, KIT_MET1, 0.05f, w); for (int q = 0; q < 2; q++) { on_track(i, ou[q][0], ou[q][1], f * 0.5f, d[q]); on_track(i, ou[1 - q][0], ou[1 - q][1], -f * 1.5f, d[2 + q]); } for (int q = 0; q < 3; q++) w[q] = -(m->p[q] + m->u[q] * 3 - d[0][q]); quad4(d[0], d[1], d[2], d[3], KIT_MET0, 0, KIT_MET1, 0.1f, w); }
        }
        k = e;
    }
}

/* what stands on the track: columns below, masts with lamps, arches, the start; signs. dry: only their shadows and lamps */
static const float k_upv[3] = { 0, 1, 0 };
typedef struct { int k; float sd; } mast_t;
static bool mast_at(int k, float *sd)
{
    int n = g_td->night ? 20 : 30; if (k % n != n / 2) return false; *sd = (k / n) & 1 ? 1.f : -1.f; if (tunnel_k((float)k * STEP) > 0) return false; const samp_t *s = samp(k); return crossing(k, s->p[0] + s->r[0] * *sd * 8, s->p[2] + s->r[2] * *sd * 8, 5, true) > 1e8f && k > 8 && k < g_ns - 8 && !(k % 110 > 48 && k % 110 < 62);
}
static bool arch_at(int k) { return k % 110 == 55 && k > 20 && tunnel_k((float)k * STEP) == 0 && crossing(k, samp(k)->p[0], samp(k)->p[2], 8, true) > 1e8f; }
static void mast(int k, float sd, bool dry)
{
    const samp_t *s = samp(k); static const float P[6][2] = { { 0.95f, -0.7f }, { 1.05f, 3.2f }, { 0.85f, 5.8f }, { 0.1f, 7.3f }, { -1.2f, 8.0f }, { -2.7f, 8.2f } }; float p[6][3]; for (int i = 0; i < 6; i++) on_track(k, sd * (s->hw + P[i][0]), P[i][1], 0, p[i]);
    if (dry) { for (int i = 0; i < 5; i++) shade_seg(p[i], p[i + 1], 0.16f); if (s_nlamp < MAX_LAMPS) { lamp_t *l = &s_lamp[s_nlamp++]; on_track(k, sd * (s->hw - 2.2f), 7.95f, 0, l->p); l->kind = L_MAST; } return; }
    for (int i = 0; i < 5; i++) { float d[3], u[3]; for (int e = 0; e < 3; e++) d[e] = p[i + 1][e] - p[i][e]; norm3(d); cross(d, s->t, u); norm3(u); float w = lerpf(0.24f, 0.10f, (float)i / 5), w1 = lerpf(0.24f, 0.10f, (float)(i + 1) / 5); beam(p[i], p[i + 1], s->t, u, w * 1.5f, w, w1 * 1.5f, w1, KIT_MET0, KIT_MET1, false); }
    float a[3], b[3]; on_track(k, sd * (s->hw - 1.3f), 8.05f, 0, a); on_track(k, sd * (s->hw - 3.0f), 8.15f, 0, b); beam(a, b, s->t, s->u, 0.34f, 0.08f, 0.26f, 0.05f, KIT_MET0, KIT_MET1, true); float q[4][3]; on_track(k, sd * (s->hw - 1.4f), 7.95f, -0.26f, q[0]); on_track(k, sd * (s->hw - 1.4f), 7.95f, 0.26f, q[1]); on_track(k, sd * (s->hw - 2.9f), 8.06f, 0.2f, q[2]); on_track(k, sd * (s->hw - 2.9f), 8.06f, -0.2f, q[3]); float dn[3]; for (int e = 0; e < 3; e++) dn[e] = -s->u[e]; quad4(q[0], q[1], q[2], q[3], KIT_LIT4, 0, KIT_LIT5, 0.05f, dn);
}
static void arch(int k, bool dry, bool start)
{
    const samp_t *s = samp(k); float hw = s->hw, H0 = start ? 8.4f : 9.0f; enum { NA = 12 }; float p[NA + 1][3]; for (int i = 0; i <= NA; i++) { float a = PI_F * (float)i / NA, c = cosf(a), q = powf(fabsf(c), 0.62f) * (c > 0 ? -1.f : 1.f); on_track(k, (hw + 1.8f) * (i == NA / 2 ? 0 : q), -0.9f + (H0 + 0.9f) * powf(fmaxf(sinf(a), 0), 0.60f), 0, p[i]); }
    if (dry) { for (int i = 0; i < NA; i++) shade_seg(p[i], p[i + 1], abs(2 * i + 1 - NA) < 5 ? 0.8f : 0.55f); for (int i = -1; i <= 1; i += 2) if (s_nlamp < MAX_LAMPS) { lamp_t *l = &s_lamp[s_nlamp++]; on_track(k, (float)i * hw * 0.45f, H0 - 0.8f, 0, l->p); l->kind = L_ARCH; } return; }
    for (int i = 0; i < NA; i++) { float d[3], u[3]; for (int e = 0; e < 3; e++) d[e] = p[i + 1][e] - p[i][e]; norm3(d); cross(s->t, d, u); norm3(u); float w = 0.62f, h = 0.36f; beam(p[i], p[i + 1], s->t, u, w, h, w, h, KIT_MET0, KIT_MET1, false);
        /* light on its inner side and at its front edge */
        float a[4][3], in[3]; for (int e = 0; e < 3; e++) in[e] = s->p[e] + s->u[e] * 3 - (p[i][e] + p[i + 1][e]) * 0.5f; float sg = dot3(in, u) > 0 ? 1.f : -1.f; for (int e = 0; e < 3; e++) { a[0][e] = p[i][e] + u[e] * sg * (h + 0.02f) - s->t[e] * 0.16f; a[1][e] = p[i][e] + u[e] * sg * (h + 0.02f) + s->t[e] * 0.16f; a[2][e] = p[i + 1][e] + u[e] * sg * (h + 0.02f) + s->t[e] * 0.16f; a[3][e] = p[i + 1][e] + u[e] * sg * (h + 0.02f) - s->t[e] * 0.16f; } quad4(a[0], a[1], a[2], a[3], KIT_LIT0, 0, KIT_LIT1, 0.1f, in);
        for (int f = -1; f <= 1; f += 2) { float w2[3]; for (int e = 0; e < 3; e++) { w2[e] = s->t[e] * (float)f; float z = s->t[e] * (float)f * (w + 0.02f); a[0][e] = p[i][e] + z + u[e] * sg * (h - 0.04f); a[1][e] = p[i][e] + z + u[e] * sg * (h - 0.16f); a[2][e] = p[i + 1][e] + z + u[e] * sg * (h - 0.16f); a[3][e] = p[i + 1][e] + z + u[e] * sg * (h - 0.04f); } quad4(a[0], a[1], a[2], a[3], KIT_LIT2, 0, KIT_LIT3, 0.1f, w2); } }
    if (start) {                                       /* chequers and the places on the grid */
        const float up = 0.022f; for (int i = 0; i < 16; i++) for (int j = 0; j < 3; j++) { float x0 = -hw + 0.8f + (2 * hw - 1.6f) * (float)i / 16, x1 = -hw + 0.8f + (2 * hw - 1.6f) * (float)(i + 1) / 16, a[4][3]; float z = (float)j * 0.85f - 1.3f; on_track(k, x0, up, z, a[0]); on_track(k, x1, up, z, a[1]); on_track(k, x1, up, z + 0.85f, a[2]); on_track(k, x0, up, z + 0.85f, a[3]); s_tint = (i + j) & 1 ? 0x101014 : (g_td->night ? 0x9098A8 : 0xA8A8AC); quad4(a[0], a[1], a[2], a[3], 0.80f, 0.1f, 0.805f, 0.105f, s->u); } s_tint = 0x808080;
    }
}
static void grid_marks(int c)
{
    for (int i = 0; i < NSHIPS; i++) { float d = -14.f - 11.f * (float)(i / 2) - (float)(i & 1) * 5.5f + 3.6f, u = wrapu(d); int k = (int)(u / STEP); if (k / CHUNK != c) continue; float al = u - (float)k * STEP, x = (i & 1 ? 0.4f : -0.4f) * samp(k)->hw; const float up = 0.022f; static const float R[4][4] = { { -1.8f, 1.8f, 0, 0.16f }, { -1.8f, -1.64f, -1.6f, 0 }, { 1.64f, 1.8f, -1.6f, 0 }, { -0.4f, 0.4f, -0.7f, -0.55f } }; s_tint = g_td->night ? 0x8890A0 : 0xA8A8AC; for (int q = 0; q < 4; q++) { float a[4][3]; on_track(k, x + R[q][0], up, al + R[q][2], a[0]); on_track(k, x + R[q][1], up, al + R[q][2], a[1]); on_track(k, x + R[q][1], up, al + R[q][3], a[2]); on_track(k, x + R[q][0], up, al + R[q][3], a[3]); quad4(a[0], a[1], a[2], a[3], 0.80f, 0.1f, 0.805f, 0.105f, samp(k)->u); } s_tint = 0x808080; }
}
static void column(int k, int lod)
{
    const samp_t *s = samp(k); float low = crossing(k, s->p[0], s->p[2], 3, false); if (low < 1e8f) return; float a[3], b[3], f[3] = { s->t[0], 0, s->t[2] }, r[3] = { -s->t[2], 0, s->t[0] }; norm3(f); norm3(r); on_track(k, 0, -SLAB - 1.6f, 0, a); memcpy(b, a, 12); b[1] = g_td->night ? FLOOR_Y - 1 : land_h(b[0], b[2]) - 2; s_open = 0.8f; float o = s_lampk; s_lampk = g_td->night ? 0.10f : 0;
    beam(b, a, r, f, 1.5f, 1.1f, 0.95f, 0.75f, KIT_OUT0 + 0.03f, KIT_OUT1, false); for (int q = -1; q <= 1; q += 2) { float c[3], d[3], e[3], u[3]; on_track(k, (float)q * 0.6f, -SLAB - 2.6f, 0, c); on_track(k, (float)q * (s->hw - 0.6f), -SLAB + 0.1f, 0, d); for (int m = 0; m < 3; m++) e[m] = d[m] - c[m]; norm3(e); cross(e, f, u); beam(c, d, f, u, 0.55f, 0.55f, 0.38f, 0.25f, KIT_MET0, KIT_MET1, false); }
    if (lod < 2) { float c[3]; memcpy(c, a, 12); c[1] -= 0.6f; float e[3] = { c[0], c[1] - 0.9f, c[2] }; beam(e, c, r, f, 1.35f, 1.15f, 1.35f, 1.15f, KIT_LIT0, KIT_LIT1, true); } s_open = 1; s_lampk = o;
}
/* signs: k, side, which picture */
static bool sign_at(int k, float *sd, int *pic)
{
    if (k % 22 != 11 || k < 16 || k > g_ns - 30) return false; const samp_t *s = samp(k); if (tunnel_k((float)k * STEP) > 0 || crossing(k, s->p[0], s->p[2], 14, true) < 1e8f || k % 110 == 55) return false; float cv = 0; for (int i = 0; i < 24; i++) cv += samp(k + i)->curv / 24; int id = k / 22; if (fabsf(cv) < 1 / 170.f && id % 3) return false; *sd = fabsf(cv) > 1 / 300.f ? (cv > 0 ? -1.f : 1.f) : (id & 1 ? 1.f : -1.f); *pic = (id * 5 + 1) % NSIGNS; return true;
}
static void sign_frame(int k, float sd, float q[4][3], float n[3])
{
    const samp_t *s = samp(k); const float w = 11.5f, h = w / 4, lo = 2.0f; float a[3]; on_track(k, sd * (s->hw + 1.6f), lo, 0, a); float r[3]; for (int e = 0; e < 3; e++) { r[e] = s->r[e] * sd * 0.72f + s->t[e] * 0.69f; } for (int e = 0; e < 3; e++) { q[0][e] = a[e]; q[1][e] = a[e] + r[e] * w; q[2][e] = q[1][e] + s->u[e] * h; q[3][e] = a[e] + s->u[e] * h; } cross(r, s->u, n); norm3(n); if (dot3(n, s->t) > 0) for (int e = 0; e < 3; e++) n[e] = -n[e];
}
static void sign_kit(int k, float sd, bool dry)
{
    float q[4][3], n[3]; const samp_t *s = samp(k); sign_frame(k, sd, q, n); float c[2][3]; for (int i = 0; i < 2; i++) for (int e = 0; e < 3; e++) c[i][e] = (q[i ? 1 : 0][e] + q[i ? 2 : 3][e]) * 0.5f - n[e] * 0.22f;
    if (dry) { shade_seg(c[0], c[1], 1.5f); return; } float al[3]; for (int e = 0; e < 3; e++) al[e] = n[e]; beam(c[0], c[1], al, s->u, 0.18f, 1.62f, 0.18f, 1.62f, KIT_MET0, KIT_MET1, true); for (int i = 0; i < 2; i++) { float a[3], b[3], t = i ? 0.55f : 0.12f; for (int e = 0; e < 3; e++) { a[e] = lerpf(c[0][e], c[1][e], t) - s->u[e] * 1.2f; } on_track(k, sd * (s->hw + 0.2f), -0.6f, i ? 1.2f : -0.4f, b); beam(b, a, s->t, s->r, 0.16f, 0.16f, 0.12f, 0.12f, KIT_MET0, KIT_MET1, false); }
}
static void things(int c, int lod, bool dry)
{
    int k0 = c * CHUNK, k1 = k0 + CHUNK < g_ns ? k0 + CHUNK : g_ns; float sd; int pic; for (int k = k0; k < k1; k++) { if (mast_at(k, &sd)) mast(k, sd, dry); if (arch_at(k)) arch(k, dry, false); if (k == 0) arch(0, dry, true); if (sign_at(k, &sd, &pic)) sign_kit(k, sd, dry); if (!dry && k % 12 == 6) column(k, lod); } if (!dry && lod < 2) grid_marks(c);
}

/* ── the map of the road's light: along x, across y ── */
#define LMW 2048
#define LMH 32
static void lmap_row(int i, void *ctx)                 /* one place along the road */
{
    uint8_t *px = ctx; float u = ((float)i + 0.5f) / LMW * g_len; frame_t f; track_frame(u, &f); const bool nt = g_td->night; float tk = tunnel_k(u), roof = 0; int k = (int)(u / STEP); { float y = crossing(k, f.p[0], f.p[2], 2, true); if (y < 1e8f) roof = stepf(26, 6, y - f.p[1]) * 0.55f; }
    float lx = dot3(g_look.sun, f.r), ly = dot3(g_look.sun, f.u);
    for (int j = 0; j < LMH; j++) {
        float x = (((float)j + 0.5f) / LMH * 2 - 1) * f.hw, d = f.hw - fabsf(x), p[3], s = 1; for (int e = 0; e < 3; e++) p[e] = f.p[e] + f.r[e] * x + f.u[e] * 0.05f; if (ly <= 0) s = 0; else if (fabsf(lx) > 1e-4f) { float t = (lx > 0 ? f.hw - x : f.hw + x) / fabsf(lx), h = t * ly; s = stepf(WALL_H - 0.14f, WALL_H + 0.14f, h); } if (tk > 0.99f) s = 0; if (s > 0) s *= sun_at(p);
        float open = (0.96f - 0.34f * expf(-d / 0.8f)) * (1 - roof); open = lerpf(open, 0.22f, tk); float lm = nt ? lamps_at(p) : 0; float strip = 0.50f + 0.24f * expf(-(fabsf(x) - f.hw * 0.62f) * (fabsf(x) - f.hw * 0.62f) / 5.f); lm = lerpf(lm, strip, tk); uint8_t *o = px + 4 * (j * LMW + i); o[0] = (uint8_t)(255 * clampf(open, 0, 1)); o[1] = (uint8_t)(255 * s); o[2] = (uint8_t)(255 * clampf(lm, 0, 1)); o[3] = 255;
    }
}
static void lmap(void)
{
    uint8_t *p = malloc(LMW * LMH * 4); par_for(LMW, lmap_row, p); if (g_tex[T_LIGHT]) glDeleteTextures(1, &g_tex[T_LIGHT]); g_tex[T_LIGHT] = gl_tex(TX_RGBA, LMW, LMH, p, true, false); gl_bind(0, GL_TEXTURE_2D, g_tex[T_LIGHT]); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); free(p);
}

/* ── houses ── */
/* walls round an outline, from y0 to y1, k0 and k1: how wide below and above; windows on them */
static void walls(const bld_t *b, const float (*o)[2], int n, float y0, float y1, float k0, float k1, float u0, bool smooth)
{
    float u = u0, v0 = (y0 - b->y) / FACE_M + (float)(b->seed >> 9 & 15) / 16, v1 = v0 + (y1 - y0) / FACE_M; (void)smooth;
    for (int i = 0; i < n; i++) {
        const float *p = o[i], *q = o[(i + 1) % n]; float len = hypotf(q[0] - p[0], q[1] - p[1]), w = len < 5 ? len / FACE_M : roundf(len / 4) * 4 / FACE_M; if (w <= 0) w = 0.03f; float P[4][3]; const float *e[4] = { p, q, q, p }; for (int c = 0; c < 4; c++) { float k = c < 2 ? k0 : k1, X = e[c][0] * k, Z = e[c][1] * k; P[c][0] = b->x + X * b->c - Z * b->s; P[c][2] = b->z + X * b->s + Z * b->c; P[c][1] = c < 2 ? y0 : y1; }
        /* the picture's x must go so that its y goes up */
        float want[3] = { (P[0][0] + P[1][0]) * 0.5f - b->x, 0, (P[0][2] + P[1][2]) * 0.5f - b->z }, g[3], h[3], nn[3]; for (int e2 = 0; e2 < 3; e2++) { g[e2] = P[1][e2] - P[0][e2]; h[e2] = P[3][e2] - P[0][e2]; } cross(g, h, nn); norm3(nn); norm3(g); float fl = 1; if (dot3(nn, want) < 0) { fl = -1; for (int e2 = 0; e2 < 3; e2++) { nn[e2] = -nn[e2]; g[e2] = -g[e2]; } } float ua = fl > 0 ? u : u + w, ub = fl > 0 ? u + w : u;
        float op = s_open; s_open = op * clampf(0.55f + (y0 - b->y) / 60, 0.5f, 1); int a = vert(P[0], nn, g, ua, v0); vert(P[1], nn, g, ub, v0); s_open = op; vert(P[2], nn, g, ub, v1); vert(P[3], nn, g, ua, v1); quad(a, a + 1, a + 2, a + 3); u += w + 0.0625f * (float)(1 + (b->seed >> i & 3));
    }
}
static void roof(const bld_t *b, const float (*o)[2], int n, float y, float k)
{
    const float g[3] = { 1, 0, 0 }; float c[3] = { b->x, y, b->z }; uint32_t t = s_tint; s_tint = shade_rgb(t, 0.72f); int m = vert(c, k_upv, g, 0.0025f, 0.005f), first = B->nv; for (int i = 0; i <= n; i++) { const float *q = o[i % n]; float X = q[0] * k, Z = q[1] * k, p[3] = { b->x + X * b->c - Z * b->s, y, b->z + X * b->s + Z * b->c }; vert(p, k_upv, g, 0.0030f, 0.005f); } s_tint = t;
    for (int i = 0; i < n; i++) quad(m, first + i, first + i + 1, m);
}
static void boxed(const bld_t *b, float x, float z, float w, float d, float y0, float y1, float u, float v, bool lit)      /* a small box, one colour: the point u, v of the picture */
{
    float c[8][3]; for (int i = 0; i < 8; i++) { float X = x + (i & 1 ? w : -w), Z = z + (i & 2 ? d : -d); c[i][0] = b->x + X * b->c - Z * b->s; c[i][2] = b->z + X * b->s + Z * b->c; c[i][1] = i & 4 ? y1 : y0; } static const uint8_t f[5][4] = { { 0, 1, 5, 4 }, { 1, 3, 7, 5 }, { 3, 2, 6, 7 }, { 2, 0, 4, 6 }, { 4, 5, 7, 6 } }; float m[3] = { (c[0][0] + c[3][0]) * 0.5f, (y0 + y1) * 0.5f, (c[0][2] + c[3][2]) * 0.5f }; (void)lit;
    for (int i = 0; i < 5; i++) { float q[3]; for (int e = 0; e < 3; e++) q[e] = (c[f[i][0]][e] + c[f[i][2]][e]) * 0.5f - m[e]; quad4(c[f[i][0]], c[f[i][1]], c[f[i][2]], c[f[i][3]], u, v, u + 0.0005f, v + 0.0005f, q); }
}
#define PLAIN_U 0.0028f                                /* a spot of the houses' picture without windows; its two lit spots */
#define PLAIN_V 0.0060f
#define NEON_U  0.9060f
#define NEON2_U 0.9690f
#define NEON_V  0.9690f
static void house(const bld_t *b, int lod)
{
    static const uint32_t day[6] = { 0x90887E, 0x7E8490, 0x9A9084, 0x74808E, 0x8E7E74, 0x86888E }, night[6] = { 0x444A5C, 0x3C4458, 0x505064, 0x343C52, 0x4A4258, 0x40485C }; const bool nt = g_td->night; s_tint = nt ? night[b->tint] : day[b->tint]; s_lampk = nt ? 0.05f : 0; float hw = b->w * 0.5f, hd = b->d * 0.5f, top = b->y + b->h, u = (float)(b->seed >> 13 & 15) / 16; float o[16][2]; int n = 0;
    if (b->style == 1 || b->style == 4) { n = lod ? 8 : 12; for (int i = 0; i < n; i++) { float a = PI2 * ((float)i + 0.5f) / (float)n; o[i][0] = hw * cosf(a); o[i][1] = hd * sinf(a); } } else { float c = b->style == 2 ? 3.2f : 1.2f; const float q[8][2] = { { -hw + c, -hd }, { hw - c, -hd }, { hw, -hd + c }, { hw, hd - c }, { hw - c, hd }, { -hw + c, hd }, { -hw, hd - c }, { -hw, -hd + c } }; memcpy(o, q, sizeof q); n = 8; }
    const float (*O)[2] = (const float (*)[2])o; float y = b->y;
    float steps[5][2]; int ns = 0; switch (b->style) { case 0: steps[ns][0] = 0.55f; steps[ns++][1] = 1; steps[ns][0] = 0.80f; steps[ns++][1] = 0.82f; steps[ns][0] = 1; steps[ns++][1] = 0.58f; break; case 1: steps[ns][0] = 1; steps[ns++][1] = 0.92f; break; case 2: steps[ns][0] = 0.78f; steps[ns++][1] = 1; steps[ns][0] = 1; steps[ns++][1] = 0.74f; break; case 3: steps[ns][0] = 1; steps[ns++][1] = 0.96f; break; default: steps[ns][0] = 0.40f; steps[ns++][1] = 1; steps[ns][0] = 0.74f; steps[ns++][1] = 0.84f; steps[ns][0] = 1; steps[ns++][1] = 0.66f; }
    for (int i = 0; i < ns; i++) {
        float y1 = b->y + b->h * steps[i][0], k = steps[i][1], kt = b->style == 1 ? 0.80f : k; walls(b, O, n, y, y1, k, kt, u, false); roof(b, O, n, y1, kt); if (!lod) { uint32_t t = s_tint; s_tint = mix_rgb(t, nt ? 0x606880 : 0xB0A8A0, 0.4f); walls(b, O, n, y1 - 0.2f, y1 + 1.1f, kt * 1.03f, kt * 1.03f, 0, false); { /* the rim's windows are out of place: one colour */ int m = n * 4; for (int q = B->nv - m; q < B->nv; q++) { B->v[q].t[0] = PLAIN_U; B->v[q].t[1] = PLAIN_V; } } s_tint = t; } y = y1;
    }
    float kt = b->style == 1 ? 0.80f : steps[ns - 1][1]; if (lod) { s_lampk = -1; return; }
    /* a base, things on the roof, a mast; at night lines of light */
    uint32_t t = s_tint; s_tint = mix_rgb(t, 0x202228, 0.35f); boxed(b, 0, 0, hw * 1.10f, hd * 1.10f, b->y, b->y + 5, PLAIN_U, PLAIN_V, false); s_tint = shade_rgb(t, 0.8f); uint32_t r = b->seed; for (int i = 0; i < 3; i++) { r = r * 1664525u + 1013904223u; float x = ((float)(r >> 8 & 255) / 255 - 0.5f) * hw * kt, z = ((float)(r >> 16 & 255) / 255 - 0.5f) * hd * kt, s = 1.2f + (float)(r >> 24) / 110.f; boxed(b, x, z, s, s * 0.7f, top, top + s * 1.1f, PLAIN_U, PLAIN_V, false); }
    if (b->h > 62) { boxed(b, hw * 0.1f, 0, 0.35f, 0.35f, top, top + b->h * 0.22f, PLAIN_U, PLAIN_V, false); boxed(b, hw * 0.1f, 0, 0.12f, 0.12f, top + b->h * 0.22f, top + b->h * 0.34f, PLAIN_U, PLAIN_V, false); if (s_nlamp < MAX_LAMPS) { lamp_t *l = &s_lamp[s_nlamp++]; l->kind = L_BEACON; l->p[0] = b->x + hw * 0.1f * b->c; l->p[2] = b->z + hw * 0.1f * b->s; l->p[1] = top + b->h * 0.34f + 0.5f; } }
    if (nt ? (b->seed >> 20 & 3) != 0 : (b->seed >> 20 & 7) == 0) { float U = b->seed >> 23 & 1 ? NEON_U : NEON2_U; if (b->style != 1 && b->style != 4) { for (int i = 0; i < 4; i++) { if (b->seed >> (24 + i) & 1) continue; boxed(b, (i & 1 ? hw : -hw) * 0.965f, (i & 2 ? hd : -hd) * 0.965f, 0.42f, 0.42f, b->y + 6, b->y + b->h * steps[0][0], U, NEON_V, true); } } else for (int i = 0; i < 3; i++) { float yy = lerpf(b->y + 12, b->y + b->h * steps[0][0] - 3, (float)i / 2.f), kk = (b->style == 1 ? lerpf(0.92f, 0.80f, (yy - b->y) / b->h) : 1) * 1.03f; walls(b, O, n, yy, yy + 0.7f, kk, kk, 0, false); for (int q = B->nv - n * 4; q < B->nv; q++) { B->v[q].t[0] = U; B->v[q].t[1] = NEON_V; } } }
    s_tint = t; s_lampk = -1;
}

/* ── land and quays ── */
typedef struct { float *h; int n; float x0, z0, s; } hf_t;
static void hf_row(int j, void *ctx) { hf_t *f = ctx; for (int i = 0; i < f->n; i++) f->h[j * f->n + i] = land_h(f->x0 + (float)i * f->s, f->z0 + (float)j * f->s); }
static void land(int ci, int cj, const float *h, int hn, int step)      /* h: heights of this cell with one more all round, 12.8 m apart */
{
    const float s = 12.8f; int q0 = B->nv, m = 20 / step + 1; float x0 = s_ox + (float)ci * CELL, z0 = s_oz + (float)cj * CELL;
#define HT(i, j) h[((j) + 1) * hn + (i) + 1]
    for (int j = 0; j < m; j++) for (int i = 0; i < m; i++) { int a = i * step, b = j * step; float p[3] = { x0 + (float)a * s, HT(a, b), z0 + (float)b * s }, n[3] = { HT(a - 1, b) - HT(a + 1, b), 2 * s, HT(a, b - 1) - HT(a, b + 1) }, g[3]; norm3(n); g[0] = n[1]; g[1] = -n[0]; g[2] = 0; norm3(g); float st = stepf(0.86f, 0.62f, n[1]), hi = stepf(10, 70, p[1]), v = fbm2(p[0] / 90 + 60, p[2] / 90 + 60, 128, 128, 3, 1007); s_tint = mix_rgb(mix_rgb(0x7A7A66, 0x8C8078, clampf(0.5f + v, 0, 1)), 0x84706C, st); s_tint = mix_rgb(s_tint, 0xB4ACB4, hi * (1 - st) * 0.8f); s_open = 0.75f + 0.25f * stepf(-34, 0, p[1]); s_lampk = 0; vert(p, n, g, p[0] / 16 - floorf(x0 / 16), p[2] / 16 - floorf(z0 / 16)); }
    for (int j = 0; j + 1 < m; j++) for (int i = 0; i + 1 < m; i++) { int a = q0 + j * m + i; quad(a, a + 1, a + m + 1, a + m); }
    /* its edges hang down, so that no gap shows between a fine and a coarse one */
    for (int e = 0; e < 4; e++) { int s0 = B->nv; for (int i = 0; i < m; i++) { int a = q0 + (e == 0 ? i : e == 1 ? (m - 1) * m + i : e == 2 ? i * m : i * m + m - 1); B->v[B->nv] = B->v[a]; B->v[B->nv++].p[1] -= 5.f * (float)step; } for (int i = 0; i + 1 < m; i++) { int a = q0 + (e == 0 ? i : e == 1 ? (m - 1) * m + i : e == 2 ? i * m : i * m + m - 1), b = q0 + (e == 0 ? i + 1 : e == 1 ? (m - 1) * m + i + 1 : e == 2 ? (i + 1) * m : (i + 1) * m + m - 1); tri(a, b, s0 + i + 1); tri(a, s0 + i + 1, s0 + i); tri(a, s0 + i + 1, b); tri(a, s0 + i, s0 + i + 1); } }
    s_tint = 0x808080; s_open = 1; s_lampk = -1;
}
static void quays(int ci, int cj)
{
    int n = (int)(CELL / TILE); for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        int u = ci * n + i, v = cj * n + j; if (u >= NTILE || v >= NTILE || !s_tile[u][v]) continue; float x = s_ox + (float)u * TILE, z = s_oz + (float)v * TILE, y = -26.f; s_tint = 0x4A4C5C; s_lampk = 0.30f; s_open = 0.8f; const float a[3] = { x, y, z }, b[3] = { x + TILE, y, z }, c[3] = { x + TILE, y, z + TILE }, d[3] = { x, y, z + TILE }; quad4(a, b, c, d, 0, 0, 4, 4, k_upv);
        static const int8_t N[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } }; const float *P[5] = { a, b, c, d, a }; for (int e = 0; e < 4; e++) { int uu = u + N[e][0], vv = v + N[e][1]; if (uu >= 0 && vv >= 0 && uu < NTILE && vv < NTILE && s_tile[uu][vv]) continue; float w[3] = { (float)N[e][0], 0, (float)N[e][1] }, l0[3], l1[3]; memcpy(l0, P[e], 12); memcpy(l1, P[e + 1], 12); l0[1] = l1[1] = FLOOR_Y - 1; s_lampk = 0.2f; s_tint = 0x3C3E50; quad4(l0, l1, P[e + 1], P[e], 0, 0, 4, 0.3f, w); }
    }
    s_tint = 0x808080; s_lampk = -1; s_open = 1;
}

/* ── all of it ── */
void world_free(void)
{
    for (int c = 0; c < MAX_CHUNKS; c++) for (int l = 0; l < NLOD; l++) { gl_mesh_free(&s_ch[c].road[l]); gl_mesh_free(&s_ch[c].kit[l]); } for (int g = 0; g < s_nfa; g++) { gl_mesh_free(&s_fa[g].road); gl_mesh_free(&s_fa[g].kit); } for (int c = 0; c < MAX_CELLS; c++) { for (int l = 0; l < NLOD; l++) gl_mesh_free(&s_ce[c].land[l]); gl_mesh_free(&s_ce[c].face[0]); gl_mesh_free(&s_ce[c].face[1]); } memset(s_ce, 0, sizeof s_ce); gl_mesh_free(&s_signs); gl_mesh_free(&s_water); s_nch = 0;
}
bool world_build(void)
{
    world_free(); if (!b_init()) return false; const bool nt = g_td->night; int64_t t0 = papp_time_us(); const float pad = 660; s_ox = floorf((g_bx0 - pad) / CELL) * CELL; s_oz = floorf((g_bz0 - pad) / CELL) * CELL; s_nx = (int)ceilf((g_bx1 + pad - s_ox) / CELL); s_nz = (int)ceilf((g_bz1 + pad - s_oz) / CELL); while (s_nx * s_nz > MAX_CELLS) s_nz--;
    s_nch = (g_ns + CHUNK - 1) / CHUNK; s_nlamp = s_nseg = 0; place_houses(); for (int c = 0; c < s_nch; c++) things(c, 0, true); int nl = s_nlamp, tris[3] = { 0 };
    for (int c = 0; c < s_nch; c++) {
        chunk_t *q = &s_ch[c]; int k0 = c * CHUNK, k1 = k0 + CHUNK < g_ns ? k0 + CHUNK : g_ns; samp_point((k0 + k1) / 2, 0, 0, q->c); q->r = 0; for (int k = k0; k <= k1; k += 4) { const samp_t *s = samp(k); float d = hypotf(hypotf(s->p[0] - q->c[0], s->p[1] - q->c[1]), s->p[2] - q->c[2]) + s->hw + 5; if (d > q->r) q->r = d; }
        for (int l = 0; l < NLOD; l++) { b_use(0); road(k0, k1, l == 0 ? 1 : l == 1 ? 2 : 4); tris[0] += l ? 0 : B->ni / 3; q->road[l] = b_end(); b_use(0); kit(c, l == 0 ? 1 : l == 1 ? 2 : 4, l); things(c, l, false); tris[0] += l ? 0 : B->ni / 3; q->kit[l] = b_end(); }
    }
    s_nfa = (s_nch + FARN - 1) / FARN; for (int g = 0; g < s_nfa; g++) {
        int c0 = g * FARN, c1 = c0 + FARN < s_nch ? c0 + FARN : s_nch, k0 = c0 * CHUNK, k1 = c1 * CHUNK < g_ns ? c1 * CHUNK : g_ns; samp_point((k0 + k1) / 2, 0, 0, s_fa[g].c); s_fa[g].r = 0; for (int k = k0; k <= k1; k += 4) { const samp_t *s = samp(k); float d = hypotf(hypotf(s->p[0] - s_fa[g].c[0], s->p[1] - s_fa[g].c[1]), s->p[2] - s_fa[g].c[2]) + s->hw + 5; if (d > s_fa[g].r) s_fa[g].r = d; }
        b_use(0); road(k0, k1, 4); s_fa[g].road = b_end(); b_use(0); for (int c = c0; c < c1; c++) { kit(c, 4, 2); things(c, 2, false); } s_fa[g].kit = b_end();
    }
    b_use(0); for (int k = 0; k < g_ns; k++) { float sd, q[4][3], n[3]; int pic; if (!sign_at(k, &sd, &pic)) continue; sign_frame(k, sd, q, n); bool rev = false; { float r[3], x[3]; for (int e = 0; e < 3; e++) r[e] = q[1][e] - q[0][e]; cross(r, samp(k)->u, x); rev = dot3(x, n) < 0; } float u0 = (float)(pic & 1) * 0.5f + 0.001f, u1 = u0 + 0.498f, v0 = (float)(pic >> 1) * 0.25f + 0.248f, v1 = v0 - 0.246f; if (rev) { float t = u0; u0 = u1; u1 = t; } s_sunk = 0; s_lampk = 0; quad4(q[0], q[1], q[2], q[3], u0, v0, u1, v1, n); }
    for (int c = 0; c < 2; c++) { /* over the start, both ways */ const samp_t *s = samp(0); float q[4][3], n[3], f = c ? 1.f : -1.f, w = 5.2f; on_track(0, -w * -f, 7.25f, f * 0.82f, q[0]); on_track(0, w * -f, 7.25f, f * 0.82f, q[1]); on_track(0, w * -f, 7.25f + w * 0.5f, f * 0.82f, q[2]); on_track(0, -w * -f, 7.25f + w * 0.5f, f * 0.82f, q[3]); for (int e = 0; e < 3; e++) n[e] = s->t[e] * f; quad4(q[0], q[1], q[2], q[3], 0.001f, 0.248f, 0.499f, 0.002f, n); }
    s_sunk = s_lampk = -1; s_signs = b_end();
    float *h = malloc(23 * 23 * 4); for (int j = 0; j < s_nz; j++) for (int i = 0; i < s_nx; i++) {
        cell_t *q = &s_ce[j * s_nx + i]; float x0 = s_ox + (float)i * CELL, z0 = s_oz + (float)j * CELL; q->c[0] = x0 + CELL / 2; q->c[1] = 0; q->c[2] = z0 + CELL / 2; q->r = CELL * 0.72f; q->any = true;
        for (int l = 0; l < 2; l++) { b_use(0); for (int b = 0; b < s_nb; b++) if ((int)((s_b[b].x - s_ox) / CELL) == i && (int)((s_b[b].z - s_oz) / CELL) == j) house(&s_b[b], l); tris[1] += l ? 0 : B->ni / 3; q->face[l] = b_end(); }
        if (nt) { b_use(0); quays(i, j); q->land[0] = b_end(); } else { hf_t f = { h, 23, x0 - 12.8f, z0 - 12.8f, 12.8f }; par_for(23, hf_row, &f); static const int st[3] = { 1, 2, 4 }; for (int l = 0; l < 3; l++) { b_use(0); land(i, j, h, 23, st[l]); tris[2] += l ? 0 : B->ni / 3; q->land[l] = b_end(); } }
    } free(h);
    if (nt) { b_use(0); const int N = 12; const float R = 2600, cx = (g_bx0 + g_bx1) / 2, cz = (g_bz0 + g_bz1) / 2, g[3] = { 1, 0, 0 }; s_sunk = s_lampk = 0; for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) { float p[3] = { cx + R * (2.f * (float)i / (float)N - 1), FLOOR_Y, cz + R * (2.f * (float)j / (float)N - 1) }; vert(p, k_upv, g, p[0] / 22.f, p[2] / 22.f); } for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) { int a = j * (N + 1) + i; quad(a, a + 1, a + N + 2, a + N + 1); } s_sunk = s_lampk = -1; s_water = b_end(); }
    int64_t t1 = papp_time_us(); lmap(); b_free(); papp_log("skyrift_hd: %s: %.0f m, %d houses, %d lamps, triangles: track %d, houses %d, land %d; %d ms, light %d ms\n", g_td->name, (double)g_len, s_nb, nl, tris[0], tris[1], tris[2], (int)((t1 - t0) / 1000), (int)((papp_time_us() - t1) / 1000)); return true;
}

/* ── drawing ── */
static float s_p[5][4];                                /* the planes that bound the view; a point inside is above 0 for all */
static void planes(const m4 *v) { const float *m = v->m; for (int i = 0; i < 5; i++) { float *p = s_p[i]; int r = i >> 1; float s = i & 1 ? -1.f : 1.f; for (int k = 0; k < 4; k++) p[k] = i == 4 ? m[k * 4 + 2] + m[k * 4 + 3] : m[k * 4 + 3] + s * m[k * 4 + r]; float l = 1.f / sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]); for (int k = 0; k < 4; k++) p[k] *= l; } }
static bool seen(const float c[3], float r) { for (int i = 0; i < 5; i++) if (s_p[i][0] * c[0] + s_p[i][1] * c[1] + s_p[i][2] * c[2] + s_p[i][3] < -r) return false; return true; }
static void common(int p, const m4 *vp, const float cam[3], float t)
{
    gl_use(p); glUniformMatrix4fv(UN(p, U_VP), 1, GL_FALSE, vp->m); glUniform3fv(UN(p, U_CAM), 1, cam); glUniform3fv(UN(p, U_SUN), 1, g_look.sun); glUniform3fv(UN(p, U_SUNC), 1, g_look.sunc); glUniform3fv(UN(p, U_SKY), 1, g_look.sky); glUniform3fv(UN(p, U_GND), 1, g_look.gnd); glUniform3fv(UN(p, U_LAMP), 1, g_look.lamp); float k = 1.f / (g_far * g_far); glUniform2f(UN(p, U_FOG), g_look.dens * k, g_look.lin * k); glUniform3fv(UN(p, U_FOGC), 1, g_look.fog); glUniform1f(UN(p, U_TIME), fmodf(t, 1000)); glUniform2f(UN(p, U_SCALE), 1, 1);
}
static void emis(int p, float k) { glUniform3f(UN(p, U_EMIS), k, k, k); }
typedef struct { float d; int i; } ord_t;
static int by_d(const void *a, const void *b) { float x = ((const ord_t *)a)->d, y = ((const ord_t *)b)->d; return x < y ? -1 : x > y; }
static int order(ord_t *o, int n, const float *(*at)(int, float *), const float cam[3], float far)      /* what is seen, the nearest first */
{
    int k = 0; for (int i = 0; i < n; i++) { float r; const float *c = at(i, &r); if (!c || !seen(c, r)) continue; float d = hypotf(hypotf(c[0] - cam[0], c[1] - cam[1]), c[2] - cam[2]) - r; if (d < far) o[k++] = (ord_t){ d, i }; } qsort(o, (size_t)k, sizeof *o, by_d); return k;
}
static const float *at_ch(int i, float *r) { *r = s_ch[i].r; return s_ch[i].c; }
static const float *at_fa(int i, float *r) { *r = s_fa[i].r; return s_fa[i].c; }
static const float *at_ce(int i, float *r) { *r = s_ce[i].r; return s_ce[i].any ? s_ce[i].c : NULL; }
void world_draw(const m4 *vp, const float cam[3], const float fwd[3], float t)
{
    (void)fwd; planes(vp); static ord_t oc[MAX_CHUNKS], of[MAX_CHUNKS], oe[MAX_CELLS]; const bool nt = g_td->night; const float FAR1 = 185; float far = (float)g_view_d * g_far * (nt ? 0.86f : 1); int nc = order(oc, s_nch, at_ch, cam, far), nf = order(of, s_nfa, at_fa, cam, far); static bool whole[MAX_CHUNKS]; memset(whole, 0, sizeof whole); { int k = 0; for (int i = 0; i < nf; i++) if (of[i].d > FAR1) { whole[of[i].i] = true; of[k++] = of[i]; } nf = k; k = 0; for (int i = 0; i < nc; i++) if (!whole[oc[i].i / FARN]) oc[k++] = oc[i]; nc = k; } int ne = order(oe, s_nx * s_nz, at_ce, cam, far); const float E = nt ? 1.0f : 0.62f, N0 = 55, N1 = 90;
    common(PR_ROAD, vp, cam, t); emis(PR_ROAD, E * 1.1f); glUniform4f(UN(PR_ROAD, U_MORPH), N0, 1.f / (N1 - N0), 0.5f, 0); glUniform1f(UN(PR_ROAD, U_GLOSS), nt ? 1.5f : 1.0f); gl_bind(0, GL_TEXTURE_2D, g_tex[T_ROAD]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_ROAD_D]); gl_bind(2, GL_TEXTURE_CUBE_MAP, g_env[0]); gl_bind(3, GL_TEXTURE_2D, g_tex[T_LIGHT]);
    for (int pass = 0; pass < 2; pass++) { int p = pass ? PR_ROADFAR : PR_ROAD; if (pass) { common(p, vp, cam, t); emis(p, E * 1.1f); glUniform1f(UN(p, U_GLOSS), nt ? 1.5f : 1.0f); } for (int i = 0; i < nc; i++) { if ((oc[i].d > N1) != pass) continue; const int c = oc[i].i; const float u0 = (float)(c * CHUNK) / (float)g_ns, u1 = fminf((float)(c * CHUNK + CHUNK) / (float)g_ns, 1); glUniform4f(UN(p, U_MORPH), N0, 1.f / (N1 - N0), 0.5f, u0); glUniform1f(UN(p, U_ALPHA), u1 - u0); gl_draw_world(&s_ch[c].road[oc[i].d < 40 ? 0 : oc[i].d < 170 ? 1 : 2]); }
        if (pass) for (int i = 0; i < nf; i++) { const int k0 = of[i].i * FARN * CHUNK, k1 = k0 + FARN * CHUNK < g_ns ? k0 + FARN * CHUNK : g_ns; glUniform4f(UN(p, U_MORPH), N0, 1.f / (N1 - N0), 0.5f, (float)k0 / (float)g_ns); glUniform1f(UN(p, U_ALPHA), (float)(k1 - k0) / (float)g_ns); gl_draw_world(&s_fa[of[i].i].road); } }
    /* walls, columns, masts */
    gl_bind(0, GL_TEXTURE_2D, g_tex[T_KIT]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_KIT_D]);
    for (int pass = 0; pass < 2; pass++) { int p = pass ? PR_KITFAR : PR_KIT; common(p, vp, cam, t); emis(p, E * 1.15f); glUniform4f(UN(p, U_MORPH), N0, 1.f / (N1 - N0), 0.5f, 0); glUniform1f(UN(p, U_GLOSS), 0.9f); for (int i = 0; i < nc; i++) if ((oc[i].d > N1) == pass) gl_draw_world(&s_ch[oc[i].i].kit[oc[i].d < 34 ? 0 : oc[i].d < 130 ? 1 : 2]); if (pass) for (int i = 0; i < nf; i++) gl_draw_world(&s_fa[of[i].i].kit); }
    if (s_signs.ni) { gl_bind(0, GL_TEXTURE_2D, g_tex[T_SIGN]); emis(PR_KITFAR, nt ? 0.62f : 0.50f); gl_draw_world(&s_signs); }
    /* houses */
    gl_bind(0, GL_TEXTURE_2D, g_tex[T_FACE]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_FACE_D]); const float F0 = 200, F1 = 330;
    for (int pass = 0; pass < 2; pass++) { int p = pass ? PR_KITFAR : PR_KIT; gl_use(p); emis(p, nt ? 0.80f : 0.5f); glUniform2f(UN(p, U_SCALE), 4, 4); glUniform4f(UN(p, U_MORPH), F0, 1.f / (F1 - F0), 0.5f, 0); glUniform1f(UN(p, U_GLOSS), nt ? 1.1f : 1.5f); for (int i = 0; i < ne; i++) if ((oe[i].d > F1) == pass) gl_draw_world(&s_ce[oe[i].i].face[oe[i].d > 70]); }
    /* land */
    common(PR_LAND, vp, cam, t); glUniform4f(UN(PR_LAND, U_MORPH), 120, 1.f / 180, 0, 0); glUniform1f(UN(PR_LAND, U_GLOSS), 0); emis(PR_LAND, 0); gl_bind(0, GL_TEXTURE_2D, g_tex[T_LAND]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_LAND_D]); for (int i = 0; i < ne; i++) gl_draw_world(&s_ce[oe[i].i].land[nt ? 0 : oe[i].d < 120 ? 0 : oe[i].d < 420 ? 1 : 2]);
}
void world_after(const m4 *vp, const float cam[3], const float fwd[3], float t)
{
    (void)fwd; if (!g_td->night) return; static ord_t oe[MAX_CELLS], oc[MAX_CHUNKS]; float far = (float)g_view_d * g_far; common(PR_MIRROR, vp, cam, t); emis(PR_MIRROR, 0.85f); glUniform1f(UN(PR_MIRROR, U_ALPHA), FLOOR_Y); glFrontFace(GL_CW); int n = order(oe, s_nx * s_nz, at_ce, cam, far * 0.40f); gl_bind(0, GL_TEXTURE_2D, g_tex[T_FACE]); for (int i = 0; i < n; i++) gl_draw_world(&s_ce[oe[i].i].face[1]);
    n = order(oc, s_nfa, at_fa, cam, far * 0.26f); gl_bind(0, GL_TEXTURE_2D, g_tex[T_KIT]); emis(PR_MIRROR, 1.2f); for (int i = 0; i < n; i++) gl_draw_world(&s_fa[oc[i].i].kit); glFrontFace(GL_CCW);
    common(PR_WATER, vp, cam, t); glUniform3f(UN(PR_WATER, U_TINT), 0.030f, 0.022f, 0.060f); glUniform1f(UN(PR_WATER, U_VIS), 0.50f); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env[0]); gl_bind(1, GL_TEXTURE_2D, g_tex[T_WAVE]); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); gl_draw_world(&s_water); glDisable(GL_BLEND);
}
void sky_draw(const m4 *vp, const float cam[3])
{
    gl_use(PR_SKY); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); static mesh_t dome; if (!dome.ni) {
        static uint16_t ix[48 * 18]; static wv_t w[49 * 4]; int n2 = 0; for (int i = 0; i <= 48; i++) for (int j = 0; j < 4; j++) { static const float el[4] = { -89, -2.8f, 40.8f, 89 }; float a = PI2 * (float)i / 48.f, e = el[j] * RAD; wv_t *q = &w[i * 4 + j]; q->p[0] = 100 * cosf(e) * cosf(a); q->p[1] = 100 * sinf(e); q->p[2] = 100 * cosf(e) * sinf(a); q->t[0] = (float)i / 48.f; q->t[1] = clampf((el[j] + 3.f) / 44.f, 0.002f, 0.998f); }
        for (int i = 0; i < 48; i++) for (int j = 0; j < 3; j++) { int k = i * 4 + j; const int q[6] = { k, k + 4, k + 5, k, k + 5, k + 1 }; for (int e = 0; e < 6; e++) ix[n2++] = (uint16_t)q[e]; } dome = gl_mesh(w, sizeof w, ix, n2);
    }
    m4 sv = m4_move(cam[0], cam[1], cam[2]); sv = m4_mul(vp, &sv); glUniformMatrix4fv(UN(PR_SKY, U_VP), 1, GL_FALSE, sv.m); glDepthFunc(GL_LEQUAL); gl_draw_world(&dome);
}
/* a flat picture on the track: middle (u, x), half sizes across and along */
static void on_road(float u, float x, float h, float w, float l, int cell, uint32_t rgb, float k, float add)
{
    float p[4][3]; frame_t a, b; track_frame(u + l, &a); track_frame(u - l, &b); for (int e = 0; e < 3; e++) { p[0][e] = a.p[e] + a.r[e] * (x - w) + a.u[e] * h; p[1][e] = a.p[e] + a.r[e] * (x + w) + a.u[e] * h; p[2][e] = b.p[e] + b.r[e] * (x + w) + b.u[e] * h; p[3][e] = b.p[e] + b.r[e] * (x - w) + b.u[e] * h; } fx_quad((const float (*)[3])p, cell, rgb, k, add);
}
void world_lights(const float cam[3], float t)
{
    const bool nt = g_td->night; const float dim = nt ? 1.f : 0.75f;
    for (int i = 0; i < g_npads; i++) {
        const pad_t *q = &g_pad[i]; float p[3]; track_point(q->u, q->x, 0, p); float d = hypotf(p[0] - cam[0], p[2] - cam[2]); if (d > 260 || !seen(p, 6)) continue; float k = stepf(260, 160, d); uint32_t c = q->type == PAD_BOOST ? 0x30C8FF : 0xFFA020;
        on_road(q->u, q->x, 0.030f, PAD_W * 0.62f, PAD_LEN * 0.60f, FX_BLOB, 0x06080E, 0.55f * k, 0); on_road(q->u, q->x, 0.040f, PAD_W * 0.95f, PAD_LEN * 0.85f, FX_GLOW, c, 0.55f * k * dim, 1);
        if (q->type == PAD_BOOST) for (int j = 0; j < 3; j++) { float s = (float)j - 1, f = fmodf(t * 2.2f + 3 - (float)j * 0.33f, 1); on_road(q->u + s * PAD_LEN * 0.31f, q->x, 0.055f, PAD_W * 0.48f, PAD_LEN * 0.20f, FX_CHEVRON, mix_rgb(c, 0xFFFFFF, 0.6f * (1 - f)), k * (0.55f + 0.45f * (1 - f)), 0.55f); }
        else { float f = 0.75f + 0.25f * sinf(t * 5 + (float)i); on_road(q->u, q->x, 0.055f, PAD_W * 0.46f, PAD_LEN * 0.36f, FX_CROSS, mix_rgb(c, 0xFFFFFF, 0.25f), k * f, 0.5f); if (d < 120) { track_point(q->u, q->x, 1.5f, p); fx_bill(p, 1.7f, FX_GLOW, c, 0.26f * f * k, 1); } }
        for (int j = -1; j <= 1; j += 2) on_road(q->u, q->x + (float)j * PAD_W * 0.52f, 0.05f, 0.10f, PAD_LEN * 0.5f, FX_SOLID, c, k * 0.8f, 0.5f);
    }
    /* the recharge lane: a green band with light running along it */
    for (float u = g_td->charge0; u < g_td->charge1; u += 6) { float p[3]; frame_t f; track_frame(u + 3, &f); float x = -f.hw + 2.05f; track_point(u + 3, x, 0, p); float d = hypotf(p[0] - cam[0], p[2] - cam[2]); if (d > 240 || !seen(p, 6)) continue; float k = stepf(240, 140, d), w = fmodf((u - t * 46) / 60 + 1000, 1); on_road(u + 3, x, 0.03f, 1.45f, 3, FX_SOLID, 0x10502C, 0.42f * k, 0.3f); if (d < 150) { on_road(u + 3, x, 0.045f, 0.75f, 0.95f, FX_CHEVRON, 0x50FF90, k * (0.30f + 0.70f * w * w), 0.6f); } for (int j = -1; j <= 1; j += 2) on_road(u + 3, x + (float)j * 1.45f, 0.045f, 0.06f, 3, FX_SOLID, 0x50FF90, k * (0.5f + 0.5f * w), 0.5f); }
    /* lamps: halos; at night a cone of light */
    for (int i = 0; i < s_nlamp; i++) {
        const lamp_t *l = &s_lamp[i]; float d = hypotf(hypotf(l->p[0] - cam[0], l->p[1] - cam[1]), l->p[2] - cam[2]); if (!seen(l->p, 3)) continue;
        if (l->kind == L_BEACON) { float b = fmodf(t * 0.7f + (float)i * 0.37f, 1), k = stepf(0.16f, 0.0f, fabsf(b - 0.5f)); if (d < 700) fx_bill(l->p, 1.3f + d * 0.006f, FX_GLOW, 0xFF2818, k * dim * stepf(700, 400, d), 1); continue; }
        if (d > 260) continue; float k = stepf(260, 150, d) * stepf(1.5f, 7, d); if (nt) { fx_bill(l->p, l->kind == L_ARCH ? 1.9f : 2.3f, FX_HALO, l->kind == L_ARCH ? g_td->neon : 0xD8E8FF, 0.62f * k, 1); if (l->kind == L_MAST && d < 90) { float b[3] = { l->p[0], l->p[1] - 7.5f, l->p[2] }; fx_line(l->p, b, 4.6f, FX_BEAM, 0x8090B0, 0.065f * k * stepf(90, 50, d)); } } else fx_bill(l->p, 0.9f, FX_HALO, l->kind == L_ARCH ? g_td->neon : 0xFFF4E0, 0.35f * k, 1);
    }
    /* flying cars, in two lines over the city */
    for (int i = 0; i < 44; i++) { float s = i & 1 ? 1.f : -1.f, u = fmodf((float)i * 57.3f + t * (28 + (float)(i % 5) * 3), 1400) - 700, p[3] = { (g_bx0 + g_bx1) * 0.5f + u * s, 62 + (float)(i % 7) * 2.2f + (i & 2 ? 26 : 0), (i & 2 ? g_bz0 - 90 : g_bz1 + 120) + s * 7 + (float)(i % 3) * 3 }; if (!seen(p, 3)) continue; float d = hypotf(p[0] - cam[0], p[2] - cam[2]), k = stepf(700, 520, fabsf(u)) * stepf(900, 500, d); float q[3] = { p[0] - s * 3.4f, p[1], p[2] }; fx_bill(p, 0.8f + d * 0.0016f, FX_GLOW, 0xFFF0D0, k * dim, 1); fx_bill(q, 0.7f + d * 0.0016f, FX_GLOW, 0xFF3828, k * dim * 0.9f, 1); }
}
