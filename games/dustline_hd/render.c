/* Dustline HD: light, camera, the car with its shadow, dust and lamps, the scene. */
#include "dl.h"
#include <stdlib.h>

#define FOCAL 470.f                                    /* at 480 lines: as the original's 235 at 240 */
bool g_icon; float g_angle = 33;
static float s_y, s_slope, s_fov = 1, s_dirt, s_clock, s_bump[2], s_dust, s_stone, s_fall, s_brk, s_roll; static bool s_new = true;
static m4 s_vp, s_body, s_whl[4]; static float s_cam[3], s_right[3], s_up[3], s_fwd[3], s_p[3], s_f[3], s_u[3];

void render_look(void)
{
    look_t *l = &g_look; bool ev = g_evening; int fl = g_st->flora; static const float dir[2][3] = { { -0.48f, 0.62f, -0.62f }, { -0.90f, 0.32f, -0.42f } }; memcpy(g_sun, dir[ev], 12); float q = sqrtf(g_sun[0] * g_sun[0] + g_sun[1] * g_sun[1] + g_sun[2] * g_sun[2]); for (int k = 0; k < 3; k++) g_sun[k] /= q;
    static const float day[3][3] = { { 1.62f, 1.50f, 1.26f }, { 0.58f, 0.68f, 0.86f }, { 0.44f, 0.44f, 0.36f } }, eve[3][3] = { { 2.10f, 1.34f, 0.78f }, { 0.52f, 0.54f, 0.78f }, { 0.44f, 0.36f, 0.34f } }; const float (*s)[3] = ev ? eve : day; memcpy(l->sun, s[0], 12); memcpy(l->sky, s[1], 12); memcpy(l->gnd, s[2], 12);
    if (fl == FLORA_SNOW) for (int k = 0; k < 3; k++) { l->sun[k] *= 0.68f; l->gnd[k] *= 1.35f; }
    static const uint32_t fog[3][2] = { { 0xB9CCD8, 0xE8BC90 }, { 0xD0DDEA, 0xE8C4B0 }, { 0xE2D2B8, 0xEAB488 } }; rgbf(fog[fl][ev], l->fog); l->dens = fl == FLORA_DESERT ? 2.4e-6f : 4.2e-6f; l->lin = fl == FLORA_DESERT ? 4e-4f : 7e-4f;
}
/* what every program must know this frame */
static void frame(const float cam[3], const float f0[3], float roll, float focal)
{
    float l = 1.f / sqrtf(f0[0] * f0[0] + f0[1] * f0[1] + f0[2] * f0[2]), f[3] = { f0[0] * l, f0[1] * l, f0[2] * l }, h = 1.f / hypotf(f[0], f[2]), r[3] = { -f[2] * h, 0, f[0] * h }, u[3] = { r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0] }, cr = cosf(roll), sr = sinf(roll);
    for (int k = 0; k < 3; k++) { s_right[k] = r[k] * cr + u[k] * sr; s_up[k] = u[k] * cr - r[k] * sr; s_fwd[k] = f[k]; s_cam[k] = cam[k]; }
    m4 v = m4_id(), p = { { 0 } }, mv = m4_move(-cam[0], -cam[1], -cam[2]); for (int k = 0; k < 3; k++) { v.m[k * 4] = s_right[k]; v.m[k * 4 + 1] = s_up[k]; v.m[k * 4 + 2] = -s_fwd[k]; }
    const float n = 0.25f, z = 1400; p.m[0] = 2 * focal / (W * g_wide); p.m[5] = 2 * focal / H; p.m[10] = -(z + n) / (z - n); p.m[11] = -1; p.m[14] = -2 * z * n / (z - n); s_vp = m4_mul(&v, &mv); s_vp = m4_mul(&p, &s_vp);
    for (int i = 0; i < PR_COUNT; i++) {
        if (i == PR_SKY || i == PR_TEX || i == PR_POST || i == PR_SHADOW) continue;
        gl_use(i); glUniformMatrix4fv(UN(i, U_VP), 1, GL_FALSE, s_vp.m); glUniform3fv(UN(i, U_CAM), 1, cam); glUniform2f(UN(i, U_FOG), g_look.dens, g_look.lin); glUniform3fv(UN(i, U_FOGC), 1, g_look.fog); if (i == PR_GLOW || i == PR_WATER) continue;
        glUniform3fv(UN(i, U_SUN), 1, g_sun); glUniform3fv(UN(i, U_SUNC), 1, g_look.sun); glUniform3fv(UN(i, U_SKY), 1, g_look.sky); glUniform3fv(UN(i, U_GND), 1, g_look.gnd);
    }
    gl_scene(true); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); if (g_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE); glClearColor(g_look.fog[0], g_look.fog[1], g_look.fog[2], 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); fx_begin(cam, s_right, s_up, s_fwd); g_tris = g_calls = 0; memset(g_by, 0, sizeof g_by);
}
void render_reset(void) { s_new = true; s_dirt = 0; part_reset(); mark_reset(); }

/* where the car stands: on the ground, leaning as it drives. Fills p, f (nose), u (roof) */
static void stand(float x, float z, float h, int k, float p[3], float f[3], float u[3])
{
    float c = cosf(h), s = sinf(h), a = top_h(x + c * 1.25f, z + s * 1.25f, k), b = top_h(x - c * 1.35f, z - s * 1.35f, k), l = top_h(x + s * 0.8f, z - c * 0.8f, k), r = top_h(x - s * 0.8f, z + c * 0.8f, k); p[0] = x; p[2] = z; p[1] = (a + b) * 0.5f;
    float F[3] = { c, (a - b) / 2.6f, s }, R[3] = { -s, (r - l) / 1.6f, c }; memcpy(f, F, 12); u[0] = R[1] * F[2] - R[2] * F[1]; u[1] = R[2] * F[0] - R[0] * F[2]; u[2] = R[0] * F[1] - R[1] * F[0]; float q = 1.f / sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]); for (int e = 0; e < 3; e++) u[e] *= q;
}
static void pose(const m4 *base, float roll, float pitch, float lift, m4 *body) { m4 t = m4_move(0, lift, 0), a = m4_rot(0, roll), b = m4_rot(2, pitch); t = m4_mul(base, &t); a = m4_mul(&a, &b); *body = m4_mul(&t, &a); }
static void wheels(const m4 *base, float steer, float spin, float jolt, m4 w[4])
{
    for (int i = 0; i < 4; i++) { bool fr = i < 2, right = i & 1; m4 t = m4_move(fr ? CAR_A + 0.1f : -CAR_B, WHEEL_R + jolt * (i == 1 || i == 2 ? 1.f : -0.6f), right ? WHEEL_Z : -WHEEL_Z), a = m4_rot(1, fr ? -steer : 0), b = m4_rot(2, -spin); t = m4_mul(base, &t); t = m4_mul(&t, &a); t = m4_mul(&t, &b); if (!right) { a = m4_rot(1, PI_F); t = m4_mul(&t, &a); } w[i] = t; }
}
static void puff(float x, float y, float z, float vx, float vy, float vz, float life, float r1, uint32_t c, float k)
{
    float s = 0.45f + 0.62f * sun_at(x, z), o[3]; rgbf(c, o); const float *su = g_look.sun, *sk = g_look.sky; uint32_t l = 0; for (int e = 0; e < 3; e++) l = l << 8 | (uint32_t)(255 * clampf(o[e] * ((g_st->flora == FLORA_SNOW ? 0.62f : 0.42f) * s * su[e] + (g_st->flora == FLORA_SNOW ? 0.66f : 0.46f) * sk[e]), 0, 1)); part_add(x, y, z, vx, vy, vz, life, 0.38f, r1, frnd() < 0.5f ? FX_SMOKE : FX_SMOKE2, l, mix_rgb(l, 0xFFFFFF, 0.12f), k, -0.5f);
}
void render_step(float dt)
{
    const car_t *c = &g_car; float sp = hypotf(c->vx, c->vz), ch = cosf(c->h), sh = sinf(c->h); int s = c->surf; s_clock += dt; if (s_clock > 3000) s_clock -= 3000; part_step(dt);
    stand(c->x, c->z, c->h, c->idx, s_p, s_f, s_u); static const float rough[NSURF] = { 0.003f, 0.012f, 0.014f, 0.020f, 0.026f, 0.010f, 0.003f, 0.012f, 0.009f }; float ra = rough[s] * clampf(sp / 18.f, 0, 1); s_bump[0] += ((frnd() * 2 - 1) * ra * 2.2f - s_bump[0]) * fminf(1, dt * 22); s_bump[1] += ((frnd() * 2 - 1) * ra * 3.0f - s_bump[1]) * fminf(1, dt * 26);
    m4 base = m4_basis(s_p, s_f, s_u); pose(&base, c->roll * RAD + s_bump[0] * 0.8f, c->pitch * RAD + s_bump[1] * 0.5f, s_bump[0] * 0.7f, &s_body); wheels(&base, c->steer, c->spin * RAD, s_bump[1] * 0.8f, s_whl); s_brk += ((g_brake_show > 0.05f || g_rev_show ? 1.f : 0.f) - s_brk) * fminf(1, dt * 18); if (g_pop > 0) g_pop -= dt * 7;
    static const float soil[NSURF] = { 0, 0.011f, 0.007f, 0.012f, 0.008f, 0.002f, 0, 0.007f, 0.006f }; s_dirt = clampf(s_dirt + soil[s] * sp * 0.035f * dt * (1 + g_slide), 0, 0.62f);
    /* the camera */
    float a = ground_h(c->x + cosf(g_cam_h) * 14, c->z + sinf(g_cam_h) * 14), b = ground_h(c->x, c->z), sl = clampf((a - b) / 14.f, -0.35f, 0.35f); if (s_new) { s_y = s_p[1]; s_slope = sl; s_new = false; } s_y += (s_p[1] - s_y) * fminf(1, dt * 9); s_slope += (sl - s_slope) * fminf(1, dt * 3); float fv = 1.05f - 0.17f * clampf(sp / 48.f, 0, 1); s_fov += (fv - s_fov) * fminf(1, dt * 2); s_roll += (clampf(-c->r * 0.030f, -0.05f, 0.05f) - s_roll) * fminf(1, dt * 4);
    /* dust behind the rear wheels, stones, marks */
    float rate = 0, slide = g_slide, stones = 0, mk = 0; uint32_t dc = 0; bool snow = false; switch (s) {
    case SURF_DIRT: case SURF_VERGE: rate = sp * 0.62f + slide * 26; dc = g_st->flora == FLORA_SNOW ? 0xF0F4FA : g_st->flora == FLORA_DESERT ? 0xD8B880 : 0xBC9468; stones = 0.25f; mk = 0.30f; break;
    case SURF_GRAVEL: rate = sp * 0.55f + slide * 24; dc = 0xBCAF9C; stones = 1; mk = 0.22f; break; case SURF_SNOW: rate = sp * 0.75f + slide * 32; dc = 0xF4F7FC; snow = true; stones = 0.6f; mk = 0.34f; break; case SURF_ICE: rate = sp * 0.22f + slide * 18; dc = 0xF0F4FA; snow = true; mk = 0.10f; break;
    case SURF_SAND: rate = sp * 0.75f + slide * 28; dc = 0xDDB47C; stones = 0.15f; mk = 0.34f; break; case SURF_HARD: rate = sp * 0.42f + slide * 24; dc = 0xD0BA98; mk = 0.12f; break; case SURF_GRASS: rate = sp * (g_st->flora == FLORA_FOREST ? 0.16f : 0.65f); dc = g_st->offroad_dust; mk = 0.34f; stones = 0.3f; break;
    default: if (slide > 0.3f) { rate = slide * 22; dc = 0xD8D8DC; } mk = slide > 0.18f || (g_brake_show > 0.8f && sp > 8) || (g_hand_held && sp > 4) ? 0.55f * clampf(slide + 0.45f, 0, 1) : 0; }
    if (sp < 3) rate = 0; s_dust += fminf(rate * 1.7f, 46 * g_far) * dt; s_stone += (sp > 6 ? stones * (sp * 0.35f + slide * 45 + (g_gas_show > 0.7f && sp < 22 ? 18 : 0)) : 0) * dt;
    while (s_dust >= 1) { s_dust -= 1; float w = frnd() < 0.5f ? -0.78f : 0.78f, q = clampf(sp / 26.f, 0.25f, 1), bx = c->x - ch * 1.75f - sh * w, bz = c->z - sh * 1.75f + ch * w; puff(bx, s_p[1] + 0.18f, bz, c->vx * 0.56f + (frnd() - 0.5f) * 1.6f - sh * w * 0.8f, 0.8f + 1.0f * frnd(), c->vz * 0.56f + (frnd() - 0.5f) * 1.6f + ch * w * 0.8f, (snow ? 1.0f : 1.5f) + 0.7f * frnd(), (1.2f + 1.4f * q) * (0.75f + 0.5f * frnd()), dc, s == SURF_TARMAC ? 0.30f : snow ? 0.75f : 0.72f * (0.6f + 0.4f * q)); }
    while (s_stone >= 1) { s_stone -= 1; float w = frnd() < 0.5f ? -0.78f : 0.78f, bx = c->x - ch * 1.6f - sh * w, bz = c->z - sh * 1.6f + ch * w, k = 0.25f + 0.55f * frnd(); part_add(bx, s_p[1] + 0.1f, bz, c->vx * k - sh * (frnd() - 0.5f) * 4, 2.2f + 3.2f * frnd(), c->vz * k + ch * (frnd() - 0.5f) * 4, 0.9f, snow ? 0.05f + 0.07f * frnd() : 0.018f + 0.032f * frnd(), snow ? 0.10f : 0.03f, FX_STONE, dc, snow ? dc : shade_rgb(dc, 0.8f), 1, 13); }
    for (int i = 0; i < 4; i++) { float x = i < 2 ? CAR_A + 0.1f : -CAR_B, z = i & 1 ? WHEEL_Z : -WHEEL_Z; mark_add(i, c->x + ch * x - sh * z, c->z + sh * x + ch * z, sp > 0.5f ? mk * (i < 2 ? 0.7f : 1) : 0, s != SURF_TARMAC); }
    if (g_hit_t > 0.24f && g_hit_v > 3) for (int i = 0; i < 14; i++) part_add(c->x + (frnd() - 0.5f) * 2, s_p[1] + 0.4f + frnd() * 0.5f, c->z + (frnd() - 0.5f) * 2, (frnd() - 0.5f) * 9, 2 + 4 * frnd(), (frnd() - 0.5f) * 9, 1.0f, 0.03f, 0.05f, i & 1 ? FX_STONE : FX_LEAF, i & 1 ? 0x8A8070 : 0x6A8038, 0x5A6030, 1, 12);
    /* what falls and flies about the camera: snow, leaves, sand */
    s_fall += dt * (g_st->flora == FLORA_SNOW ? 170.f : g_st->flora == FLORA_FOREST ? 5.f : 14.f); int n = 0; while (s_fall >= 1 && n++ < 12) { s_fall -= 1; float d = 3 + 17 * frnd(), w = (frnd() - 0.5f) * d * 1.7f, vx = c->vx * 0.7f, vz = c->vz * 0.7f, x = s_cam[0] + s_fwd[0] * d + s_right[0] * w + vx, z = s_cam[2] + s_fwd[2] * d + s_right[2] * w + vz, y = s_cam[1] + (frnd() - 0.35f) * d * 0.9f;
        if (g_st->flora == FLORA_SNOW) part_add(x, y, z, -0.9f, -1.3f, 0.6f, 1.6f, 0.018f + 0.022f * frnd(), 0.03f, FX_FLAKE, 0xFFFFFF, 0xF0F4FF, 0.85f, 0.4f); else if (g_st->flora == FLORA_FOREST) part_add(x, y + 1.5f, z, 1.2f, -0.5f, 0.6f, 3.f, 0.05f, 0.05f, FX_LEAF, frnd() < 0.5f ? 0xC8A838 : 0x90A040, 0xB08030, 0.95f, 0.8f); else part_add(x, y, z, 3.f, 0, 1.6f, 1.5f, 0.012f, 0.02f, FX_FLAKE, 0xE8C890, 0xE0C090, 0.55f, 0); }
}
static void car_solid(int l, const m4 *body, const m4 w[4], int wl)
{
    gl_bind(1, GL_TEXTURE_2D, g_tex[T_CAR]); glUniform1f(UN(PR_MODEL, U_DIRT), s_dirt); static const float mud[3][3] = { { 0.42f, 0.30f, 0.19f }, { 0.80f, 0.84f, 0.90f }, { 0.66f, 0.49f, 0.30f } }; glUniform3fv(UN(PR_MODEL, U_TINT), 1, mud[g_st->flora]); model_put(&g_m_car[l], body); glUniform1f(UN(PR_MODEL, U_DIRT), s_dirt * 0.55f); for (int i = 0; i < 4; i++) model_put(&g_m_wheel[wl], &w[i]); glUniform1f(UN(PR_MODEL, U_DIRT), 0);
}
/* the shadow: the car flattened along the sun into a picture, that picture on the ground */
#define SHR (g_evening ? 4.6f : 3.4f)
static void shadow_make(void)
{
    float sun[3] = { g_sun[0], g_sun[1], g_sun[2] }; sun[1] = fmaxf(sun[1], hypotf(sun[0], sun[2]) * 1.55f / (SHR - 2.3f)); gl_shadow(true); glUniform3fv(UN(PR_SHADOW, U_SUN), 1, sun);      /* no longer than its picture */ glUniform2f(UN(PR_SHADOW, U_SCALE), 1 / SHR, 1 / SHR); m4 m = s_body; for (int i = 0; i < 3; i++) m.m[12 + i] -= s_p[i]; glUniformMatrix4fv(UN(PR_SHADOW, U_M), 1, GL_FALSE, m.m); gl_draw_model(&g_m_car[2]); for (int i = 0; i < 4; i++) { m = s_whl[i]; for (int k = 0; k < 3; k++) m.m[12 + k] -= s_p[k]; glUniformMatrix4fv(UN(PR_SHADOW, U_M), 1, GL_FALSE, m.m); gl_draw_model(&g_m_wheel[1]); } gl_shadow(false);
}
static void shadow_lay(void)
{
    enum { N = 9 }; static fv_t v[N * N * 4]; float y[N + 1][N + 1], k = 0.66f * sun_at(g_car.x, g_car.z) * (g_evening ? 0.9f : 1); for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) y[j][i] = top_h(s_p[0] + SHR * (2.f * (float)i / N - 1), s_p[2] + SHR * (2.f * (float)j / N - 1), g_car.idx) + 0.03f;
    int n = 0; for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) for (int c = 0; c < 4; c++) { int a = i + (c == 1 || c == 2), b = j + (c >= 2); float s = (float)a / N, t = (float)b / N; v[n++] = (fv_t){ { s_p[0] + SHR * (2 * s - 1), y[b][a], s_p[2] + SHR * (2 * t - 1) }, { s, t }, { 0, 0, 0, (uint8_t)(255 * k) } }; }
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-2, -6);
    float q[4][3], ch = cosf(g_car.h), sh = sinf(g_car.h); static const float o[4][2] = { { -2.75f, -1.45f }, { 2.85f, -1.45f }, { 2.85f, 1.45f }, { -2.75f, 1.45f } }; for (int i = 0; i < 4; i++) { q[i][0] = s_p[0] + ch * o[i][0] - sh * o[i][1]; q[i][2] = s_p[2] + sh * o[i][0] + ch * o[i][1]; q[i][1] = top_h(q[i][0], q[i][2], g_car.idx) + 0.03f; } fx_quad((const float (*)[3])q, FX_BLOB, 0, 0.62f, 0); fx_flush(&s_vp); glDisable(GL_CULL_FACE);
    if (k > 0.03f && gl_shadow_tex()) { gl_use(PR_TEX); glUniformMatrix4fv(UN(PR_TEX, U_VP), 1, GL_FALSE, s_vp.m); gl_bind(0, GL_TEXTURE_2D, gl_shadow_tex()); gl_fx(v, N * N); } glDisable(GL_POLYGON_OFFSET_FILL); if (g_cull) glEnable(GL_CULL_FACE); glDepthMask(GL_TRUE);
}
static void ghost(void)
{
    float x, z, h; if (!g_ghost_on || (g_state != ST_RACE && g_state != ST_COUNT) || !ghost_pose(g_state == ST_COUNT ? 0 : g_lap_t, &x, &z, &h)) return; float d = hypotf(x - s_cam[0], z - s_cam[2]); if (d > 260 || (x - s_cam[0]) * s_fwd[0] + (z - s_cam[2]) * s_fwd[2] < -3) return;
    int k = nearest_sample(x, z, g_car.idx, 60); float p[3], f[3], u[3]; stand(x, z, h, k, p, f, u); m4 b = m4_basis(p, f, u), w[4]; wheels(&b, 0, 0, 0, w); float a = 0.55f * stepf(2.5f, 7, hypotf(x - g_car.x, z - g_car.z)) + 0.12f; glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthMask(GL_FALSE); gl_use(PR_GLOW); glUniform4f(UN(PR_GLOW, U_TINT), 0.25f, 0.85f, 1.0f, -1); glUniform1f(UN(PR_GLOW, U_ALPHA), a);
    glUniformMatrix4fv(UN(PR_GLOW, U_M), 1, GL_FALSE, b.m); gl_draw_model(&g_m_car[1]); for (int i = 0; i < 4; i++) { glUniformMatrix4fv(UN(PR_GLOW, U_M), 1, GL_FALSE, w[i].m); gl_draw_model(&g_m_wheel[1]); } glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
static void lamps(void)
{
    float w[3], back = -(s_f[0] * s_fwd[0] + s_f[2] * s_fwd[2]), n = g_evening ? 0.5f : 0.30f; if (back > 0) for (int i = 0; i < 4; i++) { m4_apply(&s_body, k_lamp[i], w); fx_bill(w[0], w[1], w[2], 0.35f + 0.9f * n * back, FX_GLOW, 0xFFF0C8, (0.35f + 0.5f * n) * back, 1); if (g_evening) fx_bill(w[0], w[1], w[2], 1.1f * back, FX_STAR, 0xFFF0D0, 0.26f * back * back, 1); }
    if (back < 0) for (int i = 0; i < 2; i++) { m4_apply(&s_body, k_tail[i], w); w[0] -= s_f[0] * 0.06f; w[2] -= s_f[2] * 0.06f; fx_bill(w[0], w[1], w[2], 0.22f + 0.38f * s_brk, FX_GLOW, 0xFF2818, (0.16f * n + 0.80f * s_brk) * -back, 1); if (s_brk > 0.3f) fx_bill(w[0], w[1], w[2], 0.10f, FX_SPARK, 0xFFC0B0, 0.8f * s_brk, 1); }
    if (g_pop > 0) { m4_apply(&s_body, k_pipe, w); float k = clampf(g_pop, 0, 1); fx_bill(w[0] - s_f[0] * 0.15f, w[1], w[2] - s_f[2] * 0.15f, 0.30f + 0.25f * frnd(), FX_GLOW, 0xFF9030, k, 1); fx_bill(w[0] - s_f[0] * 0.1f, w[1], w[2] - s_f[2] * 0.1f, 0.12f, FX_SPARK, 0xFFF0C0, k, 1); }
    if (g_evening) for (int i = 0; i < 2; i++) { float ch = cosf(g_car.h), sh = sinf(g_car.h), q[4][3]; static const float o[2][4][2] = { { { 0.5f, -6.f }, { 25.f, -6.f }, { 25.f, 6.f }, { 0.5f, 6.f } }, { { 1.5f, -3.2f }, { 14.f, -3.2f }, { 14.f, 3.2f }, { 1.5f, 3.2f } } }; for (int e = 0; e < 4; e++) { q[e][0] = s_p[0] + ch * o[i][e][0] - sh * o[i][e][1]; q[e][2] = s_p[2] + sh * o[i][e][0] + ch * o[i][e][1]; q[e][1] = top_h(q[e][0], q[e][2], g_car.idx) + 0.12f; } fx_quad((const float (*)[3])q, FX_GLOW, 0xFFE4A8, 0.34f, 1); }      /* the lamps' light on the road */
}
static void sun_glare(void)
{
    float d = s_fwd[0] * g_sun[0] + s_fwd[1] * g_sun[1] + s_fwd[2] * g_sun[2]; if (d < 0.3f) return; float s = 0.25f + 0.75f * sun_at(s_cam[0], s_cam[2]), x = s_cam[0] + g_sun[0] * 200, y = s_cam[1] + g_sun[1] * 200, z = s_cam[2] + g_sun[2] * 200; uint32_t c = g_evening ? 0xFFC880 : 0xFFF2D8; fx_bill(x, y, z, g_evening ? 85 : 48, FX_GLOW, c, 0.42f * s, 1); fx_bill(x, y, z, 26, FX_STAR, c, 0.45f * s, 1);
}
void render_scene(float t)
{
    const car_t *c = &g_car; float cam[3], f[3], roll = 0, foc = FOCAL * s_fov, ch = cosf(g_cam_h), sh = sinf(g_cam_h), pitch = -8 * RAD; bool car_in = true; int view = g_state == ST_TITLE ? 3 + (int)(t / 7.f) % 4 : g_cam; if (g_icon) view = 7; static int was = -1; static float fix[3];
    switch (view) {
    case 0: case 1: { float bk = view ? 10.8f : 7.0f, up = view ? 4.0f : 2.55f; cam[0] = c->x - ch * bk; cam[2] = c->z - sh * bk; cam[1] = s_y + up - s_slope * bk * 0.55f; float g = ground_h(cam[0], cam[2]) + 1.1f; if (cam[1] < g) cam[1] = g; pitch = (view ? -10.5f : -8.f) * RAD + s_slope * 0.75f; f[0] = ch * cosf(pitch); f[1] = sinf(pitch); f[2] = sh * cosf(pitch); roll = s_roll; break; }
    case 2: { const float e[3] = { 1.16f, 1.10f, 0.0f }, q[3] = { 1.16f + 10, 1.10f - 0.75f, 0 }; m4_apply(&s_body, e, cam); m4_apply(&s_body, q, f); for (int i = 0; i < 3; i++) f[i] -= cam[i]; roll = 0; foc = 400; break; }
    case 4: case 6: { if (was != view || hypotf(c->x - fix[0], c->z - fix[2]) > 62) { int k = (c->idx + 17) % g_ns; float rx, rz, s = view == 4 ? 1.f : -1.f; samp_right(&g_tr[k], &rx, &rz); s *= g_tr[k].hw + VERGE_W + 1.6f; fix[0] = g_tr[k].x + rx * s; fix[2] = g_tr[k].z + rz * s; fix[1] = ground_h(fix[0], fix[2]) + (view == 4 ? 1.0f : 3.2f); } memcpy(cam, fix, 12); f[0] = c->x + c->vx * 0.12f - cam[0]; f[1] = s_y + 0.75f - cam[1]; f[2] = c->z + c->vz * 0.12f - cam[2]; float d = sqrtf(f[0] * f[0] + f[2] * f[2]); foc = clampf(d * 34, 420, 1050); break; }
    case 5: case 7: { float a = view == 7 ? g_car.h + g_angle * RAD : c->h + 0.5f * sinf(t * 0.31f) + 0.35f, r = view == 7 ? 5.9f : 6.4f; cam[0] = c->x + cosf(a) * r; cam[2] = c->z + sinf(a) * r; cam[1] = fmaxf(s_y + (view == 7 ? 1.55f : 1.25f), ground_h(cam[0], cam[2]) + 0.6f); f[0] = c->x - cam[0]; f[1] = s_y + 0.62f - cam[1]; f[2] = c->z - cam[2]; foc = view == 7 ? 560 : 500; break; }
    default: { float a = c->h + PI_F + 0.7f * sinf(t * 0.23f + 1), r = 8.2f; cam[0] = c->x + cosf(a) * r; cam[2] = c->z + sinf(a) * r; cam[1] = fmaxf(s_y + 2.0f, ground_h(cam[0], cam[2]) + 0.7f); f[0] = c->x - cam[0]; f[1] = s_y + 1.0f - cam[1]; f[2] = c->z - cam[2]; foc = 470; }
    } was = view; if (g_shake > 0 && view < 3) for (int e = 0; e < 3; e++) cam[e] += (frnd() - 0.5f) * 0.045f * g_shake;
    if (sun_at(c->x, c->z) > 0.04f) shadow_make(); frame(cam, f, roll, foc); gl_use(PR_MODEL); gl_bind(0, GL_TEXTURE_CUBE_MAP, g_env); light_at(c->x, c->z); if (car_in) car_solid(view < 3 ? 1 : 0, &s_body, s_whl, view < 3 ? 1 : 0);
    world_draw(&s_vp, cam, g_cam_h, s_clock); world_things(&s_vp, cam, g_cam_h, s_clock); sky_draw(&s_vp, cam); mark_draw(&s_vp, cam); shadow_lay(); ghost(); sun_glare(); part_draw(); lamps(); fx_flush(&s_vp); gl_scene(false);
}
