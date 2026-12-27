# Gorgewing HD

A fork of the owner's jet fighter game Gorgewing 1.1.1 (`game/gorgewing` in ESP32_P4_3D_Engine), drawn anew for this board's GPU at 640x480.
It is made like Space Karting HD (`docs/SPACE_KARTING_HD.md`): what the GPU taught us there holds here too.

    python3 games/gorgewing_hd/build.py

Its id is `giltal.gorgewing_hd` and its data is in `/sd/data/gorgewing_hd`, so it stands beside the original.

## What is the same, what is new

- Same: the canyon's course, arches and spires (`canyon.c`) and the game (`sim.c`): flight, fuel, weapons, enemies, points, the computer's pilot. `sim.c` draws nothing; it calls `look_*()` where there is something to see.
- New: everything seen and heard, a choice of day or evening, music. No picture or sound file: all is made by the program, about 5 s at its start on the ROCK 2F.

| File | |
|---|---|
| `gl.c`, `geo.c` | shaders, buffers, the scene's own picture; the modelling kit |
| `tex.c` | rock and sand with relief, sky, fire and smoke |
| `models.c` | the jets, helicopter, drone, launchers, balloons |
| `world.c` | the canyon in 192 pieces of three finenesses, river, plants; shadows, worked out once |
| `fx.c`, `render.c` | sparks, smoke, explosions; light, camera, the jet's shadow |
| `ui.c`, `audio.c`, `main.c` | display and menus; sound, music; the game's states |

## Nothing appears at once

- The canyon is drawn to 960 m, where the haze has covered it, and its pieces pass into each other as in Space Karting HD.
- Enemies come 440 m ahead, as in the original. From 448 to 390 m they fade in.

## For tests

`auto` the computer flies, `god` nothing hurts, `evening`, `at N` starts N metres along, `skip N` starts N seconds into the flight, `seed N`, `still` stops time, `secs N` ends after N s, `nosound`, `fps`, `log`,
`over`, `parts` leaves one part of the picture out after the other and says what each costs.
