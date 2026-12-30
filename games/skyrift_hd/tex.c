/* Skyrift HD: every picture, worked out when the game starts (on all cores). Nothing is loaded. */
#include "sr.h"
#include <stdlib.h>

GLuint g_tex[T_COUNT], g_env[2];
look_t g_look;

/* ── work on all cores ── */
typedef struct { void (*f)(int, void *); void *ctx; int n, next; } job_t;
static int worker(void *a) { job_t *j = a; for (int i; (i = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED)) < j->n;) j->f(i, j->ctx); return 0; }
void par_for(int n, void (*f)(int, void *), void *ctx)
{
    job_t j = { f, ctx, n, 0 }; papp_thread_t *t[3];
    for (int i = 0; i < 3; i++) { papp_thread_cfg_t c = { .name = "sky_make", .stack_size = 65536, .prio = PAPP_PRIO_NORMAL, .core = (int8_t)(i + 1) }; t[i] = papp_thread_create(worker, &j, &c); }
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
static uint8_t u8(float v) { return (uint8_t)(clampf(v, 0, 1) * 255.f + 0.5f); }
static float box(float a, float b, float s, float x) { return stepf(a - s, a + s, x) * stepf(b + s, b - s, x); }      /* 1 between a and b, edges 2 s wide */
static float fr(float x) { return x - floorf(x); }
static float gauss(float d, float w) { return expf(-d * d / (w * w)); }

/* ── a surface: colour with light of its own, and a relief ── */
typedef struct { float c[3], e, h, b, g; } px_t;       /* colour, light of its own, height in m, brightness of what lies deep, gloss */
typedef px_t (*surf_t)(float u, float v);
typedef struct { surf_t f; int w, h; uint8_t *a, *d; float *hh, *b, *g; float mx, my; } pic_t;
static void col(px_t *p, uint32_t c, float k) { float f[3]; rgbf(c, f); for (int i = 0; i < 3; i++) p->c[i] = f[i] * k; }
static void to(px_t *p, uint32_t c, float k, float t) { float f[3]; rgbf(c, f); t = clampf(t, 0, 1); for (int i = 0; i < 3; i++) p->c[i] = lerpf(p->c[i], f[i] * k, t); }
/* light: its colour replaces the paint's */
static void lit(px_t *p, uint32_t c, float t) { to(p, c, 1, t); p->e = fmaxf(p->e, clampf(t, 0, 1)); }
static void pic_row(int y, void *ctx)
{
    pic_t *s = ctx; float v = ((float)y + 0.5f) / (float)s->h;
    for (int x = 0; x < s->w; x++) { int i = y * s->w + x; px_t p = s->f(((float)x + 0.5f) / (float)s->w, v); if (s->a) { s->a[4 * i] = u8(p.c[0]); s->a[4 * i + 1] = u8(p.c[1]); s->a[4 * i + 2] = u8(p.c[2]); s->a[4 * i + 3] = u8(p.e); } if (s->d) { s->hh[i] = p.h; s->b[i] = p.b; s->g[i] = p.g; } }
}
static void relief_row(int y, void *ctx)
{
    pic_t *s = ctx; int w = s->w, h = s->h;
    for (int x = 0; x < w; x++) {
        int i = y * w + x; float nx = (s->hh[y * w + (x + w - 1) % w] - s->hh[y * w + (x + 1) % w]) * s->mx, ny = (s->hh[(y + h - 1) % h * w + x] - s->hh[(y + 1) % h * w + x]) * s->my, q = 1.f / sqrtf(1 + nx * nx + ny * ny); uint8_t *o = s->d + 4 * i;
        o[0] = u8(nx * q * 0.5f + 0.5f); o[1] = u8(ny * q * 0.5f + 0.5f); o[2] = u8(s->b[i] * 0.6667f); o[3] = u8(s->g[i]);
    }
}
/* mw, mh: how many metres it covers */
static void surface(surf_t f, int w, int h, float mw, float mh, int ta, int td, int aa, int ad)
{
    size_t n = (size_t)w * h; pic_t s = { f, w, h, ta >= 0 ? malloc(n * 4) : NULL, td >= 0 ? malloc(n * 4) : NULL, malloc(n * 4), malloc(n * 4), malloc(n * 4), (float)w / mw * 0.5f, (float)h / mh * 0.5f }; par_for(h, pic_row, &s);
    if (s.a) { g_an_now = aa; g_tex[ta] = gl_tex(TX_RGBA, w, h, s.a, true, true); }
    if (s.d) { double sum = 0; for (size_t i = 0; i < n; i++) sum += s.b[i]; float k = (float)((double)n / sum); for (size_t i = 0; i < n; i++) s.b[i] *= k; par_for(h, relief_row, &s); g_an_now = ad; g_tex[td] = gl_tex(TX_RGBA, w, h, s.d, true, true); }
    g_an_now = 0; free(s.a); free(s.d); free(s.hh); free(s.b); free(s.g);
}

/* a tread of flat studs, 1 on top of one */
static float stud(float x, float y) { float a = fr(x + ((int)floorf(y) & 1 ? 0.5f : 0)) - 0.5f, b = fr(y) - 0.5f; return stepf(0.50f, 0.36f, fmaxf(fabsf(a) + fabsf(b) * 0.55f, fabsf(b) * 1.05f)); }
/* ── the road: u across, 16 m, v along, 32 m ── */
static px_t road_px(float u, float v)
{
    px_t p = { .b = 1 }; float m = (u - 0.5f) * 16.f, am = fabsf(m), y = v * 32.f, w = fbm2(u * 4, v * 8, 4, 8, 5, 31), f = fbm2(u * 24, v * 48, 24, 48, 3, 33), g = noise2(u * 250, v * 500, 250, 500, 32); const bool nt = g_td->night;
    /* plates, 8 m long, joints between them */
    float row = floorf(y / 8), sx = m + 8 + ((int)row & 1 ? 2.f : 0), jx = fabsf(fr(sx / 4) - 0.5f) * 4, jy = fabsf(fr(y / 8) - 0.5f) * 8, joint = fmaxf(stepf(1.955f, 1.985f, jx), stepf(3.95f, 3.985f, jy)), id = rnd2((int)floorf(sx / 4), (int)row, 71);
    float hex = stud(u * 40, v * 80);
    col(&p, nt ? 0x3A3F4E : 0x6A6E78, 0.90f + 0.10f * (id - 0.5f) + 0.16f * w + 0.05f * f + 0.05f * g); p.h = 0.012f * w + 0.0012f * g - 0.03f * joint; p.g = nt ? 0.42f : 0.24f;
    /* a fine tread in the middle of the lanes, darker lines where the ships fly */
    float tread = box(1.0f, 6.2f, 0.05f, am) * (1 - joint); p.h += 0.006f * hex * tread; for (int i = 0; i < 3; i++) p.c[i] *= 1 - 0.10f * tread * (1 - hex);
    float run = gauss(am - 3.1f, 1.3f) + 0.6f * gauss(am, 0.9f); to(&p, 0x15161C, 1, 0.20f * run * (0.7f + 0.8f * w)); to(&p, 0x101116, 1, joint * 0.75f);
    if (nt) { float wet = stepf(-0.10f, 0.22f, w + 0.25f * f); p.g = lerpf(p.g, 0.95f, wet); p.h *= 1 - 0.8f * wet; for (int i = 0; i < 3; i++) p.c[i] *= 1 - 0.30f * wet; } else p.g += 0.30f * stepf(0.0f, 0.3f, w);
    /* paint: arrows in the middle, a dashed line either side of it, blocks at the edge */
    float ay = fr(y / 16) * 16, ch = fmaxf(box(0, 0.42f, 0.04f, ay - 4 + am * 0.85f), box(0, 0.42f, 0.04f, ay - 5.4f + am * 0.85f)) * stepf(1.55f, 1.5f, am), wear = stepf(-0.40f, -0.02f, f + 0.5f * w);
    to(&p, 0xE4E8F0, nt ? 0.55f : 0.86f, ch * wear * 0.75f); to(&p, 0xE4E8F0, nt ? 0.6f : 0.9f, box(2.02f, 2.14f, 0.03f, am) * box(0, 2.6f, 0.05f, fr(y / 8) * 8 - 1) * wear * 0.9f);
    float blk = box(6.55f, 7.02f, 0.03f, am), odd = fr(y / 4) < 0.5f ? 1.f : 0.f; to(&p, odd > 0.5f ? 0xE8EAEE : mix_rgb(g_td->neon2, 0x202028, 0.35f), nt ? 0.55f : 0.9f, blk * wear); p.h += 0.006f * blk;
    /* the light along the edge lies in a groove and shines on what is near */
    float d = am - 7.38f, gl = gauss(d, 0.075f), sp = gauss(d, 0.55f); p.h -= 0.05f * gl; float bar = box(0.0f, 0.94f, 0.02f, fr(y / 4)); lit(&p, g_td->neon, (nt ? 0.30f : 0.10f) * sp * bar); if (fabsf(d) < 0.13f) lit(&p, mix_rgb(g_td->neon, 0xFFFFFF, 0.65f * gauss(d, 0.05f)), stepf(0.13f, 0.09f, fabsf(d)) * bar);
    p.b = 0.98f + 3.f * p.h; return p;
}
/* ── everything built beside and below the road: strips side by side, 16 m along ── */
static px_t kit_px(float u, float v)
{
    px_t p = { .b = 1, .g = 0.25f }; const bool nt = g_td->night; float y = v * 16, w = fbm2(u * 6, v * 6, 6, 6, 4, 131), g = noise2(u * 200, v * 200, 200, 200, 132); uint32_t base = nt ? 0x59607A : 0xC2C6D0, dark = nt ? 0x1E212C : 0x4A4E5A;
#define IN(a, b) ((u - (a)) / ((b) - (a)))
    float s;
    if ((s = IN(KIT_WALL0, KIT_WALL1)) < 1.012f) {     /* the wall's inner side, s = 0 at the road */
        float j = fabsf(fr(y / 4) - 0.5f) * 4, joint = stepf(1.95f, 1.98f, j); col(&p, base, 0.92f + 0.12f * w + 0.03f * g); p.h = 0.03f - 0.03f * joint; p.g = 0.55f;
        float sk = stepf(0.20f, 0.17f, s); to(&p, dark, 0.9f, sk); p.h -= 0.05f * sk; float rec = box(0.27f, 0.55f, 0.012f, s); p.h -= 0.06f * rec; to(&p, dark, 0.7f, rec * 0.9f);
        float pn = box(0.62f, 0.93f, 0.01f, s) * box(0.2f, 3.8f, 0.03f, fr(y / 4) * 4); p.h -= 0.012f * pn; float yy = fr(y / 4) * 4, ar = 0; for (int i = 0; i < 3; i++) ar = fmaxf(ar, box(0, 0.20f, 0.02f, yy - 1.2f - 0.55f * (float)i + fabsf(s - 0.775f) * 1.7f)); if (((int)(y / 4) & 1) == 0) to(&p, g_td->neon2, nt ? 0.75f : 0.9f, ar * pn); else to(&p, dark, 1, 0.5f * pn * box(1.0f, 3.0f, 0.03f, yy) * (fr(s * 16) < 0.5f ? 1.f : 0.f));
        to(&p, 0x0C0D12, 1, joint * 0.8f); float gl = gauss(s - 0.41f, 0.05f), sp = gauss(s - 0.41f, 0.22f); lit(&p, g_td->neon, 0.36f * sp); lit(&p, mix_rgb(g_td->neon, 0xFFFFFF, 0.75f * gl), stepf(0.085f, 0.06f, fabsf(s - 0.41f))); float dirt = stepf(0.4f, 0, s) * (0.4f + w); to(&p, 0x1A1A20, 1, 0.35f * dirt * (1 - p.e)); p.b = 0.9f + 3 * p.h;
    } else if ((s = IN(KIT_CAP0, KIT_CAP1)) < 1.03f) { /* its top: blocks of two colours */
        bool odd = fr(y / 4) < 0.5f; col(&p, odd ? (nt ? 0x9AA2B8 : 0xEDEFF4) : mix_rgb(g_td->neon2, 0x282A34, nt ? 0.45f : 0.2f), 0.92f + 0.12f * w); p.g = 0.5f; float j = stepf(0.96f, 0.985f, fabsf(fr(y / 2) - 0.5f) * 2); to(&p, 0x14151A, 1, 0.8f * j); p.h = -0.02f * j;
    } else if ((s = IN(KIT_OUT0, KIT_OUT1)) < 1.012f) {        /* outer side, s = 0 at the top */
        col(&p, base, 0.86f + 0.14f * w); float rib = box(0.78f, 1.2f, 0.03f, fr(y / 2) * 2), bay = 1 - rib; p.h = 0.10f * rib; int id = (int)(y / 2); float r = rnd2(id, 3, 5); to(&p, dark, 1.1f, 0.65f * bay * box(0.16f, 0.94f, 0.02f, s)); if (r > 0.45f) { float gr = fr(s * 22) < 0.5f ? 1.f : 0.f; p.h += 0.02f * gr * bay; to(&p, 0x101116, 1, 0.4f * gr * bay * box(0.3f, 0.8f, 0.02f, s)); }
        float win = bay * box(0.44f, 0.56f, 0.01f, s) * box(0.10f, 0.36f, 0.02f, fabsf(fr(y / 2 - 0.5f) - 0.5f)); if (r < 0.45f) lit(&p, nt ? 0xFFD890 : 0xFFE8C0, win * (nt ? 0.9f : 0.5f)); float gl = gauss(s - 0.06f, 0.022f); lit(&p, g_td->neon2, 0.28f * gauss(s - 0.06f, 0.10f)); lit(&p, mix_rgb(g_td->neon2, 0xFFFFFF, 0.6f * gl), stepf(0.035f, 0.022f, fabsf(s - 0.06f))); to(&p, 0x20222A, 1, 0.4f * stepf(0.7f, 1, s) * (0.6f + w)); p.b = 0.8f + 2 * p.h;
    } else if ((s = IN(KIT_UND0, KIT_UND1)) < 1.012f) {        /* below: beams, pipes, a lamp every 8 m */
        float rib = box(0.7f, 1.3f, 0.03f, fr(y / 2) * 2), lon = fmaxf(box(0.02f, 0.10f, 0.006f, s), fmaxf(box(0.90f, 0.98f, 0.006f, s), box(0.46f, 0.54f, 0.006f, s))), k = fmaxf(rib, lon); col(&p, dark, 1.0f + 0.2f * w); to(&p, base, 0.72f, k * 0.8f); p.h = 0.16f * k; float pipe = gauss(s - 0.27f, 0.02f) + gauss(s - 0.33f, 0.014f); p.h += 0.1f * pipe * (1 - k); to(&p, 0x7A5A40, 0.9f, pipe * (1 - k) * 0.7f);
        float d = hypotf((s - 0.72f) * 13, (fr(y / 8) - 0.5f) * 8); lit(&p, 0xFFE0B0, 0.5f * gauss(d, 1.2f) * (nt ? 1.f : 0.5f)); lit(&p, 0xFFF4DC, stepf(0.34f, 0.26f, d)); p.b = 0.75f + 1.6f * p.h;
    } else if ((s = IN(KIT_MET0, KIT_MET1)) < 1.06f) { col(&p, base, 0.90f + 0.10f * w + 0.05f * noise2(u * 300, v * 6, 300, 6, 133)); p.g = 0.6f; float j = stepf(0.95f, 0.975f, fabsf(fr(y / 4) - 0.5f) * 2); to(&p, 0x181A20, 1, 0.7f * j); p.h = -0.02f * j; }
    else { p.g = 0; uint32_t c = u < 0.91f ? g_td->neon : u < 0.95f ? g_td->neon2 : 0xFFFFFF; lit(&p, mix_rgb(c, 0xFFFFFF, 0.45f), 1); }
    return p;
}
/* ── a house's front: 16 x 16 windows of 4 m; the relief has 4 x 4 of them ── */
static float win_at(float bx, float by, int row, float *edge)      /* bx, by: 0..1 in a window's bay */
{
    if ((row & 15) == 15) { *edge = 0; return 0; } float a = box(0.11f, 0.89f, 0.012f, bx) * box(0.20f, 0.86f, 0.012f, by), m = fmaxf(box(0.485f, 0.515f, 0.006f, bx), box(0.60f, 0.62f, 0.006f, by)); *edge = m; return a * (1 - m);
}
static px_t face_px(float u, float v)
{
    px_t p = { .b = 1, .g = 0.1f }; const bool nt = g_td->night; int bx = (int)(u * 16), by = (int)(v * 16); float x = fr(u * 16), y = fr(v * 16), e, k = win_at(x, y, by, &e), w = fbm2(u * 6, v * 6, 6, 6, 4, 231), r = rnd2(bx, by, 51), r2 = rnd2(bx, by, 52), row = rnd2(by, 9, 53), clus = noise2((float)bx * 0.31f, (float)by * 0.27f, 5, 4, 54);
    col(&p, 0xC8CAD2, 0.92f + 0.12f * w); to(&p, 0x6A6E7C, 1, 0.5f * box(0.0f, 0.12f, 0.02f, y)); if ((bx & 3) == 0) to(&p, 0xF0F0F4, 1, 0.6f * box(-1, 0.09f, 0.01f, x)); if (by == 15) { float l = fr(y * 9); col(&p, 0x7A7E8C, l < 0.5f ? 0.75f : 1.1f); return p; }
    float lt = nt ? (r < 0.30f + 0.35f * clus + (row > 0.86f ? 0.5f : 0) ? 1.f : 0.f) : (r < 0.07f ? 0.8f : 0.f); float blind = r2 > 0.5f ? stepf(0.86f - 0.5f * (r2 - 0.5f) * 1.6f, 0.87f - 0.5f * (r2 - 0.5f) * 1.6f, y) : 0;
    uint32_t glass = nt ? 0x10141F : mix_rgb(0x3E5878, 0x9FB4C8, clampf(y * 0.7f + 0.3f * w, 0, 1)), warm = r2 < 0.55f ? mix_rgb(0xFFC878, 0xFFE8B8, r2 * 1.8f) : r2 < 0.85f ? 0xD8ECFF : mix_rgb(g_td->neon, 0xFFFFFF, 0.35f); to(&p, glass, 1, k);
    if (lt > 0) { float in = (0.55f + 0.45f * stepf(0.2f, 0.9f, y)) * (0.82f + 0.36f * noise2(u * 64, v * 48, 64, 48, 55)) * (1 - 0.55f * blind); lit(&p, shade_rgb(warm, in), k * lt); } else if (blind > 0) to(&p, 0xD8D4CC, nt ? 0.2f : 0.85f, k * blind * 0.6f);
    return p;
}
static px_t facerelief_px(float u, float v) { px_t p = { .b = 1 }; float x = fr(u * 4), y = fr(v * 4), e, k = win_at(x, y, 0, &e); p.h = -0.22f * k + 0.10f * box(0.02f, 0.10f, 0.02f, y); p.g = 0.06f + 0.94f * k; p.b = 1 - 0.10f * k; return p; }
/* ── the land: rock with some grass (day), a quay's slabs (night); 16 m ── */
static px_t land_px(float u, float v)
{
    px_t p = { .b = 1, .g = 0 }; float w = fbm2(u * 3, v * 3, 3, 3, 5, 331), f = fbm2(u * 14, v * 14, 14, 14, 4, 332), g = noise2(u * 170, v * 170, 170, 170, 333);
    if (g_td->night) { float jx = fabsf(fr(u * 4) - 0.5f) * 2, jy = fabsf(fr(v * 4) - 0.5f) * 2, j = stepf(0.965f, 0.985f, fmaxf(jx, jy)), id = rnd2((int)(u * 4), (int)(v * 4), 334); col(&p, 0xA8A8B4, 0.8f + 0.16f * id + 0.2f * w + 0.08f * g); to(&p, 0x202028, 1, 0.7f * j); p.h = -0.05f * j + 0.01f * f; p.b = 1 + 2 * p.h; return p; }
    float d2, c1 = cells(u * 5 + 0.35f * w, v * 5 + 0.35f * f, 5, 5, 335, &d2), cr = stepf(0.10f, 0.0f, d2 - c1), r = 1 - fabsf(noise2(u * 6 + 0.4f * f, v * 6, 6, 6, 336)); p.h = 0.42f * w + 0.22f * f + 0.25f * r * r - 0.28f * cr + 0.03f * g; col(&p, 0xB8ACA4, 0.84f + 0.20f * w + 0.16f * f + 0.06f * g); to(&p, 0x86766E, 1, cr * 0.5f);
    float gr = stepf(-0.02f, 0.22f, -w + 0.4f * f), bl = noise2(u * 90, v * 90, 90, 90, 337); to(&p, bl > 0 ? 0x8A8A54 : 0x6C7444, 0.95f + 0.3f * bl, gr * 0.36f); p.h = lerpf(p.h, 0.05f * bl - 0.05f, gr * 0.7f); p.b = 0.92f + 0.5f * p.h; return p;
}

/* ── signs: 8 pictures of 512 x 128 ── */
static float txt(const char *t, float x, float y, float cx, float cy, float h, float *w) { float L = ui_width(1, t); (void)w; float Y = (y - cy) / h + 0.5f, X = (x - cx) / h + L * 0.5f - (0.5f - Y) * 0.18f; return stepf(0.4f, 0.6f, ui_letter(t, X, Y)); }
static float ring(float x, float y, float r, float w) { return stepf(w, w * 0.6f, fabsf(hypotf(x, y) - r)); }
static void sign_row(int Y, void *ctx)
{
    uint8_t *o = (uint8_t *)ctx + Y * 1024 * 4;
    for (int X = 0; X < 1024; X++) {
        int k = X / 512 + 2 * (Y / 128); float x = ((float)(X & 511) + 0.5f) / 128.f, y = 1 - ((float)(Y & 127) + 0.5f) / 128.f, yd = 1 - y; float c[3] = { 0.02f, 0.02f, 0.04f }, f[3]; (void)yd;
#define ADD(C, K) do { rgbf(C, f); float q = K; for (int e = 0; e < 3; e++) c[e] += f[e] * q; } while (0)
#define PUT(C, K) do { rgbf(C, f); float q = clampf(K, 0, 1); for (int e = 0; e < 3; e++) c[e] = lerpf(c[e], f[e], q); } while (0)
        float ty = 1 - y; static const char *const nm[NSIGNS] = { "SKYRIFT", "VOLTA", "KESTREL", "NOVA CELLS", "AXION", "RAPTA", "ZENITH AIR", "AG LEAGUE" }; static const uint32_t bg[NSIGNS] = { 0x0A1030, 0x103CB0, 0xB01420, 0x401878, 0xE8B810, 0x181818, 0x0C6838, 0x101828 }, fg[NSIGNS] = { 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFD050, 0x18183C, 0xFF7A18, 0xFFFFFF, 0xFFFFFF };
        PUT(bg[k], 1); ADD(0xFFFFFF, 0.10f * y);
        switch (k) {
        case 0: ADD(g_td->neon, 0.5f * gauss(y - 0.12f, 0.12f)); ADD(g_td->neon2, 0.5f * gauss(y - 0.88f, 0.12f)); for (int i = 0; i < 4; i++) { ADD(g_td->neon, 0.8f * box(0, 0.10f, 0.02f, x - 0.18f - 0.2f * (float)i + fabsf(y - 0.5f) * 0.5f) * box(0.2f, 0.8f, 0.02f, y)); } break;
        case 1: PUT(0xFFC020, box(0, 0.16f, 0.01f, x - 0.25f - (y - 0.5f) * 0.4f + (y > 0.5f ? 0.12f : -0.12f)) * box(0.12f, 0.88f, 0.01f, y)); PUT(0xFFC020, box(0.05f, 0.09f, 0.005f, y)); break;
        case 2: for (int i = 0; i < 3; i++) PUT(0xFFFFFF, box(0, 0.09f, 0.01f, y - 0.25f - 0.2f * (float)i + fabsf(x - 0.55f) * 0.45f) * stepf(0.5f - 0.1f * (float)i, 0.48f - 0.1f * (float)i, fabsf(x - 0.55f))); break;
        case 3: ADD(0xFFD050, 1.2f * ring(x - 0.45f, y - 0.5f, 0.26f, 0.05f)); ADD(0xFF60C0, 0.9f * gauss(hypotf(x - 0.45f, y - 0.5f), 0.16f)); break;
        case 4: PUT(0x18183C, box(0.0f, 4, 0.01f, x) * (fr(x * 2 + y) < 0.5f ? 1.f : 0.f) * (y < 0.14f || y > 0.86f ? 1.f : 0.f)); break;
        case 5: ADD(0xFF5A08, 0.9f * box(0, 1, 0.02f, 1 - fabsf(y - 0.5f) * 3 + (x < 0.9f ? 0 : -2)) * box(0.12f, 0.8f, 0.02f, x)); ADD(0xFF5A08, 0.5f * gauss(y, 0.2f)); break;
        case 6: PUT(0xFFFFFF, ring(x - 0.5f, y - 0.5f, 0.28f, 0.03f)); PUT(0xFFFFFF, box(0, 0.12f, 0.01f, y - 0.36f - (x - 0.5f) * 0.6f) * stepf(0.4f, 0.38f, fabsf(x - 0.5f))); break;
        default: for (int i = 0; i < 5; i++) ADD(g_td->neon2, 0.6f * box(0, 0.03f, 0.008f, y - 0.1f - 0.045f * (float)i * (1 + 0.6f * x)) * stepf(4, 1, x)); ADD(g_td->neon, 0.9f * gauss(hypotf(x - 0.5f, y - 0.55f), 0.13f)); break; }
        PUT(fg[k], txt(nm[k], x, ty, 2.35f, 0.5f, k == 3 || k == 6 || k == 7 ? 0.58f : 0.74f, NULL)); float ed = fminf(fminf(x, 4 - x), fminf(y, 1 - y)); PUT(0x05050A, stepf(0.035f, 0.02f, ed)); if (((X ^ Y) & 1) == 0 && ed > 0.04f) for (int e = 0; e < 3; e++) c[e] *= 0.93f;
        for (int e = 0; e < 3; e++) o[4 * X + e] = u8(c[e]); o[4 * X + 3] = 255;
    }
}

/* ── effects: 4 x 4 pictures, white with alpha ── */
#define FXN 128
void fx_cell(int k, float uv[4]) { const float e = 1.5f / (4 * FXN); uv[0] = (float)(k & 3) * 0.25f + e; uv[1] = (float)(k >> 2) * 0.25f + e; uv[2] = uv[0] + 0.25f - 2 * e; uv[3] = uv[1] + 0.25f - 2 * e; }
static void fx_row(int Y, void *ctx)
{
    uint8_t *o = (uint8_t *)ctx + Y * FXN * 4 * 2;
    for (int X = 0; X < FXN * 4; X++) {
        int k = X / FXN + 4 * (Y / FXN); float x = ((float)(X % FXN) + 0.5f) / FXN * 2 - 1, y = 1 - ((float)(Y % FXN) + 0.5f) / FXN * 2, r = hypotf(x, y), a = 0, l = 1, an = atan2f(y, x), ed = stepf(1, 0.85f, r);
        switch (k) {
        case FX_GLOW: a = (expf(-r * r * 5.5f) - 0.004f) * ed; break;
        case FX_SPARK: a = stepf(0.8f, 0.55f, r); break;
        case FX_SMOKE: case FX_SMOKE2: { float n = fbm2(x * 2.2f + 9, y * 2.2f + 9 + (float)k * 7, 256, 256, 5, 601), q = r + 0.55f * n; a = stepf(0.92f, 0.12f, q) * ed * (0.72f + 0.5f * n); l = 0.78f + 0.35f * n + 0.16f * y; break; }
        case FX_HALO: a = ed * (0.55f * expf(-r * r * 22) + 0.35f * expf(-r * 4.2f) + 0.03f * expf(-(r - 0.62f) * (r - 0.62f) * 160)); break;
        case FX_STREAK: a = expf(-y * y * 900 * (0.15f + x * x)) * stepf(1, 0, fabsf(x)) * 0.9f + 0.4f * expf(-y * y * 60 - x * x * 7) * ed; break;
        case FX_STAR: { float q = powf(fabsf(cosf(an * 2)), 24); a = ed * (expf(-r * r * 30) + q * expf(-r * 4.5f) * 0.8f); break; }
        case FX_SHADOW: { float s = ship_cover(x * 3.9f, y * 2.5f); a = stepf(-0.26f, 0.26f, s); break; }
        case FX_CHEVRON: { float d = y + fabsf(x) * 0.75f; a = box(0.05f, 0.62f, 0.03f, d + 0.12f) * stepf(0.98f, 0.92f, fabsf(x)) * (0.55f + 0.45f * stepf(0.05f, 0.55f, d + 0.12f)); break; }
        case FX_SOLID: a = 1; break;
        case FX_BEAM: a = expf(-x * x * 9) * stepf(1, 0.8f, fabsf(x)); break;
        case FX_CROSS: { float d = fabsf(x) + fabsf(y); a = box(0.70f, 0.86f, 0.02f, d) + box(-1, 0.42f, 0.03f, d) * (1 - box(-1, 0.20f, 0.03f, d)) * 0.9f; break; }
        case FX_RING: a = expf(-(r - 0.78f) * (r - 0.78f) * 260) * ed + 0.12f * stepf(0.2f, 0.8f, r) * stepf(0.9f, 0.8f, r); break;
        case FX_BLOB: a = stepf(1, 0.1f, r); break;
        case FX_FIRE: { float n = fbm2(x * 3 + 20, y * 3 + 20, 256, 256, 5, 611), q = r + 0.45f * n; a = stepf(0.9f, 0.3f, q) * ed; l = clampf(1.15f - q * 0.9f + 0.5f * n, 0, 1); break; }
        default: a = expf(-x * x * 7) * stepf(1, 0.75f, fabsf(x)); break; }
        o[2 * X] = u8(l); o[2 * X + 1] = u8(a);
    }
}

/* ── the sky ── */
#define SKW 4096
#define SKH 512
#define EL0 (-3.f)
#define EL1 41.f
static float s_saz, s_sel;                             /* where the sun or moon stands */
static float ridge(float az, float f, uint32_t s) { return fbm2(az / PI2 * f, 0.5f, (int)f, 1, 6, s); }
/* houses on the horizon: how high in degrees at az, and a window's light */
static float tower(float az, int n, uint32_t s, float lo, float hi, float el, float *win)
{
    float q = az / PI2 * (float)n; int i = (int)floorf(q); float x = q - (float)i, h = rnd2(wrapi(i, n), 1, s), d = 0.5f + 0.9f * noise2(az / PI2 * 9, 0.5f, 9, 1, s + 3); h = lo + (hi - lo) * h * h * clampf(d, 0.1f, 1.2f); float wd = 0.62f + 0.38f * rnd2(wrapi(i, n), 2, s); if (x > wd) h *= 0.35f; else if (fabsf(x - wd * 0.5f) < 0.05f && rnd2(wrapi(i, n), 4, s) > 0.6f) h *= 1.22f; else if (x < wd * 0.2f || x > wd * 0.8f) h *= 0.9f;
    float cx = x * PI2 / (float)n * DEG / 0.16f, cy = el / 0.16f; *win = rnd2((int)floorf(cx) + i * 40, (int)floorf(cy) + 100, s + 7) < 0.34f && fr(cx) < 0.62f && fr(cy) < 0.6f ? 0.45f + 0.55f * rnd2((int)floorf(cx) + i * 40, (int)floorf(cy), s + 8) : 0; return h;
}
uint32_t sky_rgb(float az, float el, bool fine)
{
    float c[3], f[3], e = el * DEG; float dz = az - s_saz; while (dz > PI_F) dz -= PI2; while (dz < -PI_F) dz += PI2; float ca = cosf(el) * cosf(s_sel) * cosf(dz) + sinf(el) * sinf(s_sel), sa = acosf(clampf(ca, -1, 1)) * DEG, near = expf(-sa * sa / 2400.f);
    if (!g_td->night) {
        uint32_t hz = mix_rgb(0xD8A098, 0xFFC27A, near), lo = mix_rgb(0xB08CA8, 0xF6A06C, near), mi = mix_rgb(0x6A6EA4, 0xB08CA0, near * 0.8f), up = 0x2E4684, k = e < 6 ? mix_rgb(hz, lo, stepf(-1, 6, e)) : e < 18 ? mix_rgb(lo, mi, stepf(6, 18, e)) : mix_rgb(mi, up, stepf(16, 62, e)); rgbf(k, c); rgbf(0xFFE0A0, f); float gl = 0.55f * expf(-sa / 9.f) + 0.25f * expf(-sa / 28.f); for (int i = 0; i < 3; i++) c[i] += f[i] * gl;
        if (e > 0.5f) {                                /* clouds: long banks low down, torn ones higher up; lit from below by the sun */
            float px = cosf(az) / (0.10f + sinf(fmaxf(el, 0))), pz = sinf(az) / (0.10f + sinf(fmaxf(el, 0))), n = fbm2(px * 0.9f + 64, pz * 0.9f + 64, 128, 128, fine ? 7 : 4, 701), n2 = fbm2(px * 0.9f + 64 + 0.16f * cosf(s_saz), pz * 0.9f + 64 + 0.16f * sinf(s_saz), 128, 128, fine ? 6 : 4, 701), a = stepf(0.02f, 0.40f, n + 0.06f) * stepf(1, 7, e) * 0.9f, lt = clampf(0.5f + (n - n2) * 2.6f + 0.25f * near, 0, 1);
            uint32_t cl = mix_rgb(mix_rgb(0x6C5C80, 0x9A7088, near), mix_rgb(0xF8B098, 0xFFDCA0, near), lt); rgbf(cl, f); for (int i = 0; i < 3; i++) c[i] = lerpf(c[i], f[i], a);
        }
        if (fine) { rgbf(0xFFF6DC, f); float disc = stepf(1.9f, 1.6f, sa); for (int i = 0; i < 3; i++) c[i] = lerpf(c[i], f[i] * 1.2f, disc); } else if (sa < 9) for (int i = 0; i < 3; i++) c[i] += stepf(9, 3, sa);
        /* three chains of mountains, the far ones pale; towers of the far city before them */
        static const struct { float f, lo, hi; uint32_t s, c0, c1; float hz; } m[3] = { { 7, 2.2f, 7.5f, 711, 0x8C7698, 0xC8A0A8, 0.62f }, { 11, 1.4f, 4.6f, 712, 0x6E5E84, 0xA88894, 0.42f }, { 17, 0.6f, 2.6f, 713, 0x54486C, 0x8A7082, 0.22f } };
        for (int i = 0; i < 3; i++) { float h = m[i].lo + (m[i].hi - m[i].lo) * (0.5f + 1.1f * ridge(az, m[i].f, m[i].s)); if (e < h) { float sl = ridge(az + 0.02f, m[i].f, m[i].s) - ridge(az - 0.02f, m[i].f, m[i].s), lt = clampf(0.45f + sl * (sinf(dz) > 0 ? -3.f : 3.f) + 0.35f * fbm2(az * 30, e * 1.3f, 188, 64, 4, 720), 0, 1); uint32_t k2 = mix_rgb(m[i].c0, m[i].c1, lt); k2 = mix_rgb(k2, mix_rgb(hz, 0xC89088, 0.4f), clampf(m[i].hz + 0.55f * stepf(h, 0, e) , 0, 1)); float a = fine ? stepf(h, h - 0.12f, e) : 1; rgbf(k2, f); for (int q = 0; q < 3; q++) c[q] = lerpf(c[q], f[q], a); } if (i == 1 && fine) { float wn, t = tower(az, 420, 731, 0.6f, 5.2f, e, &wn); if (e < t) { rgbf(mix_rgb(mix_rgb(0x7C6C8C, 0xD8A8A0, 0.5f + 0.4f * near), hz, stepf(3, 0, e) * 0.7f), f); for (int q = 0; q < 3; q++) c[q] = f[q] + (wn > 0.6f ? 0.07f : 0); } } }
    } else {
        rgbf(e < 14 ? mix_rgb(0x4A2070, 0x241046, stepf(-2, 14, e)) : mix_rgb(0x241046, 0x070618, stepf(14, 50, e)), c); float gl = fmaxf(0, 0.5f + noise2(az / PI2 * 6, 0.5f, 6, 1, 741)) * expf(-fmaxf(e, 0) / 9.f), gc = 0.5f + noise2(az / PI2 * 5, 0.5f, 5, 1, 742); rgbf(mix_rgb(0xE040B0, 0x3080E0, clampf(gc, 0, 1)), f); for (int i = 0; i < 3; i++) c[i] += f[i] * gl * 0.50f;
        if (fine && e > 3) { float sx = az * DEG / 0.24f, sy = e / 0.24f; float s = rnd2((int)floorf(sx), (int)floorf(sy), 743); if (s > 0.9955f) { float d = hypotf(fr(sx) - 0.5f, fr(sy) - 0.5f), b = stepf(0.42f, 0.05f, d) * ((s - 0.9955f) * 190 + 0.15f) * stepf(3, 16, e); for (int i = 0; i < 3; i++) c[i] += b * (i == 2 ? 1.05f : 0.9f); } }
        if (e > 0.5f) { float px = cosf(az) / (0.16f + sinf(fmaxf(el, 0))), pz = sinf(az) / (0.16f + sinf(fmaxf(el, 0))), n = fbm2(px * 0.8f + 64, pz * 0.8f + 64, 128, 128, fine ? 6 : 4, 751), a = stepf(0.05f, 0.42f, n) * stepf(1, 8, e) * 0.7f; rgbf(mix_rgb(mix_rgb(0x3A1C5C, 0x7A3A90, expf(-e / 14.f)), 0xA8B0E0, 0.6f * expf(-sa / 11.f)), f); for (int i = 0; i < 3; i++) c[i] = lerpf(c[i], f[i], a); }
        { float md = stepf(2.3f, 2.15f, sa), cr = 0.86f + 0.35f * fbm2(dz * 24 + 20, e * 0.42f + 9, 64, 64, 4, 745); rgbf(0xE4E8FF, f); for (int i = 0; i < 3; i++) c[i] = lerpf(c[i], f[i] * cr, fine ? md : 0) + f[i] * (0.30f * expf(-sa / 5.f) + (fine ? 0 : 0.5f * stepf(7, 2, sa))); }
        if (fine) for (int k = 0; k < 2; k++) {        /* two rows of houses, their windows lit */
            float wn, t = k ? tower(az, 300, 762, 1.2f, 9.5f, e, &wn) : tower(az, 460, 761, 1.8f, 7.5f, e, &wn); if (e > t) continue; rgbf(k ? 0x130C24 : 0x2A1848, f); float hz = stepf(5, -1, e); float h[3]; rgbf(0x6A2C86, h); uint32_t wc = rnd2((int)(az * 900), 1, 766) < 0.7f ? 0xFFD48C : rnd2((int)(az * 300), 2, 767) < 0.5f ? 0x70E8FF : 0xFF60C8; for (int i = 0; i < 3; i++) c[i] = lerpf(f[i], h[i], hz * (k ? 0.45f : 0.7f)); rgbf(wc, f); for (int i = 0; i < 3; i++) c[i] += f[i] * wn * (k ? 0.95f : 0.5f); if (t - e < 0.12f && rnd2((int)(az * 60), k, 768) > 0.55f) { rgbf(k ? g_td->neon : g_td->neon2, f); for (int i = 0; i < 3; i++) c[i] += f[i] * 0.8f; }
        } else if (e < 14) { float q = rnd2((int)floorf(az / PI2 * 26 + 52), 3, 771), hgt = 3 + 11 * rnd2((int)floorf(az / PI2 * 26 + 52), 4, 771); if (e < hgt && e > 0 && q > 0.35f) { float qx = fr(az / PI2 * 26 + 52), qk = stepf(0, 0.45f, qx) * stepf(1, 0.55f, qx) * stepf(hgt, hgt * 0.4f, e); rgbf(q > 0.8f ? 0xFFC070 : q > 0.58f ? g_td->neon : g_td->neon2, f); for (int i = 0; i < 3; i++) c[i] += f[i] * 0.95f * qk; } }
    }
    return (uint32_t)u8(c[0]) << 16 | (uint32_t)u8(c[1]) << 8 | u8(c[2]);
}
static void sky_row(int y, void *ctx)
{
    uint8_t *p = (uint8_t *)ctx + y * SKW * 3; float el = lerpf(EL0, EL1, ((float)y + 0.5f) / SKH) * RAD;
    for (int x = 0; x < SKW; x++) { uint32_t c = sky_rgb(((float)x + 0.5f) / SKW * PI2, el, true); p[3 * x] = (uint8_t)(c >> 16); p[3 * x + 1] = (uint8_t)(c >> 8); p[3 * x + 2] = (uint8_t)c; }
}
#define CN 64
static void cubes(void)
{
    uint8_t *f[6]; for (int i = 0; i < 6; i++) f[i] = malloc(CN * CN * 3);
    for (int t = 0; t < 2; t++) {
        for (int i = 0; i < 6; i++) for (int y = 0; y < CN; y++) for (int x = 0; x < CN; x++) {
            float u = ((float)x + 0.5f) / CN * 2 - 1, v = ((float)y + 0.5f) / CN * 2 - 1, d[3]; switch (i) { case 0: d[0] = 1; d[1] = -v; d[2] = -u; break; case 1: d[0] = -1; d[1] = -v; d[2] = u; break; case 2: d[0] = u; d[1] = 1; d[2] = v; break; case 3: d[0] = u; d[1] = -1; d[2] = -v; break; case 4: d[0] = u; d[1] = -v; d[2] = 1; break; default: d[0] = -u; d[1] = -v; d[2] = -1; }
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), az = atan2f(d[2], d[0]), el = asinf(d[1] / l); if (az < 0) az += PI2; uint32_t c;
            if (t == 0) { c = sky_rgb(az, fmaxf(el, 0.01f), false); if (el < 0) c = mix_rgb(c, g_td->night ? 0x100C1C : 0x6A5450, stepf(0, -0.25f, el)); }
            else { float e = el * DEG, q = fabsf(fr(az / PI2 * 14) - 0.5f) * 2; c = 0x14161E; c = mix_rgb(c, 0xFFFFFF, stepf(0.30f, 0.0f, fabsf(e - 52) / 14.f) * (q < 0.55f ? 0.9f : 0.15f)); c = mix_rgb(c, g_td->neon, stepf(1, 0, fabsf(e - 8) / 5.f) * 0.9f); c = mix_rgb(c, g_td->neon2, stepf(1, 0, fabsf(e + 14) / 6.f) * 0.5f); }
            uint8_t *o = f[i] + 3 * (y * CN + x); o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c;
        }
        g_env[t] = gl_cube(CN, f);
    }
    for (int i = 0; i < 6; i++) free(f[i]);
}
/* waves */
static px_t wave_px(float u, float v) { px_t p = { .b = 1 }; p.h = 0.5f * fbm2(u * 6, v * 6, 6, 6, 5, 801) + 0.2f * noise2(u * 23, v * 19, 23, 19, 802); return p; }

/* ── all of it ── */
void look_set(void)
{
    const bool n = g_td->night; s_saz = (n ? 128.f : 68.f) * RAD; s_sel = (n ? 34.f : 19.f) * RAD; g_look = n ? (look_t){ .sunc = { 0.20f, 0.24f, 0.40f }, .sky = { 0.34f, 0.28f, 0.52f }, .gnd = { 0.24f, 0.12f, 0.28f }, .fog = { 0.235f, 0.125f, 0.345f }, .lamp = { 0.95f, 0.90f, 1.05f }, .dens = 0.0010f, .lin = 0.00075f }
        : (look_t){ .sunc = { 1.12f, 0.76f, 0.47f }, .sky = { 0.52f, 0.51f, 0.66f }, .gnd = { 0.38f, 0.29f, 0.28f }, .fog = { 0.82f, 0.62f, 0.565f }, .lamp = { 0.85f, 0.95f, 1.05f }, .dens = 0.00085f, .lin = 0.00045f };
    g_look.dens *= g_look.dens; g_look.sun[0] = cosf(s_sel) * cosf(s_saz); g_look.sun[1] = sinf(s_sel); g_look.sun[2] = cosf(s_sel) * sinf(s_saz);
}
static void drop(int a, int b) { for (int i = a; i < b; i++) if (g_tex[i]) { glDeleteTextures(1, &g_tex[i]); g_tex[i] = 0; } }
void tex_fixed(void)
{
    uint8_t *p = calloc(1024 * 512, 2); ui_font_atlas(p, 1024, 512); g_tex[T_FONT] = gl_tex(TX_LA, 1024, 512, p, false, true); free(p);
    p = malloc(FXN * FXN * 16 * 2); par_for(FXN * 4, fx_row, p); g_tex[T_FX] = gl_tex(TX_LA, FXN * 4, FXN * 4, p, false, false); free(p);
    p = malloc(1024 * 256 * 4); ui_logo(p, 1024, 256); g_tex[T_LOGO] = gl_tex(TX_RGBA, 1024, 256, p, false, true); free(p);
    surface(wave_px, 256, 256, 6, 6, -1, T_WAVE, 0, 4); surface(facerelief_px, 256, 256, 16, 16, -1, T_FACE_D, 0, 2);
    p = malloc(512 * 512 * 4); for (int i = 0; i < NSHIPS; i++) { livery_px(i, p, 512); g_an_now = 2; g_tex[T_TEAM0 + i] = gl_tex(TX_RGBA, 512, 512, p, false, true); } g_an_now = 0; free(p);
}
void tex_track(void)
{
    drop(T_FIXED, T_LIGHT); if (g_env[0]) glDeleteTextures(2, g_env); look_set();
    surface(road_px, 512, 1024, 16, 32, T_ROAD, T_ROAD_D, 4, 2); surface(kit_px, 512, 512, 13, 16, T_KIT, T_KIT_D, 4, 2); surface(face_px, 1024, 1024, FACE_M, FACE_M, T_FACE, -1, 2, 0); surface(land_px, 512, 512, 16, 16, T_LAND, T_LAND_D, 2, 0);
    uint8_t *p = malloc(1024 * 512 * 4); par_for(512, sign_row, p); g_an_now = 2; g_tex[T_SIGN] = gl_tex(TX_RGBA, 1024, 512, p, false, true); g_an_now = 0; free(p);
    p = malloc(SKW * SKH * 3); par_for(SKH, sky_row, p); g_tex[T_SKY] = gl_tex(TX_RGB, SKW, SKH, p, false, false); gl_bind(0, GL_TEXTURE_2D, g_tex[T_SKY]); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); free(p); cubes();
}
void tex_free(void) { drop(0, T_COUNT); if (g_env[0]) glDeleteTextures(2, g_env); g_env[0] = g_env[1] = 0; }
