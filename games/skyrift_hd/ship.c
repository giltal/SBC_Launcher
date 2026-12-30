/* Skyrift HD: the six ships (one plan, each team its own lines) with their paint, and the weapons. x ahead, y up, z right; metres. */
#include "sr.h"
#include <stdlib.h>

mesh_t g_m_ship[NSHIPS][3], g_m_flap[2], g_m_rocket, g_m_mine, g_m_flame, g_m_ball;

/* what makes a team's ship its own: how long its nose is, how wide; its pods; fins (height, how far they lean out); the wing at the back: 0 from fin to fin, 1 none, 2 a low one; small wings outside; a third fin; sharpness of its edges */
typedef struct { float nose, wide, pod0, podw, podh, finh, lean; uint8_t rear, tips, mid; float edge; } form_t;
static const form_t k_form[NSHIPS] = {
    { 3.30f, 0.64f, 2.10f, 0.38f, 0.26f, 0.98f, 0.12f, 0, 1, 0, 3.2f },
    { 3.55f, 0.52f, 1.70f, 0.40f, 0.24f, 0.86f, 0.42f, 1, 1, 1, 2.6f },
    { 3.05f, 0.72f, 2.35f, 0.34f, 0.30f, 1.06f, -0.16f, 0, 0, 0, 2.3f },
    { 3.40f, 0.60f, 2.00f, 0.42f, 0.23f, 0.74f, 0.26f, 2, 1, 1, 4.2f },
    { 3.60f, 0.56f, 2.45f, 0.36f, 0.22f, 1.02f, 0.30f, 0, 1, 0, 5.0f },
    { 3.20f, 0.68f, 1.90f, 0.40f, 0.28f, 0.92f, 0.05f, 2, 1, 0, 2.8f },
};
static int s_t;

/* ── where a corner lies on the picture: seen from above, from the right, from the left; at the lower edge one patch for each plain colour ── */
#define TX(x) (((x) + 2.8f) / 6.6f)
#define TOP_H 0.62f
#define SIDE_R 0.635f
#define SIDE_L 0.805f
#define SIDE_H 0.16f
static void uv_body(const float p[3], const float n[3], float t[2])
{
    t[0] = clampf(TX(p[0]), 0.004f, 0.996f);
    if (fabsf(n[2]) > 0.72f) t[1] = (n[2] > 0 ? SIDE_R : SIDE_L) + SIDE_H * clampf((p[1] + 0.35f) / 1.7f, 0.01f, 0.99f); else t[1] = clampf((p[2] + 2.15f) / 4.3f, 0.006f, 0.994f) * TOP_H;
}
static void sw(float t[2], float x) { t[0] = x; t[1] = 0.985f; }
static void uv_sec(const float p[3], const float n[3], float t[2]) { (void)p; (void)n; sw(t, 0.38f); }
static void uv_acc(const float p[3], const float n[3], float t[2]) { (void)p; (void)n; sw(t, 0.62f); }

static float half_w(float x)                           /* the hull's half width */
{
    const form_t *f = &k_form[s_t]; if (x > f->nose || x < -2.3f) return -1; float t = clampf((f->nose - x) / (f->nose + 0.3f), 0, 1); return 0.05f + (f->wide - 0.05f) * powf(t, 0.85f) * (x < -1.2f ? lerpf(1, 0.66f, (-1.2f - x) / 1.1f) : 1);
}
float ship_cover(float x, float z)
{
    s_t = 0; z = fabsf(z); float a = fminf(half_w(x) - z, 0.5f), b = fminf(fminf(2.2f - x, x + 2.4f), 0.40f - fabsf(z - NOZZLE_Z)), c = fminf(fminf(1.3f - z * 0.4f - x, x + 1.9f), 1.4f - z), d = fminf(fminf(0.2f - (z - 1.6f) * 2 - x, x + 1.7f), 2.0f - z); return fmaxf(fmaxf(a, b), fmaxf(c, d));
}

/* ── paint ── */
static float px_c[3], px_g; static void base(uint32_t c, float k, float g) { rgbf(c, px_c); for (int i = 0; i < 3; i++) px_c[i] *= k; px_g = g; }
static void over(uint32_t c, float t) { float f[3]; rgbf(c, f); t = clampf(t, 0, 1); for (int i = 0; i < 3; i++) px_c[i] = lerpf(px_c[i], f[i], t); }
static float aa(float d) { return stepf(-0.009f, 0.009f, d); }      /* 1 where d > 0 */
static float word(const char *t, float X, float Y, float h) { float L = ui_width(1, t); return stepf(0.4f, 0.6f, ui_letter(t, X / h + L * 0.5f, 0.5f - Y / h)); }
static float joint(float d) { return stepf(0.017f, 0.006f, fabsf(d)); }
static void paint(int t, float x, float y, float z, int view)      /* view 0 from above, 1 the right side, 2 the left */
{
    const team_t *m = &k_team[t]; static const char *const no[NSHIPS] = { "07", "21", "88", "14", "66", "03" }; float az = fabsf(z), n = fbm2(x * 1.7f + 20, (view ? y * 2 : z) + 20, 256, 256, 4, 900 + (uint32_t)t), hw = half_w(x), ln = 0; bool pod = view == 0 && az > hw + 0.06f && az > 0.92f, hull = view == 0 && az < hw + 0.03f;
    base(m->prim, 1.0f, 0.85f); if (t == 4) base(0x34343E, 1, 0.9f);
    if (view == 0) {
        switch (t) {                                   /* each team's own pattern */
        case 0: over(m->sec, aa(az - (x + 2.8f) * 0.10f - 0.02f) * (hull ? 1 : 0)); over(m->stripe, aa(0.07f - fabsf(az - (x + 2.8f) * 0.10f))); if (pod) over(m->sec, aa(0.10f - fabsf(az - NOZZLE_Z)) * aa(1.9f - x)); break;
        case 1: over(m->sec, aa(0.15f - az)); over(m->stripe, aa(0.035f - fabsf(az - 0.20f))); if (pod) { over(m->sec, aa(sinf((x - az) * 2.6f) * 0.2f - 0.08f) * aa(0.2f - x)); } break;
        case 2: over(m->sec, aa(x - 1.75f + az)); over(m->sec, aa(0.05f - fabsf(az - 0.30f)) * (hull ? 1 : 0)); if (pod) over(m->sec, aa(0.5f - fabsf(x - 0.6f)) * aa(0.16f - fabsf(az - NOZZLE_Z)) + aa(-1.7f - x)); over(m->stripe, aa(0.04f - fabsf(x - 1.65f + az))); break;
        case 3: over(m->sec, aa(-x - 0.2f - az * 0.9f + 0.9f)); over(m->stripe, aa(0.07f - fabsf(-x - 0.2f - az * 0.9f + 0.74f))); if (pod) over(m->prim, aa(0.14f - fabsf(az - NOZZLE_Z))); break;
        case 4: over(m->sec, aa(0.055f - fabsf(az - 0.10f - 0.12f * (3.4f - x) * 0.45f))); over(m->sec, aa(x - 2.55f)); if (pod) over(m->sec, aa(0.045f - fabsf(az - NOZZLE_Z - 0.22f)) + aa(0.12f - fabsf(x + 0.95f)) + aa(0.05f - fabsf(x + 0.65f))); break;
        default: over(m->sec, aa(0.30f - az + 0.10f * x) * aa(1.9f - x) * (hull ? 1 : 0)); over(m->stripe, aa(0.035f - fabsf(0.33f - az + 0.10f * x)) * aa(1.95f - x)); if (pod) over(m->sec, aa(fabsf(az - NOZZLE_Z) - 0.20f)); break; }
        if (!hull && !pod) { over(m->prim, 0.6f); over(0x20222A, 0.45f * aa(fabsf(sinf(x * 14)) * 0.05f - 0.028f) * aa(1.0f - fabsf(x + 0.4f))); }
        /* plates and vents */
        static const float js[] = { 2.35f, 1.65f, 0.55f, -0.55f, -1.15f, -1.75f }; for (int i = 0; i < 6; i++) ln = fmaxf(ln, joint(x - js[i] - (i & 1 ? 0.25f * az : 0))); if (hull) ln = fmaxf(ln, joint(az - hw * 0.62f)); if (pod) ln = fmaxf(ln, joint(fabsf(az - NOZZLE_Z) - 0.25f));
        if (pod && x < -1.2f && x > -1.65f) { float g = sinf(x * 70); if (fabsf(az - NOZZLE_Z) < 0.17f) { over(0x0C0C10, 0.85f * stepf(-0.2f, 0.2f, g)); px_g = 0.2f; } }
        if (hull && x < -0.7f && x > -1.6f && az > 0.22f && az < 0.44f) { float g = sinf(x * 60); over(0x0C0C10, 0.8f * stepf(-0.2f, 0.2f, g)); px_g = 0.2f; }
        if (pod) over(t == 3 ? 0x101030 : t == 4 ? 0xFF7010 : 0xFFFFFF, word(no[t], az * (z > 0 ? 1 : -1) - (z > 0 ? NOZZLE_Z : -NOZZLE_Z), x - 0.05f, 0.50f));      /* read from behind */
    } else {
        float X = view == 1 ? x : -x, tail = aa(-0.9f - x); over(m->sec, aa(0.05f - y) * (t == 4 ? 0.0f : 1)); over(m->stripe, aa(0.025f - fabsf(y - 0.06f))); over(m->sec, tail * aa(y - 0.42f) * aa(0.12f - fabsf(y - 0.78f - 0.35f * (x + 1.6f)))); if (t == 4) over(m->sec, aa(0.03f - fabsf(y + 0.03f)));
        uint32_t ink = t == 3 ? 0x101030 : t == 4 ? 0xFF8020 : 0xFFFFFF; over(ink, word(m->name, X - (view == 1 ? 0.35f : -0.35f), y - 0.19f, 0.26f)); over(ink, word(no[t], X - (view == 1 ? -1.80f : 1.80f), y - 0.68f, 0.34f));
        ln = fmaxf(joint(x - 1.55f), fmaxf(joint(x - 0.45f), fmaxf(joint(x + 0.7f), joint(x + 1.5f))));
    }
    over(0x08080C, 0.72f * ln); if (ln > 0.3f) px_g *= 0.5f;
    /* soot at the back, a little wear */
    float soot = stepf(-1.2f, -2.5f, x) * (0.55f + n); over(0x18161A, 0.55f * clampf(soot, 0, 1)); px_g *= 1 - 0.6f * clampf(soot, 0, 1); for (int i = 0; i < 3; i++) px_c[i] *= 0.96f + 0.10f * n;
}
typedef struct { uint8_t *px; int n, t; } liv_t;
static void liv_row(int Y, void *ctx)
{
    liv_t *l = ctx; float v = ((float)Y + 0.5f) / (float)l->n; const team_t *m = &k_team[l->t];
    for (int X = 0; X < l->n; X++) {
        float u = ((float)X + 0.5f) / (float)l->n, x = u * 6.6f - 2.8f; uint8_t *o = l->px + 4 * (Y * l->n + X);
        if (v < TOP_H) paint(l->t, x, 0, v / TOP_H * 4.3f - 2.15f, 0); else if (v < SIDE_L - 0.005f) paint(l->t, x, clampf((v - SIDE_R) / SIDE_H, 0, 1) * 1.7f - 0.35f, 0, 1); else if (v < 0.970f) paint(l->t, x, clampf((v - SIDE_L) / SIDE_H, 0, 1) * 1.7f - 0.35f, 0, 2);
        else base(u < 0.25f ? (l->t == 4 ? 0x34343E : m->prim) : u < 0.5f ? m->sec : u < 0.75f ? m->stripe : 0xFFFFFF, 1, u < 0.75f ? 0.8f : 1);
        for (int e = 0; e < 3; e++) o[e] = (uint8_t)(255 * clampf(px_c[e], 0, 1)); o[3] = (uint8_t)(255 * px_g);
    }
}
void livery_px(int t, uint8_t *px, int n) { liv_t l = { px, n, t }; s_t = t; for (int y = 0; y < n; y++) liv_row(y, &l); }

/* ── shape ── */
#define DARK 0x24262E
#define METAL 0x8A90A0
static void paint_pod(const float p[3], float u, float v) { (void)u; (void)v; if (p[0] > k_form[s_t].pod0 - 0.005f) g_mat(0x08080C, 0.2f, 0); else g_mat(0xFFFFFF, 0.62f, 0); }
static void flip(float (*q)[2], const float (*p)[2], int n, float s) { for (int i = 0; i < n; i++) { q[i][0] = p[i][0]; q[i][1] = p[i][1] * s; } }
static void slab2(const float (*p)[2], int n, float y0, float y1, float bv) { float q[16][2]; for (int s = -1; s <= 1; s += 2) { flip(q, p, n, (float)s); g_slab((const float (*)[2])q, n, y0, y1, bv); } }
static void hull(int lod)
{
    const form_t *f = &k_form[s_t]; float w = f->wide, e = f->edge, L = f->nose; g_skin(uv_body); g_mat(0xFFFFFF, 0.62f, 0);
    const stn_t b[] = { { L, 0.07f, 0.035f, 0.02f, 0.02f, e }, { L - 0.45f, 0.09f, 0.16f * w / 0.6f, 0.075f, 0.06f, e }, { L - 1.2f, 0.13f, 0.60f * w, 0.15f, 0.11f, e }, { 1.0f, 0.18f, 0.88f * w, 0.24f, 0.17f, e }, { 0.1f, 0.21f, w, 0.31f, 0.20f, e }, { -0.9f, 0.22f, w, 0.31f, 0.20f, e }, { -1.7f, 0.22f, 0.84f * w, 0.27f, 0.18f, e }, { -2.25f, 0.21f, 0.66f * w, 0.20f, 0.14f, e } };
    g_loft(b, 8, 4, 26, false, true);
    /* the back of the hull behind the glass, with an air intake over it */
    const stn_t sp[] = { { 0.05f, 0.44f, 0.15f, 0.13f, 0.14f, 3 }, { -0.35f, 0.50f, 0.21f, 0.15f, 0.2f, 3.4f }, { -1.1f, 0.46f, 0.18f, 0.14f, 0.2f, 3.2f }, { -1.9f, 0.34f, 0.09f, 0.10f, 0.12f, 3 }, { -2.2f, 0.28f, 0.03f, 0.04f, 0.05f, 2.5f } }; g_loft(sp, 5, 3, 16, false, false); g_skin(NULL);
    g_mat(0x06060A, 0.3f, 0); g_sq(0.02f, 0.50f, 0, 0.10f, 0.085f, 0.15f, 0.4f, 0.4f, 5, 10); g_skin(uv_acc); g_mat(0xFFFFFF, 0.6f, 0); { m4 m = m4_move(0.02f, 0.50f, 0), k = m4_scale(1, 0.62f, 1); m = m4_mul(&m, &k); g_xf(&m); g_ring(0.17f, 0.026f, 18, 6, 0); g_xf(NULL); }
    /* glass */
    g_skin(NULL); g_mat(0x12161F, 1, 0); { const stn_t c[] = { { 1.62f, 0.27f, 0.03f, 0.02f, 0.06f, 2 }, { 1.25f, 0.33f, 0.20f, 0.11f, 0.12f, 2.2f }, { 0.75f, 0.39f, 0.29f, 0.21f, 0.16f, 2.2f }, { 0.25f, 0.43f, 0.27f, 0.22f, 0.18f, 2.2f }, { -0.12f, 0.46f, 0.18f, 0.16f, 0.16f, 2.3f } }; g_loft(c, 5, 4, 18, false, true); }
    if (lod < 2) { g_skin(uv_sec); g_mat(0xFFFFFF, 0.6f, 0); for (int s = -1; s <= 1; s += 2) { const float c[5][3] = { { 1.66f, 0.29f, 0 }, { 1.25f, 0.35f, 0.205f * (float)s }, { 0.75f, 0.41f, 0.292f * (float)s }, { 0.25f, 0.45f, 0.275f * (float)s }, { -0.10f, 0.48f, 0.19f * (float)s } }; g_tube(c, 5, 0.016f, 0.026f, 6); } g_skin(NULL); }
}
static void pods(int lod)
{
    const form_t *f = &k_form[s_t]; float w = f->podw, h = f->podh, e = f->edge + 0.5f, X = f->pod0; for (int s = -1; s <= 1; s += 2) {
        m4 at = m4_move(0, 0, NOZZLE_Z * (float)s); g_xf(&at); g_skin(uv_body); g_paint(paint_pod);
        /* the picture is looked up where the corner ends up, so the shapes stand at their place already */
        const stn_t p[] = { { X, 0.10f, w * 0.78f, h * 0.80f, h * 0.62f, e }, { X - 0.35f, 0.10f, w * 0.90f, h * 0.92f, h * 0.70f, e }, { 0.9f, 0.10f, w, h, h * 0.76f, e }, { -0.4f, 0.11f, w, h, h * 0.76f, e }, { -1.5f, 0.11f, w * 0.96f, h * 0.96f, h * 0.76f, e }, { -2.15f, NOZZLE_Y, w * 0.80f, h * 0.84f, h * 0.76f, 3 }, { -2.30f, NOZZLE_Y, w * 0.68f, h * 0.76f, h * 0.76f, 2.4f } }; g_loft(p, 7, 3, 22, true, true); g_paint(NULL);
        /* the intake's lip and a cone in it */
        g_skin(uv_acc); g_mat(0xFFFFFF, 0.7f, 0); { m4 k = m4_move(X, 0.10f + h * 0.09f, NOZZLE_Z * (float)s), q = m4_scale(1, h * 0.72f / (w * 0.78f), 1); k = m4_mul(&k, &q); g_xf(&k); g_ring(w * 0.78f, 0.030f, 22, 6, 0); g_xf(&at); }
        g_skin(NULL); g_mat(METAL, 0.8f, 0); if (lod < 2) g_sq(X - 0.02f, 0.10f, 0, 0.22f, w * 0.30f, w * 0.30f, 1, 1, 6, 10);
        /* nozzle: a ring, dark inside, light deep down */
        const float r = 0.235f, o[][2] = { { -2.26f, r }, { -2.40f, r * 1.12f }, { -2.56f, r * 1.02f }, { -2.60f, r * 0.94f } }, in[][2] = { { -2.60f, r * 0.93f }, { -2.44f, r * 0.80f }, { -2.36f, r * 0.62f } }; g_mat(0x3A3C46, 0.85f, 0); m4 q = m4_move(0, NOZZLE_Y, NOZZLE_Z * (float)s); g_xf(&q); g_lathe(o, 4, 20, 0, true); g_mat(0x5A3020, 0.3f, 0.10f); { float pt[3 * 21 * 3]; int nu = 2, nv = 20; for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) { float a = PI2 * (float)j / (float)nv, *c = pt + 3 * (i * (nv + 1) + j); c[0] = in[i][0]; c[1] = in[i][1] * sinf(a); c[2] = in[i][1] * cosf(a); } const float out[3] = { 4, 0, 0 }; g_grid(nu, nv, pt, out); }
        g_mat(0xBFE8FF, 0, 1); { const float d[][2] = { { -2.375f, r * 0.64f }, { -2.40f, r * 0.45f }, { -2.41f, 0.001f } }; g_lathe(d, 3, 16, 0, true); }
        g_xf(&at); if (lod < 2) { g_mat(0xE8F6FF, 0, 1); g_sq(X - 0.10f, 0.10f + h * 0.30f, w * 0.80f * (float)s, 0.16f, 0.020f, 0.03f, 0.3f, 0.3f, 4, 8); g_mat(0xFF3020, 0, 1); g_sq(-2.10f, 0.10f + h * 0.62f, 0, 0.05f, 0.022f, w * 0.52f, 0.3f, 0.3f, 4, 8); }
        /* what it floats on */
        g_mat(0x70D8FF, 0, 0.85f); g_sq(0.55f, 0.10f - h * 0.76f, 0, 0.85f, 0.022f, w * 0.5f, 0.25f, 0.25f, 4, 10); g_sq(-1.25f, 0.10f - h * 0.76f, 0, 0.55f, 0.022f, w * 0.5f, 0.25f, 0.25f, 4, 10);
        g_xf(NULL);
    }
}
static void wings(int lod)
{
    const form_t *f = &k_form[s_t]; float in = f->wide * 0.7f; g_skin(uv_body); g_mat(0xFFFFFF, 0.55f, 0);
    { const float p[][2] = { { 1.25f, in }, { 0.55f, 1.12f }, { -1.75f, 1.12f }, { -2.0f, in * 0.8f } }; slab2(p, 4, 0.06f, 0.19f, 0.03f); } { const float p[][2] = { { f->nose - 0.95f, 0.10f }, { f->pod0 - 0.45f, 1.10f }, { f->pod0 - 0.80f, 1.10f }, { f->nose - 1.55f, 0.12f } }; slab2(p, 4, 0.03f, 0.085f, 0.015f); }
    if (f->tips) { const float p[][2] = { { 0.35f, 1.60f }, { -0.75f, 2.08f }, { -1.55f, 2.08f }, { -1.45f, 1.60f } }; slab2(p, 4, 0.08f, 0.14f, 0.02f); g_skin(uv_acc); for (int s = -1; s <= 1; s += 2) { const float q[][2] = { { -0.60f, 0.02f }, { -0.95f, 0.34f }, { -1.60f, 0.36f }, { -1.52f, 0.02f } }; float z = 2.07f * (float)s; g_plate(q, 4, z - 0.018f, z + 0.018f, 0.008f); } }
    /* fins */
    for (int s = -1; s <= 1; s += 2) {
        m4 a = m4_move(0, 0.28f, (NOZZLE_Z + 0.02f) * (float)s), r = m4_rot(0, f->lean * (float)s); a = m4_mul(&a, &r); g_xf(&a); g_skin(NULL); g_skin(uv_body); g_mat(0xFFFFFF, 0.6f, 0); const float q[][2] = { { -0.75f, 0 }, { -1.55f, f->finh * 0.70f }, { -2.32f, f->finh * 0.76f }, { -2.12f, 0 } }; g_plate(q, 4, -0.032f, 0.032f, 0.014f); g_xf(NULL);
        float zt = (NOZZLE_Z + 0.02f) * (float)s + sinf(f->lean) * f->finh * 0.74f * (float)s, yt = 0.28f + cosf(f->lean) * f->finh * 0.74f; g_skin(NULL); g_mat(0xFF4030, 0, 1); if (lod < 2) g_sq(-2.28f, yt - 0.04f, zt, 0.035f, 0.05f, 0.04f, 0.4f, 0.4f, 4, 6);
        if (f->rear == 0 && s > 0) { g_skin(uv_sec); g_mat(0xFFFFFF, 0.6f, 0); const float p[][2] = { { -1.62f, -zt }, { -1.52f, -zt * 0.5f }, { -1.52f, zt * 0.5f }, { -1.62f, zt }, { -2.22f, zt }, { -2.10f, zt * 0.5f }, { -2.10f, -zt * 0.5f }, { -2.22f, -zt } }; g_slab(p, 8, yt - 0.055f, yt + 0.01f, 0.02f); if (lod < 2) { g_skin(uv_acc); g_sq(-2.13f, yt + 0.02f, 0, 0.03f, 0.05f, zt * 0.98f, 0.3f, 0.3f, 4, 8); } }
        if (f->rear == 2 && s > 0) { g_skin(uv_sec); g_mat(0xFFFFFF, 0.6f, 0); const float p[][2] = { { -1.75f, -1.0f }, { -1.55f, 0 }, { -1.75f, 1.0f }, { -2.35f, 1.12f }, { -2.2f, 0 }, { -2.35f, -1.12f } }; g_slab(p, 6, 0.44f, 0.50f, 0.018f); g_skin(uv_acc); for (int k = -1; k <= 1; k += 2) { const float q[][2] = { { -1.7f, 0.2f }, { -1.75f, 0.46f }, { -2.3f, 0.46f }, { -2.1f, 0.2f } }; g_plate(q, 4, 0.32f * (float)k - 0.015f, 0.32f * (float)k + 0.015f, 0.006f); } }
    }
    if (f->mid) { g_skin(uv_body); g_mat(0xFFFFFF, 0.6f, 0); const float q[][2] = { { -0.75f, 0.52f }, { -1.75f, 1.02f }, { -2.30f, 1.06f }, { -2.05f, 0.30f } }; g_plate(q, 4, -0.026f, 0.026f, 0.012f); }
    g_skin(NULL);
    if (lod == 0) {                                    /* small things */
        g_mat(DARK, 0.5f, 0); for (int s = -1; s <= 1; s += 2) { float z = (float)s; const float a[][3] = { { 0.15f, 0.30f, z * f->wide * 0.9f }, { -0.15f, 0.34f, z * 0.95f }, { -0.35f, 0.30f, z * 1.02f } }; g_tube(a, 3, 0.035f, 0.035f, 7); const float b[][3] = { { -1.35f, 0.30f, z * f->wide * 0.86f }, { -1.55f, 0.32f, z * 0.93f }, { -1.75f, 0.24f, z * 1.02f } }; g_tube(b, 3, 0.045f, 0.045f, 7); g_sq(-0.75f, 0.19f, z * 0.88f, 0.30f, 0.045f, 0.11f, 0.3f, 0.3f, 4, 8); }
        g_mat(METAL, 0.8f, 0); const float an[][3] = { { -1.35f, 0.58f, 0.07f }, { -1.62f, 0.98f, 0.07f } }; g_tube(an, 2, 0.011f, 0.005f, 5); g_mat(0xFFFFFF, 0, 1); g_sq(f->nose - 0.62f, 0.155f, 0, 0.07f, 0.012f, 0.045f, 0.4f, 0.4f, 4, 6);
        g_mat(0x16181E, 0.4f, 0); g_sq(-2.27f, 0.22f, 0, 0.03f, 0.13f, f->wide * 0.48f, 0.3f, 0.3f, 4, 10); g_mat(0xFF5828, 0, 0.9f); for (int k = -1; k <= 1; k++) g_sq(-2.30f, 0.22f, 0.17f * (float)k, 0.015f, 0.07f, 0.055f, 0.3f, 0.3f, 4, 8);
    }
}
static void flame_paint(const float p[3], float u, float v) { (void)p; (void)v; g_mat(shade_rgb(0xFFFFFF, powf(1 - u, 1.3f)), 0, 1); }
void models_make(void)
{
    int tri[3] = { 0 }; for (int t = 0; t < NSHIPS; t++) for (int l = 0; l < 3; l++) { s_t = t; g_lod = l == 0 ? 1 : l == 1 ? 0.55f : 0.30f; g_min = l == 0 ? 0 : l == 1 ? 0.10f : 0.42f; g_begin(); hull(l); pods(l); wings(l); g_m_ship[t][l] = g_end(); tri[l] = g_count(); }
    g_lod = 1; g_min = 0; papp_log("skyrift_hd: ships: %d, %d, %d triangles\n", tri[0], tri[1], tri[2]);
    for (int s = 0; s < 2; s++) { g_begin(); g_skin(uv_acc); g_mat(0xFFFFFF, 0.6f, 0); const float p[][2] = { { 0, -0.24f }, { 0, 0.24f }, { -0.62f, 0.20f }, { -0.62f, -0.20f } }; g_slab(p, 4, 0, 0.035f, 0.01f); g_skin(NULL); g_mat(DARK, 0.5f, 0); g_sq(-0.3f, -0.02f, 0, 0.28f, 0.02f, 0.18f, 0.3f, 0.3f, 4, 8); g_m_flap[s] = g_end(); }
    g_begin(); g_mat(0xE8ECF4, 0.6f, 0); { const float b[][2] = { { -0.75f, 0.10f }, { -0.70f, 0.13f }, { 0.35f, 0.13f }, { 0.62f, 0.085f }, { 0.80f, 0.001f } }; g_lathe(b, 5, 14, 0, true); } g_mat(0xFF5010, 0.4f, 0.3f); { const float b[][2] = { { 0.10f, 0.134f }, { 0.13f, 0.138f }, { 0.24f, 0.138f }, { 0.27f, 0.134f } }; g_lathe(b, 4, 14, 0, true); }
    g_mat(0x30323C, 0.5f, 0); for (int k = 0; k < 4; k++) { m4 r = m4_rot(0, PI2 * (float)k / 4 + PI_F / 4); g_xf(&r); const float q[][2] = { { -0.35f, 0.10f }, { -0.60f, 0.34f }, { -0.78f, 0.34f }, { -0.72f, 0.10f } }; g_plate(q, 4, -0.012f, 0.012f, 0.004f); } g_xf(NULL); g_mat(0xFFE0A0, 0, 1); g_sq(-0.76f, 0, 0, 0.03f, 0.09f, 0.09f, 1, 1, 6, 10); g_m_rocket = g_end();
    g_begin(); g_mat(0x3A3E4A, 0.7f, 0); g_sq(0, 0, 0, 0.36f, 0.20f, 0.36f, 1, 1, 8, 14); g_mat(0xFF3020, 0, 1); { m4 r = m4_move(0, 0, 0); g_xf(&r); g_ring(0.365f, 0.035f, 20, 6, 1); g_xf(NULL); } g_mat(0x9AA0B0, 0.7f, 0); for (int k = 0; k < 6; k++) { float a = PI2 * (float)k / 6, c = cosf(a), s = sinf(a); const float q[][3] = { { 0.28f * c, 0.08f, 0.28f * s }, { 0.52f * c, 0.16f, 0.52f * s } }; g_tube(q, 2, 0.035f, 0.012f, 6); } g_mat(0xFF6040, 0, 1); g_sq(0, 0.20f, 0, 0.09f, 0.06f, 0.09f, 1, 1, 6, 10); g_m_mine = g_end();
    /* two flames, 1 m long: bright at the nozzle, gone at their end */
    g_begin(); g_paint(flame_paint); for (int s = -1; s <= 1; s += 2) { const int nu = 7, nv = 12; float p[8 * 13 * 3]; for (int i = 0; i <= nu; i++) for (int j = 0; j <= nv; j++) { float t = (float)i / (float)nu, a = PI2 * (float)j / (float)nv, r = 0.17f * (1 + 0.40f * sinf(t * PI_F * 0.9f)) * powf(1 - t, 0.75f), *q = p + 3 * (i * (nv + 1) + j); q[0] = -t; q[1] = r * sinf(a); q[2] = r * cosf(a) + NOZZLE_Z * (float)s; } g_grid(nu, nv, p, NULL); } g_paint(NULL); g_m_flame = g_end();
    g_begin(); g_mat(0xFFFFFF, 0, 1); g_sq(0, 0, 0, 1, 1, 1, 1, 1, 14, 22); g_m_ball = g_end();
}
void models_free(void) { for (int t = 0; t < NSHIPS; t++) for (int l = 0; l < 3; l++) gl_mesh_free(&g_m_ship[t][l]); gl_mesh_free(&g_m_flap[0]); gl_mesh_free(&g_m_flap[1]); gl_mesh_free(&g_m_rocket); gl_mesh_free(&g_m_mine); gl_mesh_free(&g_m_flame); gl_mesh_free(&g_m_ball); }
