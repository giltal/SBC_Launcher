/* Dustline HD: the course, what stands beside it, the car, the pace notes.
 * Taken over unchanged from Dustline 1.3.1 (game/dustline/main.c in ESP32_P4_3D_Engine), so that times and driving are the same; only its drawing is left out. */
#include "dl.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

const char *const surf_name[] = { "TARMAC", "DIRT", "GRAVEL", "VERGE", "GRASS", "SNOW", "ICE", "SAND", "HARDPAN" };
/* arcade grip: the loose surfaces still turn at speed. GRASS is off the road (its name and colour
   come from the stage: deep snow, soft sand) */
const float surf_mu[]   = { 1.15f, 1.10f, 1.05f, 0.62f, 0.50f, 1.00f, 0.86f, 1.00f, 1.10f };
static const float surf_drag[] = { 0.f, 30.f, 50.f, 220.f, 420.f, 45.f, 10.f, 70.f, 15.f };   /* rolling resistance, N per m/s */

#define NC(a) ((int)(sizeof(a) / sizeof(a[0])))
#define NCTRL_MAX 24

/* ── The course: control points of a closed loop (metres; x, z), a surface for the stretch that starts at each ── */
static const ctrl_t k_ctrl[] = {
    { 0, 0, SURF_TARMAC },        /* start / finish, heading +x */
    { 120, 0, SURF_TARMAC },
    { 250, 4, SURF_TARMAC },
    { 350, 40, SURF_TARMAC },     /* fast right */
    { 410, 120, SURF_TARMAC },
    { 420, 210, SURF_DIRT },
    { 395, 280, SURF_DIRT },
    { 345, 300, SURF_DIRT },      /* hairpin */
    { 318, 262, SURF_DIRT },
    { 330, 210, SURF_DIRT },
    { 300, 160, SURF_DIRT },      /* esses */
    { 240, 175, SURF_DIRT },
    { 190, 140, SURF_DIRT },
    { 130, 165, SURF_DIRT },
    { 80, 230, SURF_GRAVEL },
    { 10, 270, SURF_GRAVEL },     /* long left */
    { -80, 262, SURF_GRAVEL },
    { -150, 215, SURF_GRAVEL },
    { -185, 140, SURF_GRAVEL },
    { -160, 80, SURF_GRAVEL },
    { -205, 30, SURF_TARMAC },    /* chicane */
    { -175, -30, SURF_TARMAC },
    { -110, -45, SURF_TARMAC },
    { -50, -18, SURF_TARMAC },
};

/* Frost Pass: snow, sweepers and an S, an icy stretch along a frozen lake */
static const ctrl_t k_ctrl_snow[] = {
    { 0, 0, SURF_SNOW }, { 110, 0, SURF_SNOW }, { 210, -25, SURF_SNOW }, { 290, -10, SURF_SNOW },
    { 330, 40, SURF_SNOW }, { 310, 100, SURF_ICE }, { 250, 120, SURF_ICE }, { 200, 170, SURF_ICE },
    { 220, 240, SURF_SNOW }, { 290, 270, SURF_SNOW }, { 350, 320, SURF_SNOW }, { 320, 390, SURF_SNOW },
    { 240, 400, SURF_SNOW }, { 170, 360, SURF_SNOW }, { 100, 380, SURF_SNOW }, { 30, 420, SURF_SNOW },
    { -60, 400, SURF_SNOW }, { -110, 330, SURF_SNOW }, { -90, 260, SURF_SNOW }, { -140, 200, SURF_SNOW },
    { -200, 160, SURF_SNOW }, { -190, 90, SURF_SNOW }, { -130, 60, SURF_SNOW }, { -70, 20, SURF_SNOW },
};
/* Sun Mesa: a tarmac straight, a fast dry lake bed, then a twisty sandy section and a hairpin */
static const ctrl_t k_ctrl_desert[] = {
    { 0, 0, SURF_TARMAC }, { 150, 0, SURF_TARMAC }, { 300, 10, SURF_HARD }, { 420, 60, SURF_HARD },
    { 470, 150, SURF_HARD }, { 430, 230, SURF_SAND }, { 350, 240, SURF_SAND }, { 300, 200, SURF_SAND },
    { 240, 230, SURF_SAND }, { 220, 300, SURF_SAND }, { 150, 340, SURF_SAND }, { 60, 320, SURF_SAND },
    { 20, 260, SURF_SAND }, { -50, 250, SURF_SAND }, { -130, 290, SURF_SAND }, { -210, 260, SURF_SAND },
    { -240, 180, SURF_SAND }, { -200, 110, SURF_TARMAC }, { -230, 50, SURF_TARMAC }, { -180, -10, SURF_TARMAC },
    { -90, -20, SURF_TARMAC },
};
/* ── Stages ──────────────────────────────────────────────────────────────────
 * The course, its look and its plants. Colours in pairs are (at the horizon, higher up) for the
 * hills and (at the horizon, near the camera) for the ground. */
const stage_t k_stage[] = {
    { "PINE VALLEY", "", "GRASS", k_ctrl, NC(k_ctrl), 280.f, 80.f, 45.f, 26.f, { 0x3C6C9C, 0x4474A4 }, 0x8C7E5A,
      { 0x4C86D0, 0xCFE2EE }, { 0x8EA068, 0x4E7A2C }, { 0x8AA0B8, 0x6E86A2 }, { 0x3E5E3A, 0x2C4A2A },
      { 0x7E8A4C, 0x40622A }, { 0x9A88A8, 0x7C6C90 }, { 0x4C5A3A, 0x3A4A30 },
      0x7C8450, 0x7A8A50, HILLS_ROLLING, FLORA_FOREST, 1.f, 0.12f },
    { "FROST PASS", "_snow", "DEEP SNOW", k_ctrl_snow, NC(k_ctrl_snow), 130.f, 150.f, 40.f, 26.f,
      { 0xB4D0E6, 0xC0DAEE }, 0xDCE4EC,
      { 0x5A8CD0, 0xDCE8F2 }, { 0xE0E8F0, 0xF2F5F9 }, { 0x8C9CB4, 0xF2F6FA }, { 0x34503E, 0x2A4434 },
      { 0xE6C8B4, 0xCCBCC4 }, { 0xB898B0, 0xF0D8D0 }, { 0x3A4A44, 0x2E3E38 },
      0xEEF2F6, 0xF0F4FA, HILLS_MOUNTAINS, FLORA_SNOW, 0.9f, 0.15f },
    { "SUN MESA", "_desert", "SOFT SAND", k_ctrl_desert, NC(k_ctrl_desert), 90.f, 62.f, 32.f, 20.f,
      { 0x3A7898, 0x4282A0 }, 0xB89C68,
      { 0x3E7CD0, 0xE6DCC8 }, { 0xD8BC88, 0xCFAE76 }, { 0xC08060, 0xB06E52 }, { 0xDCB880, 0xD2AC74 },
      { 0xD8A070, 0xB88A58 }, { 0xB86850, 0xA05A48 }, { 0xD89C68, 0xC88C5C },
      0xD8BC88, 0xD8B880, HILLS_MESAS, FLORA_DESERT, 0.45f, 0.35f },
};
int g_stage;
const stage_t *g_st = &k_stage[0];

samp_t g_tr[MAX_SAMP];
int    g_ns;                       /* samples on the loop */
float  g_track_len;
float  g_bx0, g_bz0, g_bx1, g_bz1; /* bounds */

static void catmull(const ctrl_t *p0, const ctrl_t *p1, const ctrl_t *p2, const ctrl_t *p3, float t, float *x, float *z)
{
    float t2 = t * t, t3 = t2 * t;
    *x = 0.5f * (2 * p1->x + (-p0->x + p2->x) * t + (2 * p0->x - 5 * p1->x + 4 * p2->x - p3->x) * t2 +
                 (-p0->x + 3 * p1->x - 3 * p2->x + p3->x) * t3);
    *z = 0.5f * (2 * p1->z + (-p0->z + p2->z) * t + (2 * p0->z - 5 * p1->z + 4 * p2->z - p3->z) * t2 +
                 (-p0->z + 3 * p1->z - 3 * p2->z + p3->z) * t3);
}

void build_track(void)
{
    /* a dense polyline first, then resampled by arc length */
    enum { SUB = 64 };
    static float px[NCTRL_MAX * SUB + 1], pz[NCTRL_MAX * SUB + 1];
    static uint8_t ps[NCTRL_MAX * SUB + 1];
    const ctrl_t *kc = g_st->ctrl;
    const int nc = g_st->nctrl < NCTRL_MAX ? g_st->nctrl : NCTRL_MAX;
    int n = 0;
    for (int i = 0; i < nc; i++) {
        const ctrl_t *p0 = &kc[(i + nc - 1) % nc], *p1 = &kc[i], *p2 = &kc[(i + 1) % nc], *p3 = &kc[(i + 2) % nc];
        for (int s = 0; s < SUB; s++) {
            catmull(p0, p1, p2, p3, (float)s / SUB, &px[n], &pz[n]);
            ps[n] = p1->surf;
            n++;
        }
    }
    px[n] = px[0];
    pz[n] = pz[0];
    ps[n] = ps[0];
    float total = 0;
    for (int i = 0; i < n; i++)
        total += hypotf(px[i + 1] - px[i], pz[i + 1] - pz[i]);
    g_ns = (int)(total / STEP);
    if (g_ns > MAX_SAMP)
        g_ns = MAX_SAMP;
    float step = total / (float)g_ns;
    g_track_len = total;
    int seg = 0;
    float seg_start = 0, seg_len = hypotf(px[1] - px[0], pz[1] - pz[0]);
    for (int k = 0; k < g_ns; k++) {
        float d = (float)k * step;
        while (d > seg_start + seg_len && seg < n - 1) {
            seg_start += seg_len;
            seg++;
            seg_len = hypotf(px[seg + 1] - px[seg], pz[seg + 1] - pz[seg]);
        }
        float t = seg_len > 0 ? (d - seg_start) / seg_len : 0;
        samp_t *s = &g_tr[k];
        s->x = px[seg] + (px[seg + 1] - px[seg]) * t;
        s->z = pz[seg] + (pz[seg + 1] - pz[seg]) * t;
        s->surf = ps[seg];
        s->hw = s->surf == SURF_TARMAC ? 4.8f : 4.3f;
    }
    g_bx0 = g_bz0 = 1e9f;
    g_bx1 = g_bz1 = -1e9f;
    for (int k = 0; k < g_ns; k++) {
        samp_t *s = &g_tr[k], *a = &g_tr[(k + g_ns - 1) % g_ns], *b = &g_tr[(k + 1) % g_ns];
        float tx = b->x - a->x, tz = b->z - a->z, l = hypotf(tx, tz) + 1e-6f;
        s->tx = tx / l;
        s->tz = tz / l;
        g_bx0 = fminf(g_bx0, s->x);
        g_bx1 = fmaxf(g_bx1, s->x);
        g_bz0 = fminf(g_bz0, s->z);
        g_bz1 = fmaxf(g_bz1, s->z);
    }
    for (int k = 0; k < g_ns; k++) {
        samp_t *a = &g_tr[(k + g_ns - 2) % g_ns], *b = &g_tr[(k + 2) % g_ns];
        float ha = atan2f(a->tz, a->tx), hb = atan2f(b->tz, b->tx);
        float dh = fmodf(hb - ha + 3.f * (float)M_PI, 2.f * (float)M_PI) - (float)M_PI;
        g_tr[k].curv = dh / (4.f * STEP);
    }
    /* soften the surface changes: a sample of another surface stays where it is */
    papp_log("dustline_hd: course %.0f m, %d samples\n", (double)total, g_ns);
}

/* the right-hand normal of a sample's tangent (z is right of x) */
void samp_right(const samp_t *s, float *rx, float *rz)
{
    *rx = -s->tz;
    *rz = s->tx;
}

/* nearest sample to (x, z), searched around hint (or everywhere if hint < 0) */
int nearest_sample(float x, float z, int hint, int span)
{
    int best = 0;
    float bd = 1e18f;
    if (hint < 0) {
        for (int k = 0; k < g_ns; k++) {
            float d = (g_tr[k].x - x) * (g_tr[k].x - x) + (g_tr[k].z - z) * (g_tr[k].z - z);
            if (d < bd) {
                bd = d;
                best = k;
            }
        }
        return best;
    }
    for (int o = -span; o <= span; o++) {
        int k = (hint + o + g_ns) % g_ns;
        float d = (g_tr[k].x - x) * (g_tr[k].x - x) + (g_tr[k].z - z) * (g_tr[k].z - z);
        if (d < bd) {
            bd = d;
            best = k;
        }
    }
    return best;
}

/* the lateral offset of (x, z) from sample k's centre line (+ = right) */
float lateral(int k, float x, float z)
{
    float rx, rz;
    samp_right(&g_tr[k], &rx, &rz);
    return (x - g_tr[k].x) * rx + (z - g_tr[k].z) * rz;
}
prop_t g_prop[MAX_PROPS];
int    g_nprops;

/* collision grid over the props */
#define GCELL 24.f
static int     g_gw, g_gh;
static float   g_gx0, g_gz0;
static int16_t *g_gstart;                 /* g_gw * g_gh + 1 */
static int16_t *g_gidx;

static uint32_t s_rng = 0xC0FFEEu;
static float rnd(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(s_rng >> 8) * (1.f / 16777216.f);
}

/* how far (x, z) is from the road of any sample, minus its half width (coarse) */
float road_gap(float x, float z)
{
    float best = 1e9f;
    for (int k = 0; k < g_ns; k += 2) {
        float d = hypotf(g_tr[k].x - x, g_tr[k].z - z) - g_tr[k].hw;
        if (d < best)
            best = d;
    }
    return best;
}

static void add_prop(float x, float z, int kind, float s, float r)
{
    if (g_nprops >= MAX_PROPS)
        return;
    int k = nearest_sample(x, z, -1, 0);
    g_prop[g_nprops++] = (prop_t){ x, z, r, s, rnd() * 6.2832f, (uint8_t)kind, (uint8_t)(k / CHUNK) };
}

/* the lake inside the loop: an ellipse with a wavy shore (radius scale by angle) */
#define LAKE_X  (g_st->lake_x)
#define LAKE_Z  (g_st->lake_z)
#define LAKE_RX (g_st->lake_rx)
#define LAKE_RZ (g_st->lake_rz)
static float lake_shore(float a)
{
    return 1.f + 0.10f * sinf(a * 3.f + 0.7f) + 0.06f * sinf(a * 7.f + 2.1f);
}
/* < 1 inside the lake (its shore scaled by margin) */
float lake_dist(float x, float z, float margin)
{
    float u = (x - LAKE_X) / LAKE_RX, v = (z - LAKE_Z) / LAKE_RZ;
    return sqrtf(u * u + v * v) / (lake_shore(atan2f(v, u)) * margin);
}
#define LAKE_SEG 40
static void lake_point(int i, float scale, float *x, float *z)
{
    float a = 6.2832f * (float)i / (float)LAKE_SEG, r = lake_shore(a) * scale;
    *x = LAKE_X + cosf(a) * LAKE_RX * r;
    *z = LAKE_Z + sinf(a) * LAKE_RZ * r;
}
/* the least gap between the shore and the road (logged: keep it well clear) */
static float lake_gap(void)
{
    float g = 1e9f, x, z;
    for (int i = 0; i < LAKE_SEG; i++) {
        lake_point(i, 1.08f, &x, &z);
        g = fminf(g, road_gap(x, z));
    }
    return g;
}

static int g_fan_groups;
bool place_props(void)
{
    g_nprops = 0;
    s_rng = 0xC0FFEEu;
    /* start gantry pillars */
    {
        float rx, rz;
        samp_right(&g_tr[0], &rx, &rz);
        float d = g_tr[0].hw + 1.2f;
        add_prop(g_tr[0].x + rx * d, g_tr[0].z + rz * d, OBJ_PILLAR, 1.f, 0.6f);
        add_prop(g_tr[0].x - rx * d, g_tr[0].z - rz * d, OBJ_PILLAR, 1.f, 0.6f);
    }
    for (int k = 0; k < g_ns; k++) {
        const samp_t *t = &g_tr[k];
        float rx, rz;
        samp_right(t, &rx, &rz);
        /* marker posts every 24 m on both sides; hay bales on the outside of sharp corners */
        if (k % 12 == 6)
            for (int side = -1; side <= 1; side += 2) {
                float d = (t->hw + VERGE_W + 0.6f) * (float)side;
                float x = t->x + rx * d, z = t->z + rz * d;
                if (road_gap(x, z) > VERGE_W + 0.3f)
                    add_prop(x, z, OBJ_POST, 1.f, 0.15f);
            }
        if (fabsf(t->curv) > 1.f / 45.f && k % 3 == 0) {
            float side = t->curv > 0 ? -1.f : 1.f;   /* outside of the turn */
            float d = (t->hw + VERGE_W + 1.8f) * side;
            float x = t->x + rx * d, z = t->z + rz * d;
            if (road_gap(x, z) > VERGE_W + 1.f)
                add_prop(x, z, OBJ_HAY, 1.f, 0.9f);
        }
        /* trees in clumps, more of them further from the road */
        if (k % 3 == 0)
            for (int side = -1; side <= 1; side += 2) {
                float dens = (t->surf == SURF_TARMAC ? 0.45f : 0.75f) * g_st->trees;
                if (rnd() > dens)
                    continue;
                float off = t->hw + VERGE_W + 3.f + rnd() * rnd() * 34.f;
                float x = t->x + rx * off * (float)side + (rnd() - 0.5f) * 4.f;
                float z = t->z + rz * off * (float)side + (rnd() - 0.5f) * 4.f;
                if (road_gap(x, z) < VERGE_W + 2.5f || lake_dist(x, z, 1.5f) < 1.f)
                    continue;
                float u = rnd();
                if (u < g_st->rocks)
                    add_prop(x, z, OBJ_ROCK, 0.8f + rnd() * 1.4f, 1.4f);
                else
                    add_prop(x, z, u < 0.32f ? OBJ_BIRCH : OBJ_PINE, 0.8f + rnd() * 0.6f, 0.7f);
            }
    }
    /* spectators: a group behind the outside of each tight corner, and at the start */
    int last = -1000;
    for (int k = 2; k < g_ns - 2; k++) {
        const samp_t *t = &g_tr[k];
        float ac = fabsf(t->curv);
        if (ac < 1.f / 32.f || ac < fabsf(g_tr[k - 2].curv) || ac < fabsf(g_tr[k + 2].curv) || k - last < 50)
            continue;
        last = k;
        float rx, rz;
        samp_right(t, &rx, &rz);
        float side = t->curv > 0 ? -1.f : 1.f;
        int n = 0;
        for (int i = 0; i < 9 && n < 6; i++) {
            float along = (rnd() - 0.5f) * 16.f, off = t->hw + VERGE_W + 4.5f + rnd() * 3.f;
            float x = t->x + rx * off * side + t->tx * along, z = t->z + rz * off * side + t->tz * along;
            if (road_gap(x, z) < VERGE_W + 3.5f)
                continue;
            add_prop(x, z, OBJ_FAN, 0.9f + rnd() * 0.2f, 0.4f);
            n++;
        }
        g_fan_groups++;
    }
    for (int side = -1; side <= 1; side += 2)
        for (int i = 0; i < 5; i++) {
            float rx, rz;
            samp_right(&g_tr[0], &rx, &rz);
            float off = (g_tr[0].hw + VERGE_W + 5.f + rnd() * 3.f) * (float)side, along = -14.f + (float)i * 6.f + rnd() * 2.f;
            add_prop(g_tr[0].x + rx * off + g_tr[0].tx * along, g_tr[0].z + rz * off + g_tr[0].tz * along, OBJ_FAN,
                     0.9f + rnd() * 0.2f, 0.4f);
        }
    /* bushes along the verges: near detail only, you drive through them. Their own random numbers,
       so the rest of the scenery stays where it was */
    uint32_t br = 0xB5u;
#define BRND() ((br = br * 1664525u + 1013904223u), (float)(br >> 8) * (1.f / 16777216.f))
    for (int k = 1; k < g_ns; k += 2)
        for (int side = -1; side <= 1; side += 2) {
            if (BRND() > 0.4f)
                continue;
            const samp_t *t = &g_tr[k];
            float rx, rz;
            samp_right(t, &rx, &rz);
            float off = t->hw + VERGE_W + 1.2f + BRND() * BRND() * 9.f;
            float x = t->x + rx * off * (float)side + t->tx * (BRND() - 0.5f) * 3.f;
            float z = t->z + rz * off * (float)side + t->tz * (BRND() - 0.5f) * 3.f;
            float sc = 0.7f + BRND() * 0.6f;
            if (road_gap(x, z) < VERGE_W + 0.8f || lake_dist(x, z, 1.5f) < 1.f)
                continue;
            if (g_nprops < MAX_PROPS) {
                int kk = nearest_sample(x, z, -1, 0);
                g_prop[g_nprops++] = (prop_t){ x, z, 0, sc, BRND() * 6.2832f, OBJ_BUSH, (uint8_t)(kk / CHUNK) };
            }
        }
#undef BRND
    /* the grid */
    g_gx0 = g_bx0 - 60.f;
    g_gz0 = g_bz0 - 60.f;
    g_gw = (int)((g_bx1 - g_bx0 + 120.f) / GCELL) + 1;
    g_gh = (int)((g_bz1 - g_bz0 + 120.f) / GCELL) + 1;
    g_gstart = papp_alloc(sizeof(int16_t) * (size_t)(g_gw * g_gh + 1), PAPP_MEM_LARGE, 4);
    g_gidx = papp_alloc(sizeof(int16_t) * (size_t)(g_nprops + 1), PAPP_MEM_LARGE, 4);
    if (!g_gstart || !g_gidx)
        return false;
    memset(g_gstart, 0, sizeof(int16_t) * (size_t)(g_gw * g_gh + 1));
    int *cnt = calloc((size_t)(g_gw * g_gh), sizeof(int));
    if (!cnt)
        return false;
    for (int i = 0; i < g_nprops; i++) {
        int cx = (int)((g_prop[i].x - g_gx0) / GCELL), cz = (int)((g_prop[i].z - g_gz0) / GCELL);
        if (cx >= 0 && cz >= 0 && cx < g_gw && cz < g_gh)
            cnt[cz * g_gw + cx]++;
    }
    int acc = 0;
    for (int c = 0; c < g_gw * g_gh; c++) {
        g_gstart[c] = (int16_t)acc;
        acc += cnt[c];
        cnt[c] = 0;
    }
    g_gstart[g_gw * g_gh] = (int16_t)acc;
    for (int i = 0; i < g_nprops; i++) {
        int cx = (int)((g_prop[i].x - g_gx0) / GCELL), cz = (int)((g_prop[i].z - g_gz0) / GCELL);
        if (cx >= 0 && cz >= 0 && cx < g_gw && cz < g_gh) {
            int c = cz * g_gw + cx;
            g_gidx[g_gstart[c] + cnt[c]++] = (int16_t)i;
        }
    }
    free(cnt);
    papp_log("dustline_hd: %d props, %d spectator groups, lake %.0f m from the road, grid %dx%d\n", g_nprops, g_fan_groups,
             (double)lake_gap(), g_gw, g_gh);
    return true;
}
void free_props(void)
{
    papp_free(g_gstart);
    papp_free(g_gidx);
    g_gstart = NULL;
    g_gidx = NULL;
}

car_t g_car;

uint8_t car_surface(const car_t *c)
{
    const samp_t *s = &g_tr[c->idx];
    float d = fabsf(lateral(c->idx, c->x, c->z));
    if (d <= s->hw)
        return s->surf;
    if (d <= s->hw + VERGE_W)
        return SURF_VERGE;
    return SURF_GRASS;
}

static float long_room(float fx, float cap, float side, bool locked)
{
    if (locked)
        return clampf(fx, -cap, cap);
    float room = sqrtf(fmaxf(0, cap * cap - side * side));
    if (fx > 0)
        return fminf(fx, fmaxf(room, 0.3f * cap));
    return fmaxf(fx, -fmaxf(room, 0.5f * cap));
}

const float gear_kmh[] = { 0, 52, 88, 122, 156, 192 };   /* top speed of each gear */

void car_step(car_t *c, const drive_t *in, float dt)
{
    float ch = cosf(c->h), sh = sinf(c->h);
    float vf = c->vx * ch + c->vz * sh;        /* forward */
    float vl = -c->vx * sh + c->vz * ch;       /* right */
    float mu = surf_mu[c->surf];
    float speed = hypotf(vf, vl);

    /* steering: less lock at speed, wheels turn at a finite rate */
    float lock = CAR_STEER / (1.f + speed * STEER_SPEED);
    float want = in->steer * lock;
    float rate = STEER_RATE * lock * dt;
    c->steer += clampf(want - c->steer, -rate, rate);
    float d = c->steer;

    /* loads: weight shifts with acceleration */
    float nf = CAR_M * GRAV * CAR_B / (CAR_A + CAR_B) - c->ax_s * CAR_M * 0.5f / (CAR_A + CAR_B) * 0.55f;
    float nr = CAR_M * GRAV - nf;
    nf = fmaxf(nf, 1500.f);
    nr = fmaxf(nr, 1500.f);

    /* longitudinal: four-wheel drive, 40/60 front/rear */
    float drive = 0;
    if (in->gas > 0) {
        float v = fmaxf(fabsf(vf), 3.f);
        drive = in->gas * fminf(CAR_FMAX, CAR_POWER / v);
    }
    float brake = 0;
    if (in->brake > 0 && fabsf(vf) > 0.5f)
        brake = in->brake * CAR_BRAKE;           /* at a stop it holds the car (below) */
    if (in->rev > 0) {
        if (vf > 1.f)
            brake = fmaxf(brake, in->rev * CAR_BRAKE);
        else
            drive -= in->rev * 5200.f;           /* reverse */
    }
    if (vf < -7.f && drive < 0)
        drive = 0;                               /* reverse is slow */
    float fx_f = drive * 0.4f, fx_r = drive * 0.6f;
    float bsign = vf > 0 ? 1.f : -1.f;
    fx_f -= brake * 0.6f * bsign;
    fx_r -= brake * 0.4f * bsign;
    if (in->hand)
        fx_r -= 4500.f * bsign * fminf(1.f, fabsf(vf));

    /* lateral: slip angles in each axle's frame */
    float vfa = vf, vla = vl + CAR_A * c->r;        /* front axle */
    float wl = vla * cosf(d) - vfa * sinf(d);       /* across the front wheels */
    float wf = vfa * cosf(d) + vla * sinf(d);       /* along them */
    float af = atan2f(wl, fmaxf(fabsf(wf), 1.5f));
    float ar = atan2f(vl - CAR_B * c->r, fmaxf(fabsf(vf), 1.5f));

    /* friction circle per axle (the handbrake locks the rear: little side grip) */
    /* the rear grips a little more than the front: at the limit the car runs wide rather than
       spins (the handbrake or a lift is what swings the tail) */
    /* the rear grips more than the front (it runs wide at the limit), a little less so on the
     * loose stuff, where the tail comes round; lower than 1.1 and it spins */
    float cap_f = mu * nf, cap_r = mu * nr * (c->surf == SURF_TARMAC ? 1.15f : 1.10f) * (in->hand ? 0.45f : 1.f);
    /* traction control and ABS: the side force keeps what it needs, drive and brakes get the rest
       (at least 30% / 50% of the grip) */
    fx_f = long_room(fx_f, cap_f, c->pf, false);
    fx_r = long_room(fx_r, cap_r, c->pr, in->hand);
    float lim_f = sqrtf(fmaxf(0, cap_f * cap_f - fx_f * fx_f));
    float lim_r = sqrtf(fmaxf(0, cap_r * cap_r - fx_r * fx_r));
    /* linear up to what the friction circle leaves, flat past it */
    float fy_f = clampf(-CAR_CF * af, -lim_f, lim_f), fy_r = clampf(-CAR_CR * ar, -lim_r, lim_r);

    /* forces on the body */
    float fx = fx_f * cosf(d) - fy_f * sinf(d) + fx_r;
    float fy = fx_f * sinf(d) + fy_f * cosf(d) + fy_r;
    float drag = CAR_DRAG * speed + surf_drag[c->surf];
    fx -= drag * vf;
    fy -= drag * vl;
    c->pf = fy_f;
    c->pr = fy_r;
    c->fsat = lim_f > 1.f ? fmaxf(0, fabsf(CAR_CF * af) / lim_f - 1.f) : 1.f;
    float tq = CAR_A * (fx_f * sinf(d) + fy_f * cosf(d)) - CAR_B * fy_r;
    /* stability aid: pulls the yaw rate towards what the front wheels ask, within the grip.
     * Without it a slide on the loose stuff at speed went on for 2-3 s after the wheel was
     * straight (no grip left at the rear to stop it). Off with the handbrake, for its slides. */
    if (!in->hand) {
        float rk = vf * tanf(d) / (CAR_A + CAR_B), rg = 1.1f * mu * GRAV / fmaxf(speed, 1.f);
        tq += clampf(-5.f * CAR_I * (c->r - clampf(rk, -rg, rg)), -4000.f, 4000.f);
    }

    float ax = fx / CAR_M, ay = fy / CAR_M;
    vf += (ax + vl * c->r) * dt;
    vl += (ay - vf * c->r) * dt;
    c->r += tq / CAR_I * dt;
    /* at a crawl the tyres just stop it sliding */
    if (speed < 2.f) {
        float k = expf(-dt * 6.f);
        vl *= k;
        if (fabsf(vf) < 1.f && in->gas <= 0 && in->rev <= 0) {
            vf *= k;
            c->r *= k;
        }
    }
    c->h += c->r * dt;
    if (c->h > (float)M_PI) c->h -= 2.f * (float)M_PI;
    if (c->h < -(float)M_PI) c->h += 2.f * (float)M_PI;
    ch = cosf(c->h);
    sh = sinf(c->h);
    c->vx = vf * ch - vl * sh;
    c->vz = vf * sh + vl * ch;
    c->x += c->vx * dt;
    c->z += c->vz * dt;
    c->vf = vf;
    c->vl = vl;
    c->ax_s += (ax - c->ax_s) * fminf(1.f, dt * 5.f);
    c->ay_s += (ay - c->ay_s) * fminf(1.f, dt * 5.f);
    c->slip = fabsf(ar) * 3.f + (fabsf(fy_r) >= lim_r * 0.99f && speed > 4.f ? 0.5f : 0.f);
    c->spin += vf * dt / 0.33f * DEG;
    if (c->spin > 3600.f || c->spin < -3600.f)
        c->spin = fmodf(c->spin, 360.f);
}

/* the props: push the car out, bounce, lose speed. Returns the impact speed. */
float car_collide(car_t *c)
{
    if (!g_gstart)
        return 0;
    int cx = (int)((c->x - g_gx0) / GCELL), cz = (int)((c->z - g_gz0) / GCELL);
    float hit = 0;
    for (int j = cz - 1; j <= cz + 1; j++)
        for (int i = cx - 1; i <= cx + 1; i++) {
            if (i < 0 || j < 0 || i >= g_gw || j >= g_gh)
                continue;
            int cell = j * g_gw + i;
            for (int q = g_gstart[cell]; q < g_gstart[cell + 1]; q++) {
                const prop_t *p = &g_prop[g_gidx[q]];
                if (p->kind == OBJ_POST || p->kind == OBJ_BUSH)
                    continue;            /* knocked flat / driven through, no matter */
                float dx = c->x - p->x, dz = c->z - p->z, rr = p->r * p->s + CAR_R;
                if (p->kind == OBJ_PILLAR || p->kind == OBJ_HAY)
                    rr = p->r + CAR_R;
                float d2 = dx * dx + dz * dz;
                if (d2 >= rr * rr || d2 < 1e-6f)
                    continue;
                float dd = sqrtf(d2), nx = dx / dd, nz = dz / dd;
                c->x = p->x + nx * rr;
                c->z = p->z + nz * rr;
                float vn = c->vx * nx + c->vz * nz;
                if (vn < 0) {
                    hit = fmaxf(hit, -vn);
                    float soft = p->kind == OBJ_HAY ? 0.2f : 0.35f;
                    c->vx -= (1.f + soft) * vn * nx;
                    c->vz -= (1.f + soft) * vn * nz;
                    c->vx *= 0.8f;
                    c->vz *= 0.8f;
                    c->r = c->r * 0.5f + (frand() - 0.5f) * 0.02f * (-vn);
                }
            }
        }
    return hit;
}

void car_place(car_t *c, int k, float back)
{
    const samp_t *s = &g_tr[k];
    memset(c, 0, sizeof(*c));
    c->x = s->x - s->tx * back;
    c->z = s->z - s->tz * back;
    c->h = atan2f(s->tz, s->tx);
    c->idx = k;
    c->gear = 1;
    c->surf = s->surf;
}

/* ── Pace notes ─────────────────────────────────────────────────────────────
 * The corners, found once from the course's curvature, graded like a co-driver's
 * notes: 1 (tightest) .. 6 (fast) by the smallest radius, HAIRPIN for a tight
 * turn of more than 140 degrees, LONG for one that goes on. A sign at the top
 * shows the next corner from a few seconds before it until the car is into it,
 * with the one straight after it ("into") when it follows within 40 m. */
note_t g_note[MAX_NOTES];
int    g_nnotes;

void make_notes(void)
{
    static float cs[2048];
    if (g_ns > 2048)
        return;
    for (int k = 0; k < g_ns; k++) {           /* curvature smoothed over +-8 m */
        float a = 0;
        for (int d = -4; d <= 4; d++)
            a += g_tr[(k + d + g_ns) % g_ns].curv;
        cs[k] = a / 9.f;
    }
    const float on = 1.f / 200.f;              /* a radius under 200 m is a corner */
    int k0 = 0;                                /* start the scan on a straight bit */
    while (k0 < g_ns && fabsf(cs[k0]) >= on)
        k0++;
    g_nnotes = 0;
    int i = 0;
    while (i < g_ns && g_nnotes < MAX_NOTES) {
        int k = (k0 + i) % g_ns;
        if (fabsf(cs[k]) < on) {
            i++;
            continue;
        }
        int dir = cs[k] > 0 ? 1 : -1, n = 0, gap = 0, last = 0;
        float ang = 0, cmax = 0;
        /* the corner goes on while it turns the same way; short straighter bits (< 16 m) don't end it */
        while (i + n < g_ns) {
            float c = cs[(k + n) % g_ns] * (float)dir;
            if (c >= on) {
                gap = 0;
                last = n;
                ang += c * STEP;
                cmax = fmaxf(cmax, c);
            } else if (++gap > 8)
                break;
            n++;
        }
        n = last + 1;                          /* up to its last turning sample */
        i += n;
        float deg = ang * DEG, rmin = 1.f / cmax;
        if (deg < 18.f)
            continue;                          /* a kink: no note */
        note_t *t = &g_note[g_nnotes++];
        t->start = k;
        t->len = n;
        t->dir = (int8_t)dir;
        t->grade = rmin < 25.f ? 1 : rmin < 40.f ? 2 : rmin < 60.f ? 3 : rmin < 90.f ? 4 : rmin < 130.f ? 5 : 6;
        if (deg > 140.f && rmin < 35.f && (float)n * STEP / (deg * RAD) < 30.f)
            t->grade = 0;                      /* a hairpin: tight all the way round, not a long sweeper */
        t->lng = n * STEP > 70.f && deg > 60.f;
    }
    char line[200];
    int o = 0;
    for (int j = 0; j < g_nnotes && o < (int)sizeof(line) - 12; j++)
        o += snprintf(line + o, sizeof(line) - (size_t)o, " %c%d%s", g_note[j].dir > 0 ? 'R' : 'L', g_note[j].grade,
                      g_note[j].lng ? "+" : "");
    papp_log("dustline_hd: %d pace notes:%s\n", g_nnotes, line);
}

/* the note to show now (-1 none) and the one it runs into (-1 none) */
int note_now(int *into)
{
    const car_t *c = &g_car;
    float speed = hypotf(c->vx, c->vz);
    float look = clampf(speed * 4.5f, 100.f, 260.f) / STEP;   /* samples: about 4.5 s ahead */
    int best = -1, bd = 1 << 30;
    for (int j = 0; j < g_nnotes; j++) {
        int d = (g_note[j].start - c->idx + g_ns) % g_ns;
        if (d > g_ns / 2)
            d -= g_ns;                         /* behind: negative */
        if (d > look || d < -(int)(g_note[j].len * 0.4f) - 2)
            continue;
        if (d < bd) {
            bd = d;
            best = j;
        }
    }
    *into = -1;
    if (best >= 0) {
        const note_t *a = &g_note[best], *b = &g_note[(best + 1) % g_nnotes];
        int gap = (b->start - (a->start + a->len) + 2 * g_ns) % g_ns;
        if (g_nnotes > 1 && gap * STEP < 40.f)
            *into = (best + 1) % g_nnotes;
    }
    return best;
}
