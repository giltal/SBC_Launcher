/* Space Karting HD: the karts, their drivers, and everything that stands or flies around the track.
 * Nose along +x, y up, z right, metres. Each kart is built three times, coarser for far away (g_lod). */
#include "hd.h"
#include <stdio.h>

kartm_t g_km[MAX_KARTS];
mesh_t g_m_hoop, g_m_hoop2, g_m_gem, g_m_frame, g_m_mine, g_m_seeker, g_m_door, g_m_emit, g_m_vent, g_m_gantry, g_m_ball, g_m_cryst, g_m_pad;

const float k_exhaust[MAX_KARTS][3][4] = {
    { { -2.02f, 0.02f, -0.86f, 0.25f }, { -2.02f, 0.02f, 0.86f, 0.25f }, { -1.98f, 0.12f, 0, 0.17f } },
    { { -2.10f, 0.12f, 0, 0.50f }, { -1.62f, -0.12f, -1.02f, 0.13f }, { -1.62f, -0.12f, 1.02f, 0.13f } },
    { { -2.00f, 0.00f, -0.55f, 0.28f }, { -2.00f, 0.00f, 0.55f, 0.28f }, { 0, 0, 0, 0 } },
    { { -2.05f, -0.12f, -1.12f, 0.20f }, { -2.05f, -0.12f, 1.12f, 0.20f }, { -1.72f, 0.42f, 0, 0.44f } },
};
const float k_podpos[MAX_KARTS][2][3] = {
    { { 1.35f, -0.42f, 0.86f }, { -1.15f, -0.46f, 1.28f } }, { { 1.42f, -0.46f, 1.00f }, { -1.12f, -0.50f, 1.14f } },
    { { 1.20f, -0.42f, 1.08f }, { -1.10f, -0.46f, 1.20f } }, { { 1.10f, -0.44f, 1.12f }, { -1.10f, -0.44f, 1.12f } },
};

#define CHROME 0xC8D0D8
#define STEEL  0x788088
#define DARK   0x1A1D22
#define RUBBER 0x101114
#define BLUE   0x50D8FF
static const driver_def_t *D;
static m4 at(float x, float y, float z) { return m4_move(x, y, z); }
static m4 turned(m4 m, int ax, float deg) { m4 r = m4_rot(ax, deg * RAD); return m4_mul(&m, &r); }
static m4 flip(int s, m4 m) { m4 f = m4_scale(1, 1, (float)s); return m4_mul(&f, &m); }      /* s = -1: the left side */
#define SIDES(s) for (int s = -1; s <= 1; s += 2)
static void put(m4 m) { g_xf(&m); }
static void home(void) { g_xf(NULL); }

/* a jet nozzle that ends at x = 0, open to the back, fire inside */
static void nozzle(m4 m, float r, uint32_t metal)
{
    put(m); g_mat(metal, 0.85f, 0);
    const float o[][2] = { { r * 1.9f, r * 0.98f }, { r * 1.2f, r * 1.12f }, { r * 0.5f, r * 1.10f }, { 0, r * 0.94f } }; g_lathe(o, 4, 20, 0, true);
    g_mat(shade_rgb(metal, 0.6f), 0.7f, 0); const float lip[][2] = { { 0, r * 0.94f }, { -0.02f, r * 0.88f }, { 0, r * 0.80f } }; g_lathe(lip, 3, 20, 0, true);
    for (int i = 0; i < 2; i++) { g_mat(0xD8DCE0, 0.9f, 0); m4 q = at(r * (0.75f + 0.45f * (float)i), 0, 0); q = m4_mul(&m, &q); put(q); g_ring(r * 1.12f, r * 0.055f, 20, 6, 0); }
    put(m); g_mat(0x2A1A14, 0.1f, 0.05f); const float in[][2] = { { 0, r * 0.80f }, { r * 0.9f, r * 0.60f } }; g_lathe(in, 2, 20, 0, false);
    g_mat(0xFFB060, 0, 1); const float fire[][2] = { { r * 0.9f, r * 0.60f }, { r * 0.7f, 0.001f } }; g_lathe(fire, 2, 20, 0, true); home();
}
/* a hover pod: a disc with a ring of light below */
static void hover(float x, float y, float z, float r, uint32_t c, uint32_t light)
{
    SIDES(s) {
        put(at(x, y, (float)s * z)); g_mat(c, 0.75f, 0); const float up[][2] = { { 0.20f, 0.001f }, { 0.19f, r * 0.45f }, { 0.13f, r * 0.80f }, { 0.04f, r }, { -0.05f, r * 0.98f } }; g_lathe(up, 5, 22, 1, true);
        g_mat(CHROME, 0.95f, 0); const float band[][2] = { { -0.05f, r * 0.98f }, { -0.07f, r * 1.03f }, { -0.11f, r * 0.96f } }; g_lathe(band, 3, 22, 1, true);
        g_mat(light, 0, 1); const float lt[][2] = { { -0.11f, r * 0.94f }, { -0.13f, r * 0.62f } }; g_lathe(lt, 2, 22, 1, false);
        g_mat(DARK, 0.4f, 0); const float bt[][2] = { { -0.13f, r * 0.62f }, { -0.15f, 0.001f } }; g_lathe(bt, 2, 22, 1, true); home();
    }
}
static void bar(float x0, float y0, float z0, float x1, float y1, float z1, float r) { const float p[2][3] = { { x0, y0, z0 }, { x1, y1, z1 } }; g_tube(p, 2, r, r, 10); }
static void number(int n, m4 m, uint32_t ground, uint32_t ink)      /* a round white field with a digit of bars, on both flanks */
{
    static const uint8_t seg[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F }; SIDES(s) {
        m4 k = flip(s, m); put(k); g_mat(ground, 0.5f, 0.12f); float ro[25][2]; for (int i = 0; i < 25; i++) { ro[i][0] = 0.23f * cosf(PI2 * (float)i / 25.f); ro[i][1] = 0.23f * sinf(PI2 * (float)i / 25.f); } g_plate(ro, 25, -0.01f, 0.012f, 0.004f); g_mat(ink, 0.4f, 0);
        for (int b = 0; b < 7; b++) if (seg[n] >> b & 1) {
            static const float c[7][4] = { { 0, 0.12f, 1, 0 }, { 0.065f, 0.06f, 0, 1 }, { 0.065f, -0.06f, 0, 1 }, { 0, -0.12f, 1, 0 }, { -0.065f, -0.06f, 0, 1 }, { -0.065f, 0.06f, 0, 1 }, { 0, 0, 1, 0 } };
            float w = c[b][2] > 0 ? 0.085f : 0.02f, h = c[b][2] > 0 ? 0.02f : 0.075f, x = c[b][0] * (float)s, y = c[b][1]; const float q[4][2] = { { x - w, y - h }, { x + w, y - h }, { x + w, y + h }, { x - w, y + h } }; g_plate(q, 4, 0.0f, 0.022f, 0.003f);
        }
    } home();
}
/* who flies: chest, arms on the stick, seat */
static void pilot(float x, float y, uint32_t suit, uint32_t skin, uint32_t trim, float broad)
{
    g_mat(DARK, 0.25f, 0); g_sq(x - 0.34f, y + 0.28f, 0, 0.12f, 0.48f, 0.34f, 0.4f, 0.5f, 12, 18);
    g_mat(trim, 0.4f, 0); g_sq(x - 0.36f, y + 0.70f, 0, 0.09f, 0.12f, 0.24f, 0.5f, 0.5f, 10, 14);
    g_mat(suit, 0.18f, 0); g_sq(x, y + 0.24f, 0, 0.23f * broad, 0.36f, 0.33f * broad, 0.75f, 0.85f, 16, 22);
    g_mat(trim, 0.3f, 0); m4 k = turned(at(x + 0.02f, y + 0.52f, 0), 1, 0); put(k); g_ring(0.155f, 0.055f, 20, 8, 1); home();
    SIDES(s) {
        float z = (float)s; g_mat(suit, 0.18f, 0); g_sq(x, y + 0.42f, z * 0.31f * broad, 0.13f, 0.13f, 0.13f, 1, 1, 12, 14); g_mat(trim, 0.35f, 0); g_sq(x, y + 0.47f, z * 0.34f * broad, 0.12f, 0.09f, 0.12f, 1, 1, 10, 12);
        g_mat(suit, 0.18f, 0); const float a[5][3] = { { x, y + 0.40f, z * 0.34f * broad }, { x + 0.12f, y + 0.24f, z * 0.42f * broad }, { x + 0.26f, y + 0.18f, z * 0.40f }, { x + 0.40f, y + 0.24f, z * 0.28f }, { x + 0.50f, y + 0.28f, z * 0.20f } }; g_tube(a, 5, 0.10f, 0.075f, 12);
        g_mat(skin, 0.15f, 0); g_sq(x + 0.53f, y + 0.30f, z * 0.17f, 0.085f, 0.085f, 0.075f, 0.9f, 0.9f, 10, 12);
    }
    g_mat(RUBBER, 0.4f, 0); m4 w = turned(at(x + 0.56f, y + 0.30f, 0), 2, 30); put(w); g_ring(0.17f, 0.026f, 24, 8, 0); g_mat(BLUE, 0.2f, 0.8f); g_sq(0, 0, 0, 0.03f, 0.05f, 0.07f, 0.4f, 0.4f, 8, 10); home();
}
/* the opening around the pilot, and a low screen of glass */
static void cockpit(float x, float y, float rx, float rz, uint32_t rim)
{
    float p[2][25][3]; for (int i = 0; i < 25; i++) { float a = PI2 * (float)i / 24.f; p[0][i][0] = x + rx * cosf(a); p[0][i][1] = y; p[0][i][2] = rz * sinf(a); p[1][i][0] = x; p[1][i][1] = y - 0.03f; p[1][i][2] = 0; }
    g_mat(0x08090B, 0.05f, 0); const float below[3] = { x, y - 5, 0 }; g_grid(1, 24, p[0][0], below);
    float c[25][3]; for (int i = 0; i < 25; i++) { memcpy(c[i], p[0][i], 12); } g_mat(rim, 0.6f, 0); g_tube(c, 25, 0.055f, 0.055f, 8);
}
static void screen(float x, float y, float rz, float h, uint32_t glass)
{
    float p[7][17][3]; for (int i = 0; i < 7; i++) for (int j = 0; j < 17; j++) { float a = (-80.f + 10.f * (float)j) * RAD, t = (float)i / 6.f, k = 1.f - 0.30f * t; p[i][j][0] = x + 0.46f * cosf(a) * k - 0.24f * t; p[i][j][1] = y + h * t * (0.55f + 0.45f * cosf(a)); p[i][j][2] = rz * sinf(a) * k; }
    const float in[3] = { x - 1, y, 0 }; g_mat(glass, 1, 0.06f); g_grid(6, 16, p[0][0], in);
    float e[17][3]; memcpy(e, p[6], sizeof e); g_mat(CHROME, 0.9f, 0); g_tube(e, 17, 0.014f, 0.014f, 6);
}

/* ── VEXA's SKYFOX: an arrow ── */
static void fox_paint(const float p[3], float u, float v)
{
    float t = fabsf(v - 0.25f); (void)p;
    if (v > 0.58f && v < 0.92f) g_mat(D->dark, 0.5f, 0); else if (u < 0.20f || t < 0.075f) g_mat(D->accent, 0.65f, 0); else if (t < 0.105f || u < 0.23f) g_mat(DARK, 0.6f, 0); else g_mat(D->body, 0.75f, 0);
}
static void fox_pod(const float p[3], float u, float v) { (void)p; if (v > 0.60f && v < 0.90f) g_mat(D->dark, 0.5f, 0); else if (u > 0.80f && u < 0.88f) g_mat(D->accent, 0.6f, 0); else if (u < 0.10f) g_mat(DARK, 0.6f, 0); else g_mat(D->body, 0.75f, 0); }
static void skyfox(void)
{
    static const stn_t hull[] = { { 2.45f, -0.14f, 0.02f, 0.02f, 0.02f, 2 }, { 2.05f, -0.12f, 0.20f, 0.10f, 0.10f, 2.2f }, { 1.45f, -0.08f, 0.36f, 0.20f, 0.18f, 2.5f }, { 0.75f, -0.02f, 0.48f, 0.28f, 0.27f, 2.8f }, { 0.0f, 0.02f, 0.56f, 0.32f, 0.33f, 3 }, { -0.75f, 0.04f, 0.56f, 0.40f, 0.35f, 3 }, { -1.35f, 0.08f, 0.44f, 0.40f, 0.30f, 2.6f }, { -1.80f, 0.12f, 0.26f, 0.24f, 0.22f, 2.2f } };
    g_paint(fox_paint); g_loft(hull, 8, 7, 36, true, true); g_paint(NULL);
    SIDES(s) {
        float z = (float)s;
        static const stn_t eng[] = { { 1.00f, 0.02f, 0.22f, 0.20f, 0.20f, 3.4f }, { 0.55f, 0.02f, 0.29f, 0.26f, 0.25f, 3.2f }, { -0.25f, 0.02f, 0.32f, 0.29f, 0.28f, 2.8f }, { -1.10f, 0.02f, 0.31f, 0.29f, 0.29f, 2.2f }, { -1.62f, 0.02f, 0.27f, 0.27f, 0.27f, 2 } };
        put(at(0, 0, z * 0.86f)); g_paint(fox_pod); g_loft(eng, 5, 6, 26, false, true); g_paint(NULL); g_mat(0x050608, 0, 0); static const stn_t hole[] = { { 1.00f, 0.02f, 0.19f, 0.17f, 0.17f, 3.4f }, { 0.97f, 0.02f, 0.10f, 0.10f, 0.10f, 3.4f } }; g_loft(hole, 2, 1, 26, false, true);
        g_mat(CHROME, 0.95f, 0); static const stn_t lip[] = { { 0.985f, 0.02f, 0.225f, 0.205f, 0.205f, 3.4f }, { 1.02f, 0.02f, 0.215f, 0.195f, 0.195f, 3.4f }, { 0.99f, 0.02f, 0.185f, 0.165f, 0.165f, 3.4f } }; g_loft(lip, 3, 1, 26, false, false);
        nozzle(at(-2.02f, 0.02f, z * 0.86f), 0.25f, STEEL);
        /* swept wings, front and main */
        const float fw[][2] = { { 2.02f, 0.10f }, { 1.62f, 1.14f }, { 1.34f, 1.16f }, { 1.46f, 0.14f } }, mw[][2] = { { 0.35f, 1.00f }, { -0.85f, 1.66f }, { -1.35f, 1.68f }, { -1.20f, 1.00f } };
        put(flip(s, turned(at(0, -0.16f, 0), 0, -3))); g_mat(D->accent, 0.6f, 0); g_slab(fw, 4, -0.025f, 0.025f, 0.015f); put(flip(s, turned(at(0, -0.05f, 0), 0, -7))); g_mat(D->body, 0.75f, 0); g_slab(mw, 4, -0.04f, 0.04f, 0.025f);
        const float tip[][2] = { { 1.72f, -0.24f }, { 1.30f, -0.24f }, { 1.20f, 0.08f }, { 1.42f, 0.10f } }; put(at(0, 0, z * 1.15f)); g_mat(D->body, 0.7f, 0); g_plate(tip, 4, -0.022f, 0.022f, 0.012f);
        const float wl[][2] = { { -0.80f, -0.12f }, { -1.55f, -0.10f }, { -1.72f, 0.42f }, { -1.42f, 0.40f } }; put(turned(at(0, 0.16f, z * 1.66f), 0, z * 10)); g_mat(D->accent, 0.6f, 0); g_plate(wl, 4, -0.025f, 0.025f, 0.015f);
        put(at(-1.52f, 0.16f, z * 1.72f)); g_mat(s < 0 ? 0xFF3030 : 0x30FF60, 0, 1); g_sq(0, 0, 0, 0.07f, 0.03f, 0.03f, 1, 1, 8, 10);
        /* tail fins, leaning out: the fox's ears */
        const float fin[][2] = { { -0.75f, 0.10f }, { -1.75f, 0.10f }, { -2.12f, 1.02f }, { -1.80f, 1.06f } }, str[][2] = { { -1.36f, 0.56f }, { -1.93f, 0.56f }, { -2.02f, 0.78f }, { -1.57f, 0.80f } };
        put(turned(at(0, 0.10f, z * 0.52f), 0, z * 24)); g_mat(D->body, 0.75f, 0); g_plate(fin, 4, -0.032f, 0.032f, 0.02f); g_mat(D->accent, 0.6f, 0); g_plate(str, 4, -0.038f, 0.038f, 0.004f); home();
        g_mat(0xFFF4D8, 0.4f, 0.9f); put(turned(at(1.62f, 0.04f, z * 0.25f), 1, -z * 12)); g_sq(0, 0, 0, 0.13f, 0.035f, 0.06f, 0.8f, 0.8f, 8, 12); home();
    }
    nozzle(at(-1.98f, 0.12f, 0), 0.17f, CHROME); cockpit(-0.22f, 0.345f, 0.50f, 0.36f, DARK); screen(0.10f, 0.30f, 0.36f, 0.30f, 0x203850);
    pilot(-0.34f, 0.18f, D->suit, 0x3A2A22, D->accent, 1);
    /* a scarf that flies */
    g_mat(D->accent, 0.05f, 0); for (int k = 0; k < 2; k++) { float q[2][9][3]; for (int j = 0; j < 9; j++) { float t = (float)j / 8.f; for (int i = 0; i < 2; i++) { q[i][j][0] = -0.55f - t * (1.0f - 0.2f * (float)k); q[i][j][1] = 0.80f + 0.10f * sinf(t * 7 + (float)k) + 0.12f * t - (float)i * 0.10f; q[i][j][2] = 0.10f - 0.18f * (float)k + 0.12f * sinf(t * 5 + (float)k * 2); } } const float in[3] = { -1, 0.8f, k ? -9.f : 9.f }, in2[3] = { -1, 0.8f, k ? 9.f : -9.f }; g_grid(1, 8, q[0][0], in); g_grid(1, 8, q[0][0], in2); }
    number(7, at(-0.35f, 0.04f, 1.17f), 0xF4F4F4, 0x202020); hover(1.35f, -0.42f, 0.86f, 0.26f, D->dark, BLUE); hover(-1.15f, -0.46f, 1.28f, 0.34f, D->dark, BLUE);
    g_mat(STEEL, 0.7f, 0); SIDES(s) { bar(1.35f, -0.30f, 0.86f * (float)s, 1.30f, -0.14f, 0.35f * (float)s, 0.045f); bar(-1.15f, -0.32f, 1.28f * (float)s, -1.10f, -0.05f, 1.05f * (float)s, 0.055f); }
}

/* ── BOLT-7's TINCAN: a hot rod around one big turbine ── */
static void tin_paint(const float p[3], float u, float v)
{
    float t = fabsf(v - 0.25f); (void)p;
    if (v > 0.60f && v < 0.90f) g_mat(DARK, 0.5f, 0); else if (t > 0.05f && t < 0.10f) g_mat(D->accent, 0.6f, 0); else if (u < 0.17f) g_mat(CHROME, 0.9f, 0); else g_mat(D->body, 0.7f, 0);
}
static void tincan(void)
{
    static const stn_t hull[] = { { 1.95f, -0.10f, 0.40f, 0.22f, 0.22f, 5 }, { 1.86f, -0.10f, 0.50f, 0.30f, 0.27f, 5 }, { 1.60f, -0.09f, 0.55f, 0.35f, 0.29f, 5 }, { 0.70f, -0.06f, 0.60f, 0.38f, 0.32f, 5 }, { -0.10f, -0.04f, 0.68f, 0.36f, 0.34f, 5 }, { -0.80f, 0.0f, 0.70f, 0.42f, 0.36f, 4 }, { -1.15f, 0.06f, 0.62f, 0.48f, 0.40f, 3 } };
    g_paint(tin_paint); g_loft(hull, 7, 5, 40, true, true); g_paint(NULL);
    /* the grille and two lamps */
    g_mat(0x08090B, 0.2f, 0); g_sq(1.93f, -0.10f, 0, 0.05f, 0.20f, 0.34f, 0.25f, 0.25f, 10, 16); g_mat(CHROME, 0.95f, 0); for (int i = 0; i < 5; i++) bar(1.985f, -0.24f + 0.07f * (float)i, -0.31f, 1.985f, -0.24f + 0.07f * (float)i, 0.31f, 0.013f); g_sq(1.90f, -0.44f, 0, 0.14f, 0.06f, 0.72f, 0.4f, 0.4f, 10, 18);
    SIDES(s) {
        float z = (float)s; put(at(1.66f, 0.10f, z * 0.74f)); g_mat(CHROME, 0.95f, 0); const float lamp[][2] = { { -0.26f, 0.05f }, { -0.16f, 0.14f }, { 0.06f, 0.18f }, { 0.10f, 0.165f } }; g_lathe(lamp, 4, 20, 0, true); g_mat(0xFFF6D0, 0.4f, 1); const float gl[][2] = { { 0.08f, 0.16f }, { 0.13f, 0.10f }, { 0.15f, 0.001f } }; g_lathe(gl, 3, 20, 0, true); home(); g_mat(STEEL, 0.7f, 0); bar(1.55f, 0.02f, z * 0.72f, 1.50f, -0.10f, z * 0.45f, 0.04f);
        /* engine blocks with cooling fins, and pipes that sweep back */
        g_mat(STEEL, 0.6f, 0); g_sq(0.30f, -0.02f, z * 0.86f, 0.46f, 0.20f, 0.17f, 0.3f, 0.3f, 12, 18); for (int i = 0; i < 7; i++) { g_mat(i & 1 ? 0x9AA2AA : STEEL, 0.75f, 0); g_sq(-0.06f + 0.12f * (float)i, 0.0f, z * 0.90f, 0.026f, 0.245f, 0.20f, 0.3f, 0.3f, 8, 14); }
        for (int i = 0; i < 4; i++) { float x = 0.62f - 0.20f * (float)i; g_mat(CHROME, 0.95f, 0); const float p[6][3] = { { x, 0.04f, z * 1.00f }, { x - 0.10f, 0.02f, z * (1.14f + 0.01f * (float)i) }, { x - 0.30f, -0.04f + 0.03f * (float)i, z * 1.20f }, { -0.70f, -0.20f + 0.055f * (float)i, z * 1.17f }, { -1.10f, -0.14f, z * 1.06f }, { -1.35f, -0.12f, z * 1.02f } }; g_tube(p, 6, 0.045f, 0.045f, 10); }
        nozzle(at(-1.62f, -0.12f, z * 1.02f), 0.13f, CHROME);
        /* fenders with hazard stripes */
        for (int i = 0; i < 6; i++) { g_mat(i & 1 ? D->accent : DARK, 0.55f, 0); float x0 = -0.78f - 0.13f * (float)i; const float f[][2] = { { x0 + 0.05f, 0 }, { x0 - 0.08f, 0 }, { x0 - 0.17f, 0.28f }, { x0 - 0.04f, 0.28f } }; put(turned(at(0, 0.18f, z * 0.98f), 0, z * 62)); g_plate(f, 4, -0.025f, 0.025f, 0.006f); home(); }
        g_mat(D->dark, 0.5f, 0); bar(-0.95f, 0.40f, z * 0.45f, -0.75f, 1.02f, z * 0.40f, 0.045f); bar(-0.75f, 1.02f, z * 0.40f, -1.45f, 0.52f, z * 0.45f, 0.04f);
    }
    g_mat(D->dark, 0.5f, 0); bar(-0.75f, 1.02f, -0.40f, -0.75f, 1.02f, 0.40f, 0.045f); g_mat(D->accent, 0.4f, 0.9f); g_sq(-0.75f, 1.10f, 0, 0.07f, 0.045f, 0.22f, 0.5f, 0.5f, 8, 14);
    /* the turbine */
    put(at(-1.0f, 0.12f, 0)); g_mat(D->body, 0.75f, 0); const float t1[][2] = { { 0.12f, 0.44f }, { -0.02f, 0.60f }, { -0.18f, 0.66f }, { -0.48f, 0.67f } }; g_lathe(t1, 4, 34, 0, true); g_mat(D->accent, 0.6f, 0); const float t2[][2] = { { -0.48f, 0.685f }, { -0.60f, 0.685f } }; g_lathe(t2, 2, 34, 0, true); g_mat(CHROME, 0.92f, 0); const float t3[][2] = { { -0.60f, 0.66f }, { -0.85f, 0.63f }, { -1.08f, 0.55f }, { -1.12f, 0.52f }, { -1.10f, 0.49f } }; g_lathe(t3, 5, 34, 0, true);
    g_mat(0x1A1412, 0.2f, 0.03f); const float t4[][2] = { { -1.10f, 0.49f }, { -0.58f, 0.55f } }; g_lathe(t4, 2, 34, 0, false); g_mat(0xFF9A40, 0, 0.8f); const float t5[][2] = { { -0.58f, 0.55f }, { -0.62f, 0.001f } }; g_lathe(t5, 2, 34, 0, true); home();
    g_mat(STEEL, 0.8f, 0); for (int i = 0; i < 16; i++) { float a = PI2 * (float)i / 16.f; g_sq(-1.62f, 0.12f + 0.675f * cosf(a), 0.675f * sinf(a), 0.03f, 0.03f, 0.03f, 1, 1, 6, 8); }
    cockpit(-0.18f, 0.35f, 0.46f, 0.42f, CHROME); screen(0.12f, 0.31f, 0.42f, 0.22f, 0x2A3A30); pilot(-0.30f, 0.14f, 0x707880, 0x505860, D->accent, 1.08f);
    number(1, at(-0.30f, 0.0f, 0.69f), 0xF0D020, 0x1E3A68); hover(1.42f, -0.46f, 1.00f, 0.30f, STEEL, 0xFFC040); hover(-1.12f, -0.50f, 1.14f, 0.38f, STEEL, 0xFFC040);
    g_mat(STEEL, 0.7f, 0); SIDES(s) { bar(1.42f, -0.30f, 1.0f * (float)s, 1.30f, -0.20f, 0.5f * (float)s, 0.055f); bar(-1.12f, -0.34f, 1.14f * (float)s, -1.0f, -0.15f, 0.6f * (float)s, 0.06f); }
}

/* ── GRAX's SCALEBACK: grown, not built ── */
static void scale_paint(const float p[3], float u, float v)
{
    float k = sinf(p[0] * 9.f) * sinf(p[2] * 9.f + (float)((int)(p[0] * 2.86f + 20) & 1) * 1.57f); (void)u;
    if (v > 0.56f && v < 0.94f) g_mat(0xB8B070, 0.35f, 0); else if (v > 0.45f || v < 0.05f) g_mat(mix_rgb(D->accent, D->dark, 0.25f), 0.6f, 0); else g_mat(mix_rgb(D->body, D->dark, 0.25f + 0.35f * k), 0.6f, 0);
}
static void horn(float x, float y, float z, float dx, float dy, float dz, float bend, float r, uint32_t c) { float p[6][3]; for (int i = 0; i < 6; i++) { float t = (float)i / 5.f; p[i][0] = x + dx * t; p[i][1] = y + dy * t + bend * t * t; p[i][2] = z + dz * t; } g_mat(c, 0.6f, 0); g_tube(p, 6, r, 0.012f, 10); }
static void scaleback(void)
{
    static const stn_t hull[] = { { 1.85f, -0.14f, 0.16f, 0.08f, 0.08f, 2 }, { 1.55f, -0.12f, 0.46f, 0.18f, 0.16f, 2.2f }, { 1.05f, -0.06f, 0.70f, 0.28f, 0.24f, 2.3f }, { 0.30f, -0.02f, 0.86f, 0.36f, 0.30f, 2.4f }, { -0.50f, 0.0f, 0.98f, 0.42f, 0.33f, 2.4f }, { -1.20f, 0.0f, 0.92f, 0.40f, 0.32f, 2.3f }, { -1.72f, 0.0f, 0.62f, 0.30f, 0.26f, 2.2f } };
    g_paint(scale_paint); g_loft(hull, 7, 8, 44, true, true); g_paint(NULL);
    SIDES(s) {
        float z = (float)s; horn(1.35f, -0.12f, z * 0.52f, 0.95f, -0.02f, -z * 0.22f, 0.06f, 0.13f, 0xE8E0C0); horn(1.05f, 0.02f, z * 0.72f, 0.60f, 0.10f, z * 0.30f, 0.12f, 0.085f, 0xE8E0C0);
        for (int i = 0; i < 3; i++) horn(0.2f - 0.55f * (float)i, 0.05f, z * (0.90f + 0.04f * (float)i), -0.42f, 0.18f, z * 0.46f, 0.18f, 0.095f, D->accent);
        for (int i = 0; i < 4; i++) { put(turned(at(0.45f - 0.45f * (float)i, 0.23f + 0.02f * (float)i, z * (0.60f + 0.03f * (float)i)), 0, z * 34)); g_mat(D->body, 0.65f, 0); g_sq(0, 0, 0, 0.26f, 0.05f, 0.22f, 1, 0.9f, 8, 16); }
        home(); g_mat(0xFFD840, 0.6f, 0.9f); put(turned(at(1.42f, 0.07f, z * 0.33f), 1, -z * 30)); g_sq(0, 0, 0, 0.12f, 0.05f, 0.07f, 1, 1, 8, 12); home(); nozzle(at(-2.0f, 0, z * 0.55f), 0.28f, 0x5A4A60);
        const float tail[][2] = { { -1.10f, 0.20f }, { -1.60f, 0.10f }, { -2.35f, 0.85f }, { -2.20f, 1.12f }, { -1.75f, 0.75f } }; put(turned(at(0, 0, z * 0.72f), 0, z * 30)); g_mat(D->accent, 0.6f, 0); g_plate(tail, 5, -0.03f, 0.03f, 0.02f); home();
    }
    /* plates along the back, behind the seat */
    for (int i = 0; i < 4; i++) { float x = -0.92f - 0.27f * (float)i, h = 0.52f - 0.09f * (float)i, w = 0.19f; const float p[][2] = { { x + w, 0 }, { x + w * 0.55f, h * 0.62f }, { x - 0.10f, h }, { x - w * 0.9f, h * 0.45f }, { x - w, 0 } }; put(at(0, 0.36f - 0.03f * (float)i, 0)); g_mat(i & 1 ? D->accent : mix_rgb(D->accent, 0xFF80FF, 0.25f), 0.65f, 0.06f); g_plate(p, 5, -0.05f, 0.05f, 0.035f); } home();
    cockpit(-0.10f, 0.355f, 0.50f, 0.42f, 0x3A2A20); pilot(-0.24f, 0.14f, D->suit, D->body, 0xB8B070, 1.12f);
    number(4, turned(at(-0.52f, 0.08f, 0.985f), 0, -6), 0xE8E0C0, 0x24541C); hover(1.20f, -0.42f, 1.08f, 0.28f, 0x4A3A50, 0xB060FF); hover(-1.10f, -0.46f, 1.20f, 0.38f, 0x4A3A50, 0xB060FF);
    g_mat(0x5A7A40, 0.3f, 0); SIDES(s) { const float a[4][3] = { { 0.85f, -0.05f, 0.65f * (float)s }, { 1.05f, -0.10f, 0.90f * (float)s }, { 1.18f, -0.18f, 1.04f * (float)s }, { 1.20f, -0.30f, 1.08f * (float)s } }, b[4][3] = { { -0.8f, 0.0f, 0.80f * (float)s }, { -1.0f, -0.05f, 1.05f * (float)s }, { -1.08f, -0.15f, 1.18f * (float)s }, { -1.10f, -0.30f, 1.20f * (float)s } }; g_tube(a, 4, 0.10f, 0.07f, 10); g_tube(b, 4, 0.12f, 0.08f, 10); }
}

/* ── MIRA SOL's SUNDART: two hulls and a ring ── */
static void sun_paint(const float p[3], float u, float v) { (void)p; if (u < 0.28f || (u > 0.74f && u < 0.79f)) g_mat(D->accent, 0.9f, 0); else if (v > 0.58f && v < 0.92f) g_mat(D->dark, 0.6f, 0); else g_mat(D->body, 0.85f, 0); }
static void sun_pod(const float p[3], float u, float v) { (void)p; (void)u; if (fabsf(v - 0.25f) < 0.045f) g_mat(D->accent, 0.9f, 0); else if (v > 0.55f && v < 0.95f) g_mat(0xF4F0F0, 0.7f, 0); else g_mat(D->body, 0.85f, 0); }
static void sundart(void)
{
    static const stn_t mid[] = { { 1.40f, 0.00f, 0.03f, 0.03f, 0.03f, 2 }, { 1.05f, 0.00f, 0.24f, 0.13f, 0.12f, 2.1f }, { 0.45f, 0.02f, 0.42f, 0.26f, 0.22f, 2.3f }, { -0.25f, 0.04f, 0.47f, 0.31f, 0.27f, 2.4f }, { -0.85f, 0.08f, 0.38f, 0.32f, 0.24f, 2.3f }, { -1.30f, 0.16f, 0.16f, 0.18f, 0.16f, 2 } };
    g_paint(sun_pod); g_loft(mid, 6, 8, 36, true, true); g_paint(NULL);
    SIDES(s) {
        float z = (float)s; static const stn_t h[] = { { 2.40f, -0.20f, 0.015f, 0.015f, 0.015f, 2 }, { 1.90f, -0.17f, 0.11f, 0.09f, 0.08f, 2.1f }, { 1.10f, -0.13f, 0.21f, 0.18f, 0.15f, 2.3f }, { 0.10f, -0.12f, 0.27f, 0.23f, 0.19f, 2.4f }, { -0.90f, -0.12f, 0.26f, 0.23f, 0.20f, 2.3f }, { -1.72f, -0.12f, 0.205f, 0.205f, 0.20f, 2 } };
        put(at(0, 0, z * 1.12f)); g_paint(sun_paint); g_loft(h, 6, 8, 28, true, true); g_paint(NULL); nozzle(at(-2.05f, -0.12f, z * 1.12f), 0.20f, D->accent);
        const float w1[][2] = { { 0.80f, 0.25f }, { 0.55f, 1.02f }, { -0.05f, 1.02f }, { 0.05f, 0.25f } }, w2[][2] = { { -0.30f, 0.30f }, { -0.55f, 1.02f }, { -1.15f, 1.02f }, { -0.95f, 0.22f } }; put(flip(s, turned(at(0, 0.02f, 0), 0, 5))); g_mat(0xF4F0F0, 0.7f, 0); g_slab(w1, 4, -0.03f, 0.03f, 0.02f); g_mat(D->body, 0.85f, 0); g_slab(w2, 4, -0.035f, 0.035f, 0.022f);
        const float f[][2] = { { -1.10f, 0.05f }, { -1.75f, 0.05f }, { -2.10f, 0.72f }, { -1.88f, 0.76f } }; put(turned(at(0, 0, z * 1.14f), 0, z * 14)); g_mat(D->accent, 0.9f, 0); g_plate(f, 4, -0.022f, 0.022f, 0.014f); home();
        g_mat(0xF4F0F0, 0.7f, 0); const float st[5][3] = { { -0.95f, 0.02f, z * 0.98f }, { -1.15f, 0.16f, z * 0.88f }, { -1.32f, 0.30f, z * 0.78f }, { -1.42f, 0.36f, z * 0.68f }, { -1.46f, 0.40f, z * 0.60f } }; g_tube(st, 5, 0.07f, 0.045f, 10);
        g_mat(0xBFF4FF, 0.4f, 0.9f); put(at(1.55f, -0.08f, z * 1.12f)); g_sq(0, 0.03f, 0, 0.20f, 0.025f, 0.05f, 1, 1, 8, 12); home();
    }
    /* the ring fan behind the seat */
    put(at(-1.45f, 0.42f, 0)); g_mat(D->accent, 0.92f, 0); const float o[][2] = { { 0.24f, 0.60f }, { 0.20f, 0.66f }, { 0.05f, 0.69f }, { -0.15f, 0.66f }, { -0.27f, 0.58f }, { -0.27f, 0.555f } }; g_lathe(o, 6, 38, 0, true); g_mat(0xF4F0F0, 0.7f, 0); const float i1[][2] = { { -0.27f, 0.555f }, { -0.05f, 0.575f }, { 0.20f, 0.575f }, { 0.24f, 0.60f } }; g_lathe(i1, 4, 38, 0, false); g_mat(0xFF90D0, 0, 1); g_xf(NULL); put(at(-1.70f, 0.42f, 0)); g_ring(0.575f, 0.018f, 38, 6, 0); home();
    for (int k = 0; k < 3; k++) { float a = PI_F / 2 + PI2 * (float)k / 3.f; g_mat(CHROME, 0.9f, 0); bar(-1.32f, 0.42f, 0, -1.32f, 0.42f + 0.58f * sinf(a), 0.58f * cosf(a), 0.022f); }
    cockpit(-0.12f, 0.335f, 0.46f, 0.33f, 0xF4F0F0); screen(0.16f, 0.29f, 0.34f, 0.34f, 0x502848); pilot(-0.26f, 0.14f, D->suit, 0x202428, D->body, 0.92f);
    number(9, at(-0.10f, -0.10f, 1.385f), 0xF4F0F0, 0x601440); hover(1.10f, -0.44f, 1.12f, 0.22f, D->accent, 0xFF60C0); hover(-1.10f, -0.44f, 1.12f, 0.30f, D->accent, 0xFF60C0);
}

/* ── heads: the neck is at 0 ── */
static void fox_head_paint(const float p[3], float u, float v) { (void)p; if (u < 0.45f && (v < 0.24f || v > 0.76f)) g_mat(0xF6F2EC, 0.08f, 0); else g_mat(0xE8701C, 0.10f, 0); }
static void fox_muzzle(const float p[3], float u, float v) { (void)p; (void)u; if (v > 0.5f) g_mat(0xF6F2EC, 0.08f, 0); else g_mat(0xE8701C, 0.10f, 0); }
static void head_fox(void)
{
    g_paint(fox_head_paint); g_sq(0, 0.30f, 0, 0.34f, 0.31f, 0.36f, 1, 1, 22, 30); g_paint(fox_muzzle);
    static const stn_t mz[] = { { 0.18f, 0.24f, 0.22f, 0.16f, 0.14f, 2 }, { 0.36f, 0.22f, 0.13f, 0.09f, 0.09f, 2 }, { 0.54f, 0.21f, 0.06f, 0.045f, 0.05f, 2 }, { 0.58f, 0.21f, 0.02f, 0.02f, 0.02f, 2 } }; g_loft(mz, 4, 5, 20, false, true); g_paint(NULL); g_mat(0x101010, 0.8f, 0); g_sq(0.57f, 0.235f, 0, 0.045f, 0.038f, 0.05f, 1, 1, 10, 12);
    SIDES(s) {
        float z = (float)s; static const stn_t ear[] = { { 0, 0, 0.15f, 0.06f, 0.06f, 2 }, { 0.16f, 0, 0.13f, 0.05f, 0.05f, 2 }, { 0.32f, 0, 0.07f, 0.035f, 0.035f, 2 }, { 0.44f, 0, 0.008f, 0.008f, 0.008f, 2 } }, in[] = { { 0.03f, 0.035f, 0.095f, 0.04f, 0.02f, 2 }, { 0.16f, 0.030f, 0.08f, 0.035f, 0.02f, 2 }, { 0.32f, 0.015f, 0.03f, 0.022f, 0.02f, 2 } };
        m4 m = turned(turned(at(-0.04f, 0.50f, z * 0.19f), 0, z * 20), 2, 97); m4 q = turned(m, 0, 180); put(m); g_mat(0xE8701C, 0.1f, 0); g_loft(ear, 4, 4, 16, true, true); g_mat(0x2A2020, 0.1f, 0); m4 tip = at(0.325f, 0, 0); tip = m4_mul(&m, &tip); put(tip); static const stn_t tp[] = { { -0.03f, 0, 0.088f, 0.044f, 0.044f, 2 }, { 0.06f, 0, 0.045f, 0.03f, 0.03f, 2 }, { 0.125f, 0, 0.008f, 0.008f, 0.008f, 2 } }; g_loft(tp, 3, 3, 14, true, true); put(q); g_mat(0xF6F2EC, 0.05f, 0); g_loft(in, 3, 3, 12, true, true); home();
        g_mat(DARK, 0.6f, 0); put(turned(at(0.255f, 0.37f, z * 0.145f), 1, -z * 24)); g_ring(0.105f, 0.032f, 20, 8, 0); g_mat(0x30B8E8, 1, 0.25f); g_sq(0.01f, 0, 0, 0.04f, 0.10f, 0.10f, 1, 1, 12, 16); home();
    }
    /* the goggles' strap */
    float c[25][3]; for (int i = 0; i < 25; i++) { float a = PI2 * (float)i / 24.f; c[i][0] = 0.335f * cosf(a); c[i][1] = 0.37f; c[i][2] = 0.355f * sinf(a); } g_mat(DARK, 0.3f, 0); g_tube(c, 25, 0.035f, 0.035f, 8); g_mat(CHROME, 0.9f, 0); g_sq(-0.345f, 0.37f, 0, 0.03f, 0.05f, 0.05f, 0.4f, 0.4f, 8, 10);
}
static void head_robot(void)
{
    g_mat(D->helmet, 0.8f, 0); g_sq(0, 0.32f, 0, 0.33f, 0.29f, 0.36f, 0.35f, 0.4f, 24, 36); g_mat(D->body, 0.7f, 0); g_sq(0, 0.60f, 0, 0.27f, 0.05f, 0.30f, 0.4f, 0.4f, 10, 28); g_mat(DARK, 0.9f, 0); g_sq(0.24f, 0.36f, 0, 0.115f, 0.105f, 0.29f, 0.3f, 0.35f, 14, 26);
    SIDES(s) { float z = (float)s; g_mat(0xFFE040, 0.2f, 1); g_sq(0.352f, 0.37f, z * 0.13f, 0.02f, 0.05f, 0.07f, 1, 1, 10, 14); put(at(0, 0.34f, z * 0.36f)); g_mat(D->accent, 0.6f, 0); const m4 k = turned(at(0, 0.34f, z * 0.36f), 1, z * -90); put(k); const float d[][2] = { { -0.02f, 0.15f }, { 0.05f, 0.145f }, { 0.08f, 0.10f }, { 0.08f, 0.001f } }; g_lathe(d, 4, 20, 0, true); home(); g_mat(CHROME, 0.9f, 0); bar(-0.05f, 0.34f, z * 0.44f, -0.15f, 0.82f, z * 0.47f, 0.013f); g_mat(0xFF5030, 0.2f, 1); g_sq(-0.15f, 0.84f, z * 0.47f, 0.04f, 0.04f, 0.04f, 1, 1, 8, 10); }
    g_mat(0x404850, 0.5f, 0); for (int i = 0; i < 5; i++) g_sq(0.325f, 0.15f, -0.14f + 0.07f * (float)i, 0.03f, 0.055f, 0.018f, 0.4f, 0.4f, 8, 10); g_mat(STEEL, 0.7f, 0); const float n[][2] = { { -0.06f, 0.13f }, { 0.06f, 0.12f } }; g_lathe(n, 2, 18, 1, true); g_mat(0x505860, 0.5f, 0); for (int i = 0; i < 4; i++) g_sq(-0.325f, 0.22f + 0.075f * (float)i, 0, 0.025f, 0.02f, 0.20f, 0.4f, 0.4f, 8, 12);
}
static void liz_paint(const float p[3], float u, float v) { (void)u; (void)v; if (p[1] < 0.18f) g_mat(0xC8C080, 0.3f, 0); else { float k = sinf(p[0] * 26) * sinf(p[2] * 26); g_mat(mix_rgb(D->body, D->dark, 0.22f + 0.28f * k), 0.45f, 0); } }
static void head_lizard(void)
{
    static const stn_t h[] = { { -0.36f, 0.30f, 0.10f, 0.12f, 0.12f, 2 }, { -0.22f, 0.31f, 0.26f, 0.22f, 0.20f, 2 }, { 0.0f, 0.31f, 0.33f, 0.26f, 0.23f, 2.1f }, { 0.22f, 0.27f, 0.27f, 0.20f, 0.18f, 2.3f }, { 0.46f, 0.22f, 0.20f, 0.13f, 0.12f, 2.5f }, { 0.62f, 0.20f, 0.11f, 0.08f, 0.08f, 2.3f }, { 0.68f, 0.20f, 0.03f, 0.03f, 0.03f, 2 } };
    g_paint(liz_paint); g_loft(h, 7, 5, 30, true, true); g_paint(NULL);
    SIDES(s) { float z = (float)s; g_mat(D->body, 0.4f, 0); g_sq(0.12f, 0.46f, z * 0.20f, 0.13f, 0.11f, 0.10f, 1, 1, 12, 16); g_mat(0xFFC020, 0.8f, 0.5f); g_sq(0.17f, 0.47f, z * 0.235f, 0.075f, 0.075f, 0.075f, 1, 1, 12, 14); g_mat(0x080808, 0.9f, 0); g_sq(0.215f, 0.475f, z * 0.268f, 0.022f, 0.055f, 0.045f, 1, 1, 8, 10); g_mat(0x101810, 0.3f, 0); g_sq(0.62f, 0.265f, z * 0.06f, 0.02f, 0.014f, 0.016f, 1, 1, 6, 8);
        for (int i = 0; i < 4; i++) { put(at(0.52f - 0.11f * (float)i, 0.165f, z * (0.155f + 0.03f * (float)i))); g_mat(0xF4F0DC, 0.5f, 0); const float t[][2] = { { 0.03f, 0.022f }, { -0.05f, 0.002f } }; g_lathe(t, 2, 6, 1, true); } home(); horn(-0.16f, 0.38f, z * 0.26f, -0.30f, 0.12f, z * 0.10f, 0.06f, 0.055f, 0xE8E0C0); }
    for (int i = 0; i < 5; i++) { float x = 0.12f - 0.12f * (float)i, b = 0.52f - (i > 2 ? 0.05f * (float)(i - 2) : 0), t = 0.24f - 0.02f * (float)(i > 1 ? (i - 1) * 2 : 0); const float p[][2] = { { x + 0.06f, b }, { x - 0.07f, b + t }, { x - 0.09f, b } }; g_mat(D->accent, 0.6f, 0.1f); g_plate(p, 3, -0.022f, 0.022f, 0.012f); }
}
static void mira_paint(const float p[3], float u, float v) { (void)u; (void)v; if (p[1] > 0.53f) g_mat(D->body, 0.9f, 0); else if (p[1] > 0.49f) g_mat(D->accent, 0.95f, 0); else g_mat(0xF4F0F0, 0.9f, 0); }
static void head_human(void)
{
    g_paint(mira_paint); g_sq(-0.01f, 0.31f, 0, 0.35f, 0.33f, 0.33f, 1, 1, 26, 34); g_paint(NULL); g_mat(0xF0A820, 1, 0.1f); g_sq(0.09f, 0.32f, 0, 0.275f, 0.15f, 0.29f, 0.8f, 0.9f, 18, 28); g_mat(D->body, 0.8f, 0); g_sq(0.17f, 0.10f, 0, 0.19f, 0.09f, 0.20f, 0.6f, 0.6f, 12, 20); g_mat(DARK, 0.6f, 0); g_sq(0.0f, 0.03f, 0, 0.27f, 0.05f, 0.26f, 0.8f, 1, 10, 24);
    SIDES(s) { const m4 k = turned(at(0.0f, 0.32f, (float)s * 0.31f), 1, (float)s * -90); put(k); g_mat(D->body, 0.8f, 0); const float d[][2] = { { -0.02f, 0.11f }, { 0.04f, 0.10f }, { 0.06f, 0.05f }, { 0.06f, 0.001f } }; g_lathe(d, 4, 18, 0, true); home(); }
    /* a braid out of the helmet */
    float p[10][3]; for (int i = 0; i < 10; i++) { float t = (float)i / 9.f; p[i][0] = -0.27f - 0.62f * t; p[i][1] = 0.14f - 0.06f * t + 0.10f * sinf(t * 5); p[i][2] = 0.05f * sinf(t * 7); } g_mat(0x5A2A18, 0.35f, 0); g_tube(p, 10, 0.085f, 0.03f, 10); for (int i = 1; i < 8; i += 2) { g_mat(0x74381E, 0.35f, 0); g_sq(p[i][0], p[i][1], p[i][2], 0.07f, 0.095f - 0.007f * (float)i, 0.095f - 0.007f * (float)i, 1, 1, 8, 12); } g_mat(D->accent, 0.7f, 0); g_sq(p[8][0], p[8][1], p[8][2], 0.03f, 0.055f, 0.055f, 1, 1, 8, 10);
}

/* ── the rest ── */
static void fan(int kind)
{
    float R = kind == 1 ? 0.46f : 0.54f, x = kind == 1 ? -1.72f : -1.45f, y = kind == 1 ? 0.12f : 0.42f; int n = kind == 1 ? 11 : 7; (void)x; (void)y;
    if (kind != 1 && kind != 3) return;
    for (int i = 0; i < n; i++) { m4 m = turned(m4_id(), 0, 360.f * (float)i / (float)n); m = turned(m, 1, 38); put(m); g_mat(kind == 1 ? 0xA8B0B8 : 0xFFFFFF, 0.85f, 0); const float b[][2] = { { -0.055f, 0.08f }, { 0.055f, 0.08f }, { 0.09f, R * 0.8f }, { 0.03f, R }, { -0.09f, R * 0.95f } }; g_plate(b, 5, -0.012f, 0.012f, 0.005f); }
    home(); g_mat(kind == 1 ? D->accent : 0xF0B020, 0.9f, 0); const float h[][2] = { { 0.14f, 0.001f }, { 0.08f, 0.09f }, { -0.06f, 0.12f }, { -0.16f, 0.07f }, { -0.20f, 0.001f } }; g_lathe(h, 5, 20, 0, true);
}
static void things(void)
{
    g_lod = 1; g_begin();                              /* a hoop: a tube of light held by a segmented ring */
    g_mat(0xFFFFFF, 0, 1); g_ring(5.5f, 0.20f, 40, 5, 0); g_m_hoop = g_end(); g_begin(); g_mat(0xFFFFFF, 0, 1); g_ring(5.5f, 0.20f, 24, 3, 0); g_m_hoop2 = g_end();
    g_lod = 0.45f; g_begin(); for (int i = 0; i < 12; i++) { float a0 = PI2 * ((float)i + 0.08f) / 12.f, a1 = PI2 * ((float)i + 0.92f) / 12.f; for (int w = 0; w < 2; w++) { float p[4][3]; for (int k = 0; k < 4; k++) { float a = lerpf(a0, a1, (float)k / 3.f); p[k][0] = w ? 0.34f : -0.34f; p[k][1] = 5.98f * sinf(a); p[k][2] = 5.98f * cosf(a); } g_mat(i % 3 ? 0x9098A4 : 0xE0E4EA, 0.85f, 0); g_tube(p, 4, 0.17f, 0.17f, 6); } float a = (a0 + a1) * 0.5f; g_mat(0x404854, 0.6f, 0); put(turned(at(0, 5.95f * sinf(a), 5.95f * cosf(a)), 0, -a * DEG)); g_sq(0, 0, 0.05f, 0.42f, 0.34f, 0.16f, 0.3f, 0.3f, 7, 12); g_mat(0xFFFFFF, 0, 1); g_sq(-0.36f, 0, 0.05f, 0.09f, 0.16f, 0.08f, 0.3f, 0.3f, 6, 10); home(); } g_m_vent = g_end();   /* the ring's frame: kept in g_m_vent's slot until vents get theirs */
    { mesh_t frame = g_m_vent; g_begin(); g_mat(0x59616C, 0.7f, 0); const float r[][2] = { { 0.0f, 3.3f }, { 0.35f, 3.1f }, { 0.45f, 2.8f }, { 0.40f, 2.55f }, { 0.02f, 2.45f } }; g_lathe(r, 5, 36, 1, true); g_mat(0x101418, 0.3f, 0); const float b[][2] = { { 0.02f, 2.45f }, { 0.01f, 0.001f } }; g_lathe(b, 2, 36, 1, true); for (int i = 0; i < 9; i++) { put(turned(turned(at(0, 0.18f, 0), 1, 40.f * (float)i), 0, 26)); g_mat(0xA8B4C0, 0.8f, 0); const float bl[][2] = { { 0.35f, -0.28f }, { 2.35f, -0.42f }, { 2.40f, 0.30f }, { 0.35f, 0.24f } }; g_slab(bl, 4, -0.02f, 0.02f, 0.01f); } home(); g_mat(0xFFC040, 0.6f, 0.5f); const float hub[][2] = { { 0.45f, 0.001f }, { 0.40f, 0.28f }, { 0.2f, 0.45f }, { 0.05f, 0.5f } }; g_lathe(hub, 4, 20, 1, true); for (int i = 0; i < 12; i++) { float a = PI2 * (float)i / 12.f; g_mat(i & 1 ? 0xFFD040 : 0x181818, 0.4f, i & 1 ? 0.7f : 0); g_sq(2.95f * cosf(a), 0.42f, 2.95f * sinf(a), 0.22f, 0.07f, 0.22f, 0.6f, 0.6f, 6, 10); } g_m_vent = g_end(); g_m_frame = frame; }
    g_lod = 1; g_begin(); g_mat(0xFFFFFF, 1, 0.25f); const float gem[][2] = { { -1.35f, 0.001f }, { -0.35f, 0.85f }, { 0.35f, 0.85f }, { 1.35f, 0.001f } }; g_gem(gem, 4, 6); g_m_gem = g_end();
    g_lod = 0.55f; g_begin(); g_mat(0x30343C, 0.8f, 0); g_sq(0, 0, 0, 0.75f, 0.75f, 0.75f, 1, 1, 16, 22); for (int k = 0; k < 3; k++) { g_mat(0xFF3020, 0.2f, 1); g_ring(0.755f, 0.045f, 30, 6, k); } for (int i = 0; i < 14; i++) { static const float d[14][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { .577f, .577f, .577f }, { -.577f, .577f, .577f }, { .577f, -.577f, .577f }, { .577f, .577f, -.577f }, { -.577f, -.577f, .577f }, { -.577f, .577f, -.577f }, { .577f, -.577f, -.577f }, { -.577f, -.577f, -.577f } }; const float p[2][3] = { { d[i][0] * 0.7f, d[i][1] * 0.7f, d[i][2] * 0.7f }, { d[i][0] * 1.15f, d[i][1] * 1.15f, d[i][2] * 1.15f } }; g_mat(CHROME, 0.9f, 0); g_tube(p, 2, 0.13f, 0.02f, 8); } g_m_mine = g_end();
    g_begin(); static const stn_t mis[] = { { 0.85f, 0, 0.01f, 0.01f, 0.01f, 2 }, { 0.60f, 0, 0.15f, 0.15f, 0.15f, 2 }, { 0.20f, 0, 0.20f, 0.20f, 0.20f, 2 }, { -0.50f, 0, 0.19f, 0.19f, 0.19f, 2 }, { -0.70f, 0, 0.13f, 0.13f, 0.13f, 2 } }; g_mat(0xE8F4F8, 0.8f, 0); g_loft(mis, 5, 4, 16, true, true); g_mat(0x20E0FF, 0.2f, 1); put(at(0.35f, 0, 0)); g_ring(0.20f, 0.035f, 20, 6, 0); for (int i = 0; i < 4; i++) { put(turned(m4_id(), 0, 90.f * (float)i)); g_mat(0x2090C0, 0.7f, 0); const float f[][2] = { { -0.2f, 0.15f }, { -0.75f, 0.52f }, { -0.85f, 0.5f }, { -0.65f, 0.12f } }; g_plate(f, 4, -0.018f, 0.018f, 0.008f); } home(); g_m_seeker = g_end();
    /* half a blast door: its edge at z = 0, going to +z */
    g_begin(); { const float y1 = TUN_H; g_mat(0x707884, 0.6f, 0); const float o[][2] = { { -0.45f, 0 }, { 0.45f, 0 }, { 0.45f, 14.2f }, { -0.45f, 14.2f } }; g_slab(o, 4, 0, y1, 0.12f); for (int i = 0; i < 9; i++) { float y = 0.4f + 2.05f * (float)i; g_mat(i & 1 ? 0xF0B818 : 0x181A1E, 0.45f, i & 1 ? 0.12f : 0); const float q[4][2] = { { 0.02f, 0 }, { 1.3f, 0.75f }, { 1.3f, 2.8f }, { 0.02f, 2.05f } }; float v[4][3]; for (int s = -1; s <= 1; s += 2) { for (int k = 0; k < 4; k++) { v[k][0] = 0.46f * (float)s; v[k][1] = fminf(y1, y - 0.7f + q[k][1]); v[k][2] = q[k][0]; } float g[12]; memcpy(g, v[0], 12); memcpy(g + 3, v[1], 12); memcpy(g + 6, v[3], 12); memcpy(g + 9, v[2], 12); const float in[3] = { 0, y, 0.6f }; g_grid(1, 1, g, in); } }
        for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) { g_mat(0x555D68, 0.65f, 0); g_sq(0, 3.2f + 6.2f * (float)i, 3.6f + 4.0f * (float)j, 0.62f, 2.7f, 1.75f, 0.12f, 0.12f, 10, 16); g_mat(0x89929E, 0.8f, 0); g_sq(0, 3.2f + 6.2f * (float)i, 3.6f + 4.0f * (float)j, 0.72f, 1.9f, 0.16f, 0.3f, 0.3f, 8, 10); } g_mat(0xFF4020, 0.2f, 1); g_sq(0, 9.3f, 1.55f, 0.56f, 7.5f, 0.07f, 0.2f, 0.4f, 8, 8); } g_m_door = g_end();
    /* where a laser comes out: looks to +z */
    g_lod = 0.4f; g_begin(); g_mat(0x505864, 0.7f, 0); g_sq(0, 0, -0.9f, 0.9f, 0.95f, 1.1f, 0.3f, 0.3f, 12, 20); g_mat(0xF0B818, 0.5f, 0); g_sq(0, 0.98f, -0.8f, 0.7f, 0.08f, 0.8f, 0.3f, 0.3f, 8, 16); g_sq(0, -0.98f, -0.8f, 0.7f, 0.08f, 0.8f, 0.3f, 0.3f, 8, 16); { m4 m = turned(at(0, 0, 0.1f), 1, -90); put(m); g_mat(CHROME, 0.95f, 0); const float l[][2] = { { -0.3f, 0.62f }, { 0.25f, 0.55f }, { 0.55f, 0.36f }, { 0.60f, 0.24f } }; g_lathe(l, 4, 24, 0, true); g_mat(0xFF2030, 0.2f, 1); const float c[][2] = { { 0.60f, 0.24f }, { 0.52f, 0.001f } }; g_lathe(c, 2, 24, 0, true); home(); } g_m_emit = g_end(); g_lod = 0.5f;
    /* the start: two towers and a beam over the canyon's 60 m; drawn stretched to the walls */
    g_begin(); SIDES(s) { float z = 25.f * (float)s; for (int i = 0; i < 4; i++) { float dx = i & 1 ? 1.2f : -1.2f, dz = i & 2 ? 1.2f : -1.2f; g_mat(0xD8DCE2, 0.6f, 0); bar(dx, 0, z + dz, dx * 0.7f, 27.f, z + dz * 0.7f, 0.22f); } for (int k = 0; k < 9; k++) { float y = 3.f * (float)k + 0.6f; g_mat(0x8A929C, 0.6f, 0); bar(-1.15f, y, z - 1.15f, 1.1f, y + 2.6f, z - 1.05f, 0.10f); bar(-1.15f, y, z + 1.15f, 1.1f, y + 2.6f, z + 1.05f, 0.10f); bar(-1.15f, y, z + 1.15f, -1.05f, y + 2.6f, z - 1.1f, 0.10f); } g_mat(0x30E8FF, 0, 1); bar(-1.3f, 1, z, -1.0f, 25.5f, z, 0.14f); g_mat(0x404854, 0.6f, 0); g_sq(0, 0.5f, z, 2.4f, 0.7f, 2.4f, 0.2f, 0.2f, 8, 16); }
    g_mat(0x2A303A, 0.6f, 0); g_sq(0, 27.f, 0, 0.9f, 2.3f, 27.f, 0.12f, 0.12f, 8, 16);
    for (int j = 0; j < 40; j++) for (int i = 0; i < 2; i++) { bool w = (i + j) & 1; g_mat(w ? 0xF4F4F4 : 0x101216, 0.4f, w ? 0.25f : 0); float z0 = -20.f + (float)j, y0 = 25.6f + 1.4f * (float)i; for (int f = -1; f <= 1; f += 2) { float g[12] = { 0.92f * (float)f, y0, z0, 0.92f * (float)f, y0, z0 + 1, 0.92f * (float)f, y0 + 1.4f, z0, 0.92f * (float)f, y0 + 1.4f, z0 + 1 }; const float in[3] = { 0, y0, z0 }; g_grid(1, 1, g, in); } }
    g_m_gantry = g_end();
    g_lod = 1; g_begin(); g_sq(0, 0, 0, 1, 1, 1, 1, 1, 12, 18); g_m_ball = g_end();
    g_begin(); g_mat(0x20262E, 0.35f, 0); const float pd[][2] = { { -1.2f, 4.2f }, { -0.72f, 4.6f }, { -0.60f, 4.45f }, { -0.60f, 3.9f } }; g_lathe(pd, 4, 64, 1, false); g_mat(0x30D8FF, 0, 1); const float pl[][2] = { { -0.60f, 3.9f }, { -0.60f, 3.78f } }; g_lathe(pl, 2, 64, 1, false); g_mat(0x343C48, 0.45f, 0); const float pt[][2] = { { -0.60f, 3.78f }, { -0.60f, 2.6f }, { -0.58f, 2.55f }, { -0.58f, 0.001f } }; g_lathe(pt, 4, 64, 1, false); for (int i = 0; i < 24; i++) { put(turned(at(0, -0.57f, 0), 1, 15.f * (float)i)); g_mat(i % 6 ? 0x5A6676 : 0xFFC030, 0.4f, i % 6 ? 0 : 0.6f); const float tk[][2] = { { 3.0f, -0.05f }, { 3.6f, -0.05f }, { 3.6f, 0.05f }, { 3.0f, 0.05f } }; g_slab(tk, 4, -0.03f, 0.0f, 0.004f); } home(); g_m_pad = g_end();
    g_begin(); static const float cr[7][5] = { { 0, 0, 4.2f, 0, 0.62f }, { 0.9f, 0.3f, 2.8f, 24, 0.46f }, { -0.8f, 0.5f, 2.4f, -22, 0.44f }, { 0.2f, -0.9f, 2.0f, 12, 0.40f }, { -0.4f, 1.0f, 1.7f, -30, 0.34f }, { 1.4f, -0.5f, 1.4f, 38, 0.30f }, { -1.3f, -0.4f, 1.5f, -36, 0.30f } }; for (int i = 0; i < 7; i++) { put(turned(turned(at(cr[i][0], -0.3f, cr[i][1]), 2, -cr[i][3]), 0, cr[i][1] * 14)); g_mat(0xFFFFFF, 1, 0.5f); const float g[][2] = { { 0, cr[i][4] * 0.8f }, { cr[i][2] * 0.75f, cr[i][4] }, { cr[i][2], 0.001f } }; float q[7][2]; (void)q; for (int k = 0; k < 2; k++) for (int j = 0; j < 6; j++) { float a = PI2 * (float)j / 6.f, b = PI2 * (float)(j + 1) / 6.f, f[12] = { g[k][1] * cosf(a), g[k][0], g[k][1] * sinf(a), g[k][1] * cosf(b), g[k][0], g[k][1] * sinf(b), g[k + 1][1] * cosf(a), g[k + 1][0], g[k + 1][1] * sinf(a), g[k + 1][1] * cosf(b), g[k + 1][0], g[k + 1][1] * sinf(b) }; const float in[3] = { 0, g[k][0], 0 }; g_mat(k ? 0xFFFFFF : j & 1 ? 0xD8D8E8 : 0xB8B8D0, 1, k ? 0.7f : 0.35f); g_grid(1, 1, f, in); } } home(); g_m_cryst = g_end();
}
void models_make(void)
{
    static void (*const body[MAX_KARTS])(void) = { skyfox, tincan, scaleback, sundart }, (*const head[MAX_KARTS])(void) = { head_fox, head_robot, head_lizard, head_human }; static const float lod[3] = { 0.80f, 0.44f, 0.18f };
    for (int k = 0; k < MAX_KARTS; k++) {
        D = &k_drivers[k];
        static const float least[3] = { 0, 0.09f, 0.42f }; for (int l = 0; l < 3; l++) { g_lod = lod[l]; g_min = least[l]; g_begin(); body[k](); if (!l) g_footprint(g_shadow[k], SHN, SHH); g_km[k].body[l] = g_end(); if (!l) g_km[k].tris = g_count(); }
        for (int l = 0; l < 2; l++) { g_lod = l ? 0.30f : 0.50f; g_min = l ? 0.16f : 0; g_begin(); head[k](); g_km[k].head[l] = g_end(); if (!l) g_km[k].tris += g_count(); }
        g_lod = 0.6f; g_min = 0; g_begin(); fan(k); g_lod = 1; g_km[k].fan = g_end();
        g_begin(); { enum { FS = 9 }; float p[7][FS + 1][3]; static const float pr[7][2] = { { 0, 0.80f }, { -0.06f, 0.95f }, { -0.18f, 0.88f }, { -0.36f, 0.66f }, { -0.58f, 0.40f }, { -0.80f, 0.17f }, { -1, 0.001f } }; for (int i = 0; i < 7; i++) for (int j = 0; j <= FS; j++) { float a = PI2 * (float)j / FS; p[i][j][0] = pr[i][0]; p[i][j][1] = pr[i][1] * sinf(a); p[i][j][2] = pr[i][1] * cosf(a); } for (int i = 0; i < 6; i++) { float q = 1.f - (float)i / 6.f; g_mat(shade_rgb(0xFFFFFF, q * q), 0, 1); const float in[3] = { -0.4f, 0, 0 }; g_grid(1, FS, p[i][0], in); } } g_km[k].flame = g_end();
        papp_log("spacekarting: %s: %d triangles\n", D->kart, g_km[k].tris);
    }
    things();
    const mesh_t *const m[] = { &g_km[0].body[0], &g_km[0].body[1], &g_km[0].body[2], &g_km[0].head[0], &g_km[0].head[1], &g_km[1].fan, &g_km[0].flame, &g_m_hoop, &g_m_frame, &g_m_gem, &g_m_vent, &g_m_door, &g_m_emit, &g_m_gantry, &g_m_ball, &g_m_cryst, &g_m_mine, &g_m_seeker }; char l[200]; int n = 0; for (size_t i = 0; i < sizeof m / sizeof *m; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %d", m[i]->ni / 3); papp_log("spacekarting: triangles of the models:%s\n", l);
}
void models_free(void)
{
    for (int k = 0; k < MAX_KARTS; k++) { for (int l = 0; l < 3; l++) gl_mesh_free(&g_km[k].body[l]); for (int l = 0; l < 2; l++) gl_mesh_free(&g_km[k].head[l]); gl_mesh_free(&g_km[k].fan); gl_mesh_free(&g_km[k].flame); }
    mesh_t *const m[] = { &g_m_hoop, &g_m_gem, &g_m_frame, &g_m_mine, &g_m_seeker, &g_m_door, &g_m_emit, &g_m_vent, &g_m_gantry, &g_m_ball, &g_m_cryst, &g_m_pad }; for (size_t i = 0; i < sizeof m / sizeof *m; i++) gl_mesh_free(m[i]);
}
