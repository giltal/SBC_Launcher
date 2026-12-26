/* papp/gpu.h - the GPU of the SBC launcher. The app draws with OpenGL ES 2.0 (GLES2/gl2.h) or, where
 * papp_gpu()->info() says so, OpenGL 2.1 (GL/gl.h; define GL_GLEXT_PROTOTYPES first for what came after 1.1).
 * papp_build.py adds the GL functions an app calls. Functions of extensions: papp_gpu()->get_proc().
 *
 *   papp_gpu_cfg_t cfg = { .width = 640, .height = 480, .api = PAPP_GL_ES2, .format = PAPP_PIXFMT_RGB565, .depth_bits = 16, .swap_interval = 1 };
 *   papp_gl_t *gl;
 *   if (!papp_gpu() || papp_gpu()->create(&cfg, NULL, &gl) != PAPP_E_OK) return 1;
 *   do { ... glDrawArrays(...); } while (papp_gpu()->present(gl, 0) == PAPP_E_OK);
 */
#pragma once
#include "papp_abi_sbc.h"
#ifdef __cplusplus
extern "C" {
#endif
const papp_if_gpu_t *papp_gpu(void);         /* NULL: this launcher has no GPU interface */
#ifdef __cplusplus
}
#endif
