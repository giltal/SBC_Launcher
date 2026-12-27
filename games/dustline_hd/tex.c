/* Dustline HD: every picture, worked out when the game starts (on all cores). Nothing is loaded. */
#include "dl.h"
#include <stdlib.h>

GLuint g_tex[T_COUNT], g_env;
float g_sun[3] = { -0.4f, 0.64f, -0.65f };
look_t g_look;

/* ── work on all cores ── */
typedef struct { void (*f)(int, void *); void *ctx; int n, next; } job_t;
static int worker(void *a) { job_t *j = a; for (int i; (i = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED)) < j->n;) j->f(i, j->ctx); return 0; }
void par_for(int n, void (*f)(int, void *), void *ctx)
{
    job_t j = { f, ctx, n, 0 }; papp_thread_t *t[3];
    for (int i = 0; i < 3; i++) { papp_thread_cfg_t c = { .name = "dl_make", .stack_size = 65536, .prio = PAPP_PRIO_NORMAL, .core = (int8_t)(i + 1) }; t[i] = papp_thread_create(worker, &j, &c); }
    worker(&j);
    for (int i = 0; i < 3; i++) if (t[i]) papp_thread_join(t[i], PAPP_WAIT_FOREVER, NULL);
}

/* ── noise that repeats ── */
static uint32_t hash(int x, int y, uint32_t s) { uint32_t h = (uint32_t)x * 0x9E3779B1u ^ (uint32_t)y * 0x85EBCA77u ^ s * 0xC2B2AE3Du; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; return h ^ h >> 15; }
static float rnd2(int x, int y, uint32_t s) { return (float)(hash(x, y, s) >> 8) * (1.f / 16777216.f); }
static int wrapi(int a, int n) { a %= n; return a < 0 ? a + n : a; }
static float grad(int x, int y, float dx, float dy, uint32_t s)
{
    static const float g[8][2] = { { 1, 0 }, { 0.707f, 0.707f }, { 0, 1 }, { -0.707f, 0.707f }, { -1, 0 }, { -0.707f, -0.707f }, { 0, -1 }, { 0.707f, -0.707f } };
    const float *q = g[hash(x, y, s) & 7]; return q[0] * dx + q[1] * dy;
}
float noise2(float x, float y, int px, int py, uint32_t s)
{
    float fx = floorf(x), fy = floorf(y), dx = x - fx, dy = y - fy; int x0 = wrapi((int)fx, px), y0 = wrapi((int)fy, py), x1 = x0 + 1 == px ? 0 : x0 + 1, y1 = y0 + 1 == py ? 0 : y0 + 1;
    float u = dx * dx * dx * (dx * (dx * 6 - 15) + 10), v = dy * dy * dy * (dy * (dy * 6 - 15) + 10);
    return 1.5f * lerpf(lerpf(grad(x0, y0, dx, dy, s), grad(x1, y0, dx - 1, dy, s), u), lerpf(grad(x0, y1, dx, dy - 1, s), grad(x1, y1, dx - 1, dy - 1, s), u), v);
}
float fbm2(float x, float y, int px, int py, int oct, uint32_t s)
{
    float v = 0, a = 0.5f; for (int i = 0; i < oct; i++) { v += a * noise2(x, y, px, py, s + (uint32_t)i); x *= 2; y *= 2; px *= 2; py *= 2; a *= 0.5f; } return v;
}
/* cells: distance to the nearest and to the second nearest point, and the nearest one's number */
static float cells(float x, float y, int px, int py, uint32_t s, float *d2)
{
    int X = (int)floorf(x), Y = (int)floorf(y); float a = 9, b = 9; *d2 = 9;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        int cx = wrapi(X + i, px), cy = wrapi(Y + j, py); float dx = (float)(X + i) + rnd2(cx, cy, s) - x, dy = (float)(Y + j) + rnd2(cx, cy, s + 77) - y, d = dx * dx + dy * dy;
        if (d < a) { b = a; a = d; } else if (d < b) b = d;
    }
    *d2 = sqrtf(b); return sqrtf(a);
}
/* stones: a round height 0..1 where one lies, and its shade; share = how many cells hold one */
static float stones(float x, float y, int px, int py, uint32_t s, float share, float r0, float r1, float *shade)
{
    int X = (int)floorf(x), Y = (int)floorf(y); float h = 0;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        int cx = wrapi(X + i, px), cy = wrapi(Y + j, py); if (rnd2(cx, cy, s + 5) > share) continue;
        float a = rnd2(cx, cy, s + 9) * PI2, dx = x - (float)(X + i) - 0.2f - 0.6f * rnd2(cx, cy, s), dy = y - (float)(Y + j) - 0.2f - 0.6f * rnd2(cx, cy, s + 77), u = dx * cosf(a) + dy * sinf(a), v = (dy * cosf(a) - dx * sinf(a)) * (1.1f + 0.6f * rnd2(cx, cy, s + 3)), r = lerpf(r0, r1, rnd2(cx, cy, s + 1)), d = powf(powf(fabsf(u), 2.6f) + powf(fabsf(v), 2.6f), 1 / 2.6f) / r;
        if (d < 1) { float q = sqrtf(1 - d * d) * r / r1; if (q > h) { h = q; *shade = rnd2(cx, cy, s + 11); } }
    }
    return h;
}
static uint8_t u8(float v) { return (uint8_t)(clampf(v, 0, 1) * 255.f + 0.5f); }
static float mid(float a, float b, float x) { return stepf(a, a + 0.02f, x) * stepf(b, b - 0.02f, x); }

/* ── the ground and the roads: colours (with cover) and a relief ── */
#define TN 512
typedef struct { int road; uint8_t *a, *d; float *h, *b; } surf_t;
typedef struct { float c[3], cov, h, b; } px_t;
static void col(px_t *p, uint32_t c, float k) { float f[3]; rgbf(c, f); for (int i = 0; i < 3; i++) p->c[i] = f[i] * k; }
static void to(px_t *p, uint32_t c, float k, float t) { float f[3]; rgbf(c, f); t = clampf(t, 0, 1); for (int i = 0; i < 3; i++) p->c[i] = lerpf(p->c[i], f[i] * k, t); }

/* grass, drawn blade by blade before the rest looks at it */
static float *s_blade, *s_bladeh;
static void blades(uint32_t seed, int n)
{
    uint32_t r = seed;
#define R() ((r = r * 1664525u + 1013904223u), (float)(r >> 8) * (1.f / 16777216.f))
    for (int i = 0; i < TN * TN; i++) { s_blade[i] = 0.34f; s_bladeh[i] = 0; }
    for (int i = 0; i < n; i++) {
        float x = R() * TN, y = R() * TN, a = R() * PI2, l = 7 + 15 * R(), c = cosf(a), s = sinf(a), z = (float)i / (float)n, b = 0.36f + 0.46f * z + 0.26f * (R() - 0.5f), bend = (R() - 0.5f) * 0.09f;
        for (float t = 0; t < l; t += 0.7f) {
            float w = 1.35f * (1 - t / l) + 0.25f, X = x + c * t - s * bend * t * t, Y = y + s * t + c * bend * t * t; int ix = (int)floorf(X), iy = (int)floorf(Y);
            for (int j = 0; j <= 1; j++) for (int k = 0; k <= 1; k++) { int q = wrapi(iy + j, TN) * TN + wrapi(ix + k, TN); float dx = X - (float)(ix + k), dy = Y - (float)(iy + j), o = clampf(w - sqrtf(dx * dx + dy * dy), 0, 1); s_blade[q] = lerpf(s_blade[q], b * (0.75f + 0.45f * t / l), o); s_bladeh[q] = lerpf(s_bladeh[q], 0.25f + 0.75f * z, o); }
        }
    }
}
static px_t ground_px(float u, float v, int i)         /* 5 m x 5 m */
{
    px_t p = { .cov = 1, .b = 1 }; float w = fbm2(u * 4, v * 4, 4, 4, 4, 6), sh = 0;
    if (g_st->flora == FLORA_FOREST) {
        float b = s_blade[i], dry = clampf(0.30f + 0.9f * fbm2(u * 3, v * 3, 3, 3, 3, 8) + 0.5f * (rnd2(i % TN / 3, i / TN / 3, 4) - 0.5f), 0, 1); col(&p, 0x5E7A32, 1); to(&p, 0x9A8E50, 1, dry * 0.55f); for (int k = 0; k < 3; k++) p.c[k] *= 0.42f + 1.20f * b;
        float bare = stepf(0.20f, 0.42f, fbm2(u * 5 + 0.3f, v * 5, 5, 5, 4, 18)); to(&p, 0x6A5236, 0.8f + 0.4f * w + 0.3f * noise2(u * 80, v * 80, 80, 80, 9), bare * (b < 0.62f ? 0.75f : 0.2f));
        p.h = s_bladeh[i] * 0.55f + 0.2f * w; float st = stones(u * 18, v * 18, 18, 18, 24, 0.06f, 0.12f, 0.35f, &sh); if (st > 0) { col(&p, 0x8A8678, 0.6f + 0.5f * sh); p.h = 0.6f + st * 0.5f; }
    } else if (g_st->flora == FLORA_SNOW) {
        float s = noise2(u * 9 + w * 2, v * 5 + w, 9, 5, 7), g = fbm2(u * 60, v * 60, 60, 60, 2, 9); p.h = 0.40f * w + 0.10f * s + 0.05f * g; col(&p, 0xE9EFF8, 0.93f + 0.10f * w + 0.03f * g); to(&p, 0xC4D4EC, 1, 0.30f * clampf(-w * 3, 0, 1));
        if (rnd2(i % TN, i / TN, 3) > 0.9965f) to(&p, 0xFFFFFF, 1.15f, 0.9f);
        float st = stones(u * 9, v * 9, 9, 9, 24, 0.035f, 0.08f, 0.22f, &sh); if (st > 0.3f) { col(&p, 0x8C8E92, 0.7f + 0.4f * sh); p.h += st * 0.3f; }
    } else {
        float rp = sinf(PI2 * (u * 17 + 0.7f * sinf(PI2 * (v * 2 + w * 0.6f)) + w * 1.3f)), g = fbm2(u * 90, v * 90, 90, 90, 2, 23), flat = stepf(-0.05f, 0.25f, w); p.h = 0.10f * rp * flat + 0.30f * w + 0.05f * g; col(&p, 0xD2A970, 0.88f + 0.16f * w + 0.09f * g + 0.05f * rp * flat); to(&p, 0xB07848, 1, 0.45f * clampf(-w * 2.4f, 0, 1));
        float st = stones(u * 24, v * 24, 24, 24, 24, 0.16f, 0.10f, 0.42f, &sh); if (st > 0) { col(&p, sh > 0.5f ? 0xB07A58 : 0x9A8468, 0.65f + 0.5f * sh); p.h = 0.3f + st * 0.45f; }
    }
    p.b = 0.80f + 0.34f * p.h; return p;
}
/* a road: u across (the road's middle at 0.5), v along, 12 m; m = metres from the middle */
#define RW(s) (((s) == SURF_TARMAC ? 4.8f : 4.3f) + 4.2f)
static px_t road_px(int s, float u, float v)
{
    px_t p = { .b = 1 }; float hw = RW(s) - 4.2f, m = (u - 0.5f) * 2 * RW(s), am = fabsf(m), X = m / 12.f + 8, w = fbm2(X * 5, v * 5, 80, 5, 4, 31), g = noise2(X * 260, v * 260, 8192, 260, 32), f = fbm2(X * 40, v * 40, 640, 40, 3, 33), sh = 0, d2;
    float edge = hw + 0.75f + 0.95f * fbm2(3.f, v * 9 + (m > 0 ? 40 : 0), 64, 9, 4, 34) + 0.35f * f, rut = 0;
    for (int i = -1; i <= 1; i += 2) for (int j = 0; j < 2; j++) { float c = (float)i * (j ? 1.65f : 0.78f) + 0.10f * noise2(v * 3, (float)(i + j * 7) + 0.5f, 3, 64, 35), q = (m - c) / (j ? 0.34f : 0.40f); rut += expf(-q * q) * (j ? 0.55f : 1); }
    p.cov = stepf(edge + 0.55f, edge - 0.45f, am); float side = stepf(hw - 1.3f, hw + 0.3f, am), mound = expf(-(am - 2.9f) * (am - 2.9f) * 1.6f) + 0.7f * expf(-m * m * 14);
    switch (s) {
    case SURF_TARMAC: {
        float a = stones(X * 340, v * 340, 8192, 340, 36, 0.8f, 0.3f, 0.55f, &sh), c1 = cells(X * 7 + w * 0.8f, v * 7 + f * 0.3f, 112, 7, 37, &d2), crack = stepf(0.022f, 0.004f, d2 - c1) * stepf(0.0f, 0.2f, fbm2(X * 3, v * 3, 48, 3, 2, 38));
        col(&p, 0x606168, 0.80f + 0.22f * w + 0.20f * (a > 0 ? sh - 0.4f : -0.4f) + 0.06f * g); to(&p, 0x3A3B40, 1, rut * 0.32f); to(&p, 0x26262A, 1, crack * 0.8f); p.h = 0.10f * a + 0.05f * f - 0.30f * crack - 0.03f * rut;
        float wear = stepf(-0.22f, 0.02f, f + 0.4f * w), ln = 0, k = v * 2; k -= floorf(k); if (am < 0.075f && mid(0.08f, 0.72f, k)) ln = 1; if (fabsf(am - hw + 0.28f) < 0.06f) ln = 1; to(&p, 0xDCDCD4, 0.95f, ln * wear * 0.9f); p.h += 0.03f * ln * wear;
        float gr = stones(X * 120, v * 120, 1920, 120, 39, 0.85f * stepf(hw - 0.5f, hw + 0.5f, am + 0.5f * w), 0.2f, 0.5f, &sh); if (gr > 0) { col(&p, 0x8E8470, 0.6f + 0.5f * sh); p.h = 0.15f + 0.4f * gr; } else to(&p, 0x75684E, 0.8f + 0.4f * w, side * 0.75f); break; }
    case SURF_DIRT: {
        col(&p, 0x9A7048, 0.86f + 0.26f * w + 0.10f * f + 0.05f * g); to(&p, 0x70492A, 0.9f + 0.2f * f, clampf(rut * 0.55f + 0.5f * clampf(-w * 2, 0, 1), 0, 0.8f)); to(&p, 0xB48C5E, 1, mound * 0.30f); p.h = 0.24f * w + 0.12f * f + 0.22f * mound - 0.20f * rut + 0.05f * g;
        float tr = sinf(PI2 * v * 96 + (m > 0 ? 2 : 0)) * rut; p.h += 0.035f * tr; float a = stones(X * 44, v * 44, 704, 44, 41, 0.10f + 0.28f * clampf(mound + side, 0, 1), 0.10f, 0.40f, &sh); if (a > 0) { col(&p, sh > 0.4f ? 0x9A8A74 : 0x84664A, 0.6f + 0.6f * sh); p.h = fmaxf(p.h, 0.1f) + 0.40f * a; } break; }
    case SURF_GRAVEL: {
        float a = stones(X * 62, v * 62, 992, 62, 42, 0.92f - 0.60f * clampf(rut, 0, 1), 0.16f, 0.52f, &sh), sh2 = 0, b = stones(X * 130, v * 130, 2080, 130, 43, 0.9f, 0.2f, 0.5f, &sh2);
        col(&p, 0x8C8272, 0.74f + 0.2f * w); if (b > 0) { col(&p, 0x9E9484, 0.55f + 0.6f * sh2); p.h = 0.2f * b; } if (a > 0) { col(&p, sh > 0.5f ? 0xB4AC9E : 0x9A8C78, 0.58f + 0.6f * sh); p.h = 0.2f + 0.45f * a; } to(&p, 0x7A6C58, 0.9f + 0.3f * f, rut * 0.5f); p.h = p.h * (1 - 0.45f * clampf(rut, 0, 1)) + 0.25f * mound - 0.12f * rut + 0.1f * w; break; }
    case SURF_SNOW: {
        col(&p, 0xDCE4F0, 0.94f + 0.10f * w + 0.04f * f); to(&p, 0xA9B6CA, 0.95f + 0.1f * f, rut * 0.62f); to(&p, 0xF4F7FC, 1, clampf(mound * 0.7f + side, 0, 1)); float tr = sinf(PI2 * v * 100 + 1.5f * sinf(m * 40)) * clampf(rut, 0, 1); p.h = 0.34f * w + 0.10f * f + 0.34f * mound + 0.35f * side - 0.20f * rut + 0.05f * tr;
        float a = stones(X * 30, v * 30, 480, 30, 44, 0.07f, 0.08f, 0.22f, &sh); if (a > 0.2f && rut > 0.2f) { col(&p, 0x7C7A78, 0.8f + 0.3f * sh); p.h += 0.2f * a; } break; }
    case SURF_ICE: {
        float c1 = cells(X * 6 + w, v * 6 + f * 0.4f, 96, 6, 45, &d2), cr = stepf(0.03f, 0.004f, d2 - c1), c3 = cells(X * 17 + f, v * 17, 272, 17, 46, &d2), cr2 = stepf(0.03f, 0.006f, d2 - c3); col(&p, 0x86B2D4, 0.90f + 0.30f * w); to(&p, 0x5E92BC, 1, clampf(-w * 2.2f, 0, 0.7f)); to(&p, 0xE4F0FA, 1, cr * 0.75f + cr2 * 0.28f);
        float dr = stepf(0.06f, 0.35f, fbm2(X * 9 + 2, v * 4, 144, 4, 4, 47) + 0.35f * side); to(&p, 0xECF2FA, 1, dr * 0.9f); p.h = 0.12f * dr + 0.05f * cr + 0.04f * w + 0.25f * side; break; }
    case SURF_SAND: {
        float rp = sinf(PI2 * (v * 40 + 1.2f * w + 0.4f * sinf(m * 2))); col(&p, 0xC99A5E, 0.90f + 0.18f * w + 0.08f * f); to(&p, 0xA87844, 1, rut * 0.42f); to(&p, 0xDDB47A, 1, mound * 0.4f); p.h = 0.22f * w + 0.08f * f + 0.34f * mound - 0.24f * rut + 0.07f * rp * (1 - clampf(rut, 0, 1)); float a = stones(X * 50, v * 50, 800, 50, 48, 0.10f, 0.1f, 0.36f, &sh); if (a > 0) { col(&p, 0xA67C58, 0.6f + 0.6f * sh); p.h += 0.35f * a; } break; }
    default: {
        float c1 = cells(X * 14 + f * 0.4f, v * 14 + w * 0.4f, 224, 14, 49, &d2), cr = stepf(0.09f, 0.015f, d2 - c1); col(&p, 0xDCCDB0, 0.90f + 0.13f * w + 0.05f * f); to(&p, 0xB49C78, 1, rut * 0.45f); cr *= 1 - 0.7f * clampf(rut, 0, 1); to(&p, 0x8C7452, 1, cr * 0.75f); p.h = 0.10f * (1 - cr) + 0.10f * w - 0.10f * rut + 0.04f * f + 0.12f * mound; break; }
    }
    p.b = 0.84f + 0.36f * p.h; return p;
}
static void surf_row(int y, void *ctx)
{
    surf_t *s = ctx; float v = ((float)y + 0.5f) / TN;
    for (int x = 0; x < TN; x++) {
        float u = ((float)x + 0.5f) / TN; int i = y * TN + x; px_t p = s->road >= 0 ? road_px(s->road, u, v) : ground_px(u, v, i); int n = s->road >= 0 ? 4 : 3; uint8_t *a = s->a + n * i;
        a[0] = u8(p.c[0]); a[1] = u8(p.c[1]); a[2] = u8(p.c[2]); if (n == 4) a[3] = u8(p.cov); s->h[i] = p.h; s->b[i] = p.b;
    }
}
static void relief_row(int y, void *ctx)
{
    surf_t *s = ctx; float k = s->road >= 0 ? 5.5f : g_st->flora == FLORA_FOREST ? 3.2f : 7.f;
    for (int x = 0; x < TN; x++) {
        int i = y * TN + x, l = y * TN + (x + TN - 1) % TN, r = y * TN + (x + 1) % TN, u = (y + 1) % TN * TN + x, d = (y + TN - 1) % TN * TN + x; uint8_t *o = s->d + 4 * i;
        float nx = (s->h[l] - s->h[r]) * k, ny = (s->h[d] - s->h[u]) * k, q = 1.f / sqrtf(1 + nx * nx + ny * ny); o[0] = u8(nx * q * 0.5f + 0.5f); o[1] = u8(ny * q * 0.5f + 0.5f); o[2] = u8(s->b[i] * 0.5f); o[3] = 255;
    }
}
static void surface(int t, int road)
{
    surf_t s = { road, malloc(TN * TN * 4), malloc(TN * TN * 4), malloc(TN * TN * 4), malloc(TN * TN * 4) };
    par_for(TN, surf_row, &s); par_for(TN, relief_row, &s);
    g_an_now = road >= 0 ? g_aniso / 100 : g_aniso % 10; g_tex[t] = gl_tex(road >= 0 ? TX_RGBA : TX_RGB, TN, TN, s.a, true, true); g_an_now = road >= 0 ? g_aniso / 10 % 10 : g_aniso % 10; g_tex[t + 1] = gl_tex(TX_RGBA, TN, TN, s.d, true, true); g_an_now = 1;
    free(s.a); free(s.d); free(s.h); free(s.b);
}
static void water(void)
{
    uint8_t *p = malloc(256 * 256 * 3); static float h[256 * 256];
    for (int i = 0; i < 65536; i++) { float u = (float)(i & 255) / 256.f, v = (float)(i >> 8) / 256.f, w = fbm2(u * 3, v * 3, 3, 3, 3, 51); h[i] = 0.6f * fabsf(noise2(u * 6 + w, v * 6, 6, 6, 52)) + 0.35f * fabsf(noise2(u * 13, v * 13 + w, 13, 13, 53)) + 0.2f * noise2(u * 29, v * 29, 29, 29, 54); }
    for (int i = 0; i < 65536; i++) { int x = i & 255, y = i >> 8; p[3 * i] = u8(0.5f + 2.2f * (h[y * 256 + ((x + 255) & 255)] - h[y * 256 + ((x + 1) & 255)])); p[3 * i + 1] = u8(0.5f + 2.2f * (h[((y + 255) & 255) * 256 + x] - h[((y + 1) & 255) * 256 + x])); p[3 * i + 2] = 128; }
    g_tex[T_WATER] = gl_tex(TX_RGB, 256, 256, p, true, true); free(p);
}

/* ── plants: painted twig by twig on sheets of twice the size ── */
#define CN 2048
static float *s_cv;                                    /* CN x CN, colour times cover, cover */
static const int k_cell[CD_COUNT][4] = { { 0, 0, 512, 1024 }, { 512, 0, 512, 1024 }, { 0, 1024, 512, 512 }, { 1024, 0, 512, 1024 }, { 1536, 0, 512, 1024 }, { 512, 1024, 512, 512 }, { 1024, 1024, 512, 512 }, { 1536, 1024, 512, 512 } };
void card_cell(int k, float uv[4]) { const int *c = k_cell[k]; const float m = 2.f; uv[0] = ((float)c[0] + m) / CN; uv[1] = ((float)c[1] + m) / CN; uv[2] = ((float)(c[0] + c[2]) - m) / CN; uv[3] = ((float)(c[1] + c[3]) - m) / CN; }
typedef struct { const int *c; uint32_t r; } pen_t;
static float pr(pen_t *p) { p->r = p->r * 1664525u + 1013904223u; return (float)(p->r >> 8) * (1.f / 16777216.f); }
static void dot(pen_t *p, float x, float y, float r, uint32_t c, float k)
{
    float f[3]; rgbf(c, f); int x0 = (int)(x - r - 1), x1 = (int)(x + r + 2), y0 = (int)(y - r - 1), y1 = (int)(y + r + 2);
    for (int j = y0 < 2 ? 2 : y0; j <= y1 && j < p->c[3] - 2; j++) for (int i = x0 < 2 ? 2 : x0; i <= x1 && i < p->c[2] - 2; i++) {
        float dx = (float)i + 0.5f - x, dy = (float)j + 0.5f - y, a = clampf(r + 0.5f - sqrtf(dx * dx + dy * dy), 0, 1); if (a <= 0) continue; float *o = s_cv + 4 * ((p->c[1] + j) * CN + p->c[0] + i); for (int e = 0; e < 3; e++) o[e] = lerpf(o[e], f[e] * k, a); o[3] = lerpf(o[3], 1, a);
    }
}
static void line(pen_t *p, float x0, float y0, float x1, float y1, float r0, float r1, uint32_t c0, uint32_t c1, float k)
{
    float l = hypotf(x1 - x0, y1 - y0), n = ceilf(l / fmaxf(0.8f, fminf(r0, r1) * 0.7f)) + 1; for (float i = 0; i <= n; i++) { float t = i / n; dot(p, lerpf(x0, x1, t), lerpf(y0, y1, t), lerpf(r0, r1, t), c0 == c1 ? c0 : mix_rgb(c0, c1, t), k); }
}
/* a branch with needles: from x, y towards angle a (0 = right, down is positive), length l */
static void twig(pen_t *p, float x, float y, float a, float l, uint32_t dark, uint32_t lit, float k, bool snow)
{
    float c = cosf(a), s = sinf(a); line(p, x, y, x + c * l, y + s * l, 2.0f, 0.9f, 0x3A2C1E, 0x3A2C1E, k);
    for (float t = l * 0.12f; t < l; t += 2.1f) for (int q = -1; q <= 1; q += 2) {
        float b = a + (float)q * (0.55f + 0.5f * pr(p)), n = (9 + 9 * pr(p)) * (1 - 0.55f * t / l), X = x + c * t, Y = y + s * t; line(p, X, Y, X + cosf(b) * n, Y + sinf(b) * n * 0.8f + 1.5f, 1.35f, 0.7f, dark, mix_rgb(dark, lit, 0.4f + 0.6f * pr(p)), k * (0.8f + 0.4f * pr(p)));
    }
    if (snow) for (float t = l * 0.15f; t < l * 0.98f; t += 3) if (pr(p) < 0.85f) dot(p, x + c * t, y + s * t - 3.5f, 3.2f + 3.5f * pr(p) * (1.2f - t / l), 0xF2F6FC, 0.88f + 0.14f * pr(p));
}
static void pine(int cell, uint32_t seed, bool snow, bool thin)
{
    pen_t P = { k_cell[cell], seed }, *p = &P; const float w = 512, h = 1024, top = 26, bot = 905; uint32_t dark = snow ? 0x142A20 : 0x15301A, lit = snow ? 0x3E6048 : thin ? 0x5C8440 : 0x4A7A38;
    line(p, w / 2, h, w / 2, top, 13, 2, 0x4A3626, 0x3A2A1C, 1); for (int i = 0; i < 260; i++) { float y = lerpf(760, h, pr(p)); dot(p, w / 2 + (pr(p) - 0.7f) * 20, y, 1.6f + 1.5f * pr(p), 0x6E5440, 0.6f + 0.6f * pr(p)); }
    for (int layer = 0; layer < 2; layer++) for (float y = bot; y > top + 6; y -= (thin ? 21.f : 15.f) * (0.45f + 0.6f * (y - top) / (bot - top))) {
        float f = (y - top) / (bot - top), r = (thin ? 196.f : 236.f) * powf(f, 0.80f) * (0.72f + 0.34f * pr(p)) * (thin && pr(p) < 0.2f ? 0.5f : 1) + 8; int n = layer ? 3 : 4;
        for (int i = 0; i < n; i++) { float sd = i & 1 ? 1.f : -1.f, k = layer ? lerpf(0.75f, 1.05f, pr(p)) : 0.55f, l = r * (layer && i == 2 ? 0.35f + 0.3f * pr(p) : 0.75f + 0.25f * pr(p)), an = 0.30f + 0.30f * f + 0.18f * (pr(p) - 0.5f) - 0.7f * (1 - f) * (1 - f); twig(p, w / 2, y - l * 0.16f, sd > 0 ? an : PI_F - an, l, dark, lit, k * (sd < 0 ? 1.08f : 0.92f), snow && layer); }
    }
}
static void crown(int cell, uint32_t seed)             /* birch, frosted birch, or a flat acacia */
{
    pen_t P = { k_cell[cell], seed }, *p = &P; const float w = 512, h = 1024; int fl = g_st->flora; bool ac = fl == FLORA_DESERT; uint32_t bark = fl == FLORA_FOREST ? 0xD8D4C8 : fl == FLORA_SNOW ? 0xC8CCD0 : 0x6E5236;
    static const uint32_t leaf[3][3] = { { 0x34501C, 0x66863A, 0x94A450 }, { 0x8C9CAC, 0xD4DEE8, 0xF4F8FC }, { 0x3A4620, 0x76803C, 0x9C9C54 } };
    float bx[26], by[26], br[26]; int n = ac ? 18 : 24;
    for (int i = 0; i < n; i++) { if (ac) { bx[i] = w / 2 + (pr(p) - 0.5f) * 420; by[i] = 330 + 40 * pr(p) + 60 * powf(fabsf(bx[i] - w / 2) / 210, 2); br[i] = 46 + 22 * pr(p); } else { float a = pr(p) * PI2, q = sqrtf(pr(p)), f = pr(p); bx[i] = w / 2 + cosf(a) * q * lerpf(95, 165, sinf(f * PI_F)); by[i] = lerpf(120, 690, f); br[i] = 52 + 34 * pr(p); } }
    float lean = (pr(p) - 0.5f) * 30; if (ac) { line(p, w / 2 + lean, h, w / 2 - 10, 640, 15, 10, bark, bark, 0.8f); for (int i = 0; i < n; i++) line(p, w / 2 - 10, 650, bx[i], by[i] + 15, 7, 2, bark, bark, 0.65f); }
    else { line(p, w / 2 + lean, h, w / 2, 150, 11, 2.5f, bark, bark, 0.92f); for (int i = 0; i < n; i++) line(p, w / 2 + lean * (by[i] - 150) / 900, by[i] + 110, bx[i], by[i], 3.5f, 1.2f, bark, bark, 0.7f); if (fl != FLORA_DESERT) for (int i = 0; i < 70; i++) { float y = lerpf(300, h, pr(p)), x = w / 2 + lean * (y - 150) / 874 + (pr(p) - 0.5f) * 16; line(p, x, y, x + 5 + 5 * pr(p), y + 1, 1.6f, 1.0f, 0x2A2622, 0x2A2622, 1); } }
    for (int pass = 0; pass < 3; pass++) for (int i = 0; i < n; i++) for (int k = 0; k < (fl == FLORA_SNOW ? 170 : 330); k++) {
        float a = pr(p) * PI2, q = powf(pr(p), 0.62f) * br[i], x = bx[i] + cosf(a) * q, y = by[i] + sinf(a) * q * (ac ? 0.42f : 0.85f), up = clampf(0.5f - (y - by[i]) / br[i] * (ac ? 1.3f : 0.6f) - 0.25f * (x - bx[i]) / br[i], 0, 1); if (pass == 0 && !ac) y += 10;
        uint32_t c = pass == 0 ? leaf[fl][0] : mix_rgb(leaf[fl][0], up > 0.6f && pr(p) < 0.6f ? leaf[fl][2] : leaf[fl][1], up * (0.6f + 0.6f * pr(p))); float r = (fl == FLORA_SNOW ? 1.5f : 2.6f) + 1.8f * pr(p); dot(p, x, y, r, c, 0.75f + 0.4f * pr(p)); dot(p, x + r * 0.8f, y + r * 0.5f, r * 0.7f, c, 0.7f + 0.4f * pr(p));
    }
}
static void topview(void)                              /* a pine's branches from above */
{
    pen_t P = { k_cell[CD_TOP], 99 }, *p = &P; bool snow = g_st->flora == FLORA_SNOW; for (int l = 0; l < 2; l++) for (int i = 0; i < 17; i++) { float a = PI2 * ((float)i + 0.6f * pr(p)) / 17.f + (float)l * 0.2f; twig(p, 256, 256, a, (l ? 170 : 232) * (0.8f + 0.2f * pr(p)), snow ? 0x142A20 : 0x17351C, snow ? 0x3E6048 : 0x4A7A38, l ? 1 : 0.7f, false); if (snow) for (float t = 30; t < 200; t += 5) if (pr(p) < 0.8f) dot(p, 256 + cosf(a) * t, 256 + sinf(a) * t, 4 + 5 * pr(p), 0xF0F5FB, 0.9f + 0.1f * pr(p)); }
}
static void low(int cell, uint32_t seed, int kind)     /* 0 a bush, 1 grass, 2 taller grass with flowers or ears */
{
    pen_t P = { k_cell[cell], seed }, *p = &P; int fl = g_st->flora; static const uint32_t g[3][3] = { { 0x2E4A1A, 0x6E8E34, 0xB0A45C }, { 0x8A7C5C, 0xC0B088, 0xE8ECF0 }, { 0x7A6430, 0xB89C54, 0xD8C080 } }; const float w = 512, h = 508;
    if (kind == 0 && fl != FLORA_FOREST) {
        for (int i = 0; i < 90; i++) { float a = -PI_F / 2 + (pr(p) - 0.5f) * 2.5f, l = 150 + 220 * pr(p), x = w / 2 + (pr(p) - 0.5f) * 60, y = h, b = (pr(p) - 0.5f) * 0.012f; for (float t = 0; t < l; t += 7) { float X = x + cosf(a) * 7, Y = y + sinf(a) * 7; line(p, x, y, X, Y, 2.6f - 1.6f * t / l, 2.4f - 1.6f * t / l, fl == FLORA_SNOW ? 0x5A4838 : 0x6A5430, fl == FLORA_SNOW ? 0x5A4838 : 0x8A7444, 0.7f + 0.5f * pr(p)); x = X; y = Y; a += b * 7 + (pr(p) - 0.5f) * 0.25f; if (t > l * 0.35f && pr(p) < 0.65f) { float e = a + (pr(p) - 0.5f) * 2.f; line(p, x, y, x + cosf(e) * 24, y + sinf(e) * 24, 1.4f, 0.8f, g[fl][1], g[fl][1], 0.6f + 0.5f * pr(p)); if (fl == FLORA_SNOW && pr(p) < 0.7f) dot(p, x, y - 4, 4 + 4 * pr(p), 0xF0F5FB, 0.95f); } } }
    } else if (kind == 0) {
        for (int pass = 0; pass < 3; pass++) for (int i = 0; i < 1900; i++) { float a = pr(p) * PI_F, q = sqrtf(pr(p)), x = w / 2 + cosf(a) * q * 226, y = h - 20 - sinf(a) * q * (330 + 60 * sinf(a * 5)), up = clampf((h - y) / 380.f - 0.2f + 0.3f * (w / 2 - x) / 250.f, 0, 1); uint32_t c = pass == 0 ? 0x1E3014 : mix_rgb(0x26401A, 0x6E8C40, up * (0.5f + 0.7f * pr(p))); float r = 3 + 3 * pr(p); dot(p, x, y, r, c, 0.75f + 0.4f * pr(p)); dot(p, x + r, y - r * 0.6f, r * 0.75f, c, 0.8f + 0.4f * pr(p)); }
    } else for (int i = 0; i < (kind == 1 ? 210 : 130); i++) {
        float x = w * (0.10f + 0.80f * pr(p)), l = (kind == 1 ? 150 : 250) * (0.5f + 0.9f * pr(p)) * (1 - 0.5f * powf(fabsf(x - w / 2) / 210.f, 2)), a = -PI_F / 2 + (pr(p) - 0.5f) * 0.8f + (x - w / 2) * 0.0016f, b = (pr(p) - 0.5f) * 0.05f, y = h, k = 0.7f + 0.5f * pr(p), dry = pr(p); uint32_t c = mix_rgb(g[fl][1], g[fl][2], dry * dry);
        for (float t = 0; t < l; t += 6) { float X = x + cosf(a) * 6, Y = y + sinf(a) * 6, r = 3.6f * (1 - t / l) + 0.8f; line(p, x, y, X, Y, r, r, mix_rgb(g[fl][0], c, clampf(t / l * 2.f, 0, 1)), mix_rgb(g[fl][0], c, clampf(t / l * 2.f, 0, 1)), k); x = X; y = Y; a += b; }
        if (kind == 2 && pr(p) < 0.35f) { uint32_t f = fl == FLORA_FOREST ? (pr(p) < 0.5f ? 0xF4F0E0 : pr(p) < 0.5f ? 0xF0C840 : 0xA878D0) : g[fl][2]; for (int q = 0; q < 6; q++) dot(p, x + (pr(p) - 0.5f) * 12, y + (pr(p) - 0.5f) * 12, 3.6f, f, 0.85f + 0.2f * pr(p)); }
    }
}
static void card_job(int i, void *ctx)
{
    (void)ctx; bool sn = g_st->flora == FLORA_SNOW;
    switch (i) { case 0: pine(CD_TREE_A, 11, sn, false); break; case 1: pine(CD_TREE_B, 23, sn, true); break; case 2: crown(CD_BIRCH_A, 37); break; case 3: crown(CD_BIRCH_B, 53); break; case 4: topview(); break; case 5: low(CD_BUSH, 61, 0); break; case 6: low(CD_GRASS, 71, 1); break; case 7: low(CD_GRASS2, 83, 2); break; }
}
static void card_fill(int k, void *ctx)                /* half the size; where nothing is, the colour of what is near, else mipmaps get dark rims */
{
    uint8_t *out = ctx; const int *c = k_cell[k]; int w = c[2] / 2, h = c[3] / 2; float *b = malloc((size_t)(w * h) * 16), av[4] = { 0 };
    for (int i = 0; i < w * h; i++) { float *o = b + 4 * i; memset(o, 0, 16); for (int q = 0; q < 4; q++) { const float *s = s_cv + 4 * ((c[1] + i / w * 2 + (q >> 1)) * CN + c[0] + i % w * 2 + (q & 1)); for (int e = 0; e < 4; e++) o[e] += s[e] * (e < 3 && s[3] < 1 ? 1.f : 1.f) * 0.25f; } for (int e = 0; e < 4; e++) av[e] += o[e]; }
    for (int i = 0; i < w * h; i++) { float *o = b + 4 * i; uint8_t *q = out + 4 * ((c[1] / 2 + i / w) * (CN / 2) + c[0] / 2 + i % w); float a = o[3]; for (int e = 0; e < 3; e++) q[e] = u8(a > 0.02f ? o[e] / a : av[e] / fmaxf(av[3], 1e-3f)); q[3] = u8(a); }
    free(b);
}
static void cards(void)
{
    s_cv = calloc(CN * CN, 16); uint8_t *p = calloc(CN / 2 * CN / 2, 4); if (!s_cv || !p) { free(s_cv); free(p); return; } par_for(CD_COUNT, card_job, NULL); par_for(CD_COUNT, card_fill, p); g_tex[T_CARDS] = gl_tex(TX_RGBA, CN / 2, CN / 2, p, false, true); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST); free(s_cv); free(p);
}

/* ── the sky: 4096 x 512, all around, from 3 degrees below the horizon to 41 above ── */
#define SKW 4096
#define SKH 512
static float ridge(float az, int l)                    /* height of the far hills, radians */
{
    float u = az / PI2; u -= floorf(u); uint32_t s = 61u + (uint32_t)l * 7u; float a, b, c;
    if (g_st->hills == HILLS_MOUNTAINS) { static const float t[3] = { 0.040f, 0.085f, 0.155f }; int p = 7 + 3 * l; a = 1 - fabsf(noise2(u * (float)p, 0.5f, p, 1, s)); b = 1 - fabsf(noise2(u * (float)p * 3, 0.5f, p * 3, 1, s + 1)); c = fbm2(u * (float)p * 11, 0.5f, p * 11, 1, 4, s + 2); return t[l] * (0.12f + 0.80f * a * a * (0.7f + 0.3f * b * b) + 0.10f * c) + 0.004f; }
    if (g_st->hills == HILLS_MESAS) { static const float t[3] = { 0.030f, 0.075f, 0.115f }; int p = 6 + 2 * l; a = noise2(u * (float)p, 0.5f, p, 1, s); b = noise2(u * (float)p * 6, 0.5f, p * 6, 1, s + 1); c = noise2(u * (float)p * 40, 0.5f, p * 40, 1, s + 2); return 0.010f + t[l] * (0.55f * stepf(0.04f, 0.12f, a + 0.14f * b) + 0.35f * stepf(0.28f, 0.34f, a + 0.12f * b) + 0.10f * b + 0.04f * c + 0.05f); }
    static const float t[3] = { 0.045f, 0.070f, 0.105f }; int p = 5 + 2 * l; a = fbm2(u * (float)p, 0.5f, p, 1, 3, s) + 0.5f; c = l == 0 ? fabsf(noise2(u * 900, 0.5f, 900, 1, s + 2)) * 0.10f : 0.03f * noise2(u * 200, 0.5f, 200, 1, s + 2); return t[l] * (0.35f + 0.75f * a + c);
}
uint32_t sky_rgb(float az, float el, bool fine)
{
    const stage_t *t = g_st; bool ev = g_evening; float e = clampf(el / 0.72f, 0, 1), sa = atan2f(g_sun[2], g_sun[0]), se = asinf(g_sun[1]), u = az / PI2; u -= floorf(u);
    uint32_t low = ev ? 0xF6BE84 : mix_rgb(t->sky[1], 0xFFFFFF, 0.25f), mid_ = ev ? 0xB08AA0 : mix_rgb(t->sky[0], t->sky[1], 0.45f), high = ev ? 0x3A4E90 : mix_rgb(t->sky[0], 0x1C4C98, 0.45f);
    uint32_t c = e < 0.25f ? mix_rgb(low, mid_, stepf(0, 0.25f, e)) : mix_rgb(mid_, high, stepf(0.2f, 1.f, e)); float cd = sinf(el) * sinf(se) + cosf(el) * cosf(se) * cosf(az - sa), sd = acosf(clampf(cd, -1, 1));
    /* clouds in heaps, on a flat sheet above the land: small and close together near the horizon */
    if (el > 0.02f) {
        float d = 1.f / (sinf(el) + 0.10f), X = cosf(az) * d * 1.15f + 40, Y = sinf(az) * d * 1.15f + 40, w = fbm2(X * 0.7f, Y * 0.7f, 256, 256, 3, 100), k = fbm2(X + 0.4f * w, Y + 0.4f * w, 256, 256, fine ? 7 : 4, 102), lo = t->flora == FLORA_DESERT ? 0.16f : 0.03f, cov = stepf(lo, lo + 0.22f, k) * stepf(0.02f, 0.11f, el);
        float sx = g_sun[0] * 0.16f, sy = g_sun[2] * 0.16f, k2 = fine ? fbm2(X + sx + 0.4f * w, Y + sy + 0.4f * w, 256, 256, 5, 102) : k, li = clampf(0.70f + (k - k2) * 2.4f - 0.9f * (k - lo - 0.15f), 0, 1);
        c = mix_rgb(c, ev ? mix_rgb(0x7E6A8C, 0xFFD8A8, li) : mix_rgb(t->flora == FLORA_SNOW ? 0xA4B2C6 : 0x9CA8BA, 0xFFFFFF, li), cov * 0.95f);
    }
    float g = expf(-sd * (ev ? 3.0f : 4.6f)); c = mix_rgb(c, ev ? 0xFFDA9A : 0xFFF6E0, clampf(g * (ev ? 1.0f : 0.7f), 0, 1)); c = mix_rgb(c, 0xFFFFFF, fine ? stepf(0.032f, 0.022f, sd) : stepf(0.26f, 0.12f, sd));
    uint32_t fog; { float f[3]; for (int k = 0; k < 3; k++) f[k] = g_look.fog[k]; fog = (uint32_t)(clampf(f[0], 0, 1) * 255) << 16 | (uint32_t)(clampf(f[1], 0, 1) * 255) << 8 | (uint32_t)(clampf(f[2], 0, 1) * 255); }
    for (int l = 2; l >= 0; l--) {                     /* the farther, the higher and the paler */
        float h = ridge(az, l), d = h - el; if (d <= 0) continue;
        uint32_t base = l == 0 ? (ev ? t->ev_near[1] : t->near[1]) : (ev ? t->ev_far[1] : t->far[0]); float s1 = fine ? noise2(u * 260 + el * 40, el * 90, 260, 512, 121u + (uint32_t)l) : 0, sl = fine ? (ridge(az + 0.006f, l) - h) * 60.f * (sinf(az - sa) > 0 ? 1.f : -1.f) : 0; uint32_t m = shade_rgb(base, clampf(0.92f + 0.22f * s1 + clampf(sl, -0.35f, 0.35f), 0.3f, 1.5f));
        if (t->hills == HILLS_MOUNTAINS && l > 0) { float line_ = 0.022f + 0.03f * (fine ? fbm2(u * 90, el * 50, 90, 256, 3, 140u) : 0); m = mix_rgb(m, ev ? 0xF4D4C8 : 0xF6F9FD, stepf(line_, line_ + 0.02f, el) * clampf(0.75f + 0.5f * s1 + sl, 0.1f, 1)); }
        if (t->hills == HILLS_MESAS && fine) m = shade_rgb(m, 1 + 0.16f * noise2(u * 30, el * 300.f, 30, 512, 111u + (uint32_t)l));
        m = mix_rgb(m, fog, (l == 2 ? 0.55f : l == 1 ? 0.42f : 0.30f) + 0.30f * stepf(0.035f, 0, el)); c = mix_rgb(c, m, clampf(d * 900.f, 0, 1));
    }
    return c;
}
static void sky_row(int y, void *ctx)
{
    uint8_t *p = (uint8_t *)ctx + y * SKW * 3; float el = lerpf(-3.f, 41.f, ((float)y + 0.5f) / SKH) * RAD;
    for (int x = 0; x < SKW; x++) { uint32_t c = sky_rgb(((float)x + 0.5f) / SKW * PI2, el, true); p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c; }
}
#define ENV 64
static void env_row(int i, void *ctx)
{
    uint8_t **f = ctx; int face = i / ENV, y = i % ENV; uint8_t *p = f[face] + y * ENV * 3;
    for (int x = 0; x < ENV; x++) {
        float s = 2.f * ((float)x + 0.5f) / ENV - 1, t = 2.f * ((float)y + 0.5f) / ENV - 1, d[3];
        switch (face) { case 0: d[0] = 1; d[1] = -t; d[2] = -s; break; case 1: d[0] = -1; d[1] = -t; d[2] = s; break; case 2: d[0] = s; d[1] = 1; d[2] = t; break; case 3: d[0] = s; d[1] = -1; d[2] = -t; break; case 4: d[0] = s; d[1] = -t; d[2] = 1; break; default: d[0] = -s; d[1] = -t; d[2] = -1; }
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), az = atan2f(d[2], d[0]), el = asinf(d[1] / l); uint32_t gr = g_evening ? g_st->ev_ground[1] : g_st->ground[1], c = el > 0 ? sky_rgb(az, el, false) : shade_rgb(gr, 0.62f);
        /* trees around, as far as the paint knows */
        float tr = g_st->flora == FLORA_DESERT ? 0.03f : 0.16f + 0.10f * noise2(az / PI2 * 40, 0.5f, 40, 1, 201); if (az < 0) tr = g_st->flora == FLORA_DESERT ? 0.03f : 0.16f + 0.10f * noise2((az / PI2 + 1) * 40, 0.5f, 40, 1, 201); if (el < tr && el > -0.05f) c = mix_rgb(shade_rgb(g_st->near[1], 0.8f), c, stepf(tr - 0.05f, tr, el));
        p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c;
    }
}
static int s_made = -1, s_madeev = -1;
void tex_stage(void)
{
    if (s_made != g_stage) {
        for (int i = T_GROUND_A; i < T_COUNT; i++) if (i != T_SKY && i != T_LIGHT && g_tex[i]) { glDeleteTextures(1, &g_tex[i]); g_tex[i] = 0; }
        if (g_st->flora == FLORA_FOREST) { s_blade = malloc(TN * TN * 4); s_bladeh = malloc(TN * TN * 4); blades(77, 26000); }
        surface(T_GROUND_A, -1); free(s_blade); free(s_bladeh); s_blade = s_bladeh = NULL; bool use[NSURF] = { 0 }; for (int k = 0; k < g_ns; k++) use[g_tr[k].surf] = true; for (int s = 0; s < NSURF; s++) if (use[s]) surface(T_ROAD0 + 2 * s, s);
        cards();
    } else if (s_madeev == g_evening) return;
    s_made = g_stage; s_madeev = g_evening;
    if (g_tex[T_SKY]) { glDeleteTextures(1, &g_tex[T_SKY]); glDeleteTextures(1, &g_env); }
    uint8_t *p = malloc(SKW * SKH * 3), *f[6]; par_for(SKH, sky_row, p); g_tex[T_SKY] = gl_tex(TX_RGB, SKW, SKH, p, false, false); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); free(p);
    for (int i = 0; i < 6; i++) f[i] = malloc(ENV * ENV * 3);
    par_for(6 * ENV, env_row, f); g_env = gl_cube(ENV, f); for (int i = 0; i < 6; i++) free(f[i]);
}

/* ── small pictures for effects: 4 x 4 of 128 pixels ── */
#define FXN 128
void fx_cell(int k, float uv[4]) { const float m = 1.5f / 512.f; uv[0] = (float)(k & 3) * 0.25f + m; uv[1] = (float)(k >> 2) * 0.25f + m; uv[2] = uv[0] + 0.25f - 2 * m; uv[3] = uv[1] + 0.25f - 2 * m; }
static void fx_px(int k, float x, float y, float *l, float *a)       /* x, y: -1..1; l: brightness, a: cover */
{
    float r = sqrtf(x * x + y * y), an = atan2f(y, x), e = stepf(1.f, 0.8f, r); *l = 1; *a = 0;
    switch (k) {
    case FX_GLOW: { float q = clampf(1 - r, 0, 1); *a = q * q * (0.35f + 0.65f * q) + 0.6f * expf(-r * r * 40); break; }
    case FX_SPARK: *a = stepf(0.45f, 0.1f, r) + 0.35f * clampf(1 - r, 0, 1) * clampf(1 - r, 0, 1); break;
    case FX_SMOKE: case FX_SMOKE2: { uint32_t s = k == FX_SMOKE ? 131 : 151; float n = fbm2(x * 1.8f + 8, y * 1.8f + 8, 64, 64, 5, s), n2 = fbm2(x * 1.8f + 8.1f, y * 1.8f + 7.85f, 64, 64, 4, s); *a = clampf((1 - r * 1.08f) * 1.5f + n * 1.5f - 0.15f, 0, 1) * e; *a *= *a; *l = clampf(0.80f + (n - n2) * 1.6f - 0.20f * y - 0.06f, 0, 1); break; }
    case FX_HALO: *a = expf(-(r - 0.72f) * (r - 0.72f) * 160) + 0.35f * expf(-(r - 0.72f) * (r - 0.72f) * 26) * e; *a *= e; break;
    case FX_STREAK: { float q = clampf(1 - fabsf(y), 0, 1), end = stepf(1, 0.75f, fabsf(x)); *a = (0.45f * q * q + 0.9f * expf(-y * y * 60)) * end; break; }
    case FX_STAR: *a = expf(-r * r * 30) + 0.8f * expf(-fabsf(y) * 30 - fabsf(x) * 3.2f) + 0.8f * expf(-fabsf(x) * 30 - fabsf(y) * 3.2f); *a *= e; break;
    case FX_STONE: { float q = r * (1.25f + 0.25f * sinf(an * 3 + 1) + 0.15f * sinf(an * 5)); *a = stepf(0.95f, 0.8f, q); *l = clampf(0.62f - 0.35f * y - 0.25f * x + 0.25f * fbm2(x * 3 + 8, y * 3 + 8, 64, 64, 3, 133), 0, 1); break; }
    case FX_FLAKE: *a = stepf(0.8f, 0.1f, r); break;
    case FX_SOLID: *a = 1; break;
    case FX_BEAM: *a = clampf(1 - fabsf(y), 0, 1) * clampf(0.5f - 0.5f * x, 0, 1); *a *= *a; break;
    case FX_ARROW: { float q = -y - 0.8f + fabsf(x) * 1.45f; *a = q < 0 && y < 0.7f - 0.35f * (1 - fabsf(x) / 0.7f) && fabsf(x) < 0.72f ? 1 : 0; break; }
    case FX_RING: *a = stepf(0.95f, 0.90f, r) * stepf(0.80f, 0.85f, r); break;
    case FX_BLOB: *a = stepf(1, 0.1f, r); break;
    case FX_LEAF: { float q = fabsf(y) - 0.42f * (1 - x * x); *a = stepf(0.04f, -0.04f, q); *l = 0.8f + 0.2f * stepf(0.02f, 0.06f, fabsf(y)); break; }
    case FX_RAY: *a = clampf(1 - fabsf(x), 0, 1) * clampf(0.5f - 0.5f * y, 0, 1); break;
    }
}
static void fx_make(void)
{
    uint8_t *p = malloc(512 * 512 * 4);
    for (int k = 0; k < 16; k++) for (int i = 0; i < FXN * FXN; i++) {
        int x = i % FXN, y = i / FXN; float l = 0, a = 0; uint8_t *o = p + 4 * (((k >> 2) * FXN + y) * 512 + (k & 3) * FXN + x);
        for (int q = 0; q < 4; q++) { float l1, a1; fx_px(k, 2 * ((float)x + 0.25f + 0.5f * (float)(q & 1)) / FXN - 1, 2 * ((float)y + 0.25f + 0.5f * (float)(q >> 1)) / FXN - 1, &l1, &a1); l += l1 * 0.25f; a += a1 * 0.25f; }
        if (k != FX_SOLID && (x == 0 || y == 0 || x == FXN - 1 || y == FXN - 1)) a = 0; o[0] = o[1] = o[2] = u8(l); o[3] = u8(a);
    }
    g_tex[T_FX] = gl_tex(TX_RGBA, 512, 512, p, false, true); free(p);
}
/* cloth for the gantry and the boards beside the road */
static void banner_row(int y, void *ctx)
{
    uint8_t *px = (uint8_t *)ctx + y * 1024 * 4; for (int x = 0; x < 1024; x++) {
        float X = (float)x, Y = (float)y; uint32_t c; int part = y / 64;
        if (part == 0) { float L = ui_width(1, "DUSTLINE RALLY"), k = 46, l = ui_letter("DUSTLINE RALLY", (X - 512 + L * k * 0.5f) / k, (Y - 9) / k); int cx = x / 16, cy = y / 16; bool chk = x < 160 || x >= 864; c = chk ? ((cx + cy) & 1 ? 0x141416 : 0xF2F2EE) : mix_rgb(0xC81E28, 0xFFFFFF, stepf(0.4f, 0.6f, l)); if (!chk && (y < 4 || y > 59)) c = 0xF6BE1C; }
        else if (part == 1) { static const char *const nm[4] = { "NORTHWIND", "TORQ OIL", "PINECO", "GRIPMAX" }; static const uint32_t bg[4] = { 0x1C4C9C, 0xF0B81C, 0x1E6E42, 0x1A1A1E }, fg[4] = { 0xFFFFFF, 0x14161A, 0xF4F0DC, 0xFF6A1C }; int q = x / 256; float k = 40, L = ui_width(1, nm[q]) * k, l = ui_letter(nm[q], ((float)(x % 256) - 128 + L * 0.5f) / k, (Y - 64 - 12) / k); c = mix_rgb(bg[q], fg[q], stepf(0.4f, 0.6f, l)); if (y < 68 || y > 123) c = fg[q]; }
        else if (part == 2) c = ((x + y) / 24) & 1 ? 0xD82A20 : 0xF4F4F0;      /* red and white tape */
        else c = 0xFFFFFF;
        px[4 * x] = (uint8_t)(c >> 16); px[4 * x + 1] = (uint8_t)(c >> 8); px[4 * x + 2] = (uint8_t)c; px[4 * x + 3] = 90; if (part == 3) px[4 * x + 3] = 255;
    }
}
void tex_fixed(void)
{
    water(); fx_make();
    uint8_t *p = calloc(1024 * 512, 2); ui_font_atlas(p, 1024, 512); g_tex[T_FONT] = gl_tex(TX_LA, 1024, 512, p, false, true); free(p);
    p = calloc(1024 * 256, 4); ui_logo(p, 1024, 256); g_tex[T_LOGO] = gl_tex(TX_RGBA, 1024, 256, p, false, true); free(p);
    p = calloc(1024 * 256, 4); par_for(256, banner_row, p); g_tex[T_BANNER] = gl_tex(TX_RGBA, 1024, 256, p, false, true); free(p);
    p = calloc(1024 * 1024, 4); car_paint_px(p, 1024); g_tex[T_CAR] = gl_tex(TX_RGBA, 1024, 1024, p, false, true); free(p);
    static const uint8_t w[4 * 4 * 4] = { [0 ... 63] = 255 }; g_tex[T_WHITE] = gl_tex(TX_RGBA, 4, 4, w, false, false);
}
void tex_free(void) { glDeleteTextures(T_COUNT, g_tex); glDeleteTextures(1, &g_env); memset(g_tex, 0, sizeof g_tex); s_made = -1; }
