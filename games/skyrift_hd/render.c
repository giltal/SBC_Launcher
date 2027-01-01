/* Skyrift HD: camera, ships, the scene. */
#include "sr.h"

float g_far = 1; int g_icon, g_garage = -1; float g_angle = 150, g_dist = 7.2f;
static float s_f[3] = { 1, 0, 0 }, s_p[3], s_focal = 335, s_roll, s_tvu, s_tvx, s_glare; static bool s_tv; static float s_cp[3], s_cf[3], s_cr[3], s_cu[3], s_tan = 0.6f; static m4 s_vp;
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const float *a, const float *b, float *o) { float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0]; o[0] = x; o[1] = y; o[2] = z; }
static void norm3(float *a) { float l = 1.f / (sqrtf(dot3(a, a)) + 1e-9f); for (int k = 0; k < 3; k++) a[k] *= l; }

/* ── trails behind the pods ── */
#define TRN 22
typedef struct { float p[2][3], k; } tr_t;
static tr_t s_tr[NSHIPS][TRN]; static int s_trn[NSHIPS]; static float s_trt; static int s_state0;
static void on_ship(const ship_t *s, float x, float y, float z, float o[3]) { for (int e = 0; e < 3; e++) o[e] = s->pos[e] + s->fwd[e] * x + s->up[e] * y + s->right[e] * z; }

void look_cam(const float t[3]) { memcpy(s_f, t, 12); }
void look_tv(void) { s_tv = false; }
void render_reset(void) { part_reset(); memset(s_trn, 0, sizeof s_trn); s_focal = 335; s_roll = 0; }
void look_burst(const float p[3], int n, uint32_t rgb, float speed)
{
    static const float z[3] = { 0, 0, 0 }; if (hypotf(p[0] - s_p[0], p[2] - s_p[2]) > 320) return; float base[3] = { 0, 0, 0 }; { const ship_t *s = &g_ship[g_watch]; for (int e = 0; e < 3; e++) base[e] = s->fwd[e] * s->va * 0.45f; }
    for (int i = 0; i < n * 2; i++) { float v[3] = { base[0] + (frnd() - 0.5f) * 2 * speed, base[1] + frnd() * speed * 0.8f, base[2] + (frnd() - 0.5f) * 2 * speed }; part_add(p, v, 0.30f + 0.45f * frnd(), 0.10f, 0.03f, FX_TRAIL, mix_rgb(rgb, 0xFFFFFF, 0.6f), rgb, 1, 1, 14); }
    part_add(p, z, 0.18f, 1.0f, 2.2f + speed * 0.10f, FX_GLOW, mix_rgb(rgb, 0xFFFFFF, 0.4f), rgb, 0.9f, 1, 0); if (speed < 16) return;
    for (int i = 0; i < 7; i++) { float v[3] = { base[0] * 0.8f + (frnd() - 0.5f) * 9, 2 + frnd() * 4, base[2] * 0.8f + (frnd() - 0.5f) * 9 }; part_add(p, v, 0.45f + 0.35f * frnd(), 0.7f, 2.4f + 0.05f * speed, FX_FIRE, 0xFFE8A0, 0xE83808, 0.95f, 0.75f, -2); }
    for (int i = 0; i < 6; i++) { float v[3] = { base[0] * 0.6f + (frnd() - 0.5f) * 6, 2 + frnd() * 3, base[2] * 0.6f + (frnd() - 0.5f) * 6 }; part_add(p, v, 1.0f + 0.8f * frnd(), 0.8f, 3.4f, frnd() < 0.5f ? FX_SMOKE : FX_SMOKE2, 0x403838, 0x605860, 0.55f, 0, -1.5f); }
    part_add(p, z, 0.42f, 0.8f, 5.5f + speed * 0.12f, FX_RING, 0xFFFFFF, rgb, 0.7f, 1, 0);
}
static void trails(float dt)
{
    s_trt += dt; bool add = s_trt > 0.028f; if (add) s_trt = fmodf(s_trt, 0.028f);
    for (int i = 0; i < NSHIPS; i++) {
        const ship_t *s = &g_ship[i]; tr_t *t = s_tr[i]; int n = s_trn[i], dbg = 0; if (add) { memmove(t + 1, t, sizeof *t * (TRN - 1)); if (n < TRN) s_trn[i] = ++n; } if (!n) { s_trn[i] = n = 1; }
        for (int q = 0; q < 2; q++) { on_ship(s, NOZZLE_X - 0.1f, NOZZLE_Y, q ? NOZZLE_Z : -NOZZLE_Z, t[0].p[q]); if (n > 1) dbg |= fabsf(t[0].p[q][0] - t[1].p[q][0]) + fabsf(t[0].p[q][2] - t[1].p[q][2]) > 12; } t[0].k = s->dead ? 0 : clampf(s->va / 90, 0, 1) * (0.32f * s->thrust + (s->boost_t > 0 ? 0.68f : 0.10f)); if (dbg) s_trn[i] = 1;
    }
}
void render_step(float dt)
{
    const ship_t *s = &g_ship[g_watch]; frame_t f; track_frame(s->u, &f); if (s_state0 != g_state && (g_state == ST_COUNT || g_state == ST_TITLE)) render_reset(); s_state0 = g_state; if (dt <= 0) return;
    /* the camera of the original: behind the ship, turning after it; on the title screen beside the track */
    float cy = cosf(s->yaw * 0.4f), sy = sinf(s->yaw * 0.4f), tf[3], k = fminf(1, dt * 6); for (int q = 0; q < 3; q++) tf[q] = f.t[q] * cy + f.r[q] * sy; norm3(tf); for (int q = 0; q < 3; q++) s_f[q] += (tf[q] - s_f[q]) * k; norm3(s_f);
    if (g_state == ST_TITLE) {
        float du = wrapd(s->u - s_tvu); if (!s_tv || du > 12 || du < -120) { s_tv = true; float best = -2; for (int i = 0; i < 6; i++) { float u = wrapu(s->u + 95 - 11 * (float)i - frnd() * 6), c; frame_t a; track_frame(u, &a); c = dot3(a.t, f.t) - 0.03f * (float)i; if (c > best) { best = c; s_tvu = u; } } /* where the course bends least: no house stands between */  s_tvx = (frnd() < 0.5f ? -1.f : 1.f) * (g_tr[(int)(s_tvu / STEP) % g_ns].hw * (frnd() < 0.4f ? 0.35f : 1) + (frnd() < 0.5f ? 1.5f : 4.5f)); if (tunnel_k(s_tvu) > 0) s_tvx = 4; }
        track_point(s_tvu, s_tvx, 1.7f + fabsf(s_tvx) * 0.16f, s_p); float d[3] = { s->pos[0] - s_p[0], s->pos[1] - s_p[1], s->pos[2] - s_p[2] }, l = sqrtf(dot3(d, d)), kk = fminf(1, dt * 9); for (int q = 0; q < 3; q++) s_cf[q] += (d[q] / l - s_cf[q]) * (dot3(d, s_cf) < l * 0.8f ? 1 : kk); norm3(s_cf); s_focal = clampf(270 + l * 3.0f, 280, 480); s_roll = 0;
    } else {
        float upv[3] = { f.u[0] * 0.5f, 0.5f + f.u[1] * 0.5f, f.u[2] * 0.5f }; norm3(upv); for (int q = 0; q < 3; q++) s_p[q] = s->pos[q] - s_f[q] * 7.2f + upv[q] * 2.5f; if (g_shake > 0) for (int q = 0; q < 3; q++) s_p[q] += (frnd() - 0.5f) * g_shake * 0.35f;
        float h = atan2f(s_f[2], s_f[0]), p = asinf(clampf(s_f[1], -1, 1)) - 7.5f * RAD; s_cf[0] = cosf(p) * cosf(h); s_cf[1] = sinf(p); s_cf[2] = cosf(p) * sinf(h); float sp = clampf(s->va / 120, 0, 1.3f), want = 335 - 70 * sp - (s->boost_t > 0 ? 35 : 0); s_focal += (want - s_focal) * fminf(1, dt * 3); s_roll += (-f.r[1] * 0.55f + s->yawrate * 0.030f - s_roll) * fminf(1, dt * 5);
    }
    trails(dt);
    for (int i = 0; i < NSHIPS; i++) {
        const ship_t *q = &g_ship[i]; if (hypotf(q->pos[0] - s_p[0], q->pos[2] - s_p[2]) > 160) continue; float a[3], v[3];
        if (q->scrape_t > 0 && fabsf(q->va) > 8 && frnd() < dt * 60) for (int n = 0; n < 2; n++) { float sd = q->x > 0 ? 1.f : -1.f; frame_t g; track_frame(q->u + (frnd() - 0.5f) * 3, &g); for (int e = 0; e < 3; e++) { a[e] = g.p[e] + g.r[e] * sd * (g.hw - 0.05f) + g.u[e] * (0.5f + 0.5f * frnd()); v[e] = g.t[e] * q->va * (0.45f + 0.4f * frnd()) - g.r[e] * sd * (1 + 5 * frnd()) + g.u[e] * (1 + 4 * frnd()); } part_add(a, v, 0.25f + 0.3f * frnd(), 0.09f, 0.03f, FX_TRAIL, 0xFFF0C0, 0xFF8020, 1, 1, 14); }
        if (q->dead && q->dead_t < 14 && frnd() < dt * 22) { on_ship(q, frnd() * 2 - 1.5f, 0.3f, frnd() - 0.5f, a); v[0] = v[2] = 0; v[1] = 2.5f; part_add(a, v, 1.4f, 0.5f, 2.6f, frnd() < 0.5f ? FX_SMOKE : FX_SMOKE2, 0x282428, 0x504850, 0.55f, 0, -1.5f); if (frnd() < 0.4f) part_add(a, v, 0.4f, 0.4f, 0.9f, FX_FIRE, 0xFFD080, 0xE03808, 0.8f, 0.7f, -1); }
        else if (!q->dead && q->energy < 25 && frnd() < dt * 14) { on_ship(q, -1.5f, 0.4f, frnd() - 0.5f, a); for (int e = 0; e < 3; e++) v[e] = q->fwd[e] * q->va * 0.6f + q->up[e]; part_add(a, v, 0.7f, 0.3f, 1.3f, FX_SMOKE, 0x383438, 0x585058, 0.45f, 0, -1); }
    }
    for (int i = 0; i < MAX_PROJ; i++) if (g_proj[i].life > 0 && g_proj[i].type == WPN_ROCKET && frnd() < dt * 60) { float a[3]; const float z[3] = { 0, 0.6f, 0 }; track_point(g_proj[i].u - 1, g_proj[i].x, 0.9f, a); part_add(a, z, 0.7f, 0.25f, 1.1f, FX_SMOKE, 0xB0A8A8, 0x807880, 0.5f, 0, -0.5f); }
    part_step(dt); float sd[3]; for (int e = 0; e < 3; e++) sd[e] = s_p[e]; s_glare += ((g_garage < 0 && !g_td->night && dot3(g_look.sun, s_cf) > 0.4f ? sun_at(sd) : 0) - s_glare) * fminf(1, dt * 8);
}
bool screen_at(const float p[3], float *x, float *y)
{
    float o[4]; for (int r = 0; r < 4; r++) o[r] = s_vp.m[r] * p[0] + s_vp.m[4 + r] * p[1] + s_vp.m[8 + r] * p[2] + s_vp.m[12 + r]; if (o[3] < 0.5f) return false; *x = W * 0.5f * (1 + o[0] / o[3]); *y = H * 0.5f * (1 - o[1] / o[3]); return true;
}
static void view(void)
{
    float up[3] = { 0, 1, 0 }, c = cosf(s_roll), s = sinf(s_roll); memcpy(s_cp, s_p, 12); cross(s_cf, up, s_cr); norm3(s_cr); cross(s_cr, s_cf, s_cu); for (int e = 0; e < 3; e++) { float r = s_cr[e] * c - s_cu[e] * s, u = s_cu[e] * c + s_cr[e] * s; s_cr[e] = r; s_cu[e] = u; }
    float f = s_focal / 200.f * 0.98f, n = 0.35f, z = 1700; s_tan = g_wide / f; m4 p = { { f / g_wide, 0, 0, 0, 0, f * W / H, 0, 0, 0, 0, -(z + n) / (z - n), -1, 0, 0, -2 * z * n / (z - n), 0 } }, v = { { s_cr[0], s_cu[0], -s_cf[0], 0, s_cr[1], s_cu[1], -s_cf[1], 0, s_cr[2], s_cu[2], -s_cf[2], 0, -dot3(s_cr, s_cp), -dot3(s_cu, s_cp), dot3(s_cf, s_cp), 1 } }; s_vp = m4_mul(&p, &v);
}
static bool ahead(const float p[3], float r) { float d[3] = { p[0] - s_cp[0], p[1] - s_cp[1], p[2] - s_cp[2] }, f = dot3(d, s_cf); return f > -r && fabsf(dot3(d, s_cr)) < f * s_tan * 1.1f + r * 1.4f; }

/* ── models ── */
static void model_on(void)
{
    int p = PR_MODEL; gl_use(p); glUniformMatrix4fv(UN(p, U_VP), 1, GL_FALSE, s_vp.m); glUniform3fv(UN(p, U_CAM), 1, s_cp); glUniform3fv(UN(p, U_SUN), 1, g_look.sun); glUniform3fv(UN(p, U_SUNC), 1, g_look.sunc); float k = 1.f / (g_far * g_far); glUniform2f(UN(p, U_FOG), g_look.dens * k, g_look.lin * k); glUniform3fv(UN(p, U_FOGC), 1, g_look.fog); glUniform4f(UN(p, U_EMIS), 1, 0, 0, 0);
}
static void light(const float p[3], float u)
{
    float t = u < -1e8f ? 0 : tunnel_k(u), sun = t > 0.9f ? 0 : sun_at(p) * (1 - t), l = g_td->night ? 0.16f + 0.75f * lamps_at(p) : 0; l = lerpf(l, 0.62f, t); float a[3], b[3], c[3]; for (int e = 0; e < 3; e++) { a[e] = g_look.sky[e] * lerpf(g_td->night ? 1.15f : 1.12f, 0.35f, t); b[e] = g_look.gnd[e] * lerpf(1.1f, 0.4f, t); c[e] = g_look.lamp[e] * l; }
    glUniform3fv(UN(PR_MODEL, U_SKY), 1, a); glUniform3fv(UN(PR_MODEL, U_GND), 1, b); glUniform3fv(UN(PR_MODEL, U_LAMP), 1, c); glUniform1f(UN(PR_MODEL, U_VIS), sun); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env[t > 0.5f]);
}
static void put(const mesh_t *m, const m4 *a) { glUniformMatrix4fv(UN(PR_MODEL, U_M), 1, GL_FALSE, a->m); gl_draw_model(m); }
static void ship_mesh(const ship_t *s, int lod)
{
    m4 a = m4_basis(s->pos, s->fwd, s->up); gl_bind(1, GL_TEXTURE_2D, g_tex[T_TEAM0 + s->team]); light(s->pos, s->u); if (s->hit_t > 0 && fmodf(s->hit_t * 14, 1) < 0.5f) glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0.30f, 0.12f, 0.10f); if (s->dead) glUniform4f(UN(PR_MODEL, U_EMIS), 0.1f, 0, 0, 0); put(&g_m_ship[s->team][lod], &a);
    if (lod == 0) for (int q = 0; q < 2; q++) { static float an[NSHIPS][2]; int i = (int)(s - g_ship); float *v = i >= 0 && i < NSHIPS ? &an[i][q] : &an[0][q]; *v += ((q ? s->ab_r : s->ab_l) ? 0.18f : -0.18f); *v = clampf(*v, 0, 1); m4 b = m4_move(FLAP_X, FLAP_Y, q ? NOZZLE_Z : -NOZZLE_Z), r = m4_rot(2, -0.95f * *v + 0.02f); b = m4_mul(&a, &b); b = m4_mul(&b, &r); put(&g_m_flap[q], &b); }
    glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0);
}
static void ship_shadow(const ship_t *s)
{
    frame_t f; track_frame(s->u, &f); if (s->x > f.hw + 2 || s->x < -f.hw - 2) return; float t = tunnel_k(s->u), sun = (1 - t) * sun_at(s->pos), h = dot3(s->pos, f.u) - dot3(f.p, f.u), c[3], w[3], r[3], a = dot3(s->fwd, f.u); for (int e = 0; e < 3; e++) { w[e] = s->fwd[e] - f.u[e] * a; c[e] = s->pos[e] - f.u[e] * (h - 0.05f); } norm3(w); cross(w, f.u, r);
    for (int pass = 0; pass < 2; pass++) { float k = pass ? 0.62f * sun : g_td->night ? 0.60f : 0.52f, z = pass ? 1.0f : 1.12f, o[3] = { c[0], c[1], c[2] }; if (k < 0.03f) continue; if (pass) { float ln = dot3(g_look.sun, f.u); if (ln < 0.1f) continue; float q = fminf(h / ln, 3.4f); for (int e = 0; e < 3; e++) o[e] -= (g_look.sun[e] - f.u[e] * ln) * q; float dx = dot3(g_look.sun, f.r) * q, lim = f.hw - fabsf(s->x - dx); k *= stepf(0.1f, 1.6f, lim); }
        float p[4][3]; static const float Q[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } }; for (int i = 0; i < 4; i++) for (int e = 0; e < 3; e++) p[i][e] = o[e] + w[e] * 3.9f * z * Q[i][0] + r[e] * 2.5f * z * Q[i][1]; fx_quad((const float (*)[3])p, FX_SHADOW, 0x04050A, k, 0); }
    if (!s->dead) { float p[4][3]; static const float Q[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } }; for (int i = 0; i < 4; i++) for (int e = 0; e < 3; e++) p[i][e] = c[e] + w[e] * 3.4f * Q[i][0] + r[e] * 2.4f * Q[i][1]; fx_quad((const float (*)[3])p, FX_GLOW, 0x40B8FF, g_td->night || t > 0.5f ? 0.34f : 0.16f, 1); }
}
static void glow_on(void) { gl_use(PR_GLOW); glUniformMatrix4fv(UN(PR_GLOW, U_VP), 1, GL_FALSE, s_vp.m); glUniform3fv(UN(PR_GLOW, U_CAM), 1, s_cp); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthMask(GL_FALSE); }
static void glow_off(void) { glDepthMask(GL_TRUE); glDisable(GL_BLEND); }
static void glow_put(const mesh_t *m, const m4 *a, uint32_t rgb, float white, float k) { float c[3]; rgbf(rgb, c); glUniformMatrix4fv(UN(PR_GLOW, U_M), 1, GL_FALSE, a->m); glUniform4f(UN(PR_GLOW, U_TINT), c[0], c[1], c[2], white); glUniform1f(UN(PR_GLOW, U_ALPHA), k); gl_draw_model(m); }
static uint32_t flame_rgb(const ship_t *s) { return s->turbo_t > 0 ? 0xFF50D0 : s->boost_t > 0 ? 0xFFA040 : 0x48B0FF; }
static void ship_light(const ship_t *s, float t, float d)
{
    if (s->dead) return; float a[3], fl = clampf(s->flame, 0, 1.6f) * (0.88f + 0.12f * sinf(t * 71 + s->hover_ph * 9)); uint32_t c = flame_rgb(s);
    for (int q = -1; q <= 1; q += 2) { on_ship(s, NOZZLE_X - 0.15f, NOZZLE_Y, NOZZLE_Z * (float)q, a); fx_bill(a, 0.45f + 0.55f * fl, FX_GLOW, c, 0.55f * fl + 0.12f, 1); fx_bill(a, 0.26f + 0.12f * fl, FX_GLOW, 0xFFFFFF, 0.75f * fl, 1); if (s->boost_t > 0) fx_bill(a, 1.5f, FX_STREAK, c, 0.55f, 1); }
    if (d < 90 && d > 9) for (int q = -1; q <= 1; q += 2) { on_ship(s, -2.12f, 0.27f, NOZZLE_Z * (float)q, a); fx_bill(a, 0.42f, FX_GLOW, 0xFF2818, 0.5f, 1); }
}
static void trail_draw(int i)
{
    const tr_t *t = s_tr[i]; int n = s_trn[i]; uint32_t c = mix_rgb(flame_rgb(&g_ship[i]), g_ship[i].turbo_t > 0 || g_ship[i].boost_t > 0 ? 0xFFFFFF : g_td->neon, 0.25f); if (n < 3) return;
    for (int q = 0; q < 2; q++) { float e0[2][3] = { { 0 } }; for (int j = 0; j < n; j++) { const float *a = t[j > 0 ? j - 1 : 0].p[q], *b = t[j < n - 1 ? j + 1 : j].p[q], *m = t[j].p[q]; float d[3], v[3], w[3], p[4][3]; for (int e = 0; e < 3; e++) { d[e] = b[e] - a[e]; v[e] = s_cp[e] - m[e]; } cross(d, v, w); norm3(w); float f = (float)j / (float)(TRN - 1), wd = lerpf(0.13f, 0.03f, f), x[2][3]; for (int e = 0; e < 3; e++) { x[0][e] = m[e] - w[e] * wd; x[1][e] = m[e] + w[e] * wd; } if (j) { float g = (float)(j - 1) / (float)(TRN - 1), k0 = t[j - 1].k * (1 - g) * (1 - g), k1 = t[j].k * (1 - f) * (1 - f); memcpy(p[0], e0[0], 12); memcpy(p[1], e0[1], 12); memcpy(p[2], x[1], 12); memcpy(p[3], x[0], 12); const float k[4] = { k0, k0, k1, k1 }; fx_quad2((const float (*)[3])p, FX_TRAIL, c, k, 1); } memcpy(e0, x, sizeof x); } }
}

void render_scene(float t)
{
    static ship_t show; const bool alone = g_garage >= 0 || g_icon;
    if (alone) {                                       /* one ship on the start straight, seen from all round */
        const float uu = g_td->night ? 60.f : 96.f; frame_t f; track_frame(uu, &f); show = g_ship[0]; show.u = uu; show.x = 0; show.team = g_garage >= 0 ? g_garage : g_team; show.dead = false; show.hit_t = show.shield_t = 0; show.ab_l = show.ab_r = false; show.flame = 0.7f; show.boost_t = show.turbo_t = 0; memcpy(show.fwd, f.t, 12); memcpy(show.up, f.u, 12); memcpy(show.right, f.r, 12); for (int e = 0; e < 3; e++) show.pos[e] = f.p[e] + f.u[e] * (1.0f + 0.05f * sinf(t * 2));
        float an = (g_icon ? g_angle : g_angle + t * 24) * RAD, d = g_garage >= 0 ? 9.6f : g_dist, p[3]; for (int e = 0; e < 3; e++) p[e] = show.pos[e] + d * (f.t[e] * cosf(an) + f.r[e] * sinf(an)) + (g_icon ? 2.6f : 2.0f) * (e == 1); memcpy(s_p, p, 12); for (int e = 0; e < 3; e++) s_cf[e] = show.pos[e] - p[e] + (e == 1 ? 0.15f : 0) - (g_garage >= 0 ? s_cr[e] * 2.9f : 0); norm3(s_cf); s_roll = g_icon ? 0.10f : 0; s_focal = g_icon ? 300 : 300;
    }
    view(); g_tris = g_calls = 0; memset(g_by, 0, sizeof g_by); gl_scene(true); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE); glDisable(GL_BLEND); if (g_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE); glFrontFace(GL_CCW); glClearColor(g_look.fog[0], g_look.fog[1], g_look.fog[2], 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const ship_t *on[NSHIPS]; float ds[NSHIPS]; int n = 0; if (alone) { on[0] = &show; ds[0] = 5; n = 1; } else for (int i = 0; i < NSHIPS; i++) { const ship_t *s = &g_ship[i]; float d = hypotf(s->pos[0] - s_cp[0], s->pos[2] - s_cp[2]); if (d < 420 && ahead(s->pos, 4)) { ds[n] = d; on[n++] = s; } }
    model_on(); for (int i = 0; i < n; i++) { int nearer = 0; for (int j = 0; j < n; j++) nearer += ds[j] < ds[i]; ship_mesh(on[i], ds[i] < 24 && nearer < 1 ? 0 : ds[i] < 62 && nearer < 4 ? 1 : 2); }      /* the nearest in full, three more nearly so */
    gl_bind(1, GL_TEXTURE_2D, g_tex[T_TEAM0]); if (!alone) for (int i = 0; i < MAX_PROJ; i++) { const proj_t *q = &g_proj[i]; if (q->life <= 0) continue; float p[3]; track_point(q->u, q->x, q->type == WPN_ROCKET ? 0.9f : 0.5f, p); if (hypotf(p[0] - s_cp[0], p[2] - s_cp[2]) > 260 || !ahead(p, 2)) continue; frame_t f; track_frame(q->u, &f); m4 a = m4_basis(p, f.t, f.u), r = m4_rot(q->type == WPN_ROCKET ? 0 : 1, t * (q->type == WPN_ROCKET ? 9 : 2)); a = m4_mul(&a, &r); light(p, q->u); put(q->type == WPN_ROCKET ? &g_m_rocket : &g_m_mine, &a); }
    world_draw(&s_vp, s_cp, s_cf, t); sky_draw(&s_vp, s_cp); world_after(&s_vp, s_cp, s_cf, t);
    /* light and air */
    fx_begin(s_cp, s_cr, s_cu, s_cf); world_lights(s_cp, t); for (int i = 0; i < n; i++) if (ds[i] < 150 && !on[i]->dead) ship_shadow(on[i]); fx_flush(&s_vp);
    glow_on(); for (int i = 0; i < n; i++) { const ship_t *s = on[i]; if (s->dead || ds[i] > 170) continue; float len = 0.35f + clampf(s->flame, 0, 1.6f) * (1.15f + 0.22f * sinf(t * 83 + (float)i * 2) + 0.15f * sinf(t * 131)); m4 a = m4_basis(s->pos, s->fwd, s->up), b = m4_move(NOZZLE_X, NOZZLE_Y, 0), c = m4_scale(len, 1, 1); a = m4_mul(&a, &b); a = m4_mul(&a, &c); glow_put(&g_m_flame, &a, flame_rgb(s), 0.9f, 0.85f); }
    for (int i = 0; i < n; i++) if (on[i]->shield_t > 0) { const ship_t *s = on[i]; m4 a = m4_basis(s->pos, s->fwd, s->up), c = m4_scale(3.7f, 1.35f, 2.35f); a = m4_mul(&a, &c); float k = stepf(0, 0.5f, s->shield_t) * (s->shield_t < 1.2f ? 0.55f + 0.45f * sinf(t * 26) : 1); glow_put(&g_m_ball, &a, 0x40D0FF, -1, 0.80f * k); } glow_off();
    if (!alone) for (int i = 0; i < NSHIPS; i++) if (hypotf(g_ship[i].pos[0] - s_cp[0], g_ship[i].pos[2] - s_cp[2]) < 190) trail_draw(i);
    if (!alone) for (int i = 0; i < MAX_PROJ; i++) { const proj_t *q = &g_proj[i]; if (q->life <= 0) continue; float p[3]; track_point(q->u - (q->type == WPN_ROCKET ? 0.8f : 0), q->x, q->type == WPN_ROCKET ? 0.9f : 0.7f, p); if (!ahead(p, 2)) continue; if (q->type == WPN_ROCKET) { fx_bill(p, 1.5f, FX_GLOW, 0xFF9030, 0.9f, 1); fx_bill(p, 2.4f, FX_STREAK, 0xFFC080, 0.5f, 1); } else { float b = 0.45f + 0.55f * stepf(0, 1, sinf(t * 9 + (float)i)); fx_bill(p, 1.0f, FX_GLOW, 0xFF2810, 0.8f * b, 1); } }
    for (int i = 0; i < n; i++) ship_light(on[i], t, ds[i]); if (!alone) part_draw();
    const ship_t *w = &g_ship[g_watch]; if (!alone && g_state != ST_TITLE && (w->boost_t > 0 || w->va > 80)) { float k = clampf((w->va - 80) / 60, 0, 0.35f) + (w->boost_t > 0 ? 0.40f : 0); static uint32_t r; for (int i = 0; i < 26; i++) { r = (uint32_t)i * 7919u + (uint32_t)(t * 24 + (float)i * 0.37f) * 104729u; r ^= r >> 13; r *= 2654435761u; r ^= r >> 15; float an = (float)(r & 1023) / 1023 * PI2, ra = 3.6f + 3.5f * (float)(r >> 10 & 255) / 255, z = 17 - 15 * fmodf(t * 24 + (float)i * 0.37f, 1), a[3], b[3]; if (sinf(an) < -0.2f || sinf(an) > 0.62f || ra < 4.2f) continue; for (int e = 0; e < 3; e++) { a[e] = s_cp[e] + s_cf[e] * z + (s_cr[e] * cosf(an) + s_cu[e] * sinf(an)) * ra; b[e] = a[e] + s_cf[e] * 2.6f; } fx_line(a, b, 0.045f, FX_TRAIL, 0xD8ECFF, k * 0.55f); } }      /* air rushing by */
    if (s_glare > 0.02f) { float p[3]; for (int e = 0; e < 3; e++) p[e] = s_cp[e] + g_look.sun[e] * 300; fx_bill(p, 78, FX_GLOW, 0xFFC080, 0.50f * s_glare, 1); fx_bill(p, 26, FX_GLOW, 0xFFFFFF, 0.7f * s_glare, 1); float q[4][3]; static const float Q[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } }; for (int i = 0; i < 4; i++) for (int e = 0; e < 3; e++) q[i][e] = p[e] + s_cr[e] * 190 * Q[i][0] + s_cu[e] * 34 * Q[i][1]; fx_quad((const float (*)[3])q, FX_STREAK, 0xFFD8A0, 0.36f * s_glare, 1);      /* low and wide: the GPU pays for every point of it */ }
    fx_flush(&s_vp); glDepthMask(GL_TRUE); gl_scene(false);
}
