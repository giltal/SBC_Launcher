/* The e3d engine's drawing on the GPU, with OpenGL ES 2.0. It has the same calls as the engine's own e3d_render.c, so games stay
 * as they are; papp_build.py puts it into every app that is built with the engine (docs/E3D.md).
 *
 * e3d_draw() notes the objects of a frame, as before. e3d_end() draws nothing: it closes the notes and fills the game's picture with
 * one odd colour, KEY. The game then draws its texts and menus into that picture. When the game shows it, a thread of our own draws
 * the noted scene with the GPU, several times finer than the game's picture, and lays the picture over it: KEY is clear, and KEY as
 * games darken what is under a menu (some eighths of it) is a dark glass.
 *
 * The scene goes in the engine's order: background, floors (stencil 1), shadows on them (each place once: stencil 2), objects,
 * the light's glow. The formulas are those of e3d_render.c; what differs is in docs/E3D.md. */
#include "papp/papp.h"
#include "papp/gpu.h"
#include "e3d.h"
#include "e3d_sprite.h"
#include "e3d_gl.h"
#include <GLES2/gl2.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct e3d_soft e3d_soft_t;
e3d_soft_t *e3d_soft_create(int, int, int); void e3d_soft_destroy(e3d_soft_t *);
void e3d_soft_set_focal(e3d_soft_t *, float); void e3d_soft_set_background(e3d_soft_t *, const uint16_t *); void e3d_soft_set_background_rows(e3d_soft_t *, e3d_row_fn, void *);
void e3d_soft_begin(e3d_soft_t *, uint16_t *, int); void e3d_soft_draw(e3d_soft_t *, const e3d_object *); void e3d_soft_draw_light(e3d_soft_t *); void e3d_soft_end(e3d_soft_t *);
const e3d_stats *e3d_soft_get_stats(e3d_soft_t *); e3d_camera *e3d_soft_cam(e3d_soft_t *); e3d_light *e3d_soft_light_get(e3d_soft_t *); e3d_params *e3d_soft_params_get(e3d_soft_t *);
void e3d_soft_camera_move(e3d_soft_t *, float, float, float, float, float, float); void e3d_soft_set_render_scale(e3d_soft_t *, int); int e3d_soft_render_scale(const e3d_soft_t *);
void e3d_soft_set_quality(e3d_soft_t *, e3d_quality_t); e3d_quality_t e3d_soft_quality(const e3d_soft_t *);
void e3d_soft_mesh_finish(e3d_mesh *, float); void e3d_soft_mesh_free(e3d_mesh *); void e3d_soft_meshes_free(e3d_mesh *, int);
void e3d_soft_sprite_draw(uint16_t *, int, int, int, int, int, const e3d_sprite *); void e3d_soft_sprite_draw_part(uint16_t *, int, int, int, int, int, const e3d_sprite *, int, int, int, int);

#define NEAR   2.0f                /* as in e3d_render.c */
#define KEY    0xE81Eu             /* red 29, green 0, blue 30: its eighths stay apart from colours that games use */
#define FRAMES 5                   /* being made, being drawn, shown last, and two to spare */

typedef struct { uint16_t *p; uint16_t c; uint32_t rgba; } soft_px_t;        /* a half clear pixel of a sprite over the scene */
typedef struct { const e3d_mesh *mesh; float m[4][4]; uint32_t flags; int32_t color; bool shadow; } job_t;
typedef struct {
	uint16_t *fb; int stride, w, h, x, y; unsigned seq;                  /* the part of the game's picture that is this view */
	e3d_mat view; float focal, eye_y; e3d_light light; e3d_params par; bool fast, glow, floor;
	job_t *job; int njobs, cap; uint16_t *bg; bool has_bg; soft_px_t *sp; int nsp, capsp;
} frame_t;
struct e3d {
	e3d_soft_t *s; int w, h; float focal; const uint16_t *bg; e3d_row_fn bg_fn; void *bg_ctx;
	frame_t *f; e3d_stats st; int64_t t0;
};
typedef struct mesh_gl { struct mesh_gl *next; const e3d_mesh *mesh; const void *pos, *tris; int ntris; GLuint smooth, index, flat, wire; int nsmooth, nflat, nwire; } mesh_gl_t;

int e3d_gl_zoom;
static struct {
	bool on, see, quit; int w, h, zoom, scale, ret; const papp_if_gpu_t *G; papp_gl_t *gl;
	papp_thread_t *th; papp_sem_t *go, *idle, *up; papp_mutex_t *lock, *pick;        /* lock: meshes and what the GPU draws; pick: which frame is whose */
	frame_t f[FRAMES]; frame_t *last, *draw, *made; unsigned seq;                    /* shown last; to draw now, or NULL; the last that e3d_end() closed */
	uint16_t *own_px, *read_to; uint32_t *pix, *lut; int tris, tris_shown, us_draw;
	mesh_gl_t *mesh[256], *dead;
} S;

/* -- meshes on the GPU: made when first drawn -- */

static unsigned slot(const e3d_mesh *m) { return (unsigned)(((uintptr_t)m >> 4) * 2654435761u >> 24) & 255; }
static void drop(mesh_gl_t **q) { mesh_gl_t *g = *q; *q = g->next; g->next = S.dead; S.dead = g; }
static void forget(const e3d_mesh *m)                          /* it changes or goes away: not in use by our thread when this returns */
{
	if (!S.on || !m) return;
	papp_mutex_lock(S.lock);
	for (mesh_gl_t **q = &S.mesh[slot(m)]; *q; q = &(*q)->next) if ((*q)->mesh == m) { drop(q); break; }
	for (int i = 0; i < FRAMES; i++) for (int k = 0; k < S.f[i].njobs; k++) if (S.f[i].job[k].mesh == m) S.f[i].job[k].mesh = NULL;
	papp_mutex_unlock(S.lock);
}
void e3d_mesh_finish(e3d_mesh *m, float crease) { forget(m); e3d_soft_mesh_finish(m, crease); }
void e3d_mesh_free(e3d_mesh *m) { forget(m); e3d_soft_mesh_free(m); }
void e3d_meshes_free(e3d_mesh *m, int n) { for (int i = 0; m && i < n; i++) forget(&m[i]); e3d_soft_meshes_free(m, n); }

typedef struct { float p[3]; int16_t n[4]; uint8_t c[4]; } sv_t;             /* smooth: a corner; those with the same normal and colour are one */
typedef struct { float p[3], mid[3]; int16_t n[4]; uint8_t c[4]; } fv_t;     /* flat: lit at the middle of its triangle */
static void pack_n(int16_t o[4], const float n[3]) { for (int k = 0; k < 3; k++) o[k] = (int16_t)lrintf(n[k] * 32767.f); o[3] = 0; }
static GLuint buffer(GLenum kind, const void *p, size_t n) { GLuint b; glGenBuffers(1, &b); glBindBuffer(kind, b); glBufferData(kind, (GLsizeiptr)n, p, GL_STATIC_DRAW); return b; }
static mesh_gl_t *mesh_of(const e3d_mesh *m)
{
	mesh_gl_t **q = &S.mesh[slot(m)], *g;
	while (*q && (*q)->mesh != m) q = &(*q)->next;
	if (*q && ((*q)->pos != m->pos || (*q)->tris != m->tris || (*q)->ntris != m->ntris)) drop(q);      /* another mesh in the same struct */
	else if (*q) return *q;
	if ((g = calloc(1, sizeof *g))) { g->mesh = m; g->pos = m->pos; g->tris = m->tris; g->ntris = m->ntris; g->next = S.mesh[slot(m)]; S.mesh[slot(m)] = g; }
	return g;
}
static bool make_smooth(mesh_gl_t *g)
{
	const e3d_mesh *m = g->mesh; int nc = m->ntris * 3, n = 0;
	if (g->smooth) return true;
	if (!m->nrm || !m->nnorm || nc > 65535) return false;            /* the engine allows no more triangles than that */
	sv_t *v = malloc(sizeof *v * nc); uint16_t *ix = malloc(sizeof *ix * nc); int *head = malloc(sizeof *head * m->nnorm), *next = malloc(sizeof *next * nc);
	if (v && ix && head && next) {
		for (int i = 0; i < m->nnorm; i++) head[i] = -1;
		for (int i = 0; i < nc; i++) {
			const e3d_tri *t = &m->tris[i / 3]; int u = t->n[i % 3], k = head[u]; const uint8_t c[4] = { t->r, t->g, t->b, 255 };
			while (k >= 0 && memcmp(v[k].c, c, 4)) k = next[k];
			if (k < 0) { k = n++; memcpy(v[k].p, m->pos[t->v[i % 3]], 12); pack_n(v[k].n, m->nrm[u]); memcpy(v[k].c, c, 4); next[k] = head[u]; head[u] = k; }
			ix[i] = (uint16_t)k;
		}
		g->smooth = buffer(GL_ARRAY_BUFFER, v, sizeof *v * n); g->index = buffer(GL_ELEMENT_ARRAY_BUFFER, ix, sizeof *ix * nc); g->nsmooth = nc;
	}
	/* edges for E3D_WIRE: a closed mesh has each twice, once each way */
	if (g->smooth) {
		uint16_t *w = malloc(sizeof *w * nc * 2); int k = 0;
		for (int i = 0; w && i < nc; i++) { const e3d_tri *t = &m->tris[i / 3]; int a = i % 3, b = a == 2 ? 0 : a + 1; if (m->open || t->v[a] < t->v[b]) { w[k++] = ix[i]; w[k++] = ix[i - a + b]; } }
		if (w) { g->wire = buffer(GL_ELEMENT_ARRAY_BUFFER, w, sizeof *w * k); g->nwire = k; }
		free(w);
	}
	free(v); free(ix); free(head); free(next);
	return g->smooth != 0;
}
static bool make_flat(mesh_gl_t *g)
{
	const e3d_mesh *m = g->mesh; int nc = m->ntris * 3;
	if (g->flat) return true;
	fv_t *v = malloc(sizeof *v * nc);
	if (!v) return false;
	for (int i = 0; i < m->ntris; i++) {
		const e3d_tri *t = &m->tris[i]; const float *a = m->pos[t->v[0]], *b = m->pos[t->v[1]], *c = m->pos[t->v[2]];
		float e1[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] }, e2[3] = { c[0] - b[0], c[1] - b[1], c[2] - b[2] };
		float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] }, l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		for (int k = 0; k < 3; k++) n[k] = l > 0 ? n[k] / l : 0;
		for (int k = 0; k < 3; k++) {
			fv_t *o = &v[i * 3 + k]; memcpy(o->p, m->pos[t->v[k]], 12); pack_n(o->n, n); o->c[0] = t->r; o->c[1] = t->g; o->c[2] = t->b; o->c[3] = 255;
			for (int q = 0; q < 3; q++) o->mid[q] = (a[q] + b[q] + c[q]) / 3.f;
		}
	}
	g->flat = buffer(GL_ARRAY_BUFFER, v, sizeof *v * nc); g->nflat = nc; free(v);
	return true;
}

/* -- shaders -- */

static const char k_vs[] =
	"attribute vec3 aP, aL, aN; attribute vec4 aC;\n"
	"uniform mat4 uClip, uView; uniform mat3 uN; uniform vec3 uLight, uLc; uniform vec4 uK, uOver; uniform vec2 uSide; uniform float uFog;\n"
	"varying vec3 vC; varying float vF;\n"
	"void main() {\n"
	"  gl_Position = uClip * vec4(aP, 1.0); vF = uFog * gl_Position.w;\n"
	"  vec3 base = mix(aC.rgb, uOver.rgb, uOver.a);\n"
	"#ifdef LIT\n"
	"  vec3 p = (uView * vec4(aL, 1.0)).xyz, n = normalize(uN * aN + vec3(1e-9)) * uSide.x;\n"
	"  if (uSide.y > 0.5 && dot(n, p) > 0.0) n = -n;\n"
	"  vec3 L = normalize(uLight - p); float d = dot(n, L), s = dot(n, normalize(L - normalize(p)));\n"
	"  float ks = d > 0.0 && s > 0.0 ? pow(s, uK.w) * uK.z : 0.0;\n"
	"  vC = clamp(base * (uK.x + max(d, 0.0) * uK.y * uLc) + ks * uLc, 0.0, 1.0);\n"
	"#else\n"
	"  vC = base;\n"
	"#endif\n"
	"}\n";
static const char k_fs[] =
	"precision mediump float; varying vec3 vC; varying float vF; uniform vec3 uFogC;\n"
	"void main() {\n"
	"#ifdef FOG\n"
	"  gl_FragColor = vec4(mix(uFogC, vC, exp2(-vF)), 1.0);\n"
	"#else\n"
	"  gl_FragColor = vec4(vC, 1.0);\n"
	"#endif\n"
	"}\n";
/* a shadow: what is there times uDark, also under the fog. CUT: triangles with a corner under the floor or over the light have none */
static const char k_vs_shadow[] =
	"attribute vec3 aP; uniform mat4 uClip; uniform vec4 uRow; uniform vec2 uLow; uniform float uFog; varying vec3 vD;\n"
	"void main() { gl_Position = uClip * vec4(aP, 1.0); float h = dot(uRow, vec4(aP, 1.0)); vD = vec3(uFog * gl_Position.w, -h, h < uLow.x && h > uLow.y ? 0.0 : 1.0); }\n";
static const char k_fs_shadow[] =
	"precision mediump float; varying vec3 vD; uniform vec3 uFogC; uniform float uDark;\n"
	"void main() {\n"
	"#ifdef CUT\n"
	"  if (vD.z > 0.0) discard;\n"
	"#endif\n"
	"  gl_FragColor = vec4(uFogC * ((1.0 - exp2(-vD.x / vD.y)) * (1.0 - uDark)), uDark);\n"
	"}\n";
static const char k_vs_quad[] = "attribute vec2 aP; uniform vec4 uAt; uniform float uZ; varying vec2 vT; void main() { vT = aP; gl_Position = vec4(uAt.xy + aP * uAt.zw, uZ, 1.0); }\n";
static const char k_fs_tex[] = "precision mediump float; varying vec2 vT; uniform sampler2D uT; void main() { gl_FragColor = texture2D(uT, vT); }\n";
static const char k_fs_glow[] =
	"precision mediump float; varying vec2 vT; uniform vec3 uLc; uniform float uDark; void main() { vec2 q = vT * 2.0 - 1.0; float d = min(length(q), 1.0); gl_FragColor = vec4((uLc * ((1.0 - d) * (1.0 - d)) + max(0.25 - d, 0.0) * 4.0) * uDark, 1.0); }\n";

enum { A_P, A_L, A_N, A_C };
enum { U_CLIP, U_VIEW, U_N, U_LIGHT, U_LC, U_K, U_OVER, U_SIDE, U_FOG, U_FOGC, U_ROW, U_LOW, U_DARK, U_AT, U_Z, U_T, NU };
static const char *const k_u[NU] = { "uClip", "uView", "uN", "uLight", "uLc", "uK", "uOver", "uSide", "uFog", "uFogC", "uRow", "uLow", "uDark", "uAt", "uZ", "uT" };
enum { P_PLAIN, P_LIT, P_PLAIN_FOG, P_LIT_FOG, P_SHADOW, P_SHADOW_CUT, P_TEX, P_GLOW, NP };
static struct { GLuint p; GLint u[NU]; } P[NP];
static GLuint s_quad, s_tex[3], s_bgtex; static int s_ntex, s_bgw, s_bgh; static GLfloat s_line[2];

static GLuint shader(GLenum kind, const char *def, const char *src)
{
	GLint ok; char log[400]; GLuint h = glCreateShader(kind); const char *s[2] = { def, src };
	glShaderSource(h, 2, s, NULL); glCompileShader(h); glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
	if (!ok) { glGetShaderInfoLog(h, sizeof log, NULL, log); papp_log("e3d: shader: %s\n", log); }
	return h;
}
static bool programs(void)
{
	static const struct { const char *def, *vs, *fs; } k[NP] = { { "", k_vs, k_fs }, { "#define LIT\n", k_vs, k_fs }, { "#define FOG\n", k_vs, k_fs }, { "#define LIT\n#define FOG\n", k_vs, k_fs },
		{ "", k_vs_shadow, k_fs_shadow }, { "#define CUT\n", k_vs_shadow, k_fs_shadow }, { "", k_vs_quad, k_fs_tex }, { "", k_vs_quad, k_fs_glow } };
	for (int i = 0; i < NP; i++) {
		GLuint p = P[i].p = glCreateProgram(), a = shader(GL_VERTEX_SHADER, k[i].def, k[i].vs), b = shader(GL_FRAGMENT_SHADER, k[i].def, k[i].fs); GLint ok;
		glAttachShader(p, a); glAttachShader(p, b); glDeleteShader(a); glDeleteShader(b);
		glBindAttribLocation(p, A_P, "aP"); glBindAttribLocation(p, A_L, "aL"); glBindAttribLocation(p, A_N, "aN"); glBindAttribLocation(p, A_C, "aC");
		glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok);
		if (!ok) { char log[400]; glGetProgramInfoLog(p, sizeof log, NULL, log); papp_log("e3d: program %d: %s\n", i, log); return false; }
		for (int u = 0; u < NU; u++) P[i].u[u] = glGetUniformLocation(p, k_u[u]);
	}
	static const float q[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	s_quad = buffer(GL_ARRAY_BUFFER, q, sizeof q); s_ntex = s_bgw = s_bgh = 0;
	glGenTextures(3, s_tex); glGenTextures(1, &s_bgtex); glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE, s_line);
	for (int i = 0; i < 4; i++) {
		glBindTexture(GL_TEXTURE_2D, i < 3 ? s_tex[i] : s_bgtex); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, i < 3 ? GL_NEAREST : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i < 3 ? GL_NEAREST : GL_LINEAR);
		if (i < 3) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S.w, S.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	}
	glDisable(GL_DITHER);
	return glGetError() == 0;
}

/* -- one frame, on our thread -- */

static void rgb565f(uint16_t c, float o[3]) { o[0] = (c >> 11) / 31.f; o[1] = (c >> 5 & 63) / 63.f; o[2] = (c & 31) / 31.f; }
static void gl_mat(GLint u, const float m[4][4], float k) { float t[16]; for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) t[c * 4 + r] = m[r][c] * k; glUniformMatrix4fv(u, 1, GL_FALSE, t); }
/* view space (x is depth, y up, z right) to the GPU's: what depends on 1/x stays so, as the engine's depth does */
static void clip_of(const frame_t *f, const float v[4][4], float o[4][4])
{
	float kx = 2.f * f->focal / f->w, ky = 2.f * f->focal / f->h;
	for (int c = 0; c < 4; c++) { o[0][c] = v[2][c] * kx; o[1][c] = v[1][c] * ky; o[2][c] = v[0][c] - 2.f * NEAR * v[3][c]; o[3][c] = v[0][c]; }
}
/* cofactors; for glUniformMatrix3fv: columns first. In a mirrored object the corners' normals still point outwards; flat triangles are lit on the
 * side that their corners turn round, as in e3d_render.c */
static void normal_matrix(const float a[4][4], float o[9], bool flat)
{
	float n[3][3];
	for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3; n[i][j] = a[i1][j1] * a[i2][j2] - a[i1][j2] * a[i2][j1]; }
	float det = a[0][0] * n[0][0] + a[0][1] * n[0][1] + a[0][2] * n[0][2], big = 0;
	for (int i = 0; i < 9; i++) big = fmaxf(big, fabsf(n[i / 3][i % 3]));
	float k = (det < 0 && !flat ? -1.f : 1.f) / (big > 0 ? big : 1.f);                  /* near 1: small scales squared would be lost */
	for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o[j * 3 + i] = n[i][j] * k;
}
static bool in_sight(const frame_t *f, const e3d_mat *mv, const e3d_mesh *m, float scale)
{
	float c[3] = { m->center[0], m->center[1], m->center[2] }, r = m->radius * scale; e3d_apply(mv, c);
	float tx = f->w * 0.5f / f->focal, ty = f->h * 0.5f / f->focal, kx = sqrtf(1 + tx * tx), ky = sqrtf(1 + ty * ty);
	return c[0] + r >= NEAR && fabsf(c[2]) - c[0] * tx <= r * kx && fabsf(c[1]) - c[0] * ty <= r * ky;
}
static float scale_of(const float m[4][4]) { float s = 0; for (int j = 0; j < 3; j++) s = fmaxf(s, m[0][j] * m[0][j] + m[1][j] * m[1][j] + m[2][j] * m[2][j]); return sqrtf(s); }
static void attrib(int a, int n, GLenum t, bool norm, int stride, size_t at) { glVertexAttribPointer(a, n, t, norm, stride, (const void *)at); }
static void attribs(bool on) { for (int i = 1; i < 4; i++) if (on) glEnableVertexAttribArray(i); else glDisableVertexAttribArray(i); }
static int s_now;                                              /* the program in use */
static void use(int p) { if (p != s_now) glUseProgram(P[s_now = p].p); }
#define U(x) P[s_now].u[x]
static void quad(float x, float y, float w, float h, float z)
{
	glBindBuffer(GL_ARRAY_BUFFER, s_quad); attribs(false); attrib(A_P, 2, GL_FLOAT, false, 0, 0);
	glUniform4f(U(U_AT), x, y, w, h); glUniform1f(U(U_Z), z); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); attribs(true);
}

typedef struct { bool set[NP]; const mesh_gl_t *g; int how; } state_t;       /* what this frame has told the GPU already */
static void draw_job(const frame_t *f, state_t *st, const job_t *j, float fogk, const float fogc[3])
{
	const e3d_mesh *m = j->mesh; e3d_mat mv = f->view, md; memcpy(md.m, j->m, sizeof md.m); e3d_mul(&mv, &md);
	if (!in_sight(f, &mv, m, scale_of(j->m))) return;
	mesh_gl_t *g = mesh_of(m); bool floor = j->flags & E3D_FLOOR, wire = j->flags & E3D_WIRE, lit = !(j->flags & E3D_UNLIT), two = (j->flags & E3D_DOUBLE_SIDED) || floor;
	bool flat = ((j->flags & E3D_FLAT) || f->fast) && lit && !wire;
	if (!g || !(flat ? make_flat(g) : make_smooth(g))) return;
	int p = (fogk > 0 ? P_PLAIN_FOG : P_PLAIN) + lit; use(p);
	if (!st->set[p]) {
		float l[3] = { f->light.pos[0], f->light.pos[1], f->light.pos[2] }; e3d_apply(&f->view, l);
		glUniform3fv(U(U_LIGHT), 1, l); glUniform3f(U(U_LC), f->light.r / 255.f, f->light.g / 255.f, f->light.b / 255.f);
		glUniform4f(U(U_K), f->par.ambient, f->par.diffuse, f->par.specular, f->par.shininess); glUniform1f(U(U_FOG), fogk); glUniform3fv(U(U_FOGC), 1, fogc); st->set[p] = true;
	}
	int how = flat ? 1 : wire ? 2 : 0;
	if (st->g != g || st->how != how) {
		glBindBuffer(GL_ARRAY_BUFFER, flat ? g->flat : g->smooth); int n = flat ? sizeof(fv_t) : sizeof(sv_t);
		attrib(A_P, 3, GL_FLOAT, false, n, 0); attrib(A_L, 3, GL_FLOAT, false, n, flat ? offsetof(fv_t, mid) : 0);
		attrib(A_N, 3, GL_SHORT, true, n, flat ? offsetof(fv_t, n) : offsetof(sv_t, n)); attrib(A_C, 4, GL_UNSIGNED_BYTE, true, n, flat ? offsetof(fv_t, c) : offsetof(sv_t, c));
		if (!flat) glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, wire ? g->wire : g->index);
		st->g = g; st->how = how;
	}
	float cl[4][4], nm[9]; clip_of(f, mv.m, cl); gl_mat(U(U_CLIP), cl, 1);
	if (lit) { gl_mat(U(U_VIEW), mv.m, 1); normal_matrix(mv.m, nm, flat); glUniformMatrix3fv(U(U_N), 1, GL_FALSE, nm); }
	if (j->color >= 0) glUniform4f(U(U_OVER), (j->color >> 16 & 255) / 255.f, (j->color >> 8 & 255) / 255.f, (j->color & 255) / 255.f, 1); else glUniform4f(U(U_OVER), 0, 0, 0, 0);
	S.tris += m->ntris;
	if (wire) { glUniform2f(U(U_SIDE), 1, 1); glDisable(GL_CULL_FACE); glDepthFunc(GL_LEQUAL); glDrawElements(GL_LINES, g->nwire, GL_UNSIGNED_SHORT, NULL); glEnable(GL_CULL_FACE); glDepthFunc(GL_LESS); return; }
	for (int back = 0; back <= (two ? 1 : 0); back++) {           /* back faces are lit from their own side */
		if (two && !lit) glDisable(GL_CULL_FACE); else glCullFace(back ? GL_FRONT : GL_BACK);
		if (lit) glUniform2f(U(U_SIDE), back ? -1 : 1, 0);
		if (flat) glDrawArrays(GL_TRIANGLES, 0, g->nflat); else glDrawElements(GL_TRIANGLES, g->nsmooth, GL_UNSIGNED_SHORT, NULL);
		if (two && !lit) { glEnable(GL_CULL_FACE); break; }
	}
	glCullFace(GL_BACK);
}
/* the object pressed flat onto the floor, seen from the light: one matrix, as in e3d_render.c */
static void draw_shadow(const frame_t *f, state_t *st, const job_t *j, float fogk, const float fogc[3])
{
	const float *L = f->light.pos, sy = f->par.shadow_y, d = sy - L[1]; const e3d_mesh *m = j->mesh;
	const e3d_mat s = { { { d, L[0], 0, -sy * L[0] }, { 0, sy, 0, -sy * L[1] }, { 0, L[2], d, -sy * L[2] }, { 0, 1, 0, -L[1] } } };
	e3d_mat q = f->view, md; memcpy(md.m, j->m, sizeof md.m); e3d_mul(&q, &s); e3d_mul(&q, &md);
	mesh_gl_t *g = mesh_of(m);
	if (!g || !make_smooth(g)) return;
	float c[3] = { m->center[0], m->center[1], m->center[2] }, r = m->radius * scale_of(j->m), low = sy + 0.01f - L[1]; e3d_apply(&md, c);
	if (c[1] + r <= sy) return;
	float k = 1.f / -d;                                            /* its 4th coordinate is below 0: turned round, and near 1 for the GPU's sake */
	int p = c[1] - r > sy + 0.01f && c[1] + r < L[1] - 1.f ? P_SHADOW : P_SHADOW_CUT; use(p);
	if (!st->set[p]) { glUniform1f(U(U_FOG), fogk); glUniform3fv(U(U_FOGC), 1, fogc); glUniform1f(U(U_DARK), f->par.shadow_dark); glUniform2f(U(U_LOW), -k, low * k); st->set[p] = true; }
	if (st->g != g || st->how) { glBindBuffer(GL_ARRAY_BUFFER, g->smooth); attrib(A_P, 3, GL_FLOAT, false, sizeof(sv_t), 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->index); st->g = NULL; }
	float cl[4][4]; clip_of(f, q.m, cl); gl_mat(U(U_CLIP), cl, -k); glUniform4f(U(U_ROW), q.m[3][0] * k, q.m[3][1] * k, q.m[3][2] * k, q.m[3][3] * k);
	if (j->flags & E3D_DOUBLE_SIDED) glDisable(GL_CULL_FACE); else glCullFace(f->eye_y > sy ? GL_BACK : GL_FRONT);
	glDrawElements(GL_TRIANGLES, g->nsmooth, GL_UNSIGNED_SHORT, NULL);
	glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
}
static void draw_scene(const frame_t *f)
{
	int z = S.zoom, vx = f->x * z, vy = (S.h - f->y - f->h) * z, vw = f->w * z, vh = f->h * z; state_t st = { 0 }; float fogc[3], cc[3];
	bool fog = f->par.fog_density > 0 && !f->fast, sky = f->has_bg && !(fog && !f->par.fog_keep_bg);
	float fogk = fog ? f->par.fog_density * 1.442695f : 0;       /* e^-x as a power of 2 */
	rgb565f(f->par.fog_rgb565, fogc); rgb565f(f->par.fog_density > 0 && !f->par.fog_keep_bg ? f->par.fog_rgb565 : f->par.clear_rgb565, cc);
	glViewport(vx, vy, vw, vh); s_now = -1;
	if (f->w != S.w || f->h != S.h) { glEnable(GL_SCISSOR_TEST); glScissor(vx, vy, vw, vh); }
	if (sky) {
		glBindTexture(GL_TEXTURE_2D, s_bgtex);
		if (s_bgw != f->w || s_bgh != f->h) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, s_bgw = f->w, s_bgh = f->h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, f->bg);
		else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, f->w, f->h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, f->bg);
		use(P_TEX); quad(-1, 1, 2, -2, 0);
	} else { glClearColor(cc[0], cc[1], cc[2], 1); glClear(GL_COLOR_BUFFER_BIT); }
	glFrontFace(GL_CW); glEnable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST);
	bool floors = false, shadows = false;
	for (int i = 0; i < f->njobs; i++) { floors |= f->job[i].mesh && (f->job[i].flags & E3D_FLOOR); shadows |= f->job[i].mesh && f->job[i].shadow; }
	if (floors) {
		glDepthFunc(GL_ALWAYS); if (shadows) { glEnable(GL_STENCIL_TEST); glStencilFunc(GL_ALWAYS, 1, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); }
		for (int i = 0; i < f->njobs; i++) if (f->job[i].mesh && (f->job[i].flags & E3D_FLOOR)) draw_job(f, &st, &f->job[i], fogk, fogc);
		if (shadows) {
			glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_SRC_ALPHA); glStencilFunc(GL_EQUAL, 1, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
			for (int i = 0; i < f->njobs; i++) if (f->job[i].mesh && f->job[i].shadow) draw_shadow(f, &st, &f->job[i], fogk, fogc);
			glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
		}
	}
	glDepthFunc(GL_LESS); float lw = fminf((float)z, s_line[1]); glLineWidth(lw > 1 ? lw : 1);
	for (int i = 0; i < f->njobs; i++) if (f->job[i].mesh && !(f->job[i].flags & E3D_FLOOR)) draw_job(f, &st, &f->job[i], fogk, fogc);
	glDisable(GL_CULL_FACE);
	float l[3] = { f->light.pos[0], f->light.pos[1], f->light.pos[2] }; e3d_apply(&f->view, l);
	if (f->glow && l[0] > NEAR) {
		float r = 16000.f / sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]) * f->w / 640.f, thin = f->par.fog_keep_bg ? 1 : exp2f(-fogk * l[0]); r = r < 4 ? 4 : r > f->h ? f->h : r;
		float X = l[2] / l[0] * f->focal * 2 / f->w, Y = l[1] / l[0] * f->focal * 2 / f->h, rx = r * 2 / f->w, ry = r * 2 / f->h;
		glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthMask(GL_FALSE); glDepthFunc(GL_LEQUAL); use(P_GLOW); glUniform1f(U(U_DARK), thin); glUniform3f(U(U_LC), f->light.r / 255.f, f->light.g / 255.f, f->light.b / 255.f);
		quad(X - rx, Y - ry, 2 * rx, 2 * ry, 1 - 2 * NEAR / l[0]); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
	}
	glDisable(GL_DEPTH_TEST); glDisable(GL_SCISSOR_TEST);
}
static int worker(void *arg)
{
	(void)arg; int W = S.w * S.zoom, H = S.h * S.zoom;
	papp_gpu_cfg_t c = { .width = W, .height = H, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_XRGB8888, .depth_bits = 24, .stencil_bits = 8, .scale = S.scale, .swap_interval = 1 };
	int e = S.G->create(&c, NULL, &S.gl); bool ok = e == PAPP_E_OK && programs(); S.ret = ok ? PAPP_E_OK : e != PAPP_E_OK ? e : PAPP_E_UNSUPPORTED; papp_sem_give(S.up);
	while (ok) {
		if (!papp_sem_take(S.go, 100)) continue;
		if (S.quit) break;
		int64_t t0 = papp_time_us();
		glViewport(0, 0, W, H); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		glEnableVertexAttribArray(A_P); attribs(true);
		papp_mutex_lock(S.lock);
		for (mesh_gl_t *g; (g = S.dead); free(g)) { const GLuint b[4] = { g->smooth, g->index, g->flat, g->wire }; glDeleteBuffers(4, b); S.dead = g->next; }
		S.tris = 0;
		if (S.draw) draw_scene(S.draw);
		papp_mutex_unlock(S.lock);
		glViewport(0, 0, W, H); glBindTexture(GL_TEXTURE_2D, s_tex[s_ntex = (s_ntex + 1) % 3]); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, S.w, S.h, GL_RGBA, GL_UNSIGNED_BYTE, S.pix);
		if (S.see) { glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); }
		s_now = -1; use(P_TEX); quad(-1, 1, 2, -2, 0); glDisable(GL_BLEND);
		if (S.read_to) {                                               /* for tests: the middle of each of the game's pixels */
			uint32_t *b = malloc(4u * W * H); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, b); int z = S.zoom;
			for (int y = 0; b && y < S.h; y++) for (int x = 0; x < S.w; x++) { uint32_t v = b[(H - 1 - y * z - z / 2) * W + x * z + z / 2]; S.read_to[y * S.w + x] = (v & 0xF8) << 8 | (v >> 5 & 0x7E0) | (v >> 19 & 31); }
			free(b); S.read_to = NULL;
		}
		S.tris_shown = S.tris; S.us_draw = (int)(papp_time_us() - t0); S.ret = S.G->present(S.gl, 0);
		papp_sem_give(S.idle);
	}
	if (S.gl) S.G->destroy(S.gl);
	S.gl = NULL;
	return 0;
}

/* -- the game's surface -- */

static uint16_t eighths(uint32_t c, int k) { return (uint16_t)((k & 4 ? c >> 1 & 0x7BEF : 0) + (k & 2 ? c >> 2 & 0x39E7 : 0) + (k & 1 ? c >> 3 & 0x18E3 : 0)); }
static void lut_dark(uint16_t c, int k64) { if (c >> 11 > 1 && S.lut[c] >> 24 == 255) S.lut[c] = (uint32_t)(255 - 255 * k64 / 64) << 24; }
static void lut_make(void)                                     /* RGB565 -> red first, alpha last, colours already times alpha */
{
	for (uint32_t c = 0; c < 65536; c++) { uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31; S.lut[c] = 0xFF000000u | (b << 3 | b >> 2) << 16 | (g << 2 | g >> 4) << 8 | (r << 3 | r >> 2); }
	S.lut[KEY] = 0;
	for (int k = 7; k; k--) lut_dark(eighths(KEY, k), k * 8);
	lut_dark((uint16_t)(eighths(KEY, 4) - eighths(KEY, 1)), 24);          /* three eighths, taken the other way */
	for (int k = 7; k; k--) for (int j = 7; j; j--) lut_dark(eighths(eighths(KEY, k), j), k * j);      /* a dark box on a darkened picture */
}
#define OURS(s) (S.on && (s) == (papp_surface_t *)&S)
static void surface_end(void)
{
	if (S.th) { S.quit = true; papp_sem_give(S.go); papp_thread_join(S.th, PAPP_WAIT_FOREVER, NULL); }
	if (S.go) papp_sem_destroy(S.go);
	if (S.idle) papp_sem_destroy(S.idle);
	if (S.up) papp_sem_destroy(S.up);
	if (S.lock) papp_mutex_destroy(S.lock);
	if (S.pick) papp_mutex_destroy(S.pick);
	for (int i = 0; i < FRAMES; i++) { free(S.f[i].job); free(S.f[i].bg); free(S.f[i].sp); }
	for (int i = 0; i < 256; i++) while (S.mesh[i]) drop(&S.mesh[i]);
	for (mesh_gl_t *g; (g = S.dead); free(g)) S.dead = g->next;
	free(S.pix); free(S.lut); free(S.own_px); memset(&S, 0, sizeof S);
}
papp_surface_t *e3d_gl_surface_create(const papp_surface_cfg_t *cfg)
{
	const papp_if_gpu_t *G = S.on ? NULL : papp_gpu(); papp_gpu_info_t info = { 0 };
	if (!G || !cfg || cfg->format != PAPP_PIXFMT_RGB565 || !cfg->width || !cfg->height || G->info(&info) != PAPP_E_OK || !PAPP_GL_HAS(&info, PAPP_GL_ES2)) return papp_disp_surface_create(cfg);
	S.G = G; S.w = cfg->width; S.h = cfg->height; S.scale = cfg->scale; int area = info.safe_w * info.safe_h;
	S.zoom = e3d_gl_zoom ? e3d_gl_zoom : (int)sqrtf(3.f * (area ? area : 640 * 480) / (float)(S.w * S.h));      /* no textures: three times as many pixels as other games */
	while (S.zoom > 1 && (S.w * S.zoom > 1920 || S.h * S.zoom > 1080)) S.zoom--;
	if (S.zoom < 1) S.zoom = 1;
	S.go = papp_sem_create(0, 1); S.idle = papp_sem_create(1, 1); S.up = papp_sem_create(0, 1); S.lock = papp_mutex_create(false); S.pick = papp_mutex_create(false);
	S.pix = malloc(4u * S.w * S.h); S.lut = malloc(4u * 65536); S.own_px = calloc(2u * S.w, S.h);
	papp_thread_cfg_t t = { .name = "e3d_gl", .stack_size = 1 << 20, .prio = PAPP_PRIO_HIGH, .core = 1 };
	if (S.go && S.idle && S.up && S.lock && S.pick && S.pix && S.lut && S.own_px) { lut_make(); S.th = papp_thread_create(worker, NULL, &t); }
	if (S.th) papp_sem_take(S.up, PAPP_WAIT_FOREVER);
	if (!S.th || S.ret != PAPP_E_OK) { papp_log("e3d: no GPU (%d), drawing with the CPU\n", S.ret); surface_end(); return papp_disp_surface_create(cfg); }
	S.on = true; papp_log("e3d: %s draws %dx%d for %dx%d\n", info.renderer, S.w * S.zoom, S.h * S.zoom, S.w, S.h);
	return (papp_surface_t *)&S;
}
void e3d_gl_surface_destroy(papp_surface_t *s) { if (OURS(s)) { papp_sem_take(S.idle, PAPP_WAIT_FOREVER); surface_end(); } else papp_disp_surface_destroy(s); }
static bool within(const uint16_t *p, const uint16_t *px) { return p >= px && p < px + S.w * S.h; }
int e3d_gl_present_ext(papp_surface_t *s, const void *pixels)
{
	if (!OURS(s)) return papp_disp_present_ext(s, pixels);
	const uint16_t *px = pixels; frame_t *f = NULL; int n = S.w * S.h, i = 0; bool see = false; uint32_t *o = S.pix; const uint64_t key4 = KEY * 0x0001000100010001ull;
	if (!px) return PAPP_E_ARG;
	papp_sem_take(S.idle, PAPP_WAIT_FOREVER);                          /* the frame before is on its way to the screen */
	for (; i + 4 <= n; i += 4) {
		uint64_t v; memcpy(&v, px + i, 8);
		if (v == key4) { memset(o + i, 0, 16); see = true; } else for (int k = i; k < i + 4; k++) { o[k] = S.lut[px[k]]; see |= o[k] >> 24 != 255; }
	}
	for (; i < n; i++) { o[i] = S.lut[px[i]]; see |= o[i] >> 24 != 255; }
	papp_mutex_lock(S.pick);
	for (int k = 0; k < FRAMES; k++) if (S.f[k].seq && within(S.f[k].fb, px) && (!f || S.f[k].seq > f->seq)) f = &S.f[k];
	if (f) {
		int at = (int)(f->fb - px); f->x = at % S.w; f->y = at / S.w; S.last = f;
		for (int k = 0; k < f->nsp; k++) if (within(f->sp[k].p, px) && *f->sp[k].p == f->sp[k].c) { o[f->sp[k].p - px] = f->sp[k].rgba; see = true; }
	}
	S.draw = see ? S.last : NULL; S.see = see;                         /* a menu over the last scene has a picture of its own */
	papp_mutex_unlock(S.pick);
	int r = S.ret; papp_sem_give(S.go);
	return r;
}
void *e3d_gl_lock(papp_surface_t *s, int *stride) { if (!OURS(s)) return papp_disp_lock(s, stride); if (stride) *stride = S.w; return S.own_px; }
int e3d_gl_present(papp_surface_t *s) { return OURS(s) ? e3d_gl_present_ext(s, S.own_px) : papp_disp_present(s); }
int e3d_gl_touch(papp_surface_t *s, papp_touch_point_t *p, int max) { return OURS(s) ? 0 : papp_disp_touch(s, p, max); }
int e3d_gl_blit(papp_surface_t *s, const papp_blit_t *b) { return OURS(s) ? PAPP_E_UNSUPPORTED : papp_disp_blit(s, b); }
int e3d_gl_blit_yuv(papp_surface_t *s, const papp_yuv_t *f) { return OURS(s) ? PAPP_E_UNSUPPORTED : papp_disp_blit_yuv(s, f); }
int e3d_gl_fill(papp_surface_t *s, int x, int y, int w, int h, uint16_t c)
{
	if (!OURS(s)) return papp_disp_fill(s, x, y, w, h, c);
	for (int j = y < 0 ? 0 : y; j < y + h && j < S.h; j++) for (int i = x < 0 ? 0 : x; i < x + w && i < S.w; i++) S.own_px[j * S.w + i] = c;
	return PAPP_E_OK;
}
bool e3d_gl_on(void) { return S.on; }
int e3d_gl_shot(papp_surface_t *s, const void *pixels, uint16_t *out)
{
	if (!OURS(s)) return PAPP_E_UNSUPPORTED;
	papp_sem_take(S.idle, PAPP_WAIT_FOREVER); S.read_to = out; papp_sem_give(S.idle);
	int r = e3d_gl_present_ext(s, pixels); papp_sem_take(S.idle, PAPP_WAIT_FOREVER); papp_sem_give(S.idle);
	return r;
}

/* -- the engine's calls. Without our surface they go on to the engine's own drawing. -- */

e3d_t *e3d_create(int w, int h, int threads)
{
	e3d_t *e = calloc(1, sizeof *e);
	if (!e || !(e->s = e3d_soft_create(w, h, threads))) { free(e); return NULL; }
	e->w = w; e->h = h; e->focal = (float)w / 42.44f * 35.f;
	return e;
}
void e3d_destroy(e3d_t *e) { if (e) e3d_soft_destroy(e->s); free(e); }
e3d_camera *e3d_cam(e3d_t *e) { return e3d_soft_cam(e->s); }
e3d_light *e3d_light_get(e3d_t *e) { return e3d_soft_light_get(e->s); }
e3d_params *e3d_params_get(e3d_t *e) { return e3d_soft_params_get(e->s); }
void e3d_camera_move(e3d_t *e, float x, float y, float z, float h, float p, float t) { e3d_soft_camera_move(e->s, x, y, z, h, p, t); }
void e3d_set_focal(e3d_t *e, float f) { e3d_soft_set_focal(e->s, f); e->focal = f; }
void e3d_set_render_scale(e3d_t *e, int percent) { e3d_soft_set_render_scale(e->s, percent); }
int e3d_render_scale(const e3d_t *e) { return e3d_soft_render_scale(e->s); }
void e3d_set_quality(e3d_t *e, e3d_quality_t q) { e3d_soft_set_quality(e->s, q); }
e3d_quality_t e3d_quality(const e3d_t *e) { return e3d_soft_quality(e->s); }
void e3d_set_background(e3d_t *e, const uint16_t *img) { e3d_soft_set_background(e->s, img); e->bg = img; e->bg_fn = NULL; }
void e3d_set_background_rows(e3d_t *e, e3d_row_fn fn, void *ctx) { e3d_soft_set_background_rows(e->s, fn, ctx); e->bg_fn = fn; e->bg_ctx = ctx; e->bg = NULL; }
const e3d_stats *e3d_get_stats(e3d_t *e) { return S.on ? &e->st : e3d_soft_get_stats(e->s); }

void e3d_begin(e3d_t *e, uint16_t *pixels, int stride)
{
	frame_t *f = NULL; e->f = NULL;
	if (!S.on || !pixels) { e3d_soft_begin(e->s, pixels, stride); return; }
	papp_mutex_lock(S.pick);
	for (int i = 0; i < FRAMES; i++) if (&S.f[i] != S.last && (!f || S.f[i].seq < f->seq)) f = &S.f[i];
	f->seq = ++S.seq; f->fb = pixels; f->stride = stride; f->nsp = 0;
	papp_mutex_unlock(S.pick);
	const e3d_camera *c = e3d_cam(e); e3d_mat m;
	e3d_identity(&f->view); e3d_rotate(&f->view, -c->tilt, 0, 0);
	e3d_identity(&m); e3d_rotate(&m, 0, 0, -c->pitch); e3d_mul(&f->view, &m);
	e3d_identity(&m); e3d_rotate(&m, 0, -c->heading, 0); e3d_mul(&f->view, &m);
	e3d_identity(&m); e3d_move(&m, -c->pos[0], -c->pos[1], -c->pos[2]); e3d_mul(&f->view, &m);
	f->eye_y = c->pos[1]; f->w = e->w; f->h = e->h; f->njobs = 0; f->glow = f->floor = false;
	memset(&e->st, 0, sizeof e->st); e->t0 = papp_time_us(); e->f = f;
}
void e3d_draw(e3d_t *e, const e3d_object *o)
{
	frame_t *f = e->f;
	if (!S.on) { e3d_soft_draw(e->s, o); return; }
	if (!f || !o->mesh || (o->flags & E3D_HIDDEN)) return;
	if (f->njobs == f->cap) { int cap = f->cap ? f->cap * 2 : 64; job_t *j = realloc(f->job, sizeof *j * cap); if (!j) return; f->job = j; f->cap = cap; }
	const e3d_params *par = e3d_params_get(e); job_t *j = &f->job[f->njobs++]; bool floor = o->flags & E3D_FLOOR;
	j->mesh = o->mesh; memcpy(j->m, o->m.m, sizeof j->m); j->flags = o->flags; j->color = o->color;
	j->shadow = par->shadows && f->floor && !floor && !(o->flags & E3D_NO_SHADOW) && e3d_light_get(e)->pos[1] > par->shadow_y;
	f->floor |= floor; e->st.objects++; e->st.tris_in += o->mesh->ntris;
}
void e3d_draw_light(e3d_t *e) { if (!S.on) e3d_soft_draw_light(e->s); else if (e->f) e->f->glow = true; }
void e3d_end(e3d_t *e)
{
	frame_t *f = e->f;
	if (!S.on) { e3d_soft_end(e->s); return; }
	if (!f) return;
	f->par = *e3d_params_get(e); f->light = *e3d_light_get(e); f->focal = e->focal; f->fast = e3d_quality(e) == E3D_QUALITY_FAST; f->has_bg = false;
	if ((e->bg || e->bg_fn) && !(f->par.fog_density > 0 && !f->fast && !f->par.fog_keep_bg) && (f->bg = realloc(f->bg, 2u * f->w * f->h))) {
		if (e->bg) memcpy(f->bg, e->bg, 2u * f->w * f->h); else for (int y = 0; y < f->h; y++) e->bg_fn(f->bg + y * f->w, y, f->w, e->bg_ctx);
		f->has_bg = true;
	}
	for (int y = 0; y < f->h; y++) { uint16_t *r = f->fb + y * f->stride; for (int x = 0; x < f->w; x++) r[x] = KEY; }
	e->st.t_geom_us = (int)(papp_time_us() - e->t0); e->st.t_raster_us = S.us_draw; e->st.tris_drawn = S.tris_shown; S.made = f; e->f = NULL;
}

/* sprites with an alpha per pixel: over the scene the blending is left to the GPU */
void e3d_sprite_draw_part(uint16_t *px, int stride, int w, int h, int x, int y, const e3d_sprite *s, int sx, int sy, int sw, int sh)
{
	frame_t *f = S.on ? S.made : NULL; int first = f ? f->nsp : 0;
	if (f && s && px && s->format == E3D_SPRITE_RGB565A8 && s->alpha) for (int j = 0; j < sh; j++) for (int i = 0; i < sw; i++) {
		int u = sx + i, v = sy + j, X = x + i, Y = y + j;
		if (u < 0 || v < 0 || u >= s->w || v >= s->h || X < 0 || Y < 0 || X >= w || Y >= h) continue;
		uint16_t *p = px + (size_t)Y * stride + X, c = ((const uint16_t *)s->pixels)[v * s->w + u]; uint32_t a = s->alpha[v * s->w + u], under = S.lut[*p], over = S.lut[c], o = 0;
		if (!a || a == 255 || under >> 24 == 255) continue;
		if (f->nsp == f->capsp) { int cap = f->capsp ? f->capsp * 2 : 1024; soft_px_t *q = realloc(f->sp, sizeof *q * cap); if (!q) break; f->sp = q; f->capsp = cap; }
		for (int k = 0; k < 32; k += 8) o |= ((over >> k & 255) * a + (under >> k & 255) * (255 - a)) / 255 << k;
		if (over >> 24 != 255) c ^= 0x20;
		f->sp[f->nsp++] = (soft_px_t){ p, c, o };
	}
	e3d_soft_sprite_draw_part(px, stride, w, h, x, y, s, sx, sy, sw, sh);
	for (int k = first; f && k < f->nsp; k++) *f->sp[k].p = f->sp[k].c;
}
void e3d_sprite_draw(uint16_t *px, int stride, int w, int h, int x, int y, const e3d_sprite *s) { if (s) e3d_sprite_draw_part(px, stride, w, h, x, y, s, 0, 0, s->w, s->h); }
