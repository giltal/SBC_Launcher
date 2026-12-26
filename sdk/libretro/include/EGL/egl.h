/* The little of EGL that a core may ask for. Apps have no EGL: the launcher owns the display, and papp_gpu() gives the
 * context and the functions. There are no EGL extensions here. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef void *EGLDisplay, *EGLSurface, *EGLContext, *EGLImageKHR, *EGLSyncKHR, *EGLClientBuffer;
typedef int EGLint;
typedef unsigned EGLBoolean, EGLenum;
typedef void *EGLNativeDisplayType;
typedef void (*__eglMustCastToProperFunctionPointerType)(void);
#define EGL_NO_DISPLAY ((EGLDisplay)0)
#define EGL_DEFAULT_DISPLAY ((EGLNativeDisplayType)0)
#define EGL_EXTENSIONS 0x3055
#define EGLAPIENTRYP *
typedef unsigned long long EGLuint64NV;
typedef EGLuint64NV (*PFNEGLGETSYSTEMTIMENVPROC)(void);
typedef EGLuint64NV (*PFNEGLGETSYSTEMTIMEFREQUENCYNVPROC)(void);
void *emu_gl_proc(const char *name);       /* host.c */
static inline __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *n) { return (__eglMustCastToProperFunctionPointerType)emu_gl_proc(n); }
static inline EGLDisplay eglGetDisplay(EGLNativeDisplayType d) { (void)d; return EGL_NO_DISPLAY; }
static inline EGLDisplay eglGetCurrentDisplay(void) { return EGL_NO_DISPLAY; }
static inline const char *eglQueryString(EGLDisplay d, EGLint n) { (void)d; (void)n; return ""; }
static inline EGLint eglGetError(void) { return 0x3000; }
#ifdef __cplusplus
}
#endif
