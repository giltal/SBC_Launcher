/* Space Karting HD: what the drawing parts share. */
#pragma once
#include "sk.h"
#include <GLES2/gl2.h>

/* matrices: columns first, as OpenGL has them */
typedef struct { float m[16]; } m4;
m4   m4_id(void);
m4   m4_mul(const m4 *a, const m4 *b);                 /* b acts first */
m4   m4_move(float x, float y, float z);
m4   m4_scale(float x, float y, float z);
m4   m4_rot(int axis, float rad);                      /* 0 x, 1 y, 2 z */
m4   m4_pose(float x, float y, float z, float h, float p, float roll);      /* the game's heading, pitch, roll */
void m4_apply(const m4 *m, const float v[3], float o[3]);
uint32_t mix_rgb(uint32_t a, uint32_t b, float t);
uint32_t shade_rgb(uint32_t c, float k);
static inline void rgbf(uint32_t c, float o[3]) { o[0] = (float)(c >> 16 & 255) / 255.f; o[1] = (float)(c >> 8 & 255) / 255.f; o[2] = (float)(c & 255) / 255.f; }

/* ── gl.c ───────────────────────────────────────────────────────────────── */
typedef struct { float p[3]; int8_t n[4]; uint8_t c[4], m[4]; } mv_t;           /* a model's corner; m: shine, light of its own, stays lit in the shade */
typedef struct { float p[3]; int8_t n[4]; uint8_t c[4]; float t[2]; int16_t q[4]; int8_t qn[4]; uint8_t qc[4]; } wv_t;      /* the canyon's; n[3]: open to the sky, c[3]: sun; q, qn, qc: way (1/256 m), normal and colour in the next coarser fineness */
typedef struct { float p[3], t[2]; uint8_t c[4]; } fv_t;                         /* effects and texts: colours times alpha; alpha 0 = adds light */
typedef struct { GLuint vb, ib; int ni; } mesh_t;
enum { PR_WORLD, PR_MODEL, PR_GLOW, PR_TEX, PR_WATER, PR_SKY, PR_POST, PR_TUNNEL, PR_FAR, PR_COUNT };
enum { U_VP, U_M, U_OFF, U_CAM, U_SUN, U_SUNC, U_SKY, U_GND, U_SCALE, U_FOG, U_FOGC, U_FLOOR, U_EMIS, U_TINT, U_VIS, U_TIME, U_ALPHA, U_T0, U_T1, U_MORPH, U_COUNT };
extern GLint g_u[PR_COUNT][U_COUNT];
bool gl_open(void);
void gl_scene(bool on);                             /* on: what follows is drawn smoothed, into a picture; off: that picture to the screen, with its glow */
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
/* How many points are drawn; everything is laid out in W x H. g_size: the chosen one, -1 = none yet; g_nsizes: how many this board offers; g_try: asked for on the command line */
typedef struct { short w, h; const char *name; } size_wh_t; enum { NSIZES = 6 }; extern const size_wh_t k_size[NSIZES]; extern int g_size, g_nsizes, g_try;
void gl_size(void);                                    /* g_size may have changed: only between two pictures */
int gl_size_of(int lines);                             /* -1: none */
extern int g_tris, g_calls, g_samples; extern bool g_cull, g_hud; extern float g_aniso; extern int g_by[PR_COUNT], g_near, g_fine, g_mid, g_off, g_swap;   /* g_off: programs left out (1 << PR_*), 64 the display, 128 no pixels; to measure */

/* ── geo.c: shapes. Normals point away from each shape's middle, or from `inside`. ── */
typedef void (*paint_t)(const float p[3], float u, float v);      /* calls g_mat() by the place on the shape (before its transform) */
void g_begin(void);
void g_xf(const m4 *m);                                /* NULL = none */
void g_mat(uint32_t rgb, float shine, float glow);
void g_paint(paint_t f);                               /* for the shapes that follow; NULL = the last g_mat */
void g_grid(int nu, int nv, const float *pts, const float *inside);       /* (nu + 1) x (nv + 1) points; ends that meet are joined */
typedef struct { float x, y, w, up, dn, e; } stn_t;    /* one cross-section along x: middle height, half width, half heights, 2 = round .. 6 = box */
void g_loft(const stn_t *s, int n, int sub, int seg, bool cap0, bool cap1);
void g_lathe(const float (*pr)[2], int n, int seg, int axis, bool smooth);     /* (along, radius); axis 0 x, 1 y */
void g_sq(float x, float y, float z, float rx, float ry, float rz, float e1, float e2, int nu, int nv);      /* 1 = ball, 0.2 = rounded box */
void g_tube(const float (*p)[3], int n, float r0, float r1, int seg);
void g_ring(float R, float r, int nu, int nv, int axis);
void g_slab(const float (*p)[2], int n, float y0, float y1, float bevel);     /* outline (x, z) */
void g_plate(const float (*p)[2], int n, float z0, float z1, float bevel);    /* outline (x, y) */
void g_gem(const float (*pr)[2], int n, int seg);      /* a lathe round y with flat faces */
mesh_t g_end(void);
void g_footprint(uint8_t *px, int n, float half);     /* what has been built so far, seen from above */
extern float g_min;                                    /* shapes smaller than this are left out */
extern float g_lod;                                    /* how finely shapes are cut: 1 = as asked */
int  g_count(void);                                    /* triangles in the last g_end() */

/* ── tex.c ──────────────────────────────────────────────────────────────── */
enum { T_FONT, T_FX, T_ICON, T_LOGO, T_WATER, T_FIXED,
       T_ROCK_A = T_FIXED, T_ROCK_D, T_SAND_A, T_SAND_D, T_PANEL_A, T_PANEL_D, T_DECK_A, T_DECK_D, T_SKY, T_COUNT };
extern GLuint g_tex[T_COUNT], g_env[2];                /* g_env: under the sky, in a tunnel */
enum { FX_GLOW, FX_SPARK, FX_SMOKE, FX_HALO, FX_STREAK, FX_STAR, FX_WAVE, FX_CHEVRON, FX_HEX, FX_SOLID, FX_SHADOW0, FX_SHADOW1, FX_SHADOW2, FX_SHADOW3, FX_SWIRL, FX_RAY };
void fx_cell(int k, float uv[4]);
void tex_fixed(void);
void tex_track(void);                                  /* for g_trk */
void tex_free(void);
void par_for(int n, void (*f)(int i, void *ctx), void *ctx);       /* on all cores */
float noise2(float x, float y, int px, int py, uint32_t seed);     /* -1..1, repeats every px, py */
float fbm2(float x, float y, int px, int py, int oct, uint32_t seed);
extern float g_sun[3];                                 /* where the sun is, length 1 */
typedef struct { float sun[3], sky[3], gnd[3], fog[3], emis[3]; float dens; } look_t;
extern look_t g_look;
#define SHN 128
#define SHH 3.4f                                      /* half the side of a kart's shadow, metres */
extern uint8_t g_shadow[MAX_KARTS][SHN * SHN];         /* karts from above, made by models.c before tex_fixed() */
uint32_t sky_rgb(float az, float el, bool fine);        /* what is seen that way, without the canyon */

/* ── models.c ───────────────────────────────────────────────────────────── */
typedef struct { mesh_t body[3], head[2], fan, flame; int tris; } kartm_t;
extern kartm_t g_km[MAX_KARTS];
extern mesh_t g_m_hoop, g_m_hoop2, g_m_gem, g_m_frame, g_m_mine, g_m_seeker, g_m_door, g_m_emit, g_m_vent, g_m_gantry, g_m_ball, g_m_cryst, g_m_pad;
void models_make(void);
void models_free(void);
extern const float k_exhaust[MAX_KARTS][3][4];         /* x y z radius; radius 0 = none */
extern const float k_podpos[MAX_KARTS][2][3];          /* front and back hover pod, right side */

/* ── world.c ────────────────────────────────────────────────────────────── */
bool world_build(void);                                /* meshes for g_trk */
void world_free(void);
float sun_at(float x, float y, float z);               /* 0 in the shade .. 1 */
void world_draw(const m4 *vp, const float cam[3], float heading, float t);
void sky_draw(const m4 *vp, const float cam[3], float turn);
void world_fx(const float cam[3], float heading, float t);
void light_at(float x, float y, float z);               /* for PR_MODEL: sun or shade, open or tunnel */
void model_put(const mesh_t *m, const m4 *at);
void glow_put(const mesh_t *m, const m4 *at, uint32_t rgb, float white, float k);
float tunnel_k(float x);                                /* 0 in the open .. 1 inside */
uint32_t hue_rgb(float h);

/* ── fx.c ───────────────────────────────────────────────────────────────── */
void fx_begin(const float cam[3], const float right[3], const float up[3], const float fwd[3]);
void fx_bill(float x, float y, float z, float r, int cell, uint32_t rgb, float k, float add);      /* faces the camera; k: strength; add 1 = light, 0 = matter */
void fx_line(const float a[3], const float b[3], float w, int cell, uint32_t rgb, float k);
void fx_quad(const float p[4][3], int cell, uint32_t rgb, float k, float add);
void fx_flush(const m4 *vp);
void part_reset(void);
void part_add(float x, float y, float z, float vx, float vy, float vz, float life, float r0, float r1, int cell, uint32_t c0, uint32_t c1, float add, float grav);
void part_step(float dt);
void part_draw(void);
float frnd(void);                                      /* 0..1, for looks only */

/* ── render.c ───────────────────────────────────────────────────────────── */
void render_look(void);
void render_cam_reset(int view);
void render_cam_follow(int view, float dt);
void render_scene(int view, float alpha, float dt);
void render_showroom(int kind, float t, bool lit);
void render_event(const event_t *e, int view);
void render_shake(float k);

/* ── ui.c ───────────────────────────────────────────────────────────────── */
enum { F_S, F_L };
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
void ui_icon(float x, float y, float s, int item, float a);
float ui_text(float x, float y, float size, const char *s, uint32_t rgb, float a, int align, bool slant);     /* align -1 0 1; returns the width */
float ui_width(float size, const char *s);
typedef struct {
    int view; float t, fps; bool show_fps;
    char msg[40]; uint32_t msg_col; float msg_t, msg_t0;
    int ms_draw;
} hud_t;
void hud_race(const hud_t *hu);
void ui_title(float t, const char *rec1, const char *rec2);
void fmt_time(char *out, int n, float t);
const char *place_name(int p);
uint32_t item_rgb(int type);
void ui_font_atlas(uint8_t *la, int w, int h);         /* for tex.c: luminance and alpha */
void ui_logo(uint8_t *rgba, int w, int h);
int  ui_menu(const char *title, const char *const *rows, const char *const *vals, int n, int sel, float t);
void ui_lobby(int *sel, float t, const hud_t *hu);       /* as host, looking for a race, or waiting for its start: net.h */
void ui_results(int human, bool lap_rec, bool race_rec, float t);
extern bool g_music_on;
void audio_scene(bool tunnel, bool race);
