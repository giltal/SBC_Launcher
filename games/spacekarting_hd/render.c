/* Space Karting HD: the camera, the karts with their flames and shadows, the scene. */
#include "hd.h"

#define FOCAL 470.f                                    /* at 480 lines: as the original's 235 at 240 */
#define CAM_BACK 8.4f
#define CAM_UP 2.55f
static float s_h, s_y, s_fov = 1, s_shake, s_roll, s_clock;
static m4 s_vp; static float s_cam[3], s_right[3], s_up[3], s_fwd[3];
static const float k_head[MAX_KARTS][3] = { { -0.32f, 0.70f, 0 }, { -0.28f, 0.66f, 0 }, { -0.22f, 0.66f, 0 }, { -0.24f, 0.66f, 0 } }, k_fan[MAX_KARTS][3] = { { 0, 0, 0 }, { -1.72f, 0.12f, 0 }, { 0, 0, 0 }, { -1.45f, 0.42f, 0 } };
static const uint32_t k_flame[MAX_KARTS] = { 0x3C9CFF, 0xFF8A28, 0xB050FF, 0xFF50B0 };

void render_look(void)
{
    bool nn = g_trk != &k_tracks[0]; look_t *l = &g_look; float q = sqrtf(g_sun[0] * g_sun[0] + g_sun[1] * g_sun[1] + g_sun[2] * g_sun[2]); for (int k = 0; k < 3; k++) g_sun[k] /= q;
    static const float day[4][3] = { { 1.95f, 1.70f, 1.34f }, { 0.78f, 0.88f, 1.06f }, { 0.66f, 0.54f, 0.44f }, { 0, 0, 0 } }, dusk[4][3] = { { 1.75f, 1.12f, 0.86f }, { 0.86f, 0.72f, 1.18f }, { 0.52f, 0.36f, 0.56f }, { 0, 0, 0 } }; const float (*s)[3] = nn ? dusk : day;
    memcpy(l->sun, s[0], 12); memcpy(l->sky, s[1], 12); memcpy(l->gnd, s[2], 12); memcpy(l->emis, s[3], 12); rgbf(mix_rgb(g_trk->fog, nn ? 0xC06A88 : 0xD8D4D0, 0.35f), l->fog); l->dens = nn ? 5.2e-6f : 4.2e-6f;
}
/* what every program must know this frame */
static void frame(const float cam[3], float yaw, float pitch, float roll, float focal)
{
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), r[3] = { -sy, 0, cy }, u[3] = { -sp * cy, cp, -sp * sy }, f[3] = { cp * cy, sp, cp * sy }, cr = cosf(roll), sr = sinf(roll);
    for (int k = 0; k < 3; k++) { s_right[k] = r[k] * cr + u[k] * sr; s_up[k] = u[k] * cr - r[k] * sr; s_fwd[k] = f[k]; s_cam[k] = cam[k]; }
    m4 v = m4_id(), p = { { 0 } }, mv = m4_move(-cam[0], -cam[1], -cam[2]); for (int k = 0; k < 3; k++) { v.m[k * 4] = s_right[k]; v.m[k * 4 + 1] = s_up[k]; v.m[k * 4 + 2] = -s_fwd[k]; }
    const float n = 0.35f, z = 1200; p.m[0] = 2 * focal / (W * g_wide); p.m[5] = 2 * focal / H; p.m[10] = -(z + n) / (z - n); p.m[11] = -1; p.m[14] = -2 * z * n / (z - n); s_vp = m4_mul(&v, &mv); s_vp = m4_mul(&p, &s_vp);
    for (int i = 0; i < PR_COUNT; i++) {
        if (i == PR_SKY || i == PR_TEX || i == PR_POST) continue;
        gl_use(i); glUniformMatrix4fv(UN(i, U_VP), 1, GL_FALSE, s_vp.m); glUniform3fv(UN(i, U_CAM), 1, cam); glUniform2f(UN(i, U_FOG), g_look.dens, 3.5e-4f); glUniform3fv(UN(i, U_FOGC), 1, g_look.fog); if (i > PR_MODEL && i != PR_TUNNEL && i != PR_FAR) continue;
        glUniform3fv(UN(i, U_SUN), 1, g_sun); glUniform3fv(UN(i, U_SUNC), 1, g_look.sun); glUniform3fv(UN(i, U_SKY), 1, g_look.sky); glUniform3fv(UN(i, U_GND), 1, g_look.gnd);
    }
    gl_scene(true); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); if (g_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE); glClearColor(g_look.fog[0], g_look.fog[1], g_look.fog[2], 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); fx_begin(cam, s_right, s_up, s_fwd); g_tris = g_calls = 0; memset(g_by, 0, sizeof g_by);
}
void render_cam_reset(int v) { const kart_t *k = &g_w.k[v]; s_h = k->h; s_y = k->y + CAM_UP; s_fov = 1; s_shake = s_roll = 0; part_reset(); }
void render_cam_follow(int v, float dt)
{
    const kart_t *k = &g_w.k[v]; s_h = wrapf(s_h + wrapf(k->h - s_h) * fminf(1.f, 3.6f * dt)); s_y += (k->y + CAM_UP - s_y) * fminf(1.f, 5.f * dt); s_shake *= expf(-5.f * dt);
    float f = 1.02f - 0.10f * clampf(k->v / V_TOP, 0, 1) - (k->boost_t > 0 ? 0.20f * k->boost_lv : 0); s_fov += (f - s_fov) * fminf(1.f, (f < s_fov ? 6.f : 2.5f) * dt); s_roll += (-k->yr * 0.075f - s_roll) * fminf(1.f, 4.f * dt);
}
void render_shake(float k) { s_shake = fmaxf(s_shake, k); }

/* ── a kart ── */
static void kart_at(const kart_t *k, float a, float o[6]) { kart_pose(k, a, s_cam[0], o); o[1] += 0.05f * sinf(s_clock * 3.1f + (float)k->kind * 1.7f); o[5] += 0.02f * sinf(s_clock * 2.3f + (float)k->kind); if (k->stall_t > 0) o[5] += 0.10f * sinf(s_clock * 23); }
static void kart_solid(const kart_t *k, const m4 *m, float dist, float turn, float extra)
{
    const kartm_t *q = &g_km[k->kind]; int l = dist < 0 ? 0 : dist < 15 ? 1 : 2; gl_use(PR_MODEL); model_put(&q->body[l], m);
    if (dist < 160) { const float *h = k_head[k->kind]; m4 a = m4_move(h[0], h[1], h[2]), r = m4_rot(1, -turn), t; t = m4_mul(m, &a); t = m4_mul(&t, &r); r = m4_rot(0, turn * 0.35f + extra); t = m4_mul(&t, &r); r = m4_scale(1.08f, 1.08f, 1.08f); t = m4_mul(&t, &r); model_put(&q->head[l > 1], &t); }
    if (q->fan.ni && dist < 40) { const float *f = k_fan[k->kind]; m4 a = m4_move(f[0], f[1], f[2]), r = m4_rot(0, s_clock * 23.f), t = m4_mul(m, &a); t = m4_mul(&t, &r); model_put(&q->fan, &t); }
}
static void kart_flames(int kind, const m4 *m, float power, float boost, float h)
{
    (void)h; uint32_t c = boost > 0 ? mix_rgb(k_flame[kind], 0x60F0FF, 0.35f) : k_flame[kind];
    for (int i = 0; i < 3; i++) {
        const float *e = k_exhaust[kind][i]; if (e[3] <= 0) continue; float fl = 0.88f + 0.12f * sinf(s_clock * 71 + (float)i * 2.1f) + 0.08f * sinf(s_clock * 113), len = (0.35f + 1.9f * power + 2.6f * boost) * fl * (0.55f + 1.3f * e[3]), w[3];
        m4 t = m4_move(e[0] + 0.05f, e[1], e[2]), s = m4_scale(len, e[3] * (0.85f + 0.4f * boost), e[3] * (0.85f + 0.4f * boost)); t = m4_mul(m, &t); m4 b = m4_mul(&t, &s); glow_put(&g_km[kind].flame, &b, c, 0.55f, 0.42f + 0.25f * power); s = m4_scale(len * 0.55f, e[3] * 0.55f, e[3] * 0.55f); b = m4_mul(&t, &s); glow_put(&g_km[kind].flame, &b, 0xE8F4FF, 0.6f, 0.62f);
        m4_apply(m, e, w); fx_bill(w[0], w[1], w[2], e[3] * (3.4f + 1.5f * boost), FX_GLOW, c, 0.34f + 0.18f * power, 1);
    }
}
static void ground_shadow(int kind, const float o[6])
{
    float h = o[1], k = 0.80f * stepf(46, 2, h), r = SHH * (1 + h * 0.018f), ch = cosf(o[3]), sh = sinf(o[3]), q[4][3], y = trk_in_tunnel(wrap_pos(o[0])) ? 0.06f : 0.17f; static const float c[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    for (int i = 0; i < 4; i++) { float X = c[i][0] * r, Z = c[i][1] * r * cosf(o[5] * 0.7f); q[i][0] = o[0] + ch * X - sh * Z; q[i][1] = y; q[i][2] = o[2] + sh * X + ch * Z; } fx_quad((const float (*)[3])q, FX_SHADOW0 + kind, 0, k, 0);
}
static void blend(bool light) { glEnable(GL_BLEND); glDepthMask(GL_FALSE); if (light) glBlendFunc(GL_ONE, GL_ONE); else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
static void bolt(const float a[3], float r, uint32_t c) { float p[3], q[3]; for (int e = 0; e < 3; e++) p[e] = a[e] + r * (frnd() * 2 - 1); for (int i = 0; i < 4; i++) { for (int e = 0; e < 3; e++) q[e] = p[e] + 0.7f * r * (frnd() - 0.5f) * 1.6f; fx_line(p, q, 0.20f, FX_STREAK, c, 0.9f); memcpy(p, q, 12); } }

static void objects(bool light)
{
    for (int i = 0; i < MAX_OBJ; i++) {
        const obj_t *o = &g_w.obj[i]; if (!o->on) continue; float x = s_cam[0] + wrapx(o->p[0] - s_cam[0]), y = o->p[1], z = o->p[2], h = atan2f(o->v[2], o->v[0]), t = s_clock; if (fabsf(x - s_cam[0]) > 350) continue;
        if (!light) {
            m4 m = m4_pose(x, y, z, h, 0, t * 6); if (o->type == OB_SEEKER) { m4 s = m4_scale(1.35f, 1.35f, 1.35f); m = m4_mul(&m, &s); light_at(o->p[0], y, z); model_put(&g_m_seeker, &m); } else if (o->type == OB_MINE) { m = m4_pose(x, y, z, t * 1.3f, t * 0.7f, 0); light_at(o->p[0], y, z); glUniform4f(UN(PR_MODEL, U_EMIS), 0.4f + 0.9f * stepf(0.2f, 0.9f, sinf(t * 7)), 0, 0, 0); model_put(&g_m_mine, &m); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0); }
            else if (o->type == OB_WELL) { m4 s = m4_scale(1.5f, 1.5f, 1.5f); m = m4_mul(&m, &s); glow_put(&g_m_ball, &m, 0x0A0014, 0, 1); }
            continue;
        }
        switch (o->type) {
        case OB_SEEKER: fx_bill(x, y, z, 3.0f, FX_GLOW, 0x20D8FF, 0.8f, 1); part_add(x - cosf(h), y, z - sinf(h), o->v[0] * 0.2f, 0, o->v[2] * 0.2f, 0.5f, 0.55f, 0.1f, FX_GLOW, 0x60F0FF, 0x1040FF, 1, 0); break;
        case OB_FLARE: fx_bill(x, y, z, 2.6f, FX_STAR, 0xFFD070, 1, 1); fx_bill(x, y, z, 1.6f, FX_GLOW, 0xFF8020, 0.9f, 1); part_add(x, y, z, o->v[0] * 0.3f, 0, o->v[2] * 0.3f, 0.35f, 0.5f, 0.1f, FX_GLOW, 0xFFC040, 0xFF2000, 1, 0); break;
        case OB_MINE: fx_bill(x, y, z, 3.4f, FX_GLOW, 0xFF2818, 0.25f + 0.55f * stepf(0.2f, 0.9f, sinf(t * 7)), 1); break;
        case OB_WELL: { float r = 7.f + sinf(t * 4); for (int k = 0; k < 3; k++) { float q[4][3]; for (int e = 0; e < 4; e++) { float a = PI_F / 4 + PI_F / 2 * (float)e - t * (2.2f + (float)k), R = r * (1 - 0.22f * (float)k) * 1.4142f, u = R * cosf(a), v = R * sinf(a); for (int j = 0; j < 3; j++) q[e][j] = (j == 0 ? x : j == 1 ? y : z) + s_right[j] * u + s_up[j] * v; } fx_quad((const float (*)[3])q, FX_SWIRL, k == 1 ? 0xFF60E0 : 0x8030FF, 0.6f, 1); } fx_bill(x, y, z, 2.6f, FX_HALO, 0xE0B0FF, 1, 1); break; }
        }
    }
}
/* sparks, smoke and spray that karts leave */
static void leave(const kart_t *k, const m4 *m, const float o[6], float dt, float dist)
{
    float fx = cosf(o[3]), fz = sinf(o[3]), w[3], n; if (dist > 130) return;
    n = dt * (k->boost_t > 0 ? 60.f : 0); static float acc[MAX_KARTS]; acc[k->kind] += n; while (acc[k->kind] > 1) { acc[k->kind] -= 1; const float *e = k_exhaust[k->kind][frnd() < 0.5f ? 0 : 1]; const float p[3] = { e[0] - 0.8f - frnd() * 1.5f, e[1] + (frnd() - 0.5f) * 0.3f, e[2] + (frnd() - 0.5f) * 0.3f }; m4_apply(m, p, w); part_add(w[0], w[1], w[2], fx * k->v * 0.55f, (frnd() - 0.5f) * 2, fz * k->v * 0.55f, 0.28f + 0.2f * frnd(), 0.24f, 0.05f, FX_GLOW, 0x60C8FF, k_flame[k->kind], 1, 0); }
    if (o[1] < 5.f && k->v > 20 && !trk_in_tunnel(wrap_pos(o[0]))) { static float d[MAX_KARTS]; d[k->kind] += dt * 34 * (1 - o[1] / 5.5f); while (d[k->kind] > 1) { d[k->kind] -= 1; float lat = trk_lat(o[0], o[2], NULL), X = wrap_pos(o[0]), rc = 9.f * sinf(X * PI2 * 9.f / LOOP_L) + 4.f * sinf(X * PI2 * 23.f / LOOP_L); bool wet = fabsf(lat - rc) < 5; float s = frnd() < 0.5f ? -1 : 1; if (wet) part_add(o[0] - fx, 0.2f, o[2] - fz, fx * k->v * 0.5f - fz * s * 5, 5 + 3 * frnd(), fz * k->v * 0.5f + fx * s * 5, 0.5f, 0.35f, 0.9f, FX_SMOKE, 0xE8F8FF, 0xC0E0F0, 0.35f, 14); else part_add(o[0] - fx, 0.3f, o[2] - fz, fx * k->v * 0.35f - fz * s * 4, 1.6f, fz * k->v * 0.35f + fx * s * 4, 0.9f, 0.6f, 2.3f, FX_SMOKE, mix_rgb(g_trk->sand[0], 0xFFFFFF, 0.25f), g_trk->sand[0], 0, 0); } }
    if (k->stall_t > 0 || k->spin_t > 0.1f) { if (frnd() < dt * 40) part_add(o[0], o[1] + 0.5f, o[2], fx * k->v * 0.7f, 2, fz * k->v * 0.7f, 0.9f, 0.5f, 1.6f, FX_SMOKE, 0x606068, 0x202024, 0, 0); if (k->stall_t > 0) bolt(o, 1.6f, 0xA0C0FF); }
    if (k->wall_t > 0.1f) for (int i = 0; i < 2; i++) { float lat = trk_lat(o[0], o[2], NULL), s = lat > 0 ? 1 : -1; part_add(o[0] + fx * frnd(), o[1] + frnd() - 0.5f, o[2] + s * 1.4f, fx * k->v * 0.7f + 6 * (frnd() - 0.5f), 8 * frnd(), fz * k->v * 0.7f - s * 9 * frnd(), 0.45f, 0.10f, 0.03f, FX_STREAK, 0xFFF0C0, 0xFF6010, 1, 22); }
}
void render_event(const event_t *e, int view)
{
    const kart_t *k = &g_w.k[e->kart]; float x = k->x, y = k->y, z = k->z, vx = cosf(k->h) * k->v, vz = sinf(k->h) * k->v; bool me = e->kart == view;
#define BURST(n, sp, life, r, cell, c0, c1, gr) for (int i = 0; i < (n); i++) { float a = PI2 * frnd(), b = frnd() * 2 - 1, q = sqrtf(1 - b * b), s = (sp) * (0.4f + 0.6f * frnd()); part_add(x, y, z, vx * 0.8f + s * q * cosf(a), s * b + 2, vz * 0.8f + s * q * sinf(a), (life) * (0.6f + 0.4f * frnd()), r, (r) * 0.3f, cell, c0, c1, 1, gr); }
    switch (e->type) {
    case EV_HIT: BURST(46, 19, 0.8f, 0.13f, FX_STREAK, 0xFFF4C0, 0xFF5010, 16) part_add(x, y, z, vx * 0.8f, 0, vz * 0.8f, 0.45f, 1, 7, FX_WAVE, 0xFFD890, 0xFF5010, 1, 0); part_add(x, y, z, vx * 0.8f, 0, vz * 0.8f, 0.3f, 4.5f, 6, FX_GLOW, 0xFFF0C0, 0xFF6020, 1, 0); for (int i = 0; i < 7; i++) part_add(x, y, z, vx * 0.7f + 6 * (frnd() - 0.5f), 3 * frnd(), vz * 0.7f + 6 * (frnd() - 0.5f), 1.1f, 0.9f, 2.6f, FX_SMOKE, 0x706058, 0x201C1C, 0, 0); if (me) s_shake = 1; break;
    case EV_LASER: BURST(20, 12, 0.5f, 0.10f, FX_STREAK, 0xFFC0C0, 0xFF1020, 10) if (me) s_shake = 0.7f; break;
    case EV_BLOCK: part_add(x, y, z, vx, 0, vz, 0.5f, 1.8f, 6, FX_WAVE, 0xA0E0FF, 0x3060FF, 1, 0); BURST(18, 12, 0.5f, 0.10f, FX_STREAK, 0xC0F0FF, 0x3070FF, 6) break;
    case EV_STALL: part_add(x, y, z, vx * 0.6f, 0, vz * 0.6f, 0.6f, 1, 9, FX_WAVE, 0xC0D0FF, 0x5030FF, 1, 0); if (me) s_shake = 0.6f; break;
    case EV_PICK: BURST(20, 7, 0.6f, 0.45f, FX_STAR, 0xFFFFFF, item_rgb(e->a), 0) part_add(x, y, z, vx, 0, vz, 0.4f, 1, 4, FX_HALO, item_rgb(e->a), item_rgb(e->a), 1, 0); break;
    case EV_RING: BURST(18, 9, 0.5f, 0.22f, FX_GLOW, 0xC0F0FF, 0x30A0FF, 0) part_add(x, y, z, vx, 0, vz, 0.35f, 2, 6, FX_HALO, 0x90F0FF, 0x3060FF, 1, 0); break;
    case EV_USE: part_add(x, y, z, vx, 0, vz, 0.4f, 1, 4.5f, FX_HALO, item_rgb(e->a), item_rgb(e->a), 1, 0); break;
    case EV_DOOR: BURST(30, 13, 0.7f, 0.12f, FX_STREAK, 0xFFE0A0, 0xFF6000, 18) if (me) s_shake = 1; break;
    case EV_BUMP: BURST(12, 9, 0.4f, 0.09f, FX_STREAK, 0xFFF0C0, 0xFF9030, 14) if (me || e->a == view) s_shake = fmaxf(s_shake, 0.4f); break;
    case EV_WALL: if (me) s_shake = fmaxf(s_shake, 0.25f); break;
    }
}
void render_scene(int view, float alpha, float dt)
{
    const kart_t *k = &g_w.k[view]; float o[MAX_KARTS][6], cam[3], ch = cosf(s_h), sh = sinf(s_h), pitch = -6.f * RAD; m4 m[MAX_KARTS]; s_clock += dt; if (s_clock > 2000) s_clock -= 2000; part_step(dt);
    kart_pose(k, alpha, k->x, o[0]); cam[0] = o[0][0] - ch * CAM_BACK; cam[1] = s_y; cam[2] = o[0][2] - sh * CAM_BACK;
    { env_t e; trk_env(cam[0], &e); float lim = env_lat(&e, cam[1]) + KART_HALF - 1.4f, cl = trk_lat(cam[0], cam[2], NULL); if (fabsf(cl) > lim) cam[2] = trk_z(cam[0], cl > 0 ? lim : -lim); cam[1] = clampf(cam[1], 1.5f, e.ymax + 1.f); }
    float sk = s_shake * s_shake * 0.30f; for (int e = 0; e < 3; e++) cam[e] += sk * (frnd() - 0.5f) * 2;
    float vib = k->boost_t > 0 ? 0.012f : 0; cam[1] += vib * (frnd() - 0.5f);
    frame(cam, s_h, pitch, s_roll, FOCAL * s_fov);
    float dist[MAX_KARTS]; bool vis[MAX_KARTS]; int later = -1;
    glUniform1f((gl_use(PR_MODEL), UN(PR_MODEL, U_ALPHA)), 1); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0);
    for (int i = 0; i < g_w.nk; i++) {
        const kart_t *q = &g_w.k[i]; kart_at(q, alpha, o[i]); float dx = o[i][0] - cam[0], dz = o[i][2] - cam[2], f = dx * ch + dz * sh; dist[i] = f; vis[i] = f > -3 && f < 500; if (!vis[i]) continue; m[i] = m4_pose(o[i][0], o[i][1], o[i][2], o[i][3], o[i][4], o[i][5]);
        float turn = clampf(q->yr * 0.62f, -0.8f, 0.8f); if (q->phase_t > 0) { later = i; continue; }
        light_at(wrap_pos(o[i][0]), o[i][1], o[i][2]); if (q->hit_t > 0.7f) glUniform4f(UN(PR_MODEL, U_EMIS), 1, (q->hit_t - 0.7f) * 2, (q->hit_t - 0.7f), (q->hit_t - 0.7f)); else if (q->stall_t > 0) glUniform4f(UN(PR_MODEL, U_EMIS), 0.1f, 0, 0, 0.05f); kart_solid(q, &m[i], f, turn, 0); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0);
    }
    objects(false); world_draw(&s_vp, cam, s_h, g_w.race_t);
    for (int i = 0; i < g_w.nk; i++) if (vis[i] && dist[i] < 200) ground_shadow(g_w.k[i].kind, o[i]);
    fx_flush(&s_vp);
    for (int i = 0; i < g_w.nk; i++) if (vis[i] && g_w.k[i].phase_t > 0) { const kart_t *q = &g_w.k[i]; (void)later; blend(false); gl_use(PR_MODEL); light_at(wrap_pos(o[i][0]), o[i][1], o[i][2]); glUniform1f(UN(PR_MODEL, U_ALPHA), 0.30f + 0.12f * sinf(s_clock * 14)); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0.15f, 0.55f, 0.75f); kart_solid(q, &m[i], dist[i], 0, 0); glUniform1f(UN(PR_MODEL, U_ALPHA), 1); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0); }
    world_fx(cam, s_h, g_w.race_t); objects(true); blend(true);
    for (int i = 0; i < g_w.nk; i++) {
        const kart_t *q = &g_w.k[i]; if (!vis[i]) continue; bool on = q->stall_t <= 0; float pw = on ? clampf(q->v / V_TOP, 0.12f, 1.1f) : 0; if (dist[i] < 260 && on) kart_flames(q->kind, &m[i], pw, q->boost_t > 0 ? clampf(q->boost_t * 3, 0, 1) : 0, 0); blend(true);
        if (dist[i] < 90) for (int s = -1; s <= 1; s += 2) for (int e = 0; e < 2; e++) { const float *p = k_podpos[q->kind][e], a[3] = { p[0], p[1] - 0.18f, p[2] * (float)s }; float w[3]; m4_apply(&m[i], a, w); if (on) fx_bill(w[0], w[1], w[2], 0.62f, FX_GLOW, k_flame[q->kind], 0.5f, 1); }
        if (q->shield_t > 0) { m4 s = m4_scale(2.75f, 1.75f, 2.1f), b = m4_mul(&m[i], &s); float kk = q->shield_t < 1.5f && sinf(s_clock * 26) < 0 ? 0.4f : 1; glow_put(&g_m_ball, &b, 0x3090FF, -1.0f, 0.85f * kk); fx_bill(o[i][0], o[i][1] + 0.2f, o[i][2], 3.1f, FX_HEX, 0x50B0FF, 0.0f, 1); fx_bill(o[i][0], o[i][1] + 0.2f, o[i][2], 3.3f, FX_HALO, 0x60B8FF, 0.45f * kk, 1); }
        if (q->magnet_t > 0) { int t = -1; float bd = 160; for (int j = 0; j < g_w.nk; j++) { float d = g_w.k[j].prog - q->prog; if (j != i && d > 0 && d < bd) { bd = d; t = j; } } if (t >= 0) { fx_line(o[i], o[t], 1.0f, FX_STREAK, 0xFF60C0, 0.7f); fx_line(o[i], o[t], 2.6f, FX_STREAK, 0xC030FF, 0.35f + 0.2f * sinf(s_clock * 30)); } fx_bill(o[i][0], o[i][1], o[i][2], 3, FX_HALO, 0xFF60C0, 0.5f, 1); }
        leave(q, &m[i], o[i], dt, dist[i]);
    }
    part_draw(); fx_flush(&s_vp); gl_scene(false);
}
/* one kart turning on the spot, for choosing a driver */
void render_showroom(int kind, float t, bool lit)
{
    s_clock = t; (void)lit; float cam[3] = { -9.6f, 2.05f, 0.0f }; float a = t * 0.55f + 2.45f; look_t keep = g_look; g_look.dens = 0;
    frame(cam, -0.25f, -5.5f * RAD, 0, 590); float x = 0, z = 0; m4 m = m4_pose(x, 0.62f + 0.06f * sinf(t * 2), z, a, 0.02f * sinf(t * 1.3f), 0.03f * sinf(t * 1.7f)); kart_t k = { .kind = kind };
    const float sky[3] = { 0.85f, 0.90f, 1.05f }, gnd[3] = { 0.30f, 0.32f, 0.38f }, sun[3] = { 1.5f, 1.4f, 1.25f }; gl_use(PR_MODEL); glUniform3fv(UN(PR_MODEL, U_SKY), 1, sky); glUniform3fv(UN(PR_MODEL, U_GND), 1, gnd); glUniform3fv(UN(PR_MODEL, U_SUNC), 1, sun); glUniform1f(UN(PR_MODEL, U_VIS), 1); glUniform1f(UN(PR_MODEL, U_ALPHA), 1); glUniform4f(UN(PR_MODEL, U_EMIS), 1, 0, 0, 0); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env[0]);
    kart_solid(&k, &m, 5, 0.5f * sinf(t * 0.8f), 0); { m4 p = m4_pose(0, -0.62f, 0, t * -0.3f, 0, 0), s = m4_scale(1.0f, 1, 1.0f); p = m4_mul(&p, &s); model_put(&g_m_pad, &p); } sky_draw(&s_vp, cam, -0.50f);
    const float o[6] = { 0, 0.62f, 0, a, 0, 0 }; float q[4][3]; for (int i = 0; i < 4; i++) { float b = a + PI_F / 4 + PI_F / 2 * (float)i, r = SHH * 1.3f; q[i][0] = r * cosf(b); q[i][1] = -0.56f; q[i][2] = r * sinf(b); } (void)o; fx_quad((const float (*)[3])q, FX_SHADOW0 + kind, 0, 0.75f, 0);
    blend(true); kart_flames(kind, &m, 0.35f, 0, 0); for (int s = -1; s <= 1; s += 2) for (int e = 0; e < 2; e++) { const float *p = k_podpos[kind][e], b[3] = { p[0], p[1] - 0.18f, p[2] * (float)s }; float w[3]; m4_apply(&m, b, w); fx_bill(w[0], w[1], w[2], 0.65f, FX_GLOW, k_flame[kind], 0.6f, 1); } fx_flush(&s_vp); gl_scene(false); g_look = keep;
}
