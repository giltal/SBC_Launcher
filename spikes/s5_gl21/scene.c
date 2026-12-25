/* S5: one fixed-function OpenGL scene, through Mesa's desktop GL or through gl4es on ES 2.0.
 *   GL_PROVIDER=mesa|gl4es  [PARTS=mask]
 *   scene bench <picture prefix>     times each part at 640x480 without waiting for the display, and saves its picture
 *   scene <socket> 1 x x             feeds show of S2 (which starts it under the name draw) */
#include "../s2_frame_path/msg.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <gbm.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>
#define W 640
#define H 480
#define DIE(...) do { fprintf(stderr, "scene: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)

#define FUNCS X(void,Begin,(GLenum)) X(void,End,(void)) X(void,Vertex3f,(GLfloat,GLfloat,GLfloat)) X(void,Vertex2f,(GLfloat,GLfloat)) \
 X(void,TexCoord2f,(GLfloat,GLfloat)) X(void,MultiTexCoord2f,(GLenum,GLfloat,GLfloat)) X(void,ActiveTexture,(GLenum)) \
 X(void,Color3f,(GLfloat,GLfloat,GLfloat)) X(void,Color4f,(GLfloat,GLfloat,GLfloat,GLfloat)) X(void,Normal3f,(GLfloat,GLfloat,GLfloat)) \
 X(void,Enable,(GLenum)) X(void,Disable,(GLenum)) X(void,MatrixMode,(GLenum)) X(void,LoadIdentity,(void)) X(void,PushMatrix,(void)) X(void,PopMatrix,(void)) \
 X(void,Translatef,(GLfloat,GLfloat,GLfloat)) X(void,Rotatef,(GLfloat,GLfloat,GLfloat,GLfloat)) X(void,Scalef,(GLfloat,GLfloat,GLfloat)) \
 X(void,Frustum,(GLdouble,GLdouble,GLdouble,GLdouble,GLdouble,GLdouble)) X(void,Ortho,(GLdouble,GLdouble,GLdouble,GLdouble,GLdouble,GLdouble)) \
 X(void,ClearColor,(GLfloat,GLfloat,GLfloat,GLfloat)) X(void,Clear,(GLbitfield)) X(void,Viewport,(GLint,GLint,GLsizei,GLsizei)) \
 X(void,Scissor,(GLint,GLint,GLsizei,GLsizei)) X(void,GenTextures,(GLsizei,GLuint*)) X(void,BindTexture,(GLenum,GLuint)) \
 X(void,TexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)) X(void,TexParameteri,(GLenum,GLenum,GLint)) \
 X(void,TexEnvi,(GLenum,GLenum,GLint)) X(void,TexGeni,(GLenum,GLenum,GLint)) X(void,BlendFunc,(GLenum,GLenum)) X(void,AlphaFunc,(GLenum,GLclampf)) \
 X(void,DepthMask,(GLboolean)) X(void,ShadeModel,(GLenum)) X(void,Lightfv,(GLenum,GLenum,const GLfloat*)) X(void,Materialfv,(GLenum,GLenum,const GLfloat*)) \
 X(void,Fogfv,(GLenum,const GLfloat*)) X(void,Fogf,(GLenum,GLfloat)) X(void,Fogi,(GLenum,GLint)) X(GLuint,GenLists,(GLsizei)) X(void,NewList,(GLuint,GLenum)) \
 X(void,EndList,(void)) X(void,CallList,(GLuint)) X(void,EnableClientState,(GLenum)) X(void,DisableClientState,(GLenum)) \
 X(void,VertexPointer,(GLint,GLenum,GLsizei,const void*)) X(void,NormalPointer,(GLenum,GLsizei,const void*)) \
 X(void,DrawElements,(GLenum,GLsizei,GLenum,const void*)) X(void,PushAttrib,(GLbitfield)) X(void,PopAttrib,(void)) X(void,Finish,(void)) \
 X(GLenum,GetError,(void)) X(const GLubyte*,GetString,(GLenum)) X(void,ReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void*))
#define X(r,n,a) static r (*p##n) a;
FUNCS
#undef X
static void *(*get)(const char *);
static void fbsize(int *w, int *h) { *w = W; *h = H; }

enum { WORLD = 1, MODELS = 2, PARTICLES = 4, LIT = 8, CHROME = 16, HUD = 32, ALL = 63, SWITCH = 64, TRIS = 128, N = 24 };
static const char *names[] = { "world", "models", "particles", "lit", "chrome", "hud", "switch", "tris" };
static GLuint t_brick, t_light, t_dot, t_env, l_ball;
static float tv[N * N * 3], tn[N * N * 3]; static uint16_t ti[N * N * 6];

static GLuint tex(int s, int fmt, int mip, const uint8_t *px)
{
	GLuint t; pGenTextures(1, &t); pBindTexture(GL_TEXTURE_2D, t);
	pTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
	pTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	if (mip) pTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
	pTexImage2D(GL_TEXTURE_2D, 0, fmt, s, s, 0, fmt, GL_UNSIGNED_BYTE, px);
	return t;
}
static void ball_vertex(int i, int j, int n)
{
	float a = i * (float)M_PI / n, b = j * 2 * (float)M_PI / n, x = sinf(a) * cosf(b), y = cosf(a), z = sinf(a) * sinf(b);
	pNormal3f(x, y, z); pVertex3f(x, y, z);
}
static void setup(void)
{
	static uint8_t p[128 * 128 * 3];
	for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
		int row = y / 16, m = y % 16 < 2 || (x + (row & 1) * 16) % 32 < 2, v = (x * 7 ^ y * 13) & 31;
		uint8_t *q = p + (y * 128 + x) * 3; q[0] = m ? 120 : 150 + v; q[1] = m ? 115 : 70 + v; q[2] = m ? 110 : 45 + v / 2;
	}
	t_brick = tex(128, GL_RGB, 1, p);
	for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { float d = hypotf(x - 32, y - 32) / 32; p[y * 64 + x] = d < 1 ? 255 - 190 * d : 65; }
	t_light = tex(64, GL_LUMINANCE, 0, p);
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 15.5f, y - 15.5f) / 15; p[y * 32 + x] = d < 1 ? 255 * (1 - d) : 0; }
	t_dot = tex(32, GL_ALPHA, 0, p);
	for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { uint8_t *q = p + (y * 64 + x) * 3; q[0] = x * 4; q[1] = y * 4; q[2] = (x / 8 ^ y / 8) & 1 ? 255 : 90; }
	t_env = tex(64, GL_RGB, 0, p);
	l_ball = pGenLists(1); pNewList(l_ball, GL_COMPILE);
	for (int i = 0; i < 20; i++) { pBegin(GL_TRIANGLE_STRIP); for (int j = 0; j <= 20; j++) { ball_vertex(i, j, 20); ball_vertex(i + 1, j, 20); } pEnd(); }
	pEndList();
	for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) {
		float a = i * 2 * (float)M_PI / N, b = j * 2 * (float)M_PI / N, *v = tv + (i * N + j) * 3, *n = tn + (i * N + j) * 3; int k = (i * N + j) * 6, i2 = (i + 1) % N, j2 = (j + 1) % N;
		n[0] = cosf(a) * cosf(b); n[1] = sinf(a) * cosf(b); n[2] = sinf(b);
		v[0] = cosf(a) * (1 + 0.4f * cosf(b)); v[1] = sinf(a) * (1 + 0.4f * cosf(b)); v[2] = 0.4f * sinf(b);
		ti[k] = i * N + j; ti[k + 1] = ti[k + 3] = i2 * N + j; ti[k + 2] = ti[k + 5] = i * N + j2; ti[k + 4] = i2 * N + j2;
	}
}

static void wall(int side, int parts)                                         /* 16 x 16 polygons, each its own glBegin, as Quake does */
{
	pPushMatrix(); if (side < 4) pRotatef(side * 90, 0, 0, 1); else { pTranslatef(0, 0, -12); pRotatef(90, 1, 0, 0); pTranslatef(0, 4, 0); }
	float len = side < 4 ? 16 : 8;
	for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) {
		/* SWITCH: another texture for every polygon, so that nobody can merge them. TRIS: the same as separate triangles */
		if (parts & SWITCH) pBindTexture(GL_TEXTURE_2D, (i + j) & 1 ? t_light : t_env);
		pBegin(parts & TRIS ? GL_TRIANGLES : GL_POLYGON);
		static const int c[6][2] = { {0,0}, {1,0}, {1,1}, {0,1} }, o[2][6] = { {0,1,2,3}, {0,1,2,0,2,3} };
		for (int q = 0; q < (parts & TRIS ? 6 : 4); q++) {
			int k = o[!!(parts & TRIS)][q];
			float u = (i + c[k][0]) / 16.0f, v = (j + c[k][1]) / 16.0f;
			pMultiTexCoord2f(GL_TEXTURE0, u * 4, v * len / 2); pMultiTexCoord2f(GL_TEXTURE1, u, v);
			pVertex3f(u * 8 - 4, -4, (side < 4 ? 4 : 4) - v * len);
		}
		pEnd();
	}
	pPopMatrix();
}

static void draw(int parts, int f)
{
	pViewport(0, 0, W, H); pClearColor(0.1f, 0.1f, 0.25f, 1); pDepthMask(1); pClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	pMatrixMode(GL_PROJECTION); pLoadIdentity(); pFrustum(-0.4, 0.4, -0.3, 0.3, 0.4, 50);
	pMatrixMode(GL_MODELVIEW); pLoadIdentity(); pTranslatef(0, 0, -4); pRotatef(12 * sinf(f * 0.02f), 0, 1, 0);
	pEnable(GL_DEPTH_TEST); pShadeModel(GL_SMOOTH); pColor3f(1, 1, 1);
	if (parts & (WORLD | SWITCH | TRIS)) {
		pActiveTexture(GL_TEXTURE0); pEnable(GL_TEXTURE_2D); pBindTexture(GL_TEXTURE_2D, t_brick); pTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		pActiveTexture(GL_TEXTURE1); pEnable(GL_TEXTURE_2D); pBindTexture(GL_TEXTURE_2D, t_light); pTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		for (int i = 0; i < 5; i++) wall(i, parts);
		pDisable(GL_TEXTURE_2D); pActiveTexture(GL_TEXTURE0); pTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE); pDisable(GL_TEXTURE_2D);
	}
	if (parts & MODELS) {
		pEnable(GL_TEXTURE_2D); pBindTexture(GL_TEXTURE_2D, t_brick);
		for (int m = 0; m < 8; m++) {
			pPushMatrix(); pTranslatef((m % 4) * 1.8f - 2.7f, m < 4 ? -2.4f : -1.2f, -3 - m / 4 * 2); pRotatef(f * 2 + m * 40, 0, 1, 0); pScalef(0.5f, 0.8f, 0.5f);
			for (int i = 0; i < 12; i++) {
				pBegin(GL_TRIANGLE_STRIP);
				for (int j = 0; j <= 16; j++) for (int k = 0; k < 2; k++) {
					float a = (i + k) * (float)M_PI / 12, b = j * (float)M_PI / 8, r = sinf(a) * (1 + 0.2f * sinf(b * 3 + f * 0.1f)), l = 0.4f + 0.6f * fabsf(cosf(b + m));
					pTexCoord2f(j / 8.0f, (i + k) / 6.0f); pColor3f(l, l * (m & 1 ? 1 : 0.6f), l * (m & 2 ? 1 : 0.6f)); pVertex3f(r * cosf(b), cosf(a), r * sinf(b));
				}
				pEnd();
			}
			pPopMatrix();
		}
		pDisable(GL_TEXTURE_2D);
	}
	if (parts & LIT) {
		static const GLfloat la[] = { 3, 4, 4, 1 }, ld[] = { 1, 0.9f, 0.7f, 1 }, lb[] = { -4, 1, 2, 1 }, le[] = { 0.2f, 0.3f, 0.9f, 1 }, sp[] = { 1, 1, 1, 1 }, sh[] = { 40 }, fc[] = { 0.1f, 0.1f, 0.25f, 1 };
		static const GLfloat mat[3][4] = { {0.9f,0.2f,0.2f,1}, {0.2f,0.9f,0.3f,1}, {0.9f,0.9f,0.9f,1} };
		pEnable(GL_LIGHTING); pEnable(GL_LIGHT0); pEnable(GL_LIGHT1); pEnable(GL_NORMALIZE);
		pLightfv(GL_LIGHT0, GL_POSITION, la); pLightfv(GL_LIGHT0, GL_DIFFUSE, ld); pLightfv(GL_LIGHT0, GL_SPECULAR, sp); pLightfv(GL_LIGHT1, GL_POSITION, lb); pLightfv(GL_LIGHT1, GL_DIFFUSE, le);
		pMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp); pMaterialfv(GL_FRONT_AND_BACK, GL_SHININESS, sh);
		pEnable(GL_FOG); pFogi(GL_FOG_MODE, GL_LINEAR); pFogf(GL_FOG_START, 4); pFogf(GL_FOG_END, 16); pFogfv(GL_FOG_COLOR, fc);
		for (int i = 0; i < 6; i++) {
			pPushMatrix(); pTranslatef(i * 1.3f - 3.2f, 1.8f + 0.3f * sinf(f * 0.05f + i), -1 - i * 1.5f); pScalef(0.6f, 0.6f, 0.6f);
			pMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE, mat[i % 3]); pCallList(l_ball); pPopMatrix();
		}
		pDisable(GL_FOG); pDisable(GL_LIGHTING); pDisable(GL_NORMALIZE);
	}
	if (parts & CHROME) {
		pEnable(GL_TEXTURE_2D); pBindTexture(GL_TEXTURE_2D, t_env); pTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		pTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP); pTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP); pEnable(GL_TEXTURE_GEN_S); pEnable(GL_TEXTURE_GEN_T);
		pPushMatrix(); pTranslatef(0, 0, -1.5f); pRotatef(f * 1.5f, 1, 0.5f, 0);
		pEnableClientState(GL_VERTEX_ARRAY); pEnableClientState(GL_NORMAL_ARRAY); pVertexPointer(3, GL_FLOAT, 0, tv); pNormalPointer(GL_FLOAT, 0, tn);
		pDrawElements(GL_TRIANGLES, N * N * 6, GL_UNSIGNED_SHORT, ti);
		pDisableClientState(GL_VERTEX_ARRAY); pDisableClientState(GL_NORMAL_ARRAY); pPopMatrix();
		pDisable(GL_TEXTURE_GEN_S); pDisable(GL_TEXTURE_GEN_T); pTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE); pDisable(GL_TEXTURE_2D);
	}
	if (parts & PARTICLES) {
		pEnable(GL_TEXTURE_2D); pBindTexture(GL_TEXTURE_2D, t_dot); pEnable(GL_BLEND); pBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); pEnable(GL_ALPHA_TEST); pAlphaFunc(GL_GREATER, 0.05f); pDepthMask(0);
		pBegin(GL_TRIANGLES);
		for (int i = 0; i < 600; i++) {
			float t = fmodf(f * 0.02f + i * 0.137f, 3), x = sinf(i * 2.4f) * t, y = -2 + 3 * t - t * t, z = cosf(i * 2.4f) * t - 2;
			pColor4f(1, 1 - t / 3, 0.2f, 1 - t / 3); pTexCoord2f(0, 0); pVertex3f(x, y, z); pTexCoord2f(2, 0); pVertex3f(x + 0.3f, y, z); pTexCoord2f(0, 2); pVertex3f(x, y + 0.3f, z);
		}
		pEnd(); pDepthMask(1); pDisable(GL_ALPHA_TEST); pDisable(GL_BLEND); pDisable(GL_TEXTURE_2D);
	}
	if (parts & HUD) {
		pPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT); pDisable(GL_DEPTH_TEST); pEnable(GL_BLEND); pBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		pMatrixMode(GL_PROJECTION); pPushMatrix(); pLoadIdentity(); pOrtho(0, W, H, 0, -1, 1); pMatrixMode(GL_MODELVIEW); pPushMatrix(); pLoadIdentity();
		pColor4f(0, 0, 0, 0.5f); pBegin(GL_QUADS); pVertex2f(0, 430); pVertex2f(W, 430); pVertex2f(W, H); pVertex2f(0, H); pEnd();
		for (int i = 0; i < 40; i++) { pColor3f(i / 40.0f, 1 - i / 40.0f, 0.2f); pBegin(GL_QUADS); pVertex2f(20 + i * 15, 445); pVertex2f(32 + i * 15, 445); pVertex2f(32 + i * 15, 465); pVertex2f(20 + i * 15, 465); pEnd(); }
		pColor3f(1, 1, 1); pBegin(GL_LINE_LOOP); pVertex2f(15.5f, 440.5f); pVertex2f(624.5f, 440.5f); pVertex2f(624.5f, 470.5f); pVertex2f(15.5f, 470.5f); pEnd();
		pPopMatrix(); pMatrixMode(GL_PROJECTION); pPopMatrix(); pMatrixMode(GL_MODELVIEW); pPopAttrib();
	}
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double cpu(void) { struct rusage r; getrusage(RUSAGE_SELF, &r); return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e3; }

int main(int argc, char **argv)
{
	if (argc < 3) DIE("arguments");
	const char *prov = getenv("GL_PROVIDER"), *pe = getenv("PARTS"); int parts = pe ? atoi(pe) : ALL, g4 = prov && !strcmp(prov, "gl4es"), bench = !strcmp(argv[1], "bench");
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC); if (fd < 0) DIE("card0");
	struct gbm_device *gbm = gbm_create_device(fd);
	PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
	EGLDisplay d = gpd(EGL_PLATFORM_GBM_KHR, gbm, 0); if (!eglInitialize(d, 0, 0)) DIE("eglInitialize");
	if (!eglBindAPI(g4 ? EGL_OPENGL_ES_API : EGL_OPENGL_API)) DIE("this EGL has no such API");
	EGLConfig cf[128], c = 0; EGLint n, v, ca[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, g4 ? EGL_OPENGL_ES2_BIT : EGL_OPENGL_BIT, EGL_DEPTH_SIZE, 16, EGL_NONE };
	eglChooseConfig(d, ca, cf, 128, &n);
	for (int i = 0; i < n && !c; i++) if (eglGetConfigAttrib(d, cf[i], EGL_NATIVE_VISUAL_ID, &v) && v == GBM_FORMAT_RGB565) c = cf[i];
	if (!c) DIE("no config");
	struct gbm_surface *gs = gbm_surface_create(gbm, W, H, GBM_FORMAT_RGB565, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
	static const EGLint x2[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext ctx = eglCreateContext(d, c, 0, g4 ? x2 : 0); EGLSurface es = eglCreateWindowSurface(d, c, (EGLNativeWindowType)gs, 0);
	if (!eglMakeCurrent(d, es, es, ctx)) DIE("eglMakeCurrent %x", eglGetError());
	get = (void *)eglGetProcAddress;
	if (g4) {
		char path[256]; const char *s = strrchr(argv[0], '/'); const char *dir = getenv("GL4ES_DIR");
		snprintf(path, sizeof path, "%s/libGL.so.1", dir ? dir : "."); (void)s;
		void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL); if (!h) DIE("%s", dlerror());
		void (*sg)(void *) = dlsym(h, "set_getprocaddress"), (*sf)(void *) = dlsym(h, "set_getmainfbsize"), (*init)(void) = dlsym(h, "initialize_gl4es");
		if (!sg || !sf || !init) DIE("gl4es has no start functions");
		sg((void *)eglGetProcAddress); sf((void *)fbsize); init(); get = dlsym(h, "gl4es_GetProcAddress");
	}
#define X(r,nm,a) if (!(p##nm = (void *)get("gl" #nm))) DIE("no gl" #nm);
	FUNCS
#undef X
	fprintf(stderr, "scene: %s | %s | %s\n", pGetString(GL_VENDOR), pGetString(GL_RENDERER), pGetString(GL_VERSION));
	pDisable(GL_DITHER); setup();

	if (bench) {
		static uint8_t px[W * H * 4]; struct gbm_bo *old = 0;
		for (int k = 0; k <= 8; k++) {
			int m = k == 8 ? ALL : 1 << k; double t = 0, u = 0; const int fr = 150;
			for (int f = -20; f < fr; f++) {
				if (!f) { pFinish(); t = now(); u = cpu(); }
				draw(m, f + 60); eglSwapBuffers(d, es);
				struct gbm_bo *b = gbm_surface_lock_front_buffer(gs); if (old) gbm_surface_release_buffer(gs, old); old = b;
			}
			pFinish(); t = (now() - t) / fr; u = (cpu() - u) / fr;
			draw(m, 100); pReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
			int e = 0; while (e < 20 && pGetError()) e++;
			char fn[256]; snprintf(fn, sizeof fn, "%s-%s.ppm", argv[2], k == 8 ? "all" : names[k]);
			FILE *o = fopen(fn, "wb"); if (!o) DIE("%s", fn);
			fprintf(o, "P6 %d %d 255\n", W, H); for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) fwrite(px + (y * W + x) * 4, 1, 3, o); fclose(o);
			printf("%-6s %-10s %6.2f ms per frame (%5.0f fps), CPU %5.2f ms, GL errors %d\n", g4 ? "gl4es" : "mesa", k == 8 ? "all" : names[k], t, 1000 / t, u, e); fflush(stdout);
		}
		return 0;
	}
	int sock = atoi(argv[1]); struct gbm_bo *bos[8] = {0};
	for (uint32_t f = 1;; f++) {
		for (;;) {
			struct pollfd p = { sock, POLLIN, 0 }; struct msg m; int x;
			if (poll(&p, 1, gbm_surface_has_free_buffers(gs) ? 0 : -1) <= 0) break;
			if (msg_recv(sock, &m, &x) <= 0) return 0;
			if (m.type == RELEASED && m.index < 8) gbm_surface_release_buffer(gs, bos[m.index]);
		}
		draw(parts, f);
		pEnable(GL_SCISSOR_TEST); pClearColor((f >> 11 & 31) / 31.0f, (f >> 5 & 63) / 63.0f, (f & 31) / 31.0f, 1);   /* frame number for show */
		for (int i = 0; i < 4; i++) { pScissor(i & 1 ? W - 16 : 0, i & 2 ? H - 16 : 0, 16, 16); pClear(GL_COLOR_BUFFER_BIT); }
		pDisable(GL_SCISSOR_TEST);
		eglSwapBuffers(d, es);
		struct gbm_bo *b = gbm_surface_lock_front_buffer(gs); int i = 0; while (i < 7 && bos[i] && bos[i] != b) i++;
		struct msg m = { .index = i, .width = W, .height = H, .format = GBM_FORMAT_RGB565, .frame = f };
		if (!bos[i]) {
			bos[i] = b; int q = gbm_bo_get_fd(b); m.type = BUFFER_ADD; m.stride = gbm_bo_get_stride(b); m.modifier = gbm_bo_get_modifier(b);
			if (msg_send(sock, &m, q)) return 0;
			close(q);
		}
		m.type = PRESENT; if (msg_send(sock, &m, -1)) return 0;         /* implicit fence: S2 showed it is safe */
	}
}
