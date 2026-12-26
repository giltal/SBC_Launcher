# 3D games: the e3d engine on the GPU

The P4's 3D games use the owner's engine, [ESP32_P4_3D_Engine](https://github.com/giltal/ESP32_P4_3D_Engine), which draws with the CPU.
Here the GPU draws. A game's source and the engine's stay as they are; only the build differs:

    python3 sdk/tools/papp_build.py ../ESP32_P4_3D_Engine/game/spacekarting/build.py

`papp_build.py` sees `e3d_render.c` among the sources and adds `sdk/e3d/e3d_gl.c`. With `PAPP_E3D=cpu` it leaves the engine alone.
An app whose board has no usable GPU falls back to the CPU by itself.

## How it works

- `e3d_draw()` notes the objects, as before. After `e3d_end()` the game's picture is filled with one odd colour. The game writes its texts and
  menus over it as always. When it shows the picture, a thread draws the noted scene with the GPU and lays the picture over it: the odd colour is clear,
  and where the game darkened it (a pause menu, a box behind text) it is dark glass.
- The scene is drawn finer than the game's picture: three times each way for a 400x240 game, 1200x720. Texts keep the game's own size.
- Meshes go to the GPU when first drawn. A mesh that changes must go through `e3d_mesh_finish()` again.
- Order and formulas are those of `e3d_render.c`: floor, shadows on it (each place darkened once), objects, glow; fog in all.

## What differs from the CPU's picture

- Colours run across a triangle in perspective, not straight across the screen. It shows only on large triangles seen at a slant.
- No dither pattern and no steps in fog: the picture has 8 bits a colour.
- The glow is thinned by the fog at the light's distance, not at that of what is behind it.
- "Fast" quality means flat colours and no fog, as before, but not fewer pixels.
- A game that reads the 3D picture back from its memory finds the odd colour there. Copying and darkening it is fine; none of the games does more.
- Not on the GPU's surface: `papp_disp_blit` and `papp_disp_blit_yuv`. They answer `PAPP_E_UNSUPPORTED`. None of the games uses them.

`tests/apps/e3d_test.c` draws eleven scenes both ways in one program and compares them, on the PC and on the board.
