/* Put before e3d.c and e3d_render.c of the engine: what e3d_gl.c takes over keeps its first version under another name,
 * for boards where the GPU cannot be used and to compare the two pictures. */
#pragma once
#define e3d_create              e3d_soft_create
#define e3d_destroy             e3d_soft_destroy
#define e3d_set_focal           e3d_soft_set_focal
#define e3d_set_background      e3d_soft_set_background
#define e3d_set_background_rows e3d_soft_set_background_rows
#define e3d_begin               e3d_soft_begin
#define e3d_draw                e3d_soft_draw
#define e3d_draw_light          e3d_soft_draw_light
#define e3d_end                 e3d_soft_end
#define e3d_get_stats           e3d_soft_get_stats
#define e3d_cam                 e3d_soft_cam
#define e3d_light_get           e3d_soft_light_get
#define e3d_params_get          e3d_soft_params_get
#define e3d_camera_move         e3d_soft_camera_move
#define e3d_set_render_scale    e3d_soft_set_render_scale
#define e3d_render_scale        e3d_soft_render_scale
#define e3d_set_quality         e3d_soft_set_quality
#define e3d_quality             e3d_soft_quality
#define e3d_mesh_finish         e3d_soft_mesh_finish
#define e3d_mesh_free           e3d_soft_mesh_free
#define e3d_meshes_free         e3d_soft_meshes_free
#define e3d_sprite_draw         e3d_soft_sprite_draw
#define e3d_sprite_draw_part    e3d_soft_sprite_draw_part
