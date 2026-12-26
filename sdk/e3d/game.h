/* Put before the files of an e3d game (papp_build.py does it): the game's surface becomes one that the GPU draws. The game
 * itself stays as it is. */
#pragma once
#include "papp/papp.h"
#ifdef __cplusplus
extern "C" {
#endif
papp_surface_t *e3d_gl_surface_create(const papp_surface_cfg_t *cfg);
void  e3d_gl_surface_destroy(papp_surface_t *s);
void *e3d_gl_lock(papp_surface_t *s, int *stride_px);
int   e3d_gl_present(papp_surface_t *s);
int   e3d_gl_present_ext(papp_surface_t *s, const void *pixels);
int   e3d_gl_touch(papp_surface_t *s, papp_touch_point_t *pts, int max);
int   e3d_gl_blit(papp_surface_t *s, const papp_blit_t *b);
int   e3d_gl_fill(papp_surface_t *s, int x, int y, int w, int h, uint16_t color);
int   e3d_gl_blit_yuv(papp_surface_t *s, const papp_yuv_t *f);
#ifdef __cplusplus
}
#endif
#define papp_disp_surface_create  e3d_gl_surface_create
#define papp_disp_surface_destroy e3d_gl_surface_destroy
#define papp_disp_lock            e3d_gl_lock
#define papp_disp_present         e3d_gl_present
#define papp_disp_present_ext     e3d_gl_present_ext
#define papp_disp_touch           e3d_gl_touch
#define papp_disp_blit            e3d_gl_blit
#define papp_disp_fill            e3d_gl_fill
#define papp_disp_blit_yuv        e3d_gl_blit_yuv
