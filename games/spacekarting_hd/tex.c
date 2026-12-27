/* Space Karting HD: every picture, worked out when the game starts (on all cores). Nothing is loaded. */
#include "hd.h"
#include <stdlib.h>

GLuint g_tex[T_COUNT], g_env[2];
uint8_t g_shadow[MAX_KARTS][SHN * SHN];
float g_sun[3] = { -0.553f, 0.722f, -0.416f };
look_t g_look;

/* ── work on all cores ── */
typedef struct { void (*f)(int, void *); void *ctx; int n, next; } job_t;
static int worker(void *a) { job_t *j = a; for (int i; (i = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED)) < j->n;) j->f(i, j->ctx); return 0; }
void par_for(int n, void (*f)(int, void *), void *ctx)
{
    job_t j = { f, ctx, n, 0 }; papp_thread_t *t[3];
    for (int i = 0; i < 3; i++) { papp_thread_cfg_t c = { .name = "sk_make", .stack_size = 65536, .prio = PAPP_PRIO_NORMAL, .core = (int8_t)(i + 1) }; t[i] = papp_thread_create(worker, &j, &c); }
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
static float edge(float x, float w) { x -= floorf(x); x = fminf(x, 1 - x); return stepf(0, w, x); }
static float panel_h(float u, float v, float *bright, float *em)      /* 8 m x 8 m of plates, u along the tunnel */
{
    float X = u * 4, Y = v * 4; int cy = (int)Y; X += (float)(cy & 1) * 0.5f; int cx = wrapi((int)floorf(X), 4); float fx = X - floorf(X), fy = Y - (float)cy, r = rnd2(cx, cy, 31), h = edge(X, 0.03f) * edge(Y, 0.03f);
    *bright = 0.78f + 0.32f * r; *em = 0;
    if (r < 0.28f) { float s = edge(fy * 7, 0.25f); if (fx > 0.14f && fx < 0.86f && fy > 0.14f && fy < 0.86f) { h *= 0.45f + 0.55f * s; *bright *= 0.65f + 0.35f * s; } }        /* a grille */
    else if (r < 0.5f) h *= 0.6f + 0.4f * edge(fx * 2, 0.04f) ;
    else if (r > 0.86f) { if (fabsf(fx - 0.5f) < 0.30f && fabsf(fy - 0.5f) < 0.055f) { *em = 1; h = 0.4f; } }                                                  /* a lamp */
    else if (r > 0.7f) { float q = fmaxf(fabsf(fx - 0.5f), fabsf(fy - 0.5f)); h *= 0.55f + 0.45f * stepf(0.30f, 0.34f, q); *bright *= q < 0.31f ? 0.8f : 1.f; }
    float bx = fminf(fx, 1 - fx) - 0.075f, by = fminf(fy, 1 - fy) - 0.075f, b = sqrtf(bx * bx + by * by); if (b < 0.022f) h += 0.35f;                         /* bolts */
    *bright *= 0.9f + 0.2f * fbm2(u * 8, v * 8, 8, 8, 4, 32); return h + 0.03f * noise2(u * 90, v * 30, 90, 30, 33);
}
static float deck_h(float u, float v, float *bright, float *em)       /* 8 m x 8 m, u along: an arrow in the middle, a line at the sides */
{
    float h = edge(u * 2, 0.012f) * edge(v * 2 + 0.5f, 0.012f), c = v - 0.5f, k = u * 2 + fabsf(c) * 2.2f; k -= floorf(k); *bright = 0.85f + 0.25f * fbm2(u * 8, v * 8, 8, 8, 4, 41); *em = 0;
    if (fabsf(c) < 0.13f && k > 0.40f && k < 0.58f) *em = 0.75f;
    float e = fminf(v, 1 - v); if (e < 0.012f) { *em = 1; h = 0.5f; }
    /* a tread */
    float a = (u + v) * 48, b = (u - v) * 48; if (fabsf(c) > 0.16f && e > 0.03f) h += 0.16f * stepf(0.32f, 0.12f, fabsf(a - floorf(a) - 0.5f)) * stepf(0.45f, 0.4f, fabsf(b - floorf(b) - 0.5f));
    return h;
}
static void surf_row(int y, void *ctx)
{
    surf_t *s = ctx; float v = ((float)y + 0.5f) / TN;
    for (int x = 0; x < TN; x++) {
        float u = ((float)x + 0.5f) / TN, br = 1, em = 0, h; int i = y * TN + x; uint8_t *a = s->a + 3 * i;
        if (s->kind == T_ROCK_A) {                     /* the colours: 64 m x 64 m, layers of stone with stains running down */
            float w = fbm2(u * 4, v * 3, 4, 3, 4, 1), l = noise2(u * 2 + w, (v + 0.035f * w) * 26, 2, 26, 2), l2 = noise2(u * 3, (v + 0.03f * w) * 71, 3, 71, 3), st = fbm2(u * 30, v * 3, 30, 3, 3, 4), m = 0.74f + 0.20f * l + 0.10f * l2 + 0.16f * w - 0.22f * fmaxf(0, st - 0.05f);
            float warm = 0.05f * noise2(u * 3, v * 19 + w, 3, 19, 5); a[0] = u8(m + warm); a[1] = u8(m); a[2] = u8(m - warm); h = rock_h(u, v); br = 0.55f + 0.55f * h;
        } else if (s->kind == T_SAND_A) {
            float w = fbm2(u * 5, v * 5, 5, 5, 5, 6), p = fbm2(u * 40, v * 40, 40, 40, 2, 7), m = 0.80f + 0.22f * w + 0.10f * p; a[0] = u8(m + 0.03f * w); a[1] = u8(m); a[2] = u8(m - 0.04f * w); h = sand_h(u, v); br = 0.80f + 0.5f * h;
        } else {
            h = s->kind == T_PANEL_A ? panel_h(u, v, &br, &em) : deck_h(u, v, &br, &em); float d = 0.72f + 0.2f * fbm2(u * 3, v * 3, 3, 3, 5, 9); a[0] = u8(d); a[1] = u8(d); a[2] = u8(d * 1.03f); br *= 0.55f + 0.45f * h;
        }
        s->h[i] = h; s->b[i] = br; s->e[i] = em;
    }
}
static void relief_row(int y, void *ctx)
{
    surf_t *s = ctx; float k = s->kind == T_ROCK_A ? 11.f : s->kind == T_SAND_A ? 15.f : 7.f;
    for (int x = 0; x < TN; x++) {
        int i = y * TN + x, l = y * TN + (x + TN - 1) % TN, r = y * TN + (x + 1) % TN, u = (y + 1) % TN * TN + x, d = (y + TN - 1) % TN * TN + x; uint8_t *o = s->d + 4 * i;
        float nx = (s->h[l] - s->h[r]) * k, ny = (s->h[d] - s->h[u]) * k, q = 1.f / sqrtf(1 + nx * nx + ny * ny); o[0] = u8(nx * q * 0.5f + 0.5f); o[1] = u8(ny * q * 0.5f + 0.5f); o[2] = u8(s->b[i] * 0.5f); o[3] = u8(s->e[i]);
    }
}
static void surface(int t)
{
    surf_t s = { t, malloc(TN * TN * 3), malloc(TN * TN * 4), malloc(TN * TN * 4), malloc(TN * TN * 4), malloc(TN * TN * 4) };
    par_for(TN, surf_row, &s); double m = 0; for (int i = 0; i < TN * TN; i++) m += s.b[i]; m /= TN * TN; papp_log("spacekarting: ground %d: brightness %.3f\n", t, m); for (int i = 0; i < TN * TN; i++) s.b[i] /= (float)m;      /* from afar it is drawn without its relief: as bright on average, or an edge goes along with the camera */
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
static bool neon(void) { return g_trk != &k_tracks[0]; }

/* the height of far table mountains, in radians */
static float mesa(float az, int layer)
{
    float u = az / PI2, f = layer == 0 ? 9.f : layer == 1 ? 7.f : 5.f; u -= floorf(u); int p = (int)f; float n = noise2(u * f, 0.5f, p, 1, 61u + (uint32_t)layer), n2 = noise2(u * f * 6, 0.5f, p * 6, 1, 71u + (uint32_t)layer), n3 = noise2(u * f * 40, 0.5f, p * 40, 1, 81u + (uint32_t)layer);
    float top = layer == 0 ? 0.060f : layer == 1 ? 0.105f : 0.15f;
    return 0.012f + top * (0.55f * stepf(0.05f, 0.13f, n + 0.15f * n2) + 0.35f * stepf(0.30f, 0.36f, n + 0.12f * n2) + 0.12f * n2 + 0.05f * n3 + 0.06f);
}
uint32_t sky_rgb(float az, float el, bool fine)
{
    const track_def_t *t = g_trk; bool nn = neon(); float e = clampf(el / 0.75f, 0, 1), sa = atan2f(g_sun[2], g_sun[0]), se = asinf(g_sun[1]), u = az / PI2; u -= floorf(u);
    uint32_t low = nn ? 0xF08A5C : 0xF6D8B4, mid = nn ? 0x8A3C86 : 0x86B4DE, high = nn ? 0x1A1046 : 0x2C66B8, c = e < 0.28f ? mix_rgb(low, mid, stepf(0, 0.28f, e)) : mix_rgb(mid, high, stepf(0.28f, 1.f, e));
    float cd = sinf(el) * sinf(se) + cosf(el) * cosf(se) * cosf(az - sa), sd = acosf(clampf(cd, -1, 1));
    if (fine && nn) {                                  /* stars */
        float sx = az * 60.f, sy = el * 60.f; int ix = (int)floorf(sx), iy = (int)floorf(sy); float r = rnd2(ix, iy, 91), dx = sx - (float)ix - 0.2f - 0.6f * rnd2(ix, iy, 92), dy = sy - (float)iy - 0.2f - 0.6f * rnd2(ix, iy, 93);
        if (r > 0.62f) c = mix_rgb(c, 0xFFF4E8, stepf(0.10f + 0.06f * r, 0.02f, sqrtf(dx * dx + dy * dy)) * stepf(0.08f, 0.35f, el) * (r * 2.2f - 1.2f));
        float mw = fbm2(u * 6, el * 3, 6, 64, 5, 94) + 0.6f - 3.4f * fabsf(el - 0.42f - 0.25f * sinf(az + 1)); if (mw > 0) c = mix_rgb(c, 0xE8A0E0, mw * 0.32f);
    }
    /* a planet with a ring ahead of the start, and its moon */
    {
        float pa = 0.27f, pe = 0.30f, R = nn ? 0.125f : 0.105f, dx = wrapf(az - pa) * cosf(pe) / R, dy = (el - pe) / R, r2 = dx * dx + dy * dy, day = nn ? 0.92f : 0.50f; const float lx = -0.72f, ly = 0.45f, lz = 0.53f;
        float rx = dx * 0.94f + dy * 0.34f, ry = (-dx * 0.34f + dy * 0.94f) / 0.24f, rr = sqrtf(rx * rx + ry * ry); bool front = ry < 0;
        float ring = rr > 1.32f && rr < 2.15f ? (0.35f + 0.5f * (0.5f + 0.5f * noise2(rr * 26, 0.5f, 64, 1, 95))) * stepf(1.32f, 1.38f, rr) * stepf(2.15f, 2.05f, rr) * (rr > 1.72f && rr < 1.78f ? 0.15f : 1.f) : 0;
        uint32_t rc = nn ? 0xF0C8E8 : 0xF4E6D0;
        if (ring > 0 && !(front) && r2 > 1) c = mix_rgb(c, rc, ring * day * 0.8f);
        if (r2 < 1) {
            float z = sqrtf(1 - r2), li = clampf(dx * lx + dy * ly + z * lz, 0, 1), b = noise2(dy * 6 + 0.35f * fbm2(dx * 3 + 8, dy * 3 + 8, 64, 64, 3, 97), 0.5f, 64, 1, 96) * 0.5f + 0.5f;
            uint32_t pc = mix_rgb(nn ? 0x6A3CB0 : 0xB86A48, nn ? 0xF0A0C8 : 0xF2D8B0, b); pc = shade_rgb(pc, 0.10f + 1.05f * li); if (!nn) pc = mix_rgb(pc, c, 0.25f);
            c = mix_rgb(c, pc, (li * 0.9f + (nn ? 0.75f : 0.1f)) * day * stepf(1, 0.965f, sqrtf(r2)) * (nn ? 1.1f : 1.5f));
        }
        if (ring > 0 && front) c = mix_rgb(c, rc, ring * day);
        float mx = wrapf(az + 0.42f) / 0.028f, my = (el - 0.36f) / 0.028f, m2 = mx * mx + my * my; if (m2 < 1) { float z = sqrtf(1 - m2), li = clampf(mx * lx + my * ly + z * lz, 0, 1); c = mix_rgb(c, shade_rgb(0xE8E4F0, 0.2f + 0.9f * li), day * li); }
    }
    /* clouds, thin and long, lit from the sun's side */
    {
        float y = el * 9.f, w = fbm2(u * 12, y, 12, 64, fine ? 5 : 2, 101), k = fbm2(u * 9 + 0.35f * w, y * 2.6f + w * 0.5f, 9, 128, fine ? 6 : 3, 102) + 0.15f * w, cov = stepf(nn ? 0.10f : 0.06f, nn ? 0.42f : 0.34f, k) * stepf(0.03f, 0.10f, el) * (nn ? 0.55f : 0.85f);
        float up = fine ? fbm2(u * 9 + 0.35f * w, (y + 0.10f) * 2.6f + w * 0.5f, 9, 128, 4, 102) + 0.15f * w : k; float li = clampf(0.62f + (k - up) * 2.6f, 0, 1);
        c = mix_rgb(c, nn ? mix_rgb(0x4A2060, 0xFF9A78, li) : mix_rgb(0xB49A98, 0xFFFAF0, li), cov);
    }
    float g = expf(-sd * 3.4f); c = mix_rgb(c, nn ? 0xFFB080 : 0xFFF2D8, clampf(g * 0.9f, 0, 1)); if (!fine) c = mix_rgb(c, 0xFFFFFF, stepf(0.24f, 0.12f, sd));
    /* three rows of mountains, the farther the paler */
    static const float fogk[3] = { 0.74f, 0.50f, 0.30f };
    for (int l = 2; l >= 0; l--) {                     /* the highest are the farthest */
        float h = mesa(az, l), d = h - el; if (d <= 0) continue;
        uint32_t base = nn ? mix_rgb(t->mesa, 0x6A3A78, 0.4f) : t->mesa; float st = fine ? noise2(u * 40, el * 260.f, 40, 512, 111u + (uint32_t)l) : 0, sh = fine ? noise2(u * 300, el * 14, 300, 64, 121u + (uint32_t)l) : 0;
        uint32_t mc = shade_rgb(base, 0.95f + 0.16f * st + 0.16f * sh); mc = mix_rgb(mc, t->fog, fogk[2 - l] * 0.0f + (l == 2 ? 0.70f : l == 1 ? 0.48f : 0.30f) + 0.25f * stepf(0.05f, 0, el)); c = mix_rgb(c, mc, clampf(d * 900.f, 0, 1));
    }
    return c;
}
static void sky_row(int y, void *ctx)
{
    uint8_t *p = (uint8_t *)ctx + y * SKW * 3; float el = lerpf(-3.f, 41.f, ((float)y + 0.5f) / SKH) * RAD;
    for (int x = 0; x < SKW; x++) { uint32_t c = sky_rgb(((float)x + 0.5f) / SKW * PI2, el, true); p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c; }
}
/* what paint mirrors: the sky over canyon walls, or a tunnel's lights */
#define ENV 64
static void env_row(int i, void *ctx)
{
    uint8_t **f = ctx; int face = i / ENV % 6, y = i % ENV; bool tun = i >= 6 * ENV; uint8_t *p = f[i / ENV] + y * ENV * 3;
    for (int x = 0; x < ENV; x++) {
        float s = 2.f * ((float)x + 0.5f) / ENV - 1, t = 2.f * ((float)y + 0.5f) / ENV - 1, d[3];
        switch (face) { case 0: d[0] = 1; d[1] = -t; d[2] = -s; break; case 1: d[0] = -1; d[1] = -t; d[2] = s; break; case 2: d[0] = s; d[1] = 1; d[2] = t; break; case 3: d[0] = s; d[1] = -1; d[2] = -t; break; case 4: d[0] = s; d[1] = -t; d[2] = 1; break; default: d[0] = -s; d[1] = -t; d[2] = -1; }
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), az = atan2f(d[2], d[0]), el = asinf(d[1] / l); uint32_t c;
        if (tun) {                                     /* two lines of light along the walls, lamps across the roof */
            float yz = sqrtf(d[1] * d[1] + d[2] * d[2]) + 1e-3f, an = atan2f(d[1], fabsf(d[2])), along = d[0] / yz * 1.4f; c = d[1] < 0 ? 0x0C0E12 : 0x181C24; c = mix_rgb(c, g_trk->tun_glow, 0.95f * stepf(0.10f, 0.03f, fabsf(an - 0.18f)) + 0.35f * stepf(0.5f, 0, fabsf(an - 0.18f)));
            float k = along - floorf(along); if (an > 1.0f && k > 0.35f && k < 0.62f) c = 0xF4FAFF; if (fabsf(d[0]) / l > 0.93f) c = mix_rgb(c, d[0] > 0 ? 0xE8F0F4 : 0x506070, 0.7f);
        } else {
            float side = fabsf(sinf(az)), wall = 1.02f * side * side; c = el > 0 ? sky_rgb(az, el, false) : shade_rgb(g_trk->sand[0], 0.75f);
            if (el < wall && el > -0.08f) { float lit = clampf(d[2] / l * -g_sun[2] * -1.f + 0.55f, 0.25f, 1.f); c = shade_rgb(g_trk->band[(int)(clampf(el * 6.f, 0, 5))], 0.45f + 0.7f * lit); }
        }
        p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c;
    }
}
void tex_track(void)
{
    if (g_tex[T_SKY]) { glDeleteTextures(1, &g_tex[T_SKY]); glDeleteTextures(2, g_env); }
    uint8_t *p = malloc(SKW * SKH * 3), *f[12]; par_for(SKH, sky_row, p); g_tex[T_SKY] = gl_tex(TX_RGB, SKW, SKH, p, false, false); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); free(p);
    for (int i = 0; i < 12; i++) f[i] = malloc(ENV * ENV * 3);
    par_for(12 * ENV, env_row, f); g_env[0] = gl_cube(ENV, f); g_env[1] = gl_cube(ENV, f + 6); for (int i = 0; i < 12; i++) free(f[i]);
}

/* ── small pictures for effects: 4 x 4 of 128 pixels; and the bonuses' icons ── */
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
    case FX_CHEVRON: { float q = x + fabsf(y) * 0.9f; *a = stepf(0.42f, 0.34f, fabsf(q - 0.35f)) * stepf(0.92f, 0.86f, fabsf(y)) * stepf(0.95f, 0.85f, fabsf(x)); break; }
    case FX_HEX: { /* a net of hexagons, repeating enough for a shield */ float X = x * 4, Y = y * 4 * 1.1547f; float q = X, w = Y * 0.5f; float a1 = fabsf(sinf(PI_F * (q))), a2 = fabsf(sinf(PI_F * (q * 0.5f + w))), a3 = fabsf(sinf(PI_F * (q * 0.5f - w))); *a = stepf(0.16f, 0.04f, fminf(a1, fminf(a2, a3))) * 0.8f + 0.12f; break; }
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
        fx_px(k, 2 * ((float)x + 0.5f) / FXN - 1, 2 * ((float)y + 0.5f) / FXN - 1, &l, &a); if (k != FX_SOLID && k != FX_HEX && (x == 0 || y == 0 || x == FXN - 1 || y == FXN - 1)) a = 0; o[0] = o[1] = o[2] = u8(l); o[3] = u8(a);
    }
    for (int k = 0; k < MAX_KARTS; k++) {              /* a kart's shadow, softened */
        for (int i = 0; i < SHN * SHN; i++) b[0][i] = (float)g_shadow[k][i] / 255.f;
        for (int pass = 0; pass < 4; pass++) for (int i = 0; i < SHN * SHN; i++) { int x = i % SHN, y = i / SHN; float s = 0; for (int d = -3; d <= 3; d++) { int q = pass & 1 ? y + d : x + d; q = q < 0 ? 0 : q >= SHN ? SHN - 1 : q; s += b[pass & 1][pass & 1 ? q * SHN + x : y * SHN + q]; } b[!(pass & 1)][i] = s / 7.f; }
        int c = FX_SHADOW0 + k; for (int i = 0; i < SHN * SHN; i++) { uint8_t *o = p + 4 * (((c >> 2) * FXN + i / SHN) * 512 + (c & 3) * FXN + i % SHN); o[0] = o[1] = o[2] = 255; o[3] = i % SHN == 0 || i / SHN == 0 || i % SHN == SHN - 1 || i / SHN == SHN - 1 ? 0 : u8(b[0][i]); }
    }
    g_tex[T_FX] = gl_tex(TX_RGBA, 512, 512, p, false, true); free(p);
}
/* distances for the icons */
static float dseg(float x, float y, float ax, float ay, float bx, float by) { float vx = bx - ax, vy = by - ay, t = clampf(((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy), 0, 1), dx = x - ax - t * vx, dy = y - ay - t * vy; return sqrtf(dx * dx + dy * dy); }
static float icon_d(int t, float x, float y)          /* below 0 inside; y down */
{
    float r = sqrtf(x * x + y * y), an = atan2f(y, x), d = 9;
    switch (t) {
    case IT_SEEKER: d = fminf(dseg(x, y, -0.45f, 0.45f, 0.35f, -0.35f) - 0.17f, fminf(dseg(x, y, -0.5f, 0.1f, -0.15f, 0.15f), dseg(x, y, -0.1f, 0.5f, -0.15f, 0.15f)) - 0.09f); d = fminf(d, dseg(x, y, 0.3f, -0.3f, 0.58f, -0.58f) - 0.06f); d = fmaxf(d, 0.07f - sqrtf((x - 0.18f) * (x - 0.18f) + (y + 0.18f) * (y + 0.18f))); break;
    case IT_MINE: d = r - 0.36f; for (int k = 0; k < 8; k++) { float a = (float)k * PI_F / 4; d = fminf(d, dseg(x, y, 0.3f * cosf(a), 0.3f * sinf(a), 0.66f * cosf(a), 0.66f * sinf(a)) - 0.065f); } d = fmaxf(d, 0.13f - r); break;
    case IT_SHIELD: { float q = y < 0 ? fmaxf(fabsf(x) - 0.52f, -y - 0.6f) : fabsf(x) - 0.52f * sqrtf(fmaxf(0, 1 - y * y / 0.46f)); if (y > 0.68f) q = 1; d = fmaxf(q, -(q + 0.14f)); d = fminf(d, fmaxf(q + 0.24f, 0)); if (q + 0.24f < 0) d = -0.1f; break; }
    case IT_BOOST: for (int k = 0; k < 3; k++) { float c = -0.42f + 0.38f * (float)k; d = fminf(d, fminf(dseg(x, y, -0.45f, c + 0.38f, 0, c), dseg(x, y, 0.45f, c + 0.38f, 0, c)) - 0.10f); } break;
    case IT_MAGNET: { float q = y > 0 ? fabsf(r - 0.42f) - 0.15f : fabsf(fabsf(x) - 0.42f) - 0.15f; d = y < -0.6f ? 1 : q; if (y < -0.28f && y > -0.36f) d = 1; break; }
    case IT_FLARES: for (int k = -1; k <= 1; k++) { float a = -PI_F / 2 + 0.55f * (float)k, c = cosf(a), s = sinf(a); d = fminf(d, dseg(x, y, 0.15f * c, 0.5f + 0.15f * s, 0.75f * c, 0.5f + 0.75f * s) - 0.06f); d = fminf(d, sqrtf((x - 0.95f * c) * (x - 0.95f * c) + (y - 0.5f - 0.95f * s) * (y - 0.5f - 0.95f * s)) - 0.15f); } break;
    case IT_WELL: { float s = an * 2 + 10 * powf(r + 0.01f, 0.6f); d = r > 0.72f ? r - 0.72f : fmaxf(-sinf(s) * 0.12f, r - 0.72f); if (r < 0.15f) d = -0.1f; break; }
    case IT_PHASE: { float c = 9; for (int k = 0; k < 3; k++) c = fminf(c, fabsf(sqrtf((x - 0.26f * (float)(k - 1)) * (x - 0.26f * (float)(k - 1)) + y * y) - 0.42f) - 0.055f); d = c; break; }
    }
    return d;
}
static void icons(void)
{
    uint8_t *p = malloc(512 * 256 * 4);                /* 4 x 2 of 128 */
    for (int i = 0; i < 512 * 256; i++) {
        int k = (i % 512) / 128 + (i / 512 / 128) * 4, t = k + 1; float x = ((float)(i % 128) + 0.5f) / 56.f - 128.f / 112.f, y = ((float)(i / 512 % 128) + 0.5f) / 56.f - 128.f / 112.f, d = icon_d(t, x, y), c = stepf(0.025f, -0.025f, d), g = expf(-fmaxf(d, 0) * 7.f) * 0.55f * stepf(1.1f, 0.75f, sqrtf(x * x + y * y));
        uint32_t q = mix_rgb(item_rgb(t), 0xFFFFFF, 0.25f + 0.6f * stepf(0.4f, -0.6f, y)); q = mix_rgb(item_rgb(t), q, c); p[4 * i] = (uint8_t)(q >> 16); p[4 * i + 1] = (uint8_t)(q >> 8); p[4 * i + 2] = (uint8_t)q; p[4 * i + 3] = u8(fmaxf(c, g));
    }
    g_tex[T_ICON] = gl_tex(TX_RGBA, 512, 256, p, false, true); free(p);
}
void tex_fixed(void)
{
    static const int k[4] = { T_ROCK_A, T_SAND_A, T_PANEL_A, T_DECK_A }; for (int i = 0; i < 4; i++) surface(k[i]);
    water(); fx_make(); icons();
    uint8_t *p = calloc(1024 * 512, 2); ui_font_atlas(p, 1024, 512); g_tex[T_FONT] = gl_tex(TX_LA, 1024, 512, p, false, true); free(p);
    p = calloc(1024 * 256, 4); ui_logo(p, 1024, 256); g_tex[T_LOGO] = gl_tex(TX_RGBA, 1024, 256, p, false, true); free(p);
}
void tex_free(void) { glDeleteTextures(T_COUNT, g_tex); glDeleteTextures(2, g_env); memset(g_tex, 0, sizeof g_tex); }
