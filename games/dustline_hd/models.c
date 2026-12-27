/* Dustline HD: the start gate and the people. */
#include "dl.h"

mesh_t g_m_gantry, g_m_fan[2][2][6];
static float s_z0, s_z1, s_y0, s_y1; static void beam_uv(const float p[3], const float n[3], float t[2]) { float u = (p[2] - s_z0) / (s_z1 - s_z0); (void)n; t[0] = p[0] < 0 ? u : 1 - u; t[1] = 0.25f * (1 - clampf((p[1] - s_y0) / (s_y1 - s_y0), 0.01f, 0.99f)); }      /* read by who comes (from -x) and by who looks back */
static void gantry(void)
{
    float d = g_tr[0].hw + VERGE_W + 0.6f, z = d; for (int i = 0; i < g_nprops; i++) if (g_prop[i].kind == OBJ_PILLAR) { z = hypotf(g_prop[i].x - g_tr[0].x, g_prop[i].z - g_tr[0].z); break; }
    g_begin(); for (int s = -1; s <= 1; s += 2) {
        float Z = z * (float)s; g_mat(0xB8BCC4, 0.7f, 0); for (int c = 0; c < 4; c++) { float x = (c & 1 ? 0.24f : -0.24f), zz = Z + (c & 2 ? 0.24f : -0.24f); const float p[2][3] = { { x, -0.4f, zz }, { x, 6.0f, zz } }; g_tube(p, 2, 0.04f, 0.04f, 7); }
        for (int k = 0; k < 11; k++) { float y = 0.05f + 0.54f * (float)k; for (int f = 0; f < 4; f++) { float x0 = f < 2 ? -0.24f : (f == 2 ? -0.24f : 0.24f), z0 = f < 2 ? (f ? 0.24f : -0.24f) : -0.24f, x1 = f < 2 ? 0.24f : x0, z1 = f < 2 ? z0 : 0.24f; const float p[2][3] = { { x0, k & 1 ? y : y + 0.54f, Z + z0 }, { x1, k & 1 ? y + 0.54f : y, Z + z1 } }; g_tube(p, 2, 0.018f, 0.018f, 4); } }
        g_mat(0xC81E28, 0.2f, 0); g_sq(0, 0.45f, Z, 0.42f, 0.5f, 0.42f, 0.25f, 0.25f, 8, 16); g_mat(0xF2F2EE, 0.2f, 0); g_sq(0, 0.50f, Z, 0.43f, 0.14f, 0.43f, 0.25f, 0.25f, 6, 16);
    }
    s_z0 = -z - 0.3f; s_z1 = z + 0.3f; s_y0 = 4.75f; s_y1 = 5.95f; g_skin(beam_uv); g_mat(0xFFFFFF, 0.15f, 0); for (int s = -1; s <= 1; s += 2) { float x = 0.34f * (float)s; const float P[12] = { x, s_y0, s_z0, x, s_y0, s_z1, x, s_y1, s_z0, x, s_y1, s_z1 }, in[3] = { -x, 5.3f, 0 }; g_grid(1, 1, P, in); } g_skin(NULL);
    g_mat(0x8A1218, 0.2f, 0); g_sq(0, 5.965f, 0, 0.36f, 0.03f, z + 0.32f, 0.2f, 0.2f, 4, 8); g_sq(0, 4.735f, 0, 0.36f, 0.03f, z + 0.32f, 0.2f, 0.2f, 4, 8);
    for (int k = 0; k < 5; k++) { g_mat(0x1C1E24, 0.3f, 0); g_sq(-0.42f, 4.55f, -1.2f + 0.6f * (float)k, 0.10f, 0.17f, 0.17f, 0.4f, 0.4f, 6, 12); g_mat(0x40FF60, 0.6f, 0.5f); g_sq(-0.50f, 4.55f, -1.2f + 0.6f * (float)k, 0.04f, 0.11f, 0.11f, 1, 1, 6, 12); }
    g_m_gantry = g_end();
}
static void fan(int l, int pose, int c)
{
    static const uint32_t coat[6] = { 0xD83828, 0x2C64B8, 0xE8B020, 0x2E8848, 0xE8E6E0, 0xE06A20 }, leg[6] = { 0x2A3450, 0x3A3A40, 0x4A3C30, 0x20242E, 0x37506E, 0x2C2C30 }, hat[6] = { 0x20242C, 0xE8E8E8, 0xC02828, 0xF0C020, 0x205090, 0x202020 }, hair[6] = { 0x3A2A1C, 0x20180F, 0x7A5630, 0x181410, 0xA88048, 0x4A3020 }; uint32_t skin = c % 3 == 1 ? 0x9A6844 : c % 3 == 2 ? 0xC89470 : 0xE0AE8C;
    g_begin(); g_lod = l ? 0.40f : 0.75f; for (int s = -1; s <= 1; s += 2) { float z = 0.10f * (float)s; const float l[4][3] = { { 0, 0.88f, z }, { 0.03f, 0.50f, z * 1.2f }, { 0, 0.12f, z * 1.4f }, { 0, 0.06f, z * 1.4f } }; g_mat(leg[c], 0, 0); g_tube(l, 4, 0.095f, 0.065f, 7); g_mat(0x2A2420, 0.1f, 0); g_sq(0.05f, 0.05f, z * 1.4f, 0.14f, 0.055f, 0.055f, 0.7f, 0.7f, 4, 8);
        g_mat(coat[c], 0.03f, 0); const float up[4][3] = { { 0, 1.42f, 0.19f * (float)s }, { 0.05f, 1.52f, 0.33f * (float)s }, { 0.10f, 1.78f, 0.37f * (float)s }, { 0.10f, 2.02f, 0.27f * (float)s } }, dn[4][3] = { { 0, 1.42f, 0.19f * (float)s }, { 0.02f, 1.22f, 0.29f * (float)s }, { 0.14f, 1.02f, 0.27f * (float)s }, { 0.30f, 1.05f, 0.16f * (float)s } }; const float (*a)[3] = pose ? up : dn; g_tube(a, 4, 0.070f, 0.048f, 7); g_mat(skin, 0.05f, 0); g_sq(a[3][0], a[3][1] + (pose ? 0.06f : 0), a[3][2], 0.05f, 0.06f, 0.045f, 1, 1, 5, 7); }
    g_mat(coat[c], 0.03f, 0); static const stn_t t[2] = { { 0, 0, 0, 0, 0, 2 }, { 0, 0, 0, 0, 0, 2 } }; (void)t; g_sq(0, 1.16f, 0, 0.145f, 0.36f, 0.205f, 0.7f, 0.9f, 9, 11); g_mat(skin, 0.05f, 0); g_sq(0.01f, 1.67f, 0, 0.098f, 0.125f, 0.088f, 1, 1, 8, 10); g_mat(hair[c], 0.1f, 0); g_sq(-0.025f, 1.70f, 0, 0.100f, 0.115f, 0.098f, 1, 1, 7, 10); if (c & 1 || c == 2) { g_mat(hat[c], 0.05f, 0); g_sq(0, 1.745f, 0, 0.115f, 0.075f, 0.108f, 0.8f, 1, 6, 10); g_sq(0.13f, 1.735f, 0, 0.09f, 0.012f, 0.085f, 1, 1, 4, 8); }
    if (pose && c == 2) { g_mat(0xF6BE1C, 0, 0); const float p[2][3] = { { 0.10f, 1.95f, 0.27f }, { 0.12f, 2.75f, 0.30f } }; g_tube(p, 2, 0.012f, 0.012f, 4); g_mat(0xC81E28, 0.05f, 0); g_sq(0.12f, 2.55f, 0.62f, 0.012f, 0.19f, 0.32f, 0.2f, 0.2f, 4, 8); }
    g_m_fan[l][pose][c] = g_end(); g_lod = 1;
}
void models_make(void) { car_make(); for (int i = 0; i < 24; i++) fan(i / 12, i / 6 % 2, i % 6); }
void gantry_make(void) { gl_mesh_free(&g_m_gantry); gantry(); }
void models_free(void) { for (int l = 0; l < 3; l++) gl_mesh_free(&g_m_car[l]); for (int l = 0; l < 2; l++) gl_mesh_free(&g_m_wheel[l]); gl_mesh_free(&g_m_gantry); for (int i = 0; i < 24; i++) gl_mesh_free(&g_m_fan[i / 12][i / 6 % 2][i % 6]); }
