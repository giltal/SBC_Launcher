/* Gorgewing HD: everything that flies in the canyon or shoots from its rocks. Nose along +x, y up, z right, metres. */
#include "hd.h"
#include <stdio.h>

mesh_t g_m_jet[2], g_m_ejet[2], g_m_flame, g_m_turret, g_m_barrel, g_m_sam[2], g_m_drone[2], g_m_heli[2], g_m_rotor, g_m_trotor, g_m_mine[2], g_m_blimp[2], g_m_fuel[2], g_m_missile[2], g_m_bit;
const float k_shh[NSHADOW] = { 5.2f, 5.2f, 6.6f, 5.8f };
const float k_rack[MSL_MAX][3] = { { -1.75f, -0.34f, -1.45f }, { -1.75f, -0.34f, 1.45f }, { -2.05f, -0.33f, -2.05f }, { -2.05f, -0.33f, 2.05f }, { -2.35f, -0.32f, -2.65f }, { -2.35f, -0.32f, 2.65f }, { -1.35f, -0.36f, -0.98f }, { -1.35f, -0.36f, 0.98f }, { -0.9f, -0.60f, 0 } };

#define STEEL  0x788088
#define DARK   0x1A1D22
#define RUBBER 0x141518
static m4 at(float x, float y, float z) { return m4_move(x, y, z); }
static m4 turned(m4 m, int ax, float deg) { m4 r = m4_rot(ax, deg * RAD); return m4_mul(&m, &r); }
#define SIDES(s) for (int s = -1; s <= 1; s += 2)
static void put(m4 m) { g_xf(&m); }
static void home(void) { g_xf(NULL); g_paint(NULL); }
static void box(float x, float y, float z, float rx, float ry, float rz) { g_sq(x, y, z, rx, ry, rz, 0.18f, 0.18f, 8, 12); }
static void bar(float x0, float y0, float z0, float x1, float y1, float z1, float r) { const float p[2][3] = { { x0, y0, z0 }, { x1, y1, z1 } }; g_tube(p, 2, r, r, 8); }
/* a wing from section a to section b, each { front, back, y, z }; thick: share of its depth */
static void wing(const float a[4], const float b[4], float thick)
{
    enum { S = 5, P = 14 }; float p[S + 1][P + 1][3];
    for (int i = 0; i <= S; i++) {
        float t = i >= S ? 1 : (float)i / (float)(S - 1), q[4]; for (int k = 0; k < 4; k++) q[k] = lerpf(a[k], b[k], t); float d = q[0] - q[1], th = i == S ? 0 : thick * d * (1 - 0.25f * t);
        for (int j = 0; j <= P; j++) { float an = PI2 * (float)j / P, c = 0.5f - 0.5f * cosf(an), s = sinf(an), pr = powf(fmaxf(c, 0), 0.8f); p[i][j][0] = q[1] + d * c; p[i][j][1] = q[2] + (s > 0 ? 1.f : -0.7f) * th * sqrtf(fmaxf(0, 1 - (2 * pr - 1) * (2 * pr - 1))) * (j == 0 || j == P || j == P / 2 ? 0 : 1); p[i][j][2] = q[3]; }
    }
    g_grid(S, P, p[0][0], NULL);
}

/* ── the jets ── */
typedef struct { uint32_t body, dark, belly, accent, glass, nose; } coat_t; static const coat_t *C;
static void skin(const float p[3], float u, float v)
{
    (void)u; float n = noise2(p[0] * 0.55f + 20, p[2] * 0.8f + p[1] * 0.5f + 20, 64, 64, 701) + 0.35f * noise2(p[0] * 1.6f + 20, p[2] * 1.9f + 20, 64, 64, 702); uint32_t c = mix_rgb(C->body, C->dark, stepf(-0.25f, 0.30f, n));
    if (p[1] < -0.02f && v > 0.5f) c = C->belly; g_mat(c, 0.26f, 0);
}
/* wings: one colour above, one below, darker flaps at the back */
static void sheet(const float p[3], float u, float v) { (void)p; (void)u; float c = 0.5f - 0.5f * cosf(PI2 * v); g_mat(v > 0.5f ? C->belly : c < 0.17f ? C->dark : C->body, 0.26f, 0); }
static void fuselage(const float p[3], float u, float v) { skin(p, u, v); if (p[0] > 3.62f) g_mat(C->nose, 0.45f, 0); else if (p[0] > 3.42f) g_mat(C->accent, 0.4f, 0); if (p[1] < 0) { if (p[0] < 3.42f) g_mat(C->belly, 0.36f, 0); } }
static void nozzle(m4 m, float r)
{
    put(m); g_mat(0x5A5650, 0.75f, 0); const float o[][2] = { { r * 1.9f, r * 1.02f }, { r * 1.1f, r * 1.10f }, { r * 0.4f, r * 1.02f }, { 0, r * 0.90f } }; g_lathe(o, 4, 20, 0, true); g_mat(0x3A3632, 0.7f, 0); const float lip[][2] = { { 0, r * 0.90f }, { -0.02f, r * 0.84f }, { 0, r * 0.78f } }; g_lathe(lip, 3, 20, 0, true);
    g_mat(0x2A1A14, 0.1f, 0.05f); const float in[][2] = { { 0, r * 0.78f }, { r * 0.9f, r * 0.58f } }; g_lathe(in, 2, 20, 0, false); g_mat(0xFFB060, 0, 1); const float fire[][2] = { { r * 0.9f, r * 0.58f }, { r * 0.7f, 0.001f } }; g_lathe(fire, 2, 20, 0, true); home();
}
static void jet(void)
{
    const stn_t f[] = { { 4.75f, 0.02f, 0.015f, 0.015f, 0.015f, 2 }, { 4.35f, 0.03f, 0.13f, 0.12f, 0.12f, 2 }, { 3.4f, 0.06f, 0.31f, 0.29f, 0.28f, 2 }, { 2.3f, 0.08f, 0.45f, 0.42f, 0.38f, 2.2f }, { 1.0f, 0.10f, 0.56f, 0.52f, 0.46f, 2.4f }, { -0.6f, 0.10f, 0.64f, 0.55f, 0.50f, 2.6f }, { -2.2f, 0.10f, 0.62f, 0.50f, 0.48f, 2.6f }, { -3.5f, 0.10f, 0.50f, 0.45f, 0.43f, 2.2f }, { -4.05f, 0.10f, 0.45f, 0.43f, 0.42f, 2 } };
    g_paint(fuselage); g_loft(f, 9, 5, 24, false, false); const stn_t sp[] = { { 0.5f, 0.52f, 0.24f, 0.20f, 0.2f, 2 }, { -0.8f, 0.55f, 0.22f, 0.20f, 0.2f, 2 }, { -2.2f, 0.52f, 0.16f, 0.16f, 0.2f, 2 }, { -3.4f, 0.46f, 0.08f, 0.08f, 0.1f, 2 } }; g_loft(sp, 4, 4, 12, false, false); g_paint(NULL);
    g_mat(C->glass, 1, 0.03f); const stn_t cp[] = { { 2.95f, 0.38f, 0.02f, 0.02f, 0.02f, 2 }, { 2.45f, 0.42f, 0.25f, 0.21f, 0.1f, 2 }, { 1.6f, 0.48f, 0.35f, 0.40f, 0.1f, 2 }, { 0.8f, 0.52f, 0.34f, 0.37f, 0.1f, 2 }, { 0.1f, 0.54f, 0.24f, 0.22f, 0.1f, 2 } }; g_loft(cp, 5, 5, 20, false, false);
    g_mat(C->dark, 0.5f, 0); static const float hoop[2][4] = { { 2.05f, 0.45f, 0.325f, 0.335f }, { 0.72f, 0.52f, 0.335f, 0.365f } }; for (int h = 0; h < 2; h++) { float a[11][3]; for (int i = 0; i < 11; i++) { float an = PI_F * (float)i / 10.f; a[i][0] = hoop[h][0]; a[i][1] = hoop[h][1] + hoop[h][3] * sinf(an); a[i][2] = hoop[h][2] * cosf(an); } g_tube(a, 11, 0.022f, 0.022f, 6); }
    SIDES(s) {
        float z = (float)s; m4 m = at(0, 0, z * 0.70f); put(m); g_paint(skin); const stn_t in[] = { { 1.65f, 0.02f, 0.20f, 0.27f, 0.30f, 4 }, { 1.2f, 0.02f, 0.23f, 0.29f, 0.32f, 4 }, { -0.6f, 0.05f, 0.24f, 0.28f, 0.34f, 3.4f }, { -2.4f, 0.09f, 0.14f, 0.22f, 0.28f, 3 }, { -3.3f, 0.10f, 0.02f, 0.10f, 0.12f, 2 } }; g_loft(in, 5, 4, 16, false, false); g_paint(NULL); g_mat(0x08090B, 0.1f, 0); g_sq(1.60f, 0.01f, 0, 0.03f, 0.25f, 0.17f, 0.3f, 0.3f, 6, 12); g_mat(C->accent, 0.4f, 0); home();
        g_paint(sheet); const float lx[4] = { 2.7f, -0.2f, 0.10f, z * 0.36f }, lt[4] = { 0.9f, -0.2f, 0.08f, z * 1.22f }; wing(lx, lt, 0.022f); const float r[4] = { 1.35f, -3.05f, 0.06f, z * 0.60f }, t[4] = { -2.35f, -3.35f, -0.02f, z * 3.45f }; wing(r, t, 0.034f);
        const float sr[4] = { -3.05f, -4.45f, 0.12f, z * 0.42f }, st[4] = { -4.15f, -4.80f, 0.10f, z * 1.95f }; wing(sr, st, 0.040f); g_paint(NULL);
        g_mat(C->accent, 0.45f, 0); for (int k = 0; k < 2; k++) { float a0 = k ? 0.94f : 0.80f, a1 = k ? 0.99f : 0.86f; float p[4], q[4]; for (int e = 0; e < 4; e++) { p[e] = lerpf(r[e], t[e], a0); q[e] = lerpf(r[e], t[e], a1); } p[0] += 0.015f; q[0] += 0.015f; p[1] -= 0.01f; q[1] -= 0.01f; wing(p, q, 0.052f); }
        g_mat(C->belly, 0.4f, 0); bar(-1.75f, -0.01f, z * 3.49f, -3.75f, -0.01f, z * 3.49f, 0.065f); g_mat(C->nose, 0.5f, 0); g_sq(-1.72f, -0.01f, z * 3.49f, 0.22f, 0.065f, 0.065f, 1, 1, 6, 8); g_mat(s < 0 ? 0xFF2818 : 0x20FF50, 0, 1); g_sq(-2.35f, 0.07f, z * 3.49f, 0.09f, 0.045f, 0.045f, 1, 1, 5, 6);
        g_mat(C->dark, 0.3f, 0); for (int k = 0; k < 4; k++) { const float *q = k_rack[k < 3 ? 2 * k : 6]; float X = q[0], Z = z * fabsf(q[2]); const float o[4][2] = { { X + 0.35f, -0.02f }, { X + 0.22f, -0.24f }, { X - 0.35f, -0.24f }, { X - 0.45f, -0.02f } }; g_plate(o, 4, Z - 0.03f, Z + 0.03f, 0.01f); }
        g_paint(sheet); m4 v = turned(at(0, -0.25f, z * 0.42f), 0, 90 + z * -22.f); put(v); const float vr[4] = { -2.4f, -3.6f, 0, 0 }, vt[4] = { -3.05f, -3.6f, 0, 0.62f }; wing(vr, vt, 0.03f); home();
        g_mat(0x30343A, 0.3f, 0); g_sq(0.9f, 0.32f, z * 0.52f, 0.22f, 0.04f, 0.06f, 0.5f, 0.5f, 5, 8);       /* a gun's mouth */
    }
    { m4 v = turned(at(0, 0, 0), 0, -90); put(v); g_mat(C->body, 0.26f, 0); const float r[4] = { -1.55f, -4.10f, 0, 0.45f }, t[4] = { -3.65f, -4.55f, 0, 2.45f }; wing(r, t, 0.036f); g_paint(NULL); g_mat(C->accent, 0.45f, 0); float p[4], q[4]; for (int e = 0; e < 4; e++) { p[e] = lerpf(r[e], t[e], 0.70f); q[e] = lerpf(r[e], t[e], 0.86f); } p[0] += 0.015f; q[0] += 0.015f; p[1] -= 0.012f; q[1] -= 0.012f; wing(p, q, 0.058f); g_mat(C->belly, 0.4f, 0); bar(-3.6f, 0, 2.46f, -4.6f, 0, 2.46f, 0.05f); g_mat(0xFFF0D0, 0, 1); g_sq(-4.62f, 0, 2.46f, 0.05f, 0.05f, 0.05f, 1, 1, 5, 6); home(); }
    g_mat(STEEL, 0.6f, 0); bar(4.7f, 0.02f, 0, 5.35f, 0.02f, 0, 0.018f); nozzle(at(EXHAUST_X, EXHAUST_Y, 0), 0.40f);
}

/* ── what shoots back ── */
static void olive(const float p[3], float u, float v) { (void)u; (void)v; float n = noise2(p[0] * 0.8f + 20, p[1] * 0.9f + p[2] * 0.7f + 20, 64, 64, 711); g_mat(n > 0.12f ? 0x3C4428 : n < -0.25f ? 0x7A6E4A : 0x5A6440, 0.22f, 0); }
static void turret(void)
{
    g_mat(0x8A7E70, 0.05f, 0); const float ped[][2] = { { -10, 1.5f }, { -0.6f, 1.9f }, { -0.15f, 2.05f }, { 0.25f, 2.05f }, { 0.45f, 1.9f } }; g_lathe(ped, 5, 10, 1, false); const float lid[][2] = { { 0.45f, 1.9f }, { 0.46f, 0.001f } }; g_lathe(lid, 2, 10, 1, false);
    g_paint(olive); const float d[][2] = { { 0.4f, 1.55f }, { 0.75f, 1.55f }, { 1.05f, 1.25f }, { 1.2f, 0.8f } }; g_lathe(d, 4, 16, 1, true); g_paint(NULL); g_mat(0xD8A020, 0.2f, 0); g_xf(NULL); { m4 m = at(0, 0.58f, 0); put(m); g_ring(1.58f, 0.05f, 24, 6, 1); home(); }
}
static void barrel(void)
{
    g_paint(olive); g_sq(-0.1f, 0, 0, 0.95f, 0.62f, 0.85f, 0.45f, 0.5f, 12, 18); g_sq(-0.75f, 0.1f, 0, 0.5f, 0.42f, 0.55f, 0.3f, 0.3f, 8, 12); g_paint(NULL); g_mat(0xFF3018, 0, 1); g_sq(0.72f, 0.34f, 0, 0.12f, 0.10f, 0.14f, 1, 1, 6, 8);
    SIDES(s) { float z = 0.30f * (float)s; g_mat(0x3A3D42, 0.6f, 0); bar(0.6f, 0, z, 3.2f, 0, z, 0.10f); g_mat(DARK, 0.5f, 0); bar(0.6f, 0, z, 1.5f, 0, z, 0.17f); bar(2.9f, 0, z, 3.35f, 0, z, 0.15f); }
}
static void sam(void)
{
    g_paint(olive); box(0, 0.95f, 0, 2.5f, 0.28f, 1.05f); box(1.85f, 1.55f, 0, 0.72f, 0.58f, 1.02f); box(-0.7f, 1.35f, 0, 1.4f, 0.22f, 0.8f); g_paint(NULL); g_mat(0x182028, 0.95f, 0); g_sq(2.30f, 1.72f, 0, 0.30f, 0.26f, 0.90f, 0.3f, 0.3f, 6, 12); g_mat(0xFFF0C0, 0, 0.8f); SIDES(s) g_sq(2.52f, 1.12f, 0.7f * (float)s, 0.06f, 0.12f, 0.14f, 0.6f, 0.6f, 5, 8);
    SIDES(s) for (int k = 0; k < 4; k++) { m4 m = turned(at(-1.85f + 1.25f * (float)k, 0.55f, 1.02f * (float)s), 0, 90); put(m); g_mat(RUBBER, 0.15f, 0); const float w[][2] = { { -0.19f, 0.34f }, { -0.17f, 0.52f }, { -0.09f, 0.56f }, { 0.09f, 0.56f }, { 0.17f, 0.52f }, { 0.19f, 0.34f } }; g_lathe(w, 6, 14, 1, true); g_mat(0x5A6440, 0.3f, 0); g_sq(0, 0, 0, 0.32f, 0.17f, 0.32f, 0.5f, 1, 6, 10); home(); }
    g_mat(DARK, 0.4f, 0); g_sq(-0.8f, 1.7f, 0, 0.5f, 0.35f, 0.5f, 0.5f, 1, 8, 12);
    SIDES(s) { m4 m = turned(at(-0.5f, 2.25f, 0.56f * (float)s), 2, 35); put(m); g_paint(olive); box(0, 0, 0, 1.9f, 0.36f, 0.36f); g_paint(NULL); g_mat(DARK, 0.3f, 0); g_ring(0.30f, 0.05f, 16, 6, 0); m4 e = at(1.88f, 0, 0); e = m4_mul(&m, &e); put(e); g_ring(0.27f, 0.06f, 16, 6, 0); g_mat(0xE8E8E8, 0.5f, 0); const float n[][2] = { { 0, 0.2f }, { 0.25f, 0.19f }, { 0.5f, 0.11f }, { 0.65f, 0.001f } }; g_mat(0xE03018, 0.5f, 0.15f); g_lathe(n, 4, 12, 0, true); home(); }
}
static void drone(void)
{
    g_mat(0x34363C, 0.55f, 0); g_sq(0, 0, 0, 0.78f, 0.27f, 0.62f, 0.7f, 0.6f, 12, 18); g_mat(0xC83020, 0.5f, 0); g_sq(-0.1f, 0.18f, 0, 0.45f, 0.14f, 0.34f, 0.7f, 0.7f, 8, 14); g_mat(0xFF2410, 0, 1); g_sq(0.70f, -0.02f, 0, 0.12f, 0.12f, 0.20f, 1, 1, 7, 10); g_mat(STEEL, 0.6f, 0); bar(-0.3f, 0.2f, 0, -0.5f, 0.75f, 0, 0.02f); g_mat(DARK, 0.4f, 0); bar(0.25f, -0.3f, 0, 0.95f, -0.34f, 0, 0.07f);
    for (int k = 0; k < 4; k++) { float a = PI_F / 4 + PI_F / 2 * (float)k, c = cosf(a), s = sinf(a); g_mat(0x50545C, 0.5f, 0); bar(c * 0.4f, 0, s * 0.4f, c * 1.6f, 0.06f, s * 1.6f, 0.07f); m4 m = at(c * 1.65f, 0.12f, s * 1.65f); put(m); g_mat(0xC83020, 0.45f, 0); g_ring(0.56f, 0.055f, 22, 6, 1); g_mat(DARK, 0.4f, 0); g_sq(0, 0, 0, 0.12f, 0.14f, 0.12f, 0.6f, 1, 6, 10); g_mat(0x70747C, 0.3f, 0); const float d[][2] = { { 0.05f, 0.52f }, { 0.07f, 0.001f } }; g_lathe(d, 2, 16, 1, true); const float e[][2] = { { 0.04f, 0.001f }, { 0.02f, 0.52f } }; g_lathe(e, 2, 16, 1, true); home(); }
}
static void heli(void)
{
    g_paint(olive); const stn_t f[] = { { 3.0f, -0.12f, 0.04f, 0.04f, 0.04f, 2 }, { 2.6f, -0.08f, 0.42f, 0.36f, 0.38f, 2.4f }, { 1.7f, 0.05f, 0.80f, 0.76f, 0.72f, 2.8f }, { 0.4f, 0.18f, 0.98f, 1.0f, 0.95f, 3 }, { -1.0f, 0.28f, 0.88f, 0.92f, 0.82f, 2.8f }, { -2.1f, 0.42f, 0.42f, 0.46f, 0.46f, 2.4f }, { -3.6f, 0.56f, 0.24f, 0.26f, 0.24f, 2 }, { -5.9f, 0.72f, 0.13f, 0.15f, 0.13f, 2 } }; g_loft(f, 8, 4, 20, false, true);
    SIDES(s) { float z = (float)s; m4 m = at(0, 0, z * 0.62f); put(m); const stn_t en[] = { { 0.95f, 1.18f, 0.20f, 0.22f, 0.2f, 2.4f }, { 0.5f, 1.2f, 0.30f, 0.30f, 0.3f, 2.4f }, { -0.7f, 1.12f, 0.28f, 0.28f, 0.3f, 2.4f }, { -1.35f, 1.0f, 0.16f, 0.16f, 0.2f, 2 } }; g_loft(en, 4, 3, 12, true, true); home(); g_paint(olive); const float r[4] = { 0.35f, -0.75f, -0.10f, z * 0.8f }, t[4] = { 0.1f, -0.65f, -0.28f, z * 2.35f }; wing(r, t, 0.07f); const float hr[4] = { -4.7f, -5.5f, 0.68f, z * 0.1f }, ht[4] = { -5.0f, -5.55f, 0.68f, z * 1.25f }; wing(hr, ht, 0.06f); }
    g_paint(NULL); g_paint(olive); { const float fin[4][2] = { { -5.1f, 0.7f }, { -5.9f, 2.15f }, { -6.45f, 2.15f }, { -6.1f, 0.6f } }; g_plate(fin, 4, -0.07f, 0.07f, 0.03f); } g_paint(NULL);
    SIDES(s) { float z = (float)s; for (int k = 0; k < 2; k++) { m4 m = at(-0.25f, -0.50f, z * (1.55f + 0.62f * (float)k)); put(m); g_mat(0x3A3E38, 0.3f, 0); const float p[][2] = { { 0.85f, 0.001f }, { 0.85f, 0.21f }, { 0.7f, 0.24f }, { -0.7f, 0.24f }, { -0.85f, 0.17f }, { -0.86f, 0.001f } }; g_lathe(p, 6, 14, 0, false); g_mat(0xB03020, 0.3f, 0.1f); for (int e = 0; e < 5; e++) { float a = PI2 * (float)e / 5.f; g_sq(0.86f, 0.13f * sinf(a), 0.13f * cosf(a), 0.05f, 0.045f, 0.045f, 1, 1, 4, 6); } home(); }
        g_mat(0x24262A, 0.4f, 0); const float sk[5][3] = { { 1.85f, -1.12f, z * 0.98f }, { 1.6f, -1.30f, z * 0.98f }, { 0, -1.33f, z * 0.98f }, { -1.2f, -1.33f, z * 0.98f }, { -1.7f, -1.30f, z * 0.98f } }; g_tube(sk, 5, 0.06f, 0.06f, 8); bar(0.85f, -1.32f, z * 0.98f, 0.75f, -0.5f, z * 0.6f, 0.05f); bar(-0.85f, -1.32f, z * 0.98f, -0.75f, -0.4f, z * 0.6f, 0.05f); }
    g_mat(0x1C3040, 1, 0.04f); const stn_t c1[] = { { 2.62f, 0.16f, 0.10f, 0.08f, 0.1f, 2.4f }, { 2.2f, 0.28f, 0.48f, 0.36f, 0.1f, 2.8f }, { 1.5f, 0.45f, 0.70f, 0.55f, 0.1f, 3 }, { 0.75f, 0.62f, 0.80f, 0.60f, 0.1f, 3 }, { 0.3f, 0.70f, 0.60f, 0.40f, 0.1f, 3 } }; g_loft(c1, 5, 4, 16, false, false);
    g_mat(0x3A3D42, 0.6f, 0); bar(2.0f, -0.75f, 0, 3.3f, -0.92f, 0, 0.075f); g_mat(DARK, 0.4f, 0); g_sq(2.0f, -0.72f, 0, 0.3f, 0.24f, 0.28f, 0.8f, 0.9f, 8, 12); const float mast[][2] = { { 0.9f, 0.34f }, { 1.3f, 0.24f }, { 1.62f, 0.14f } }; g_lathe(mast, 3, 12, 1, true); g_mat(0xFF3018, 0, 1); g_sq(-6.4f, 2.2f, 0, 0.08f, 0.08f, 0.08f, 1, 1, 5, 6);
}
static void rotor(void) { g_mat(0x222428, 0.45f, 0); for (int k = 0; k < 4; k++) { m4 m = m4_rot(1, PI_F / 2 * (float)k); put(m); const float b[4][2] = { { 0.3f, -0.10f }, { 5.6f, -0.16f }, { 5.6f, 0.16f }, { 0.3f, 0.14f } }; g_slab(b, 4, -0.025f, 0.03f, 0.01f); g_mat(0xD8B030, 0.3f, 0); const float t[4][2] = { { 5.2f, -0.165f }, { 5.62f, -0.165f }, { 5.62f, 0.165f }, { 5.2f, 0.165f } }; g_slab(t, 4, -0.03f, 0.035f, 0.01f); g_mat(0x222428, 0.45f, 0); home(); } g_mat(STEEL, 0.6f, 0); g_sq(0, 0, 0, 0.36f, 0.16f, 0.36f, 0.7f, 1, 8, 12); }
static void trotor(void) { g_mat(0x222428, 0.45f, 0); for (int k = 0; k < 2; k++) { m4 m = m4_rot(2, PI_F / 2 * (float)k); put(m); const float b[4][2] = { { -1.0f, -0.08f }, { 1.0f, -0.08f }, { 1.0f, 0.08f }, { -1.0f, 0.08f } }; g_plate(b, 4, -0.02f, 0.02f, 0.008f); home(); } }
static void mine(void)
{
    g_mat(0x3C3E48, 0.6f, 0); g_sq(0, 0, 0, 1.4f, 1.4f, 1.4f, 1, 1, 18, 26); g_mat(0x585C68, 0.65f, 0); for (int a = 0; a < 3; a++) g_ring(1.39f, 0.075f, 32, 6, a);
    for (int i = 0; i < 14; i++) {                     /* horns: along the axes and between them */
        float d[3]; if (i < 6) { d[0] = d[1] = d[2] = 0; d[i / 2] = i & 1 ? 1.f : -1.f; } else { int q = i - 6; d[0] = q & 1 ? 0.577f : -0.577f; d[1] = q & 2 ? 0.577f : -0.577f; d[2] = q & 4 ? 0.577f : -0.577f; }
        float h = atan2f(d[2], d[0]), p = asinf(clampf(d[1], -1, 1)); m4 m = m4_pose(0, 0, 0, h, p, 0); put(m); g_mat(0xA8AAB4, 0.75f, 0); const float s[][2] = { { 1.3f, 0.26f }, { 1.6f, 0.20f }, { 2.15f, 0.10f } }; g_lathe(s, 3, 10, 0, true); g_mat(0xFF2818, 0, 1); g_sq(2.18f, 0, 0, 0.12f, 0.12f, 0.12f, 1, 1, 6, 8); home();
    }
}
static void hull(const float p[3], float u, float v) { (void)u; int k = (int)(v * 16); g_mat(p[0] > 1.0f && p[0] < 1.75f ? 0xC83020 : k & 1 ? 0xC4C8CE : 0xAEB4BC, 0.35f, 0); }
static void blimp(void)
{
    g_paint(hull); const float o[][2] = { { 4.65f, 0.001f }, { 4.55f, 0.45f }, { 4.2f, 1.05f }, { 3.5f, 1.65f }, { 2.4f, 2.15f }, { 1.0f, 2.40f }, { -0.6f, 2.40f }, { -2.2f, 2.10f }, { -3.6f, 1.45f }, { -4.5f, 0.75f }, { -4.95f, 0.25f }, { -5.0f, 0.001f } }; g_lathe(o, 12, 32, 0, true); g_paint(NULL);
    for (int k = 0; k < 4; k++) { m4 m = m4_rot(0, PI_F / 4 + PI_F / 2 * (float)k); put(m); g_mat(0xC83020, 0.35f, 0); const float r[4] = { -2.6f, -4.7f, 0, 1.1f }, t[4] = { -4.2f, -5.4f, 0, 3.1f }; wing(r, t, 0.05f); home(); }
    g_mat(0x30343A, 0.4f, 0); g_sq(0.3f, -2.55f, 0, 1.05f, 0.34f, 0.42f, 0.4f, 0.4f, 10, 16); g_mat(0xFFE0A0, 0, 0.8f); SIDES(s) for (int k = 0; k < 4; k++) g_sq(-0.35f + 0.42f * (float)k, -2.48f, 0.42f * (float)s, 0.13f, 0.10f, 0.03f, 0.4f, 0.4f, 5, 8); g_mat(0xFF2818, 0, 1); g_sq(0, -2.95f, 0, 0.12f, 0.10f, 0.12f, 1, 1, 6, 8); g_sq(4.7f, 0, 0, 0.1f, 0.1f, 0.1f, 1, 1, 6, 8);
}
static void gores(const float p[3], float u, float v) { (void)u; int k = (int)(v * 12); bool band = p[1] > -0.35f && p[1] < 0.55f; g_mat(band ? 0xF4F8F0 : k & 1 ? 0xF0D428 : 0x28B848, 0.4f, 0.10f); }
static void fuel(void)
{
    g_paint(gores); enum { R = 14, S = 24 }; float p[R + 1][S + 1][3]; for (int i = 0; i <= R; i++) for (int j = 0; j <= S; j++) { float t = (float)i / R, a = PI_F * t, b = PI2 * (float)j / S, r = 2.8f * sinf(a) * (t > 0.5f ? 1 - 0.22f * stepf(0.5f, 1, t) : 1), y = 2.8f * cosf(a) * (t > 0.5f ? 1.12f : 1); if (i == R) r = 0.32f; if (i == 0) r = 0; r *= 1 - 0.025f * (float)(j % 2 == 0); p[i][j][0] = r * cosf(b); p[i][j][1] = y; p[i][j][2] = r * sinf(b); } g_grid(R, S, p[0][0], NULL); g_paint(NULL);
    g_mat(0x9A7A50, 0.1f, 0); for (int k = 0; k < 4; k++) { float a = PI_F / 4 + PI_F / 2 * (float)k; bar(1.5f * cosf(a), -2.1f, 1.5f * sinf(a), 0.62f * cosf(a), -3.75f, 0.62f * sinf(a), 0.028f); }
    m4 m = at(0, -4.3f, 0); put(m); g_mat(0xE04820, 0.5f, 0.08f); const float d[][2] = { { 0.62f, 0.001f }, { 0.62f, 0.66f }, { 0.56f, 0.72f }, { -0.56f, 0.72f }, { -0.62f, 0.66f }, { -0.62f, 0.001f } }; g_lathe(d, 6, 20, 1, false); g_mat(0xF8F8F0, 0.4f, 0.1f); g_ring(0.725f, 0.05f, 24, 6, 1); home(); g_mat(STEEL, 0.7f, 0); g_sq(0.25f, -3.62f, 0, 0.12f, 0.10f, 0.12f, 0.6f, 1, 6, 8);
}
static void missile(void)
{
    g_mat(0xE8EAEC, 0.5f, 0); const float b[][2] = { { 0.55f, 0.125f }, { 0.4f, 0.14f }, { -0.9f, 0.14f }, { -1.0f, 0.12f } }; g_lathe(b, 4, 14, 0, true); g_mat(0xE03018, 0.5f, 0); const float n[][2] = { { 1.05f, 0.001f }, { 0.98f, 0.05f }, { 0.8f, 0.10f }, { 0.55f, 0.125f } }; g_lathe(n, 4, 14, 0, true); g_mat(0x3A3C40, 0.4f, 0); const float e[][2] = { { -1.0f, 0.12f }, { -1.02f, 0.001f } }; g_lathe(e, 2, 14, 0, false); const float r[][2] = { { 0.12f, 0.143f }, { 0.02f, 0.143f } }; g_lathe(r, 2, 14, 0, false);
    g_mat(0x787C84, 0.4f, 0); for (int k = 0; k < 4; k++) { m4 m = m4_rot(0, PI_F / 4 + PI_F / 2 * (float)k); put(m); const float f[4][2] = { { -0.55f, 0.1f }, { -0.85f, 0.42f }, { -1.02f, 0.42f }, { -1.0f, 0.1f } }, c[3][2] = { { 0.42f, 0.1f }, { 0.22f, 0.26f }, { 0.2f, 0.1f } }; g_plate(f, 4, -0.012f, 0.012f, 0.004f); g_plate(c, 3, -0.012f, 0.012f, 0.004f); home(); }
}
static void flame(void)
{
    enum { FS = 11 }; float p[7][FS + 1][3]; static const float pr[7][2] = { { 0, 0.80f }, { -0.06f, 0.95f }, { -0.18f, 0.88f }, { -0.36f, 0.66f }, { -0.58f, 0.40f }, { -0.80f, 0.17f }, { -1, 0.001f } };
    for (int i = 0; i < 7; i++) for (int j = 0; j <= FS; j++) { float a = PI2 * (float)j / FS; p[i][j][0] = pr[i][0]; p[i][j][1] = pr[i][1] * sinf(a); p[i][j][2] = pr[i][1] * cosf(a); } for (int i = 0; i < 6; i++) { float q = 1.f - (float)i / 6.f; g_mat(shade_rgb(0xFFFFFF, q * q), 0, 1); const float in[3] = { -0.4f, 0, 0 }; g_grid(1, FS, p[i][0], in); }
}
static void bit(void) { g_mat(0x2E2A26, 0.2f, 0); const float r[][2] = { { 0, 1 }, { 1, 1 } }; g_lathe(r, 2, 6, 1, true); }

void models_make(void)
{
    static const coat_t mine_ = { 0x64717D, 0x505C68, 0x7C8690, 0xE88A18, 0x283C58, 0x3E444C }, theirs = { 0x8C3830, 0x4A2626, 0xA89890, 0xE8E8E8, 0x141A20, 0x202226 }; char l[240]; int n = 0;
    static const struct { mesh_t *m; void (*f)(void); const coat_t *c; int shadow; float lod, least; const char *name; } k[] = {
        { &g_m_jet[0], jet, &mine_, 0, 0.80f, 0, "jet" }, { &g_m_jet[1], jet, &mine_, -1, 0.40f, 0.2f, "" }, { &g_m_ejet[0], jet, &theirs, 1, 0.60f, 0.06f, "enemy" }, { &g_m_ejet[1], jet, &theirs, -1, 0.25f, 0.5f, "" }, { &g_m_heli[0], heli, NULL, 2, 0.75f, 0.06f, "heli" }, { &g_m_heli[1], heli, NULL, -1, 0.34f, 0.5f, "" },
        { &g_m_blimp[0], blimp, NULL, 3, 0.8f, 0, "blimp" }, { &g_m_blimp[1], blimp, NULL, -1, 0.35f, 0.5f, "" }, { &g_m_fuel[0], fuel, NULL, -1, 0.8f, 0, "fuel" }, { &g_m_fuel[1], fuel, NULL, -1, 0.4f, 0.4f, "" }, { &g_m_turret, turret, NULL, -1, 0.8f, 0, "turret" }, { &g_m_barrel, barrel, NULL, -1, 0.7f, 0, "barrel" }, { &g_m_sam[0], sam, NULL, -1, 0.6f, 0, "sam" }, { &g_m_sam[1], sam, NULL, -1, 0.3f, 0.6f, "" }, { &g_m_drone[0], drone, NULL, -1, 0.55f, 0, "drone" }, { &g_m_drone[1], drone, NULL, -1, 0.25f, 0.5f, "" },
        { &g_m_rotor, rotor, NULL, -1, 0.7f, 0, "rotor" }, { &g_m_trotor, trotor, NULL, -1, 1, 0, "" }, { &g_m_mine[0], mine, NULL, -1, 0.5f, 0, "mine" }, { &g_m_mine[1], mine, NULL, -1, 0.26f, 0.5f, "" }, { &g_m_missile[0], missile, NULL, -1, 0.6f, 0, "missile" }, { &g_m_missile[1], missile, NULL, -1, 0.4f, 0.12f, "" }, { &g_m_flame, flame, NULL, -1, 1, 0, "" }, { &g_m_bit, bit, NULL, -1, 1, 0, "" } };
    memset(g_shadow, 0, sizeof g_shadow);
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) { C = k[i].c; g_lod = k[i].lod; g_min = k[i].least; g_begin(); k[i].f(); if (k[i].shadow >= 0) g_footprint(g_shadow[k[i].shadow], SHN, k_shh[k[i].shadow]); *k[i].m = g_end(); n += snprintf(l + n, sizeof l - (size_t)n, "%s%s %d", i && *k[i].name ? ", " : "", k[i].name, g_count()); }
    g_lod = 1; g_min = 0; papp_log("gorgewing: triangles of the models: %s\n", l);
}
void models_free(void) { mesh_t *const m[] = { &g_m_jet[0], &g_m_jet[1], &g_m_ejet[0], &g_m_ejet[1], &g_m_heli[0], &g_m_heli[1], &g_m_blimp[0], &g_m_blimp[1], &g_m_fuel[0], &g_m_fuel[1], &g_m_flame, &g_m_turret, &g_m_barrel, &g_m_sam[0], &g_m_sam[1], &g_m_drone[0], &g_m_drone[1], &g_m_rotor, &g_m_trotor, &g_m_mine[0], &g_m_mine[1], &g_m_missile[0], &g_m_missile[1], &g_m_bit }; for (size_t i = 0; i < sizeof m / sizeof *m; i++) gl_mesh_free(m[i]); }
