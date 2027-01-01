/*
 * Dustline HD: a rally stage against the clock, drawn by the GPU at 640 x 480 or more. A fork of Dustline (giltal/ESP32_P4_3D_Engine,
 * game/dustline, 1.3.1).
 *
 * How the car drives, the courses and the times are the original's:
 *   sim.c     course, trees and rocks to hit, the car, pace notes      game.c   rules, records, ghost, saved race, controls
 * What is drawn and heard is new:
 *   gl.c      shaders, buffers, the scene's picture                    geo.c    builds models out of rounded shapes
 *   tex.c     every picture, made when the game starts                 car.c    the car and its paint
 *   models.c  gantry, spectators, bales, stones, plants                world.c  hills, road, light and shade, forest, water
 *   fx.c      dust, stones, snow, light, tyre marks                    render.c camera, car, scene
 *   ui.c      texts, race display, menus                               audio.c  engine, tyres, effects, music
 *   main.c    states, menus, the frame loop
 * The original's world is flat. Here it has hills, for the eye only: every height comes from ground_h(x, z), the car drives as on flat ground.
 */
#pragma once

#include "papp/papp.h"

#include <GLES2/gl2.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define W 640                                          /* what everything is laid out in; how many points are drawn is g_size's */
#define H 480
#define PI_F 3.14159265f
#define PI2  6.2831853f
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define DEG (180.f / PI_F)
#define RAD (PI_F / 180.f)

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float stepf(float a, float b, float v) { float t = clampf((v - a) / (b - a), 0, 1); return t * t * (3.f - 2.f * t); }
static inline float wrapf(float a) { while (a > PI_F) a -= PI2; while (a < -PI_F) a += PI2; return a; }
float frand(void);

/* ── sim.c ──────────────────────────────────────────────────────────────── */
enum { SURF_TARMAC, SURF_DIRT, SURF_GRAVEL, SURF_VERGE, SURF_GRASS, SURF_SNOW, SURF_ICE, SURF_SAND, SURF_HARD };
#define NSURF 9
extern const char *const surf_name[];
typedef struct { float x, z; uint8_t surf; } ctrl_t;
enum { HILLS_ROLLING, HILLS_MOUNTAINS, HILLS_MESAS };
enum { FLORA_FOREST, FLORA_SNOW, FLORA_DESERT };
typedef struct {
    const char *name, *file, *offroad;      /* file: "" = the first stage's file names */
    const ctrl_t *ctrl;
    int nctrl;
    float lake_x, lake_z, lake_rx, lake_rz;
    uint32_t water[2], shore;
    uint32_t sky[2], ground[2], far[2], near[2];
    uint32_t ev_ground[2], ev_far[2], ev_near[2];
    uint32_t tarmac_verge, offroad_dust;
    uint8_t hills, flora;
    float trees, rocks;                     /* tree density, the share of rocks */
} stage_t;
extern const stage_t k_stage[];
#define NSTAGES 3
extern int g_stage;
extern const stage_t *g_st;

#define STEP       2.f
#define MAX_SAMP   1800
#define CHUNK      16                    /* samples per chunk (32 m) */
#define MAX_CHUNKS (MAX_SAMP / CHUNK + 1)
#define VERGE_W    1.4f
typedef struct {
    float x, z;          /* centre */
    float tx, tz;        /* unit tangent */
    float hw;            /* half width of the road */
    float curv;          /* 1/radius, + = turning right */
    uint8_t surf;
} samp_t;
extern samp_t g_tr[MAX_SAMP];
extern int    g_ns;                       /* samples on the loop */
extern float  g_track_len, g_bx0, g_bz0, g_bx1, g_bz1;
void  build_track(void);
void  samp_right(const samp_t *s, float *rx, float *rz);
int   nearest_sample(float x, float z, int hint, int span);
float lateral(int k, float x, float z);
enum { OBJ_PINE, OBJ_BIRCH, OBJ_ROCK, OBJ_POST, OBJ_PILLAR, OBJ_HAY, OBJ_FAN, OBJ_BUSH };
typedef struct { float x, z, r, s, rot; uint8_t kind, chunk; } prop_t;
#define MAX_PROPS 2200
extern prop_t g_prop[MAX_PROPS];
extern int    g_nprops;
bool  place_props(void);
void  free_props(void);
float road_gap(float x, float z);
float lake_dist(float x, float z, float margin);

#define CAR_M      1150.f
#define CAR_I      1700.f
#define CAR_A      1.15f        /* CG to the front axle */
#define CAR_B      1.35f        /* CG to the rear axle */
#define CAR_CF     52000.f      /* cornering stiffness, N/rad */
#define CAR_CR     58000.f
#define CAR_POWER  125000.f     /* W */
#define CAR_FMAX   10500.f      /* the most the engine pushes, N */
#define CAR_DRAG   0.42f        /* air: N per (m/s)^2 */
#define CAR_BRAKE  13000.f
#define CAR_STEER  0.55f        /* full lock, rad */
#define STEER_SPEED 0.065f      /* lock lost with speed: lock = CAR_STEER / (1 + speed * this) */
#define STEER_RATE  3.5f        /* the wheels turn at most this many full locks a second */
#define CAR_R      1.25f        /* collision radius */
#define GRAV       9.81f
typedef struct {
    float x, z, h;              /* position, heading (rad) */
    float vx, vz, r;            /* world velocity, yaw rate */
    float steer;                /* front wheel angle */
    float vf, vl;               /* body-frame velocity (for effects) */
    float slip;                 /* how much it slides, 0.. */
    float pf, pr;               /* last step's side forces (traction control, ABS) */
    float spin;                 /* wheel turn, degrees */
    float roll, pitch;          /* body lean, for looks */
    float ax_s, ay_s;           /* smoothed accelerations */
    int   gear;
    float rpm;
    int   idx;                  /* nearest track sample */
    float fsat;                 /* how far the front tyres are past their grip, 0.. (wheel force feedback) */
    uint8_t surf;
} car_t;
typedef struct {
    float steer;                /* -1..1, + = right */
    float gas, brake, rev;      /* 0..1; rev = reverse (brakes while still rolling forward) */
    bool  hand, reset;
} drive_t;
extern car_t g_car;
extern const float gear_kmh[], surf_mu[];
uint8_t car_surface(const car_t *c);
void  car_step(car_t *c, const drive_t *in, float dt);
float car_collide(car_t *c);
void  car_place(car_t *c, int k, float back);
typedef struct {
    int start, len;             /* samples */
    int8_t dir;                 /* +1 right, -1 left */
    uint8_t grade;              /* 1..6, 0 = hairpin */
    bool lng;
} note_t;
#define MAX_NOTES 48
extern note_t g_note[MAX_NOTES];
extern int g_nnotes;
void make_notes(void);
int  note_now(int *into);

/* ── game.c ─────────────────────────────────────────────────────────────── */
enum { ST_TITLE, ST_COUNT, ST_RACE, ST_FINISH };
#define RACE_LAPS 3                        /* race records count only for this length (laps N = testing) */
enum { CTRL_PAD, CTRL_TWIN, CTRL_WHEEL, NCTRL_MODES };
extern const char *const ctrl_name[NCTRL_MODES];
extern const int k_wheel_rot[4];
#define NWHEEL_ROT 4
extern int   g_state, g_laps, g_lap, g_ctrl, g_wheel_rot, g_save_lap, g_cam;
extern float g_state_t, g_t, g_race_t, g_lap_t, g_lap_times[9], g_best_lap, g_best_race, g_wrong_t, g_msg_t, g_shake, g_cam_h, g_last_lap_t, g_split_t, g_ghost_t, g_delta, g_delta_t, g_hit_t, g_hit_v;
extern float g_gas_show, g_brake_show, g_steer_show, g_slide;
extern bool  g_rev_show, g_hand_held, g_new_lap_rec, g_new_race_rec, g_auto, g_auto_rec, g_show_fps, g_evening, g_swap_trig, g_notes_on, g_ghost_on;
extern const char *g_msg;
extern uint32_t s_prev_btn;
typedef struct { int16_t x, z, h; } gpose_t;             /* the ghost, a place every tenth of a second */
typedef struct { bool start, pause; drive_t d; } actions_t;
void note(const char *msg);
void settings_io(bool save);
void records_io(bool save);
void ghost_io(bool save);
void save_peek(void);
bool save_race(void);
bool load_race(void);
void stage_files(void);                    /* the stage's records, ghost and saved race */
bool ghost_pose(float t, float *x, float *z, float *h);
void race_reset(void);
void new_race(void);
actions_t read_input(float dt);
void update(const actions_t *act, float dt);
void wheel_set_mode(bool on);
void wheel_ffb_off(void);
void wheel_ffb(float dt);
void pad_rumble_off(void);
void pad_rumble(float dt);

/* ── gl.c ───────────────────────────────────────────────────────────────── */
typedef struct { float m[16]; } m4;                    /* columns first, as OpenGL has them */
m4   m4_id(void);
m4   m4_mul(const m4 *a, const m4 *b);                 /* b acts first */
m4   m4_move(float x, float y, float z);
m4   m4_scale(float x, float y, float z);
m4   m4_rot(int axis, float rad);                      /* 0 x, 1 y, 2 z */
m4   m4_basis(const float pos[3], const float f[3], const float u[3]);      /* a thing at pos, its nose along f, its roof along u */
void m4_apply(const m4 *m, const float v[3], float o[3]);
uint32_t mix_rgb(uint32_t a, uint32_t b, float t);
uint32_t shade_rgb(uint32_t c, float k);
static inline void rgbf(uint32_t c, float o[3]) { o[0] = (float)(c >> 16 & 255) / 255.f; o[1] = (float)(c >> 8 & 255) / 255.f; o[2] = (float)(c & 255) / 255.f; }

typedef struct { float p[3]; int8_t n[4]; uint8_t c[4], m[4]; float t[2]; } mv_t;     /* a model's corner; n[3]: open to the sky; m: shine, light of its own, painted (uses the picture) */
typedef struct { float p[3]; int8_t n[4]; uint8_t c[4]; float t[2]; } wv_t;            /* ground and road; c[3]: cover (road's end) or, for plants, how much it sways */
typedef struct { float p[3], t[2]; uint8_t c[4]; } fv_t;                               /* effects and texts: colours times alpha; alpha 0 = adds light */
typedef struct { GLuint vb, ib; int ni; } mesh_t;
enum { PR_ROAD, PR_ROADFAR, PR_GROUND, PR_GROUNDFAR, PR_CARD, PR_MODEL, PR_GLOW, PR_TEX, PR_WATER, PR_SKY, PR_SHADOW, PR_POST, PR_COUNT };
enum { U_VP, U_M, U_CAM, U_SUN, U_SUNC, U_SKY, U_GND, U_LMAP, U_SCALE, U_FOG, U_FOGC, U_EMIS, U_TINT, U_VIS, U_TIME, U_ALPHA, U_DIRT, U_T0, U_T1, U_T2, U_T3, U_MORPH, U_COUNT };
extern GLint g_u[PR_COUNT][U_COUNT];
typedef struct { short w, h; const char *name; } size_wh_t; enum { NSIZES = 6 }; extern const size_wh_t k_size[NSIZES]; extern int g_size, g_nsizes;      /* the chosen one, -1 = none yet; how many this board offers */
bool gl_open(void);
void gl_size(void);                        /* g_size may have changed: only between two pictures */
void gl_scene(bool on);                                /* on: what follows is drawn smoothed, into a picture; off: that picture to the screen */
void gl_shadow(bool on);                               /* on: what follows is drawn into the car's shadow picture */
GLuint gl_shadow_tex(void);
void gl_close(void);
bool gl_show(void);                                    /* false: the app is to end */
void gl_use(int prog);
#define UN(p, u) g_u[p][u]
mesh_t gl_mesh(const void *v, size_t vbytes, const uint16_t *ix, int ni);
void gl_mesh_free(mesh_t *m);
void gl_draw_model(const mesh_t *m);                   /* mv_t */
void gl_draw_world(const mesh_t *m);                   /* wv_t */
void gl_fx(const fv_t *v, int nquads);                 /* four corners each */
enum { TX_RGB, TX_RGBA, TX_LA };
GLuint gl_tex(int kind, int w, int h, const uint8_t *px, bool repeat, bool mips);
GLuint gl_cube(int n, uint8_t *const face[6]);
void gl_bind(int unit, GLenum kind, GLuint tex);
extern int g_tris, g_calls, g_samples, g_by[PR_COUNT], g_off, g_swap, g_try; extern bool g_cull, g_hud; extern int g_aniso, g_an_now;      /* pictures made to be seen at a low angle: how low (1, 2, 4), one digit each for the road's colours, its relief, the land */      /* g_off: programs left out (1 << PR_*), to measure */

/* ── geo.c: shapes. Normals point away from each shape's middle, or from `inside`. ── */
typedef void (*paint_t)(const float p[3], float u, float v);      /* calls g_mat() by the place on the shape (before its transform) */
typedef void (*uv_t)(const float p[3], const float n[3], float t[2]);      /* where on the picture */
void g_begin(void);
void g_xf(const m4 *m);                                /* NULL = none */
void g_mat(uint32_t rgb, float shine, float glow);
void g_paint(paint_t f);                               /* for the shapes that follow; NULL = the last g_mat */
void g_skin(uv_t f);                                   /* the shapes that follow are painted with the model's picture; NULL = plain */
void g_grid(int nu, int nv, const float *pts, const float *inside);       /* (nu + 1) x (nv + 1) points; ends that meet are joined */
typedef struct { float x, y, w, up, dn, e; } stn_t;    /* one cross-section along x: middle height, half width, half heights, 2 = round .. 6 = box */
void g_loft(const stn_t *s, int n, int sub, int seg, bool cap0, bool cap1);
void g_lathe(const float (*pr)[2], int n, int seg, int axis, bool smooth);     /* (along, radius); axis 0 x, 1 y */
void g_sq(float x, float y, float z, float rx, float ry, float rz, float e1, float e2, int nu, int nv);      /* 1 = ball, 0.2 = rounded box */
void g_tube(const float (*p)[3], int n, float r0, float r1, int seg);
void g_ring(float R, float r, int nu, int nv, int axis);
void g_slab(const float (*p)[2], int n, float y0, float y1, float bevel);     /* outline (x, z) */
void g_plate(const float (*p)[2], int n, float z0, float z1, float bevel);    /* outline (x, y) */
mesh_t g_end(void);
extern float g_min;                                    /* shapes smaller than this are left out */
extern float g_lod;                                    /* how finely shapes are cut: 1 = as asked */
int  g_count(void);                                    /* triangles in the last g_end() */

/* ── tex.c ──────────────────────────────────────────────────────────────── */
enum { T_FONT, T_FX, T_LOGO, T_WATER, T_CAR, T_WHITE, T_BANNER, T_FIXED,
       T_GROUND_A = T_FIXED, T_GROUND_D, T_CARDS, T_SKY, T_LIGHT, T_ROAD0, T_COUNT = T_ROAD0 + 2 * NSURF };      /* T_ROAD0 + 2 * surface: colours with cover, relief */
extern GLuint g_tex[T_COUNT], g_env;
enum { FX_GLOW, FX_SPARK, FX_SMOKE, FX_HALO, FX_STREAK, FX_STAR, FX_SMOKE2, FX_STONE, FX_FLAKE, FX_SOLID, FX_BEAM, FX_ARROW, FX_RING, FX_BLOB, FX_LEAF, FX_RAY };
void fx_cell(int k, float uv[4]);
enum { CD_TREE_A, CD_TREE_B, CD_TOP, CD_BIRCH_A, CD_BIRCH_B, CD_BUSH, CD_GRASS, CD_GRASS2, CD_COUNT };
void card_cell(int k, float uv[4]);                    /* where a plant is in T_CARDS */
void tex_fixed(void);
void tex_stage(void);                                  /* for g_st and g_evening */
void tex_free(void);
void par_for(int n, void (*f)(int i, void *ctx), void *ctx);       /* on all cores */
float noise2(float x, float y, int px, int py, uint32_t seed);     /* -1..1, repeats every px, py */
float fbm2(float x, float y, int px, int py, int oct, uint32_t seed);
extern float g_sun[3];                                 /* where the sun is, length 1 */
typedef struct { float sun[3], sky[3], gnd[3], fog[3]; float dens, lin; } look_t;
extern look_t g_look;
uint32_t sky_rgb(float az, float el, bool fine);       /* what is seen that way, beyond the hills */

/* ── car.c, models.c ────────────────────────────────────────────────────── */
extern mesh_t g_m_car[3], g_m_wheel[2], g_m_gantry, g_m_fan[2][2][6];      /* the car and its wheels: 0 = the finest */
void car_make(void);
void car_paint_px(uint8_t *px, int n);                 /* the car's picture, n x n, RGBA; A = gloss */
void models_make(void);
void gantry_make(void);                                /* for the stage: its road has its own width */
void models_free(void);
#define WHEEL_R 0.33f
#define WHEEL_Z 0.79f
extern const float k_lamp[4][3], k_head[2][3], k_tail[2][3], k_pipe[3];

/* ── world.c ────────────────────────────────────────────────────────────── */
bool  world_build(void);                               /* meshes and light for g_st */
void  world_free(void);
float ground_h(float x, float z);
void  ground_n(float x, float z, float n[3]);
float top_h(float x, float z, int k);                  /* what a wheel stands on near sample k: ground or road */
float sun_at(float x, float z);                        /* 0 in the shade .. 1 */
void  world_draw(const m4 *vp, const float cam[3], float heading, float t);
void  sky_draw(const m4 *vp, const float cam[3]);
void  world_things(const m4 *vp, const float cam[3], float heading, float t);      /* gantry, bales, people */
void  light_at(float x, float z);                      /* for PR_MODEL: sun or shade */
void  model_put(const mesh_t *m, const m4 *at);

/* ── fx.c ───────────────────────────────────────────────────────────────── */
void fx_begin(const float cam[3], const float right[3], const float up[3], const float fwd[3]);
void fx_bill(float x, float y, float z, float r, int cell, uint32_t rgb, float k, float add);      /* faces the camera; k: strength; add 1 = light, 0 = matter */
void fx_line(const float a[3], const float b[3], float w, int cell, uint32_t rgb, float k);
void fx_quad(const float p[4][3], int cell, uint32_t rgb, float k, float add);
void fx_flush(const m4 *vp);
void part_reset(void);
void part_add(float x, float y, float z, float vx, float vy, float vz, float life, float r0, float r1, int cell, uint32_t c0, uint32_t c1, float k, float grav);
void part_step(float dt);
void part_draw(void);
void mark_reset(void);
void mark_add(int wheel, float x, float z, float k, bool loose);           /* a tyre's place now; k: how dark */
void mark_draw(const m4 *vp, const float cam[3]);
float frnd(void);                                      /* 0..1, for looks only */

/* ── render.c ───────────────────────────────────────────────────────────── */
void render_look(void);
void render_reset(void);
void render_step(float dt);                            /* dust, stones, marks, camera */
void render_scene(float t);
extern float g_far;                       /* how far things are drawn, 1 = all the way: less when the board does not keep up (main.c) */
extern bool g_icon; extern float g_angle;                /* for pictures of the car: from where, degrees from its nose */

/* ── ui.c ───────────────────────────────────────────────────────────────── */
void ui_begin(void);
extern float g_wide;            /* how much wider than 4:3 the picture is: 1, or 1.333 at 16:9. The display stays 640 x 480, in the middle of it */
void gl_whole(void);             /* draw over the whole picture */
static inline float ui_edge(void) { return W * 0.5f * (g_wide - 1); }      /* how far the picture goes on beyond 0 and W */
void ui_side(int s);             /* what follows belongs to the left (-1) or right (1) edge of the picture, or to its middle */
void ui_end(void);
void ui_rect(float x, float y, float w, float h, uint32_t rgb, float a);
void ui_grad(float x, float y, float w, float h, uint32_t rgb, float a0, float a1);        /* alpha from left to right */
void ui_skew(float x, float y, float w, float h, float dx, uint32_t rgb, float a);
void ui_cell(float x, float y, float w, float h, int cell, uint32_t rgb, float a, float add);
float ui_text(float x, float y, float size, const char *s, uint32_t rgb, float a, int align, bool slant);     /* align -1 0 1; returns the width */
float ui_width(float size, const char *s);
void ui_font_atlas(uint8_t *la, int w, int h);         /* for tex.c: luminance and alpha */
void ui_logo(uint8_t *rgba, int w, int h);
float ui_letter(const char *s, float x, float y);      /* cover of a text's letters at x, y (its height is 1), for painting */
void fmt_time(char *out, int n, float t);
void ui_map_make(void);
void ui_hud(const actions_t *act, float fps, int ms);
void ui_title(float t);
void ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t);
void ui_finish(void);

/* ── audio.c ────────────────────────────────────────────────────────────── */
enum { WAVE_SQUARE, WAVE_TRI, WAVE_NOISE, WAVE_BOOM };
void sfx(float f0, float f1, int ms, int wave, float vol);
void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms);
bool audio_start(void);
void audio_stop(void);
void audio_car(float rpm, float gas, float skid, float grit, float wind, bool loud);
void audio_scene(int what);                            /* 0 title and menus, 1 race, 2 paused */
void audio_pop(void);                                  /* the exhaust, off the gas */
extern bool g_sound_on, g_music_on; extern float g_pop;
