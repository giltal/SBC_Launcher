/* Gorgewing HD: the game itself, as it is in the original: the jet, its weapons, what is in the canyon, the computer's pilot.
 * It draws nothing; what is to be seen of a hit or a shot it tells render.c (look_*). */
#include "gw.h"

#include <stdio.h>
#include <stdlib.h>

static float frand(void) { return (float)rand() / (float)RAND_MAX; }
static float frand2(void) { return frand() * 2.f - 1.f; }

jet_t g_jet;

int   g_state;
float g_state_t, g_t;
int   g_score, g_hi, g_best_dist, g_sector;
float g_dist; static float g_dist_pts;
bool  g_new_hi, g_over_fuel; static bool g_flameout;
bool  g_auto, g_god;
float g_msg_t, g_hurt_t, g_shake; static float g_alarm_t;
char  g_msg[40];
uint32_t g_msg_col;

static void note(const char *msg, uint32_t col)
{
    snprintf(g_msg, sizeof(g_msg), "%s", msg);
    g_msg_t = 1.8f;
    g_msg_col = col;
}
static float diff(void) { return clampf(g_dist / 15000.f, 0.f, 1.f); }
static bool demo(void) { return g_state == ST_TITLE || g_auto; }

/* ── Things in the canyon ────────────────────────────────────────────────── */
const float k_erad[NE_TYPES]  = { 2.6f, 3.0f, 2.0f, 4.0f, 3.8f, 2.4f, 4.6f, 3.4f, 1.2f };
static const int   k_ehp[NE_TYPES]   = { 3, 4, 1, 8, 3, 1, 3, 1, 1 };
static const int   k_escore[NE_TYPES] = { 100, 200, 150, 400, 500, 50, 75, 0, 50 };

ent_t    g_ent[MAX_ENT];
static uint16_t g_serial;
float    g_spawn_x, g_fuel_x;

shot_t    g_shot[MAX_SHOT];
bullet_t  g_bul[MAX_BUL];
missile_t g_msl[MAX_MSL];
int       g_lock = -1;            /* the missile target, an index in g_ent */
static float     g_lock_t;

popup_t g_pop[MAX_POP];

static void boom(const float p[3], float size)
{
    look_boom(p, size);
    float f = 180.f / (1.f + size * 0.5f);
    sfx(f, f * 0.25f, 300 + (int)(size * 220.f), WAVE_BOOM, 0.45f + size * 0.12f);
    sfx(1600.f, 120.f, 160 + (int)(size * 120.f), WAVE_NOISE, 0.10f + size * 0.05f);
}

static void popup(const float p[3], int val)
{
    for (int i = 0; i < MAX_POP; i++)
        if (g_pop[i].t <= 0 || i == MAX_POP - 1) {
            memcpy(g_pop[i].p, p, sizeof(g_pop[i].p));
            g_pop[i].t = 1.0f;
            g_pop[i].val = val;
            return;
        }
}

static void add_score(int pts)
{
    if (g_state != ST_PLAY)
        return;
    g_score += pts;
}

static ent_t *spawn_ent(int type, float x, float lat, float y)
{
    for (int i = 0; i < MAX_ENT; i++) {
        ent_t *e = &g_ent[i];
        if (e->on)
            continue;
        memset(e, 0, sizeof(*e));
        e->on = 1;
        e->type = (uint8_t)type;
        e->serial = ++g_serial;
        e->x = x;
        e->lat = e->blat = lat;
        e->y = e->by = y;
        e->z = z_of(x, lat);
        e->hp = (float)k_ehp[type];
        e->fire = 0.6f + frand();
        e->ph = frand() * PI2;
        return e;
    }
    return NULL;
}

/* is (x, lat) next to a spire or an arch? */
static bool near_pillar(float x, float lat, float margin)
{
    float z = z_of(x, lat);
    for (int i = 0; i < g_npil; i++) {
        float dx = wrapx(g_pil[i].x - x), dz = g_pil[i].z - z;
        if (dx * dx + dz * dz < (g_pil[i].r + margin) * (g_pil[i].r + margin))
            return true;
    }
    return false;
}
static bool near_arch(float x, float margin)
{
    for (int i = 0; i < g_narch; i++)
        if (fabsf(wrapx(g_arch[i].x - x)) < margin)
            return true;
    return false;
}

static float free_lat(float x, float lat)
{
    if (near_pillar(x, lat, 6.f))
        lat = -lat;
    if (near_pillar(x, lat, 6.f))
        lat = 0;
    return lat;
}

static void spawn_group(float x)
{
    float d = diff(), hw;
    canyon(x, NULL, &hw, NULL, NULL);
    float wt[7] = { 22.f, 4.f + 10.f * d, 16.f, 4.f + 8.f * d, 2.f + 9.f * d, 12.f, 8.f };
    float sum = 0;
    for (int i = 0; i < 7; i++)
        sum += wt[i];
    float r = frand() * sum;
    int type = 0;
    while (type < 6 && r > wt[type])
        r -= wt[type++];
    bool arch = near_arch(x, 30.f);
    if (arch && (type == E_BLIMP || type == E_HELI))
        type = E_TURRET;
    switch (type) {
    case E_TURRET: {
        int n = 1 + (frand() < 0.4f + 0.4f * d);
        for (int i = 0; i < n; i++) {
            float xx = x + (float)i * 22.f;
            if (frand() < 0.65f) {
                int side = frand() < 0.5f ? -1 : 1;
                float y = 8.f + frand() * 28.f, hw2;
                canyon(xx, NULL, &hw2, NULL, NULL);
                ent_t *e = spawn_ent(E_TURRET, xx, (float)side * (hw2 + y * LEAN - 0.6f), y);
                if (e)
                    e->side = (int8_t)side;
            } else
                spawn_ent(E_TURRET, xx, free_lat(xx, frand2() * 0.6f * hw), 0);
        }
        break;
    }
    case E_SAM:
        spawn_ent(E_SAM, x, free_lat(x, frand2() * 0.6f * hw), 0);
        break;
    case E_DRONE: {
        float lat = frand2() * 0.4f * hw, y = 12.f + frand() * 24.f;
        int n = 2 + (frand() < 0.5f + 0.5f * d);
        for (int i = 0; i < n; i++)
            spawn_ent(E_DRONE, x + (float)i * 8.f, lat + (float)(i - 1) * 7.f, y + (float)(i & 1) * 3.f);
        break;
    }
    case E_HELI:
        spawn_ent(E_HELI, x, frand2() * 0.3f * hw, 18.f + frand() * 16.f);
        break;
    case E_JET: {
        int n = 1 + (frand() < 0.3f + 0.4f * d);
        for (int i = 0; i < n; i++)
            spawn_ent(E_JET, x + 40.f + (float)i * 30.f, frand2() * 0.4f * hw, 14.f + frand() * 26.f);
        break;
    }
    case E_MINE: {
        int n = 3 + (int)(frand() * (3.f + 3.f * d));
        for (int i = 0; i < n; i++) {
            float xx = x + frand() * 40.f, lat = frand2() * 0.75f * hw;
            float y = arch ? 5.f + frand() * 12.f : 6.f + frand() * 40.f;
            spawn_ent(E_MINE, xx, free_lat(xx, lat), y);
        }
        break;
    }
    default: {
        int n = 2 + (hw > 34.f);
        for (int i = 0; i < n; i++) {
            float u = n == 2 ? (i ? 0.35f : -0.35f) : (float)(i - 1) * 0.55f;
            float lat = free_lat(x, u * hw);
            spawn_ent(E_BLIMP, x + frand() * 8.f, lat, 34.f + frand() * 12.f);
        }
        break;
    }
    }
}

static void spawner(void)
{
    float ahead = g_jet.x + 440.f, d = diff();
    while (g_spawn_x < ahead) {
        spawn_group(g_spawn_x);
        g_spawn_x += (95.f - 45.f * d) + frand() * 45.f;
    }
    while (g_fuel_x < ahead) {
        float hw;
        canyon(g_fuel_x, NULL, &hw, NULL, NULL);
        float y = near_arch(g_fuel_x, 20.f) ? 10.f + frand() * 8.f : 10.f + frand() * 32.f;
        spawn_ent(E_FUEL, g_fuel_x, free_lat(g_fuel_x, frand2() * 0.6f * hw), y);
        g_fuel_x += 400.f + 260.f * d + frand() * 140.f;
    }
}

static void clear_ahead(float range)
{
    for (int i = 0; i < MAX_ENT; i++) {
        ent_t *e = &g_ent[i];
        if (e->on && e->type != E_FUEL && (e->type == E_EMSL || e->x - g_jet.x < range))
            e->on = 0;
    }
    memset(g_shot, 0, sizeof(g_shot));
}

/* everything moves back by a loop when the jet passes its end (the canyon repeats) */
static void shift_all(float dx)
{
    g_jet.x += dx;
    g_spawn_x += dx;
    g_fuel_x += dx;
    for (int i = 0; i < MAX_ENT; i++)
        g_ent[i].x += dx;
    for (int i = 0; i < MAX_SHOT; i++)
        g_shot[i].p[0] += dx;
    for (int i = 0; i < MAX_BUL; i++)
        g_bul[i].p[0] += dx;
    for (int i = 0; i < MAX_MSL; i++)
        g_msl[i].p[0] += dx;
    for (int i = 0; i < MAX_POP; i++)
        g_pop[i].p[0] += dx;
}

/* ── The jet ─────────────────────────────────────────────────────────────── */
static void crash(bool fuel);

static void hurt(float dmg)
{
    jet_t *j = &g_jet;
    if (!j->alive || j->invul > 0 || g_god || g_state != ST_PLAY)
        return;
    j->hull -= dmg;
    g_hurt_t = 0.3f;
    g_shake = fmaxf(g_shake, dmg * 0.05f);
    sfx(160.f, 50.f, 180, WAVE_SQUARE, 0.25f);
    sfx(400.f, 100.f, 120, WAVE_BOOM, 0.3f);
    rumble((int)fminf(60000.f, 12000.f + dmg * 1200.f), 20000, 90 + (int)(dmg * 5.f));
    if (j->hull <= 0) {
        j->hull = 0;
        crash(false);
    }
}

static void crash(bool fuel)
{
    jet_t *j = &g_jet;
    if (!j->alive)
        return;
    float p[3] = { j->x, j->y, j->z };
    boom(p, 3.f);
    boom(p, 2.f);
    rumble(60000, 50000, 700);
    j->alive = false;
    j->lives--;
    g_over_fuel = fuel;
    g_state = ST_DOWN;
    g_state_t = 0;
    g_shake = 1.f;
}

void reset_jet(float x)
{
    jet_t *j = &g_jet;
    j->x = x;
    j->z = z_of(x, 0);
    j->y = 22.f;
    j->h = canyon_dir(x);
    j->p = j->roll = j->yr = 0;
    j->v = 65.f;
    j->thr = 0.4f;
    j->alive = true;
    j->invul = 0;
    j->wall_t = 0;
}

void new_game(void)
{
    jet_t *j = &g_jet;
    float x = j->x;
    reset_jet(x);
    j->fuel = 100.f;
    j->hull = 100.f;
    j->lives = 3;
    j->msl = START_MSL;
    j->invul = 2.f;
    g_score = 0;
    g_dist = g_dist_pts = 0;
    g_sector = 1;
    g_new_hi = false;
    g_flameout = false;
    clear_ahead(500.f);
    g_spawn_x = x + 260.f;
    g_fuel_x = x + 320.f;
    g_state = ST_PLAY;
    g_state_t = 0;
    note("GET READY", 0xFFE040);
}

static void game_over(void)
{
    g_state = ST_OVER;
    g_state_t = 0;
    if (!g_auto) {
        bool save = false;
        if (g_score > g_hi) {
            g_hi = g_score;
            g_new_hi = true;
            save = true;
        }
        if ((int)g_dist > g_best_dist) {
            g_best_dist = (int)g_dist;
            save = true;
        }
        if (save)
            records_io(true);
    }
}

static void jet_step(const input_t *in, float dt)
{
    jet_t *j = &g_jet;
    float sx = in->sx, sy = in->sy;
    if (j->fuel <= 0) {
        j->thr = 0;
        sy = -0.5f;
        sx *= 0.4f;
    } else if (in->thr_set >= 0)
        j->thr = in->thr_set;
    else
        j->thr = clampf(j->thr + in->dthr * dt, 0, 1);
    float vt = j->fuel > 0 ? V_MIN + (V_MAX - V_MIN) * j->thr : 34.f;
    j->v += (vt - j->v) * fminf(1.f, 1.2f * dt);
    j->yr += (sx * YAW_MAX - j->yr) * fminf(1.f, 5.f * dt);
    j->h += j->yr * dt;
    float hc = canyon_dir(j->x), dh = wrapf(j->h - hc);
    if (dh > 1.15f) {
        j->h = hc + 1.15f;
        j->yr = fminf(j->yr, 0);
    } else if (dh < -1.15f) {
        j->h = hc - 1.15f;
        j->yr = fmaxf(j->yr, 0);
    }
    j->h = wrapf(j->h);
    float roll_t = -(j->yr / YAW_MAX) * 62.f * RAD;
    j->roll += (roll_t - j->roll) * fminf(1.f, 6.f * dt);
    j->p += (sy * PITCH_MAX - j->p) * fminf(1.f, 3.5f * dt);
    float cp = cosf(j->p);
    j->x += j->v * cp * cosf(j->h) * dt;
    j->z += j->v * cp * sinf(j->h) * dt;
    j->y += j->v * sinf(j->p) * dt;
    if (j->y > CEIL) {
        j->y = CEIL;
        if (j->p > 0)
            j->p *= 0.5f;
    }
    if (j->invul > 0)
        j->invul -= dt;
    if (j->wall_t > 0)
        j->wall_t -= dt;
    if (j->alive && g_state == ST_PLAY && !g_god) {
        float use = (1.0f + 1.8f * j->thr) * dt;
        if (j->fuel > 0 && j->fuel - use <= 0) {
            g_flameout = true;
            note("OUT OF FUEL", 0xFF3020);
        }
        j->fuel = fmaxf(0, j->fuel - use);
    }

    /* the floor, the walls, the spires and the arches */
    bool solid = j->alive;
    if (j->y < 2.4f) {
        if (solid && j->fuel <= 0 && g_state == ST_PLAY) {
            crash(true);
            return;
        }
        if (solid && j->wall_t <= 0) {
            hurt(15.f);
            j->wall_t = 0.4f;
            look_sparks(j->x, 0.3f, j->z, 8);
        }
        j->y = 2.4f;
        j->p = fmaxf(j->p, 0.25f);
    }
    float hw, lat = lat_of(j->x, j->z, &hw), lim = wall_lim(hw, j->y);
    if (fabsf(lat) > lim) {
        float s = lat > 0 ? 1.f : -1.f;
        lat = s * (lim - 0.6f);
        j->z = z_of(j->x, lat);
        j->h = hc - s * 0.18f;
        j->yr = 0;
        if (solid && j->wall_t <= 0) {
            hurt(12.f);
            j->wall_t = 0.35f;
            look_sparks(j->x, j->y, z_of(j->x, s * (lim + JET_HALF - 0.5f)), 10);
            g_shake = fmaxf(g_shake, 0.8f);
        }
    }
    if (!solid)
        return;
    for (int i = 0; i < g_npil; i++) {
        const pillar_t *p = &g_pil[i];
        float dx = wrapx(p->x - j->x);
        if (fabsf(dx) > 12.f || j->y > p->h + 1.f)
            continue;
        float dz = p->z - j->z, d = sqrtf(dx * dx + dz * dz), r = p->r + 2.6f;
        if (d < r && d > 0.01f) {
            j->x -= dx / d * (r - d + 0.3f);
            j->z -= dz / d * (r - d + 0.3f);
            if (j->wall_t <= 0) {
                hurt(25.f);
                j->wall_t = 0.5f;
                look_sparks(j->x + dx * 0.5f, j->y, j->z + dz * 0.5f, 10);
            }
        }
    }
    for (int i = 0; i < g_narch; i++) {
        const arch_t *a = &g_arch[i];
        float dx = wrapx(a->x - j->x);
        if (fabsf(dx) > 20.f)
            continue;
        float tx = a->nz, tz = -a->nx;
        float along = -dx * tx + (j->z - a->z) * tz;
        if (fabsf(along) > ARCH_T * 0.5f + 2.2f)
            continue;
        float u = lat / arch_span(a->hw), yb = arch_yb(u), yt = arch_yt(u);
        if (j->y > yb - 2.0f && j->y < yt + 2.0f) {
            j->y = j->y < (yb + yt) * 0.5f ? yb - 2.2f : yt + 2.2f;
            if (j->wall_t <= 0) {
                hurt(34.f);
                j->wall_t = 0.6f;
                look_sparks(j->x, j->y, j->z, 14);
                g_shake = 1.2f;
            }
        }
    }
}

/* ── Weapons ─────────────────────────────────────────────────────────────── */
void jet_fwd(float out[3])
{
    float cp = cosf(g_jet.p);
    out[0] = cp * cosf(g_jet.h);
    out[1] = sinf(g_jet.p);
    out[2] = cp * sinf(g_jet.h);
}

/* the best missile target: in a cone ahead of the nose, the nearest to its line */
static int find_lock(void)
{
    const jet_t *j = &g_jet;
    float f[3];
    jet_fwd(f);
    int best = -1;
    float bs = 1e9f;
    for (int i = 0; i < MAX_ENT; i++) {
        const ent_t *e = &g_ent[i];
        if (!e->on || e->type == E_FUEL || e->type == E_EMSL)
            continue;
        float d[3] = { e->x - j->x, e->y - j->y, e->z - j->z };
        float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (dist < 25.f || dist > 420.f)
            continue;
        float c = (d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) / dist;
        if (c < 0.95f)                    /* 18 degrees */
            continue;
        float s = (1.f - c) * 3000.f + dist * 0.2f;
        if (s < bs) {
            bs = s;
            best = i;
        }
    }
    return best;
}

/* the segment p0..p1 against a sphere */
static bool seg_hit(const float p0[3], const float p1[3], const float c[3], float r)
{
    float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
    float m[3] = { c[0] - p0[0], c[1] - p0[1], c[2] - p0[2] };
    float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    float t = dd > 0 ? clampf((m[0] * d[0] + m[1] * d[1] + m[2] * d[2]) / dd, 0, 1) : 0;
    float q[3] = { p0[0] + d[0] * t - c[0], p0[1] + d[1] * t - c[1], p0[2] + d[2] * t - c[2] };
    return q[0] * q[0] + q[1] * q[1] + q[2] * q[2] < r * r;
}

static void kill_ent(ent_t *e, bool by_player)
{
    float p[3] = { e->x, e->y, e->z };
    if (e->type == E_FUEL) {
        sfx(500.f, 200.f, 200, WAVE_TRI, 0.3f);
        look_fuel(p);
        if (by_player && g_state == ST_PLAY)
            note("FUEL LOST", 0xFFA020);
        e->on = 0;
        return;
    }
    boom(p, e->type == E_HELI || e->type == E_JET ? 2.2f : e->type == E_DRONE || e->type == E_MINE || e->type == E_EMSL ? 0.8f : 1.4f);
    if (by_player && k_escore[e->type]) {
        add_score(k_escore[e->type]);
        if (g_state == ST_PLAY)
            popup(p, k_escore[e->type]);
    }
    e->on = 0;
}

static void damage_ent(ent_t *e, float dmg)
{
    e->hp -= dmg;
    e->hit_t = 0.07f;
    if (e->hp <= 0)
        kill_ent(e, true);
}

static void fire_gun(void)
{
    jet_t *j = &g_jet;
    float f[3];
    jet_fwd(f);
    float rx = -sinf(j->h), rz = cosf(j->h), side = j->gun_side ? 1.f : -1.f;
    j->gun_side ^= 1;
    for (int i = 0; i < MAX_BUL; i++) {
        bullet_t *b = &g_bul[i];
        if (b->life > 0)
            continue;
        b->p[0] = j->x + f[0] * 2.f + rx * side * 1.6f;
        b->p[1] = j->y + f[1] * 2.f;
        b->p[2] = j->z + f[2] * 2.f + rz * side * 1.6f;
        float s = j->v + 380.f;
        b->v[0] = f[0] * s;
        b->v[1] = f[1] * s;
        b->v[2] = f[2] * s;
        b->life = 0.95f;
        look_shot(b->p, true);
        break;
    }
    sfx(900.f, 300.f, 45, WAVE_NOISE, 0.13f);
}

static void fire_missile(void)
{
    jet_t *j = &g_jet;
    for (int i = 0; i < MAX_MSL; i++) {
        missile_t *m = &g_msl[i];
        if (m->life > 0)
            continue;
        float f[3];
        jet_fwd(f);
        m->p[0] = j->x + f[0];
        m->p[1] = j->y - 0.8f;
        m->p[2] = j->z + f[2];
        float s = j->v + 15.f;
        m->v[0] = f[0] * s;
        m->v[1] = f[1] * s - 2.f;
        m->v[2] = f[2] * s;
        m->life = 3.2f;
        m->smoke = 0;
        m->target = g_lock;
        m->serial = g_lock >= 0 ? g_ent[g_lock].serial : 0;
        j->msl--;
        sfx(300.f, 900.f, 500, WAVE_NOISE, 0.22f);
        sfx(200.f, 60.f, 400, WAVE_BOOM, 0.25f);
        return;
    }
}

/* turns the velocity v towards the direction d (unit), at most max radians */
static void steer_vec(float v[3], const float d[3], float speed, float max)
{
    float s = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (s < 0.01f)
        s = 0.01f;
    float u[3] = { v[0] / s, v[1] / s, v[2] / s };
    float c = clampf(u[0] * d[0] + u[1] * d[1] + u[2] * d[2], -1.f, 1.f), a = acosf(c);
    float k = a > max ? max / a : 1.f;
    for (int i = 0; i < 3; i++)
        u[i] += (d[i] - u[i]) * k;
    float n = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int i = 0; i < 3; i++)
        v[i] = u[i] / n * speed;
}

static void weapons_step(float dt)
{
    /* the cannon */
    for (int i = 0; i < MAX_BUL; i++) {
        bullet_t *b = &g_bul[i];
        if (b->life <= 0)
            continue;
        float p0[3] = { b->p[0], b->p[1], b->p[2] };
        for (int k = 0; k < 3; k++)
            b->p[k] += b->v[k] * dt;
        b->life -= dt;
        float hw, lat = lat_of(b->p[0], b->p[2], &hw);
        if (b->p[1] < 0 || fabsf(lat) > hw + b->p[1] * LEAN) {
            if (b->p[1] < 70.f)
                look_sparks(b->p[0], fmaxf(b->p[1], 0.2f), b->p[2], 2);
            b->life = 0;
            continue;
        }
        for (int e = 0; e < MAX_ENT; e++) {
            ent_t *en = &g_ent[e];
            if (!en->on)
                continue;
            float c[3] = { en->x, en->y, en->z };
            if (fabsf(c[0] - b->p[0]) > 30.f)
                continue;
            if (seg_hit(p0, b->p, c, k_erad[en->type])) {
                damage_ent(en, 1.f);
                look_sparks(b->p[0], b->p[1], b->p[2], 2);
                b->life = 0;
                break;
            }
        }
    }
    /* missiles */
    for (int i = 0; i < MAX_MSL; i++) {
        missile_t *m = &g_msl[i];
        if (m->life <= 0)
            continue;
        m->life -= dt;
        float speed = fminf(200.f, sqrtf(m->v[0] * m->v[0] + m->v[1] * m->v[1] + m->v[2] * m->v[2]) + 140.f * dt);
        ent_t *t = m->target >= 0 && g_ent[m->target].on && g_ent[m->target].serial == m->serial ? &g_ent[m->target] : NULL;
        if (t) {
            float d[3] = { t->x - m->p[0], t->y - m->p[1], t->z - m->p[2] };
            float n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (n > 0.01f) {
                d[0] /= n;
                d[1] /= n;
                d[2] /= n;
                steer_vec(m->v, d, speed, 4.f * dt);
            }
        } else {
            float s = sqrtf(m->v[0] * m->v[0] + m->v[1] * m->v[1] + m->v[2] * m->v[2]);
            for (int k = 0; k < 3; k++)
                m->v[k] *= speed / s;
        }
        float p0[3] = { m->p[0], m->p[1], m->p[2] };
        for (int k = 0; k < 3; k++)
            m->p[k] += m->v[k] * dt;
        m->smoke -= dt;
        if (m->smoke <= 0) {
            look_smoke(m->p, false);
            m->smoke = 0.03f;
        }
        bool hit = false;
        float hw, lat = lat_of(m->p[0], m->p[2], &hw);
        if (m->p[1] < 0 || fabsf(lat) > hw + m->p[1] * LEAN)
            hit = true;
        for (int e = 0; e < MAX_ENT && !hit; e++) {
            ent_t *en = &g_ent[e];
            if (!en->on || en->type == E_FUEL)
                continue;
            float c[3] = { en->x, en->y, en->z };
            if (fabsf(c[0] - m->p[0]) < 30.f && seg_hit(p0, m->p, c, k_erad[en->type] + 1.5f))
                hit = true;
        }
        if (hit || m->life <= 0) {
            boom(m->p, 1.2f);
            /* the blast: 5 to what it hit, 2 to anything within 10 m */
            for (int e = 0; e < MAX_ENT; e++) {
                ent_t *en = &g_ent[e];
                if (!en->on || en->type == E_FUEL)
                    continue;
                float d[3] = { en->x - m->p[0], en->y - m->p[1], en->z - m->p[2] };
                float d2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], r = k_erad[en->type] + 2.f;
                if (d2 < r * r)
                    damage_ent(en, 5.f);
                else if (d2 < 100.f)
                    damage_ent(en, 2.f);
            }
            m->life = 0;
        }
    }
}

/* an enemy fires a shell at where the jet will be */
static void enemy_fire(const float from[3], float speed, float dmg, float spread)
{
    const jet_t *j = &g_jet;
    float d[3] = { j->x - from[0], j->y - from[1], j->z - from[2] };
    float t = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) / speed;
    float f[3];
    jet_fwd(f);
    float aim[3] = { j->x + f[0] * j->v * t * 0.85f + frand2() * spread, j->y + f[1] * j->v * t * 0.85f + frand2() * spread,
                     j->z + f[2] * j->v * t * 0.85f + frand2() * spread };
    float a[3] = { aim[0] - from[0], aim[1] - from[1], aim[2] - from[2] };
    float n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (n < 1.f)
        return;
    for (int i = 0; i < MAX_SHOT; i++) {
        shot_t *s = &g_shot[i];
        if (s->life > 0)
            continue;
        memcpy(s->p, from, sizeof(s->p));
        for (int k = 0; k < 3; k++)
            s->v[k] = a[k] / n * speed;
        s->life = 3.f;
        s->dmg = dmg;
        look_shot(from, false);
        float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        sfx(320.f, 180.f, 70, WAVE_SQUARE, clampf(0.12f * 120.f / (dist + 40.f), 0.02f, 0.12f));
        return;
    }
}

static void shots_step(float dt)
{
    const jet_t *j = &g_jet;
    float jp[3] = { j->x, j->y, j->z };
    for (int i = 0; i < MAX_SHOT; i++) {
        shot_t *s = &g_shot[i];
        if (s->life <= 0)
            continue;
        float p0[3] = { s->p[0], s->p[1], s->p[2] };
        for (int k = 0; k < 3; k++)
            s->p[k] += s->v[k] * dt;
        s->life -= dt;
        if (s->p[1] < 0)
            s->life = 0;
        if (j->alive && seg_hit(p0, s->p, jp, JET_R)) {
            hurt(s->dmg);
            look_sparks(s->p[0], s->p[1], s->p[2], 4);
            s->life = 0;
        }
    }
}

/* ── Enemies ─────────────────────────────────────────────────────────────── */
static void ents_step(float dt)
{
    jet_t *j = &g_jet;
    float jp[3] = { j->x, j->y, j->z }, d = diff();
    bool can_fire = j->alive && g_state != ST_OVER;
    for (int i = 0; i < MAX_ENT; i++) {
        ent_t *e = &g_ent[i];
        if (!e->on)
            continue;
        e->t += dt;
        if (e->hit_t > 0)
            e->hit_t -= dt;
        float dx = e->x - j->x;
        bool bound = true;               /* placed by lat (follows the canyon) */
        switch (e->type) {
        case E_TURRET: {
            float up = e->side ? 0 : 1.4f;
            float pv[3] = { e->x, e->y + up, e->side ? z_of(e->x, e->lat - (float)e->side * 1.4f) : e->z };
            float a[3] = { j->x - pv[0], j->y - pv[1], j->z - pv[2] };
            e->aim_h = atan2f(a[2], a[0]);
            e->aim_p = atan2f(a[1], sqrtf(a[0] * a[0] + a[2] * a[2]));
            if (can_fire && dx > 35.f && dx < 330.f) {
                e->fire -= dt;
                if (e->fire <= 0) {
                    float c = cosf(e->aim_p);
                    float mz[3] = { pv[0] + c * cosf(e->aim_h) * 3.2f, pv[1] + sinf(e->aim_p) * 3.2f,
                                    pv[2] + c * sinf(e->aim_h) * 3.2f };
                    enemy_fire(mz, 150.f, 9.f, 2.5f);
                    e->fire = 1.7f - 0.6f * d + frand() * 0.6f;
                }
            }
            break;
        }
        case E_SAM:
            if (can_fire && dx > 60.f && dx < 320.f) {
                e->fire -= dt;
                if (e->fire <= 0) {
                    ent_t *m = spawn_ent(E_EMSL, e->x + 1.f, e->lat, 3.f);
                    if (m) {
                        m->vx = -30.f;
                        m->vy = 45.f;
                        m->vz = 0;
                        sfx(250.f, 700.f, 450, WAVE_NOISE, 0.18f);
                    }
                    e->fire = 5.5f - 1.5f * d;
                }
            }
            break;
        case E_DRONE:
            if (e->mode == 0) {
                e->y = e->by + sinf(e->t * 2.f + e->ph) * 1.5f;
                e->lat = e->blat + sinf(e->t * 1.3f + e->ph) * 5.f;
                if (can_fire && dx > 0 && dx < 140.f) {
                    e->mode = 1;
                    e->z = z_of(e->x, e->lat);
                    float a[3] = { jp[0] - e->x, jp[1] - e->y, jp[2] - e->z };
                    float n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                    e->vx = a[0] / n * 45.f;
                    e->vy = a[1] / n * 45.f;
                    e->vz = a[2] / n * 45.f;
                    sfx(1200.f, 600.f, 250, WAVE_SQUARE, 0.06f);
                }
            } else {
                bound = false;
                if (dx > 4.f && j->alive) {
                    float a[3] = { jp[0] - e->x, jp[1] - e->y, jp[2] - e->z };
                    float n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                    float v[3] = { e->vx, e->vy, e->vz }, dd[3] = { a[0] / n, a[1] / n, a[2] / n };
                    steer_vec(v, dd, 48.f, 1.6f * dt);
                    e->vx = v[0];
                    e->vy = v[1];
                    e->vz = v[2];
                }
            }
            break;
        case E_HELI:
            e->y = e->by + sinf(e->t * 0.9f + e->ph) * 2.f;
            if (e->mode == 0 && dx < 230.f)
                e->mode = 1;
            if (e->mode >= 1) {
                float lim = e->mode == 2 ? j->v * 1.4f : j->v * 0.8f;
                e->vx += (lim - e->vx) * fminf(1.f, dt * 1.5f);
                e->x += e->vx * dt;
                float jl = lat_of(j->x, j->z, NULL);
                e->lat += clampf(jl - e->lat, -7.f * dt, 7.f * dt) + cosf(e->t * 0.8f + e->ph) * 6.f * dt;
                if (e->t > 14.f)
                    e->mode = 2;
                if (can_fire && e->mode == 1 && dx > 25.f && dx < 250.f) {
                    e->fire -= dt;
                    if (e->fire <= 0) {
                        float mz[3] = { e->x - 2.5f, e->y - 0.5f, z_of(e->x, e->lat) };
                        enemy_fire(mz, 180.f, 7.f, 3.f);
                        if (++e->burst >= 3) {
                            e->burst = 0;
                            e->fire = 1.9f - 0.5f * d;
                        } else
                            e->fire = 0.13f;
                    }
                }
            }
            break;
        case E_JET:
            e->x -= 95.f * dt;
            if (dx > 60.f) {
                e->lat += clampf(lat_of(j->x, j->z, NULL) - e->lat, -4.f * dt, 4.f * dt);
                e->y += clampf(j->y - e->y, -5.f * dt, 5.f * dt);
            }
            if (can_fire && e->mode == 0 && dx > 110.f && dx < 280.f) {
                e->fire -= dt;
                if (e->fire <= 0) {
                    float mz[3] = { e->x - 4.f, e->y, z_of(e->x, e->lat) };
                    enemy_fire(mz, 230.f, 9.f, 2.f);
                    if (++e->burst >= 4) {
                        e->mode = 1;
                    } else
                        e->fire = 0.11f;
                }
            }
            break;
        case E_MINE:
            e->y = e->by + sinf(e->t * 1.5f + e->ph) * 1.2f;
            break;
        case E_BLIMP:
            e->y = e->by + sinf(e->t * 0.6f + e->ph) * 0.6f;
            break;
        case E_FUEL:
            e->y = e->by + sinf(e->t * 1.1f + e->ph) * 1.0f;
            break;
        case E_EMSL: {
            bound = false;
            if (j->alive && e->t > 0.5f) {
                float a[3] = { jp[0] - e->x, jp[1] - e->y, jp[2] - e->z };
                float n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                float v[3] = { e->vx, e->vy, e->vz }, dd[3] = { a[0] / n, a[1] / n, a[2] / n };
                steer_vec(v, dd, 100.f + 10.f * d, 1.5f * dt);
                e->vx = v[0];
                e->vy = v[1];
                e->vz = v[2];
            }
            e->fire -= dt;
            if (e->fire <= 0) {
                float p[3] = { e->x, e->y, e->z };
                look_smoke(p, true);
                e->fire = 0.04f;
            }
            float hw, lat = lat_of(e->x, e->z, &hw);
            if (e->t > 6.f || e->y < 0.5f || fabsf(lat) > hw + e->y * LEAN) {
                kill_ent(e, false);
                continue;
            }
            break;
        }
        default:
            break;
        }
        if (bound) {
            e->z = z_of(e->x, e->lat);
        } else {
            e->x += e->vx * dt;
            e->y += e->vy * dt;
            e->z += e->vz * dt;
            if (e->type == E_DRONE && (e->y < 1.f || fabsf(lat_of(e->x, e->z, NULL)) > 60.f)) {
                kill_ent(e, false);
                continue;
            }
        }
        /* gone behind (or the helicopter flew off) */
        if (dx < -70.f && !(e->type == E_EMSL && dx > -250.f)) {
            e->on = 0;
            continue;
        }
        if (e->type == E_HELI && dx > 700.f) {
            e->on = 0;
            continue;
        }
        /* against the jet */
        if (!j->alive)
            continue;
        float q[3] = { e->x - jp[0], e->y - jp[1], e->z - jp[2] };
        float d2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
        float r = k_erad[e->type] + JET_R + (e->type == E_FUEL ? 2.f : 0.f);
        if (d2 < r * r) {
            if (e->type == E_FUEL) {
                if (g_state == ST_PLAY) {
                    j->fuel = fminf(100.f, j->fuel + 22.f);
                    if (j->msl < MSL_MAX)
                        j->msl++;
                    add_score(25);
                    note("FUEL +22  MISSILE +1", 0x50FF80);
                }
                sfx(660.f, 990.f, 110, WAVE_TRI, 0.28f);
                sfx_at(990.f, 1480.f, 160, WAVE_TRI, 0.28f, 110);
                e->on = 0;
                continue;
            }
            static const float dmg[NE_TYPES] = { 40.f, 40.f, 20.f, 45.f, 45.f, 30.f, 35.f, 0.f, 25.f };
            hurt(dmg[e->type]);
            kill_ent(e, false);
            continue;
        }
        if (e->type == E_BLIMP && j->y < e->y - 2.f && fabsf(q[0]) < 3.f) {
            /* its cable */
            float dz = q[2];
            if (dx * dx + dz * dz < 1.9f * 1.9f) {
                hurt(30.f);
                look_sparks(e->x, j->y, e->z, 8);
                kill_ent(e, false);
            }
        }
    }
}

static void popups_step(float dt)
{
    for (int i = 0; i < MAX_POP; i++)
        if (g_pop[i].t > 0) {
            g_pop[i].t -= dt;
            g_pop[i].p[1] += 6.f * dt;
        }
}

/* ── The computer flies (the title demo, `auto`) ─────────────────────────── */
static void autopilot(input_t *in)
{
    const jet_t *j = &g_jet;
    float hw, jl = lat_of(j->x, j->z, &hw);
    float tl = 0, ty = 24.f;
    /* a fuel balloon ahead, or else something to shoot */
    int fb = -1;
    float fbd = 360.f;
    for (int i = 0; i < MAX_ENT; i++) {
        const ent_t *e = &g_ent[i];
        float dx = e->x - j->x;
        if (e->on && e->type == E_FUEL && dx > 20.f && dx < fbd) {
            fbd = dx;
            fb = i;
        }
    }
    int lk = g_lock;
    if (fb >= 0) {
        tl = g_ent[fb].lat;
        ty = g_ent[fb].y;
    } else if (lk >= 0 && g_ent[lk].type != E_TURRET) {
        tl = g_ent[lk].lat;
        ty = clampf(g_ent[lk].y, 8.f, 46.f);
    }
    /* keep off cables, mines and spires; go under arches */
    for (int i = 0; i < MAX_ENT; i++) {
        const ent_t *e = &g_ent[i];
        float dx = e->x - j->x;
        if (!e->on || dx < 0 || dx > 160.f)
            continue;
        if (e->type == E_BLIMP && fabsf(tl - e->lat) < 7.f)
            tl = e->lat + (e->lat > 0 ? -9.f : 9.f);
        else if ((e->type == E_MINE || e->type == E_DRONE) && dx < 110.f && fabsf(tl - e->lat) < 6.f && fabsf(ty - e->y) < 6.f)
            ty = e->y + (e->y > 30.f ? -9.f : 9.f);
    }
    for (int i = 0; i < g_npil; i++) {
        float dx = wrapx(g_pil[i].x - j->x);
        if (dx > -5.f && dx < 150.f && ty < g_pil[i].h + 4.f) {
            float pl = lat_of(g_pil[i].x, g_pil[i].z, NULL);
            if (fabsf(tl - pl) < g_pil[i].r + 8.f)
                tl = pl + (pl > 0 ? -1.f : 1.f) * (g_pil[i].r + 9.f);
        }
    }
    for (int i = 0; i < g_narch; i++) {
        float dx = wrapx(g_arch[i].x - j->x);
        if (dx > -10.f && dx < 200.f) {
            tl = 0;
            ty = 20.f;
        }
    }
    float lim = wall_lim(hw, ty) - 3.f;
    tl = clampf(tl, -lim, lim);
    (void)jl;
    float ax = j->x + 90.f, az = z_of(ax, tl);
    float want = atan2f(az - j->z, ax - j->x);
    in->sx = clampf(wrapf(want - j->h) * 2.6f - j->yr * 0.35f, -1.f, 1.f);
    in->sy = clampf((ty - j->y) * 0.09f - j->p * 1.4f, -1.f, 1.f);
    in->dthr = j->thr < 0.55f ? 0.6f : -0.6f;
    in->thr_set = -1;
    if (lk >= 0) {
        const ent_t *e = &g_ent[lk];
        float d[3] = { e->x - j->x, e->y - j->y, e->z - j->z }, f[3];
        jet_fwd(f);
        float n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        float c = (d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) / n;
        in->gun = n < 280.f && c > 0.993f;
        bool any = false;
        for (int i = 0; i < MAX_MSL; i++)
            any |= g_msl[i].life > 0;
        in->msl = !any && j->msl > 1 && (e->type == E_HELI || e->type == E_JET || e->type == E_SAM) && n < 300.f;
    }
}

/* ── One step of the game ────────────────────────────────────────────────── */
void update(input_t *in, float dt)
{
    jet_t *j = &g_jet;
    g_t += dt;
    g_state_t += dt;
    if (g_hurt_t > 0)
        g_hurt_t -= dt;
    if (g_shake > 0)
        g_shake = fmaxf(0, g_shake - dt * 2.5f);
    if (g_msg_t > 0)
        g_msg_t -= dt;

    g_lock = j->alive ? find_lock() : -1;
    if (g_lock >= 0) {
        if (g_lock_t <= 0 && g_state == ST_PLAY)
            sfx(1500.f, 1500.f, 50, WAVE_TRI, 0.08f);
        g_lock_t += dt;
    } else
        g_lock_t = 0;

    if (demo() || g_state == ST_DOWN || g_state == ST_OVER) {
        input_t keep = *in;
        autopilot(in);
        if (g_state == ST_DOWN || g_state == ST_OVER || g_state == ST_TITLE) {
            in->gun = g_state == ST_TITLE && in->gun;
            in->msl = g_state == ST_TITLE && in->msl;
        }
        in->start = keep.start;
        in->pause = keep.pause;
    }
    float x0 = j->x;
    jet_step(in, dt);
    if (g_state == ST_PLAY) {
        float dd = j->x - x0;
        if (dd > 0)
            g_dist += dd;
        while (g_dist - g_dist_pts >= 10.f) {
            g_dist_pts += 10.f;
            add_score(1);
        }
        int sec = 1 + (int)(g_dist / 2000.f);
        if (sec > g_sector) {
            g_sector = sec;
            add_score(500 * (sec - 1));
            char b[32];
            snprintf(b, sizeof(b), "SECTOR %d  +%d", sec, 500 * (sec - 1));
            note(b, 0x40E8FF);
            sfx(523.f, 523.f, 120, WAVE_TRI, 0.2f);
            sfx_at(784.f, 784.f, 200, WAVE_TRI, 0.2f, 120);
        }
        if (j->fuel < 20.f && j->fuel > 0) {
            g_alarm_t -= dt;
            if (g_alarm_t <= 0) {
                sfx(880.f, 880.f, 90, WAVE_SQUARE, 0.12f);
                g_alarm_t = j->fuel < 10.f ? 0.5f : 0.9f;
            }
        }
    }
    if ((j->alive && j->fuel > 0) || g_state == ST_TITLE) {
        j->gun_t -= dt;
        if (in->gun && j->gun_t <= 0 && j->alive) {
            fire_gun();
            j->gun_t = 0.075f;
        }
        if (in->msl && j->alive && j->msl > 0)
            fire_missile();
        if (g_state == ST_TITLE && j->msl < 3)
            j->msl = 6;
    }
    weapons_step(dt);
    ents_step(dt);
    shots_step(dt);
    popups_step(dt);
    spawner();
    if (j->x >= LOOP_L)
        shift_all(-LOOP_L);
    else if (j->x < 0)
        shift_all(LOOP_L);

    if (g_state == ST_DOWN && g_state_t > 2.4f) {
        if (g_over_fuel || j->lives <= 0)
            game_over();
        else {
            float x = j->x;
            reset_jet(x);
            j->hull = 100.f;
            j->fuel = fmaxf(j->fuel, 15.f);
            j->invul = 3.f;
            g_state = ST_PLAY;
            g_state_t = 0;
            clear_ahead(160.f);
            note("GO", 0xFFE040);
        }
    }

}
