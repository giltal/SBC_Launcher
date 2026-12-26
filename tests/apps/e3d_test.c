/* The e3d engine's picture by the GPU (sdk/e3d/e3d_gl.c) beside the engine's own by the CPU.
 *   e3d_test [zoom] [folder]    compares scenes; writes both pictures there as .ppm
 *   e3d_test speed <zoom> [s]   a full scene, frames per second */
#include "papp/papp.h"
#include "e3d.h"
#include "e3d_sprite.h"
#include "../../sdk/e3d/e3d_gl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PAPP_MANIFEST(.id = "test.e3d", .name = "3D engine test", .version = PAPP_APP_VERSION, .flags = PAPP_MF_HIDDEN);

typedef struct e3d_soft soft_t;                /* the engine's own calls, see soft_names.h */
soft_t *e3d_soft_create(int, int, int); void e3d_soft_destroy(soft_t *); void e3d_soft_begin(soft_t *, uint16_t *, int); void e3d_soft_draw(soft_t *, const e3d_object *); void e3d_soft_draw_light(soft_t *); void e3d_soft_end(soft_t *);
e3d_camera *e3d_soft_cam(soft_t *); e3d_light *e3d_soft_light_get(soft_t *); e3d_params *e3d_soft_params_get(soft_t *); void e3d_soft_set_quality(soft_t *, e3d_quality_t); void e3d_soft_set_background_rows(soft_t *, e3d_row_fn, void *);
void e3d_soft_set_focal(soft_t *, float); void e3d_soft_set_render_scale(soft_t *, int);

enum { W = 400, H = 240, VX = 40, VW = 320 };
static papp_surface_t *g_surf; static e3d_t *g_e; static soft_t *g_s; static uint16_t *g_a, *g_b, *g_c; static int g_failed; static const char *g_dir;
static e3d_mesh *m_floor, *m_ball, *m_box, *m_open;
static void check(const char *what, bool ok, const char *more) { printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what, *more ? ": " : "", more); fflush(stdout); g_failed += !ok; }

static e3d_mesh *box(float x, float y, float z, bool open)
{
	static const uint16_t f[12][3] = { { 0, 1, 3 }, { 0, 3, 2 }, { 4, 6, 7 }, { 4, 7, 5 }, { 0, 4, 5 }, { 0, 5, 1 }, { 2, 3, 7 }, { 2, 7, 6 }, { 1, 5, 7 }, { 1, 7, 3 }, { 0, 2, 6 }, { 0, 6, 4 } };
	static const uint8_t c[6][3] = { { 230, 60, 50 }, { 60, 200, 80 }, { 70, 110, 240 }, { 240, 220, 60 }, { 220, 90, 220 }, { 90, 220, 230 } };
	int n = open ? 10 : 12; e3d_mesh *m = e3d_mesh_create(8, n);
	for (int i = 0; i < 8; i++) { m->pos[i][0] = i & 1 ? x : -x; m->pos[i][1] = i & 2 ? y : -y; m->pos[i][2] = i & 4 ? z : -z; }
	for (int i = 0; i < n; i++) { for (int k = 0; k < 3; k++) m->tris[i].v[k] = f[i][k]; m->tris[i].r = c[i / 2][0]; m->tris[i].g = c[i / 2][1]; m->tris[i].b = c[i / 2][2]; }
	e3d_mesh_finish(m, 40); return m;
}
static void sky(uint16_t *row, int y, int w, void *ctx) { (void)ctx; for (int x = 0; x < w; x++) row[x] = (uint16_t)((y * 20 / H) << 11 | (x * 40 / w) << 5 | 20); }

typedef struct { const char *name; uint32_t flags; float fog; bool keep, sky, fast, glow, shadow; float cam[6], light[3]; int32_t color; float worst; } scene_t;
/*  name                        flags                   fog  keep   sky    fast   glow   shadow   x    y     z    head  pitch tilt    light              colour   percent of the picture that may differ */
static const scene_t k_scene[] = {
	{ "smooth, with shadows",       0,                      0, false, false, false, false, true,  { -20, 130, 10, 5, -14, 0 }, { 300, 420, -150 }, -1, 0.1f },
	{ "flat",                       E3D_FLAT,               0, false, true,  false, false, true,  { 0, 160, 0, -4, -16, 12 },  { 500, 380, 260 }, -1, 0.1f },
	{ "colours as they are",        E3D_UNLIT,              0, false, true,  false, false, false, { 60, 90, 0, 0, -8, -30 },   { 300, 400, 0 }, -1, 0.1f },
	{ "one colour, fog",            0,                 .0016f, false, true,  false, false, true,  { -20, 130, 10, 5, -14, 0 }, { 300, 420, -150 }, 0x40C0A0, 0.1f },
	{ "fog, but not on the sky",    0,                 .0016f, true,  true,  false, false, true,  { -20, 130, 10, 5, -14, 5 }, { 300, 420, -150 }, -1, 0.1f },
	{ "fast mode",                  0,                 .0016f, false, false, true,  false, true,  { -20, 130, 10, 5, -14, 0 }, { 300, 420, -150 }, -1, 0.1f },
	{ "glow",                       0,                      0, false, true,  false, true,  true,  { -20, 130, 10, 5, -4, 0 },  { 700, 220, 60 }, -1, 0.1f },
	{ "both sides",                 E3D_DOUBLE_SIDED,       0, false, false, false, false, true,  { 120, 60, -40, 10, -4, 0 }, { 300, 420, -150 }, -1, 0.1f },
	{ "from below, close",          0,                      0, false, true,  false, false, true,  { 330, -60, 20, 8, 12, 0 },  { 300, 420, -150 }, -1, 0.1f },
	{ "a light among the objects",  0,                      0, false, false, false, false, true,  { -20, 190, 10, 5, -20, 0 }, { 420, 95, 20 }, -1, 0.1f },
	{ "edges",                      E3D_WIRE,               0, false, true,  false, false, false, { -20, 130, 10, 5, -14, 0 }, { 300, 420, -150 }, -1, 2.0f },
};
static void turn(e3d_object *o, const e3d_mesh *m, float x, float y, float z, float ax, float ay, float az, float sx, float sy, float sz)
{
	e3d_mat r; e3d_object_init(o, m); e3d_move(&o->m, x, y, z); e3d_rotate(&r, ax, ay, az); e3d_mul(&o->m, &r); e3d_scale(&r, sx, sy, sz); e3d_mul(&o->m, &r);
}
static int objects(e3d_object *o, const scene_t *s)
{
	int n = 0; e3d_object_init(&o[n], m_floor); o[n++].flags = E3D_FLOOR;
	turn(&o[n++], m_ball, 420, 80, -110, 0, 30, 0, 1, 1, 1); turn(&o[n++], m_ball, 600, 120, 130, 20, 0, 0, 1.6f, .7f, 1);
	turn(&o[n++], m_box, 380, 60, 60, 25, 35, 10, 1, 1, 1); turn(&o[n++], m_box, 520, 10, -10, 0, 20, 0, 1, 1, -1); turn(&o[n++], m_open, 460, 150, -20, 40, 100, 60, 1.2f, 1.2f, 1.2f);
	for (int i = 1; i < n; i++) { o[i].flags = s->flags; o[i].color = s->color; }
	return n;
}
static void setup(e3d_camera *c, e3d_light *l, e3d_params *p, const scene_t *s)
{
	*c = (e3d_camera){ { s->cam[0], s->cam[1], s->cam[2] }, s->cam[3], s->cam[4], s->cam[5] }; *l = (e3d_light){ { s->light[0], s->light[1], s->light[2] }, 255, 245, 220 };
	p->ambient = .3f; p->diffuse = .7f; p->specular = .6f; p->shininess = 24; p->shadows = s->shadow; p->shadow_y = 1; p->shadow_dark = .45f; p->fog_density = s->fog; p->fog_rgb565 = 0x9CF3; p->clear_rgb565 = 0x1105; p->fog_keep_bg = s->keep;
}
static void draw_gpu(const scene_t *s)
{
	e3d_object o[8]; int n = objects(o, s); setup(e3d_cam(g_e), e3d_light_get(g_e), e3d_params_get(g_e), s); e3d_set_background_rows(g_e, s->sky ? sky : NULL, NULL); e3d_set_quality(g_e, s->fast);
	for (int i = 0; i < W * H; i++) g_a[i] = 0;
	e3d_begin(g_e, g_a + VX, W); for (int i = 0; i < n; i++) e3d_draw(g_e, &o[i]); if (s->glow) e3d_draw_light(g_e); e3d_end(g_e);
}
static void draw_cpu(const scene_t *s)
{
	e3d_object o[8]; int n = objects(o, s); setup(e3d_soft_cam(g_s), e3d_soft_light_get(g_s), e3d_soft_params_get(g_s), s); e3d_soft_set_background_rows(g_s, s->sky ? sky : NULL, NULL); e3d_soft_set_quality(g_s, s->fast); e3d_soft_set_render_scale(g_s, 100);
	for (int i = 0; i < W * H; i++) g_c[i] = 0;
	e3d_soft_begin(g_s, g_c + VX, W); for (int i = 0; i < n; i++) e3d_soft_draw(g_s, &o[i]); if (s->glow) e3d_soft_draw_light(g_s); e3d_soft_end(g_s);
}
static void save(const char *kind, int k, const uint16_t *p)
{
	char n[300]; if (!g_dir) return;
	snprintf(n, sizeof n, "%s/%02d-%s.ppm", g_dir, k, kind); FILE *f = fopen(n, "wb"); if (!f) return;
	fprintf(f, "P6 %d %d 255\n", W, H); for (int i = 0; i < W * H; i++) { uint8_t c[3] = { p[i] >> 11 << 3, (p[i] >> 5 & 63) << 2, (p[i] & 31) << 3 }; fwrite(c, 1, 3, f); } fclose(f);
}
static int apart(uint16_t a, uint16_t b) { int r = abs((a >> 11) - (b >> 11)), g = abs((a >> 5 & 63) - (b >> 5 & 63)) / 2, c = abs((a & 31) - (b & 31)); return r > g ? r > c ? r : c : g > c ? g : c; }
/* a pixel is wrong if nothing within one pixel of it in the other picture is about its colour (so edges may move by one) */
static float wrong(const uint16_t *a, const uint16_t *b, float *mean)
{
	int bad = 0; long sum = 0;
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		int best = 99; sum += apart(a[y * W + x], b[y * W + x]);
		for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { int u = x + i, v = y + j; if (u < 0 || v < 0 || u >= W || v >= H) continue; int d = apart(a[y * W + x], b[v * W + u]); if (d < best) best = d; }
		bad += best > 2;
	}
	*mean = (float)sum / (W * H); return 100.f * bad / (W * H);
}
static void compare(void)
{
	for (int k = 0; k < (int)(sizeof k_scene / sizeof *k_scene); k++) {
		const scene_t *s = &k_scene[k]; float m1, m2; char t[120];
		draw_gpu(s); int r = e3d_gl_shot(g_surf, g_a, g_b); draw_cpu(s); float x = wrong(g_b, g_c, &m1), y = wrong(g_c, g_b, &m2); if (y > x) x = y;
		snprintf(t, sizeof t, "%.2f%% differ, %.2f of 32 steps on average", x, m1); check(s->name, r == PAPP_E_OK && x <= s->worst && m1 < 0.8f, t); save("gpu", k, g_b); save("cpu", k, g_c);
	}
}
static void overlay(void)                      /* what games draw into the picture after e3d_end */
{
	const scene_t *s = &k_scene[1]; int bad = 0; static uint16_t px[8 * 4]; static uint8_t al[8 * 4];
	draw_gpu(s); e3d_gl_shot(g_surf, g_a, g_b); memcpy(g_c, g_b, 2 * W * H);           /* the scene alone */
	draw_gpu(s); for (int y = 10; y < 30; y++) for (int x = 60; x < 160; x++) g_a[y * W + x] = 0xFD20;
	for (int y = 100; y < 140; y++) for (int x = 60; x < 200; x++) { uint16_t c = g_a[y * W + x]; g_a[y * W + x] = (uint16_t)(((c >> 2) & 0x39E7) + ((c >> 3) & 0x18E3)); }
	for (int i = 0; i < 32; i++) { px[i] = 0xFFFF; al[i] = i % 8 * 36; }
	e3d_sprite sp = { .w = 8, .h = 4, .format = E3D_SPRITE_RGB565A8, .pixels = px, .alpha = al }; e3d_sprite_draw(g_a, W, W, H, 200, 60, &sp);
	uint16_t *menu = malloc(2 * W * H); for (int i = 0; i < W * H; i++) menu[i] = (uint16_t)(((g_a[i] >> 2) & 0x39E7) + ((g_a[i] >> 3) & 0x18E3)); for (int y = 200; y < 220; y++) for (int x = 100; x < 200; x++) menu[y * W + x] = 0x07E0;
	e3d_gl_shot(g_surf, g_a, g_b); save("overlay", 20, g_b);
	for (int y = 10; y < 30; y++) for (int x = 60; x < 160; x++) bad += g_b[y * W + x] != 0xFD20;
	check("what a game draws over the scene stays as it is", !bad, "");
	bad = 0; for (int y = 101; y < 139; y++) for (int x = 61; x < 199; x++) { uint16_t c = g_c[y * W + x], d = (uint16_t)(((c >> 2) & 0x39E7) + ((c >> 3) & 0x18E3)); bad += apart(d, g_b[y * W + x]) > 2; }
	check("a part that a game darkens is the darker scene", !bad, "");
	bad = 0; for (int i = 0; i < 32; i++) { int at = (60 + i / 8) * W + 200 + i % 8, a = al[i]; uint16_t c = g_c[at]; int r = ((c >> 11) * (255 - a) + 31 * a) / 255; bad += abs(r - (g_b[at] >> 11)) > 2; }
	check("a sprite with soft edges over the scene", !bad, "");
	e3d_gl_shot(g_surf, menu, g_b); save("overlay", 21, g_b);
	bad = 0; for (int y = 160; y < 200; y++) for (int x = 60; x < 300; x++) { uint16_t c = g_c[y * W + x], d = (uint16_t)(((c >> 2) & 0x39E7) + ((c >> 3) & 0x18E3)); bad += apart(d, g_b[y * W + x]) > 2; }
	check("a menu in a picture of its own, over the darkened scene", !bad && g_b[210 * W + 150] == 0x07E0, "");
	for (int i = 0; i < W * H; i++) menu[i] = (uint16_t)(i % W / 13 << 11);
	e3d_gl_shot(g_surf, menu, g_b); bad = 0; for (int i = 0; i < W * H; i++) bad += menu[i] != g_b[i];
	check("a picture without a scene", !bad, ""); free(menu);
	/* a mesh that changes, and one that goes away before it is drawn */
	draw_gpu(s); for (int i = 0; i < m_ball->ntris; i++) { m_ball->tris[i].r = 250; m_ball->tris[i].g = m_ball->tris[i].b = 5; } e3d_mesh_finish(m_ball, 60); draw_gpu(s); e3d_gl_shot(g_surf, g_a, g_b); draw_cpu(s); float m; float x = wrong(g_b, g_c, &m); save("changed", 22, g_b);
	check("a mesh that was changed and finished again", x < 1, "");
	e3d_mesh *old = m_ball; m_ball = e3d_mesh_sphere(50, 180, 61, 60, 160, 230); if (!m_ball) { check("a large mesh", false, "not made"); return; } draw_gpu(&k_scene[0]); e3d_gl_shot(g_surf, g_a, g_b); draw_cpu(&k_scene[0]); x = wrong(g_b, g_c, &m); save("large", 23, g_b); char n[40]; snprintf(n, sizeof n, "%d triangles, %.2f%% differ", m_ball->ntris, x);
	check("a mesh of about the engine's largest size", x < 0.2f && m_ball->ntris > 21000, n); e3d_mesh_free(m_ball); m_ball = old;
	e3d_mesh *t = box(30, 30, 30, false); e3d_object o; e3d_object_init(&o, t); e3d_begin(g_e, g_a, W); e3d_draw(g_e, &o); e3d_end(g_e); e3d_mesh_free(t); check("a mesh freed before its frame is shown", e3d_gl_shot(g_surf, g_a, g_b) == PAPP_E_OK, "");
}
static void speed(int secs)
{
	scene_t s = k_scene[4]; s.glow = true; setup(e3d_cam(g_e), e3d_light_get(g_e), e3d_params_get(g_e), &s); e3d_set_background_rows(g_e, sky, NULL); int n = 0, tris = 0, cpu = 0; int64_t t0 = papp_time_us(), t = t0; double all = 0;
	while ((t = papp_time_us()) - t0 < secs * 1000000ll) {
		float a = (float)(t - t0) * 1e-6f; e3d_begin(g_e, g_a + VX, W); e3d_object o; e3d_object_init(&o, m_floor); o.flags = E3D_FLOOR; e3d_draw(g_e, &o);
		for (int i = 0; i < 48; i++) { turn(&o, i % 3 ? m_box : m_ball, 250 + 90 * (i / 8), 70 + 30 * sinf(a * 2 + i), -210 + 60 * (i % 8), a * 50 + i, a * 70, 0, .6f, .6f, .6f); e3d_draw(g_e, &o); }
		e3d_draw_light(g_e); e3d_end(g_e); e3d_text(g_a, W, W, H, 50, 6, "SPEED", 0xFFFF, 2); e3d_gl_present_ext(g_surf, g_a); n++; tris = e3d_get_stats(g_e)->tris_drawn; all += e3d_get_stats(g_e)->t_raster_us;
	}
	(void)cpu; printf("e3d_test: speed: zoom %d, %d triangles, %.1f fps, %.2f ms of the processor a frame for the GPU\n", e3d_gl_zoom, tris, n * 1e6 / (double)(t - t0), all / n / 1000);
}
int main(int argc, char **argv)
{
	bool sp = argc > 1 && !strcmp(argv[1], "speed"); if (argc > 1 + sp) e3d_gl_zoom = atoi(argv[1 + sp]); if (argc > 2 && !sp) g_dir = argv[2];
	papp_surface_cfg_t cfg = { .width = W, .height = H, .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 1 };
	g_surf = papp_disp_surface_create(&cfg); g_e = e3d_create(VW, H, 2); g_s = e3d_soft_create(VW, H, 2); g_a = malloc(2 * W * H); g_b = calloc(2 * W, H); g_c = calloc(2 * W, H);
	m_floor = e3d_mesh_floor(-200, -900, 2200, 900, 0, 12, 0x707880, 0xA0A8B0); m_ball = e3d_mesh_sphere(50, 20, 12, 230, 120, 60); m_box = box(35, 35, 35, false); m_open = box(30, 45, 15, true);
	if (!g_surf || !g_e || !g_s || !m_floor || !m_ball || !m_box || !m_open || !e3d_gl_on()) { printf("FAIL no GPU surface\ne3d_test: 1 failed\n"); return 1; }
	if (sp) speed(argc > 3 ? atoi(argv[3]) : 4); else { compare(); overlay(); }
	e3d_destroy(g_e); e3d_soft_destroy(g_s); e3d_mesh_free(m_floor); e3d_mesh_free(m_ball); e3d_mesh_free(m_box); e3d_mesh_free(m_open); papp_disp_surface_destroy(g_surf);
	if (!sp) printf("e3d_test: %d failed\n", g_failed);
	return g_failed != 0;
}
