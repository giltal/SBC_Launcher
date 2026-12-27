/* Gorgewing HD: the canyon as the game knows it. Its centre line z(x) and half width are sums of sines that repeat every LOOP_L metres,
 * so it goes on and on without a seam. Stone arches span it, spires of rock stand in its wider parts; always at the same places. */
#include "gw.h"

void canyon(float x, float *zc, float *hw, float *nx, float *nz)
{
    const float w = PI2 / LOOP_L;
    float a1 = 3.f * w * x + 0.4f, a2 = 7.f * w * x + 1.9f, a3 = 13.f * w * x + 4.0f, a4 = 29.f * w * x + 2.2f;
    if (zc)
        *zc = 80.f * sinf(a1) + 38.f * sinf(a2) + 16.f * sinf(a3) + 4.f * sinf(a4);
    if (hw)
        *hw = 32.f + 9.f * sinf(11.f * w * x + 0.7f) + 5.f * sinf(23.f * w * x + 2.9f);
    if (nx || nz) {
        float s = w * (240.f * cosf(a1) + 266.f * cosf(a2) + 208.f * cosf(a3) + 116.f * cosf(a4));
        float q = 1.f / sqrtf(1.f + s * s);
        if (nx)
            *nx = -s * q;
        if (nz)
            *nz = q;
    }
}
/* the canyon's direction at x (radians, like a heading) */
float canyon_dir(float x)
{
    float nx, nz;
    canyon(x, NULL, NULL, &nx, &nz);
    return atan2f(-nx, nz);
}
/* a point lat metres across the canyon (right = +), at x: its z */
float z_of(float x, float lat)
{
    float zc, nz;
    canyon(x, &zc, NULL, NULL, &nz);
    return zc + lat / nz;
}
float lat_of(float x, float z, float *hw)
{
    float zc, nz;
    canyon(x, &zc, hw, NULL, &nz);
    return (z - zc) * nz;
}
arch_t   g_arch[MAX_ARCH];
pillar_t g_pil[MAX_PIL];
int      g_narch, g_npil;static uint32_t s_rng = 0xC0FFEEu;
static float rnd(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(s_rng >> 8) * (1.f / 16777216.f);
}

void place_features(void)
{
    g_narch = g_npil = 0;
    s_rng = 0xC0FFEEu;
    for (int c = 0; c < NCH; c++) {
        if (c % 24 == 13 && g_narch < MAX_ARCH) {
            arch_t *a = &g_arch[g_narch++];
            a->x = ((float)c + 0.5f) * CH_LEN;
            canyon(a->x, &a->z, &a->hw, &a->nx, &a->nz);
            a->chunk = c;
            continue;
        }
        if (c < 4 || c % 24 == 12 || c % 24 == 14)
            continue;
        float x = ((float)c + 0.25f + rnd() * 0.5f) * CH_LEN, hw;
        canyon(x, NULL, &hw, NULL, NULL);
        if (hw > 33.f && rnd() < 0.42f && g_npil < MAX_PIL) {
            pillar_t *p = &g_pil[g_npil++];
            float lat = (rnd() < 0.5f ? -1.f : 1.f) * (0.30f + rnd() * 0.25f) * hw;
            p->x = x;
            p->z = z_of(x, lat);
            p->r = 3.f + rnd() * 1.6f;
            p->h = 30.f + rnd() * 26.f;
            p->chunk = c;
        }
    }
}
