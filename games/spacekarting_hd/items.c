/*
 * Space Karting: the bonuses.
 *
 * Pods hang in rows across the canyon; flying through one gives a bonus (up to MAX_HELD are
 * held; L1/R1 pick one, B or Y uses it, X (braking) + B uses it backwards). What a pod gives depends on the
 * place: the leader gets defences, the back of the field gets the strong ones. A pod comes back
 * 3 s after it was taken.
 *
 * A new bonus = a new IT_ value, a row in k_items[] (name, colour, chances, use function), its
 * HUD icon in item_icon() and, if it leaves something in the air, an OB_ type in items_step().
 */
#include "sk.h"

static void use_seeker(int i, bool back);
static void use_mine(int i, bool back);
static void use_shield(int i, bool back) { (void)back; g_w.k[i].shield_t = 8.f; }
static void use_boost(int i, bool back)
{
    (void)back;
    g_w.k[i].boost_t = 1.7f;
    g_w.k[i].boost_lv = 1.f;
}
static void use_magnet(int i, bool back) { (void)back; g_w.k[i].magnet_t = 3.5f; }
static void use_flares(int i, bool back);
static void use_well(int i, bool back);
static void use_phase(int i, bool back) { (void)back; g_w.k[i].phase_t = 3.f; }

const item_def_t k_items[IT_COUNT] = {
    [IT_NONE]   = { "", 0, { 0, 0, 0, 0 }, NULL },
    [IT_SEEKER] = { "SEEKER", 0x07FF, { 2, 5, 6, 6 }, use_seeker },
    [IT_MINE]   = { "EMP MINE", 0xF800, { 6, 4, 3, 1 }, use_mine },
    [IT_SHIELD] = { "AEGIS", 0x4C9F, { 6, 4, 3, 2 }, use_shield },
    [IT_BOOST]  = { "ION BOOST", 0xFFE0, { 1, 4, 6, 8 }, use_boost },
    [IT_MAGNET] = { "MAGNET", 0xFB2C, { 0, 2, 4, 6 }, use_magnet },
    [IT_FLARES] = { "FLARES", 0xFD20, { 5, 5, 4, 3 }, use_flares },
    [IT_WELL]   = { "GRAV WELL", 0xB01F, { 4, 3, 2, 1 }, use_well },
    [IT_PHASE]  = { "PHASE", 0xBFFF, { 1, 2, 3, 4 }, use_phase },
};

void items_reset(void)
{
    memset(g_w.obj, 0, sizeof(g_w.obj));
    memset(g_w.pod_t, 0, sizeof(g_w.pod_t));
}

void items_give(int i)
{
    kart_t *k = &g_w.k[i];
    if (k->nheld >= MAX_HELD)
        return;
    int g = (k->place - 1) * 4 / (g_w.nk > 0 ? g_w.nk : 1);
    g = g < 0 ? 0 : g > 3 ? 3 : g;
    int total = 0;
    for (int t = 1; t < IT_COUNT; t++)
        total += k_items[t].weight[g];
    int r = (int)(w_rand() % (uint32_t)total), t = 1;
    for (; t < IT_COUNT - 1; t++) {
        r -= k_items[t].weight[g];
        if (r < 0)
            break;
    }
    k->held[k->nheld++] = (uint8_t)t;
    if (k->nheld == 1)
        k->sel = 0;
    ev_push(EV_PICK, i, t, 0);
}

void items_use(int i, bool back)
{
    kart_t *k = &g_w.k[i];
    if (k->nheld <= 0)
        return;
    int s = k->sel < k->nheld ? k->sel : 0, t = k->held[s];
    for (int j = s; j + 1 < k->nheld; j++)
        k->held[j] = k->held[j + 1];
    k->nheld--;
    k->held[k->nheld] = IT_NONE;
    if (k->sel >= k->nheld)
        k->sel = k->nheld > 0 ? k->nheld - 1 : 0;
    if (k_items[t].use)
        k_items[t].use(i, back);
    ev_push(EV_USE, i, t, back);
}

static obj_t *new_obj(int type, int owner)
{
    for (int i = 0; i < MAX_OBJ; i++)
        if (!g_w.obj[i].on) {
            obj_t *o = &g_w.obj[i];
            memset(o, 0, sizeof(*o));
            o->on = 1;
            o->type = (uint8_t)type;
            o->owner = (uint8_t)owner;
            o->target = 255;
            return o;
        }
    return NULL;
}

static void kart_dir(const kart_t *k, float h, float f[3])
{
    f[0] = cosf(h) * cosf(k->p);
    f[1] = sinf(k->p);
    f[2] = sinf(h) * cosf(k->p);
}

/* the nearest kart ahead within range (by race distance), or -1 */
static int kart_ahead(int i, float range)
{
    const kart_t *k = &g_w.k[i];
    int best = -1;
    float bd = range;
    for (int j = 0; j < g_w.nk; j++) {
        if (j == i || g_w.k[j].done)
            continue;
        float d = g_w.k[j].prog - k->prog;
        if (d > 0 && d < bd) {
            bd = d;
            best = j;
        }
    }
    return best;
}

static void use_seeker(int i, bool back)
{
    const kart_t *k = &g_w.k[i];
    obj_t *o = new_obj(OB_SEEKER, i);
    if (!o)
        return;
    float f[3];
    kart_dir(k, back ? k->h + PI_F : k->h, f);
    f[1] = 0;
    float sp = back ? 40.f : k->v + 45.f;
    for (int a = 0; a < 3; a++) {
        o->p[a] = (a == 0 ? k->x : a == 1 ? k->y : k->z) + f[a] * 3.f;
        o->v[a] = f[a] * sp;
    }
    o->life = back ? 3.f : 5.f;
    o->target = back ? 255 : (uint8_t)(kart_ahead(i, 500.f) & 0xFF);
}

static void use_flares(int i, bool back)
{
    const kart_t *k = &g_w.k[i];
    for (int n = -1; n <= 1; n++) {
        obj_t *o = new_obj(OB_FLARE, i);
        if (!o)
            return;
        float f[3];
        kart_dir(k, (back ? k->h + PI_F : k->h) + 0.16f * (float)n, f);
        float sp = back ? 45.f : k->v + 70.f;
        for (int a = 0; a < 3; a++) {
            o->p[a] = (a == 0 ? k->x : a == 1 ? k->y : k->z) + f[a] * 3.f;
            o->v[a] = f[a] * sp;
        }
        o->life = 1.8f;
    }
}

/* mines and wells: dropped behind, or with Y lobbed 40 m ahead */
static void drop(int i, int type, bool ahead, float life)
{
    const kart_t *k = &g_w.k[i];
    obj_t *o = new_obj(type, i);
    if (!o)
        return;
    float d = ahead ? 40.f : -5.f;
    o->p[0] = k->x + cosf(k->h) * d;
    o->p[1] = k->y;
    o->p[2] = k->z + sinf(k->h) * d;
    o->life = life;
}
static void use_mine(int i, bool back) { drop(i, OB_MINE, back, 25.f); }
static void use_well(int i, bool back) { drop(i, OB_WELL, back, 7.f); }

void items_step(float dt)
{
    /* pods */
    for (int p = 0; p < g_tr.npod; p++) {
        if (g_w.pod_t[p] > 0) {
            g_w.pod_t[p] -= dt;
            continue;
        }
        const pod_t *pd = &g_tr.pod[p];
        for (int i = 0; i < g_w.nk; i++) {
            kart_t *k = &g_w.k[i];
            float dx = wrapx(pd->x - k->x), dy = pd->y - k->y, dz = pd->z - k->z;
            if (dx * dx + dy * dy + dz * dz < 3.8f * 3.8f) {
                g_w.pod_t[p] = 3.f;
                if (g_w.state == RS_RACE && !k->done)
                    items_give(i);
                break;
            }
        }
    }
    /* the magnet: pulled toward the kart ahead, which is held back a little */
    for (int i = 0; i < g_w.nk; i++) {
        kart_t *k = &g_w.k[i];
        if (k->magnet_t <= 0)
            continue;
        int t = kart_ahead(i, 160.f);
        if (t < 0)
            continue;
        kart_t *q = &g_w.k[t];
        float d[3] = { wrapx(q->x - k->x), q->y - k->y, q->z - k->z };
        float n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 0.01f;
        for (int a = 0; a < 3; a++)
            k->kv[a] += d[a] / n * 20.f * dt;
        if (q->shield_t <= 0 && q->phase_t <= 0)
            q->v -= q->v * 0.22f * dt;
    }
    /* things in the air */
    for (int n = 0; n < MAX_OBJ; n++) {
        obj_t *o = &g_w.obj[n];
        if (!o->on)
            continue;
        o->life -= dt;
        if (o->life <= 0) {
            o->on = 0;
            continue;
        }
        if (o->type == OB_SEEKER && o->target < g_w.nk) {
            const kart_t *q = &g_w.k[o->target];
            float d[3] = { wrapx(q->x - o->p[0]), q->y - o->p[1], q->z - o->p[2] };
            float dn = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 0.01f;
            float sp = sqrtf(o->v[0] * o->v[0] + o->v[1] * o->v[1] + o->v[2] * o->v[2]);
            sp = fminf(sp + 30.f * dt, q->v + 40.f);
            float turn = fminf(1.f, 3.f * dt);
            for (int a = 0; a < 3; a++)
                o->v[a] += (d[a] / dn * sp - o->v[a]) * turn;
        }
        if (o->type == OB_SEEKER || o->type == OB_FLARE) {
            for (int a = 0; a < 3; a++)
                o->p[a] += o->v[a] * dt;
            o->p[0] = wrap_pos(o->p[0]);
            env_t env;
            trk_env(o->p[0], &env);
            float lat = trk_lat(o->p[0], o->p[2], NULL);
            float lim = env_lat(&env, o->p[1]) + 1.f;
            if (o->type == OB_SEEKER) {
                /* a seeker slides along the rock and keeps chasing */
                if (fabsf(lat) > lim)
                    o->p[2] = trk_z(o->p[0], lat > 0 ? lim : -lim);
                o->p[1] = clampf(o->p[1], 1.f, env.ymax + 1.f);
            } else if (fabsf(lat) > lim || o->p[1] < 0.3f || o->p[1] > env.ymax + 3.f) {
                o->on = 0;
                continue;
            }
        } else if (o->type == OB_MINE)
            o->p[1] += 0.6f * sinf(o->life * 3.f) * dt;
        /* hits */
        float age = (o->type == OB_MINE ? 25.f : o->type == OB_WELL ? 7.f : o->type == OB_SEEKER ? 5.f : 1.8f) - o->life;
        for (int i = 0; i < g_w.nk && o->on; i++) {
            kart_t *k = &g_w.k[i];
            if (i == o->owner && age < (o->type == OB_WELL ? 1.5f : 0.6f))
                continue;
            float d[3] = { wrapx(o->p[0] - k->x), o->p[1] - k->y, o->p[2] - k->z };
            float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            if (o->type == OB_WELL) {
                if (dd < 15.f * 15.f && k->phase_t <= 0) {
                    float dn = sqrtf(dd) + 0.01f, pull = 34.f * (1.f - dn / 15.f);
                    for (int a = 0; a < 3; a++)
                        k->kv[a] += d[a] / dn * pull * dt;
                    k->v -= k->v * 0.7f * dt;
                    if (dd < 4.f * 4.f && k->wall_t <= 0) {
                        k->wall_t = 0.5f;
                        ev_push(EV_WELL, i, o->owner, 0);
                    }
                }
                continue;
            }
            float r = o->type == OB_MINE ? 3.2f : o->type == OB_SEEKER ? 2.6f : 2.2f;
            if (dd < r * r && (o->type != OB_MINE || age > 0.5f)) {
                if (o->type == OB_MINE)
                    kart_stall(k, i, 1.3f);
                else
                    kart_hit(k, i, o->owner, o->type == OB_SEEKER ? 1.1f : 0.8f);
                o->on = 0;
            }
        }
    }
}
