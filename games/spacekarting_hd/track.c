/*
 * Space Karting: the tracks.
 *
 * A track is a canyon whose centre line z(x) and half width are sums of sines with whole
 * waves per lap, so it repeats every LOOP_L metres along x without a seam: a lap is one
 * period, and every position is kept in [0, LOOP_L). The canyon is cut into NCH chunks of
 * 32 m; each has a floor mesh (the floor layer: shadows fall on it), a wall mesh and, in
 * tunnels, a glow mesh (neon, unlit), in two levels of detail.
 *
 * Features come from the track's table (feat_t), placed by chunk:
 *   FT_TUNNEL  a tube (TUN_HW x TUN_H) over n chunks; the chunk before it is a flared mouth
 *   FT_RINGS   n boost hoops 14 m apart (a "colour tunnel"): fly through one = a short boost
 *   FT_PODS    a row of bonus pods across the canyon
 *   FT_LASER   three beams across the canyon that switch on and off in turn (never all three)
 *   FT_DOORS   blast doors in a tunnel that open and close
 *   FT_ARCH    a stone arch (fly under it)
 *   FT_VENT    an updraft from a floor vent that lifts karts
 * Moving things depend only on the race clock, so every console sees them alike.
 *
 * A new track = a new entry in k_tracks[].
 */
#include "sk.h"

#include <stdio.h>

/* ── The tracks ──────────────────────────────────────────────────────────── */
static const feat_t k_feat_redrock[] = {
    { FT_PODS, 9, 5, 0, 0 },      { FT_RINGS, 18, 7, 0, 12.f },  { FT_TUNNEL, 28, 8, 0, 0 },
    { FT_DOORS, 32, 1, 3.2f, 0 }, { FT_PODS, 40, 5, 0, 0 },      { FT_VENT, 46, 1, -9.f, 0 },
    { FT_VENT, 47, 1, 9.f, 0 },   { FT_LASER, 53, 1, 2.4f, 0 },  { FT_ARCH, 61, 1, 0, 0 },
    { FT_PODS, 68, 5, 0, 0 },     { FT_TUNNEL, 76, 6, 0, 0 },    { FT_RINGS, 78, 5, 0, 9.f },
    { FT_RINGS, 88, 6, -6.f, 22.f }, { FT_ARCH, 95, 1, 0, 0 },   { FT_PODS, 101, 5, 0, 0 },
    { FT_LASER, 110, 1, 2.0f, 0 }, { FT_VENT, 116, 1, 0, 0 },    { FT_PODS, 121, 5, 0, 0 },
};
static const feat_t k_feat_neon[] = {
    { FT_PODS, 8, 5, 0, 0 },      { FT_TUNNEL, 16, 10, 0, 0 },   { FT_RINGS, 18, 8, 0, 9.f },
    { FT_DOORS, 24, 1, 2.6f, 0 }, { FT_PODS, 32, 5, 0, 0 },      { FT_LASER, 40, 1, 2.2f, 0 },
    { FT_ARCH, 47, 1, 0, 0 },     { FT_VENT, 52, 1, 6.f, 0 },    { FT_RINGS, 56, 6, 5.f, 26.f },
    { FT_PODS, 64, 5, 0, 0 },     { FT_TUNNEL, 72, 7, 0, 0 },    { FT_DOORS, 74, 1, 2.0f, 0 },
    { FT_DOORS, 77, 1, 2.8f, 0 }, { FT_PODS, 88, 5, 0, 0 },      { FT_LASER, 96, 1, 1.8f, 0 },
    { FT_TUNNEL, 104, 5, 0, 0 },  { FT_RINGS, 105, 4, 0, 9.f },  { FT_PODS, 116, 5, 0, 0 },
    { FT_VENT, 122, 1, -8.f, 0 },
};

const track_def_t k_tracks[] = {
    { .name = "REDROCK RUN",
      .zc_amp = { 70.f, 30.f, 14.f, 4.f }, .zc_ph = { 0.4f, 1.9f, 4.0f, 2.2f }, .zc_k = { 2, 5, 9, 19 },
      .hw0 = 30.f, .hw_amp = { 8.f, 5.f }, .hw_ph = { 0.7f, 2.9f }, .hw_k = { 7, 15 },
      .band = { 0x7A3420, 0x9C4628, 0xBC6438, 0xCF8450, 0xB45C36, 0xD8A068 },
      .scree = { 0xA46A44, 0x9C6440 }, .sand = { 0xCCA070, 0xC29466 }, .river = { 0x3A6E8C, 0x44789A },
      .sky_top = 0x2C5CB0, .sky_hz = 0xD4D8DC, .mesa = 0xA87460, .fog = 0xE2C4A6,
      .tun_wall = 0x4A505C, .tun_floor = 0x30343C, .tun_glow = 0x30E8FF,
      .feats = k_feat_redrock, .nfeat = (int)(sizeof(k_feat_redrock) / sizeof(k_feat_redrock[0])) },
    { .name = "NEON RIFT",
      .zc_amp = { 60.f, 36.f, 12.f, 5.f }, .zc_ph = { 2.1f, 0.3f, 1.2f, 3.3f }, .zc_k = { 3, 4, 11, 17 },
      .hw0 = 29.f, .hw_amp = { 7.f, 5.f }, .hw_ph = { 1.5f, 0.2f }, .hw_k = { 5, 13 },
      .band = { 0x3A2A4A, 0x4E3460, 0x6A4278, 0x80508A, 0x5E3C70, 0x9A70A8 },
      .scree = { 0x4A3A58, 0x443452 }, .sand = { 0x6A5A7A, 0x625272 }, .river = { 0x20B0C0, 0x28C0D0 },
      .sky_top = 0x140C38, .sky_hz = 0xE07858, .mesa = 0x3A2448, .fog = 0x8A5A88,
      .tun_wall = 0x2A2E3A, .tun_floor = 0x1C1E26, .tun_glow = 0xFF40D0,
      .feats = k_feat_neon, .nfeat = (int)(sizeof(k_feat_neon) / sizeof(k_feat_neon[0])) },
};
const int k_ntracks = (int)(sizeof(k_tracks) / sizeof(k_tracks[0]));
const track_def_t *g_trk = &k_tracks[0];
track_rt_t g_tr;
const float k_laser_y[LASER_YS] = { 6.f, 18.f, 31.f };
float g_view_d = 900.f;                               /* the haze has all but swallowed the canyon there: 8 % are left */

/* ── Shape ───────────────────────────────────────────────────────────────── */
void trk_canyon(float x, float *zc, float *hw, float *nx, float *nz)
{
    const track_def_t *t = g_trk;
    const float w = PI2 / LOOP_L;
    if (zc) {
        float z = 0;
        for (int i = 0; i < 4; i++)
            z += t->zc_amp[i] * sinf((float)t->zc_k[i] * w * x + t->zc_ph[i]);
        *zc = z;
    }
    if (hw)
        *hw = t->hw0 + t->hw_amp[0] * sinf((float)t->hw_k[0] * w * x + t->hw_ph[0]) +
              t->hw_amp[1] * sinf((float)t->hw_k[1] * w * x + t->hw_ph[1]);
    if (nx || nz) {
        float s = 0;
        for (int i = 0; i < 4; i++)
            s += t->zc_amp[i] * (float)t->zc_k[i] * w * cosf((float)t->zc_k[i] * w * x + t->zc_ph[i]);
        float q = 1.f / sqrtf(1.f + s * s);
        if (nx)
            *nx = -s * q;
        if (nz)
            *nz = q;
    }
}
float trk_dir(float x)
{
    float nx, nz;
    trk_canyon(x, NULL, NULL, &nx, &nz);
    return atan2f(-nx, nz);
}
float trk_z(float x, float lat)
{
    float zc, nz;
    trk_canyon(x, &zc, NULL, NULL, &nz);
    return zc + lat / nz;
}
float trk_lat(float x, float z, float *hw)
{
    float zc, nz;
    trk_canyon(x, &zc, hw, NULL, &nz);
    return (z - zc) * nz;
}

static float smooth(float t)
{
    t = clampf(t, 0, 1);
    return t * t * (3.f - 2.f * t);
}

/* the tube's (or the mouth's) cross-section at x: floor half width, lean, top */
static void bell_at(float x, int c, float *w, float *lean, float *top)
{
    float hw;
    trk_canyon(x, NULL, &hw, NULL, NULL);
    if (g_tr.chunk_kind[c] == CK_TUBE) {
        *w = TUN_HW;
        *lean = 0;
        *top = TUN_H;
        return;
    }
    float s = smooth((x - (float)c * CH_LEN) / CH_LEN);
    *w = hw + (TUN_HW - hw) * s;
    *lean = LEAN * (1.f - s);
    *top = CEIL + 2.f + (TUN_H - CEIL - 2.f) * s;
}

static int chunk_of(float x) { return ((int)floorf(wrap_pos(x) / CH_LEN)) % NCH; }

void trk_env(float x, env_t *e)
{
    x = wrap_pos(x);
    int c = chunk_of(x);
    int k = g_tr.chunk_kind[c];
    e->kind = k;
    e->ymin = FLOOR_Y;
    if (k == CK_OPEN) {
        float hw;
        trk_canyon(x, NULL, &hw, NULL, NULL);
        e->lat0 = hw - KART_HALF;
        e->lean = LEAN;
        e->ymax = CEIL;
        return;
    }
    float w, lean, top;
    bell_at(x, c, &w, &lean, &top);
    e->lat0 = w - KART_HALF;
    e->lean = lean;
    e->ymax = top - 1.8f;
}

bool trk_in_tunnel(float x) { return g_tr.chunk_kind[chunk_of(x)] == CK_TUBE; }

bool trk_laser_on(const laser_t *l, int i, float t)
{
    float u = t / l->period + l->phase - (float)i / 3.f;
    u -= floorf(u);
    return u < 0.62f;
}
float trk_door_gap(const door_t *d, float t)
{
    float s = 0.5f + 0.5f * sinf(PI2 * t / d->period + d->phase);
    return 4.f + 9.5f * s;
}

/* ── Features ────────────────────────────────────────────────────────────── */
static uint32_t s_rng = 0xC0FFEEu;
static float rnd(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(s_rng >> 8) * (1.f / 16777216.f);
}

static void place_features(void)
{
    memset(&g_tr, 0, sizeof(g_tr));
    s_rng = 0xC0FFEEu;
    for (int i = 0; i < g_trk->nfeat; i++) {
        const feat_t *f = &g_trk->feats[i];
        float xc = ((float)f->c0 + 0.5f) * CH_LEN;
        switch (f->type) {
        case FT_TUNNEL:
            if (g_tr.ntun < MAX_TUN) {
                g_tr.tun[g_tr.ntun].x0 = (float)f->c0 * CH_LEN;
                g_tr.tun[g_tr.ntun].x1 = (float)(f->c0 + f->n) * CH_LEN;
                g_tr.ntun++;
            }
            for (int c = f->c0; c < f->c0 + f->n; c++)
                g_tr.chunk_kind[(c + NCH) % NCH] = CK_TUBE;
            g_tr.chunk_kind[(f->c0 - 1 + NCH) % NCH] = CK_MOUTH;
            break;
        case FT_RINGS:
            for (int k = 0; k < f->n && g_tr.nring < MAX_RING; k++) {
                ring_t *r = &g_tr.ring[g_tr.nring++];
                r->x = (float)f->c0 * CH_LEN + 6.f + 14.f * (float)k;
                r->lat = f->a + 3.f * sinf((float)k * 0.9f);
                r->y = f->b + 2.f * sinf((float)k * 0.7f + 1.f);
                r->r = 5.5f;
                r->z = trk_z(r->x, r->lat);
                r->chunk = chunk_of(r->x);
            }
            break;
        case FT_PODS:
            for (int k = 0; k < f->n && g_tr.npod < MAX_POD; k++) {
                pod_t *p = &g_tr.pod[g_tr.npod++];
                float hw;
                p->x = xc;
                trk_canyon(xc, NULL, &hw, NULL, NULL);
                p->lat = (-0.6f + 1.2f * (float)k / (float)(f->n - 1)) * (hw - 4.f);
                p->y = (k & 1) ? 15.f + 6.f * rnd() : 5.f + 3.f * rnd();
                p->z = trk_z(p->x, p->lat);
            }
            break;
        case FT_LASER:
            if (g_tr.nlaser < MAX_LASER) {
                laser_t *l = &g_tr.laser[g_tr.nlaser++];
                l->x = xc;
                l->z = trk_z(xc, 0);
                l->period = f->a;
                l->phase = rnd();
                trk_canyon(xc, NULL, &l->hw, NULL, NULL);
            }
            break;
        case FT_DOORS:
            if (g_tr.ndoor < MAX_DOOR) {
                door_t *d = &g_tr.door[g_tr.ndoor++];
                d->x = xc;
                d->z = trk_z(xc, 0);
                d->period = f->a;
                d->phase = rnd() * PI2;
            }
            break;
        case FT_ARCH:
            if (g_tr.narch < MAX_ARCH) {
                arch_t *a = &g_tr.arch[g_tr.narch++];
                a->x = xc;
                trk_canyon(xc, &a->z, &a->hw, &a->nx, &a->nz);
                a->chunk = f->c0;
            }
            break;
        case FT_VENT:
            if (g_tr.nvent < MAX_VENT) {
                vent_t *v = &g_tr.vent[g_tr.nvent++];
                v->x = xc;
                v->lat = f->a;
                v->z = trk_z(xc, f->a);
            }
            break;
        }
    }
}

float arch_yb(float u) { return 22.f + 12.f * (1.f - u * u); }

void trk_set(int track)
{
    if (track < 0 || track >= k_ntracks)
        track = 0;
    g_trk = &k_tracks[track];
    place_features();
}
void trk_bell(float x, float *w, float *lean, float *top) { bell_at(x, chunk_of(x), w, lean, top); }
