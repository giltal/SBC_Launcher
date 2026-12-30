/*
 * Skyrift HD: the race. This is the original's (giltal/ESP32_P4_3D_Engine, game/skyrift, main.c), without its drawing: the courses, the pads,
 * how the ships fly, the weapons, the computer's pilots, laps, places, records and the saved race.
 * Where there is something to see it calls look_*() (render.c), where there is something to hear sfx() (audio.c).
 */
#include "sr.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

float frand(void) { return (float)rand() / (float)RAND_MAX; }

/* small 3-vector helpers */
static void v3_set(float *o, float x, float y, float z) { o[0] = x; o[1] = y; o[2] = z; }
static void v3_madd(float *o, const float *a, const float *b, float k)
{
    o[0] = a[0] + b[0] * k;
    o[1] = a[1] + b[1] * k;
    o[2] = a[2] + b[2] * k;
}
static float v3_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void v3_cross(float *o, const float *a, const float *b)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    v3_set(o, x, y, z);
}
static void v3_norm(float *a)
{
    float l = sqrtf(v3_dot(a, a));
    if (l > 1e-9f) {
        a[0] /= l;
        a[1] /= l;
        a[2] /= l;
    }
}

/* ── The named effects ── */
static void snd_boost(void) { sfx(300, 1400, 380, WAVE_SAW, 0.22f); sfx(80, 40, 500, WAVE_NOISE, 0.25f); }
static void snd_pickup(void) { sfx(880, 880, 70, WAVE_SQUARE, 0.12f); sfx_at(1320, 1320, 110, WAVE_SQUARE, 0.12f, 70); }
static void snd_rocket(void) { sfx(900, 200, 450, WAVE_NOISE, 0.30f); sfx(600, 150, 300, WAVE_SAW, 0.12f); }
static void snd_mine(void) { sfx(220, 110, 120, WAVE_SQUARE, 0.15f); sfx_at(220, 110, 120, WAVE_SQUARE, 0.15f, 140); }
static void snd_boom(float vol) { sfx(160, 30, 700, WAVE_NOISE, vol); sfx(90, 35, 500, WAVE_SQUARE, vol * 0.5f); }
static void snd_wall(float vol) { sfx(400, 120, 160, WAVE_NOISE, vol); sfx(110, 70, 120, WAVE_SQUARE, vol * 0.5f); }
static void snd_absorb(void) { sfx(500, 1500, 300, WAVE_TRI, 0.22f); }
static void snd_shield(void) { sfx(200, 800, 400, WAVE_TRI, 0.2f); sfx_at(800, 400, 300, WAVE_TRI, 0.15f, 400); }
static void snd_beep(bool hi) { sfx(hi ? 1320.f : 660.f, hi ? 1320.f : 660.f, hi ? 500 : 180, WAVE_SQUARE, 0.16f); }
static void snd_lap(void)
{
    sfx(660, 660, 90, WAVE_SQUARE, 0.12f);
    sfx_at(880, 880, 90, WAVE_SQUARE, 0.12f, 100);
    sfx_at(1320, 1320, 200, WAVE_SQUARE, 0.12f, 200);
}


/* ── The tracks ──────────────────────────────────────────────────────────────
 * Control points of a closed loop (metres: x, z on the ground plan, y the height of the
 * surface, hw the half width), sampled with a Catmull-Rom spline every STEP m along the
 * 3D curve. Banking comes from the curvature. fl = CF_TUNNEL: a tunnel from this point to
 * the next. */
/* Altima Ridge: a figure of eight at sunset, the second half flies over the start straight */
static const ctrl_t k_ctrl_altima[] = {
    { -120, 0, 6, 8, 0 },     { 0, 0, 8, 8, 0 },        { 160, 0, 8, 8, 0 },      { 300, -10, 10, 8, 0 },
    { 400, -60, 14, 7.5f, 0 }, { 440, -150, 18, 7.5f, 0 }, { 400, -240, 22, 7.5f, 0 }, { 300, -270, 24, 7.5f, 0 },
    { 200, -230, 24, 7.5f, 0 }, { 120, -150, 22, 7.5f, 0 }, { 60, -60, 22, 8, 0 },     { 0, 40, 22, 8, 0 },
    { -60, 140, 20, 8, 0 },   { -140, 220, 16, 7.5f, CF_TUNNEL }, { -250, 250, 12, 7.5f, 0 },
    { -350, 210, 8, 7.5f, 0 }, { -390, 120, 4, 7.5f, 0 },  { -350, 40, 2, 7.5f, 0 },   { -250, 10, 4, 8, 0 },
};
/* Neon Bay: a night loop over the docks, a long climb to a crest, a chicane and a tunnel */
static const ctrl_t k_ctrl_neon[] = {
    { 0, 0, 6, 8, 0 },        { 180, 0, 6, 8, 0 },       { 330, 20, 10, 8, 0 },     { 430, 90, 20, 7.5f, 0 },
    { 460, 200, 34, 7.5f, 0 }, { 420, 300, 40, 7.5f, 0 }, { 330, 330, 34, 7.5f, 0 }, { 250, 290, 22, 7.5f, 0 },
    { 225, 215, 12, 7.5f, 0 }, { 160, 180, 10, 7.5f, 0 }, { 80, 230, 13, 7.5f, 0 },  { 0, 215, 12, 7.5f, 0 },
    { -80, 245, 16, 7.5f, CF_TUNNEL }, { -200, 280, 26, 8, CF_TUNNEL }, { -320, 240, 30, 8, 0 },
    { -380, 140, 22, 8, 0 },  { -350, 50, 12, 8, 0 },    { -240, 0, 6, 8, 0 },      { -110, -10, 6, 8, 0 },
};

const track_def_t k_track[NTRACKS] = {
    { "ALTIMA RIDGE", "altima", k_ctrl_altima, NC(k_ctrl_altima), 30.f, 230.f, 0x30E8FF, 0xFF4890, false },
    { "NEON BAY", "neonbay", k_ctrl_neon, NC(k_ctrl_neon), 20.f, 170.f, 0xFF30C0, 0x30F0FF, true },
};
int g_track_i;
const track_def_t *g_td = &k_track[0];

samp_t g_tr[MAX_SAMP];
int    g_ns;
float  g_len;
float  g_bx0, g_bz0, g_bx1, g_bz1;

float wrapd(float d)              /* a distance along the track into -L/2 .. L/2 */
{
    while (d > g_len * 0.5f) d -= g_len;
    while (d < -g_len * 0.5f) d += g_len;
    return d;
}
float wrapu(float u)
{
    u = fmodf(u, g_len);
    return u < 0 ? u + g_len : u;
}

void build_track(void)
{
    enum { SUB = 64 };
    static float pp[24 * SUB + 1][4];
    static uint8_t pf[24 * SUB + 1];
    const ctrl_t *kc = g_td->ctrl;
    const int nc = g_td->nctrl < 24 ? g_td->nctrl : 24;
    int np = 0;
    for (int i = 0; i < nc; i++) {
        const ctrl_t *p0 = &kc[(i + nc - 1) % nc], *p1 = &kc[i], *p2 = &kc[(i + 1) % nc], *p3 = &kc[(i + 2) % nc];
        const float a0[4] = { p0->x, p0->y, p0->z, p0->hw }, a1[4] = { p1->x, p1->y, p1->z, p1->hw },
                    a2[4] = { p2->x, p2->y, p2->z, p2->hw }, a3[4] = { p3->x, p3->y, p3->z, p3->hw };
        for (int s = 0; s < SUB; s++) {
            float t = (float)s / SUB, t2 = t * t, t3 = t2 * t;
            for (int k = 0; k < 4; k++)
                pp[np][k] = 0.5f * (2 * a1[k] + (-a0[k] + a2[k]) * t + (2 * a0[k] - 5 * a1[k] + 4 * a2[k] - a3[k]) * t2 +
                                    (-a0[k] + 3 * a1[k] - 3 * a2[k] + a3[k]) * t3);
            pf[np] = p1->fl;
            np++;
        }
    }
    /* arc length */
    static float cum[24 * SUB + 1];
    cum[0] = 0;
    for (int i = 1; i <= np; i++) {
        const float *a = pp[i - 1], *b = pp[i % np];
        cum[i] = cum[i - 1] + sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]) + (b[2] - a[2]) * (b[2] - a[2]));
    }
    float tot = cum[np];
    int n = (int)(tot / STEP);
    if (n > MAX_SAMP)
        n = MAX_SAMP;
    g_ns = n;
    g_len = (float)n * STEP;
    int j = 0;
    for (int k = 0; k < n; k++) {
        float d = (float)k * tot / (float)n;
        while (j < np - 1 && cum[j + 1] < d)
            j++;
        float f = (d - cum[j]) / fmaxf(cum[j + 1] - cum[j], 1e-6f);
        const float *a = pp[j], *b = pp[(j + 1) % np];
        samp_t *s = &g_tr[k];
        v3_set(s->p, lerpf(a[0], b[0], f), lerpf(a[1], b[1], f), lerpf(a[2], b[2], f));
        s->hw = lerpf(a[3], b[3], f);
        s->fl = pf[j];
    }
    /* tangents, curvature on the ground plan */
    static float head[MAX_SAMP], cv[MAX_SAMP];
    for (int k = 0; k < n; k++) {
        const float *a = g_tr[(k + n - 1) % n].p, *b = g_tr[(k + 1) % n].p;
        samp_t *s = &g_tr[k];
        v3_set(s->t, b[0] - a[0], b[1] - a[1], b[2] - a[2]);
        v3_norm(s->t);
        head[k] = atan2f(s->t[2], s->t[0]);
    }
    for (int k = 0; k < n; k++) {
        float dh = head[(k + 2) % n] - head[(k + n - 2) % n];
        while (dh > (float)M_PI) dh -= 2.f * (float)M_PI;
        while (dh < -(float)M_PI) dh += 2.f * (float)M_PI;
        cv[k] = dh / (4.f * STEP);
    }
    /* smooth the curvature, bank from a wider window */
    for (int k = 0; k < n; k++) {
        float c = 0, b = 0;
        for (int d = -4; d <= 4; d++)
            c += cv[(k + d + n) % n];
        for (int d = -10; d <= 10; d++)
            b += cv[(k + d + n) % n];
        g_tr[k].curv = c / 9.f;
        g_tr[k].bank = clampf(b / 21.f * 22.f, -0.40f, 0.40f);
    }
    g_bx0 = g_bz0 = 1e9f;
    g_bx1 = g_bz1 = -1e9f;
    for (int k = 0; k < n; k++) {
        samp_t *s = &g_tr[k];
        float up[3] = { 0, 1, 0 }, u0[3], r0[3];
        v3_madd(u0, up, s->t, -v3_dot(up, s->t));
        v3_norm(u0);
        v3_cross(r0, s->t, u0);
        float cb = cosf(s->bank), sb = sinf(s->bank);
        for (int i = 0; i < 3; i++) {
            s->r[i] = r0[i] * cb - u0[i] * sb;
            s->u[i] = u0[i] * cb + r0[i] * sb;
        }
        g_bx0 = fminf(g_bx0, s->p[0]);
        g_bx1 = fmaxf(g_bx1, s->p[0]);
        g_bz0 = fminf(g_bz0, s->p[2]);
        g_bz1 = fmaxf(g_bz1, s->p[2]);
    }
}

/* the track's frame at distance u (interpolated) */
void track_frame(float u, frame_t *f)
{
    u = wrapu(u);
    float fi = u / STEP;
    int i = (int)fi;
    float k = fi - (float)i;
    i %= g_ns;
    const samp_t *a = &g_tr[i], *b = &g_tr[(i + 1) % g_ns];
    for (int q = 0; q < 3; q++) {
        f->p[q] = lerpf(a->p[q], b->p[q], k);
        f->t[q] = lerpf(a->t[q], b->t[q], k);
        f->r[q] = lerpf(a->r[q], b->r[q], k);
        f->u[q] = lerpf(a->u[q], b->u[q], k);
    }
    f->hw = lerpf(a->hw, b->hw, k);
    f->curv = lerpf(a->curv, b->curv, k);
    f->slope = f->t[1];
    f->fl = a->fl;
}
/* a point in track space: along u, across x, h above the surface */
void track_point(float u, float x, float h, float *out)
{
    frame_t f;
    track_frame(u, &f);
    for (int q = 0; q < 3; q++)
        out[q] = f.p[q] + f.r[q] * x + f.u[q] * h;
}
void samp_point(int k, float x, float h, float *out)
{
    const samp_t *s = &g_tr[(k % g_ns + g_ns) % g_ns];
    for (int q = 0; q < 3; q++)
        out[q] = s->p[q] + s->r[q] * x + s->u[q] * h;
}

/* ── Pads ──────────────────────────────────────────────────────────────────
 * Speed pads where a straight starts, rows of weapon pads at fixed places. */
pad_t g_pad[MAX_PADS];
int g_npads;

static float max_curv(float u0, float len)
{
    float m = 0;
    for (float d = 0; d < len; d += STEP * 2) {
        int k = (int)(wrapu(u0 + d) / STEP) % g_ns;
        m = fmaxf(m, fabsf(g_tr[k].curv));
    }
    return m;
}
bool in_charge(float u) { return u >= g_td->charge0 && u <= g_td->charge1; }

void place_pads(void)
{
    g_npads = 0;
    /* weapon rows: two pads across */
    static const float wf[] = { 0.17f, 0.46f, 0.74f };
    for (int i = 0; i < NC(wf); i++) {
        float u = g_len * wf[i];
        int k = (int)(u / STEP);
        float hw = g_tr[k].hw;
        g_pad[g_npads++] = (pad_t){ u, -hw * 0.42f, PAD_WEAPON };
        g_pad[g_npads++] = (pad_t){ u, hw * 0.42f, PAD_WEAPON };
    }
    /* speed pads: where the next 90 m are nearly straight, at least 130 m apart */
    float last = -1e9f;
    int side = 0;
    for (float u = 60.f; u < g_len - 60.f && g_npads < MAX_PADS; u += 10.f) {
        if (u - last < 130.f || in_charge(u) || in_charge(u + 20.f))
            continue;
        bool near_weapon = false;
        for (int i = 0; i < NC(wf); i++)
            if (fabsf(u - g_len * wf[i]) < 30.f)
                near_weapon = true;
        if (near_weapon || max_curv(u, 90.f) > 1.f / 260.f)
            continue;
        int k = (int)(u / STEP);
        float hw = g_tr[k].hw;
        static const float sx[] = { -0.45f, 0.45f, 0.f };
        g_pad[g_npads++] = (pad_t){ u, hw * sx[side % 3], PAD_BOOST };
        /* a second one further on, the other side */
        if (g_npads < MAX_PADS)
            g_pad[g_npads++] = (pad_t){ u + 24.f, hw * sx[(side + 1) % 3], PAD_BOOST };
        side++;
        last = u;
    }
}

/* ── Teams and ship meshes ───────────────────────────────────────────────── */
const team_t k_team[NSHIPS] = {
    { "VOLTA", 0x2060E0, 0xF0F0F4, 0xFFC020 },
    { "KESTREL", 0xE02828, 0xF0F0F4, 0x202020 },
    { "NOVA", 0x8040C8, 0xF0C040, 0xF0F0F4 },
    { "AXION", 0xF0D020, 0x2040A0, 0x202020 },
    { "RAPTA", 0x26262C, 0xFF7010, 0xFF7010 },
    { "ZENITH", 0x20B060, 0xE8E8EC, 0x104030 },
};

/* ── Speed classes ───────────────────────────────────────────────────────── */
const class_t k_class[NCLASSES] = {
    { "VENOM", 72.f, 40.f, 1.70f },
    { "FLASH", 86.f, 46.f, 1.85f },
    { "RAPIER", 100.f, 53.f, 2.00f },
    { "PHANTOM", 116.f, 60.f, 2.20f },
};
int g_class = 1;
const class_t *g_cl = &k_class[1];

/* ── Ships ─────────────────────────────────────────────────────────────── */
const char *const wpn_name[NWPN] = { "", "ROCKET", "MINES", "TURBO", "SHIELD" };
ship_t g_ship[NSHIPS];
proj_t g_proj[MAX_PROJ];

/* race state */
int g_state = ST_TITLE;
float g_state_t, g_race_t;
int g_laps = 3;
bool g_auto, g_show_fps;
float g_shake;
char g_msg[32];
float g_msg_t;
float g_best_lap_rec, g_best_race_rec;    /* records of this track and class */
bool g_new_lap_rec, g_new_race_rec;
static bool g_resumed;                           /* the countdown of a continued race */

void note(const char *m, float t)
{
    snprintf(g_msg, sizeof(g_msg), "%s", m);
    g_msg_t = t;
}

/* the world pose of a ship from its track state */
void ship_pose(ship_t *s, float dt)
{
    frame_t f;
    track_frame(s->u, &f);
    s->hover_ph += dt * 5.3f;
    float h = HOVER + 0.07f * sinf(s->hover_ph) + (s->dead ? -0.6f : 0);
    float cy = cosf(s->yaw), sy = sinf(s->yaw);
    float fwd[3], up[3], right[3];
    for (int q = 0; q < 3; q++) {
        s->pos[q] = f.p[q] + f.r[q] * s->x + f.u[q] * h;
        fwd[q] = f.t[q] * cy + f.r[q] * sy;
    }
    v3_norm(fwd);
    /* lean into turns, pitch the nose with thrust */
    float lean = clampf(s->yawrate * 0.22f + s->steer * 0.12f, -0.5f, 0.5f);
    if (s->ab_l != s->ab_r)
        lean += s->ab_r ? 0.12f : -0.12f;
    s->roll += (lean - s->roll) * fminf(1.f, dt * 6.f);
    float nose = s->thrust * 0.03f + (s->boost_t > 0 ? 0.04f : 0) - ((s->ab_l && s->ab_r) ? 0.05f : 0);
    s->nose += (nose - s->nose) * fminf(1.f, dt * 4.f);
    float r0[3];
    v3_cross(r0, fwd, f.u);
    v3_norm(r0);
    float u0[3];
    v3_cross(u0, r0, fwd);
    float cr = cosf(s->roll), sr = sinf(s->roll), cn = cosf(s->nose), sn = sinf(s->nose);
    for (int q = 0; q < 3; q++) {
        up[q] = u0[q] * cr + r0[q] * sr;
        right[q] = r0[q] * cr - u0[q] * sr;
    }
    for (int q = 0; q < 3; q++) {
        float a = fwd[q] * cn + up[q] * sn, b = up[q] * cn - fwd[q] * sn;
        fwd[q] = a;
        up[q] = b;
    }
    memcpy(s->fwd, fwd, sizeof(fwd));
    memcpy(s->up, up, sizeof(up));
    memcpy(s->right, right, sizeof(right));
}


static void ship_damage(ship_t *s, float amount)
{
    if (s->dead || s->finished)
        return;
    s->energy -= amount;
    s->hit_t = 0.5f;
    if (s->energy <= 0) {
        s->energy = 0;
        s->dead = true;
        s->dead_t = 0;
        look_burst(s->pos, 30, 0xFF6020, 26.f);
        snd_boom(s->human ? 0.5f : 0.25f);
        if (s->human) {
            note("ELIMINATED", 4.f);
            g_shake = 1.f;
        }
    }
}

static void place_on_grid(ship_t *s, int slot)
{
    float hw = g_tr[0].hw;
    s->dist = -14.0 - 11.0 * (slot / 2) - (slot & 1) * 5.5;
    s->u = wrapu((float)s->dist);
    s->x = (slot & 1) ? hw * 0.4f : -hw * 0.4f;
    s->yaw = s->va = s->vl = s->yawrate = 0;
}

/* one physics step for one ship */
static void ship_step(ship_t *s, float dt)
{
    const class_t *cl = g_cl;
    frame_t f;
    track_frame(s->u, &f);
    if (s->dead) {
        s->va *= expf(-1.5f * dt);
        s->vl *= expf(-2.f * dt);
        s->dead_t += dt;
    }
    bool racing = g_state == ST_RACE || g_state == ST_FINISH || g_state == ST_RESULTS || g_state == ST_TITLE;
    float steer = s->dead ? 0 : s->steer, thrust = (s->dead || !racing) ? 0 : s->thrust;
    /* yaw rate: steering plus the airbrakes */
    float turn = cl->turn * steer;
    if (s->ab_l && !s->ab_r) turn -= AB_TURN;
    if (s->ab_r && !s->ab_l) turn += AB_TURN;
    s->yawrate += (turn - s->yawrate) * fminf(1.f, dt * 7.f);
    s->yaw += s->yawrate * dt;
    /* velocity in the ship's frame */
    float cy = cosf(s->yaw), sy = sinf(s->yaw);
    float vf = s->va * cy + s->vl * sy, vs = -s->va * sy + s->vl * cy;
    float vmax = cl->vmax * (s->turbo_t > 0 ? 1.28f : 1.f) * (s->stun_t > 0 ? 0.55f : 1.f) * (s->dead ? 0 : 1);
    float acc = cl->accel * (s->turbo_t > 0 ? 1.6f : 1.f);
    if (thrust > 0 && vf < vmax)
        vf += acc * thrust * (1.f - vf / vmax) * dt;
    else if (thrust <= 0)
        vf -= vf * 0.30f * dt;
    if (vf > vmax)        /* the speed above the limit (pads) bleeds off */
        vf += (vmax - vf) * (s->boost_t > 0 ? 0.35f : 1.1f) * dt;
    if (s->ab_l) vf -= vf * 0.28f * dt;
    if (s->ab_r) vf -= vf * 0.28f * dt;
    /* hills: a share of gravity */
    vf -= 9.8f * f.slope * 0.55f * dt;
    /* grip: the sideways speed fades (less with an airbrake: it drifts) */
    float grip = (s->ab_l != s->ab_r) ? 6.0f : 9.5f;
    vs -= vs * fminf(1.f, grip * dt);
    s->va = vf * cy - vs * sy;
    s->vl = vf * sy + vs * cy;
    /* advance in track space; the track turns under the ship */
    float denom = clampf(1.f - f.curv * s->x, 0.4f, 1.6f);
    float du = s->va * dt / denom;
    float th = f.curv * du;
    float ct = cosf(th), st = sinf(th);
    float va = s->va * ct + s->vl * st, vl = -s->va * st + s->vl * ct;
    s->va = va;
    s->vl = vl;
    s->yaw -= th;
    s->x += s->vl * dt;
    s->dist += du;
    s->u = wrapu(s->u + du);
    /* walls */
    float lim = f.hw - SHIP_HALF;
    s->scrape_t = fmaxf(0, s->scrape_t - dt);
    if (fabsf(s->x) > lim) {
        float side = s->x > 0 ? 1.f : -1.f;
        float into = s->vl * side;
        s->x = lim * side;
        if (into > 0) {
            s->vl = -s->vl * 0.35f;
            float hit = into;
            s->va *= 1.f - fminf(0.35f, hit * 0.018f);
            s->yaw *= 0.55f;
            s->yawrate *= 0.3f;
            if (hit > 5.f) {
                float dmg = clampf(hit * 0.7f, 1.5f, 14.f);
                if (s->shield_t <= 0)
                    ship_damage(s, dmg);
                float p[3];
                track_point(s->u, side * (f.hw - 0.2f), 0.6f, p);
                look_burst(p, (int)clampf(hit * 0.6f, 3, 12), 0xFFC040, 10.f);
                if (s->human) {
                    snd_wall(clampf(hit * 0.02f, 0.1f, 0.45f));
                    g_shake = fmaxf(g_shake, clampf(hit * 0.03f, 0.1f, 0.8f));
                }
            }
        }
        s->scrape_t = 0.1f;
        s->va -= s->va * 0.25f * dt;
    }
    /* the nose can't swing round past the wall */
    if (s->yaw > 1.15f) { s->yaw = 1.15f; s->yawrate = fminf(s->yawrate, 0); }
    if (s->yaw < -1.15f) { s->yaw = -1.15f; s->yawrate = fmaxf(s->yawrate, 0); }
    if (s->va < -5.f)
        s->va = -5.f;
    /* the recharge lane */
    if (!s->dead && in_charge(s->u) && s->x < -f.hw + 3.6f && s->energy < 100.f)
        s->energy = fminf(100.f, s->energy + 22.f * dt);
    /* timers */
    s->boost_t = fmaxf(0, s->boost_t - dt);
    s->shield_t = fmaxf(0, s->shield_t - dt);
    s->stun_t = fmaxf(0, s->stun_t - dt);
    s->turbo_t = fmaxf(0, s->turbo_t - dt);
    s->hit_t = fmaxf(0, s->hit_t - dt);
    s->pad_t = fmaxf(0, s->pad_t - dt);
}

static int pick_weapon(const ship_t *s)
{
    /* the leaders get fewer turbos, the back of the field more */
    float r = frand();
    float turbo = s->place <= 2 ? 0.12f : 0.30f;
    if (r < turbo)
        return WPN_TURBO;
    r = frand();
    return r < 0.40f ? WPN_ROCKET : r < 0.72f ? WPN_MINES : WPN_SHIELD;
}

static void pads_check(ship_t *s)
{
    if (s->dead)
        return;
    for (int i = 0; i < g_npads; i++) {
        const pad_t *p = &g_pad[i];
        float du = wrapd(s->u - p->u);
        if (fabsf(du) > PAD_LEN * 0.5f + 0.5f || fabsf(s->x - p->x) > PAD_W * 0.5f + 0.4f)
            continue;
        if (s->last_pad == i && s->pad_t > 0)
            continue;
        s->last_pad = i;
        s->pad_t = 1.5f;
        if (p->type == PAD_BOOST) {
            float cy = cosf(s->yaw);
            s->va += 26.f * cy;
            s->boost_t = 1.6f;
            if (s->human) {
                snd_boost();
                g_shake = fmaxf(g_shake, 0.15f);
            }
        } else if (s->weapon == WPN_NONE) {
            s->weapon = pick_weapon(s);
            if (s->human) {
                snd_pickup();
                note(wpn_name[s->weapon], 1.2f);
            }
        }
    }
}

void fire_weapon(ship_t *s)
{
    int w = s->weapon;
    if (w == WPN_NONE || s->dead)
        return;
    s->weapon = WPN_NONE;
    if (w == WPN_TURBO) {
        s->turbo_t = 2.6f;
        s->boost_t = 2.6f;
        s->va += 12.f;
        if (s->human) snd_boost();
    } else if (w == WPN_SHIELD) {
        s->shield_t = 5.f;
        if (s->human) snd_shield();
    } else if (w == WPN_ROCKET) {
        for (int i = 0; i < MAX_PROJ; i++)
            if (g_proj[i].life <= 0) {
                g_proj[i] = (proj_t){ wrapu(s->u + 4.f), s->x, fmaxf(s->va, 20.f) + 75.f, 2.6f, (int)(s - g_ship), WPN_ROCKET };
                break;
            }
        if (s->human) snd_rocket();
        else if (fabsf(wrapd(s->u - PLAYER->u)) < 80.f) sfx(700, 200, 300, WAVE_NOISE, 0.12f);
    } else if (w == WPN_MINES) {
        int n = 0;
        for (int i = 0; i < MAX_PROJ && n < 3; i++)
            if (g_proj[i].life <= 0) {
                g_proj[i] = (proj_t){ wrapu(s->u - 4.f - (float)n * 1.5f), clampf(s->x + ((float)n - 1.f) * 1.8f, -6.f, 6.f), 0,
                                      22.f, (int)(s - g_ship), WPN_MINES };
                n++;
            }
        if (s->human) snd_mine();
    }
}

static void absorb_weapon(ship_t *s)
{
    if (s->weapon == WPN_NONE || s->dead)
        return;
    s->weapon = WPN_NONE;
    s->energy = fminf(100.f, s->energy + 18.f);
    if (s->human) {
        snd_absorb();
        note("ABSORBED", 1.f);
    }
}

static void hit_ship(ship_t *s, int type)
{
    float p[3];
    memcpy(p, s->pos, sizeof(p));
    if (s->shield_t > 0) {
        look_burst(p, 8, 0x60E0FF, 12.f);
        return;
    }
    look_burst(p, 16, type == WPN_ROCKET ? 0xFF8020 : 0xFF2020, 18.f);
    ship_damage(s, type == WPN_ROCKET ? 17.f : 9.f);
    s->stun_t = type == WPN_ROCKET ? 1.0f : 0.6f;
    s->yawrate += (frand() - 0.5f) * 3.f;
    if (s->human) {
        g_shake = 0.9f;
        snd_boom(0.35f);
    } else if (fabsf(wrapd(s->u - PLAYER->u)) < 90.f)
        snd_boom(0.15f);
}

static void proj_step(float dt)
{
    for (int i = 0; i < MAX_PROJ; i++) {
        proj_t *p = &g_proj[i];
        if (p->life <= 0)
            continue;
        p->life -= dt;
        p->u = wrapu(p->u + p->v * dt);
        for (int k = 0; k < NSHIPS; k++) {
            ship_t *s = &g_ship[k];
            if (s->dead || (k == p->owner && p->type == WPN_ROCKET))
                continue;
            float du = wrapd(s->u - p->u), dx = s->x - p->x;
            float ru = p->type == WPN_ROCKET ? 2.8f : 1.8f, rx = p->type == WPN_ROCKET ? 1.7f : 1.4f;
            if (fabsf(du) < ru && fabsf(dx) < rx) {
                hit_ship(s, p->type);
                p->life = 0;
                break;
            }
        }
        if (p->life <= 0 && p->type == WPN_ROCKET) {
            float q[3];
            track_point(p->u, p->x, 1.0f, q);
            look_burst(q, 6, 0xFF8020, 10.f);
        }
    }
}

static void collide_ships(void)
{
    for (int i = 0; i < NSHIPS; i++)
        for (int j = i + 1; j < NSHIPS; j++) {
            ship_t *a = &g_ship[i], *b = &g_ship[j];
            if (a->dead || b->dead)
                continue;
            float du = wrapd(b->u - a->u), dx = b->x - a->x;
            if (fabsf(du) > 4.4f || fabsf(dx) > 2.3f)
                continue;
            /* push apart across the track; the one behind loses speed into the one ahead */
            float push = (2.3f - fabsf(dx)) * 0.5f, side = dx >= 0 ? 1.f : -1.f;
            a->x -= push * side;
            b->x += push * side;
            float rv = b->vl - a->vl;
            if (rv * side < 0) {
                a->vl += rv * 0.5f;
                b->vl -= rv * 0.5f;
            }
            if (fabsf(dx) < 1.6f) {
                ship_t *back = du > 0 ? a : b, *front = du > 0 ? b : a;
                if (back->va > front->va) {
                    float d = back->va - front->va;
                    back->va -= d * 0.6f;
                    front->va += d * 0.3f;
                }
            }
            if ((a->human || b->human) && fabsf(rv) > 3.f) {
                snd_wall(0.18f);
                g_shake = fmaxf(g_shake, 0.25f);
            }
        }
}

/* the computer: a racing line towards the inside of the bends ahead, airbrakes when the
   turn needs more than steering, lifts off for the tightest ones */
static void ai_drive(ship_t *s, float dt)
{
    const class_t *cl = g_cl;
    s->steer = 0;
    s->thrust = 0;
    s->ab_l = s->ab_r = false;
    if (s->dead)
        return;
    frame_t f;
    track_frame(s->u, &f);
    float v = fmaxf(s->va, 10.f);
    float look = fmaxf(18.f, v * 0.55f);
    frame_t fa;
    track_frame(s->u + look, &fa);
    float c_ahead = 0;
    for (int i = 1; i <= 3; i++) {
        frame_t q;
        track_frame(s->u + v * 0.35f * (float)i, &q);
        c_ahead += q.curv / 3.f;
    }
    float lim = f.hw - 2.4f;
    float xt = clampf(c_ahead * 420.f, -lim, lim) + s->line_off;
    /* dodge a ship just ahead in the same lane */
    for (int k = 0; k < NSHIPS; k++) {
        const ship_t *o = &g_ship[k];
        if (o == s || o->dead)
            continue;
        float du = wrapd(o->u - s->u);
        if (du > 0 && du < 18.f && fabsf(o->x - s->x) < 2.6f && o->va < s->va + 2.f)
            xt += (o->x > s->x ? -1.f : 1.f) * 3.2f;
    }
    /* go for speed pads that are close to the line */
    for (int i = 0; i < g_npads; i++) {
        float du = wrapd(g_pad[i].u - s->u);
        if (du > 5.f && du < 60.f && fabsf(g_pad[i].x - xt) < 4.5f &&
            (g_pad[i].type == PAD_BOOST || s->weapon == WPN_NONE)) {
            xt = g_pad[i].x;
            break;
        }
    }
    /* low on energy: through the recharge lane */
    if (s->energy < 55.f && (in_charge(s->u) || (wrapd(g_td->charge0 - s->u) > 0 && wrapd(g_td->charge0 - s->u) < 70.f)))
        xt = -lim;
    xt = clampf(xt, -lim, lim);
    float denom = clampf(1.f - f.curv * s->x, 0.4f, 1.6f);
    float yaw_t = atan2f(xt - s->x, look) * 0.9f;
    float want = f.curv * s->va / denom + (yaw_t - s->yaw) * 3.2f - s->vl * 0.05f;
    float st = want / cl->turn;
    if (st > 1.15f) s->ab_r = true;
    if (st < -1.15f) s->ab_l = true;
    s->steer = clampf(st, -1.f, 1.f);
    /* speed: the class top speed scaled by skill and a little rubber band to the player */
    float lead = (float)(s->dist - PLAYER->dist);
    float rubber = (g_auto || PLAYER->dead || PLAYER->finished) ? 1.f : clampf(1.f - lead * 0.00035f, 0.93f, 1.05f);
    float vt = cl->vmax * s->skill * rubber;
    float cmax = 0;
    for (int i = 1; i <= 4; i++) {
        frame_t q;
        track_frame(s->u + v * 0.3f * (float)i, &q);
        cmax = fmaxf(cmax, fabsf(q.curv));
    }
    float vlim = (cl->turn + AB_TURN) * 0.92f / fmaxf(cmax, 1e-4f);
    if (vlim < vt) vt = vlim;
    s->thrust = s->va < vt ? 1.f : 0.f;
    if (s->va > vt + 8.f)
        s->ab_l = s->ab_r = true;
    /* weapons */
    s->ai_fire_t -= dt;
    if (s->weapon != WPN_NONE && s->ai_fire_t <= 0) {
        s->ai_fire_t = 0.4f + frand() * 0.6f;
        bool use = false;
        if (s->weapon == WPN_TURBO)
            use = cmax < 1.f / 300.f;
        else if (s->weapon == WPN_SHIELD)
            use = s->energy < 60.f || frand() < 0.1f;
        else if (s->energy < 30.f) {
            absorb_weapon(s);
            return;
        } else
            for (int k = 0; k < NSHIPS; k++) {
                const ship_t *o = &g_ship[k];
                if (o == s || o->dead)
                    continue;
                float du = wrapd(o->u - s->u);
                if (s->weapon == WPN_ROCKET && du > 6.f && du < 90.f && fabsf(o->x - s->x) < 2.2f)
                    use = frand() < 0.7f;
                if (s->weapon == WPN_MINES && du < -4.f && du > -45.f)
                    use = frand() < 0.6f;
            }
        if (use)
            fire_weapon(s);
    }
}

/* ── Records and settings ──────────────────────────────────────────────── */
#define DATA_DIR "/sd/data/skyrift_hd"
#define REC_PATH DATA_DIR "/records.txt"
#define SAVE_PATH DATA_DIR "/save.txt"
int g_save_lap = -1;                        /* the player's lap in the saved race, -1 = none */
float g_rec[NTRACKS][4][2];                 /* best lap, best race */
bool g_roller;                              /* a roller steers (boards that have one) */
bool g_autothrust;
int g_team;                                 /* the player's team */

void records_io(bool save)
{
    if (save && g_auto)
        return;
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(REC_PATH, "w");
        if (!f)
            return;
        for (int t = 0; t < NTRACKS; t++)
            for (int c = 0; c < NCLASSES; c++)
                fprintf(f, "%d %d %.3f %.3f\n", t, c, (double)g_rec[t][c][0], (double)g_rec[t][c][1]);
        fclose(f);
    } else {
        FILE *f = fopen(REC_PATH, "r");
        if (!f)
            return;
        int t, c;
        float a, b;
        while (fscanf(f, "%d %d %f %f", &t, &c, &a, &b) == 4)
            if (t >= 0 && t < NTRACKS && c >= 0 && c < NCLASSES) {
                g_rec[t][c][0] = a;
                g_rec[t][c][1] = b;
            }
        fclose(f);
    }
}

/* ── The race ──────────────────────────────────────────────────────────── */
int g_order[NSHIPS];      /* ships by place */
int g_watch;              /* the ship the camera follows */
static int g_beeps;

void race_reset(void)
{
    memset(g_ship, 0, sizeof(g_ship));
    memset(g_proj, 0, sizeof(g_proj));
    /* the player starts at the back, the other teams in front */
    int t = 0;
    for (int i = 0; i < NSHIPS; i++) {
        ship_t *s = &g_ship[i];
        if (i == 0)
            s->team = g_team;
        else {
            if (t == g_team)
                t++;
            s->team = t++;
        }
        s->human = i == 0 && !g_auto;
        s->energy = 100.f;
        s->last_pad = -1;
        s->skill = 0.90f + 0.018f * (float)(NSHIPS - i) + frand() * 0.02f;
        s->line_off = (frand() - 0.5f) * 2.4f;
        s->hover_ph = frand() * 6.f;
        place_on_grid(s, i == 0 ? NSHIPS - 1 : i - 1);
        g_order[i] = i;
    }
    if (g_auto)
        g_ship[0].skill = 0.985f;
    g_race_t = 0;
    g_state_t = 0;
    g_beeps = -1;
    g_resumed = false;
    g_new_lap_rec = g_new_race_rec = false;
    g_best_lap_rec = g_rec[g_track_i][g_class][0];
    g_best_race_rec = g_rec[g_track_i][g_class][1];
    g_watch = 0;
    look_cam(g_tr[0].t);
    for (int i = 0; i < NSHIPS; i++)
        ship_pose(&g_ship[i], 0);
}

void start_race(void)
{
    race_reset();
    g_state = ST_COUNT;
    g_state_t = 0;
    g_msg_t = 0;
}

/* the title screen: the field races on its own, the camera watches from beside the track */
void start_attract(void)
{
    bool a = g_auto;
    g_auto = true;
    race_reset();
    g_auto = a;
    g_ship[0].human = false;
    g_state = ST_TITLE;
    g_state_t = 0;
    g_watch = NSHIPS - 1;
    look_tv();
}

static void sort_places(void)
{
    for (int i = 0; i < NSHIPS; i++)
        g_order[i] = i;
    for (int i = 1; i < NSHIPS; i++) {
        int k = g_order[i], j = i - 1;
        while (j >= 0) {
            const ship_t *a = &g_ship[g_order[j]], *b = &g_ship[k];
            /* b goes before a? finished ones by time, then the living by distance, the dead last */
            bool before;
            if (a->finished != b->finished)
                before = b->finished;
            else if (a->finished)
                before = b->finish_t < a->finish_t;
            else if (a->dead != b->dead)
                before = !b->dead;
            else
                before = b->dist > a->dist;
            if (!before)
                break;
            g_order[j + 1] = g_order[j];
            j--;
        }
        g_order[j + 1] = k;
    }
    for (int i = 0; i < NSHIPS; i++)
        g_ship[g_order[i]].place = i + 1;
}

/* a race over (finished or eliminated): the save is spent (not by the computer's test races) */
static void save_spent(void)
{
    if (g_auto || g_save_lap < 0)
        return;
    remove(SAVE_PATH);
    g_save_lap = -1;
}

static void laps_check(ship_t *s)
{
    if (s->finished || s->dead || g_state == ST_COUNT)
        return;
    int done = s->dist < 0 ? 0 : (int)(s->dist / (double)g_len);
    if (done <= s->lap)
        return;
    float lt = g_race_t - s->lap_start;
    s->lap = done;
    s->lap_start = g_race_t;
    s->last_lap = lt;
    if (s->best_lap <= 0 || lt < s->best_lap)
        s->best_lap = lt;
    if (s == PLAYER && g_state == ST_RACE) {
        if (lt > 0 && (g_best_lap_rec <= 0 || lt < g_best_lap_rec)) {
            g_best_lap_rec = lt;
            g_new_lap_rec = true;
            g_rec[g_track_i][g_class][0] = lt;
            records_io(true);
        }
        char m[32];
        if (s->lap == g_laps - 1)
            note("FINAL LAP", 2.f);
        else if (s->lap < g_laps) {
            snprintf(m, sizeof(m), "LAP %d", s->lap + 1);
            note(m, 1.5f);
        }
        snd_lap();
    }
    if (s->lap >= g_laps) {
        s->finished = true;
        s->finish_t = g_race_t;
        if (s == PLAYER && g_state == ST_RACE) {
            if (g_best_race_rec <= 0 || g_race_t < g_best_race_rec) {
                g_best_race_rec = g_race_t;
                g_new_race_rec = true;
                g_rec[g_track_i][g_class][1] = g_race_t;
                records_io(true);
            }
            g_state = ST_FINISH;
            g_state_t = 0;
            s->human = false;      /* the computer brings it home */
            save_spent();
        }
    }
}

/* ── Input ─────────────────────────────────────────────────────────────── */
static uint32_t s_prev_btn = ~0u;
static float s_pad_steer, s_pot_f = -1.f;
#define POT_MID   32768.f
#define POT_RANGE 26000.f

static float stick_curve(int raw)
{
    const float dz = 0.12f;
    float v = clampf((float)raw / 30000.f, -1.f, 1.f), m = fabsf(v);
    if (m <= dz)
        return 0;
    float u = (m - dz) / (1.f - dz);
    u = u * (0.25f + 0.75f * u);
    return v < 0 ? -u : u;
}

input_t read_input(float dt)
{
    input_t a = { 0 };
    papp_gamepad_t pad = { 0 };
    uint32_t held = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
    uint32_t press = held & ~s_prev_btn;
    s_prev_btn = held;
    if (press & (PAPP_BTN_A | PAPP_BTN_START))
        a.start = true;
    if (press & (PAPP_BTN_START | PAPP_BTN_SELECT))
        a.pause = true;
    if (press & PAPP_BTN_B)
        a.fire = true;
    if (press & PAPP_BTN_X)
        a.absorb = true;
    float thrust = 0;
    if (held & (PAPP_BTN_A | PAPP_BTN_R2 | PAPP_BTN_UP))
        thrust = 1.f;
    if (pad.rt > 2000)
        thrust = fmaxf(thrust, (float)pad.rt / 65535.f);
    if (held & PAPP_BTN_L1) a.ab_l = true;
    if (held & PAPP_BTN_R1) a.ab_r = true;
    if (held & (PAPP_BTN_DOWN | PAPP_BTN_L2))
        a.ab_l = a.ab_r = true;
    float dig = 0;
    if (held & PAPP_BTN_LEFT) dig -= 1.f;
    if (held & PAPP_BTN_RIGHT) dig += 1.f;
    /* pad left/right ramp in quickly; the stick is analog; the roller is absolute */
    float ramp = (dig == 0 || dig * s_pad_steer < 0 ? 9.f : 5.f) * dt;
    s_pad_steer += clampf(dig - s_pad_steer, -ramp, ramp);
    float steer = s_pad_steer;
    if (dig == 0 && (pad.lx > 3600 || pad.lx < -3600))
        steer = stick_curve(pad.lx);
    if (g_roller && dig == 0) {
        int pv = papp_input_analog(PAPP_ANALOG_PADDLE);
        if (pv >= 0) {
            if (s_pot_f < 0) s_pot_f = (float)pv;
            s_pot_f += ((float)pv - s_pot_f) * fminf(1.f, dt * 30.f);
            float v = clampf((s_pot_f - POT_MID) / POT_RANGE, -1.f, 1.f);
            const float dz = 0.04f;
            steer = fabsf(v) < dz ? 0 : (v - copysignf(dz, v)) / (1.f - dz);
        }
    }
    a.steer = steer;
    if (g_autothrust)
        thrust = (a.ab_l && a.ab_r) ? 0.f : 1.f;
    a.thrust = thrust;
    return a;
}

/* ── Update ─────────────────────────────────────────────────────────────── */
void update(const input_t *in, float dt)
{
    g_state_t += dt;
    if (g_msg_t > 0)
        g_msg_t -= dt;
    g_shake = fmaxf(0, g_shake - dt * 1.8f);
    ship_t *pl = PLAYER;
    if (g_state == ST_COUNT) {
        int b = (int)g_state_t;
        if (b > g_beeps && b <= 3) {
            g_beeps = b;
            snd_beep(b == 3);
        }
        if (g_state_t >= 3.f) {
            g_state = ST_RACE;
            note("GO", 1.f);
            /* a continued race keeps its clock and has no launch boost */
            if (!g_resumed) {
                g_race_t = 0;
                /* a launch boost for full thrust at the start */
                for (int i = 0; i < NSHIPS; i++)
                    if (g_ship[i].thrust > 0.9f)
                        g_ship[i].va += g_ship[i].human ? 14.f : 6.f + frand() * 8.f;
            }
            g_resumed = false;
        }
    }
    if (g_state == ST_RACE || g_state == ST_FINISH || g_state == ST_RESULTS)
        g_race_t += dt;
    /* controls */
    for (int i = 0; i < NSHIPS; i++) {
        ship_t *s = &g_ship[i];
        if (s->human && (g_state == ST_RACE || g_state == ST_COUNT)) {
            s->steer = in->steer;
            s->thrust = in->thrust;
            s->ab_l = in->ab_l;
            s->ab_r = in->ab_r;
            if (g_state == ST_RACE) {
                if (in->fire) fire_weapon(s);
                if (in->absorb) absorb_weapon(s);
            }
        } else {
            ai_drive(s, dt);
            if (g_state == ST_COUNT)
                s->thrust = g_state_t > 2.2f ? 1.f : 0.f;
        }
    }
    /* physics in small steps */
    int n = (int)ceilf(dt / (1.f / 120.f));
    if (n < 1) n = 1;
    float h = dt / (float)n;
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < NSHIPS; i++)
            ship_step(&g_ship[i], h);
        collide_ships();
        for (int i = 0; i < NSHIPS; i++)
            pads_check(&g_ship[i]);
    }
    proj_step(dt);
    for (int i = 0; i < NSHIPS; i++) {
        laps_check(&g_ship[i]);
        ship_pose(&g_ship[i], dt);
        ship_t *s = &g_ship[i];
        s->flame += ((s->dead ? 0 : 0.35f + s->thrust * 0.6f + (s->boost_t > 0 ? 0.6f : 0)) - s->flame) * fminf(1.f, dt * 8.f);
    }
    sort_places();
    /* the player out: watch the race on, then the results */
    if (g_state == ST_RACE && pl->dead && pl->dead_t > 0.f) {
        g_state = ST_FINISH;
        g_state_t = 0;
        save_spent();
    }
    if (g_state == ST_FINISH && g_state_t > 3.5f) {
        g_state = ST_RESULTS;
        g_state_t = 0;
    }
    if (g_state == ST_TITLE) {
        g_watch = g_order[0];
        /* the attract race goes round for ever */
        for (int i = 0; i < NSHIPS; i++)
            if (g_ship[i].dead && g_ship[i].dead_t > 3.f) {
                g_ship[i].dead = false;
                g_ship[i].energy = 100.f;
            }
    }
    /* sound */
    const ship_t *w = &g_ship[g_watch];
    bool loud = g_state != ST_TITLE && !w->dead;
    audio_ship(70.f + fmaxf(w->va, 0) * 2.4f + w->thrust * 25.f, loud ? 0.14f + 0.12f * w->thrust : (g_state == ST_TITLE ? 0.04f : 0),
               loud && (w->boost_t > 0 || w->turbo_t > 0) ? 0.12f : 0, loud ? clampf(w->va / 140.f, 0, 1) * 0.25f : 0, loud && w->scrape_t > 0 ? 0.18f : 0);
}
/* ── The saved race ────────────────────────────────────────────────────────
 * "SKYRIFT 1", then the race (track, class, laps, team, race time in ms), then a line per ship:
 * distance and position along the track (cm), across (cm), yaw, energy, weapon, laps done, lap
 * start, best and last lap, out / finished and the finish time (ms), the computer's skill and line. */
void save_peek(void)
{
    g_save_lap = -1;
    FILE *f = fopen(SAVE_PATH, "r");
    if (!f)
        return;
    int t, c, l, tm, lap;
    if (fscanf(f, "SKYRIFT 1 track %d class %d laps %d team %d race %*d ship %*d %*d %*d %*d %*d %*d %d", &t, &c, &l,
               &tm, &lap) == 5 &&
        lap >= 0 && lap < l)
        g_save_lap = lap;
    fclose(f);
}

bool save_race(void)
{
    if (g_state != ST_RACE && g_state != ST_COUNT)
        return false;
    if (PLAYER->dead || PLAYER->finished)
        return false;
    mkdir("/sd/data", 0777);
    mkdir(DATA_DIR, 0777);
    FILE *f = fopen(SAVE_PATH, "w");
    if (!f) {
        papp_log("skyrift_hd: cannot write %s\n", SAVE_PATH);
        return false;
    }
    fprintf(f, "SKYRIFT 1 track %d class %d laps %d team %d race %d\n", g_track_i, g_class, g_laps, g_team,
            (int)(g_race_t * 1000.f));
    for (int i = 0; i < NSHIPS; i++) {
        const ship_t *s = &g_ship[i];
        fprintf(f, "ship %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", (int)(s->dist * 100.0), (int)(s->u * 100.f),
                (int)(s->x * 100.f), (int)(s->yaw * 1000.f), (int)(s->energy * 10.f), s->weapon, s->lap,
                (int)(s->lap_start * 1000.f), (int)(s->best_lap * 1000.f), (int)(s->last_lap * 1000.f),
                s->dead ? 1 : 0, s->finished ? 1 : 0, (int)(s->finish_t * 1000.f), (int)(s->skill * 10000.f),
                (int)(s->line_off * 1000.f));
    }
    bool ok = fclose(f) == 0;
    if (ok)
        g_save_lap = PLAYER->lap;
    papp_log("skyrift_hd: %s at lap %d, race %.2f s\n", ok ? "saved" : "could not save", PLAYER->lap + 1, (double)g_race_t);
    return ok;
}

typedef struct { int d, u, x, yaw, en, wpn, lap, ls, best, last, dead, fin, ft, skill, line; } save_ship_t;

bool load_race(void)
{
    FILE *f = fopen(SAVE_PATH, "r");
    if (!f)
        return false;
    int t, c, l, tm, rt;
    save_ship_t ss[NSHIPS];
    bool ok = fscanf(f, "SKYRIFT 1 track %d class %d laps %d team %d race %d", &t, &c, &l, &tm, &rt) == 5 && t >= 0 &&
              t < NTRACKS && c >= 0 && c < NCLASSES && l >= 1 && l <= 9 && tm >= 0 && tm < NSHIPS && rt >= 0;
    for (int i = 0; ok && i < NSHIPS; i++) {
        save_ship_t *q = &ss[i];
        ok = fscanf(f, " ship %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &q->d, &q->u, &q->x, &q->yaw, &q->en, &q->wpn,
                    &q->lap, &q->ls, &q->best, &q->last, &q->dead, &q->fin, &q->ft, &q->skill, &q->line) == 15 &&
             q->wpn >= 0 && q->wpn < NWPN && q->lap >= 0 && q->lap <= l && q->en >= 0 && q->en <= 1000;
    }
    fclose(f);
    if (!ok || ss[0].dead || ss[0].fin || ss[0].lap >= l) {
        papp_log("skyrift_hd: the saved race is damaged\n");
        return false;
    }
    if (t != g_track_i && !track_switch(t)) {
        papp_log("skyrift_hd: out of memory building %s\n", k_track[t].name);
        track_switch(0);
        return false;
    }
    g_class = c;
    g_cl = &k_class[c];
    g_laps = l;
    g_team = tm;
    race_reset();
    for (int i = 0; i < NSHIPS; i++) {
        ship_t *s = &g_ship[i];
        const save_ship_t *q = &ss[i];
        s->dist = (double)q->d / 100.0;
        s->u = wrapu((float)q->u / 100.f);
        s->x = (float)q->x / 100.f;              /* the walls hold it on the track */
        s->yaw = clampf((float)q->yaw / 1000.f, -1.15f, 1.15f);
        s->va = s->vl = s->yawrate = 0;          /* all go again from a standstill after the countdown */
        s->energy = (float)q->en / 10.f;
        s->weapon = q->wpn;
        s->lap = q->lap;
        s->lap_start = (float)q->ls / 1000.f;
        s->best_lap = (float)q->best / 1000.f;
        s->last_lap = (float)q->last / 1000.f;
        s->dead = q->dead != 0;
        s->dead_t = s->dead ? 5.f : 0;
        s->finished = q->fin != 0;
        s->finish_t = (float)q->ft / 1000.f;
        if (i > 0) {
            s->skill = (float)q->skill / 10000.f;
            s->line_off = (float)q->line / 1000.f;
        }
        ship_pose(s, 0);
    }
    sort_places();
    g_race_t = (float)rt / 1000.f;
    g_state = ST_COUNT;
    g_state_t = 0;
    g_msg_t = 0;
    g_resumed = true;
    frame_t fr;
    track_frame(PLAYER->u, &fr);
    look_cam(fr.t);
    g_save_lap = PLAYER->lap;
    papp_log("skyrift_hd: continued %s at lap %d, race %.2f s\n", g_td->name, PLAYER->lap + 1, (double)g_race_t);
    return true;
}

void input_reset(void) { s_prev_btn = ~0u; }
