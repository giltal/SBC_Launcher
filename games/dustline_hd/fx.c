/* Dustline HD: flat pictures in the air: dust, stones, snow, lamps; and the marks of the tyres on the ground. One buffer, drawn in one go. */
#include "dl.h"

#define MAXQ 3000
#define MAXP 900
static fv_t s_v[MAXQ * 4]; static int s_n; static float s_r[3], s_u[3], s_f[3], s_c[3];
typedef struct { float p[3], v[3], life, age, r0, r1, add, grav; uint32_t c0, c1; uint8_t cell; } part_t;
static part_t s_p[MAXP]; static int s_np;

float frnd(void) { static uint32_t s = 12345; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) * (1.f / 16777216.f); }
void fx_begin(const float cam[3], const float r[3], const float u[3], const float f[3]) { s_n = 0; memcpy(s_c, cam, 12); memcpy(s_r, r, 12); memcpy(s_u, u, 12); memcpy(s_f, f, 12); }
void fx_quad(const float p[4][3], int cell, uint32_t rgb, float k, float add)
{
    if (s_n >= MAXQ || k <= 0.004f) return;
    fv_t *v = &s_v[4 * s_n++]; float uv[4], c[3]; fx_cell(cell, uv); rgbf(rgb, c); if (k > 1) k = 1;
    static const uint8_t at[4][2] = { { 0, 1 }, { 2, 1 }, { 2, 3 }, { 0, 3 } };
    for (int i = 0; i < 4; i++) { memcpy(v[i].p, p[i], 12); v[i].t[0] = uv[at[i][0]]; v[i].t[1] = uv[at[i][1]]; for (int e = 0; e < 3; e++) v[i].c[e] = (uint8_t)(255.f * c[e] * k); v[i].c[3] = (uint8_t)(255.f * k * (1 - add)); }
}
static void bill(const float o[3], float r, float rot, int cell, uint32_t rgb, float k, float add)
{
    float d = (o[0] - s_c[0]) * s_f[0] + (o[1] - s_c[1]) * s_f[1] + (o[2] - s_c[2]) * s_f[2]; if (d < 0.4f || d > 420) return; k *= stepf(0.4f, 2.5f, d) * stepf(420, 250, d);
    float c = cosf(rot) * r, s = sinf(rot) * r, p[4][3]; static const float q[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    for (int i = 0; i < 4; i++) for (int e = 0; e < 3; e++) p[i][e] = o[e] + s_r[e] * (q[i][0] * c - q[i][1] * s) + s_u[e] * (q[i][0] * s + q[i][1] * c);
    fx_quad((const float (*)[3])p, cell, rgb, k, add);
}
void fx_bill(float x, float y, float z, float r, int cell, uint32_t rgb, float k, float add) { const float o[3] = { x, y, z }; bill(o, r, 0, cell, rgb, k, add); }
void fx_line(const float a[3], const float b[3], float w, int cell, uint32_t rgb, float k)
{
    float d[3], m[3], n[3], p[4][3]; for (int e = 0; e < 3; e++) { d[e] = b[e] - a[e]; m[e] = s_c[e] - (a[e] + b[e]) * 0.5f; }
    n[0] = d[1] * m[2] - d[2] * m[1]; n[1] = d[2] * m[0] - d[0] * m[2]; n[2] = d[0] * m[1] - d[1] * m[0]; float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-5f) return; l = w * 0.5f / l;
    for (int e = 0; e < 3; e++) { p[0][e] = a[e] + n[e] * l; p[1][e] = b[e] + n[e] * l; p[2][e] = b[e] - n[e] * l; p[3][e] = a[e] - n[e] * l; } fx_quad((const float (*)[3])p, cell, rgb, k, 1);
}
void fx_flush(const m4 *vp)
{
    if (!s_n) return;
    gl_use(PR_TEX); glUniformMatrix4fv(UN(PR_TEX, U_VP), 1, GL_FALSE, vp->m); gl_bind(0, GL_TEXTURE_2D, g_tex[T_FX]); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE); gl_fx(s_v, s_n); s_n = 0; if (g_cull) glEnable(GL_CULL_FACE);
}
void part_reset(void) { s_np = 0; }
void part_add(float x, float y, float z, float vx, float vy, float vz, float life, float r0, float r1, int cell, uint32_t c0, uint32_t c1, float k, float grav)
{
    if (s_np >= MAXP) return;
    s_p[s_np++] = (part_t){ { x, y, z }, { vx, vy, vz }, life, 0, r0, r1, k, grav, c0, c1, (uint8_t)cell };
}
void part_step(float dt)
{
    for (int i = 0; i < s_np;) {
        part_t *p = &s_p[i]; p->age += dt; if (p->age >= p->life) { memmove(p, p + 1, (size_t)(--s_np - i) * sizeof *p); continue; }      /* the order stays: the oldest is the farthest */
        bool heavy = p->grav > 3; p->v[1] -= p->grav * dt; float k = expf(-(heavy ? 0.3f : 1.7f) * dt); for (int e = 0; e < 3; e++) { p->v[e] *= k; p->p[e] += p->v[e] * dt; } if (!heavy) { p->p[0] += 0.7f * dt; p->p[2] += 0.35f * dt; }      /* a light wind */
        if (heavy) { float g = ground_h(p->p[0], p->p[2]) + 0.03f; if (p->p[1] < g) { p->p[1] = g; p->v[1] *= -0.35f; p->v[0] *= 0.6f; p->v[2] *= 0.6f; } } i++;
    }
}
void part_draw(void)
{
    for (int i = 0; i < s_np; i++) {
        const part_t *p = &s_p[i]; float t = p->age / p->life, r = lerpf(p->r0, p->r1, sqrtf(t)); bool cloud = p->cell == FX_SMOKE || p->cell == FX_SMOKE2; float k = p->add * (cloud ? stepf(-0.02f, 0.05f, t) * (1 - t) * (1 - t) : stepf(1, 0.8f, t));
        if (cloud) { float d = (p->p[0] - s_c[0]) * s_f[0] + (p->p[2] - s_c[2]) * s_f[2]; k *= stepf(1.5f, 4.5f, d); if (k < 0.035f) continue; }      /* a cloud nobody sees costs as much as a thick one */
        bill(p->p, r, cloud ? (float)(int)(p->r1 * 977) + t * 0.8f : (float)i + p->age * 9, p->cell, mix_rgb(p->c0, p->c1, t), k, 0);
    }
}

/* ── tyre marks ── */
#define MM 220
typedef struct { float a[3], b[3], k; uint8_t loose, first; } mark_t;
static mark_t s_m[4][MM]; static int s_mi[4], s_mn[4]; static float s_mx[4], s_mz[4]; static bool s_on[4];
void mark_reset(void) { memset(s_mn, 0, sizeof s_mn); memset(s_on, 0, sizeof s_on); }
void mark_add(int w, float x, float z, float k, bool loose)
{
    if (k <= 0.02f) { s_on[w] = false; return; } float dx = x - s_mx[w], dz = z - s_mz[w], d = hypotf(dx, dz); if (s_on[w] && d < 0.45f) return; bool first = !s_on[w] || d > 4; s_mx[w] = x; s_mz[w] = z; s_on[w] = true; if (d < 1e-3f) return;
    float hw = 0.10f / d, X = -dz * hw, Z = dx * hw; mark_t *m = &s_m[w][s_mi[w]]; s_mi[w] = (s_mi[w] + 1) % MM; if (s_mn[w] < MM) s_mn[w]++; m->a[0] = x + X; m->a[2] = z + Z; m->b[0] = x - X; m->b[2] = z - Z; m->a[1] = top_h(m->a[0], m->a[2], g_car.idx) + 0.022f; m->b[1] = top_h(m->b[0], m->b[2], g_car.idx) + 0.022f; m->k = k; m->loose = loose; m->first = first;
}
void mark_draw(const m4 *vp, const float cam[3])
{
    static const uint32_t soft[3] = { 0x3A2614, 0x8494B0, 0x7A5228 }; uint32_t c = soft[g_st->flora];
    for (int w = 0; w < 4; w++) for (int i = 1; i < s_mn[w]; i++) {
        int n = (s_mi[w] - s_mn[w] + i + 2 * MM) % MM, o = (n + MM - 1) % MM; const mark_t *m = &s_m[w][n], *l = &s_m[w][o]; if (m->first) continue; float dx = m->a[0] - cam[0], dz = m->a[2] - cam[2]; if (dx * dx + dz * dz > 75 * 75 || dx * s_f[0] + dz * s_f[2] < -1) continue;
        float q[4][3]; memcpy(q[0], l->a, 12); memcpy(q[1], m->a, 12); memcpy(q[2], m->b, 12); memcpy(q[3], l->b, 12); fx_quad((const float (*)[3])q, FX_STREAK, m->loose ? c : 0x0C0C0E, m->k * clampf((float)i / 40.f, 0, 1), 0);
    }
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.5f, -4); fx_flush(vp); glDisable(GL_POLYGON_OFFSET_FILL);
}
