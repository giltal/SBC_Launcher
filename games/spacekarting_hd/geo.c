/* Space Karting HD: builds models. Shapes are grids of points; their normals come from the grid, so every shape is round where its points are. */
#include "hd.h"
#include <stdlib.h>

#define MAXV 200000
static mv_t *s_v; static int s_n, s_last;              /* three corners a triangle; g_end() joins equal ones */
static m4 s_m; static bool s_has_m; static uint8_t s_c[4], s_k[4]; static paint_t s_paint;

float g_lod = 1.f, g_min;
static int cut(int n, int least) { int k = (int)((float)n * g_lod + 0.5f); return k < least ? least : k; }
void g_begin(void) { if (!s_v) s_v = malloc(MAXV * sizeof *s_v); s_n = 0; s_has_m = false; s_paint = NULL; g_mat(0xFFFFFF, 0, 0); }
void g_xf(const m4 *m) { s_has_m = m != NULL; if (m) s_m = *m; }
void g_mat(uint32_t c, float shine, float glow)
{
    s_c[0] = (uint8_t)(c >> 16); s_c[1] = (uint8_t)(c >> 8); s_c[2] = (uint8_t)c; s_c[3] = 255;
    s_k[0] = (uint8_t)(clampf(shine, 0, 1) * 255.f); s_k[1] = (uint8_t)(clampf(glow, 0, 1) * 255.f); s_k[2] = s_k[3] = 0;
}
void g_paint(paint_t f) { s_paint = f; }
static void corner(const float p[3], const float n[3])
{
    if (s_n >= MAXV) return;
    mv_t *v = &s_v[s_n++]; float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-20f;
    memcpy(v->p, p, 12); for (int k = 0; k < 3; k++) v->n[k] = (int8_t)lrintf(n[k] / l * 127.f);
    /* open to the sky: a guess good enough for karts, dark below and between things */
    v->n[3] = (int8_t)(127.f * clampf(0.62f + 0.38f * n[1] / l + 0.25f * (p[1] + 0.2f), 0.25f, 1.f));
    memcpy(v->c, s_c, 4); memcpy(v->m, s_k, 4);
}
static void cross3(const float a[3], const float b[3], const float c[3], float o[3])
{
    float u[3], v[3]; for (int k = 0; k < 3; k++) { u[k] = b[k] - a[k]; v[k] = c[k] - a[k]; }
    o[0] = u[1] * v[2] - u[2] * v[1]; o[1] = u[2] * v[0] - u[0] * v[2]; o[2] = u[0] * v[1] - u[1] * v[0];
}
static bool same(const float *a, const float *b) { return fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) < 1e-4f; }
void g_grid(int nu, int nv, const float *pts, const float *inside)
{
    int w = nv + 1, n = (nu + 1) * w; float *p = malloc((size_t)n * 12), *nr = calloc((size_t)n, 12), mid[3] = { 0, 0, 0 };
    for (int i = 0; i < n; i++) { if (s_has_m) m4_apply(&s_m, pts + 3 * i, p + 3 * i); else memcpy(p + 3 * i, pts + 3 * i, 12); for (int k = 0; k < 3; k++) mid[k] += p[3 * i + k] / (float)n; }
    if (g_min > 0) { float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }; for (int i = 0; i < n; i++) for (int k = 0; k < 3; k++) { lo[k] = fminf(lo[k], p[3 * i + k]); hi[k] = fmaxf(hi[k], p[3 * i + k]); } if (hypotf(hi[0] - lo[0], hypotf(hi[1] - lo[1], hi[2] - lo[2])) < g_min) { free(p); free(nr); return; } }
    if (inside) { if (s_has_m) m4_apply(&s_m, inside, mid); else memcpy(mid, inside, 12); }
#define P(i, j) (p + 3 * ((i) * w + (j)))
#define N(i, j) (nr + 3 * ((i) * w + (j)))
    double sum = 0;
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) {
        float a[3], b[3], *q[4] = { P(i, j), P(i + 1, j), P(i + 1, j + 1), P(i, j + 1) }; cross3(q[0], q[1], q[2], a); cross3(q[0], q[2], q[3], b);
        for (int k = 0; k < 3; k++) { a[k] += b[k]; sum += a[k] * (q[0][k] + q[2][k] - 2 * mid[k]); }
        float *m[4] = { N(i, j), N(i + 1, j), N(i + 1, j + 1), N(i, j + 1) };
        for (int c = 0; c < 4; c++) for (int k = 0; k < 3; k++) m[c][k] += a[k];
    }
    bool wv = true, wu = true;
    for (int i = 0; i <= nu; i++) wv &= same(P(i, 0), P(i, nv));
    for (int j = 0; j <= nv; j++) wu &= same(P(0, j), P(nu, j));
    if (wv) for (int i = 0; i <= nu; i++) for (int k = 0; k < 3; k++) N(i, 0)[k] = N(i, nv)[k] = N(i, 0)[k] + N(i, nv)[k];
    if (wu) for (int j = 0; j <= nv; j++) for (int k = 0; k < 3; k++) N(0, j)[k] = N(nu, j)[k] = N(0, j)[k] + N(nu, j)[k];
    for (int e = 0; e < 2; e++) {                      /* an end where all points are one */
        int i = e ? nu : 0; float t[3] = { 0, 0, 0 }; bool pole = true; for (int j = 1; j <= nv; j++) pole &= same(P(i, 0), P(i, j));
        if (pole) { for (int j = 0; j <= nv; j++) for (int k = 0; k < 3; k++) t[k] += N(i, j)[k]; for (int j = 0; j <= nv; j++) memcpy(N(i, j), t, 12); }
    }
    float sg = sum < 0 ? -1.f : 1.f; for (int i = 0; i < 3 * n; i++) nr[i] *= sg;
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) {
        int q[4] = { i * w + j, (i + 1) * w + j, (i + 1) * w + j + 1, i * w + j + 1 };
        if (s_paint) { float c[3]; for (int k = 0; k < 3; k++) c[k] = (pts[3 * q[0] + k] + pts[3 * q[1] + k] + pts[3 * q[2] + k] + pts[3 * q[3] + k]) * 0.25f; s_paint(c, ((float)i + 0.5f) / (float)nu, ((float)j + 0.5f) / (float)nv); }
        static const int up[6] = { 0, 1, 2, 0, 2, 3 }, down[6] = { 0, 2, 1, 0, 3, 2 }; const int *o = sg > 0 ? up : down;
        for (int t = 0; t < 2; t++) {
            const int a = q[o[t * 3]], b = q[o[t * 3 + 1]], c = q[o[t * 3 + 2]];
            if (same(p + 3 * a, p + 3 * b) || same(p + 3 * b, p + 3 * c) || same(p + 3 * a, p + 3 * c)) continue;
            corner(p + 3 * a, nr + 3 * a); corner(p + 3 * b, nr + 3 * b); corner(p + 3 * c, nr + 3 * c);
        }
    }
    free(p); free(nr);
}
static float spow(float v, float e) { return v < 0 ? -powf(-v, e) : powf(v, e); }
static float cat(float a, float b, float c, float d, float t) { return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); }
void g_loft(const stn_t *s, int n, int sub, int seg, bool cap0, bool cap1)
{
    sub = cut(sub, 1); seg = cut(seg, g_lod < 0.3f ? 5 : 6); int nu = (n - 1) * sub; float *p = malloc((size_t)((nu + 1) * (seg + 1)) * 12);
    for (int i = 0; i <= nu; i++) {
        int k = i / sub; float t = (float)(i % sub) / (float)sub, v[6]; if (k > n - 2) { k = n - 2; t = 1; }
        const float *a = &s[k ? k - 1 : 0].x, *b = &s[k].x, *c = &s[k + 1].x, *d = &s[k + 2 < n ? k + 2 : n - 1].x;
        for (int q = 0; q < 6; q++) v[q] = cat(a[q], b[q], c[q], d[q], t);
        if (v[2] < 0) v[2] = 0;
        for (int j = 0; j <= seg; j++) {
            float an = PI2 * ((float)j + 0.5f) / (float)seg, ca = cosf(an), sa = sinf(an), ex = 2.f / fmaxf(v[5], 1.f), *o = p + 3 * (i * (seg + 1) + j);
            o[0] = v[0]; o[2] = v[2] * spow(ca, ex); o[1] = v[1] + (sa > 0 ? v[3] : v[4]) * spow(sa, ex);
        }
    }
    g_grid(nu, seg, p, NULL);
    for (int e = 0; e < 2; e++) if (e ? cap1 : cap0) {
        float *r = p + 3 * (e ? nu : 0) * (seg + 1), *q = malloc((size_t)(seg + 1) * 24), in[3] = { s[e ? n - 1 : 0].x + (e ? -1.f : 1.f) * (s[0].x > s[n - 1].x ? -1.f : 1.f), s[e ? n - 1 : 0].y, 0 };
        for (int j = 0; j <= seg; j++) { memcpy(q + 3 * j, r + 3 * j, 12); q[3 * (seg + 1 + j)] = r[0]; q[3 * (seg + 1 + j) + 1] = s[e ? n - 1 : 0].y; q[3 * (seg + 1 + j) + 2] = 0; }
        g_grid(1, seg, q, in); free(q);
    }
    free(p);
}
void g_lathe(const float (*pr)[2], int n, int seg, int axis, bool smooth)
{
    seg = cut(seg, 6); float *p = malloc((size_t)(n * (seg + 1)) * 12), c = 0;
    for (int i = 0; i < n; i++) {
        c += pr[i][0] / (float)n;
        for (int j = 0; j <= seg; j++) { float a = PI2 * (float)j / (float)seg, *o = p + 3 * (i * (seg + 1) + j), y = pr[i][1] * sinf(a), z = pr[i][1] * cosf(a); if (axis) { o[0] = z; o[1] = pr[i][0]; o[2] = y; } else { o[0] = pr[i][0]; o[1] = y; o[2] = z; } }
    }
    (void)c;
    if (smooth) g_grid(n - 1, seg, p, NULL);
    else for (int i = 0; i + 1 < n; i++) {             /* each ring is a face of its own, outwards by the way the outline goes: material on the left of it */
        float da = pr[i + 1][0] - pr[i][0], dr = pr[i + 1][1] - pr[i][1], ma = (pr[i][0] + pr[i + 1][0]) * 0.5f, mr = (pr[i][1] + pr[i + 1][1]) * 0.5f;
        /* the face's normal in the (along, radius) plane is (-dr, da) for an outline that goes forward on the outside */
        int half = seg / 2; float *q = p + 3 * i * (seg + 1); double s = 0; (void)half;
        for (int j = 0; j < 1; j++) {
            float nx[3], *a = q, *b = q + 3 * (seg + 1), *d = b + 3; cross3(a, b, d, nx); float an = PI_F / (float)seg, na = -dr, nr = da;
            float w[3]; if (axis) { w[0] = nr * cosf(an); w[1] = na; w[2] = nr * sinf(an); } else { w[0] = na; w[1] = nr * sinf(an); w[2] = nr * cosf(an); }
            s = nx[0] * w[0] + nx[1] * w[1] + nx[2] * w[2]; if (fabs(s) < 1e-12) { cross3(a, d, q + 3, nx); s = nx[0] * w[0] + nx[1] * w[1] + nx[2] * w[2]; }
        }
        /* g_grid turns faces away from a point: one far behind a ring's face does for flat rings; for the others the middle of the axis, or far outside */
        float in[3] = { 0, 0, 0 }; if (fabsf(dr) > fabsf(da) * 4) in[axis ? 1 : 0] = ma + (dr > 0 ? 100.f : -100.f); else in[axis ? 1 : 0] = ma + (fabsf(da) > 1e-6f ? dr / da * mr : 0);
        if (fabsf(dr) <= fabsf(da) * 4 && da < 0) {    /* an inner wall: its faces look at the axis */
            float *r = malloc((size_t)(2 * (seg + 1)) * 12); memcpy(r, q, (size_t)(2 * (seg + 1)) * 12);
            for (int j = 0; j < seg; j++) { float out[3], *c0 = r + 3 * j; for (int k = 0; k < 3; k++) out[k] = c0[k] * 3.f; out[axis ? 1 : 0] = ma; float f[12]; memcpy(f, r + 3 * j, 24); memcpy(f + 6, r + 3 * (seg + 1 + j), 24); g_grid(1, 1, f, out); }
            free(r);
        } else g_grid(1, seg, q, in);
    }
    free(p);
}
void g_sq(float x, float y, float z, float rx, float ry, float rz, float e1, float e2, int nu, int nv)
{
    nu = cut(nu, 4); nv = cut(nv, 6); float *p = malloc((size_t)((nu + 1) * (nv + 1)) * 12);
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float a = PI_F * ((float)i / (float)nu - 0.5f), b = PI2 * ((float)j + (e2 < 0.6f ? 0.5f : 0)) / (float)nv, c = i == 0 || i == nu ? 0 : spow(cosf(a), e1), *o = p + 3 * (i * (nv + 1) + j);
        o[0] = x + rx * c * spow(cosf(b), e2); o[1] = y + ry * spow(sinf(a), e1); o[2] = z + rz * c * spow(sinf(b), e2);
    }
    g_grid(nu, nv, p, NULL); free(p);
}
void g_tube(const float (*c)[3], int n, float r0, float r1, int seg)
{
    seg = cut(seg, g_lod < 0.3f ? 3 : 4); float *p = malloc((size_t)((n + 2) * (seg + 1)) * 12), up[3] = { 0.31f, 0.9f, 0.27f };
    for (int i = 0; i < n + 2; i++) {
        int k = i < 1 ? 0 : i > n ? n - 1 : i - 1, a = k ? k - 1 : 0, b = k < n - 1 ? k + 1 : k; float d[3], u[3], v[3], l = 0, r = i < 1 || i > n ? 0 : lerpf(r0, r1, (float)k / (float)(n - 1)), end = i < 1 ? -0.6f * r0 : i > n ? 0.6f * r1 : 0;
        for (int q = 0; q < 3; q++) { d[q] = c[b][q] - c[a][q]; l += d[q] * d[q]; }
        for (int q = 0; q < 3; q++) d[q] /= sqrtf(l) + 1e-9f;
        const float o0[3] = { 0, 0, 0 }; cross3(o0, d, up, u); l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]); for (int q = 0; q < 3; q++) u[q] /= l; cross3(o0, d, u, v);
        for (int j = 0; j <= seg; j++) { float an = PI2 * (float)j / (float)seg; for (int q = 0; q < 3; q++) p[3 * (i * (seg + 1) + j) + q] = c[k][q] + d[q] * end + r * (u[q] * cosf(an) + v[q] * sinf(an)); }
    }
    float in[3] = { (c[0][0] + c[1][0]) * 0.5f, (c[0][1] + c[1][1]) * 0.5f, (c[0][2] + c[1][2]) * 0.5f };
    if (n == 2) g_grid(n + 1, seg, p, in); else g_grid(n + 1, seg, p, NULL);
    free(p);
}
void g_ring(float R, float r, int nu, int nv, int axis)
{
    nu = cut(nu, 8); nv = cut(nv, 4); float *p = malloc((size_t)((nu + 1) * (nv + 1)) * 12);
    for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) {
        float a = PI2 * (float)i / (float)nu, b = PI2 * (float)j / (float)nv, d = R + r * cosf(b), *o = p + 3 * (i * (nv + 1) + j), h = r * sinf(b);
        o[axis] = h; o[(axis + 1) % 3] = d * cosf(a); o[(axis + 2) % 3] = d * sinf(a);
    }
    /* by volume: the sum over a closed grid is right whatever the middle is */
    const float in[3] = { 0, 0, 0 }; g_grid(nu, nv, p, in); free(p);
}
static void solid(const float (*o)[2], int n, float a0, float a1, float bv, int axis)      /* a flat outline, thick from a0 to a1, edges cut by bv */
{
    float c[2] = { 0, 0 }, ring[4][64][3]; for (int i = 0; i < n; i++) { c[0] += o[i][0] / (float)n; c[1] += o[i][1] / (float)n; }
    for (int r = 0; r < 4; r++) for (int i = 0; i <= n; i++) {
        const float *q = o[i % n]; float d[2] = { q[0] - c[0], q[1] - c[1] }, l = sqrtf(d[0] * d[0] + d[1] * d[1]) + 1e-6f, k = r == 0 || r == 3 ? fmaxf(0, 1 - bv * 1.6f / l) : 1, a = r == 0 ? a0 : r == 1 ? a0 + bv : r == 2 ? a1 - bv : a1;
        float *t = ring[r][i]; t[0] = c[0] + d[0] * k; t[axis == 1 ? 2 : 1] = c[1] + d[1] * k; t[axis] = a;
    }
    float in[3]; in[0] = c[0]; in[axis == 1 ? 2 : 1] = c[1]; in[axis] = (a0 + a1) * 0.5f;
    for (int r = 0; r < 3; r++) for (int i = 0; i < n; i++) { float f[12]; memcpy(f, ring[r][i], 12); memcpy(f + 3, ring[r][i + 1], 12); memcpy(f + 6, ring[r + 1][i], 12); memcpy(f + 9, ring[r + 1][i + 1], 12); g_grid(1, 1, f, in); }
    for (int e = 0; e < 2; e++) { float f[2][64][3]; for (int i = 0; i <= n; i++) { memcpy(f[0][i], ring[e ? 3 : 0][i], 12); f[1][i][0] = c[0]; f[1][i][axis == 1 ? 2 : 1] = c[1]; f[1][i][axis] = e ? a1 : a0; } float g[2 * 64 * 3]; memcpy(g, f[0], (size_t)(n + 1) * 12); memcpy(g + 3 * (n + 1), f[1], (size_t)(n + 1) * 12); g_grid(1, n, g, in); }
}
void g_slab(const float (*p)[2], int n, float y0, float y1, float bv) { solid(p, n, y0, y1, bv, 1); }
void g_plate(const float (*p)[2], int n, float z0, float z1, float bv) { solid(p, n, z0, z1, bv, 2); }
void g_gem(const float (*pr)[2], int n, int seg)
{
    const float in[3] = { 0, (pr[0][0] + pr[n - 1][0]) * 0.5f, 0 };
    for (int i = 0; i + 1 < n; i++) for (int j = 0; j < seg; j++) {
        float f[12]; for (int c = 0; c < 4; c++) { int k = i + (c >> 1); float a = PI2 * ((float)(j + (c & 1)) + (k & 1 ? 0.5f : 0)) / (float)seg; f[3 * c] = pr[k][1] * cosf(a); f[3 * c + 1] = pr[k][0]; f[3 * c + 2] = pr[k][1] * sinf(a); }
        g_grid(1, 1, f, in);
    }
}
void g_footprint(uint8_t *px, int n, float half)
{
    for (int t = 0; t + 2 < s_n; t += 3) {
        float x[3], y[3]; for (int k = 0; k < 3; k++) { x[k] = (s_v[t + k].p[0] / half * 0.5f + 0.5f) * (float)n; y[k] = (s_v[t + k].p[2] / half * 0.5f + 0.5f) * (float)n; }
        float a = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]); if (fabsf(a) < 1e-6f) continue;
        int x0 = (int)fmaxf(0, fminf(x[0], fminf(x[1], x[2]))), x1 = (int)fminf((float)n - 1, fmaxf(x[0], fmaxf(x[1], x[2]))), y0 = (int)fmaxf(0, fminf(y[0], fminf(y[1], y[2]))), y1 = (int)fminf((float)n - 1, fmaxf(y[0], fmaxf(y[1], y[2])));
        for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
            float X = (float)i + 0.5f, Y = (float)j + 0.5f, u = ((x[1] - X) * (y[2] - Y) - (x[2] - X) * (y[1] - Y)) / a, v = ((x[2] - X) * (y[0] - Y) - (x[0] - X) * (y[2] - Y)) / a;
            if (u >= -0.01f && v >= -0.01f && u + v <= 1.01f) px[j * n + i] = 255;
        }
    }
}
int g_count(void) { return s_last; }
mesh_t g_end(void)
{
    int cap = 1; while (cap < s_n * 2) cap <<= 1;
    int *h = malloc((size_t)cap * sizeof *h), n = 0; mv_t *v = malloc((size_t)(s_n + 1) * sizeof *v); uint16_t *ix = malloc((size_t)(s_n + 1) * 2); memset(h, -1, (size_t)cap * sizeof *h);
    for (int i = 0; i < s_n; i++) {
        mv_t q = s_v[i]; for (int k = 0; k < 3; k++) q.p[k] = roundf(q.p[k] * 4096.f) / 4096.f + 0.f;
        uint32_t u = 2166136261u; const uint8_t *b = (const uint8_t *)&q; for (size_t k = 0; k < sizeof q; k++) u = (u ^ b[k]) * 16777619u;
        int s = (int)(u ^ u >> 15) & (cap - 1); while (h[s] >= 0 && memcmp(&v[h[s]], &q, sizeof q)) s = (s + 1) & (cap - 1);
        if (h[s] < 0) { if (n > 65534) break; v[n] = q; h[s] = n++; }
        ix[i] = (uint16_t)h[s];
    }
    if (n > 65534) papp_log("spacekarting: a model is too large\n");
    mesh_t m = gl_mesh(v, (size_t)n * sizeof *v, ix, s_n); s_last = s_n / 3;
    free(h); free(v); free(ix);
    return m;
}
