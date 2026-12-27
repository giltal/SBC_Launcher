# Space Karting HD

A fork of the owner's Space Karting (`game/spacekarting` in ESP32_P4_3D_Engine), drawn anew for this board's GPU at 640x480.

    python3 games/spacekarting_hd/build.py

Its id is `giltal.spacekarting_hd` and its data is in `/sd/data/spacekarting_hd`, so it stands beside the original. Whether the two become one is open.

## What is the same, what is new

- Same: the race itself. `sim.c`, `ai.c`, `kart.c`, `items.c`, `track.c` are the original's, without their drawing: speeds, tracks, rivals, items and times are its own.
- New: everything seen and heard. No picture or sound file: models, textures, sky and music are made by the program at its start, in about 5 s on the board.
- Left out: racing between two consoles (the P4's own radio, ESP-NOW, is not here).

| File | |
|---|---|
| `gl.c` | shaders, buffers, the scene's own picture |
| `geo.c`, `models.c` | the modelling kit; karts and drivers in three finenesses, everything else on the track |
| `tex.c` | rock, sand, metal, water, sky, what the paint mirrors |
| `world.c` | the canyon in 128 pieces, tunnels, river; shadows of the sun, worked out once |
| `fx.c`, `render.c` | light, flames, sparks; camera, karts |
| `ui.c`, `audio.c`, `main.c` | display and menus; sound, music; the game's states |

## What the GPU taught us

Measured on the ROCK 2F, 2026-12-27 (`docs/FACTS_ROCK2F.md`). Good for any game that draws into a texture first:

- **Throw the depth buffer away** (`glDiscardFramebufferEXT`) before leaving a framebuffer of your own. Without it the driver writes it to memory, 4 samples a point: 4 ms a picture.
- Smooth edges come from `EXT_multisampled_render_to_texture`, not from a display with 4 samples.
- A triangle costs about 0.15 us, so 40,000 to 50,000 a picture is the limit beside everything else.
- Relief only near the camera: farther away nobody sees it. Its picture must then be as bright on average as no relief at all (`surface()` in `tex.c`), or an edge travels ahead of the camera over the sand.
- Nothing may change its shape at once. Each piece of canyon exists in three finenesses, and every corner knows its place in the next coarser one; the vertex shader moves it there
  before the coarser piece takes over (`q`, `qn`, `qc`, `U_MORPH`). In the vertex shader this costs nearly nothing; the same per point cost 1 to 2 ms a picture.
- The view ends where the haze has covered all, 900 m, not before.
- 16 bits of depth are too few for a view from 0.35 to 1200 m.

## For tests

`auto` the computer drives, `track N`, `driver N`, `laps N`, `rivals N`, `level N`, `skip N` starts N seconds into the race, `still` stops time, `secs N` ends after N s, `nosound`, `fps`, `log`,
`samples 0` without smooth edges, `show N` the driver's choice, `parts` leaves one part of the picture out after the other and says what each costs.
