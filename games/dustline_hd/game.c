/* Dustline HD: the rules, times, files, controls.
 * Taken over unchanged from Dustline 1.3.1 (game/dustline/main.c in ESP32_P4_3D_Engine), so that times and driving are the same; only its drawing is left out. */
#include "dl.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

int   g_state, g_laps = RACE_LAPS, g_lap, g_ctrl = -1, g_wheel_rot = 360, g_cam;
float g_state_t, g_t, g_race_t, g_lap_t, g_lap_times[9], g_best_lap, g_best_race, g_wrong_t, g_msg_t, g_shake, g_cam_h, g_last_lap_t, g_split_t, g_hit_t, g_hit_v;
bool  g_new_lap_rec, g_new_race_rec, g_auto, g_auto_rec, g_show_fps, g_evening, g_swap_trig, g_notes_on = true, g_ghost_on = true;
const char *g_msg;
static uint8_t g_cp;                      /* checkpoints passed this lap: bits 0..2 */
static float g_off_t, g_stuck_t;
const char *const ctrl_name[NCTRL_MODES] = { "GAMEPAD", "TWIN STICK", "WHEEL" };
/* FF wheel: lock to lock in degrees (the launcher turns the wheel's own limit to it) */
const int k_wheel_rot[NWHEEL_ROT] = { 270, 360, 540, 900 };
float frand(void) { return (float)rand() / (float)RAND_MAX; }

void note(const char *msg)
{
    g_msg = msg;
    g_msg_t = 2.f;
}

#define DATA_DIR    "/sd/data/dustline_hd"
/* each stage its own records, ghost and saved race; the first stage keeps the old names */
static const char *stage_path(const char *base, const char *ext)
{
    static char buf[64];
    snprintf(buf, sizeof(buf), DATA_DIR "/%s%s.%s", base, g_st->file, ext);
    return buf;
}
#define REC_PATH    stage_path("records", "txt")
#define SAVE_PATH   stage_path("save", "txt")
#define SET_PATH    DATA_DIR "/settings.txt"
static bool onoff(int v) { return v != 0; }
void settings_io(bool save)
{
    if (save) { mkdir("/sd/data", 0777); mkdir(DATA_DIR, 0777); }
    FILE *f = fopen(SET_PATH, save ? "w" : "r");
    if (!f)
        return;
    if (save)
        fprintf(f, "evening=%d\nstage=%d\ncontrols=%d\ntriggers=%d\nwheel=%d\nghost=%d\ncamera=%d\nnotes=%d\nsound=%d\nmusic=%d\nfps=%d\nlines=%d\n", g_evening, g_stage, g_ctrl, g_swap_trig,
                g_wheel_rot, g_ghost_on, g_cam, g_notes_on, g_sound_on, g_music_on, g_show_fps, g_size < 0 ? 0 : k_size[g_size].h);
    else {
        char l[64], k[24];
        int v;
        while (fgets(l, sizeof(l), f)) {
            if (sscanf(l, "%23[a-z]=%d", k, &v) != 2)
                continue;
            if (!strcmp(k, "evening")) g_evening = onoff(v);
            else if (!strcmp(k, "stage") && v >= 0 && v < NSTAGES) { g_stage = v; g_st = &k_stage[v]; }
            else if (!strcmp(k, "controls") && v >= 0 && v < NCTRL_MODES) g_ctrl = v;
            else if (!strcmp(k, "triggers")) g_swap_trig = onoff(v);
            else if (!strcmp(k, "wheel") && v >= 40 && v <= 900) g_wheel_rot = v;
            else if (!strcmp(k, "ghost")) g_ghost_on = onoff(v);
            else if (!strcmp(k, "camera") && v >= 0 && v < 3) g_cam = v;
            else if (!strcmp(k, "notes")) g_notes_on = onoff(v);
            else if (!strcmp(k, "sound")) g_sound_on = onoff(v);
            else if (!strcmp(k, "music")) g_music_on = onoff(v);
            else if (!strcmp(k, "fps")) g_show_fps = onoff(v);
            else if (!strcmp(k, "lines")) { for (int i = 0; i < NSIZES; i++) if (k_size[i].h == v) g_size = i; }
        }
    }
    fclose(f);
}

void records_io(bool save)
{
    if (save && g_auto && !g_auto_rec)
        return;
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(REC_PATH, "w");
        if (f) {
            fprintf(f, "DUSTLINE 1 lap %d race %d\n", (int)(g_best_lap * 1000.f), (int)(g_best_race * 1000.f));
            fclose(f);
        }
    } else {
        FILE *f = fopen(REC_PATH, "r");
        if (f) {
            int l, r;
            if (fscanf(f, "DUSTLINE 1 lap %d race %d", &l, &r) == 2 && l >= 0 && r >= 0) {
                g_best_lap = (float)l / 1000.f;
                g_best_race = (float)r / 1000.f;
            }
            fclose(f);
        }
    }
}

/* ── The ghost: the best lap, driven again in wireframe ──────────────────────
 * The car's place is recorded every GHOST_DT of the lap; a lap that beats the
 * ghost becomes the ghost (on the card when it is a record). Also the times at
 * the three checkpoints, for the splits. */
#define GHOST_DT   0.1f
#define GHOST_MAX  3000                   /* 300 s */
#define GHOST_PATH stage_path("ghost", "bin")
static gpose_t g_rec[GHOST_MAX], g_ghost[GHOST_MAX];
static int     g_nrec, g_nghost;
static bool    g_rec_ok;                  /* this lap was recorded from its start */
float   g_ghost_t;                 /* the ghost's lap time, 0 = none */
static float   g_cp_now[3], g_cp_ghost[3];
float   g_delta, g_delta_t;        /* split against the ghost, shown while g_delta_t > 0 */

void ghost_io(bool save)
{
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(GHOST_PATH, "wb");
        if (!f)
            return;
        int32_t hd[6] = { 0x31474C44, (int32_t)(g_ghost_t * 1000.f), (int32_t)(g_cp_ghost[0] * 1000.f),
                          (int32_t)(g_cp_ghost[1] * 1000.f), (int32_t)(g_cp_ghost[2] * 1000.f), g_nghost };
        fwrite(hd, sizeof(hd), 1, f);
        fwrite(g_ghost, sizeof(gpose_t), (size_t)g_nghost, f);
        fclose(f);
    } else {
        FILE *f = fopen(GHOST_PATH, "rb");
        if (!f)
            return;
        int32_t hd[6];
        if (fread(hd, sizeof(hd), 1, f) == 1 && hd[0] == 0x31474C44 && hd[1] > 0 && hd[5] > 0 && hd[5] <= GHOST_MAX &&
            fread(g_ghost, sizeof(gpose_t), (size_t)hd[5], f) == (size_t)hd[5]) {
            g_ghost_t = (float)hd[1] / 1000.f;
            for (int i = 0; i < 3; i++)
                g_cp_ghost[i] = (float)hd[2 + i] / 1000.f;
            g_nghost = hd[5];
        }
        fclose(f);
    }
}

static void ghost_record(float lap_t)
{
    int n = (int)(lap_t / GHOST_DT) + 1;
    while (g_nrec < n && g_nrec < GHOST_MAX) {
        g_rec[g_nrec].x = (int16_t)clampf(g_car.x * 16.f, -32767, 32767);
        g_rec[g_nrec].z = (int16_t)clampf(g_car.z * 16.f, -32767, 32767);
        g_rec[g_nrec].h = (int16_t)(g_car.h * 10000.f);
        g_nrec++;
    }
}

/* the ghost's place at lap time t; false when it has none */
bool ghost_pose(float t, float *x, float *z, float *h)
{
    if (g_nghost < 2 || t < 0)
        return false;
    float f = t / GHOST_DT;
    int i = (int)f;
    if (i >= g_nghost - 1)
        return false;
    f -= (float)i;
    const gpose_t *a = &g_ghost[i], *b = &g_ghost[i + 1];
    *x = ((float)a->x + ((float)b->x - (float)a->x) * f) / 16.f;
    *z = ((float)a->z + ((float)b->z - (float)a->z) * f) / 16.f;
    float ha = (float)a->h / 10000.f, hb = (float)b->h / 10000.f;
    float dh = fmodf(hb - ha + 3.f * (float)M_PI, 2.f * (float)M_PI) - (float)M_PI;
    *h = ha + dh * f;
    return true;
}

void race_reset(void)
{
    car_place(&g_car, 0, 9.f);
    g_lap = 0;
    g_cp = 0;
    g_race_t = g_lap_t = 0;
    memset(g_lap_times, 0, sizeof(g_lap_times));
    g_new_lap_rec = g_new_race_rec = false;
    g_wrong_t = g_off_t = g_stuck_t = 0;
    g_split_t = 0;
    g_nrec = 0;
    g_rec_ok = true;
    g_delta_t = 0;
    g_cam_h = g_car.h;
}

static void start_count(void)
{
    g_state = ST_COUNT;
    g_state_t = 0;
}

void new_race(void)
{
    race_reset();
    start_count();
}

/* ── Saved race ──────────────────────────────────────────────────────────── */
int g_save_lap = -1;               /* lap of the saved race, -1 = none */

void save_peek(void)
{
    g_save_lap = -1;
    FILE *f = fopen(SAVE_PATH, "r");
    if (!f)
        return;
    int lap;
    if (fscanf(f, "DUSTLINE 1 lap %d", &lap) == 1 && lap >= 0)
        g_save_lap = lap;
    fclose(f);
}

bool save_race(void)
{
    if (g_state != ST_RACE && g_state != ST_COUNT)
        return false;
    mkdir("/sd/data", 0777);
    mkdir(DATA_DIR, 0777);
    FILE *f = fopen(SAVE_PATH, "w");
    if (!f) {
        papp_log("dustline_hd: cannot write %s\n", SAVE_PATH);
        return false;
    }
    const car_t *c = &g_car;
    fprintf(f, "DUSTLINE 1 lap %d laps %d cp %d race %d laptime %d idx %d\n", g_lap, g_laps, g_cp,
            (int)(g_race_t * 1000.f), (int)(g_lap_t * 1000.f), c->idx);
    fprintf(f, "car %d %d %d %d %d %d\n", (int)(c->x * 100.f), (int)(c->z * 100.f), (int)(c->h * 10000.f),
            (int)(c->vx * 100.f), (int)(c->vz * 100.f), (int)(c->r * 10000.f));
    for (int i = 0; i < g_lap && i < 9; i++)
        fprintf(f, "%d\n", (int)(g_lap_times[i] * 1000.f));
    bool ok = fclose(f) == 0;
    if (ok)
        g_save_lap = g_lap;
    papp_log("dustline_hd: %s lap %d, race %.2f s\n", ok ? "saved" : "could not save", g_lap + 1, (double)g_race_t);
    return ok;
}

bool load_race(void)
{
    FILE *f = fopen(SAVE_PATH, "r");
    if (!f)
        return false;
    int lap, laps, cp, rt, lt, idx, x, z, h, vx, vz, r;
    bool ok = fscanf(f, "DUSTLINE 1 lap %d laps %d cp %d race %d laptime %d idx %d", &lap, &laps, &cp, &rt, &lt, &idx) == 6 &&
              fscanf(f, " car %d %d %d %d %d %d", &x, &z, &h, &vx, &vz, &r) == 6 && lap >= 0 && laps >= 1 &&
              laps <= 9 && lap < laps && idx >= 0 && idx < g_ns && rt >= 0 && lt >= 0;
    float times[9] = { 0 };
    for (int i = 0; ok && i < lap; i++) {
        int t;
        ok = fscanf(f, "%d", &t) == 1 && t > 0;
        times[i] = (float)t / 1000.f;
    }
    fclose(f);
    if (!ok) {
        papp_log("dustline_hd: the saved race is damaged\n");
        return false;
    }
    race_reset();
    g_laps = laps;
    g_lap = lap;
    g_cp = (uint8_t)(cp & 7);
    g_race_t = (float)rt / 1000.f;
    g_lap_t = (float)lt / 1000.f;
    memcpy(g_lap_times, times, sizeof(times));
    g_rec_ok = false;                    /* this lap's start was not recorded: no ghost from it */
    car_t *c = &g_car;
    c->x = (float)x / 100.f;
    c->z = (float)z / 100.f;
    c->h = (float)h / 10000.f;
    /* it starts again from a standstill after the countdown */
    c->vx = c->vz = c->r = 0;
    (void)vx;
    (void)vz;
    (void)r;
    c->idx = idx;
    c->surf = car_surface(c);
    if (fabsf(lateral(idx, c->x, c->z)) > g_tr[idx].hw)
        car_place(c, idx, 0);    /* it was saved off the road: back on it */
    g_cam_h = c->h;
    start_count();
    papp_log("dustline_hd: continued at lap %d, race %.2f s\n", lap + 1, (double)g_race_t);
    return true;
}

/* back on the road at the nearest sample, facing the right way */
static void car_recover(void)
{
    int k = g_car.idx;
    float rt = g_race_t;
    (void)rt;
    car_t c = g_car;
    car_place(&g_car, k, 0);
    g_car.gear = 1;
    (void)c;
    g_cam_h = g_car.h;
    sfx(300, 600, 160, WAVE_TRI, 0.12f);
}

/* ── Rules ───────────────────────────────────────────────────────────────── */
static void finish_lap(void)
{
    float lt = g_lap_t;
    if (g_lap < 9)
        g_lap_times[g_lap] = lt;
    g_last_lap_t = lt;
    g_split_t = 3.f;
    bool rec = (!g_auto || g_auto_rec) && (g_best_lap <= 0 || lt < g_best_lap);
    if (rec) {
        g_best_lap = lt;
        g_new_lap_rec = true;
    }
    papp_log("dustline_hd: lap %d %.2f s%s\n", g_lap + 1, (double)lt, rec ? " (best)" : "");
    if (g_ghost_t > 0) {
        g_delta = lt - g_ghost_t;
        g_delta_t = 3.f;
    }
    /* a lap faster than the ghost becomes the ghost; on the card when it is a record */
    if (g_rec_ok && g_nrec > 10 && (g_ghost_t <= 0 || lt < g_ghost_t)) {
        memcpy(g_ghost, g_rec, sizeof(gpose_t) * (size_t)g_nrec);
        g_nghost = g_nrec;
        g_ghost_t = lt;
        memcpy(g_cp_ghost, g_cp_now, sizeof(g_cp_ghost));
        if (rec)
            ghost_io(true);
    }
    g_nrec = 0;
    g_rec_ok = true;
    g_lap++;
    g_lap_t = 0;
    g_cp = 0;
    if (g_lap >= g_laps) {
        g_state = ST_FINISH;
        g_state_t = 0;
        bool rrec = (!g_auto || g_auto_rec) && g_laps == RACE_LAPS && (g_best_race <= 0 || g_race_t < g_best_race);
        if (rrec) {
            g_best_race = g_race_t;
            g_new_race_rec = true;
        }
        papp_log("dustline_hd: finished in %.2f s%s\n", (double)g_race_t, rrec ? " (best)" : "");
        if (g_new_lap_rec || g_new_race_rec)
            records_io(true);
        for (int i = 0; i < 5; i++)
            sfx_at(523.f * (1 + 0.25f * (float)(i % 3)), 523.f * (1 + 0.25f * (float)(i % 3)), 120, WAVE_SQUARE, 0.14f,
                   i * 120);
        /* a race over: the save is spent */
        remove(SAVE_PATH);
        g_save_lap = -1;
    } else {
        sfx_at(880, 880, 90, WAVE_SQUARE, 0.14f, 0);
        sfx_at(1175, 1175, 140, WAVE_SQUARE, 0.14f, 100);
    }
}

/* progress round the course: checkpoints at a quarter, a half, three quarters */
static void track_progress(int prev, int now)
{
    int q = g_ns / 4;
    for (int i = 1; i <= 3; i++) {
        int m = q * i;
        if (prev < m && now >= m && now - prev < 40 && !(g_cp & (1u << (i - 1)))) {
            g_cp |= (uint8_t)(1u << (i - 1));
            g_cp_now[i - 1] = g_lap_t;
            if (g_ghost_t > 0 && g_cp_ghost[i - 1] > 0 && g_state == ST_RACE) {
                g_delta = g_lap_t - g_cp_ghost[i - 1];
                g_delta_t = 2.5f;
            }
        }
    }
    /* over the line: from the last stretch to the first */
    if (prev > g_ns - 40 && now < 40) {
        if (g_cp == 7 && g_state == ST_RACE)
            finish_lap();
    }
}

uint32_t s_prev_btn;
static float s_pad_steer;                 /* pad left/right, ramped */
float g_gas_show, g_brake_show, g_slide;    /* the gas and brake the car gets, for the HUD */
bool g_rev_show;
/* an analog stick: a dead zone, then much gentler round the centre than the roller
   (a stick is short: small movements must stay small), full at the end */
static float stick_curve(int raw)
{
    const float dz = 0.12f;
    float v = clampf((float)raw / 30000.f, -1.f, 1.f), m = fabsf(v);
    if (m <= dz)
        return 0;
    float u = (m - dz) / (1.f - dz);
    u = u * (0.12f + 0.88f * u * u);
    return v < 0 ? -u : u;
}
float g_steer_show;                /* what the steering does, for the HUD */
bool g_hand_held;

actions_t read_input(float dt)
{
    actions_t a = { 0 };
    papp_gamepad_t pad = { 0 };
    uint32_t held = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
    if (g_swap_trig) {
        uint16_t t = pad.lt;
        pad.lt = pad.rt;
        pad.rt = t;
        uint32_t l2 = held & PAPP_BTN_L2, r2 = held & PAPP_BTN_R2;
        held &= ~(PAPP_BTN_L2 | PAPP_BTN_R2);
        if (l2)
            held |= PAPP_BTN_R2;
        if (r2)
            held |= PAPP_BTN_L2;
    }
    uint32_t press = held & ~s_prev_btn;
    s_prev_btn = held;
    if (press & (PAPP_BTN_A | PAPP_BTN_B | PAPP_BTN_R1))
        a.start = true;
    if (press & PAPP_BTN_START)
        a.pause = true;
    if ((press & PAPP_BTN_SELECT) && g_state != ST_TITLE) {
        g_cam = (g_cam + 1) % 3;
        settings_io(true);
    }
    /* gas: the right trigger, or UP; twin sticks: the left stick up from the centre; down past 10% brakes, more the further
       (full brake at 85%), all the way down = reverse. Brake: A / B / L2 (analog when it is) */
    float gas = 0;
    if (pad.rt > 2000)
        gas = fmaxf(gas, (float)pad.rt / 65535.f);
    else if (held & (PAPP_BTN_R2 | PAPP_BTN_UP))
        gas = 1.f;
    if (held & (PAPP_BTN_A | PAPP_BTN_B))
        a.d.brake = 1.f;
    if (pad.lt > 2000)
        a.d.brake = fmaxf(a.d.brake, (float)pad.lt / 65535.f);
    else if (held & PAPP_BTN_L2)
        a.d.brake = 1.f;
    if (g_ctrl == CTRL_TWIN) {
        const float dz = 0.15f;
        float v = clampf(-(float)pad.ly / 30000.f, -1.f, 1.f);   /* +y is down */
        if (v > dz)
            gas = fmaxf(gas, (v - dz) / (1.f - dz));
        else if (v < -0.85f)
            a.d.rev = 1.f;
        else if (v < -0.10f)
            a.d.brake = fmaxf(a.d.brake, (-v - 0.10f) / 0.75f);
    }
    if (held & PAPP_BTN_DOWN)
        a.d.rev = 1.f;
    if (held & (PAPP_BTN_X | PAPP_BTN_R1 | PAPP_BTN_L1))
        a.d.hand = true;
    if (press & PAPP_BTN_Y)
        a.d.reset = true;
    /* pad left/right ramp in over 0.3 s (back to the centre twice as fast); the stick is analog */
    float dig = 0;
    if (held & PAPP_BTN_LEFT) dig -= 1.f;
    if (held & PAPP_BTN_RIGHT) dig += 1.f;
    float ramp = (dig == 0 || dig * s_pad_steer < 0 ? 7.f : 3.5f) * dt;
    s_pad_steer += clampf(dig - s_pad_steer, -ramp, ramp);
    float pad_steer = s_pad_steer;
    /* twin sticks: the right one steers; gamepad: the right stick, or the left */
    int sx = g_ctrl == CTRL_TWIN ? pad.rx : abs(pad.rx) > abs(pad.lx) ? pad.rx : pad.lx;
    if (dig == 0 && (sx > 3600 || sx < -3600))
        pad_steer = stick_curve(sx);

    a.d.steer = pad_steer;
    if (g_ctrl == CTRL_WHEEL) {
        /* a wheel: absolute and linear, the turned wheel is the steering (no curve, a hair of dead zone) */
        float v = clampf((float)pad.lx / 32767.f, -1.f, 1.f);
        const float dz = 0.005f;
        a.d.steer = fabsf(v) < dz ? 0 : (v - copysignf(dz, v)) / (1.f - dz);
    }

    /* braking or reversing takes the gas off */
    a.d.gas = (a.d.brake > 0 || a.d.rev > 0) ? 0.f : gas;
    return a;
}

/* the computer drives: pure pursuit of a point ahead on the centre line, with the yaw rate that
   needs; slows for the tightest bend in the next 90 m */
static void auto_drive(drive_t *d)
{
    const car_t *c = &g_car;
    float speed = hypotf(c->vx, c->vz);
    int look = 3 + (int)(speed * 0.4f);
    int k = (c->idx + look) % g_ns;
    float dx = g_tr[k].x - c->x, dz = g_tr[k].z - c->z;
    float ld = fmaxf(hypotf(dx, dz), 4.f);
    float err = fmodf(atan2f(dz, dx) - c->h + 3.f * (float)M_PI, 2.f * (float)M_PI) - (float)M_PI;
    float kap = 2.f * sinf(err) / ld;
    float lock = CAR_STEER / (1.f + speed * STEER_SPEED);
    float delta = atanf(kap * (CAR_A + CAR_B)) * (1.f + speed * 0.01f) + 0.08f * (kap * fmaxf(speed, 1.f) - c->r);
    d->steer = clampf(delta / lock, -1.f, 1.f);
    float vmax = 60.f;
    for (int i = 0; i < 45; i += 2) {
        int q = (c->idx + i) % g_ns;
        float cv = fabsf(g_tr[q].curv) + 1e-4f;
        float mu = surf_mu[g_tr[q].surf] * 0.6f;
        float v = sqrtf(mu * GRAV / cv);
        float vb = sqrtf(v * v + 2.f * mu * GRAV * 0.6f * (float)i * STEP);
        if (vb < vmax)
            vmax = vb;
    }
    d->gas = speed < vmax - 1.f ? 1.f : speed < vmax ? 0.4f : 0.f;
    d->brake = speed > vmax + 2.f ? 1.f : 0.f;
    d->rev = 0;
    d->hand = false;
    d->reset = false;
}

static float s_phys_acc;

/* ── Force-feedback wheel ────────────────────────────────────────────────────
 * The centring spring grows with speed and goes light when the front tyres wash out (understeer);
 * in a slide a steady push turns the wheel towards where the car travels (it countersteers by
 * itself if let go); bumps on the loose surfaces and grass, and a kick on an impact. Off (the
 * user's own spring back) on the title screen and in the menus. */
static int32_t s_ff_spring = -2;
static int     s_ff_force = 99999, s_ff_rum = -1;
static float   s_ff_kick, s_ff_kick_dir, s_ff_bump, s_ff_bump_t, s_ff_hit_prev;

void wheel_ffb_off(void)
{
    papp_input_force(0, 0);
    papp_input_spring(0, -1);
    papp_input_rumble(0, 0, 0, 0);
    s_ff_spring = -2;
    s_ff_force = 99999;
    s_ff_rum = -1;
    s_ff_kick = 0;
}

void wheel_set_mode(bool on)
{
    wheel_ffb_off();
    papp_input_wheel_range(0, on ? (uint16_t)g_wheel_rot : 0);
}

void wheel_ffb(float dt)
{
    const car_t *c = &g_car;
    bool live = g_state == ST_RACE || g_state == ST_COUNT || g_state == ST_FINISH;
    if (!live || g_auto) {
        if (s_ff_spring != -1)
            wheel_ffb_off();
        s_ff_spring = -1;
        return;
    }
    float speed = hypotf(c->vx, c->vz), sp = fminf(1.f, speed / 25.f);
    /* spring: 15% standing, 50% at 90 km/h; down to 40% of that with the front sliding */
    float light = fminf(1.f, c->fsat * 1.5f);
    float spring = (0.15f + 0.35f * sp) * (1.f - 0.6f * light);
    /* slide: the angle between heading and travel; + = travelling to the right of the nose */
    float force = 0;
    if (speed > 3.f && c->vf > 0) {
        float beta = atan2f(c->vl, c->vf);
        force += clampf(beta * 1.2f, -0.45f, 0.45f) * fminf(1.f, (speed - 3.f) / 8.f);
    }
    /* bumps: a random push now and then on the rough stuff, more with speed */
    static const float k_rough[NSURF] = { 0, 0.10f, 0.14f, 0.22f, 0.26f, 0.06f, 0, 0.18f, 0.08f };
    float rough = k_rough[c->surf] * fminf(1.f, speed / 15.f);
    s_ff_bump_t -= dt;
    if (s_ff_bump_t <= 0) {
        s_ff_bump_t = 0.06f + frand() * 0.10f;
        s_ff_bump = rough * (frand() * 2.f - 1.f);
    }
    force += s_ff_bump;
    /* an impact: a sharp kick, gone in 0.3 s */
    if (g_hit_t > s_ff_hit_prev + 0.1f) {
        s_ff_kick = fminf(0.8f, 0.25f + g_shake * 0.1f);
        s_ff_kick_dir = frand() < 0.5f ? -1.f : 1.f;
    }
    s_ff_hit_prev = g_hit_t;
    if (s_ff_kick > 0) {
        force += s_ff_kick * s_ff_kick_dir;
        s_ff_kick = fmaxf(0, s_ff_kick - dt * 2.7f);
    }
    int32_t sv = (int32_t)(clampf(spring, 0, 1.f) * 65535.f) & ~0x3FF;      /* steps of 1024: fewer sends */
    int fv = (int)(clampf(force, -1.f, 1.f) * 32767.f) & ~0xFF;
    if (sv != s_ff_spring) {
        papp_input_spring(0, sv);
        s_ff_spring = sv;
    }
    if (fv != s_ff_force) {
        papp_input_force(0, (int16_t)fv);
        s_ff_force = fv;
    }
    /* a buzz off the road (grass and verges), with speed */
    int rum = (c->surf == SURF_GRASS || c->surf == SURF_VERGE) && speed > 4.f ? (int)(fminf(1.f, speed / 20.f) * 9000.f) & ~0x3FF : 0;
    if (rum != s_ff_rum) {
        papp_input_rumble(0, (uint16_t)rum, 0, 0);
        s_ff_rum = rum;
    }
}

/* Gamepad rumble: the heavy motor kicks on an impact; the light one buzzes off the road (grass,
   verges) and a little on the loose stuff and in slides, all with speed. Off in the menus. */
static int s_rum_s = -1, s_rum_w = -1;
static float s_rum_kick, s_rum_hit_prev;

void pad_rumble_off(void)
{
    papp_input_rumble(0, 0, 0, 0);
    s_rum_s = s_rum_w = -1;
    s_rum_kick = 0;
}

void pad_rumble(float dt)
{
    const car_t *c = &g_car;
    bool live = g_state == ST_RACE || g_state == ST_FINISH;
    if (!live || g_auto) {
        if (s_rum_s != 0 || s_rum_w != 0) {
            papp_input_rumble(0, 0, 0, 0);
            s_rum_s = s_rum_w = 0;
        }
        return;
    }
    float speed = hypotf(c->vx, c->vz), sp = fminf(1.f, speed / 20.f);
    if (g_hit_t > s_rum_hit_prev + 0.1f)
        s_rum_kick = fminf(1.f, 0.35f + g_shake * 0.12f);
    s_rum_hit_prev = g_hit_t;
    float heavy = s_rum_kick;
    s_rum_kick = fmaxf(0, s_rum_kick - dt * 3.f);
    static const float k_buzz[NSURF] = { 0, 0.06f, 0.10f, 0.35f, 0.40f, 0.04f, 0, 0.12f, 0.05f };
    float slide = fabsf(c->vl) > 2.f ? fminf(1.f, (fabsf(c->vl) - 2.f) * 0.12f) : 0;
    float light = k_buzz[c->surf] * sp + slide * 0.15f * sp;
    if (c->surf == SURF_GRASS || c->surf == SURF_VERGE)
        heavy = fmaxf(heavy, 0.12f * sp);                  /* a rumble under the light buzz off the road */
    int sv = (int)(fminf(1.f, heavy) * 65535.f) & ~0x7FF, wv = (int)(fminf(1.f, light) * 65535.f) & ~0x7FF;
    if (sv != s_rum_s || wv != s_rum_w) {
        papp_input_rumble(0, (uint16_t)sv, (uint16_t)wv, 0);
        s_rum_s = sv;
        s_rum_w = wv;
    }
}

void update(const actions_t *act, float dt)
{
    g_t += dt;
    g_state_t += dt;
    if (g_shake > 0) g_shake = fmaxf(0, g_shake - dt * 10.f);
    if (g_split_t > 0) g_split_t -= dt;
    if (g_hit_t > 0) g_hit_t -= dt;

    drive_t in = act->d;
    if (g_state == ST_TITLE || g_auto)
        auto_drive(&in);
    if (g_auto && g_state == ST_RACE && act->d.brake > 0) {   /* testing: A/B slows the computer down */
        in.gas = 0;
        in.brake = act->d.brake;
    }
    if (g_state == ST_COUNT) {
        in.gas = in.brake = in.rev = 0;
        in.hand = true;
    }
    if (g_state == ST_FINISH) {
        /* roll to a stop */
        in.gas = 0;
        in.brake = 0.3f;
        in.rev = 0;
        in.hand = false;
    }
    /* brake at a stop (or already rolling back) drives backwards, as in most racing games; gas then
       brakes the reversing car */
    if (g_state == ST_RACE && !g_auto && in.brake > 0 && in.gas <= 0 && g_car.vf < 0.5f) {
        in.rev = fmaxf(in.rev, in.brake);
        in.brake = 0;
    }
    g_hand_held = in.hand;
    g_gas_show = in.gas;
    g_brake_show = in.brake;
    g_rev_show = in.rev > 0;
    if (g_state == ST_COUNT && g_state_t >= 3.f) {
        g_state = ST_RACE;
        g_state_t = 0;
        sfx(1046, 1046, 400, WAVE_SQUARE, 0.18f);
    } else if (g_state == ST_COUNT) {
        int s0 = (int)(g_state_t - dt), s1 = (int)g_state_t;
        if (s1 != s0 || g_state_t - dt <= 0)
            sfx(523, 523, 180, WAVE_SQUARE, 0.16f);
    }
    if (g_state == ST_RACE) {
        g_race_t += dt;
        g_lap_t += dt;
    }

    car_t *c = &g_car;
    if (in.reset && g_state == ST_RACE)
        car_recover();
    g_steer_show = in.steer;

    s_phys_acc += dt;
    const float h = 1.f / 240.f;
    int prev = c->idx;
    float hit = 0;
    while (s_phys_acc >= h) {
        s_phys_acc -= h;
        c->idx = nearest_sample(c->x, c->z, c->idx, 6);
        c->surf = car_surface(c);
        car_step(c, &in, h);
        hit = fmaxf(hit, car_collide(c));
    }
    c->idx = nearest_sample(c->x, c->z, c->idx, 6);
    if (g_state != ST_COUNT)
        track_progress(prev, c->idx);
    if (g_state == ST_RACE)
        ghost_record(g_lap_t);
    if (g_delta_t > 0)
        g_delta_t -= dt;
    if (hit > 3.f && g_hit_t <= 0) {
        g_hit_t = 0.25f;
        g_hit_v = hit;
        g_shake = fminf(6.f, hit * 0.3f);
        sfx(240, 50, 520, WAVE_BOOM, fminf(0.8f, 0.25f + hit * 0.04f));
        sfx(1800, 300, 260, WAVE_NOISE, fminf(0.3f, 0.06f + hit * 0.02f));
    }

    /* looks: body lean, gears and revs */
    float speed = hypotf(c->vx, c->vz);
    c->roll += (clampf(-c->ay_s * 0.55f, -5.f, 5.f) - c->roll) * fminf(1.f, dt * 6.f);
    c->pitch += (clampf(c->ax_s * 0.35f, -3.f, 3.f) - c->pitch) * fminf(1.f, dt * 6.f);
    float kmh = fabsf(c->vf) * 3.6f;
    if (c->gear < 5 && kmh > gear_kmh[c->gear] * 0.97f) {
        c->gear++;
    } else if (c->gear > 1 && kmh < gear_kmh[c->gear - 1] * 0.62f)
        c->gear--;
    float lo = c->gear > 1 ? gear_kmh[c->gear - 1] * 0.55f : 0;
    float rpm = 1100.f + 6400.f * clampf((kmh - lo) / (gear_kmh[c->gear] - lo + 1e-3f), 0, 1.f);
    if (in.gas > 0 && (c->slip > 0.6f || kmh < 8.f))
        rpm = fmaxf(rpm, 3500.f + 2500.f * fminf(1.f, c->slip));     /* wheelspin: revs */
    c->rpm += (rpm - c->rpm) * fminf(1.f, dt * 8.f);
    float slide = fabsf(c->vl) > 2.f ? fminf(1.f, (fabsf(c->vl) - 2.f) * 0.12f) : 0;
    g_slide = slide;
    {
        bool loose = c->surf != SURF_TARMAC;
        static float gas_was;
        if (gas_was > 0.6f && in.gas < 0.1f && c->rpm > 5200.f && g_state != ST_TITLE)
            audio_pop();
        gas_was = in.gas;
        audio_car(c->rpm, in.gas, (loose ? 0.04f : 0.18f) * slide, loose ? fminf(0.12f, speed * 0.004f) * (1.f + slide) : 0, speed, g_state != ST_TITLE);
    }

    /* off the course or the wrong way for long: back on the road */
    float off = fabsf(lateral(c->idx, c->x, c->z)) - g_tr[c->idx].hw;
    g_off_t = off > 18.f ? g_off_t + dt : 0;
    {
        static bool was_off;
        if (g_auto && (off > 0.5f) != was_off) {
            was_off = off > 0.5f;
            if (was_off)
                papp_log("dustline_hd: off the road at %d, %.0f km/h, curv %.3f\n", c->idx, (double)(speed * 3.6f),
                         (double)g_tr[c->idx].curv);
        }
    }
    float along = c->vx * g_tr[c->idx].tx + c->vz * g_tr[c->idx].tz;
    g_wrong_t = (along < -4.f && g_state == ST_RACE) ? g_wrong_t + dt : fmaxf(0, g_wrong_t - dt * 2.f);
    g_stuck_t = (speed < 1.f && (in.gas > 0 || in.rev > 0) && off > 0.f) ? g_stuck_t + dt : 0;
    if ((g_off_t > 3.f || g_stuck_t > 4.f) && g_state != ST_FINISH) {
        papp_log("dustline_hd: back on the road at %d (%s)\n", c->idx, g_off_t > 3.f ? "off" : "stuck");
        car_recover();
        g_off_t = g_stuck_t = 0;
        note("BACK ON THE ROAD");
    }
    if (g_state == ST_TITLE && g_state_t > 0 && c->idx == 0 && prev > g_ns - 40)
        g_state_t = 0;

    /* the chase camera: follows the heading, leans towards where the car is going in a slide */
    float vh = atan2f(c->vz, c->vx);
    float target = c->h;
    if (speed > 4.f && c->vf > 0) {
        float dv = fmodf(vh - c->h + 3.f * (float)M_PI, 2.f * (float)M_PI) - (float)M_PI;
        target = c->h + dv * 0.55f;
    }
    float dh = fmodf(target - g_cam_h + 3.f * (float)M_PI, 2.f * (float)M_PI) - (float)M_PI;
    g_cam_h += dh * fminf(1.f, dt * 5.f);
}

/* the stage's records, ghost and saved race */
void stage_files(void)
{
    g_best_lap = g_best_race = 0;
    g_nghost = 0;
    g_ghost_t = 0;
    records_io(false);
    ghost_io(false);
    save_peek();
}
