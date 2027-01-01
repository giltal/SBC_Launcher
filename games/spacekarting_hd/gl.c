/* Space Karting HD: OpenGL ES 2.0. Everything the shaders do in the fragment part has to do with 16-bit numbers there (Mali-450). */
#include "hd.h"
#include "papp/gpu.h"
#include <stddef.h>
#include <stdlib.h>

GLint g_u[PR_COUNT][U_COUNT];
int g_tris, g_calls, g_samples = 4; bool g_cull = true, g_hud; float g_aniso = 1; int g_by[PR_COUNT], g_near = 2, g_fine = 3, g_mid = 6, g_off, g_swap = 1;
static GLuint s_prog[PR_COUNT], s_quads; static int s_now = -1; static papp_gl_t *s_gl;
static const char *const k_un[U_COUNT] = { "uVP", "uM", "uOff", "uCam", "uSun", "uSunC", "uSky", "uGnd", "uScale", "uFog", "uFogC", "uFloor", "uEmis", "uTint", "uVis", "uTime", "uAlpha", "uT0", "uT1", "uMorph" };

/* ── matrices, colours ── */
m4 m4_id(void) { return (m4){ { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }; }
m4 m4_mul(const m4 *a, const m4 *b)
{
    m4 o;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            o.m[c * 4 + r] = a->m[r] * b->m[c * 4] + a->m[4 + r] * b->m[c * 4 + 1] + a->m[8 + r] * b->m[c * 4 + 2] + a->m[12 + r] * b->m[c * 4 + 3];
    return o;
}
m4 m4_move(float x, float y, float z) { m4 o = m4_id(); o.m[12] = x; o.m[13] = y; o.m[14] = z; return o; }
m4 m4_scale(float x, float y, float z) { m4 o = m4_id(); o.m[0] = x; o.m[5] = y; o.m[10] = z; return o; }
m4 m4_rot(int ax, float a)
{
    m4 o = m4_id(); int i = (ax + 1) % 3, j = (ax + 2) % 3; float c = cosf(a), s = sinf(a);
    o.m[i * 4 + i] = c; o.m[i * 4 + j] = s; o.m[j * 4 + i] = -s; o.m[j * 4 + j] = c;
    return o;
}
/* heading goes from +x to +z, which is against the rule for y; roll below 0 lowers the right side, as in the original */
m4 m4_pose(float x, float y, float z, float h, float p, float roll)
{
    m4 m = m4_move(x, y, z), r = m4_rot(1, -h); m = m4_mul(&m, &r);
    r = m4_rot(2, p); m = m4_mul(&m, &r);
    r = m4_rot(0, -roll); return m4_mul(&m, &r);
}
void m4_apply(const m4 *m, const float v[3], float o[3])
{
    float t[3];
    for (int r = 0; r < 3; r++)
        t[r] = m->m[r] * v[0] + m->m[4 + r] * v[1] + m->m[8 + r] * v[2] + m->m[12 + r];
    memcpy(o, t, sizeof t);
}
uint32_t mix_rgb(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0; t = clampf(t, 0, 1);
    for (int k = 0; k < 24; k += 8)
        o |= (uint32_t)lerpf((float)(a >> k & 255), (float)(b >> k & 255), t) << k;
    return o;
}
uint32_t shade_rgb(uint32_t c, float f)
{
    uint32_t o = 0;
    for (int k = 0; k < 24; k += 8)
        o |= (uint32_t)clampf((float)(c >> k & 255) * f, 0, 255) << k;
    return o;
}

/* ── shaders ── */
/* The canyon, tunnels, decks. uT0: colours, uT1: x and y of the normal, brightness, light of its own. */
static const char k_vs_world[] =
    "attribute vec3 aP; attribute vec4 aN, aC, aM, aO, aK; attribute vec2 aT; uniform vec4 uMorph;\n"
    "uniform mat4 uVP; uniform vec3 uOff, uCam, uSun, uSky, uGnd; uniform vec4 uScale; uniform vec2 uFog; uniform float uFloor;\n"
    "uniform vec3 uSunC, uFogC; varying vec2 vS, vD; varying vec3 vL, vA, vB; varying vec4 vF;\n"
    "void main() {\n"
    /* far from the camera every corner has moved to where the coarser piece has it, before that one takes over: nothing jumps */
    "  vec3 p = aP + uOff; float e = distance(p, uCam), m = clamp((e - uMorph.x) * uMorph.y, 0.0, 1.0); p += aM.xyz * (m / 256.0); vec4 N = mix(aN, aO, m), C = mix(aC, aK, m); vec3 n = normalize(N.xyz); gl_Position = uVP * vec4(p, 1.0);\n"
    "  vS = aT * uScale.xy; vD = aT * uScale.zw;\n"
    "  vec3 T = mix(normalize(vec3(n.z, 1e-4, -n.x)), vec3(1.0, 0.0, 0.0), uFloor); T *= T.x < 0.0 ? -1.0 : 1.0;\n"
    "  vec3 B = cross(T, n); B *= mix(B.y, B.z, uFloor) < 0.0 ? -1.0 : 1.0;\n"
    "  vec3 l = vec3(dot(uSun, T), dot(uSun, B), dot(uSun, n)) * C.a; float k = clamp((e - uMorph.z) * uMorph.w, 0.0, 1.0); vL = vec3(l.xy * 2.0, l.z - l.x - l.y); vL = vec3(vL.xy * (1.0 - k), vL.z + 0.5 * k * (vL.x + vL.y));\n"   /* the normal in the picture goes from 0 to 1 */
    "  float d = distance(p, uCam); float f = clamp(exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0); vF = vec4(uFogC * (1.0 - f), f); vec3 c = C.rgb * 2.0 * f;\n"
    "  vA = mix(uGnd, uSky, n.y * 0.5 + 0.5) * N.w * c; vB = uSunC * c;\n"
    "}\n";
#define FS_WORLD "precision mediump float; varying vec2 vS, vD; varying vec3 vL, vA, vB; varying vec4 vF; uniform sampler2D uT0, uT1; uniform vec3 uEmis;\n" \
    "void main() { vec4 d = texture2D(uT1, vD); gl_FragColor = vec4(texture2D(uT0, vS).rgb * (vA + vB * max(dot(vec3(d.xy, 1.0), vL), 0.0)) * d.z + vF.rgb"
static const char k_fs_world[] = FS_WORLD ", 1.0); }\n";
static const char k_fs_tunnel[] = FS_WORLD " + uEmis * (d.w * vF.w), 1.0); }\n";      /* the same with lights of its own */
static const char k_fs_plain[] = "precision mediump float; varying vec2 vS; varying vec3 vL, vA, vB; varying vec4 vF; uniform sampler2D uT0;\n"
    "void main() { gl_FragColor = vec4(texture2D(uT0, vS).rgb * (vA + vB * max(vL.z + 0.5 * (vL.x + vL.y), 0.0)) * 0.5 + vF.rgb, 1.0); }\n";
/* Karts and things: paint that mirrors uT0, a small picture of what is around. */
static const char k_vs_model[] =
    "attribute vec3 aP; attribute vec4 aN, aC, aM;\n"
    "uniform mat4 uVP, uM; uniform vec3 uCam, uSun, uSunC, uSky, uGnd; uniform vec2 uFog; uniform float uVis; uniform vec4 uEmis;\n"
    "varying vec3 vC, vR; varying vec2 vK;\n"
    "void main() {\n"
    "  vec4 p = uM * vec4(aP, 1.0); vec3 n = normalize(mat3(uM[0].xyz, uM[1].xyz, uM[2].xyz) * aN.xyz), v = uCam - p.xyz; gl_Position = uVP * p;\n"
    "  float d = length(v); v /= d; float nv = max(dot(n, v), 0.0), f = 1.0 - nv; vR = 2.0 * dot(n, v) * n - v;\n"
    "  vec3 li = mix(uGnd, uSky, n.y * 0.5 + 0.5) * (0.35 + 0.65 * aN.w) + uSunC * (max(dot(n, uSun), 0.0) * uVis);\n"
    "  vC = aC.rgb * li * (1.0 - aM.x * 0.45) + aC.rgb * aM.y * 2.0 * uEmis.x + uEmis.yzw;\n"
    "  vK = vec2(aM.x * (0.22 + 0.78 * f * f * f) * 1.15, clamp(1.0 - exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0) * (1.0 - aM.y));\n"
    "}\n";
static const char k_fs_model[] =
    "precision mediump float; varying vec3 vC, vR; varying vec2 vK; uniform samplerCube uT0; uniform vec3 uFogC; uniform float uAlpha;\n"
    "void main() { vec3 r = textureCube(uT0, vR).rgb; gl_FragColor = vec4(mix(vC + r * r * (vK.x * 1.6), uFogC, vK.y), uAlpha); }\n";
/* Things that are light: white where they face the camera */
static const char k_vs_glow[] =
    "attribute vec3 aP; attribute vec4 aN, aC; uniform mat4 uVP, uM; uniform vec3 uCam; uniform vec2 uFog; uniform vec4 uTint; varying vec4 vC;\n"
    "void main() {\n"
    "  vec4 p = uM * vec4(aP, 1.0); gl_Position = uVP * p; vec3 v = uCam - p.xyz; float d = length(v);\n"
    "  float k = abs(dot(normalize(mat3(uM[0].xyz, uM[1].xyz, uM[2].xyz) * aN.xyz), v / d));\n"
    "  vC = vec4(aC.rgb * mix(uTint.rgb, vec3(1.0), k * k * k * uTint.a), clamp(1.0 - exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0) * 0.7);\n"
    "}\n";
static const char k_fs_glow[] =
    "precision mediump float; varying vec4 vC; uniform vec3 uFogC; uniform float uAlpha; void main() { gl_FragColor = vec4(mix(vC.rgb, uFogC, vC.a) * uAlpha, uAlpha); }\n";
static const char k_vs_tex[] =
    "attribute vec3 aP; attribute vec4 aC; attribute vec2 aT; uniform mat4 uVP; varying vec2 vT; varying vec4 vC;\n"
    "void main() { gl_Position = uVP * vec4(aP, 1.0); vT = aT; vC = aC; }\n";
static const char k_fs_tex[] =
    "precision mediump float; varying vec2 vT; varying vec4 vC; uniform sampler2D uT0; void main() { vec4 t = texture2D(uT0, vT); gl_FragColor = vec4(t.rgb * vC.rgb * t.a, t.a * vC.a); }\n";
static const char k_vs_water[] =
    "attribute vec3 aP; attribute vec4 aC; attribute vec2 aT; uniform mat4 uVP; uniform vec3 uOff, uCam; uniform vec2 uFog; uniform float uTime;\n"
    "varying vec2 vA, vB; varying vec3 vV; varying vec4 vC;\n"
    "void main() {\n"
    "  vec3 p = aP + uOff; gl_Position = uVP * vec4(p, 1.0); vA = aT * vec2(1.0, 0.8) + vec2(uTime * 0.31, 0.0); vB = aT * vec2(1.7, 1.9) + vec2(uTime * 0.18, uTime * 0.11);\n"
    "  vec3 v = p - uCam; float d = length(v); vV = v / d; vC = vec4(aC.rgb * aC.a, aC.a); vC.rgb = vec3(clamp(1.0 - exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0), aC.r, aC.a);\n"
    "}\n";
static const char k_fs_water[] =
    "precision mediump float; varying vec2 vA, vB; varying vec3 vV; varying vec4 vC; uniform sampler2D uT1; uniform samplerCube uT0; uniform vec3 uFogC, uTint;\n"
    "void main() {\n"
    "  vec2 n = (texture2D(uT1, vA).xy + texture2D(uT1, vB).xy - 1.0) * 0.32; float f = 1.0 + vV.y; f = 0.12 + 0.88 * f * f;\n"
    "  vec3 e = textureCube(uT0, vec3(vV.x + n.x, abs(vV.y) + 0.04, vV.z + n.y)).rgb; float a = vC.a;\n"
    "  vec3 c = mix(uTint * (0.8 + n.x), e, f) * (0.55 + 0.45 * vC.g) + e * e * e * f * 0.8;\n"
    "  gl_FragColor = vec4(mix(c, uFogC, vC.r) * a, a);\n"
    "}\n";
static const char k_vs_sky[] = "attribute vec3 aP; attribute vec2 aT; uniform mat4 uVP; varying vec2 vT; void main() { vec4 p = uVP * vec4(aP, 1.0); gl_Position = vec4(p.xy, p.w * 0.999999, p.w); vT = aT; }\n";
static const char k_fs_sky[] = "precision mediump float; varying vec2 vT; uniform sampler2D uT0; void main() { gl_FragColor = texture2D(uT0, vT); }\n";
static const char k_vs_post[] = "attribute vec3 aP; attribute vec2 aT; varying vec2 vT; void main() { gl_Position = vec4(aP, 1.0); vT = aT; }\n";
static const char k_fs_post[] = "precision mediump float; varying vec2 vT; uniform sampler2D uT0; void main() { gl_FragColor = vec4(texture2D(uT0, vT).rgb, 1.0); }\n";

enum { A_P, A_N, A_C, A_T, A_M, A_O, A_K };
static GLuint shader(GLenum kind, const char *src)
{
    GLint ok; char log[600]; GLuint h = glCreateShader(kind);
    glShaderSource(h, 1, &src, NULL); glCompileShader(h); glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(h, sizeof log, NULL, log); papp_log("spacekarting: shader: %s\n%s\n", log, src); }
    return h;
}
static bool programs(void)
{
    static const char *const k[PR_COUNT][2] = { { k_vs_world, k_fs_world }, { k_vs_model, k_fs_model }, { k_vs_glow, k_fs_glow }, { k_vs_tex, k_fs_tex }, { k_vs_water, k_fs_water }, { k_vs_sky, k_fs_sky }, { k_vs_post, k_fs_post }, { k_vs_world, k_fs_tunnel }, { k_vs_world, k_fs_plain } };
    for (int i = 0; i < PR_COUNT; i++) {
        GLint ok; GLuint p = s_prog[i] = glCreateProgram(), a = shader(GL_VERTEX_SHADER, k[i][0]), b = shader(GL_FRAGMENT_SHADER, k[i][1]);
        glAttachShader(p, a); glAttachShader(p, b); glDeleteShader(a); glDeleteShader(b);
        glBindAttribLocation(p, A_P, "aP"); glBindAttribLocation(p, A_N, "aN"); glBindAttribLocation(p, A_C, "aC"); glBindAttribLocation(p, A_T, "aT"); glBindAttribLocation(p, A_M, "aM"); glBindAttribLocation(p, A_O, "aO"); glBindAttribLocation(p, A_K, "aK");
        glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { char log[600]; glGetProgramInfoLog(p, sizeof log, NULL, log); papp_log("spacekarting: program %d: %s\n", i, log); return false; }
        glUseProgram(p);
        for (int u = 0; u < U_COUNT; u++) g_u[i][u] = glGetUniformLocation(p, k_un[u]);
        glUniform1i(g_u[i][U_T0], 0); glUniform1i(g_u[i][U_T1], 1); glUniform1f(g_u[i][U_ALPHA], 1);
    }
    return true;
}

/* ── buffers, textures ── */
static void attr(int a, int n, GLenum t, bool norm, int stride, size_t at) { glVertexAttribPointer((GLuint)a, n, t, norm, stride, (const void *)at); glEnableVertexAttribArray((GLuint)a); }
static void attrs_off(int from, int to) { for (int i = from; i <= to; i++) glDisableVertexAttribArray((GLuint)i); }
void gl_use(int p) { if (p != s_now) glUseProgram(s_prog[s_now = p]); }
mesh_t gl_mesh(const void *v, size_t nb, const uint16_t *ix, int ni)
{
    mesh_t m = { 0, 0, ni };
    glGenBuffers(1, &m.vb); glBindBuffer(GL_ARRAY_BUFFER, m.vb); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nb, v, GL_STATIC_DRAW);
    glGenBuffers(1, &m.ib); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, ni * 2, ix, GL_STATIC_DRAW);
    return m;
}
void gl_mesh_free(mesh_t *m) { if (m->vb) { glDeleteBuffers(1, &m->vb); glDeleteBuffers(1, &m->ib); } memset(m, 0, sizeof *m); }
static bool left_out(void) { return g_off && (g_hud ? g_off & 0x40 : g_off >> s_now & 1); }
static void draw(const mesh_t *m) { if (left_out()) return; glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ib); glDrawElements(GL_TRIANGLES, m->ni, GL_UNSIGNED_SHORT, NULL); g_tris += m->ni / 3; g_by[s_now] += m->ni / 3; g_calls++; }
void gl_draw_model(const mesh_t *m)
{
    if (!m->ni) return;
    glBindBuffer(GL_ARRAY_BUFFER, m->vb); attr(A_P, 3, GL_FLOAT, false, sizeof(mv_t), 0); attr(A_N, 4, GL_BYTE, true, sizeof(mv_t), offsetof(mv_t, n));
    attr(A_C, 4, GL_UNSIGNED_BYTE, true, sizeof(mv_t), offsetof(mv_t, c)); attr(A_M, 4, GL_UNSIGNED_BYTE, true, sizeof(mv_t), offsetof(mv_t, m)); attrs_off(A_T, A_T); attrs_off(A_O, A_K);
    draw(m);
}
void gl_draw_world(const mesh_t *m)
{
    if (!m->ni) return;
    glBindBuffer(GL_ARRAY_BUFFER, m->vb); attr(A_P, 3, GL_FLOAT, false, sizeof(wv_t), 0); attr(A_N, 4, GL_BYTE, true, sizeof(wv_t), offsetof(wv_t, n));
    attr(A_C, 4, GL_UNSIGNED_BYTE, true, sizeof(wv_t), offsetof(wv_t, c)); attr(A_T, 2, GL_FLOAT, false, sizeof(wv_t), offsetof(wv_t, t));
    attr(A_M, 4, GL_SHORT, false, sizeof(wv_t), offsetof(wv_t, q)); attr(A_O, 4, GL_BYTE, true, sizeof(wv_t), offsetof(wv_t, qn)); attr(A_K, 4, GL_UNSIGNED_BYTE, true, sizeof(wv_t), offsetof(wv_t, qc));
    draw(m);
}
#define QUADS 4096
void gl_fx(const fv_t *v, int nq)
{
    static GLuint vb[3]; static int k;
    if (nq <= 0) return;
    if (nq > QUADS) nq = QUADS;
    if (!s_quads) {
        uint16_t *ix = malloc(QUADS * 12);
        for (int i = 0; i < QUADS; i++) { const uint16_t q[6] = { 0, 1, 2, 0, 2, 3 }; for (int j = 0; j < 6; j++) ix[i * 6 + j] = (uint16_t)(i * 4 + q[j]); }
        glGenBuffers(1, &s_quads); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_quads); glBufferData(GL_ELEMENT_ARRAY_BUFFER, QUADS * 12, ix, GL_STATIC_DRAW); free(ix);
        glGenBuffers(3, vb);
    }
    glBindBuffer(GL_ARRAY_BUFFER, vb[k = (k + 1) % 3]); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(nq * 4 * sizeof *v), v, GL_STREAM_DRAW);
    attr(A_P, 3, GL_FLOAT, false, sizeof *v, 0); attr(A_T, 2, GL_FLOAT, false, sizeof *v, offsetof(fv_t, t)); attr(A_C, 4, GL_UNSIGNED_BYTE, true, sizeof *v, offsetof(fv_t, c));
    attrs_off(A_N, A_N); attrs_off(A_M, A_K);
    if (left_out()) return;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_quads); glDrawElements(GL_TRIANGLES, nq * 6, GL_UNSIGNED_SHORT, NULL); g_tris += nq * 2; g_by[s_now] += nq * 2; g_calls++;
}
void gl_bind(int unit, GLenum kind, GLuint t) {
    if (g_off & 0x400 && kind == GL_TEXTURE_2D && t) for (int i = T_ROCK_A; i <= T_SKY; i++) if (g_tex[i] == t) { static GLuint tiny; if (!tiny) { static const uint8_t px[4 * 4 * 3] = { 128, 128, 128 }; int o = g_off; g_off = 0; tiny = gl_tex(0, 4, 4, px, true, false); g_off = o; } t = tiny; }
    glActiveTexture(GL_TEXTURE0 + (GLenum)unit); glBindTexture(kind, t); }
GLuint gl_tex(int kind, int w, int h, const uint8_t *px, bool rep, bool mips)
{
    static const GLenum f[] = { GL_RGB, GL_RGBA, GL_LUMINANCE_ALPHA }; GLuint t; GLint wrap = rep ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glGenTextures(1, &t); gl_bind(0, GL_TEXTURE_2D, t); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)f[kind], w, h, 0, f[kind], GL_UNSIGNED_BYTE, px);
    if (kind == 0 && rep) {                                 /* the ground: 16 bits a point are half the memory traffic; dithered */
        uint16_t *q = malloc((size_t)w * h * 2); static const uint8_t di[4] = { 0, 4, 6, 2 };
        if (q) { for (int i = 0; i < w * h; i++) { int e = di[(i & 1) | (i / w & 1) << 1], a[3]; for (int k = 0; k < 3; k++) { a[k] = px[i * 3 + k] + (k == 1 ? e / 2 : e); if (a[k] > 255) a[k] = 255; } q[i] = (uint16_t)(a[0] >> 3 << 11 | a[1] >> 2 << 5 | a[2] >> 3); } glPixelStorei(GL_UNPACK_ALIGNMENT, 2); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, q); free(q); }
    }
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    if (mips && rep && g_aniso > 1 && strstr((const char *)glGetString(GL_EXTENSIONS), "GL_EXT_texture_filter_anisotropic")) glTexParameterf(GL_TEXTURE_2D, 0x84FE, g_aniso);      /* the ground stays sharp far ahead, though it is seen at a low angle */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return t;
}
GLuint gl_cube(int n, uint8_t *const face[6])
{
    GLuint t; glGenTextures(1, &t); gl_bind(0, GL_TEXTURE_CUBE_MAP, t); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int i = 0; i < 6; i++) glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)i, 0, GL_RGB, n, n, 0, GL_RGB, GL_UNSIGNED_BYTE, face[i]);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

/* ── the scene's own picture ──
   A display with 4 samples makes this driver store all four and join them in a pass of its own, 5 ms at 640x480 on the ROCK 2F.
   Drawn into a texture with EXT_multisampled_render_to_texture, the GPU joins them in its tile memory. */
const size_wh_t k_size[NSIZES] = { { 640, 480, "640 X 480" }, { 800, 600, "800 X 600" }, { 1024, 768, "1024 X 768" }, { 1280, 720, "1280 X 720" }, { 1280, 960, "1280 X 960" }, { 1920, 1080, "1920 X 1080" } };      /* by the number of points; each with its own number of lines */
float g_wide = 1;
int g_size = -1, g_nsizes = 1, g_try; static int s_w = W, s_h = H;      /* what is drawn now */
int gl_size_of(int lines) { for (int i = 0; i < NSIZES; i++) if (k_size[i].h == lines) return i; return -1; }
static GLuint s_fb, s_ftex, s_frb; static void (*s_discard)(GLenum, GLsizei, const GLenum *);
static void scene_open(void)
{
    typedef void (*rbs_t)(GLenum, GLsizei, GLenum, GLsizei, GLsizei); typedef void (*ft_t)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
    const char *x = (const char *)glGetString(GL_EXTENSIONS); bool ext = x && strstr(x, "GL_EXT_multisampled_render_to_texture");
    rbs_t rbs = ext ? (rbs_t)papp_gpu()->get_proc("glRenderbufferStorageMultisampleEXT") : NULL; ft_t ft = ext ? (ft_t)papp_gpu()->get_proc("glFramebufferTexture2DMultisampleEXT") : NULL; if (!rbs || !ft) ext = false;
    papp_log("spacekarting: smoothing in the tiles: %s\n", ext ? "yes" : "no"); if (g_samples == 5) return; if (g_samples < 4) ext = false;
    if (x && strstr(x, "GL_EXT_discard_framebuffer")) s_discard = (__typeof__(s_discard))papp_gpu()->get_proc("glDiscardFramebufferEXT");
    GLenum d24 = strstr(x, "GL_OES_depth24") ? 0x81A6 : GL_DEPTH_COMPONENT16;    /* 16 bits are too few for a view from 0.35 to 1200 m */
    glGenTextures(1, &s_ftex); gl_bind(0, GL_TEXTURE_2D, s_ftex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s_w, s_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &s_fb); glBindFramebuffer(GL_FRAMEBUFFER, s_fb); glGenRenderbuffers(1, &s_frb); glBindRenderbuffer(GL_RENDERBUFFER, s_frb);
    if (ext) { rbs(GL_RENDERBUFFER, 4, d24, s_w, s_h); ft(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_ftex, 0, 4); }
    else { glRenderbufferStorage(GL_RENDERBUFFER, d24, s_w, s_h); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_ftex, 0); }
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s_frb); GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER); if (st != GL_FRAMEBUFFER_COMPLETE) { papp_log("spacekarting: scene picture: %x\n", st); s_fb = 0; }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
static void scene_close(void) { if (s_fb) glDeleteFramebuffers(1, &s_fb); if (s_frb) glDeleteRenderbuffers(1, &s_frb); if (s_ftex) glDeleteTextures(1, &s_ftex); s_fb = s_frb = s_ftex = 0; }
void gl_scene(bool on)
{
    if (!s_fb) return;
    if (!on && s_discard) { static const GLenum d[] = { GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT }; s_discard(GL_FRAMEBUFFER, 2, d); }      /* else all of it, four samples a point, is written to memory */
    glBindFramebuffer(GL_FRAMEBUFFER, on ? s_fb : 0); if (on) return;
    static const fv_t q[4] = { { { -1, -1, 0 }, { 0, 0 }, { 255, 255, 255, 255 } }, { { 1, -1, 0 }, { 1, 0 }, { 255, 255, 255, 255 } }, { { 1, 1, 0 }, { 1, 1 }, { 255, 255, 255, 255 } }, { { -1, 1, 0 }, { 0, 1 }, { 255, 255, 255, 255 } } };
    glClear(GL_COLOR_BUFFER_BIT); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDepthMask(GL_TRUE); s_now = -1; gl_use(PR_POST); gl_bind(0, GL_TEXTURE_2D, s_ftex); int o = g_off; g_off = 0; gl_fx(q, 1); g_off = o;
}

void gl_whole(void) { glViewport(0, 0, s_w, s_h); }
bool gl_open(void)
{
    const papp_if_gpu_t *G = papp_gpu(); papp_gpu_info_t info;
    if (!G || G->info(&info) != PAPP_E_OK) return false;
    /* no more than the board's profile thinks good for it; "size" on the command line may ask for more */
    while (g_nsizes < NSIZES && k_size[g_nsizes].w * k_size[g_nsizes].h <= info.safe_w * info.safe_h * 6 / 5) g_nsizes++;      /* a little more, for 1280x720 where 1024x768 is good; it has to be chosen */
    if (g_try) { g_size = g_try; if (g_nsizes <= g_size) g_nsizes = g_size + 1; } if (g_size < 0 || g_size >= g_nsizes) for (g_size = g_nsizes - 1; g_size && k_size[g_size].w * k_size[g_size].h > info.safe_w * info.safe_h;) g_size--; s_w = k_size[g_size].w; s_h = k_size[g_size].h; g_wide = (float)(s_w * H) / (float)(s_h * W);
    papp_gpu_cfg_t c = { .width = (uint16_t)s_w, .height = (uint16_t)s_h, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_XRGB8888, .depth_bits = (uint8_t)(g_samples == 5 ? 24 : 0), .samples = (uint8_t)(g_samples == 5 ? 4 : 0), .scale = PAPP_SCALE_FIT_ASPECT, .swap_interval = (int8_t)g_swap };
    if (G->create(&c, NULL, &s_gl) != PAPP_E_OK) return false;
    papp_log("spacekarting: %s, %dx%d, %d samples\n", info.renderer, s_w, s_h, g_samples); scene_open();
    glViewport(0, 0, s_w, s_h); glDisable(GL_DITHER);
    return programs();
}
void gl_size(void)
{
    const size_wh_t *z = &k_size[g_size]; if (z->w == s_w && z->h == s_h) return;
    if (papp_gpu()->resize(s_gl, (uint16_t)z->w, (uint16_t)z->h) != PAPP_E_OK) { papp_log("spacekarting: no %dx%d here\n", z->w, z->h); g_size = gl_size_of(s_h); return; }
    s_w = z->w; s_h = z->h; g_wide = (float)(s_w * H) / (float)(s_h * W); scene_close(); scene_open(); glViewport(0, 0, s_w, s_h); papp_log("spacekarting: now %dx%d\n", s_w, s_h);
}
void gl_close(void) { if (s_gl) papp_gpu()->destroy(s_gl); s_gl = NULL; }
bool gl_show(void) { return papp_gpu()->present(s_gl, 0) == PAPP_E_OK; }
