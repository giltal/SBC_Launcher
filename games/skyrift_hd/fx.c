/* Skyrift HD: flat pictures in the air: sparks, fire, smoke, lamps, trails, pads and shadows. One buffer, drawn in one go. */
#include "sr.h"

#define MAXQ 3400
#define MAXP 700
static fv_t s_v[MAXQ * 4]; static int s_n; static float s_r[3], s_u[3], s_f[3], s_c[3];
typedef struct { float p[3], v[3], life, age, r0, r1, k, add, grav; uint32_t c0, c1; uint8_t cell; } part_t;
static part_t s_p[MAXP]; static int s_np;

float frnd(void) { static uint32_t s = 12345; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) * (1.f / 16777216.f); }
void fx_begin(const float cam[3], const float r[3], const float u[3], const float f[3]) { s_n = 0; memcpy(s_c, cam, 12); memcpy(s_r, r, 12); memcpy(s_u, u, 12); memcpy(s_f, f, 12); }
void fx_quad2(const float p[4][3], int cell, uint32_t rgb, const float k[4], float add)
{
    if (s_n >= MAXQ || k[0] + k[1] + k[2] + k[3] <= 0.012f) return;
    fv_t *v = &s_v[4 * s_n++]; float uv[4], c[3]; fx_cell(cell, uv); rgbf(rgb, c);
    static const uint8_t at[4][2] = { { 0, 1 }, { 2, 1 }, { 2, 3 }, { 0, 3 } };
    for (int i = 0; i < 4; i++) { float q = clampf(k[i], 0, 1); memcpy(v[i].p, p[i], 12); v[i].t[0] = uv[at[i][0]]; v[i].t[1] = uv[at[i][1]]; for (int e = 0; e < 3; e++) v[i].c[e] = (uint8_t)(255.f * c[e] * q); v[i].c[3] = (uint8_t)(255.f * q * (1 - add)); }
}
void fx_quad(const float p[4][3], int cell, uint32_t rgb, float k, float add) { const float q[4] = { k, k, k, k }; fx_quad2(p, cell, rgb, q, add); }
static void bill(const float o[3], float r, float rot, int cell, uint32_t rgb, float k, float add)
{
    float d = (o[0] - s_c[0]) * s_f[0] + (o[1] - s_c[1]) * s_f[1] + (o[2] - s_c[2]) * s_f[2]; if (d < 0.4f) return; k *= stepf(0.4f, 2.5f, d); if (cell == FX_SMOKE || cell == FX_SMOKE2 || cell == FX_FIRE || cell == FX_RING) { k *= stepf(0.95f, 0.45f, r / d); if (k < 0.03f) return; }      /* a cloud that fills the picture hides the race and costs the GPU most */
    float c = cosf(rot) * r, s = sinf(rot) * r, p[4][3]; static const float q[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    for (int i = 0; i < 4; i++) for (int e = 0; e < 3; e++) p[i][e] = o[e] + s_r[e] * (q[i][0] * c - q[i][1] * s) + s_u[e] * (q[i][0] * s + q[i][1] * c);
    fx_quad((const float (*)[3])p, cell, rgb, k, add);
}
void fx_bill(const float o[3], float r, int cell, uint32_t rgb, float k, float add) { bill(o, r, 0, cell, rgb, k, add); }
void fx_line(const float a[3], const float b[3], float w, int cell, uint32_t rgb, float k)
{
    float d[3], m[3], n[3], p[4][3]; for (int e = 0; e < 3; e++) { d[e] = b[e] - a[e]; m[e] = s_c[e] - (a[e] + b[e]) * 0.5f; }
    n[0] = d[1] * m[2] - d[2] * m[1]; n[1] = d[2] * m[0] - d[0] * m[2]; n[2] = d[0] * m[1] - d[1] * m[0]; float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-5f) return; l = w * 0.5f / l;
    /* the picture's x lies across the line, so that its y runs along */
    for (int e = 0; e < 3; e++) { p[0][e] = a[e] - n[e] * l; p[1][e] = a[e] + n[e] * l; p[2][e] = b[e] + n[e] * l; p[3][e] = b[e] - n[e] * l; } fx_quad((const float (*)[3])p, cell, rgb, k, 1);
}
void fx_flush(const m4 *vp)
{
    if (!s_n) return;
    gl_use(PR_TEX); glUniformMatrix4fv(UN(PR_TEX, U_VP), 1, GL_FALSE, vp->m); gl_bind(0, GL_TEXTURE_2D, g_tex[T_FX]); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE); gl_fx(s_v, s_n); s_n = 0; if (g_cull) glEnable(GL_CULL_FACE);
}
void part_reset(void) { s_np = 0; }
void part_add(const float p[3], const float v[3], float life, float r0, float r1, int cell, uint32_t c0, uint32_t c1, float k, float add, float grav)
{
    if (s_np >= MAXP) return;
    s_p[s_np++] = (part_t){ { p[0], p[1], p[2] }, { v[0], v[1], v[2] }, life, 0, r0, r1, k, add, grav, c0, c1, (uint8_t)cell };
}
void part_step(float dt)
{
    for (int i = 0; i < s_np;) {
        part_t *p = &s_p[i]; p->age += dt; if (p->age >= p->life) { memmove(p, p + 1, (size_t)(--s_np - i) * sizeof *p); continue; }      /* the order stays: the oldest is the farthest */
        p->v[1] -= p->grav * dt; float k = expf(-(p->grav > 3 ? 0.9f : 2.2f) * dt); for (int e = 0; e < 3; e++) { p->v[e] *= k; p->p[e] += p->v[e] * dt; } i++;
    }
}
void part_draw(void)
{
    for (int i = 0; i < s_np; i++) {
        const part_t *p = &s_p[i]; float t = p->age / p->life, r = lerpf(p->r0, p->r1, sqrtf(t)); bool cloud = p->cell == FX_SMOKE || p->cell == FX_SMOKE2 || p->cell == FX_FIRE; float k = p->k * (cloud ? stepf(-0.02f, 0.05f, t) * (1 - t) * (1 - t) : 1 - t * t); uint32_t c = mix_rgb(p->c0, p->c1, t);
        if (p->cell == FX_TRAIL) { float a[3]; for (int e = 0; e < 3; e++) a[e] = p->p[e] - p->v[e] * 0.030f; fx_line(p->p, a, r, FX_TRAIL, c, k); continue; }      /* a spark: a short line the way it flies */
        if (k < 0.03f) continue;
        bill(p->p, r, cloud ? (float)(int)(p->r1 * 977) + t * 0.8f : 0, p->cell, c, k, p->add);
    }
}
