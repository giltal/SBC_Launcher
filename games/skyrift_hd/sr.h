/*
 * Skyrift HD: anti-gravity racing, drawn by the GPU at 640 x 480 or more. A fork of Skyrift (giltal/ESP32_P4_3D_Engine, game/skyrift).
 *
 * The courses, how the ships fly, the weapons, the computer's pilots, the rules and the times are the original's:
 *   sim.c     courses, pads, ships, weapons, laps, records, saved race, controls
 * What is drawn and heard is new:
 *   gl.c      shaders, buffers, the scene's picture                    geo.c    builds models out of rounded shapes
 *   tex.c     every picture, made when the game starts                 ship.c   the six ships and their paint, rocket, mine
 *   world.c   the track, city, land, water, light and shade            fx.c     sparks, smoke, light, trails
 *   render.c  camera, ships, scene                                     ui.c     texts, race display, menus
 *   audio.c   engine, effects, music                                   main.c   states, menus, the frame loop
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
#define NC(a) ((int)(sizeof(a) / sizeof(a[0])))

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float stepf(float a, float b, float v) { float t = clampf((v - a) / (b - a), 0, 1); return t * t * (3.f - 2.f * t); }
float frand(void);                                     /* the game's own chance */

/* ── sim.c ──────────────────────────────────────────────────────────────── */
enum { CF_TUNNEL = 1 };
typedef struct { float x, z, y, hw; uint8_t fl; } ctrl_t;
typedef struct {
    const char *name, *file;
    const ctrl_t *ctrl;
    int nctrl;
    float charge0, charge1;               /* the recharge lane: from .. to (m along the track) */
    uint32_t neon, neon2;
    bool night;
} track_def_t;
#define NTRACKS 2
extern const track_def_t k_track[NTRACKS];
extern int g_track_i;
extern const track_def_t *g_td;

#define STEP       2.f
#define MAX_SAMP   1400
#define CHUNK      16                    /* samples per chunk (32 m) */
#define MAX_CHUNKS (MAX_SAMP / CHUNK + 1)
#define FLOOR_Y    (-30.f)               /* the ground, far below */
#define WALL_H     1.15f
#define SLAB       0.9f                  /* the track's thickness under the surface */
#define TUN_H      7.0f
typedef struct {
    float p[3];          /* the centre of the surface */
    float t[3], r[3], u[3];   /* tangent, right, up (banked) */
    float hw;            /* half width */
    float curv;          /* 1/radius on the ground plan, + = turning right */
    float bank;          /* radians, + = the right side lower */
    uint8_t fl;
} samp_t;
extern samp_t g_tr[MAX_SAMP];
extern int    g_ns;
extern float  g_len, g_bx0, g_bz0, g_bx1, g_bz1;
typedef struct { float p[3], t[3], r[3], u[3]; float hw, curv, slope; uint8_t fl; } frame_t;
float wrapd(float d);
float wrapu(float u);
void  build_track(void);
void  track_frame(float u, frame_t *f);
void  track_point(float u, float x, float h, float *out);
void  samp_point(int k, float x, float h, float *out);
enum { PAD_BOOST, PAD_WEAPON };
typedef struct { float u, x; uint8_t type; } pad_t;
#define MAX_PADS 64
#define PAD_LEN 6.f
#define PAD_W   3.2f
extern pad_t g_pad[MAX_PADS];
extern int g_npads;
bool in_charge(float u);
void place_pads(void);

#define NSHIPS 6
typedef struct { const char *name; uint32_t prim, sec, stripe; } team_t;
extern const team_t k_team[NSHIPS];
typedef struct { const char *name; float vmax, accel, turn; } class_t;
#define NCLASSES 4
extern const class_t k_class[NCLASSES];
extern int g_class;
extern const class_t *g_cl;
#define AB_TURN   1.15f      /* extra yaw rate of one airbrake, rad/s */
#define SPEED_KMH 5.6f       /* m/s to the km/h on the speedo (it is the future) */
#define SHIP_HALF 1.25f      /* half width, for the walls */
#define HOVER     0.95f
enum { WPN_NONE, WPN_ROCKET, WPN_MINES, WPN_TURBO, WPN_SHIELD, NWPN };
extern const char *const wpn_name[NWPN];
typedef struct {
    /* track space */
    double dist;          /* distance flown since the start line (negative on the grid) */
    float u, x;           /* along (0..L), across */
    float yaw;            /* nose against the track direction, + = right */
    float va, vl;         /* velocity in the track frame */
    float yawrate;
    /* state */
    float energy;
    float boost_t, shield_t, stun_t, turbo_t, hit_t, scrape_t;
    int   weapon;
    int   last_pad;
    float pad_t;
    int   team;
    bool  dead, finished, human;
    float dead_t;
    int   lap;            /* laps completed */
    float lap_start, best_lap, finish_t, last_lap;
    int   place;
    /* controls this step */
    float steer, thrust;
    bool  ab_l, ab_r, fire, absorb;
    /* the computer */
    float skill, line_off, ai_fire_t;
    /* looks */
    float roll, nose, hover_ph, flame;
    float pos[3], fwd[3], up[3], right[3];
} ship_t;
extern ship_t g_ship[NSHIPS];
#define PLAYER (&g_ship[0])
typedef struct { float u, x, v, life; int owner; uint8_t type; } proj_t;
#define MAX_PROJ 24
extern proj_t g_proj[MAX_PROJ];
enum { ST_TITLE, ST_COUNT, ST_RACE, ST_FINISH, ST_RESULTS };
extern int   g_state, g_laps, g_order[NSHIPS], g_watch, g_save_lap, g_team;
extern float g_state_t, g_race_t, g_shake, g_msg_t, g_best_lap_rec, g_best_race_rec, g_rec[NTRACKS][4][2];
extern bool  g_auto, g_show_fps, g_new_lap_rec, g_new_race_rec, g_roller, g_autothrust;
extern char  g_msg[32];
void note(const char *m, float t);
void ship_pose(ship_t *s, float dt);
void fire_weapon(ship_t *s);
void records_io(bool save);
void race_reset(void);
void start_race(void);
void start_attract(void);
typedef struct { bool start, pause, fire, absorb; float steer, thrust; bool ab_l, ab_r; } input_t;
input_t read_input(float dt);
void input_reset(void);                                /* what is held now counts as seen */
void update(const input_t *in, float dt);
void save_peek(void);
bool save_race(void);
bool load_race(void);
bool track_switch(int t);                              /* main.c: another course, with all that belongs to it */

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

typedef struct { float p[3]; int8_t n[4]; uint8_t c[4], m[4]; float t[2]; } mv_t;     /* a model's corner; n[3]: open to the sky; m: shine, light of its own */
typedef struct { float p[3]; int8_t n[4], g[4]; uint8_t c[4]; float t[2]; } wv_t;      /* the world; n[3]: open to the sky; g: which way the picture's x goes, g[3]: lamp light; c: tint, sun */
typedef struct { float p[3], t[2]; uint8_t c[4]; } fv_t;                               /* effects and texts: colours times alpha; alpha 0 = adds light */
typedef struct { GLuint vb, ib; int ni; } mesh_t;
enum { PR_ROAD, PR_ROADFAR, PR_KIT, PR_KITFAR, PR_LAND, PR_MIRROR, PR_MODEL, PR_GLOW, PR_TEX, PR_WATER, PR_SKY, PR_POST, PR_COUNT };
enum { U_VP, U_M, U_CAM, U_SUN, U_SUNC, U_SKY, U_GND, U_LAMP, U_SCALE, U_FOG, U_FOGC, U_EMIS, U_TINT, U_VIS, U_TIME, U_ALPHA, U_MORPH, U_GLOSS, U_T0, U_T1, U_T2, U_T3, U_COUNT };
extern GLint g_u[PR_COUNT][U_COUNT];
/* How many points are drawn; everything is laid out in W x H. g_size: the chosen one, -1 = none yet; g_nsizes: how many this board offers; g_try: asked for on the command line */
typedef struct { short w, h; const char *name; } size_wh_t; enum { NSIZES = 6 }; extern const size_wh_t k_size[NSIZES]; extern int g_size, g_nsizes, g_try;
bool gl_open(void);
void gl_size(void);                                    /* g_size may have changed: only between two pictures */
int  gl_size_of(int lines);                            /* -1: none */
void gl_scene(bool on);                                /* on: what follows is drawn smoothed, into a picture; off: that picture to the screen */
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
extern int g_tris, g_calls, g_samples, g_by[PR_COUNT], g_off, g_swap, g_an_now; extern bool g_cull, g_hud;      /* g_off: programs left out (1 << PR_*), to measure; g_an_now: at how low an angle the next picture is seen (1, 2, 4) */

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
enum { T_FONT, T_FX, T_LOGO, T_WAVE, T_FACE_D, T_TEAM0, T_FIXED = T_TEAM0 + NSHIPS,
       T_ROAD = T_FIXED, T_ROAD_D, T_KIT, T_KIT_D, T_FACE, T_LAND, T_LAND_D, T_SIGN, T_SKY, T_LIGHT, T_COUNT };      /* _D: the relief: slope across and up, brightness, gloss */
extern GLuint g_tex[T_COUNT], g_env[2];                /* what there is to mirror: outside, in a tunnel */
enum { FX_GLOW, FX_SPARK, FX_SMOKE, FX_HALO, FX_STREAK, FX_STAR, FX_SMOKE2, FX_SHADOW, FX_CHEVRON, FX_SOLID, FX_BEAM, FX_CROSS, FX_RING, FX_BLOB, FX_FIRE, FX_TRAIL };
void fx_cell(int k, float uv[4]);
void tex_fixed(void);
void tex_track(void);                                  /* for g_td */
void tex_free(void);
void par_for(int n, void (*f)(int i, void *ctx), void *ctx);       /* on all cores */
float noise2(float x, float y, int px, int py, uint32_t seed);     /* -1..1, repeats every px, py */
float fbm2(float x, float y, int px, int py, int oct, uint32_t seed);
typedef struct { float sun[3], sunc[3], sky[3], gnd[3], fog[3], lamp[3]; float dens, lin; } look_t;
extern look_t g_look;                                  /* the track's light */
void look_set(void);
uint32_t sky_rgb(float az, float el, bool fine);       /* what is seen that way, beyond the city */
/* where things are in T_KIT, across it (0..1); along it 16 m */
#define KIT_WALL0 0.004f                               /* the wall's inner side, from the road up */
#define KIT_WALL1 0.246f
#define KIT_CAP0  0.254f                               /* its top */
#define KIT_CAP1  0.306f
#define KIT_OUT0  0.314f                               /* outer side of wall and slab */
#define KIT_OUT1  0.496f
#define KIT_UND0  0.504f                               /* below */
#define KIT_UND1  0.746f
#define KIT_MET0  0.754f                               /* plain metal for posts */
#define KIT_MET1  0.866f
#define KIT_LIT0  0.880f                               /* a light strip */
#define KIT_LIT1  0.900f
#define KIT_LIT2  0.920f                               /* the second colour's */
#define KIT_LIT3  0.940f
#define KIT_LIT4  0.960f                               /* white */
#define KIT_LIT5  0.980f
#define FACE_M 64.f                                    /* a house front's picture is this large, 16 x 16 windows */
#define NSIGNS 8                                       /* in T_SIGN, 2 x 4 */

/* ── ship.c ─────────────────────────────────────────────────────────────── */
extern mesh_t g_m_ship[NSHIPS][3], g_m_flap[2], g_m_rocket, g_m_mine, g_m_flame, g_m_ball;      /* ships: 0 = the finest */
void models_make(void);
void models_free(void);
void livery_px(int team, uint8_t *px, int n);          /* a ship's picture, n x n, RGBA; A = gloss */
float ship_cover(float x, float z);                    /* a ship from above: inside its outline, in m (negative = outside) */
#define NOZZLE_X (-2.42f)
#define NOZZLE_Y 0.10f
#define NOZZLE_Z 1.34f
#define FLAP_X (-0.55f)
#define FLAP_Y 0.36f

/* ── world.c ────────────────────────────────────────────────────────────── */
bool  world_build(void);                               /* meshes and light for g_td */
void  world_free(void);
float sun_at(const float p[3]);                        /* 0 in the shade .. 1 */
float lamps_at(const float p[3]);                      /* light of the lamps on masts */
float tunnel_k(float u);                               /* 1 inside a tunnel */
void  world_draw(const m4 *vp, const float cam[3], const float fwd[3], float t);
void  world_after(const m4 *vp, const float cam[3], const float fwd[3], float t);      /* water, after all that is solid */
void  world_lights(const float cam[3], float t);       /* halos, pads, beacons: effects, before fx_flush */
void  sky_draw(const m4 *vp, const float cam[3]);
extern int g_view_d;                                   /* m */

/* ── fx.c ───────────────────────────────────────────────────────────────── */
void fx_begin(const float cam[3], const float right[3], const float up[3], const float fwd[3]);
void fx_bill(const float p[3], float r, int cell, uint32_t rgb, float k, float add);      /* faces the camera; k: strength; add 1 = light, 0 = matter */
void fx_line(const float a[3], const float b[3], float w, int cell, uint32_t rgb, float k);
void fx_quad(const float p[4][3], int cell, uint32_t rgb, float k, float add);
void fx_quad2(const float p[4][3], int cell, uint32_t rgb, const float k[4], float add);   /* a strength for each corner */
void fx_flush(const m4 *vp);
void part_reset(void);
void part_add(const float p[3], const float v[3], float life, float r0, float r1, int cell, uint32_t c0, uint32_t c1, float k, float add, float grav);
void part_step(float dt);
void part_draw(void);
float frnd(void);                                      /* 0..1, for looks only: the race does not depend on it */

/* ── render.c ───────────────────────────────────────────────────────────── */
void look_burst(const float p[3], int n, uint32_t rgb, float speed);
void look_cam(const float t[3]);                       /* the camera looks this way at once */
void look_tv(void);                                    /* title: another place beside the track */
void render_reset(void);
void render_step(float dt);                            /* camera, sparks, trails */
void render_scene(float t);
bool screen_at(const float p[3], float *x, float *y);  /* where a place in the world is on the display */
extern float g_far;                                    /* how far things are drawn, 1 = all the way: less when the board does not keep up (main.c) */
extern int g_icon, g_garage; extern float g_angle, g_dist;      /* for pictures of a ship; g_garage: this team's ship is shown, -1 = none */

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
void ui_hud(float fps, int ms, float dt);
void ui_title(float t);
void ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t);

/* ── audio.c ────────────────────────────────────────────────────────────── */
enum { WAVE_SQUARE, WAVE_TRI, WAVE_NOISE, WAVE_SAW };
void sfx(float f0, float f1, int ms, int wave, float vol);
void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms);
bool audio_start(void);
void audio_stop(void);
void audio_ship(float f, float vol, float boost, float wind, float scrape);
void audio_scene(int what);                            /* 0 title and menus, 1 race, 2 paused */
extern bool g_sound_on, g_music_on;
