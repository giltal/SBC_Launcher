/* Gorgewing HD: every picture, worked out when the game starts (on all cores). Nothing is loaded. */
#include "hd.h"
#include <stdlib.h>

GLuint g_tex[T_COUNT], g_env; bool g_evening;
uint8_t g_shadow[NSHADOW][SHN * SHN];
float g_sun[3] = { -0.553f, 0.722f, -0.416f };
look_t g_look;

/* ── work on all cores ── */
typedef struct { void (*f)(int, void *); void *ctx; int n, next; } job_t;
static int worker(void *a) { job_t *j = a; for (int i; (i = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED)) < j->n;) j->f(i, j->ctx); return 0; }
void par_for(int n, void (*f)(int, void *), void *ctx)
{
    job_t j = { f, ctx, n, 0 }; papp_thread_t *t[3];
    for (int i = 0; i < 3; i++) { papp_thread_cfg_t c = { .name = "gw_make", .stack_size = 65536, .prio = PAPP_PRIO_NORMAL, .core = (int8_t)(i + 1) }; t[i] = papp_thread_create(worker, &j, &c); }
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
/* cells: distance to the nearest and to the second nearest point */
static void cells(float x, float y, int px, int py, uint32_t s, float *d1, float *d2)
{
    int X = (int)floorf(x), Y = (int)floorf(y); float a = 9, b = 9;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        int cx = wrapi(X + i, px), cy = wrapi(Y + j, py); float dx = (float)(X + i) + rnd2(cx, cy, s) - x, dy = (float)(Y + j) + rnd2(cx, cy, s + 77) - y, d = dx * dx + dy * dy;
        if (d < a) { b = a; a = d; } else if (d < b) b = d;
    }
    *d1 = sqrtf(a); *d2 = sqrtf(b);
}
static uint8_t u8(float v) { return (uint8_t)(clampf(v, 0, 1) * 255.f + 0.5f); }

/* ── surfaces: a colour picture and a relief ── */
#define TN 512
typedef struct { int kind; uint8_t *a, *d; float *h, *b, *e; } surf_t;
static float rock_h(float u, float v)                  /* 8 m x 8 m */
{
    float w = fbm2(u * 4, v * 4, 4, 4, 3, 11), r = 1.f - fabsf(noise2(u * 5 + w * 1.3f, v * 9 + w, 5, 9, 12)), r2 = 1.f - fabsf(noise2(u * 14 + w, v * 22, 14, 22, 13)), d1, d2;
    cells(u * 6 + w * 0.5f, v * 11 + w * 0.7f, 6, 11, 14, &d1, &d2);
    return 0.45f * r * r + 0.18f * r2 + 0.55f * stepf(0.02f, 0.22f, d2 - d1) + 0.25f * fbm2(u * 24, v * 30, 24, 30, 3, 15);
}
static float sand_h(float u, float v)
{
    float w = fbm2(u * 3, v * 3, 3, 3, 3, 21), s = sinf(PI2 * (u * 14 + 0.6f * sinf(PI2 * (v * 2 + w * 0.5f)) + w * 1.1f)), d1, d2; cells(u * 26, v * 26, 26, 26, 22, &d1, &d2);
    return 0.16f * (s * 0.5f + 0.5f) * (0.6f + 0.6f * w) + 0.30f * w + 0.32f * stepf(0.30f, 0.1f, d1) * stepf(0.7f, 0.9f, rnd2((int)(u * 26), (int)(v * 26), 5)) + 0.10f * fbm2(u * 60, v * 60, 60, 60, 2, 23);
}
static void surf_row(int y, void *ctx)
{
    surf_t *s = ctx; float v = ((float)y + 0.5f) / TN;
    for (int x = 0; x < TN; x++) {
        float u = ((float)x + 0.5f) / TN, br = 1, em = 0, h = 0; int i = y * TN + x; uint8_t *a = s->a + 3 * i;
        if (s->kind == T_ROCK_A) {                     /* the colours: 64 m x 64 m, layers of stone with stains running down */
            float w = fbm2(u * 4, v * 3, 4, 3, 4, 1), l = noise2(u * 2 + w, (v + 0.035f * w) * 26, 2, 26, 2), l2 = noise2(u * 3, (v + 0.03f * w) * 71, 3, 71, 3), st = fbm2(u * 30, v * 3, 30, 3, 3, 4), m = 0.74f + 0.20f * l + 0.10f * l2 + 0.16f * w - 0.22f * fmaxf(0, st - 0.05f);
            float warm = 0.05f * noise2(u * 3, v * 19 + w, 3, 19, 5); a[0] = u8(m + warm); a[1] = u8(m); a[2] = u8(m - warm); h = rock_h(u, v); br = 0.55f + 0.55f * h;
        } else if (s->kind == T_SAND_A) {
            float w = fbm2(u * 5, v * 5, 5, 5, 5, 6), p = fbm2(u * 40, v * 40, 40, 40, 2, 7), m = 0.80f + 0.22f * w + 0.10f * p; a[0] = u8(m + 0.03f * w); a[1] = u8(m); a[2] = u8(m - 0.04f * w); h = sand_h(u, v); br = 0.80f + 0.5f * h;
        }
        s->h[i] = h; s->b[i] = br; s->e[i] = em;
    }
}
static void relief_row(int y, void *ctx)
{
    surf_t *s = ctx; float k = s->kind == T_ROCK_A ? 11.f : 15.f;
    for (int x = 0; x < TN; x++) {
        int i = y * TN + x, l = y * TN + (x + TN - 1) % TN, r = y * TN + (x + 1) % TN, u = (y + 1) % TN * TN + x, d = (y + TN - 1) % TN * TN + x; uint8_t *o = s->d + 4 * i;
        float nx = (s->h[l] - s->h[r]) * k, ny = (s->h[d] - s->h[u]) * k, q = 1.f / sqrtf(1 + nx * nx + ny * ny); o[0] = u8(nx * q * 0.5f + 0.5f); o[1] = u8(ny * q * 0.5f + 0.5f); o[2] = u8(s->b[i] * 0.5f); o[3] = u8(s->e[i]);
    }
}
static void surface(int t)
{
    surf_t s = { t, malloc(TN * TN * 3), malloc(TN * TN * 4), malloc(TN * TN * 4), malloc(TN * TN * 4), malloc(TN * TN * 4) };
    par_for(TN, surf_row, &s); double m = 0; for (int i = 0; i < TN * TN; i++) m += s.b[i]; m /= TN * TN; papp_log("gorgewing: ground %d: brightness %.3f\n", t, m); for (int i = 0; i < TN * TN; i++) s.b[i] /= (float)m;      /* from afar it is drawn without its relief: as bright on average, or an edge goes along with the camera */
    par_for(TN, relief_row, &s);
    g_tex[t] = gl_tex(TX_RGB, TN, TN, s.a, true, true); g_tex[t + 1] = gl_tex(TX_RGBA, TN, TN, s.d, true, true);
    free(s.a); free(s.d); free(s.h); free(s.b); free(s.e);
}
static void water(void)
{
    uint8_t *p = malloc(256 * 256 * 3); static float h[256 * 256];
    for (int i = 0; i < 65536; i++) { float u = (float)(i & 255) / 256.f, v = (float)(i >> 8) / 256.f, w = fbm2(u * 3, v * 3, 3, 3, 3, 51); h[i] = 0.6f * fabsf(noise2(u * 6 + w, v * 6, 6, 6, 52)) + 0.35f * fabsf(noise2(u * 13, v * 13 + w, 13, 13, 53)) + 0.2f * noise2(u * 29, v * 29, 29, 29, 54); }
    for (int i = 0; i < 65536; i++) { int x = i & 255, y = i >> 8; p[3 * i] = u8(0.5f + 2.2f * (h[y * 256 + ((x + 255) & 255)] - h[y * 256 + ((x + 1) & 255)])); p[3 * i + 1] = u8(0.5f + 2.2f * (h[((y + 255) & 255) * 256 + x] - h[((y + 1) & 255) * 256 + x])); p[3 * i + 2] = 128; }
    g_tex[T_WATER] = gl_tex(TX_RGB, 256, 256, p, true, true); free(p);
}

/* ── the sky: 4096 x 512, all around, from 3 degrees below the horizon to 41 above ── */
#define SKW 4096
#define SKH 512
static const uint32_t k_mesa[2] = { 0xB26A4C, 0x8A4A5E }, k_air[2] = { 0xE4CCB4, 0xD8A088 };      /* day, evening */

/* the height of far table mountains, in radians */
static float mesa(float az, int layer)
{
    float u = az / PI2, f = layer == 0 ? 9.f : layer == 1 ? 7.f : 5.f; u -= floorf(u); int p = (int)f; float n = noise2(u * f, 0.5f, p, 1, 61u + (uint32_t)layer), n2 = noise2(u * f * 6, 0.5f, p * 6, 1, 71u + (uint32_t)layer), n3 = noise2(u * f * 40, 0.5f, p * 40, 1, 81u + (uint32_t)layer);
    float top = layer == 0 ? 0.060f : layer == 1 ? 0.105f : 0.15f;
    return 0.012f + top * (0.55f * stepf(0.05f, 0.13f, n + 0.15f * n2) + 0.35f * stepf(0.30f, 0.36f, n + 0.12f * n2) + 0.12f * n2 + 0.05f * n3 + 0.06f);
}
uint32_t sky_rgb(float az, float el, bool fine)
{
    bool nn = g_evening; float e = clampf(el / 0.75f, 0, 1), sa = atan2f(g_sun[2], g_sun[0]), se = asinf(g_sun[1]), u = az / PI2; u -= floorf(u);
    uint32_t low = nn ? 0xFFBC7C : 0xEEDCC4, mid = nn ? 0xB88894 : 0x7CAEE0, high = nn ? 0x2C447C : 0x2058B0, c = e < 0.28f ? mix_rgb(low, mid, stepf(0, 0.28f, e)) : mix_rgb(mid, high, stepf(0.28f, 1.f, e));
    float cd = sinf(el) * sinf(se) + cosf(el) * cosf(se) * cosf(az - sa), sd = acosf(clampf(cd, -1, 1));
    if (nn) {                                          /* the moon, and the first stars */
        float mx = wrapf(az - 0.35f) / 0.030f, my = (el - 0.52f) / 0.030f, m2 = mx * mx + my * my; if (fine) { float sx = az * 60.f, sy = el * 60.f; int ix = (int)floorf(sx), iy = (int)floorf(sy); float r = rnd2(ix, iy, 91), dx = sx - (float)ix - 0.2f - 0.6f * rnd2(ix, iy, 92), dy = sy - (float)iy - 0.2f - 0.6f * rnd2(ix, iy, 93); if (r > 0.75f) c = mix_rgb(c, 0xFFF4E8, stepf(0.10f, 0.02f, sqrtf(dx * dx + dy * dy)) * stepf(0.35f, 0.65f, el) * 0.8f); }
        if (m2 < 1) c = mix_rgb(c, 0xF4E8DC, 0.75f * stepf(1, 0.9f, sqrtf(m2)) * stepf(-0.5f, 0.3f, -mx * 0.8f + my * 0.5f + 0.3f));
    }
    /* clouds, thin and long, lit from the sun's side */
    {
        float y = el * 9.f, w = fbm2(u * 12, y, 12, 64, fine ? 5 : 2, 101), k = fbm2(u * 9 + 0.35f * w, y * 2.6f + w * 0.5f, 9, 128, fine ? 6 : 3, 102) + 0.15f * w, cov = stepf(nn ? 0.10f : 0.06f, nn ? 0.42f : 0.34f, k) * stepf(0.03f, 0.10f, el) * (nn ? 0.55f : 0.85f);
        float up = fine ? fbm2(u * 9 + 0.35f * w, (y + 0.10f) * 2.6f + w * 0.5f, 9, 128, 4, 102) + 0.15f * w : k; float li = clampf(0.62f + (k - up) * 2.6f, 0, 1);
        c = mix_rgb(c, nn ? mix_rgb(0x70405C, 0xFFB078, li) : mix_rgb(0xB49A98, 0xFFFAF0, li), cov);
    }
    float g = expf(-sd * 3.4f); c = mix_rgb(c, nn ? 0xFFD090 : 0xFFF2D8, clampf(g * 0.9f, 0, 1)); if (!fine) c = mix_rgb(c, 0xFFFFFF, stepf(0.24f, 0.12f, sd));
    /* three rows of mountains, the farther the paler */
    static const float fogk[3] = { 0.74f, 0.50f, 0.30f };
    for (int l = 2; l >= 0; l--) {                     /* the highest are the farthest */
        float h = mesa(az, l), d = h - el; if (d <= 0) continue;
        uint32_t base = k_mesa[nn]; float st = fine ? noise2(u * 40, el * 260.f, 40, 512, 111u + (uint32_t)l) : 0, sh = fine ? noise2(u * 300, el * 14, 300, 64, 121u + (uint32_t)l) : 0;
        uint32_t mc = shade_rgb(base, 0.95f + 0.16f * st + 0.16f * sh); mc = mix_rgb(mc, k_air[nn], fogk[2 - l] * 0.0f + (l == 2 ? 0.70f : l == 1 ? 0.48f : 0.30f) + 0.25f * stepf(0.05f, 0, el)); c = mix_rgb(c, mc, clampf(d * 900.f, 0, 1));
    }
    return c;
}
static void sky_row(int y, void *ctx)
{
    uint8_t *p = (uint8_t *)ctx + y * SKW * 3; float el = lerpf(-3.f, 41.f, ((float)y + 0.5f) / SKH) * RAD;
    for (int x = 0; x < SKW; x++) { uint32_t c = sky_rgb(((float)x + 0.5f) / SKW * PI2, el, true); p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c; }
}
/* what paint mirrors: the sky over canyon walls */
#define ENV 64
static void env_row(int i, void *ctx)
{
    uint8_t **f = ctx; int face = i / ENV % 6, y = i % ENV; uint8_t *p = f[i / ENV] + y * ENV * 3;
    for (int x = 0; x < ENV; x++) {
        float s = 2.f * ((float)x + 0.5f) / ENV - 1, t = 2.f * ((float)y + 0.5f) / ENV - 1, d[3];
        switch (face) { case 0: d[0] = 1; d[1] = -t; d[2] = -s; break; case 1: d[0] = -1; d[1] = -t; d[2] = s; break; case 2: d[0] = s; d[1] = 1; d[2] = t; break; case 3: d[0] = s; d[1] = -1; d[2] = -t; break; case 4: d[0] = s; d[1] = -t; d[2] = 1; break; default: d[0] = -s; d[1] = -t; d[2] = -1; }
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), az = atan2f(d[2], d[0]), el = asinf(d[1] / l); uint32_t c;
        {
            float side = fabsf(sinf(az)), wall = 1.02f * side * side; c = el > 0 ? sky_rgb(az, el, false) : shade_rgb(k_sand[0], 0.75f);
            if (el < wall && el > -0.08f) { float lit = clampf(d[2] / l * -g_sun[2] * -1.f + 0.55f, 0.25f, 1.f); c = shade_rgb(k_band[(int)(clampf(el * 6.f, 0, 5))], 0.45f + 0.7f * lit); }
        }
        p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c;
    }
}
void tex_sky(void)
{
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
    case FX_SMOKE: { float n = fbm2(x * 2 + 8, y * 2 + 8, 64, 64, 5, 131); *a = clampf((1 - r * 1.05f) * 1.6f + n * 1.3f - 0.25f, 0, 1) * e; *a *= *a; *l = clampf(0.72f + 0.5f * n - 0.25f * y, 0, 1); break; }
    case FX_HALO: *a = expf(-(r - 0.72f) * (r - 0.72f) * 160) + 0.35f * expf(-(r - 0.72f) * (r - 0.72f) * 26) * e; *a *= e; break;
    case FX_STREAK: { float q = clampf(1 - fabsf(y), 0, 1), end = stepf(1, 0.75f, fabsf(x)); *a = (0.45f * q * q + 0.9f * expf(-y * y * 60)) * end; break; }
    case FX_STAR: *a = expf(-r * r * 30) + 0.8f * expf(-fabsf(y) * 30 - fabsf(x) * 3.2f) + 0.8f * expf(-fabsf(x) * 30 - fabsf(y) * 3.2f); *a *= e; break;
    case FX_WAVE: { float q = r / 0.9f; *a = q < 1 ? powf(q, 9) * stepf(1, 0.93f, q) * (0.8f + 0.4f * noise2(an * 6, r * 4 + 9, 64, 64, 132)) : 0; break; }
    case FX_FIRE: { /* a ball of fire: torn at the rim, white inside */ float n = fbm2(x * 2.2f + 8, y * 2.2f + 8, 64, 64, 5, 141), q = 1 - r * 1.08f + 0.75f * n; *a = stepf(0.02f, 0.42f, q) * e; *l = clampf(0.42f + 0.75f * q, 0, 1); break; }
    case FX_CROSS: { /* the gunsight */ float q = fminf(fabsf(x), fabsf(y)), m = fmaxf(fabsf(x), fabsf(y)); *a = fmaxf(stepf(0.055f, 0.030f, fabsf(r - 0.62f)) * stepf(0.10f, 0.16f, q), stepf(0.045f, 0.022f, q) * stepf(0.40f, 0.44f, m) * stepf(0.92f, 0.88f, m)); *a = fmaxf(*a, stepf(0.08f, 0.04f, r)); break; }
    case FX_SOLID: *a = 1; break;
    case FX_SWIRL: { float s = sinf(an * 3 + 9 * powf(r + 0.02f, 0.45f) * 2.f); *a = clampf(0.25f + 0.75f * s, 0, 1) * stepf(1, 0.35f, r) * stepf(0.02f, 0.25f, r); break; }
    case FX_RAY: *a = clampf(1 - fabsf(x), 0, 1) * clampf(0.5f - 0.5f * y, 0, 1) * (0.7f + 0.3f * noise2(x * 5 + 8, 0.5f, 64, 1, 133)); break;
    }
}
static void fx_make(void)
{
    uint8_t *p = malloc(512 * 512 * 4); static float b[2][SHN * SHN];
    for (int k = 0; k < 16; k++) for (int i = 0; i < FXN * FXN; i++) {
        int x = i % FXN, y = i / FXN; float l = 1, a = 0; uint8_t *o = p + 4 * (((k >> 2) * FXN + y) * 512 + (k & 3) * FXN + x);
        fx_px(k, 2 * ((float)x + 0.5f) / FXN - 1, 2 * ((float)y + 0.5f) / FXN - 1, &l, &a); if (k != FX_SOLID && (x == 0 || y == 0 || x == FXN - 1 || y == FXN - 1)) a = 0; o[0] = o[1] = o[2] = u8(l); o[3] = u8(a);
    }
    for (int k = 0; k < NSHADOW; k++) {                /* shadows, softened */
        for (int i = 0; i < SHN * SHN; i++) b[0][i] = (float)g_shadow[k][i] / 255.f;
        for (int pass = 0; pass < 4; pass++) for (int i = 0; i < SHN * SHN; i++) { int x = i % SHN, y = i / SHN; float s = 0; for (int d = -3; d <= 3; d++) { int q = pass & 1 ? y + d : x + d; q = q < 0 ? 0 : q >= SHN ? SHN - 1 : q; s += b[pass & 1][pass & 1 ? q * SHN + x : y * SHN + q]; } b[!(pass & 1)][i] = s / 7.f; }
        int c = FX_SHADOW0 + k; for (int i = 0; i < SHN * SHN; i++) { uint8_t *o = p + 4 * (((c >> 2) * FXN + i / SHN) * 512 + (c & 3) * FXN + i % SHN); o[0] = o[1] = o[2] = 255; o[3] = i % SHN == 0 || i / SHN == 0 || i % SHN == SHN - 1 || i / SHN == SHN - 1 ? 0 : u8(b[0][i]); }
    }
    g_tex[T_FX] = gl_tex(TX_RGBA, 512, 512, p, false, true); free(p);
}
void tex_fixed(void)
{
    surface(T_ROCK_A); surface(T_SAND_A); water(); fx_make();
    uint8_t *p = calloc(1024 * 512, 2); ui_font_atlas(p, 1024, 512); g_tex[T_FONT] = gl_tex(TX_LA, 1024, 512, p, false, true); free(p);
    p = calloc(1024 * 256, 4); ui_logo(p, 1024, 256); g_tex[T_LOGO] = gl_tex(TX_RGBA, 1024, 256, p, false, true); free(p);
}
void tex_free(void) { glDeleteTextures(T_COUNT, g_tex); glDeleteTextures(1, &g_env); memset(g_tex, 0, sizeof g_tex); g_env = 0; }
