/* What e3d_gl.c has besides the engine's own calls (e3d.h) and the surface's (game.h). */
#pragma once
#include "papp/papp.h"
#ifdef __cplusplus
extern "C" {
#endif
extern int e3d_gl_zoom;                         /* set before the surface is made: the scene is drawn so many times finer than the picture; 0 = what suits the board */
bool e3d_gl_on(void);                           /* the GPU draws; false: the CPU, as on the P4 */
int  e3d_gl_shot(papp_surface_t *s, const void *pixels, uint16_t *out);      /* for tests: shows a picture and returns what is on the screen, in the picture's size */
#ifdef __cplusplus
}
#endif
