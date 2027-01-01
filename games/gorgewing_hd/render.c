/* Gorgewing HD: the camera, the jet with its flame and shadow, what is in the canyon, fire and smoke. */
#include "hd.h"

#define CAM_BACK 16.5f
#define CAM_UP 3.7f
static float s_h, s_y, s_fov = 1, s_roll, s_clock;
static m4 s_vp; static float s_cam[3], s_right[3], s_up[3], s_fwd[3];

void render_look(void)
{
    static const float dir[2][3] = { { -0.45f, 0.80f, -0.40f }, { -0.66f, 0.60f, -0.46f } }; bool nn = g_evening; look_t *l = &g_look; memcpy(g_sun, dir[nn], 12); float q = sqrtf(g_sun[0] * g_sun[0] + g_sun[1] * g_sun[1] + g_sun[2] * g_sun[2]); for (int k = 0; k < 3; k++) g_sun[k] /= q;
    static const float day[3][3] = { { 1.95f, 1.70f, 1.36f }, { 0.76f, 0.88f, 1.08f }, { 0.68f, 0.54f, 0.42f } }, dusk[3][3] = { { 2.00f, 1.42f, 0.92f }, { 0.66f, 0.70f, 0.98f }, { 0.58f, 0.44f, 0.42f } }; const float (*s)[3] = nn ? dusk : day;
    memcpy(l->sun, s[0], 12); memcpy(l->sky, s[1], 12); memcpy(l->gnd, s[2], 12); rgbf(nn ? 0xD8A088 : 0xE0D0BE, l->fog); l->dens = 4.2e-6f;
}
/* what every program must know this picture */
static void frame(const float cam[3], float yaw, float pitch, float roll, float focal)
{
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), r[3] = { -sy, 0, cy }, u[3] = { -sp * cy, cp, -sp * sy }, f[3] = { cp * cy, sp, cp * sy }, cr = cosf(roll), sr = sinf(roll);
    for (int k = 0; k < 3; k++) { s_right[k] = r[k] * cr + u[k] * sr; s_up[k] = u[k] * cr - r[k] * sr; s_fwd[k] = f[k]; s_cam[k] = cam[k]; }
    m4 v = m4_id(), p = { { 0 } }, mv = m4_move(-cam[0], -cam[1], -cam[2]); for (int k = 0; k < 3; k++) { v.m[k * 4] = s_right[k]; v.m[k * 4 + 1] = s_up[k]; v.m[k * 4 + 2] = -s_fwd[k]; }
    const float n = 0.5f, z = 1200; p.m[0] = 2 * focal / (W * g_wide); p.m[5] = 2 * focal / H; p.m[10] = -(z + n) / (z - n); p.m[11] = -1; p.m[14] = -2 * z * n / (z - n); s_vp = m4_mul(&v, &mv); s_vp = m4_mul(&p, &s_vp);
    for (int i = 0; i < PR_COUNT; i++) {
        if (i == PR_SKY || i == PR_TEX || i == PR_POST) continue;
        gl_use(i); glUniformMatrix4fv(UN(i, U_VP), 1, GL_FALSE, s_vp.m); glUniform3fv(UN(i, U_CAM), 1, cam); glUniform2f(UN(i, U_FOG), g_look.dens, 3.5e-4f); glUniform3fv(UN(i, U_FOGC), 1, g_look.fog); if (i > PR_MODEL && i != PR_FAR) continue;
        glUniform3fv(UN(i, U_SUN), 1, g_sun); glUniform3fv(UN(i, U_SUNC), 1, g_look.sun); glUniform3fv(UN(i, U_SKY), 1, g_look.sky); glUniform3fv(UN(i, U_GND), 1, g_look.gnd);
    }
    gl_scene(true); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); if (g_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE); glClearColor(g_look.fog[0], g_look.fog[1], g_look.fog[2], 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); fx_begin(cam, s_right, s_up, s_fwd); g_tris = g_calls = 0; memset(g_by, 0, sizeof g_by);
}
bool render_project(const float p[3], float *x, float *y, float *d)
{
    const float *m = s_vp.m; float X = s_cam[0] + wrapx(p[0] - s_cam[0]), w = m[3] * X + m[7] * p[1] + m[11] * p[2] + m[15]; if (w < 1) return false;
    *x = ((m[0] * X + m[4] * p[1] + m[8] * p[2] + m[12]) / w * g_wide * 0.5f + 0.5f) * W; *y = (0.5f - (m[1] * X + m[5] * p[1] + m[9] * p[2] + m[13]) / w * 0.5f) * H; *d = w; return true;
}
void render_cam_reset(void) { s_h = g_jet.h; s_y = g_jet.y + CAM_UP; s_fov = 1; s_roll = 0; part_reset(); }
void render_cam_follow(float dt)
{
    const jet_t *j = &g_jet; if (fabsf(wrapf(j->h - s_h)) > 1.2f) s_h = j->h;
    s_h = wrapf(s_h + wrapf(j->h - s_h) * fminf(1.f, 3.2f * dt)); s_y += (j->y + CAM_UP - s_y) * fminf(1.f, 9.f * dt); s_roll += (-j->yr * 0.06f - s_roll) * fminf(1.f, 3.5f * dt); float f = 1.03f - 0.11f * clampf((j->v - V_MIN) / (V_MAX - V_MIN), 0, 1); s_fov += (f - s_fov) * fminf(1.f, 2.f * dt);
}

/* ── what the game reports ── */
static void ball(float o[3]) { float a = PI2 * frnd(), b = frnd() * 2 - 1, q = sqrtf(1 - b * b); o[0] = q * cosf(a); o[1] = b; o[2] = q * sinf(a); }
void look_boom(const float p[3], float size)
{
    float d[3], q = 0.75f + 0.5f * size; int n = 10 + (int)(size * 14); if (n > 48) n = 48;
    part_add(p[0], p[1], p[2], 0, 0, 0, 0.22f, 5.f * q, 8.f * q, FX_GLOW, 0xFFF4D0, 0xFF8030, 1, 0); part_add(p[0], p[1], p[2], 0, 0, 0, 0.45f, 1.5f * q, 9.f * q, FX_WAVE, 0xFFE0B0, 0xFF7020, 1, 0);
    for (int i = 0; i < n; i++) { ball(d); float s = (14.f + 22.f * frnd()) * q; part_add(p[0], p[1], p[2], d[0] * s, d[1] * s + 6, d[2] * s, 0.5f + 0.6f * frnd(), 0.17f, 0.05f, FX_STREAK, 0xFFF0B0, 0xFF4810, 1, 24); }
    for (int i = 0; i < 6 + (int)(size * 4); i++) { ball(d); float s = 7.f * q * (0.3f + 0.7f * frnd()); part_add(p[0] + d[0] * q, p[1] + d[1] * q, p[2] + d[2] * q, d[0] * s, d[1] * s + 2, d[2] * s, 0.45f + 0.35f * frnd(), 1.0f * q, 3.0f * q, FX_FIRE, 0xFFE8A0, 0xD03808, 0.55f, 0); }
    for (int i = 0; i < 4 + (int)(size * 3); i++) { ball(d); float s = 5.f * q; part_add(p[0] + d[0] * q, p[1] + d[1] * q, p[2] + d[2] * q, d[0] * s, d[1] * s + 4, d[2] * s, 1.3f + 0.7f * frnd(), 1.4f * q, 4.2f * q, FX_SMOKE, 0x5A4C44, 0x2A2624, 0, 0); }
}
void look_sparks(float x, float y, float z, int n) { for (int i = 0; i < n; i++) { float d[3]; ball(d); float s = 6 + 10 * frnd(); part_add(x, y, z, d[0] * s + g_jet.v * 0.25f * cosf(g_jet.h), fabsf(d[1]) * s, d[2] * s + g_jet.v * 0.25f * sinf(g_jet.h), 0.25f + 0.35f * frnd(), 0.08f, 0.03f, FX_STREAK, 0xFFF4C8, 0xFF7818, 1, 20); } if (n > 3) part_add(x, y, z, 0, 1, 0, 0.7f, 0.5f, 2.4f, FX_SMOKE, 0xD8B890, 0xB08860, 0, 0); }
void look_smoke(const float p[3], bool enemy) { part_add(p[0], p[1], p[2], 0, 0.6f, 0, 0.75f, 0.26f, 1.15f, FX_SMOKE, enemy ? 0xC8B8B0 : 0xF0F2F4, enemy ? 0x786864 : 0xB8BCC4, 0, 0); part_add(p[0], p[1], p[2], 0, 0, 0, 0.12f, 0.5f, 0.15f, FX_GLOW, 0xFFE8B0, 0xFF6818, 1, 0); }
void look_fuel(const float p[3])
{
    part_add(p[0], p[1], p[2], 0, 0, 0, 0.35f, 2.5f, 6.5f, FX_HALO, 0xC0FFC8, 0x30D060, 1, 0); for (int i = 0; i < 22; i++) { float d[3]; ball(d); float s = 8 + 10 * frnd(); part_add(p[0], p[1], p[2], d[0] * s, d[1] * s, d[2] * s, 0.5f + 0.4f * frnd(), 0.5f, 0.2f, i & 1 ? FX_STAR : FX_GLOW, 0xE8FFC0, i % 3 ? 0x40F070 : 0xFFE040, 1, 0); }
}
void look_shot(const float p[3], bool jet) { part_add(p[0], p[1], p[2], jet ? cosf(g_jet.h) * g_jet.v : 0, 0, jet ? sinf(g_jet.h) * g_jet.v : 0, 0.06f, jet ? 0.55f : 1.1f, jet ? 0.3f : 0.6f, FX_STAR, 0xFFF4C0, 0xFF9030, 1, 0); }

/* ── drawing ── */
static void blend(bool light) { glEnable(GL_BLEND); glDepthMask(GL_FALSE); if (light) glBlendFunc(GL_ONE, GL_ONE); else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
static m4 with(const m4 *m, m4 b) { return m4_mul(m, &b); }
static void emis(float k, float r, float g, float b) { gl_use(PR_MODEL); glUniform4f(UN(PR_MODEL, U_EMIS), k, r, g, b); }
/* its shadow where the sun puts it; not on walls, not in the shade */
static void shadow(int kind, float x, float y, float z, float h, float roll)
{
    float gx = x - g_sun[0] / g_sun[1] * y, gz = z - g_sun[2] / g_sun[1] * y, hw, lat = lat_of(gx, gz, &hw), g = ground_y(gx, lat); if (fabsf(lat) > hw - 1 || !in_view(gx, gz, 8)) return;
    float k = 0.75f * stepf(75, 5, y) * stepf(hw - 1, hw - 6, fabsf(lat)) * sun_at(gx, g + 0.4f, gz), r = k_shh[kind] * (1 + y * 0.012f), ch = cosf(h), sh = sinf(h), q[4][3]; static const float c[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }; if (k < 0.03f) return;
    for (int i = 0; i < 4; i++) { float X = c[i][0] * r, Z = c[i][1] * r * (0.3f + 0.7f * fabsf(cosf(roll))); q[i][0] = gx + ch * X - sh * Z; q[i][2] = gz + sh * X + ch * Z; q[i][1] = fmaxf(ground_y(q[i][0], lat_of(q[i][0], q[i][2], NULL)), -0.28f) + 0.14f; } fx_quad((const float (*)[3])q, FX_SHADOW0 + kind, 0, k, 0);
}
static void thing(const ent_t *e, float x, float dist)
{
    float y = e->y, z = e->z, t = e->t, down = PI_F + canyon_dir(e->x); m4 m; int l = dist > 95; light_at(e->x, e->type == E_TURRET ? y + 2 : y, z); if (e->hit_t > 0) emis(1, 0.9f, 0.9f, 0.9f); else emis(1, 0, 0, 0);
    switch (e->type) {
    case E_TURRET: {
        float p[3] = { x, y, z }; if (e->side) { m = m4_pose(x, y, z, 0, 0, (e->side < 0 ? -90.f : 90.f) * RAD); p[2] = z_of(e->x, e->lat - (float)e->side * 1.4f); } else { m = m4_pose(x, 0, z, 0, 0, 0); p[1] = 1.4f; }
        model_put(&g_m_turret, &m); m = m4_pose(p[0], p[1], p[2], e->aim_h, e->aim_p, 0); model_put(&g_m_barrel, &m); break; }
    case E_SAM: l = dist > 110; m = m4_pose(x, ground_y(e->x, e->lat) - 0.05f, z, down, 0, 0); model_put(&g_m_sam[l], &m); break;
    case E_DRONE: m = m4_pose(x, y, z, PI_F + t * 0.7f, 0.1f * sinf(t * 3.f), 0.15f * sinf(t * 2.3f)); model_put(&g_m_drone[l], &m); break;
    case E_HELI: { m = m4_pose(x, y, z, down + 0.25f * sinf(t * 0.7f + e->ph), e->mode ? 0.12f : 0.f, 0.08f * sinf(t * 0.8f + e->ph)); model_put(&g_m_heli[l], &m); m4 r = with(&m, m4_move(0, 1.68f, 0)); r = with(&r, m4_rot(1, fmodf(t * 24.f, PI2))); model_put(&g_m_rotor, &r); r = with(&m, m4_move(-6.0f, 1.55f, 0.16f)); r = with(&r, m4_rot(2, fmodf(t * 41.f, PI2))); model_put(&g_m_trotor, &r); break; }
    case E_JET: m = m4_pose(x, y, z, down, 0, 0.3f * sinf(t * 1.7f)); model_put(&g_m_ejet[l], &m); break;
    case E_MINE: if (e->hit_t <= 0) emis(0.25f + 1.1f * stepf(0.1f, 0.9f, sinf(t * 6)), 0, 0, 0); m = m4_pose(x, y, z, t * 0.8f, t * 0.5f, 0); model_put(&g_m_mine[l], &m); break;
    case E_BLIMP: { m = m4_pose(x, y, z, down, 0, 0); model_put(&g_m_blimp[l], &m); m = m4_move(x, -0.5f, z); m = with(&m, m4_scale(0.075f, y - 1.8f, 0.075f)); model_put(&g_m_bit, &m); break; }
    case E_FUEL: m = m4_pose(x, y, z, t * 0.6f, 0, 0.05f * sinf(t * 1.1f)); model_put(&g_m_fuel[l], &m); break;
    case E_EMSL: m = m4_pose(x, y, z, atan2f(e->vz, e->vx), atan2f(e->vy, hypotf(e->vx, e->vz)), 0); m = with(&m, m4_scale(1.5f, 1.5f, 1.5f)); model_put(&g_m_missile[0], &m); break;
    }
}
static void flames(const m4 *m, float power, bool enemy)
{
    float fl = 0.90f + 0.10f * sinf(s_clock * 71) + 0.07f * sinf(s_clock * 113), len = (0.9f + 3.6f * power) * fl, r = 0.38f; uint32_t c = enemy ? 0xFF6020 : mix_rgb(0xFF7828, 0x70A0FF, power * 0.55f); const float e[3] = { EXHAUST_X - 0.1f, EXHAUST_Y, 0 }; float w[3];
    m4 t = with(m, m4_move(EXHAUST_X + 0.05f, EXHAUST_Y, 0)), b = with(&t, m4_scale(len, r * (0.85f + 0.25f * power), r * (0.85f + 0.25f * power))); glow_put(&g_m_flame, &b, c, 0.55f, 0.40f + 0.30f * power); b = with(&t, m4_scale(len * 0.55f, r * 0.55f, r * 0.55f)); glow_put(&g_m_flame, &b, 0xFFF0D8, 0.6f, 0.65f);
    if (power > 0.55f) for (int i = 1; i < 4; i++) { const float d[3] = { EXHAUST_X - len * 0.17f * (float)i, EXHAUST_Y, 0 }; m4_apply(m, d, w); fx_bill(w[0], w[1], w[2], 0.26f - 0.04f * (float)i, FX_GLOW, 0xFFF4E0, (power - 0.55f) * 1.7f, 1); }      /* the shock diamonds */
    m4_apply(m, e, w); fx_bill(w[0], w[1], w[2], 1.1f + 0.9f * power, FX_GLOW, c, 0.35f + 0.25f * power, 1);
}
/* thin air behind the wing tips when it turns hard */
#define TR 26
static float s_tr[2][TR][4]; static int s_tn;
static void trails(const m4 *m, float dt)
{
    static float acc; acc += dt; bool step = acc > 0.022f; if (step) acc = 0; if (s_tn && fabsf(s_tr[0][0][0] - g_jet.x) > 200) s_tn = 0;
    if (step) { if (s_tn < TR) s_tn++; memmove(s_tr[0][1], s_tr[0][0], sizeof s_tr[0][0] * (TR - 1)); memmove(s_tr[1][1], s_tr[1][0], sizeof s_tr[1][0] * (TR - 1)); }
    if (!s_tn) return;
    for (int k = 0; k < 2; k++) { const float a[3] = { -3.7f, 0, k ? 3.5f : -3.5f }; m4_apply(m, a, s_tr[k][0]); s_tr[k][0][3] = clampf((fabsf(g_jet.yr) / YAW_MAX - 0.35f) * 1.6f + (fabsf(g_jet.p) - 0.25f) * 1.5f, 0, 1); for (int i = 0; i + 1 < s_tn; i++) fx_line(s_tr[k][i], s_tr[k][i + 1], 0.13f + 0.012f * (float)i, FX_STREAK, 0xE8F2FF, 0.42f * s_tr[k][i][3] * (1 - (float)i / TR)); }
}
void render_scene(float dt)
{
    const jet_t *j = &g_jet; float ch = cosf(s_h), sh = sinf(s_h), cam[3] = { j->x - ch * CAM_BACK, s_y, j->z - sh * CAM_BACK }, sk = g_shake * 0.12f; s_clock += dt; if (s_clock > 2000) s_clock -= 2000; part_step(dt);
    for (int e = 0; e < 3; e++) cam[e] += sk * (frnd() * 2 - 1); { float hw, l = lat_of(cam[0], cam[2], &hw), lim = hw + cam[1] * LEAN - 1.2f; if (fabsf(l) > lim) cam[2] = z_of(cam[0], l > 0 ? lim : -lim); if (cam[1] < 2.2f) cam[1] = 2.2f; }
    frame(cam, s_h, -7.f * RAD, s_roll, FOCAL * s_fov); gl_use(PR_MODEL); glUniform1f(UN(PR_MODEL, U_ALPHA), 1); emis(1, 0, 0, 0);
    bool show = j->alive && !(j->invul > 0 && fmodf(g_t, 0.17f) < 0.085f); m4 J = m4_pose(j->x, j->y, j->z, j->h, j->p, j->roll);
    if (show) { light_at(j->x, j->y, j->z); if (g_hurt_t > 0) emis(1, g_hurt_t, g_hurt_t * 0.4f, g_hurt_t * 0.3f); model_put(&g_m_jet[0], &J); for (int i = 0; i < j->msl && i < MSL_MAX; i++) { m4 r = with(&J, m4_move(k_rack[i][0], k_rack[i][1] - 0.05f, k_rack[i][2])); model_put(&g_m_missile[1], &r); } emis(1, 0, 0, 0); }
    float X[MAX_ENT], D[MAX_ENT]; bool vis[MAX_ENT];
    for (int i = 0; i < MAX_ENT; i++) { const ent_t *e = &g_ent[i]; vis[i] = e->on; if (!e->on) continue; X[i] = cam[0] + wrapx(e->x - cam[0]); D[i] = (X[i] - cam[0]) * ch + (e->z - cam[2]) * sh; vis[i] = D[i] > -8 && D[i] < 520 && in_view(X[i], e->z, 7); if (vis[i] && D[i] < 385) thing(e, X[i], D[i]); }
    for (int i = 0; i < MAX_MSL; i++) { const missile_t *s = &g_msl[i]; if (s->life <= 0) continue; m4 m = m4_pose(s->p[0], s->p[1], s->p[2], atan2f(s->v[2], s->v[0]), atan2f(s->v[1], hypotf(s->v[0], s->v[2])), 0); m = with(&m, m4_scale(1.4f, 1.4f, 1.4f)); light_at(s->p[0], s->p[1], s->p[2]); emis(1, 0, 0, 0); model_put(&g_m_missile[0], &m); }
    world_draw(&s_vp, cam, s_h, s_clock);
    /* what has just come within reach fades in: nothing jumps into the picture */
    blend(false); for (int i = 0; i < MAX_ENT; i++) if (vis[i] && D[i] >= 385) { gl_use(PR_MODEL); glUniform1f(UN(PR_MODEL, U_ALPHA), stepf(448, 390, D[i])); glDepthMask(GL_TRUE); thing(&g_ent[i], X[i], D[i]); } gl_use(PR_MODEL); glUniform1f(UN(PR_MODEL, U_ALPHA), 1); emis(1, 0, 0, 0); glDepthMask(GL_FALSE);
    if (show) shadow(0, j->x, j->y, j->z, j->h, j->roll); for (int i = 0; i < MAX_ENT; i++) if (vis[i] && D[i] < 260) { const ent_t *e = &g_ent[i]; int k = e->type == E_JET ? 1 : e->type == E_HELI ? 2 : e->type == E_BLIMP || e->type == E_FUEL ? 3 : -1; if (k >= 0) shadow(k, X[i], e->y, e->z, PI_F + canyon_dir(e->x), 0); }
    fx_flush(&s_vp); blend(true);
    if (show) { if (j->fuel > 0) flames(&J, clampf(j->thr, 0.05f, 1), false); if (j->alive && dt > 0 && j->hull < 35 && frnd() < dt * 26) part_add(j->x - cosf(j->h) * 3.5f, j->y + 0.2f, j->z - sinf(j->h) * 3.5f, cosf(j->h) * j->v * 0.6f, 1.5f, sinf(j->h) * j->v * 0.6f, 1.0f, 0.4f, 1.9f, FX_SMOKE, 0x54504E, 0x24211F, 0, 0); } trails(&J, dt);
    for (int i = 0; i < MAX_ENT; i++) if (vis[i] && D[i] < 330) {
        const ent_t *e = &g_ent[i]; if (e->type == E_JET) { m4 m = m4_pose(X[i], e->y, e->z, PI_F + canyon_dir(e->x), 0, 0.3f * sinf(e->t * 1.7f)); flames(&m, 0.5f, true); }
        else if (e->type == E_MINE) fx_bill(X[i], e->y, e->z, 3.6f, FX_GLOW, 0xFF2818, 0.15f + 0.45f * stepf(0.1f, 0.9f, sinf(e->t * 6)), 1); else if (e->type == E_FUEL) fx_bill(X[i], e->y, e->z, 6.0f, FX_GLOW, 0x40FF70, 0.20f + 0.08f * sinf(e->t * 3), 1); else if (e->type == E_DRONE) { float h = PI_F + e->t * 0.7f; fx_bill(X[i] + 0.8f * cosf(h), e->y, e->z + 0.8f * sinf(h), 1.1f, FX_GLOW, 0xFF3018, 0.7f, 1); } else if (e->type == E_EMSL) { float v = sqrtf(e->vx * e->vx + e->vy * e->vy + e->vz * e->vz) + 1e-3f; fx_bill(X[i] - e->vx / v * 1.6f, e->y - e->vy / v * 1.6f, e->z - e->vz / v * 1.6f, 1.9f, FX_GLOW, 0xFF7020, 0.95f, 1); }
    }
    for (int i = 0; i < MAX_BUL; i++) { const bullet_t *b = &g_bul[i]; if (b->life <= 0) continue; float v = sqrtf(b->v[0] * b->v[0] + b->v[1] * b->v[1] + b->v[2] * b->v[2]) + 1e-3f, q[3]; for (int e = 0; e < 3; e++) q[e] = b->p[e] - b->v[e] / v * 7.f; fx_line(b->p, q, 0.55f, FX_STREAK, 0xFFC050, 0.9f); fx_line(b->p, q, 0.20f, FX_STREAK, 0xFFFFE0, 1); }
    for (int i = 0; i < MAX_SHOT; i++) { const shot_t *s = &g_shot[i]; if (s->life <= 0) continue; float v = sqrtf(s->v[0] * s->v[0] + s->v[1] * s->v[1] + s->v[2] * s->v[2]) + 1e-3f, q[3]; for (int e = 0; e < 3; e++) q[e] = s->p[e] - s->v[e] / v * 3.5f; fx_line(s->p, q, 0.7f, FX_STREAK, 0xFF4018, 0.8f); fx_bill(s->p[0], s->p[1], s->p[2], 1.25f, FX_GLOW, 0xFF5020, 1, 1); fx_bill(s->p[0], s->p[1], s->p[2], 0.42f, FX_SPARK, 0xFFF0C0, 1, 1); }
    for (int i = 0; i < MAX_MSL; i++) { const missile_t *s = &g_msl[i]; if (s->life <= 0) continue; float v = sqrtf(s->v[0] * s->v[0] + s->v[1] * s->v[1] + s->v[2] * s->v[2]) + 1e-3f; fx_bill(s->p[0] - s->v[0] / v * 1.5f, s->p[1] - s->v[1] / v * 1.5f, s->p[2] - s->v[2] / v * 1.5f, 1.6f, FX_GLOW, 0xFFB050, 1, 1); }
    part_draw(); fx_flush(&s_vp); gl_scene(false);
}
