# Dustline HD

A fork of the owner's rally game Dustline (`game/dustline` in ESP32_P4_3D_Engine), drawn anew for this board's GPU at 640x480.
It is made like Space Karting HD (`docs/SPACE_KARTING_HD.md`): what the GPU taught us there holds here too.

    python3 games/dustline_hd/build.py

Its id is `giltal.dustline_hd` and its data is in `/sd/data/dustline_hd`, so it stands beside the original.

## What is the same, what is new

- Same: the driving (`sim.c`) and the rules (`game.c`): stages, surfaces, grip, times, ghost, pace notes, saved races.
- New: everything seen and heard, and each stage also in the evening. No picture or sound file: car, plants, ground, sky and music are made by the program, about 9 s at its start (about 4 s of it for the stage, again when the stage changes).

| File | |
|---|---|
| `gl.c`, `geo.c` | shaders, buffers, the scene's own picture; the modelling kit |
| `tex.c` | grounds and roads with relief, plants, sky, what the paint mirrors |
| `car.c`, `models.c` | the car in three finenesses and its paint; start gate, spectators |
| `world.c` | hills, road, trees, grass, what stands beside the road; shadows, worked out once |
| `fx.c`, `render.c` | dust, stones, tyre marks, falling snow; light, cameras, the car's shadow |
| `ui.c`, `audio.c`, `main.c` | display and menus; sound, music; the game's states |

## What a forest costs

Measured on the ROCK 2F, 2026-12-27 (`docs/FACTS_ROCK2F.md`). It began at 44 pictures a second:

- Plants are pictures on sheets, and their see-through parts cost as much as the rest: a third of the whole picture. Cutting each sheet to the plant's outline helped most.
- Beyond 58 m a tree is one sheet that turns to the camera (`k_vs_card`), not two crossed ones.
- A plant shader without `discard` would let the GPU skip hidden points, but it leaves holes in the ground behind the plants: alpha to coverage comes too late for the depth.
- `GL_LINEAR_MIPMAP_NEAREST` for plants and reliefs: 1.5 ms a picture less, and nobody sees it.
- The land is drawn nearest first, so that hills hide what is behind them before it is coloured in.
- Dust too thin to be seen is not drawn: it costs as much as thick dust.
- What comes into view must not jump into it: the road is drawn to 1100 m, trees and grass rise from the ground where they begin, and the road is filtered along its length (`g_aniso`, 0.5 ms).
- What is left over: `g_far`. Each late picture brings the view distances in a little, down to half; they go out again by themselves.

## For tests

`auto` the computer drives, `stage N`, `laps N`, `evening`, `cam N`, `at N` starts at that place on the road, `skip N` starts N seconds into the race, `still` stops time, `secs N` ends after N s, `nosound`, `fps`,
`samples 0` without smooth edges, `title`, `menu`, `pausemenu`, `icon` with `angle N` the car from that side, `parts` leaves one part of the picture out after the other and says what each costs.
