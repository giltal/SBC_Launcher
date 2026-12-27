/*
 * Gorgewing HD: a fork of Gorgewing (giltal/ESP32_P4_3D_Engine, game/gorgewing, 1.1.1) for boards with a GPU.
 *
 * The game is the original's: canyon.c (the canyon's shape, arches, spires) and sim.c (flight, weapons, enemies, the computer's pilot).
 * What is drawn and heard is new:
 *   gl.c      shaders, textures, buffers        geo.c     builds models out of rounded shapes
 *   tex.c     every picture, made when the game starts     models.c  jets, helicopters, launchers, balloons
 *   world.c   the canyon's meshes               fx.c      fire, smoke, sparks, lights
 *   render.c  camera and scene                  ui.c      texts, display, menus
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

/* ── canyon.c ───────────────────────────────────────────────────────────── */
#define LOOP_L   6144.f                 /* the canyon repeats every LOOP_L metres along x */
#define CH_LEN   32.f
#define NCH      192
#define LEAN     0.22f                  /* the walls lean out this much per metre of height */
#define RIM      70.f
#define CEIL     55.f                   /* the highest the jet flies */
#define JET_HALF 3.4f                   /* how close the jet's centre gets to a wall */
#define JET_R    2.6f                   /* the jet's radius against things in the air */
#define ARCH_T   7.f
typedef struct { float x, z, nx, nz, hw; int chunk; } arch_t;
typedef struct { float x, z, r, h; int chunk; } pillar_t;
#define MAX_ARCH 12
#define MAX_PIL  64
extern arch_t   g_arch[MAX_ARCH];
extern pillar_t g_pil[MAX_PIL];
extern int      g_narch, g_npil;
static inline float wrapx(float dx) { return dx - LOOP_L * floorf(dx / LOOP_L + 0.5f); }
static inline float wrap_pos(float x) { return x - LOOP_L * floorf(x / LOOP_L); }
static inline float arch_yb(float u) { return 19.f + 13.f * (1.f - u * u); }      /* an arch's underside and top at u = lat / span */
static inline float arch_yt(float u) { return 39.f + 4.f * (1.f - u * u); }
static inline float arch_span(float hw) { return hw + 30.f * LEAN; }
void  canyon(float x, float *zc, float *hw, float *nx, float *nz);
float canyon_dir(float x);              /* its direction at x, like a heading */
float z_of(float x, float lat);         /* a point lat metres across the canyon (right = +), at x: its z */
float lat_of(float x, float z, float *hw);
static inline float wall_lim(float hw, float y) { return hw + y * LEAN - JET_HALF; }      /* how far from the middle the jet may be at height y */
void  place_features(void);

/* ── sim.c ──────────────────────────────────────────────────────────────── */
#define V_MIN     38.f                  /* m/s at no throttle */
#define V_MAX     105.f                 /* at full throttle */
#define YAW_MAX   1.25f                 /* rad/s */
#define PITCH_MAX 0.45f                 /* rad */
#define MSL_MAX   9
#define START_MSL 6
typedef struct {
    float x, y, z, h, p, roll, yr, v, thr;
    float fuel, hull, invul, gun_t, wall_t;
    int   lives, msl, gun_side;
    bool  alive;
} jet_t;
enum { ST_TITLE, ST_PLAY, ST_DOWN, ST_OVER };
enum { E_TURRET, E_SAM, E_DRONE, E_HELI, E_JET, E_MINE, E_BLIMP, E_FUEL, E_EMSL, NE_TYPES };
typedef struct {
    uint8_t  type, on, mode, burst;
    int8_t   side;                      /* turrets: -1 left wall, +1 right wall, 0 on the floor */
    uint16_t serial;
    float x, y, z, lat, blat, by;
    float vx, vy, vz;
    float hp, t, fire, ph, aim_h, aim_p, hit_t;
} ent_t;
typedef struct { float p[3], v[3], life; float dmg; } shot_t;          /* enemy shells */
typedef struct { float p[3], v[3], life; } bullet_t;                   /* the jet's cannon */
typedef struct { float p[3], v[3], life, smoke; int target; uint16_t serial; } missile_t;
typedef struct { float p[3]; float t; int val; } popup_t;
#define MAX_ENT  72
#define MAX_SHOT 48
#define MAX_BUL  40
#define MAX_MSL  4
#define MAX_POP  6
extern jet_t     g_jet;
extern ent_t     g_ent[MAX_ENT];
extern shot_t    g_shot[MAX_SHOT];
extern bullet_t  g_bul[MAX_BUL];
extern missile_t g_msl[MAX_MSL];
extern popup_t   g_pop[MAX_POP];
extern const float k_erad[NE_TYPES];
extern int   g_lock, g_state, g_score, g_hi, g_best_dist, g_sector;
extern float g_state_t, g_t, g_dist, g_spawn_x, g_fuel_x, g_msg_t, g_hurt_t, g_shake;
extern bool  g_new_hi, g_over_fuel, g_auto, g_god;
extern char  g_msg[40];
extern uint32_t g_msg_col;
typedef struct { float sx, sy, dthr, thr_set; bool gun, msl, start, pause; } input_t;
void jet_fwd(float out[3]);
void reset_jet(float x);
void new_game(void);
void update(input_t *in, float dt);
/* what the game tells the others */
void records_io(bool save);
void rumble(int strong, int weak, int ms);
void look_boom(const float p[3], float size);
void look_sparks(float x, float y, float z, int n);
void look_smoke(const float p[3], bool enemy);
void look_fuel(const float p[3]);       /* a fuel balloon bursts */
void look_shot(const float p[3], bool jet);      /* fire at a gun's mouth */

/* ── audio.c ────────────────────────────────────────────────────────────── */
enum { WAVE_SQUARE, WAVE_TRI, WAVE_NOISE, WAVE_BOOM };
bool audio_start(void);
void audio_stop(void);
void sfx(float f0, float f1, int ms, int wave, float vol);
void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms);
void audio_engine(float f, float vol, float roar);
extern bool g_sound_on;
