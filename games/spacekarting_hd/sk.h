/*
 * Space Karting HD: a fork of Space Karting (giltal/ESP32_P4_3D_Engine, game/spacekarting, 1.0.0) for boards with a GPU.
 *
 * The race is the original's, file by file, so that changes can go both ways:
 *   track.c (shape and features), kart.c (flight), items.c, ai.c, sim.c
 * What is drawn and heard is new:
 *   gl.c      shaders, textures, buffers        geo.c     builds models out of rounded shapes
 *   tex.c     every picture, made when the game starts     models.c  karts, drivers, bonuses, gates
 *   world.c   the canyon's meshes               fx.c      sparks, flames, glows
 *   render.c  camera and scene                  ui.c      texts, race display, menus
 *   audio.c   engine, effects, music            main.c    states, input, the frame loop
 */
#pragma once

#include "papp/papp.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define W 640
#define H 480
#define PI_F 3.14159265f
#define PI2  6.2831853f
#define DEG (180.f / PI_F)
#define RAD (PI_F / 180.f)

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float stepf(float a, float b, float v) { float t = clampf((v - a) / (b - a), 0, 1); return t * t * (3.f - 2.f * t); }
static inline float wrapf(float a)
{
    while (a > PI_F)
        a -= PI2;
    while (a < -PI_F)
        a += PI2;
    return a;
}

/* ── track.c ────────────────────────────────────────────────────────────── */
#define LOOP_L   4096.f                 /* one lap; the canyon repeats every LOOP_L metres along x */
#define CH_LEN   32.f
#define NCH      128
#define STA      4.f
#define SEG      8
#define NSTA     (NCH * SEG)
#define LEAN     0.22f                  /* canyon walls lean out this much per metre of height */
#define NROWS    7
#define RIM      64.f
#define CEIL     44.f                   /* the highest a kart flies in the open */
#define FLOOR_Y  1.4f                   /* the lowest (the kart's centre) */
#define TUN_HW   14.f                   /* tunnel: half width, height */
#define TUN_H    19.f
#define KART_HALF 1.6f                  /* a kart's centre this close to a wall touches it */
#define KART_R   1.7f                   /* against other karts and things */

enum { FT_TUNNEL, FT_RINGS, FT_PODS, FT_LASER, FT_DOORS, FT_ARCH, FT_VENT };
typedef struct {
    uint8_t type;
    int16_t c0, n;                      /* tunnel: first chunk, chunks; others: chunk, count */
    float   a, b;                       /* rings: lateral, height; laser: period; vent: lateral */
} feat_t;

typedef struct {
    const char *name;
    float   zc_amp[4], zc_ph[4];
    uint8_t zc_k[4];                    /* whole waves per lap: the loop has no seam */
    float   hw0, hw_amp[2], hw_ph[2];
    uint8_t hw_k[2];
    uint32_t band[6], scree[2], sand[2], river[2];
    uint32_t sky_top, sky_hz, mesa, fog;
    uint32_t tun_wall, tun_floor, tun_glow;
    const feat_t *feats;
    int nfeat;
} track_def_t;

extern const track_def_t k_tracks[];
extern const int k_ntracks;
extern const track_def_t *g_trk;

/* runtime copies of the features, in world units */
typedef struct { float x0, x1; } tunnel_t;
typedef struct { float x, z, lat, y, r; int chunk; } ring_t;
typedef struct { float x, z, lat, y; } pod_t;
typedef struct { float x, z, period, phase; float hw; } laser_t;
typedef struct { float x, z, period, phase; } door_t;
typedef struct { float x, z, nx, nz, hw; int chunk; } arch_t;
typedef struct { float x, z, lat; } vent_t;
#define MAX_TUN  8
#define MAX_RING 48
#define MAX_POD  64
#define MAX_LASER 8
#define MAX_DOOR 8
#define MAX_ARCH 8
#define MAX_VENT 12
#define LASER_YS 3
extern const float k_laser_y[LASER_YS];
typedef struct {
    tunnel_t tun[MAX_TUN];   int ntun;
    ring_t   ring[MAX_RING]; int nring;
    pod_t    pod[MAX_POD];   int npod;
    laser_t  laser[MAX_LASER]; int nlaser;
    door_t   door[MAX_DOOR]; int ndoor;
    arch_t   arch[MAX_ARCH]; int narch;
    vent_t   vent[MAX_VENT]; int nvent;
    uint8_t  chunk_kind[NCH];           /* CK_* */
} track_rt_t;
enum { CK_OPEN, CK_MOUTH, CK_TUBE };
extern track_rt_t g_tr;

static inline float wrapx(float dx) { return dx - LOOP_L * floorf(dx / LOOP_L + 0.5f); }
static inline float wrap_pos(float x) { return x - LOOP_L * floorf(x / LOOP_L); }
void  trk_canyon(float x, float *zc, float *hw, float *nx, float *nz);
float trk_dir(float x);
float trk_z(float x, float lat);
float trk_lat(float x, float z, float *hw);
/* where a kart may fly at x: lateral limit at height y, and the height range */
typedef struct { float ymin, ymax, lat0, lean; int kind; } env_t;   /* kind: 0 open, 1 mouth, 2 tube */
void  trk_env(float x, env_t *e);
static inline float env_lat(const env_t *e, float y) { return e->lat0 + y * e->lean; }
bool  trk_in_tunnel(float x);
float arch_yb(float u);            /* an arch's underside at u = lat / span */
#define ARCH_SPAN(hw) ((hw) + 30.f * LEAN)
/* the laser beam at height index i: on at time t? */
bool  trk_laser_on(const laser_t *l, int i, float t);
/* a door's open gap (lateral half width) at time t */
float trk_door_gap(const door_t *d, float t);

void  trk_set(int track);               /* the features of a track, without anything to draw */
void  trk_bell(float x, float *w, float *lean, float *top);
extern float g_view_d;

/* ── the race world (sim.c, kart.c, items.c) ────────────────────────────── */
#define MAX_KARTS 4
#define MAX_HELD  3
#define TICK_HZ   120
#define TICK_DT   (1.f / TICK_HZ)

/* one driver's controls for one step: 4 bytes, the unit sent over the radio */
enum { KI_GAS = 1, KI_BRAKE = 2, KI_USE = 4, KI_NEXT = 8, KI_PREV = 16, KI_BACK = 32 };
typedef struct {
    int8_t  steer, climb;               /* -127..127: right, up */
    uint8_t btn;                        /* KI_*: GAS / BRAKE held; USE NEXT PREV = pressed this step */
    uint8_t thr;                        /* 0..255 analog gas (0 with KI_GAS = full) */
} kart_input_t;

enum { IT_NONE, IT_SEEKER, IT_MINE, IT_SHIELD, IT_BOOST, IT_MAGNET, IT_FLARES, IT_WELL, IT_PHASE, IT_COUNT };

typedef struct {
    float x, y, z, h, p, roll, yr, v;   /* x in [0, LOOP_L) */
    float kv[3];                        /* knock velocity (bumps, wells), decays */
    float prog;                         /* metres from the start line, laps included */
    float px, py, pz, ph, pp, proll;    /* the pose one step ago (drawing interpolates) */
    float boost_t, spin_t, stall_t, shield_t, phase_t, magnet_t, wall_t, hit_t, ring_t;
    float boost_lv;                     /* the boost's speed, a share of V_MAX */
    float chain_t;                      /* time left to take the next hoop of a row */
    int   rings;                        /* hoops in the current row */
    float trim;                         /* the computer driver's speed trim (rubber band) */
    float lap_start, best_lap, finish_t;
    int   lap, place, kind, ai_lvl;
    uint8_t held[MAX_HELD];
    int   nheld, sel;
    bool  done, human;
    uint8_t last_btn;
} kart_t;

/* things in the air: shots (seekers, flares), mines, gravity wells */
enum { OB_SEEKER, OB_FLARE, OB_MINE, OB_WELL };
typedef struct {
    uint8_t type, owner, target, on;
    float p[3], v[3], life;
} obj_t;
#define MAX_OBJ 32

/* what happened in a step, for sound and messages (the sim never plays anything) */
enum { EV_PICK, EV_USE, EV_HIT, EV_BLOCK, EV_RING, EV_WALL, EV_LAP, EV_FINISH, EV_BUMP, EV_LASER, EV_DOOR, EV_PASS,
       EV_GO, EV_BEEP, EV_STALL, EV_WELL };
typedef struct { uint8_t type, kart, a, b; } event_t;
#define MAX_EV 32

enum { RS_GRID, RS_COUNT, RS_RACE, RS_DONE };
typedef struct { float last_use, held_t; } ai_t;   /* a computer driver's memory (ai.c) */
typedef struct {
    uint32_t tick, rng;
    int   nk, laps, state, track, finished;
    float t, race_t;                    /* time since reset, race clock (from GO) */
    kart_t k[MAX_KARTS];
    obj_t  obj[MAX_OBJ];
    float  pod_t[MAX_POD];              /* > 0: the pod is back in this long */
    ai_t   ai[MAX_KARTS];
    event_t ev[MAX_EV];
    int    nev;
} world_t;
extern world_t g_w;

uint32_t w_rand(void);                  /* the world's generator */
float    w_randf(void);
void     ev_push(int type, int kart, int a, int b);

void sim_reset(int track, int nk, int laps, int human, int human_kind, uint32_t seed);
/* grid slot i gets driver kinds[i]; bit i of humans = a player flies it (else the computer) */
void sim_reset_slots(int track, int nk, int laps, const uint8_t *kinds, unsigned humans, uint32_t seed);
void sim_step(const kart_input_t *in);
float kart_prog_lap(const kart_t *k);   /* 0..1 of the current lap */

/* kart.c */
#define V_COAST  26.f
/* speeds: full gas = 60% of V_MAX; a hoop boosts to 70%, each further hoop in a row (within RING_CHAIN_S
 * of the last) 5% more up to 95%; the ion boost bonus to 100% */
#define V_TOP    78.f
#define V_MAX    (V_TOP / 0.6f)
#define V_BOOST  104.f                  /* turning reference (the yaw rate falls off up to here) */
#define RING_LV0      0.70f
#define RING_LV_STEP  0.05f
#define RING_LV_MAX   0.95f
#define RING_CHAIN_S  3.0f
#define YAW_MAX  1.35f
#define PITCH_MAX 0.42f
typedef struct { const char *name, *kart; uint32_t body, dark, accent, suit, helmet; float accel, top, turn; } driver_def_t;
extern const driver_def_t k_drivers[MAX_KARTS];
void kart_place(kart_t *k, int slot);
void kart_step(kart_t *k, int idx, const kart_input_t *in, float dt);
void kart_collide_all(void);
void kart_pose(const kart_t *k, float alpha, float cam_x, float out[6]);   /* x y z h p roll */
void kart_hit(kart_t *k, int idx, int by, float spin);
void kart_stall(kart_t *k, int idx, float secs);

/* items.c */
typedef struct {
    const char *name;                   /* upper case: the HUD font */
    uint16_t col;                       /* HUD colour */
    int weight[4];                      /* chance per place group: 1st, 2nd, 3rd, 4th */
    void (*use)(int kart, bool back);
} item_def_t;
extern const item_def_t k_items[IT_COUNT];
void items_reset(void);
void items_step(float dt);              /* pods, objects, timed effects */
void items_use(int kart, bool back);
void items_give(int kart);

/* ai.c */
void ai_reset(void);
void ai_think(int kart, kart_input_t *out);
void ai_build_line(void);               /* after trk_build */


/* ── audio.c ────────────────────────────────────────────────────────────── */
enum { WAVE_SQUARE, WAVE_TRI, WAVE_NOISE, WAVE_BOOM };
bool audio_start(void);
void audio_stop(void);
void sfx(float f0, float f1, int ms, int wave, float vol);
void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms);
void audio_engine(float f, float vol, float roar);
extern bool g_sound_on;
