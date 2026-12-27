/* papp_abi_sbc.h - what the SBC launcher adds to papp_abi.h (ABI 2.x, shared with the P4) */
#pragma once
#include "papp_abi.h"
#ifdef __cplusplus
extern "C" {
#endif

/* -- Module: replaces the PAP2 container. An app is an ELF shared object. -- */
#define PAPP_MODULE_MAGIC  PAPP_FOURCC('P', 'A', 'P', 'M')
#define PAPP_MODULE_FMT    1

enum {                                     /* papp_module_t.clock: the processor while the app runs */
    PAPP_CLOCK_AUTO   = 0,                 /* as fast as it has to be: right for almost every app     */
    PAPP_CLOCK_STEADY = 1,                 /* never slow: for short, heavy work in every picture      */
    PAPP_CLOCK_FULL   = 2,                 /* always at its fastest: warm, only if it helps           */
};

/* papp_module_t.menu: what "Game menu" in the HOME menu presses for the first player, for a moment. 0: the app has no
 * menu of its own. PAPP_BTN_MENU is on no pad; an app that names it also sees a touch at the left edge of the screen,
 * which is how the P4's emulators know it. */
#define PAPP_BTN_MENU      (1u << 31)

typedef struct {
    uint32_t               magic;          /* PAPP_MODULE_MAGIC                    */
    uint16_t               fmt_version;    /* PAPP_MODULE_FMT                      */
    uint16_t               import_count;
    papp_import_t         *imports;        /* same record as on the P4             */
    const papp_manifest_t *manifest;       /* same record as on the P4             */
    int                  (*main)(int argc, char **argv);
    uintptr_t              clock;          /* PAPP_CLOCK_*; an older launcher ignores it */
    uintptr_t              menu;           /* PAPP_BTN_*, or 0                     */
    const void            *reserved[2];
} papp_module_t;

/* Exported by lx-run. The SDK calls it from its first constructor, so every
 * interface is bound before any C++ global constructor of the app runs.
 * Does not return if a REQUIRED interface is missing: lx-run reports it and exits. */
void papp_host_bind(papp_module_t *mod);

/* -- GPU interface ------------------------------------------------------- */
#define PAPP_IF_GPU        PAPP_FOURCC('G', 'P', 'U', ' ')
#define PAPP_IF_GPU_VER    1

enum {                                     /* papp_gpu_cfg_t.api                   */
    PAPP_GL_ES2  = 1,                      /* OpenGL ES 2.0: every board has it    */
    PAPP_GL_ES3  = 2,                      /* OpenGL ES 3.x: optional              */
    PAPP_GL_21   = 3,                      /* desktop OpenGL 2.1 subset: optional  */
};
#define PAPP_GL_HAS(info, api)   (((info)->api_mask >> (api)) & 1u)

enum { PAPP_PIXFMT_XRGB8888 = 2 };         /* PAPP_PIXFMT_RGB565 = 1 is in papp_abi.h */

enum {                                     /* papp_gpu_info_t.limits               */
    PAPP_GPU_FRAG_FP16      = 1u << 0,     /* highp in fragment shaders is only 16-bit */
    PAPP_GPU_NO_VERTEX_TEX  = 1u << 1,     /* no texture reads in vertex shaders   */
    PAPP_GPU_INDEX_16BIT    = 1u << 2,     /* no 32-bit element indices            */
    PAPP_GPU_NPOT_LIMITED   = 1u << 3,     /* NPOT textures: clamp, no mipmaps     */
};

typedef struct {
    uint32_t api_mask;                     /* 1 << PAPP_GL_*                       */
    uint32_t limits;                       /* PAPP_GPU_*                           */
    uint16_t max_texture;                  /* pixels per side                      */
    uint16_t safe_w, safe_h;               /* render size the board profile suggests */
    uint8_t  tier;                         /* 0 = Utgard class, 1 = G31, 2 = faster */
    uint8_t  max_samples;                  /* 1 = no MSAA                          */
    char     renderer[64];                 /* "Mali450": for logs, not behaviour   */
    char     gl21_provider[16];            /* "mesa", "gl4es" or ""                */
    uint32_t reserved[8];
} papp_gpu_info_t;

typedef struct {
    uint16_t width, height;                /* what the app draws                   */
    uint8_t  api;                          /* PAPP_GL_*                            */
    uint8_t  format;                       /* PAPP_PIXFMT_*                        */
    uint8_t  depth_bits;                   /* 0, 16 or 24                          */
    uint8_t  stencil_bits;                 /* 0 or 8                               */
    uint8_t  samples;                      /* 0 / 1 = off, 4                       */
    uint8_t  scale;                        /* PAPP_SCALE_*, done by the display    */
    uint8_t  buffers;                      /* 2 or 3; 0 = 3                        */
    uint8_t  swap_interval;                /* 0 = newest frame wins, 1 = every vblank, 2 = every 2nd */
    uint32_t flags;                        /* 0                                    */
    uint32_t reserved[4];
} papp_gpu_cfg_t;

typedef struct {
    uint64_t frames, dropped;              /* presented; replaced before being shown */
    uint32_t last_present_us;              /* present() to on screen               */
    uint32_t wait_us;                      /* time present() blocked, last frame   */
    uint32_t reserved[6];
} papp_gpu_stats_t;

typedef struct papp_gl papp_gl_t;
typedef void (*papp_gl_proc_t)(void);

typedef struct {
    papp_iface_hdr_t hdr;
    int   (*info)(papp_gpu_info_t *out);
    /* Creates the context and its default framebuffer (framebuffer 0) and makes it
     * current on this thread. share = an existing context or NULL.                */
    int   (*create)(const papp_gpu_cfg_t *cfg, papp_gl_t *share, papp_gl_t **out);
    /* A context without a framebuffer, for a loader thread. Shares with share.    */
    int   (*create_worker)(papp_gl_t *share, papp_gl_t **out);
    void  (*destroy)(papp_gl_t *gl);
    int   (*make_current)(papp_gl_t *gl);              /* NULL = release           */
    papp_gl_proc_t (*get_proc)(const char *name);      /* NULL if not there        */
    /* Shows the frame. PAPP_E_EXIT once the app is asked to exit.                 */
    int   (*present)(papp_gl_t *gl, uint32_t flags);
    /* New render size from the next frame on; the display rescales (dynamic resolution). */
    int   (*resize)(papp_gl_t *gl, uint16_t width, uint16_t height);
    int   (*stats)(papp_gl_t *gl, papp_gpu_stats_t *out);
} papp_if_gpu_t;

/* Same bytes on arm64 and armhf: these cross no process, but tools read them.     */
#ifndef __cplusplus
_Static_assert(sizeof(papp_gpu_info_t) == 128, "papp_gpu_info_t");
_Static_assert(sizeof(papp_gpu_cfg_t)  == 32,  "papp_gpu_cfg_t");
#endif
#ifdef __cplusplus
}
#endif
