/* Dustline HD: the car. A body of some seventy cross-sections, wheel arches cut into it, and one picture with all its paint. Metres, x forward, z to the right. */
#include "dl.h"
#include <stdlib.h>

mesh_t g_m_car[3], g_m_wheel[2];
#define AXF (CAR_A + 0.1f)
#define AXR (-CAR_B)
#define ARCH 0.425f
#define SILL 0.235f
const float k_lamp[4][3] = { { 2.27f, 0.665f, -0.45f }, { 2.29f, 0.665f, -0.16f }, { 2.29f, 0.665f, 0.16f }, { 2.27f, 0.665f, 0.45f } }, k_head[2][3] = { { 2.10f, 0.62f, -0.70f }, { 2.10f, 0.62f, 0.70f } }, k_tail[2][3] = { { -2.07f, 0.74f, -0.66f }, { -2.07f, 0.74f, 0.66f } }, k_pipe[3] = { -2.18f, 0.29f, 0.48f };

/* ── the shape ── */
static float curve1(const float (*p)[2], int n, float x) { if (x <= p[0][0]) return p[0][1]; for (int i = 1; i < n; i++) if (x < p[i][0]) return lerpf(p[i - 1][1], p[i][1], (x - p[i - 1][0]) / (p[i][0] - p[i - 1][0])); return p[n - 1][1]; }
static float top_y(float x) { static const float p[][2] = { { -2.12f, 0.80f }, { -2.02f, 0.915f }, { -1.60f, 0.945f }, { 0.60f, 0.925f }, { 1.30f, 0.875f }, { 1.80f, 0.800f }, { 2.08f, 0.715f }, { 2.24f, 0.560f } }; return curve1(p, 8, x); }
static float half_w(float x) { float k = 1; if (x > 1.45f) k = powf(1 - powf((x - 1.45f) / 0.88f, 4.6f), 0.42f); else if (x < -1.55f) k = powf(1 - powf((-1.55f - x) / 0.64f, 4.f), 0.36f); return 0.885f * k; }
static float roof_y(float x) { static const float p[][2] = { { -1.98f, 0.935f }, { -1.50f, 1.285f }, { -1.36f, 1.335f }, { -0.30f, 1.385f }, { 0.20f, 1.375f }, { 0.46f, 1.320f }, { 1.36f, 0.865f } }; return curve1(p, 7, x); }
static float cabin_w(float x, float y) { float t = clampf((y - 0.86f) / 0.50f, 0, 1); return lerpf(0.80f, 0.60f, t) - 0.05f * stepf(0.6f, 1.36f, x) - 0.06f * stepf(-1.2f, -1.98f, x); }

/* ── where on the picture ── */
enum { F_LEFT, F_RIGHT, F_TOP, F_FRONT, F_REAR }; static int s_face; static bool s_cab;
#define PXS 225.f
#define PXT 180.f
#define PXE 115.f
static void car_uv(const float p[3], const float n[3], float t[2])
{
    float x, y; (void)n; switch (s_face) {
    case F_LEFT: x = (p[0] + 2.2f) * PXS + 8; y = (1.44f - p[1]) * PXS + 3; break;
    case F_RIGHT: x = (2.36f - p[0]) * PXS + 0; y = (1.44f - p[1]) * PXS + 332; break;
    case F_TOP: x = (p[0] + 2.2f) * PXT; y = (p[2] + 0.9f) * PXT + 666; break;
    case F_FRONT: x = 796 + (0.94f - p[2]) * PXE; y = (1.44f - p[1]) * PXE + 664; break;
    default: x = 796 + (p[2] + 0.94f) * PXE; y = (1.44f - p[1]) * PXE + 830; }
    t[0] = x / 1024.f; t[1] = y / 1024.f;
}
static int s_nv, s_ns;
static void body_face(const float c[3], float u, float v)
{
    int j = (int)(v * (float)s_nv); (void)u; bool side = j < s_ns || j >= s_nv - s_ns; g_mat(0xFFFFFF, 0.95f, 0);
    s_face = s_cab ? (side ? (c[2] > 0 ? F_RIGHT : F_LEFT) : F_TOP) : c[0] > 2.07f ? F_FRONT : c[0] < -2.035f ? F_REAR : side ? (c[2] > 0 ? F_RIGHT : F_LEFT) : F_TOP;
}
static void body(float step, int ns, int nt)
{
    static float P[90 * 40 * 3]; static float xs[90]; int nx = 0; s_nv = 2 * (ns + nt); s_ns = ns; s_cab = false; int w = s_nv + 1;
    for (float x = -2.12f; x < 2.235f && nx < 80; x += (fabsf(x) > 1.9f ? step * 0.6f : step)) xs[nx++] = x; xs[nx++] = 2.24f;
    for (int i = 0; i < nx; i++) {
        float x = xs[i], yb = SILL + 0.09f * stepf(-1.75f, -2.12f, x), top = top_y(x), ys = top - 0.075f, hw = half_w(x), arch = 0;
        for (int a = 0; a < 2; a++) { float d = x - (a ? AXR : AXF); if (fabsf(d) < ARCH) yb = fmaxf(yb, WHEEL_R + sqrtf(ARCH * ARCH - d * d)); arch = fmaxf(arch, stepf(0.72f, 0.40f, fabsf(d))); }
        for (int j = 0; j <= s_nv; j++) {
            int q = j <= s_nv / 2 ? j : s_nv - j; float s = j <= s_nv / 2 ? 1.f : -1.f, y, z; if (q <= ns) { float t = (float)q / (float)ns; y = lerpf(yb, ys, t); z = hw * (1 - 0.055f * powf(clampf((0.62f - y) / 0.38f, 0, 1), 2) - 0.03f * clampf((y - 0.62f) / 0.28f, 0, 1)) + 0.045f * arch * stepf(0.96f, 0.72f, y) + 0.010f * stepf(0.03f, 0, fabsf(y - 0.56f)); }
            else { float a = (float)(q - ns) / (float)nt * PI_F * 0.5f, c = powf(cosf(a) + 1e-6f, 0.36f), z0 = hw * 0.97f; z = z0 * c; y = ys + (top - ys) * powf(sinf(a), 0.62f); if (q == ns + nt) z = 0; }
            float *o = P + 3 * (i * w + j); o[0] = x; o[1] = y; o[2] = z * s;
        }
    }
    const float in[3] = { 0, 0.5f, 0 }; g_skin(car_uv); g_paint(body_face); g_grid(nx - 1, s_nv, P, in);
    /* the flat ends */
    for (int e = 0; e < 2; e++) { static float q[2 * 40 * 3]; const float *r = P + 3 * (e ? nx - 1 : 0) * w; for (int j = 0; j <= s_nv; j++) { memcpy(q + 3 * j, r + 3 * j, 12); q[3 * (w + j)] = r[0] + (e ? 0.02f : -0.015f); q[3 * (w + j) + 1] = e ? 0.42f : 0.5f; q[3 * (w + j) + 2] = r[3 * j + 2] * 0.3f; } const float m[3] = { e ? 1.5f : -1.5f, 0.5f, 0 }; g_grid(1, s_nv, q, m); }
    g_paint(NULL); g_skin(NULL);
}
static void cabin(float step, int ns, int nt)
{
    static float P[80 * 40 * 3]; int nx = (int)(3.34f / step) + 1; s_nv = 2 * (ns + nt); s_ns = ns; s_cab = true; int w = s_nv + 1;
    for (int i = 0; i <= nx; i++) { float x = lerpf(-1.98f, 1.36f, (float)i / (float)nx), r = roof_y(x), y0 = top_y(x) - 0.06f, ys = fmaxf(y0, r - 0.075f); for (int j = 0; j <= s_nv; j++) { int q = j <= s_nv / 2 ? j : s_nv - j; float s = j <= s_nv / 2 ? 1.f : -1.f, y, z; if (q <= ns) { y = lerpf(y0, ys, (float)q / (float)ns); z = cabin_w(x, y); } else { float a = (float)(q - ns) / (float)nt * PI_F * 0.5f; z = q == ns + nt ? 0 : cabin_w(x, ys) * powf(cosf(a), 0.42f); y = ys + (r - ys) * powf(sinf(a), 0.7f); } float *o = P + 3 * (i * w + j); o[0] = x; o[1] = y; o[2] = z * s; } }
    const float in[3] = { -0.2f, 0.9f, 0 }; g_skin(car_uv); g_paint(body_face); g_grid(nx, s_nv, P, in); g_paint(NULL); g_skin(NULL);
}
static void box(float x0, float y0, float z0, float x1, float y1, float z1, float round) { g_sq((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f, (z1 - z0) * 0.5f, round, round, 6, 12); }
static void car(int l)
{
    static const float st[3] = { 0.055f, 0.095f, 0.22f }; static const int ns[3] = { 8, 6, 3 }, nt[3] = { 6, 4, 2 }; g_lod = l == 0 ? 1.f : l == 1 ? 0.62f : 0.35f; g_min = l == 0 ? 0 : l == 1 ? 0.06f : 0.3f; g_begin(); body(st[l], ns[l], nt[l]); cabin(st[l], ns[l] - 2 + (l == 2), nt[l]);
    /* below: a dark floor, and the insides of the arches */
    g_mat(0x141519, 0.05f, 0); box(-2.02f, 0.20f, -0.56f, 2.08f, 0.55f, 0.56f, 0.15f); box(-1.95f, 0.45f, -0.57f, 1.80f, 0.79f, 0.57f, 0.12f); box(-0.90f, 0.205f, -0.84f, 0.80f, 0.40f, 0.84f, 0.15f);
    for (int a = 0; a < 2; a++) for (int s = -1; s <= 1; s += 2) { enum { N = 14 }; float p[2 * (N + 1) * 3], x = a ? AXR : AXF; for (int k = 0; k <= N; k++) for (int e = 0; e < 2; e++) { float b = PI_F * (float)k / N, *o = p + 3 * (e * (N + 1) + k); o[0] = x + (ARCH + 0.015f) * cosf(b); o[1] = WHEEL_R + (ARCH + 0.015f) * sinf(b); o[2] = (e ? 0.90f : 0.50f) * (float)s; } const float in[3] = { x, 90, 0.7f * (float)s }; g_grid(1, N, p, in); }
    /* flares: a dark lip round each arch */
    for (int a = 0; a < 2; a++) for (int s = -1; s <= 1; s += 2) { float p[13][3], x = a ? AXR : AXF; for (int k = 0; k < 13; k++) { float b = PI_F * (-0.05f + 1.10f * (float)k / 12.f), y = WHEEL_R + (ARCH + 0.012f) * sinf(b); p[k][0] = x + (ARCH + 0.012f) * cosf(b); p[k][1] = y; p[k][2] = (float)s * (half_w(clampf(p[k][0], -1.7f, 1.6f)) + 0.028f + 0.014f * sinf(clampf(b, 0, PI_F))); } g_mat(0x202228, 0.25f, 0); g_tube(p, 13, 0.030f, 0.030f, 7); }
    g_mat(0x1A1C21, 0.35f, 0); for (int s = -1; s <= 1; s += 2) box(-0.88f, 0.215f, 0.80f * (float)s - 0.06f, 0.78f, 0.275f, 0.80f * (float)s + 0.06f, 0.4f);      /* sills */
    { const float o[8][2] = { { 1.75f, -0.80f }, { 2.10f, -0.76f }, { 2.25f, -0.62f }, { 2.29f, 0 }, { 2.25f, 0.62f }, { 2.10f, 0.76f }, { 1.75f, 0.80f }, { 1.7f, 0 } }; g_mat(0x121316, 0.04f, 0); g_slab(o, 8, 0.215f, 0.262f, 0.012f); }
    /* wing: a blade, a lip on it, end plates, struts */
    g_mat(0xC81E28, 0.8f, 0); g_sq(-1.885f, 1.455f, 0, 0.215f, 0.020f, 0.80f, 0.5f, 0.25f, 5, 16); g_mat(0xF2F2F0, 0.7f, 0); g_sq(-2.075f, 1.495f, 0, 0.022f, 0.045f, 0.80f, 0.4f, 0.4f, 4, 8);
    for (int s = -1; s <= 1; s += 2) { const float o[6][2] = { { -2.16f, 1.36f }, { -2.16f, 1.56f }, { -2.06f, 1.575f }, { -1.68f, 1.51f }, { -1.63f, 1.43f }, { -1.72f, 1.37f } }; float z = 0.81f * (float)s; g_mat(0xF6BE1C, 0.75f, 0); g_plate(o, 6, z - 0.012f, z + 0.012f, 0.005f); const float t[4][2] = { { -1.99f, 0.92f }, { -1.80f, 0.98f }, { -1.80f, 1.45f }, { -1.96f, 1.45f } }; z = 0.46f * (float)s; g_mat(0x24262C, 0.5f, 0); g_plate(t, 4, z - 0.014f, z + 0.014f, 0.004f); }
    /* scoop on the roof, vents in the bonnet, mirrors, aerial */
    g_mat(0xF2F2F0, 0.7f, 0); g_sq(0.18f, 1.40f, 0, 0.26f, 0.055f, 0.20f, 0.6f, 0.4f, 6, 12); g_mat(0x0C0D10, 0.1f, 0); g_sq(0.415f, 1.405f, 0, 0.04f, 0.034f, 0.155f, 0.4f, 0.4f, 4, 8);
    for (int s = -1; s <= 1; s += 2) {
        float z = (float)s; g_mat(0xC81E28, 0.8f, 0); g_sq(0.86f, 1.02f, 0.93f * z, 0.055f, 0.060f, 0.105f, 0.6f, 0.5f, 6, 10); g_mat(0xA8C0D8, 1, 0); g_sq(0.806f, 1.02f, 0.93f * z, 0.008f, 0.046f, 0.088f, 0.5f, 0.5f, 4, 8); g_mat(0x24262C, 0.3f, 0); const float arm[2][3] = { { 0.88f, 0.96f, 0.76f * z }, { 0.87f, 1.00f, 0.86f * z } }; g_tube(arm, 2, 0.018f, 0.018f, 5);
        for (int k = 0; k < 3; k++) { g_mat(0x101114, 0.1f, 0); g_sq(1.52f + 0.09f * (float)k, top_y(1.52f + 0.09f * (float)k) + 0.000f, 0.42f * z, 0.030f, 0.012f, 0.15f, 0.5f, 0.4f, 4, 8); }
        /* mud flaps */
        g_mat(0xB81820, 0.15f, 0); box(-1.835f, 0.085f, 0.60f * z - 0.0f * z, -1.815f, 0.43f, 0.90f * z, 0.2f); g_mat(0x202126, 0.1f, 0); box(0.735f, 0.10f, 0.62f * z, 0.755f, 0.36f, 0.90f * z, 0.2f);
        /* head and tail lamps */
        g_mat(0xE8F0F8, 1, 0.35f); g_sq(k_head[s > 0][0] - 0.055f, k_head[s > 0][1] + 0.01f, k_head[s > 0][2], 0.085f, 0.058f, 0.115f, 0.7f, 0.7f, 8, 12); g_mat(0xFF1810, 0.8f, 0.45f); g_sq(k_tail[s > 0][0] + 0.02f, k_tail[s > 0][1], k_tail[s > 0][2], 0.05f, 0.075f, 0.13f, 0.5f, 0.6f, 6, 12); g_mat(0xFFA020, 0.8f, 0.25f); g_sq(k_tail[s > 0][0] + 0.02f, k_tail[s > 0][1] - 0.10f, k_tail[s > 0][2], 0.045f, 0.022f, 0.12f, 0.5f, 0.6f, 4, 10);
    }
    { const float a[2][3] = { { -0.55f, 1.37f, 0.25f }, { -0.80f, 1.80f, 0.25f } }; g_mat(0x101114, 0.2f, 0); g_tube(a, 2, 0.007f, 0.004f, 4); }
    /* four lamps on the nose, on a bar */
    g_mat(0x1C1E24, 0.4f, 0); box(2.13f, 0.545f, -0.58f, 2.18f, 0.575f, 0.58f, 0.4f); for (int i = 0; i < 4; i++) { const float *q = k_lamp[i]; m4 m = m4_move(q[0] - 0.10f, q[1], q[2]); g_xf(&m); const float b[5][2] = { { -0.02f, 0 }, { -0.02f, 0.05f }, { 0.04f, 0.112f }, { 0.095f, 0.122f }, { 0.105f, 0.112f } }, g[3][2] = { { 0.098f, 0.112f }, { 0.112f, 0.07f }, { 0.118f, 0 } }; g_mat(0xF6BE1C, 0.7f, 0); g_lathe(b, 5, 18, 0, true); g_mat(0xFFF6D8, 0.9f, 0.38f); g_lathe(g, 3, 18, 0, true); g_xf(NULL); }
    { m4 m = m4_move(k_pipe[0], k_pipe[1], k_pipe[2]); g_xf(&m); const float p[4][2] = { { 0.18f, 0.045f }, { 0, 0.047f }, { 0.002f, 0.036f }, { 0.12f, 0.034f } }; g_mat(0x9A9CA4, 0.9f, 0); g_lathe(p, 4, 14, 0, false); g_xf(NULL); g_mat(0xD8D8D8, 0.8f, 0); box(-2.165f, 0.40f, 0.40f, -2.12f, 0.43f, 0.56f, 0.3f); g_mat(0xD02028, 0.6f, 0); g_ring(0.045f, 0.012f, 10, 5, 0); }
    g_m_car[l] = g_end(); papp_log("dustline_hd: car %d: %d triangles\n", l, g_count()); g_lod = 1; g_min = 0;
}
static void wheel(int l)
{
    g_lod = l ? 0.55f : 1.f; g_begin(); m4 m = m4_rot(1, -PI_F / 2); g_xf(&m);
    static const float ty[10][2] = { { -0.10f, 0.205f }, { -0.112f, 0.235f }, { -0.116f, 0.275f }, { -0.106f, 0.312f }, { -0.085f, 0.329f }, { 0.085f, 0.329f }, { 0.106f, 0.312f }, { 0.116f, 0.275f }, { 0.112f, 0.235f }, { 0.10f, 0.205f } }; g_mat(0x1D1E21, 0.06f, 0); g_lathe(ty, 10, 30, 0, true);
    if (!l) { g_mat(0x2A2B2F, 0.03f, 0); for (int k = 0; k < 30; k++) for (int s = -1; s <= 1; s++) { float a = PI2 * ((float)k + (s ? 0 : 0.5f)) / 30.f; m4 r = m4_rot(0, a), t = m4_move(0.055f * (float)s, 0.329f, 0), q = m4_mul(&r, &t); q = m4_mul(&m, &q); g_xf(&q); g_sq(0, 0, 0, 0.022f, 0.006f, 0.020f, 0.3f, 0.3f, 4, 4); } g_xf(&m); }
    static const float rim[7][2] = { { 0.098f, 0.208f }, { 0.108f, 0.212f }, { 0.110f, 0.203f }, { 0.092f, 0.194f }, { 0.03f, 0.186f }, { -0.06f, 0.182f }, { -0.09f, 0.20f } }; g_mat(0xD8A028, 0.9f, 0); g_lathe(rim, 7, 28, 0, false);
    static const float bk[2][2] = { { -0.055f, 0.185f }, { -0.055f, 0.f } }, ds[3][2] = { { -0.03f, 0.f }, { -0.03f, 0.145f }, { -0.045f, 0.15f } }; g_mat(0x101114, 0, 0); { float P[2 * 21 * 3]; for (int j = 0; j <= 20; j++) { float a = PI2 * (float)j / 20.f; P[3 * j] = P[63 + 3 * j] = bk[0][0]; P[3 * j + 1] = bk[0][1] * sinf(a); P[3 * j + 2] = bk[0][1] * cosf(a); P[63 + 3 * j + 1] = P[63 + 3 * j + 2] = 0; } const float in[3] = { -9, 0, 0 }; g_grid(1, 20, P, in); g_mat(0x9498A0, 0.8f, 0); for (int j = 0; j <= 20; j++) { P[3 * j] = P[63 + 3 * j] = ds[0][0]; P[3 * j + 1] *= 0.78f; P[3 * j + 2] *= 0.78f; } g_grid(1, 20, P, in); for (int j = 0; j <= 20; j++) { P[3 * j] = P[63 + 3 * j] = -0.10f; P[3 * j + 1] *= 1.4f; P[3 * j + 2] *= 1.4f; } const float ou[3] = { 9, 0, 0 }; g_mat(0x141519, 0.05f, 0); g_grid(1, 20, P, ou); }
    for (int k = 0; k < 6; k++) for (int s = -1; s <= 1; s += 2) { float a = PI2 * (float)k / 6.f, b = a + 0.17f * (float)s; const float p[3][3] = { { 0.060f, 0.040f * sinf(a), 0.040f * cosf(a) }, { 0.072f, 0.12f * sinf(a + 0.10f * (float)s), 0.12f * cosf(a + 0.10f * (float)s) }, { 0.090f, 0.198f * sinf(b), 0.198f * cosf(b) } }; g_mat(0xE0AA30, 0.9f, 0); g_tube(p, 3, 0.017f, 0.014f, 5); }
    static const float hub[4][2] = { { 0.02f, 0.058f }, { 0.070f, 0.055f }, { 0.080f, 0.040f }, { 0.082f, 0.f } }; g_mat(0xE0AA30, 0.9f, 0); g_lathe(hub, 4, 14, 0, true); g_mat(0x202228, 0.5f, 0); g_sq(0.084f, 0, 0, 0.006f, 0.024f, 0.024f, 1, 1, 4, 8);
    g_m_wheel[l] = g_end(); g_lod = 1;
}
void car_make(void) { for (int l = 0; l < 3; l++) car(l); for (int l = 0; l < 2; l++) wheel(l); }

/* ── the paint ── */
#define RED 0xC81E28
#define WHT 0xF2F2F0
#define YEL 0xF6BE1C
#define DRK 0x16181C
static float s_gloss; static uint32_t s_col;
static void lay(uint32_t c, float g, float a) { if (a <= 0) return; if (a > 1) a = 1; s_col = mix_rgb(s_col, c, a); s_gloss = lerpf(s_gloss, g, a); }
static float in01(float a, float b, float x) { const float e = 0.004f; return clampf((x - a) / e + 0.5f, 0, 1) * clampf((b - x) / e + 0.5f, 0, 1); }
static float txt(const char *s, float x, float y, float h) { return stepf(0.38f, 0.62f, ui_letter(s, x / h, y / h)); }      /* x to the right, y down from the text's top */
static float seam(float d) { return clampf(1.3f - fabsf(d) / 0.0035f, 0, 1); }
static void side_px(float x, float y, float r)          /* r: +1 where text runs towards -x (right side), -1 on the left */
{
    s_col = RED; s_gloss = 0.85f; float w = 0.5f + 0.5f * r;
    (void)w; /* a wedge from the front wheel to the tail, white with a yellow edge */
    float a = 0.40f + 0.115f * (1.25f - x), b = 0.30f + 0.012f * (1.25f - x); lay(WHT, 0.85f, x < 1.95f ? in01(b, a, y) : 0); lay(YEL, 0.85f, in01(a, a + 0.045f, y)); lay(0x1C2A4C, 0.85f, in01(a + 0.045f, a + 0.066f, y));
    if (y < 0.285f) lay(DRK, 0.4f, 1);
    /* glass and its frames */
    float roof = roof_y(x), g = 0; if (y > 0.90f) {
        float ws = 1.36f - (y - 0.865f) * 1.98f, lo = 0.955f, hi = roof - 0.085f, f = in01(-0.235f, ws - 0.17f, x), k = in01(-1.02f, -0.315f, x), q = in01(-1.50f - (y - 1.0f) * -0.75f, -1.10f, x); f *= in01(lo, hi, y); k *= in01(lo, hi, y); q *= in01(lo + 0.03f, hi - 0.01f, y); g = fmaxf(f, fmaxf(k, q)); float fr = in01(-1.62f + (y - 0.95f) * 0.80f, ws - 0.10f, x) * in01(lo - 0.022f, hi + 0.022f, y); lay(DRK, 0.6f, fr); if (y > hi + 0.022f) lay(WHT, 0.8f, 1);
        float sh = 0.5f + 0.5f * noise2(x * 2 + 9, y * 3 + 9, 64, 64, 7); uint32_t gl = mix_rgb(0x0C1118, 0x26303C, sh * 0.6f + 0.4f * clampf((y - 0.95f) / 0.4f, 0, 1)); lay(gl, 1.0f, g);
        { float bar = seam((x - 0.25f) - (y - 0.95f) * -1.3f) * 0; (void)bar; float cg = clampf(1.4f - fabsf((x + 0.12f) + (y - 1.15f) * 0.9f) / 0.018f, 0, 1); lay(0x5A6472, 0.9f, cg * g * 0.6f); }       /* the cage behind the glass */
        lay(WHT, 0.8f, txt("G. TAL", r > 0 ? -1.12f - x + 0.0f : x + 1.46f, 1.225f - y + 0.0f, 0.045f) * q);
    }
    /* number */
    float nx = x - 0.22f, ny = y - 0.655f, nd = powf(powf(fabsf(nx) / 0.235f, 5) + powf(fabsf(ny) / 0.185f, 5), 0.2f); lay(DRK, 0.85f, stepf(1.055f, 1.035f, nd)); lay(WHT, 0.85f, stepf(1.01f, 0.99f, nd)); { float L = ui_width(1, "26") * 0.30f; lay(DRK, 0.85f, txt("26", (r > 0 ? -nx : nx) + L * 0.5f, 0.155f - ny, 0.30f)); }
    { const float h = 0.135f, L = ui_width(1, "DUSTLINE") * h; float cx = -0.62f, s = (r > 0 ? cx - x : x - cx) + L * 0.5f, slant = (y - 0.47f) * 0.25f; lay(RED, 0.85f, txt("DUSTLINE", s - slant, 0.475f - y + 0.0f, h) * in01(b, a, y)); }
    { const float h = 0.075f, L = ui_width(1, "TORQ OIL") * h; float cx = 1.67f; (void)L; lay(WHT, 0.85f, txt("PINECO", r > 0 ? 1.13f + 0.75f - x : x - 1.13f, 0.86f - y, 0.052f) * (cx > 0)); lay(YEL, 0.85f, txt("TORQ OIL", r > 0 ? -1.02f - x : x + 1.42f, 0.86f - y, 0.060f)); }
    /* doors, handles, fuel cap */
    float s = 0; if (y < 0.955f && y > 0.29f) { s = fmaxf(seam(x - 0.86f - (0.62f - y) * 0.06f), seam(x + 0.275f)); if (x < -0.27f && x > -1.03f) s = fmaxf(s, seam(y - 0.30f)); if (x > -0.27f && x < 0.86f) s = fmaxf(s, seam(y - 0.30f)); if (x < -0.27f) s = fmaxf(s, seam(x + 0.98f + clampf(0.80f - y, 0, 0.35f) * -0.35f)); if (x > 0.86f) s = fmaxf(s, seam(y - 0.80f + (x - 0.86f) * 0.085f) * in01(0.86f, 2.0f, x)); } lay(0x240608, 0.2f, s * 0.8f);
    lay(DRK, 0.6f, fmaxf(in01(-0.20f, -0.08f, x), in01(-0.90f, -0.78f, x)) * in01(0.845f, 0.870f, y)); { float d = hypotf(x + 1.50f, y - 0.80f); lay(0xB0B4BC, 0.9f, stepf(0.052f, 0.048f, d)); lay(0x50545C, 0.7f, seam(d - 0.032f)); }
}
static void top_px(float x, float z)
{
    s_col = RED; s_gloss = 0.9f; float az = fabsf(z); bool cab = x < 1.30f && x > -1.97f && az < 0.82f;
    if (!cab || x > 1.30f) {
        /* bonnet: a white tongue with yellow edges */
        float w = 0.30f + 0.10f * (x - 1.3f); lay(WHT, 0.9f, x > 1.25f ? in01(-w, w, z) : 0); lay(YEL, 0.9f, x > 1.25f ? in01(w, w + 0.045f, az) : 0); { const float h = 0.115f, L = ui_width(1, "DUSTLINE") * h; lay(RED, 0.9f, txt("DUSTLINE", L * 0.5f - z, x - 1.685f, h) * (fabsf(z) < w ? 1 : 0)); }
        lay(0x240608, 0.2f, 0.8f * fmaxf(x > 1.22f ? seam(az - 0.73f + 0.05f * (x - 1.3f)) : 0, seam(x - 2.03f) * in01(-0.7f, 0.7f, z)));
        lay(0x808890, 0.9f, fmaxf(stepf(0.026f, 0.020f, hypotf(x - 1.95f, z - 0.45f)), stepf(0.026f, 0.020f, hypotf(x - 1.95f, z + 0.45f)))); return;
    }
    if (x > 0.44f) {                                   /* windscreen */
        lay(DRK, 0.5f, 1); float w = 0.735f - 0.09f * (1.28f - x) / 0.84f; float g = in01(-w, w, z) * in01(0.50f, 1.255f, x); float t = (x - 0.5f) / 0.75f; lay(mix_rgb(0x1A2430, 0x0C1016, t), 1, g);
        lay(0x1C222C, 1, g * stepf(0.20f, 0.17f, hypotf((x - 0.80f) * 0.8f, z - 0.32f)) * 0.8f); lay(0x1C222C, 1, g * stepf(0.20f, 0.17f, hypotf((x - 0.80f) * 0.8f, z + 0.32f)) * 0.8f);
        lay(0x08090C, 0.4f, g * 0.9f * fmaxf(seam((z - 0.55f + (x - 1.2f) * 0.75f) * 0.4f) * in01(0.75f, 1.25f, x), seam((z + 0.15f + (x - 1.2f) * 0.75f) * 0.4f) * in01(0.75f, 1.25f, x)));
        lay(YEL, 0.8f, g * in01(0.50f, 0.66f, x)); { const float h = 0.115f, L = ui_width(1, "DUSTLINE") * h; lay(DRK, 0.8f, txt("DUSTLINE", L * 0.5f - z, x - 0.522f, h) * in01(0.50f, 0.66f, x)); } return;
    }
    if (x > -1.38f) { lay(WHT, 0.9f, 1); lay(RED, 0.9f, in01(0.50f, 0.9f, az)); { float L = ui_width(1, "26") * 0.52f; lay(DRK, 0.9f, txt("26", z + L * 0.5f, -0.42f - x, 0.52f)); } lay(YEL, 0.9f, in01(0.47f, 0.50f, az)); return; }
    lay(DRK, 0.6f, 1); { float w = 0.66f + 0.05f * (-1.4f - x), g = in01(-w, w, z) * in01(-1.86f, -1.46f, x); lay(mix_rgb(0x0C1016, 0x1C2632, (x + 1.86f) / 0.4f), 1, g); for (int i = 0; i < 5; i++) lay(0x503028, 0.9f, g * 0.5f * seam((x + 1.82f - 0.075f * (float)i) * 0.7f)); } if (x < -1.90f) lay(RED, 0.9f, 1);
}
static void front_px(float y, float z)
{
    s_col = RED; s_gloss = 0.9f; float az = fabsf(z); lay(WHT, 0.9f, in01(-0.375f, 0.375f, z) * (y > 0.56f)); lay(YEL, 0.9f, in01(0.375f, 0.42f, az) * (y > 0.56f));
    float gr = in01(-0.62f, 0.62f, z) * in01(0.30f, 0.525f, y); lay(0x0A0B0D, 0.15f, gr); lay(0x3A3D44, 0.3f, gr * fmaxf(seam((fmodf(z + 2 + y, 0.045f) - 0.022f) * 0.8f), seam((fmodf(z + 2 - y, 0.045f) - 0.022f) * 0.8f)) * 0.7f); lay(DRK, 0.4f, y < 0.27f ? 1 : 0); lay(WHT, 0.9f, in01(-0.25f, 0.25f, z) * in01(0.365f, 0.465f, y)); { const float h = 0.085f, L = ui_width(1, "DL 2026") * h; lay(0x14161A, 0.9f, txt("DL 2026", L * 0.5f - z, 0.457f - y, h)); }
    lay(DRK, 0.7f, in01(0.55f, 0.84f, az) * in01(0.545f, 0.70f, y)); lay(0xD02020, 0.7f, stepf(0.034f, 0.030f, hypotf(z - 0.52f, y - 0.30f)));
}
static void rear_px(float y, float z)
{
    s_col = RED; s_gloss = 0.9f; float az = fabsf(z); lay(DRK, 0.6f, in01(0.63f, 0.845f, y) * in01(-0.84f, 0.84f, z)); lay(WHT, 0.9f, in01(-0.42f, 0.42f, z) * in01(0.655f, 0.82f, y)); { const float h = 0.145f, L = ui_width(1, "DUSTLINE") * h; float k = 0.80f / L; lay(RED, 0.9f, txt("DUSTLINE", (z * 1.0f + 0.40f) / k, 0.81f - y, h) * in01(-0.42f, 0.42f, z)); }
    lay(YEL, 0.9f, in01(0.60f, 0.63f, y)); lay(0x240608, 0.2f, 0.8f * fmaxf(seam(y - 0.565f), seam(az - 0.80f) * (y > 0.56f))); lay(WHT, 0.9f, in01(-0.27f, 0.27f, z) * in01(0.42f, 0.535f, y)); { const float h = 0.098f, L = ui_width(1, "DL 2026") * h; lay(0x14161A, 0.9f, txt("DL 2026", z + L * 0.5f, 0.527f - y, h)); } lay(0x0E0F12, 0.2f, y < 0.375f ? 1 : 0); for (int i = 0; i < 5; i++) lay(0x34373E, 0.4f, (y < 0.36f) * seam((az - 0.10f - 0.12f * (float)i) * 0.5f) * 0.8f);
}
static void paint_row(int Y, void *ctx)
{
    uint8_t *o = (uint8_t *)ctx + Y * 1024 * 4;
    for (int X = 0; X < 1024; X++) {
        float c[4] = { 0 }; for (int q = 0; q < 4; q++) {
            float x = (float)X + 0.25f + 0.5f * (float)(q & 1), y = (float)Y + 0.25f + 0.5f * (float)(q >> 1); s_col = 0xFFFFFF; s_gloss = 1;
            if (Y < 331) side_px((x - 8) / PXS - 2.2f, 1.44f - (y - 3) / PXS, 1); else if (Y < 662) side_px(2.36f - x / PXS, 1.44f - (y - 332) / PXS, -1); else if (X < 795) top_px(x / PXT - 2.2f, (y - 666) / PXT - 0.9f); else if (Y < 830) front_px(1.44f - (y - 664) / PXE, 0.94f - (x - 796) / PXE); else if (Y < 998) rear_px(1.44f - (y - 830) / PXE, (x - 796) / PXE - 0.94f);
            for (int e = 0; e < 3; e++) c[e] += (float)(s_col >> (16 - 8 * e) & 255) * 0.25f; c[3] += (s_gloss < 0.95f ? s_gloss * 0.34f : 1) * 255 * 0.25f;
        }
        for (int e = 0; e < 4; e++) o[4 * X + e] = (uint8_t)clampf(c[e], 0, 255);
    }
}
void car_paint_px(uint8_t *px, int n) { (void)n; for (int y = 0; y < 1024; y++) paint_row(y, px); }      /* on one core: lay() works on one point at a time */
