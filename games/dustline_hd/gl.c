/* Dustline HD: OpenGL ES 2.0. Everything the shaders do in the fragment part has to do with 16-bit numbers there (Mali-450). */
#include "dl.h"
#include "papp/gpu.h"
#include <stddef.h>
#include <stdlib.h>

GLint g_u[PR_COUNT][U_COUNT];
int g_tris, g_calls, g_samples = 4; bool g_cull = true, g_hud; int g_aniso = 411, g_an_now; int g_by[PR_COUNT], g_off, g_swap = 1, g_try;
static GLuint s_prog[PR_COUNT], s_quads; static int s_now = -1; static papp_gl_t *s_gl;
static const char *const k_un[U_COUNT] = { "uVP", "uM", "uCam", "uSun", "uSunC", "uSky", "uGnd", "uLmap", "uScale", "uFog", "uFogC", "uEmis", "uTint", "uVis", "uTime", "uAlpha", "uDirt", "uT0", "uT1", "uT2", "uT3", "uMorph" };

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
m4 m4_basis(const float p[3], const float f[3], const float u[3])
{
    float r[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] }, l = 1.f / sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]); for (int k = 0; k < 3; k++) r[k] *= l;
    float v[3] = { r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0] };
    return (m4){ { f[0], f[1], f[2], 0, v[0], v[1], v[2], 0, r[0], r[1], r[2], 0, p[0], p[1], p[2], 1 } };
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
/* Hills and road. uT0: colours, uT1: x and y of the relief's normal and its brightness, uT2: the ground beside the road, uT3: the whole stage from above: open sky, sun.
   aC: a tint; for the road the way to its right (x, z), brightness, cover. Each picture has a varying of its own: only so does its place keep all its bits here. */
#define VS_LAND \
    "attribute vec3 aP; attribute vec4 aN, aC; attribute vec2 aT; uniform mat4 uVP; uniform vec3 uCam, uSun, uSky, uGnd, uSunC, uFogC; uniform vec4 uLmap, uScale; uniform vec2 uFog; uniform float uVis; uniform vec4 uMorph;\n" \
    "varying vec2 vS, vG, vM; varying vec3 vL, vA, vB; varying vec4 vF; varying vec4 vC;\n" \
    "void main() {\n" \
    "  vec3 n = normalize(aN.xyz), P = aP; float d = distance(aP, uCam); P.y += LIFT; gl_Position = uVP * vec4(P, 1.0); vM = aP.xz * uLmap.xy + uLmap.zw; float f = clamp(exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0);\n" \
    "  float k = clamp((d - uMorph.z) * uMorph.w, 0.0, 1.0); vec3 FL = vec3(1.0 - k, 0.5 * k, 1.0);\n" \
    "  float nv = clamp(dot(n, (uCam - aP) / d), 0.0, 1.0); nv = 1.0 - nv; nv *= nv; vF = vec4(uFogC * (1.0 - f) + uSky * (uVis * nv * nv * f), f);\n"
/* the land far away has moved to where its coarser self lies (aT.x: by how much) before that one is drawn: nothing jumps */
static const char k_vs_ground[] = "#define LIFT aT.x * clamp((d - uMorph.x) * uMorph.y, 0.0, 1.0)\n" VS_LAND
    "  vS = aP.xz * uScale.xy; vG = aP.xz * uScale.zw; vec3 T = normalize(vec3(n.y, -n.x, 0.0)), B = cross(T, n), l = vec3(dot(uSun, T), dot(uSun, B), dot(uSun, n)); vL = vec3(l.xy * 2.0, l.z - l.x - l.y); vL = vec3(vL.xy * FL.x, vL.z + FL.y * (vL.x + vL.y));\n"
    "  vec3 c = aC.rgb * 2.0 * f; vA = mix(uGnd, uSky, n.y * 0.5 + 0.5) * c; vB = uSunC * c; vC = vec4(1.0);\n}\n";
static const char k_vs_road[] = "#define LIFT 0.0\n" VS_LAND
    "  vS = aT; vG = aP.xz * uScale.xy; vec3 T = vec3(aC.x * 2.0 - 1.0, 0.0, aC.y * 2.0 - 1.0); T = normalize(T - n * dot(T, n)); vec3 B = cross(n, T), l = vec3(dot(uSun, T), dot(uSun, B), dot(uSun, n)); vL = vec3(l.xy * 2.0, l.z - l.x - l.y); vL = vec3(vL.xy * FL.x, vL.z + FL.y * (vL.x + vL.y));\n"
    "  float c = aC.b * 2.0 * f; vA = mix(uGnd, uSky, n.y * 0.5 + 0.5) * c; vB = uSunC * c; vC = vec4(aN.w * 2.0 * vec3(1.0), aC.a);\n}\n";
#define FS_LAND "precision mediump float; varying vec2 vS, vG, vM; varying vec3 vL, vA, vB; varying vec4 vF, vC; uniform sampler2D uT0, uT1, uT2, uT3;\nvoid main() { vec4 l = texture2D(uT3, vM); "
static const char k_fs_ground[] = FS_LAND "vec4 d = texture2D(uT1, vG); gl_FragColor = vec4(texture2D(uT0, vS).rgb * (vA * l.r + vB * (l.a * max(dot(vec3(d.xy, 1.0), vL), 0.0))) * (d.z * 1.5) + vF.rgb, 1.0); }\n";
static const char k_fs_groundfar[] = FS_LAND "gl_FragColor = vec4(texture2D(uT0, vS).rgb * (vA * l.r + vB * (l.a * max(vL.z + 0.5 * (vL.x + vL.y), 0.0))) * 0.75 + vF.rgb, 1.0); }\n";
static const char k_fs_road[] = FS_LAND "vec4 r = texture2D(uT0, vS), d = texture2D(uT1, vS); vec3 c = mix(texture2D(uT2, vG).rgb * vC.rgb, r.rgb, r.a);\n"
    "  gl_FragColor = vec4(c * (vA * l.r + vB * (l.a * max(dot(vec3(d.xy, 1.0), vL), 0.0))) * (d.z * 1.5) + vF.rgb, vC.a); }\n";
static const char k_fs_roadfar[] = FS_LAND "vec4 r = texture2D(uT0, vS); vec3 c = mix(texture2D(uT2, vG).rgb * vC.rgb, r.rgb, r.a);\n"
    "  gl_FragColor = vec4(c * (vA * l.r + vB * (l.a * max(vL.z + 0.5 * (vL.x + vL.y), 0.0))) * 0.75 + vF.rgb, vC.a); }\n";
/* Plants: pictures on crossed sheets; the four samples of a point make their edges soft (alpha to coverage). aN.w: sun, aC.a: how much it sways */
static const char k_vs_card[] =
    "attribute vec3 aP; attribute vec4 aN, aC; attribute vec2 aT; uniform mat4 uVP; uniform vec3 uCam, uSun, uSky, uGnd, uSunC, uFogC; uniform vec2 uFog; uniform float uTime; uniform vec4 uEmis, uMorph; varying vec2 vT; varying vec3 vC, vF;\n"
    "void main() {\n"
    "  vec3 p = aP, n = vec3(aN.x * uEmis.z, aN.y, aN.z * uEmis.z) + vec3(uEmis.x, 0.0, uEmis.y) * (aN.x * 2.0) + vec3(-uEmis.y, 0.0, uEmis.x) * 0.35; p.xz += uEmis.xy * (aN.x * 8.0); float w = aC.a * 0.22; p.x += w * sin(uTime * 1.9 + aP.x * 0.31 + aP.z * 0.17); p.z += w * sin(uTime * 1.5 + aP.z * 0.29); float d = distance(p, uCam); p.y -= uMorph.x * clamp((d - uMorph.z) * uMorph.w, 0.0, 1.0); gl_Position = uVP * vec4(p, 1.0); vT = aT;\n"
    "  float f = clamp(exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0); vF = uFogC * (1.0 - f);\n"      /* far away they rise from the ground, small in the haze, instead of being there at once */
    "  float s = dot(n, uSun), b = max(dot(normalize(p - uCam), uSun), 0.0); vC = aC.rgb * 2.0 * f * (mix(uGnd, uSky, n.y * 0.5 + 0.5) + uSunC * (aN.w * (max(s * 0.6 + 0.4, 0.0) + 0.5 * b * b * b)));\n}\n";
static const char k_fs_card[] = "precision mediump float; varying vec2 vT; varying vec3 vC, vF; uniform sampler2D uT0;\n"
    "void main() { vec4 t = texture2D(uT0, vT); if (t.a < 0.2) discard; gl_FragColor = vec4(t.rgb * vC + vF, clamp(t.a * 2.4 - 0.7, 0.0, 1.0)); }\n";
/* The car and all other models: uT1 is the paint (its alpha: gloss), uT0 what is around, for the paint to mirror */
static const char k_vs_model[] =
    "attribute vec3 aP; attribute vec4 aN, aC, aM; attribute vec2 aT; uniform mat4 uVP, uM; uniform vec3 uCam, uSun, uSunC, uSky, uGnd; uniform vec2 uFog; uniform float uVis, uDirt; uniform vec4 uEmis;\n"
    "varying vec3 vC, vR; varying vec4 vK; varying vec2 vT; varying float vG;\n"
    "void main() {\n"
    "  vec4 p = uM * vec4(aP, 1.0); vec3 n = normalize(mat3(uM[0].xyz, uM[1].xyz, uM[2].xyz) * aN.xyz), v = uCam - p.xyz; gl_Position = uVP * p; vT = aT;\n"
    "  float d = length(v); v /= d; float nv = max(dot(n, v), 0.0), f = 1.0 - nv; vR = 2.0 * dot(n, v) * n - v;\n"
    "  vec3 li = mix(uGnd, uSky, n.y * 0.5 + 0.5) * (0.35 + 0.65 * aN.w) + uSunC * (max(dot(n, uSun), 0.0) * uVis);\n"
    "  float h = fract(sin(dot(aP, vec3(12.9, 78.2, 37.7))) * 43.7), q = clamp(uDirt * 1.5 - aP.y * 1.25 + h * 0.4 * uDirt - aP.x * 0.10, 0.0, 0.92) * aM.w * step(0.001, uDirt);\n"
    "  vC = aC.rgb * (li * (1.0 - aM.x * 0.35) + aM.y * 2.0 * uEmis.x) + uEmis.yzw; vG = 0.55 * aM.x;\n"
    "  vK = vec4(aM.x * (0.16 + 0.84 * f * f * f) * 1.25 * (1.0 - q), clamp(1.0 - exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0) * (1.0 - aM.y), q, 1.0);\n"
    "}\n";
static const char k_fs_model[] =
    "precision mediump float; varying vec3 vC, vR; varying vec4 vK; varying vec2 vT; uniform samplerCube uT0; uniform sampler2D uT1; uniform vec3 uFogC, uTint; uniform float uAlpha;\n"
    "void main() { vec3 r = textureCube(uT0, vR).rgb; vec4 t = texture2D(uT1, vT); gl_FragColor = vec4(mix(vC * mix(t.rgb, uTint, vK.z) + r * r * (vK.x * t.a * 1.7), uFogC, vK.y), uAlpha); }\n";
/* Things that are light, and the ghost: white where they face the camera, or (uTint.a below 0) at their rim */
static const char k_vs_glow[] =
    "attribute vec3 aP; attribute vec4 aN, aC; uniform mat4 uVP, uM; uniform vec3 uCam; uniform vec4 uTint; varying vec3 vC;\n"
    "void main() {\n"
    "  vec4 p = uM * vec4(aP, 1.0); gl_Position = uVP * p; vec3 v = normalize(uCam - p.xyz);\n"
    "  float k = abs(dot(normalize(mat3(uM[0].xyz, uM[1].xyz, uM[2].xyz) * aN.xyz), v)), r = 1.0 - k; vC = uTint.a < 0.0 ? uTint.rgb * (0.10 + 1.1 * r * r) : mix(uTint.rgb, vec3(1.0), k * k * k * uTint.a);\n"
    "}\n";
static const char k_fs_glow[] = "precision mediump float; varying vec3 vC; uniform float uAlpha; void main() { gl_FragColor = vec4(vC * uAlpha, 0.0); }\n";
static const char k_vs_tex[] =
    "attribute vec3 aP; attribute vec4 aC; attribute vec2 aT; uniform mat4 uVP; varying vec2 vT; varying vec4 vC;\n"
    "void main() { gl_Position = uVP * vec4(aP, 1.0); vT = aT; vC = aC; }\n";
static const char k_fs_tex[] =
    "precision mediump float; varying vec2 vT; varying vec4 vC; uniform sampler2D uT0; void main() { vec4 t = texture2D(uT0, vT); gl_FragColor = vec4(t.rgb * vC.rgb * t.a, t.a * vC.a); }\n";
static const char k_vs_water[] =
    "attribute vec3 aP; attribute vec4 aC; attribute vec2 aT; uniform mat4 uVP; uniform vec3 uCam; uniform vec2 uFog; uniform float uTime;\n"
    "varying vec2 vA, vB; varying vec3 vV; varying vec4 vC;\n"
    "void main() {\n"
    "  gl_Position = uVP * vec4(aP, 1.0); vA = aT * vec2(1.0, 0.8) + vec2(uTime * 0.021, 0.0); vB = aT * vec2(1.7, 1.9) + vec2(uTime * 0.013, uTime * 0.019);\n"
    "  vec3 v = aP - uCam; float d = length(v); vV = v / d; vC = vec4(clamp(1.0 - exp2(-d * d * uFog.x - d * uFog.y), 0.0, 1.0), aC.r, 0.0, aC.a);\n"
    "}\n";
static const char k_fs_water[] =
    "precision mediump float; varying vec2 vA, vB; varying vec3 vV; varying vec4 vC; uniform sampler2D uT1; uniform samplerCube uT0; uniform vec3 uFogC, uTint; uniform float uVis;\n"
    "void main() {\n"
    "  vec2 n = (texture2D(uT1, vA).xy + texture2D(uT1, vB).xy - 1.0) * uVis; float f = 1.0 + vV.y; f = 0.10 + 0.90 * f * f;\n"
    "  vec3 e = textureCube(uT0, vec3(vV.x + n.x, abs(vV.y) + 0.04, vV.z + n.y)).rgb; float a = vC.a;\n"
    "  gl_FragColor = vec4(mix(mix(uTint * (0.8 + n.x + 0.4 * vC.g), e, f) + e * e * e * f * 0.5, uFogC, vC.r) * a, a);\n"
    "}\n";
static const char k_vs_sky[] = "attribute vec3 aP; attribute vec2 aT; uniform mat4 uVP; varying vec2 vT; void main() { vec4 p = uVP * vec4(aP, 1.0); gl_Position = vec4(p.xy, p.w * 0.999999, p.w); vT = aT; }\n";
static const char k_fs_sky[] = "precision mediump float; varying vec2 vT; uniform sampler2D uT0; void main() { gl_FragColor = texture2D(uT0, vT); }\n";
/* The car as the sun sees it, laid flat on the ground */
static const char k_vs_shadow[] = "attribute vec3 aP; uniform mat4 uM; uniform vec3 uSun; uniform vec2 uScale; void main() { vec3 p = (uM * vec4(aP, 1.0)).xyz; gl_Position = vec4((p.xz - uSun.xz * (max(p.y, 0.0) / uSun.y)) * uScale, 0.0, 1.0); }\n";
static const char k_fs_shadow[] = "precision mediump float; void main() { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); }\n";
static const char k_vs_post[] = "attribute vec3 aP; attribute vec2 aT; varying vec2 vT; void main() { gl_Position = vec4(aP, 1.0); vT = aT; }\n";
static const char k_fs_post[] = "precision mediump float; varying vec2 vT; uniform sampler2D uT0; void main() { gl_FragColor = vec4(texture2D(uT0, vT).rgb, 1.0); }\n";

enum { A_P, A_N, A_C, A_T, A_M };
static GLuint shader(GLenum kind, const char *src)
{
    GLint ok; char log[600]; GLuint h = glCreateShader(kind);
    glShaderSource(h, 1, &src, NULL); glCompileShader(h); glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(h, sizeof log, NULL, log); papp_log("dustline_hd: shader: %s\n%s\n", log, src); }
    return h;
}
static bool programs(void)
{
    static const char *const k[PR_COUNT][2] = { { k_vs_road, k_fs_road }, { k_vs_road, k_fs_roadfar }, { k_vs_ground, k_fs_ground }, { k_vs_ground, k_fs_groundfar }, { k_vs_card, k_fs_card }, { k_vs_model, k_fs_model }, { k_vs_glow, k_fs_glow },
        { k_vs_tex, k_fs_tex }, { k_vs_water, k_fs_water }, { k_vs_sky, k_fs_sky }, { k_vs_shadow, k_fs_shadow }, { k_vs_post, k_fs_post } };
    for (int i = 0; i < PR_COUNT; i++) {
        GLint ok; GLuint p = s_prog[i] = glCreateProgram(), a = shader(GL_VERTEX_SHADER, k[i][0]), b = shader(GL_FRAGMENT_SHADER, k[i][1]);
        glAttachShader(p, a); glAttachShader(p, b); glDeleteShader(a); glDeleteShader(b);
        glBindAttribLocation(p, A_P, "aP"); glBindAttribLocation(p, A_N, "aN"); glBindAttribLocation(p, A_C, "aC"); glBindAttribLocation(p, A_T, "aT"); glBindAttribLocation(p, A_M, "aM");
        glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { char log[600]; glGetProgramInfoLog(p, sizeof log, NULL, log); papp_log("dustline_hd: program %d: %s\n", i, log); return false; }
        glUseProgram(p);
        for (int u = 0; u < U_COUNT; u++) g_u[i][u] = glGetUniformLocation(p, k_un[u]);
        glUniform1i(g_u[i][U_T0], 0); glUniform1i(g_u[i][U_T1], 1); glUniform1i(g_u[i][U_T2], 2); glUniform1i(g_u[i][U_T3], 3); glUniform1f(g_u[i][U_ALPHA], 1);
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
    attr(A_C, 4, GL_UNSIGNED_BYTE, true, sizeof(mv_t), offsetof(mv_t, c)); attr(A_M, 4, GL_UNSIGNED_BYTE, true, sizeof(mv_t), offsetof(mv_t, m)); attr(A_T, 2, GL_FLOAT, false, sizeof(mv_t), offsetof(mv_t, t));
    draw(m);
}
void gl_draw_world(const mesh_t *m)
{
    if (!m->ni) return;
    glBindBuffer(GL_ARRAY_BUFFER, m->vb); attr(A_P, 3, GL_FLOAT, false, sizeof(wv_t), 0); attr(A_N, 4, GL_BYTE, true, sizeof(wv_t), offsetof(wv_t, n));
    attr(A_C, 4, GL_UNSIGNED_BYTE, true, sizeof(wv_t), offsetof(wv_t, c)); attr(A_T, 2, GL_FLOAT, false, sizeof(wv_t), offsetof(wv_t, t)); attrs_off(A_M, A_M);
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
    attrs_off(A_N, A_N); attrs_off(A_M, A_M);
    if (left_out()) return;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_quads); glDrawElements(GL_TRIANGLES, nq * 6, GL_UNSIGNED_SHORT, NULL); g_tris += nq * 2; g_by[s_now] += nq * 2; g_calls++;
}
void gl_bind(int unit, GLenum kind, GLuint t) {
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
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? (kind != TX_RGB && rep && w == h ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR) : GL_LINEAR);      /* reliefs: one step of size is enough, and twice as fast */
    if (mips && rep && g_an_now > 1 && strstr((const char *)glGetString(GL_EXTENSIONS), "GL_EXT_texture_filter_anisotropic")) glTexParameterf(GL_TEXTURE_2D, 0x84FE, (float)g_an_now);      /* the road stays sharp far ahead, though it is seen at a low angle */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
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
int g_size = -1, g_nsizes = 1; static int s_w = W, s_h = H;      /* what is drawn now */
static GLuint s_fb, s_ftex, s_frb; static void (*s_discard)(GLenum, GLsizei, const GLenum *);
static void scene_open(void)
{
    typedef void (*rbs_t)(GLenum, GLsizei, GLenum, GLsizei, GLsizei); typedef void (*ft_t)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
    const char *x = (const char *)glGetString(GL_EXTENSIONS); bool ext = x && strstr(x, "GL_EXT_multisampled_render_to_texture");
    rbs_t rbs = ext ? (rbs_t)papp_gpu()->get_proc("glRenderbufferStorageMultisampleEXT") : NULL; ft_t ft = ext ? (ft_t)papp_gpu()->get_proc("glFramebufferTexture2DMultisampleEXT") : NULL; if (!rbs || !ft) ext = false;
    papp_log("dustline_hd: smoothing in the tiles: %s\n", ext ? "yes" : "no"); if (g_samples == 5) return; if (g_samples < 4) ext = false;
    if (x && strstr(x, "GL_EXT_discard_framebuffer")) s_discard = (__typeof__(s_discard))papp_gpu()->get_proc("glDiscardFramebufferEXT");
    GLenum d24 = strstr(x, "GL_OES_depth24") ? 0x81A6 : GL_DEPTH_COMPONENT16;    /* 16 bits are too few for a view from 0.35 to 1200 m */
    glGenTextures(1, &s_ftex); gl_bind(0, GL_TEXTURE_2D, s_ftex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s_w, s_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &s_fb); glBindFramebuffer(GL_FRAMEBUFFER, s_fb); glGenRenderbuffers(1, &s_frb); glBindRenderbuffer(GL_RENDERBUFFER, s_frb);
    if (ext) { rbs(GL_RENDERBUFFER, 4, d24, s_w, s_h); ft(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_ftex, 0, 4); }
    else { glRenderbufferStorage(GL_RENDERBUFFER, d24, s_w, s_h); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_ftex, 0); }
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s_frb); GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER); if (st != GL_FRAMEBUFFER_COMPLETE) { papp_log("dustline_hd: scene picture: %x\n", st); s_fb = 0; }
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

/* ── the car's shadow: a picture of 256 x 256, drawn anew for every picture ── */
#define SHN 256
static GLuint s_sfb, s_stex;
GLuint gl_shadow_tex(void) { return s_stex; }
static void shadow_open(void)
{
    typedef void (*ft_t)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei); const char *x = (const char *)glGetString(GL_EXTENSIONS); ft_t ft = x && strstr(x, "GL_EXT_multisampled_render_to_texture") && g_samples == 4 ? (ft_t)papp_gpu()->get_proc("glFramebufferTexture2DMultisampleEXT") : NULL;
    glGenTextures(1, &s_stex); gl_bind(0, GL_TEXTURE_2D, s_stex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, SHN, SHN, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &s_sfb); glBindFramebuffer(GL_FRAMEBUFFER, s_sfb);
    if (ft) ft(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_stex, 0, 4); else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_stex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { papp_log("dustline_hd: no picture for the shadow\n"); glDeleteFramebuffers(1, &s_sfb); s_sfb = 0; }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
void gl_shadow(bool on)
{
    if (!s_sfb) return;
    glBindFramebuffer(GL_FRAMEBUFFER, on ? s_sfb : 0); if (!on) { glViewport(0, 0, s_w, s_h); return; }
    glViewport(0, 0, SHN, SHN); glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); gl_use(PR_SHADOW);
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
    papp_log("dustline_hd: %s, %dx%d, %d samples\n", info.renderer, s_w, s_h, g_samples); scene_open(); shadow_open();
    glViewport(0, 0, s_w, s_h); glDisable(GL_DITHER);
    return programs();
}
void gl_size(void)
{
    const size_wh_t *z = &k_size[g_size]; if (z->w == s_w && z->h == s_h) return;
    if (papp_gpu()->resize(s_gl, (uint16_t)z->w, (uint16_t)z->h) != PAPP_E_OK) { papp_log("dustline_hd: no %dx%d here\n", z->w, z->h); for (int i = 0; i < NSIZES; i++) if (k_size[i].h == s_h) g_size = i; return; }
    s_w = z->w; s_h = z->h; g_wide = (float)(s_w * H) / (float)(s_h * W); scene_close(); scene_open(); glViewport(0, 0, s_w, s_h); papp_log("dustline_hd: now %dx%d\n", s_w, s_h);
}
void gl_close(void) { if (s_gl) papp_gpu()->destroy(s_gl); s_gl = NULL; }
bool gl_show(void) { return papp_gpu()->present(s_gl, 0) == PAPP_E_OK; }
