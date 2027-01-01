# Skyrift HD

A fork of the anti-gravity racing game Skyrift (`game/skyrift` in ESP32_P4_3D_Engine), drawn anew for the GPU at 640x480, on faster boards at up to 1024x768.
It is made like Space Karting HD (`docs/SPACE_KARTING_HD.md`) and Dustline HD (`docs/DUSTLINE_HD.md`): what the GPU taught us there holds here too.

    python3 games/skyrift_hd/build.py

Its id is `giltal.skyrift_hd` and its data (settings, records, one saved race) is in `/sd/data/skyrift_hd`, so it stands beside the original.

## What is the same, what is new

- Same: the race (`sim.c`, the original's code without its drawing): both courses, four classes, how the ships fly, pads, weapons, energy, the other pilots, places, records, the saved race, the effects' notes.
- New: everything seen, and the sound's engine. ALTIMA RIDGE is a city among rock hills at sunset, NEON BAY a city at night on quays in a bay that mirrors it. Each of the six teams has a ship of its own shape;
  the menu's TEAM row shows it from all sides. No picture or sound file: ships, houses, land, sky and signs are made by the program.
- Added: music (the original has none) with MUSIC on or off in the menus, SOUND on or off, RESOLUTION, a map with every ship on it.
- Left out: the original's picture settings (Mode, Dither) and steering by touch.

| File | |
|---|---|
| `gl.c`, `geo.c` | shaders, buffers, the scene's own picture; the modelling kit |
| `tex.c` | road, walls, houses, land with relief, signs, sky, what the paint mirrors |
| `ship.c` | the six ships in three finenesses and their paint; rocket, mine, flame |
| `world.c` | the course, what stands on it, houses, land or quays and water; shadows and lamp light, worked out once |
| `fx.c`, `render.c` | sparks, fire, smoke, trails; camera, light, shadows below the ships |
| `ui.c`, `audio.c`, `main.c` | display and menus; sound, music; the program's flow |

## What it costs

Budget as for the sister games: about 60,000 triangles and 170 calls a picture. Most seen on the Zero 3W: 48,600 triangles on ALTIMA RIDGE, 60,600 on NEON BAY; 115 calls.

- The course is in pieces of 32 m. Beyond 185 m four of them are one mesh: that took the calls from 184 to 120.
- The light on the road (open sky, sun, lamps) is one picture of the whole course, 2048x32: one read more in its shader, no shadow picture to draw.
- Only the nearest ship is drawn in full (7,300 triangles), three more with 3,000, the others with 1,400.
- The bay mirrors the city by drawing it again upside down, coarse and near only (about 9,000 triangles).
- Fire and smoke fade out when they would fill the picture; the sun's glare is low and wide. Both are for the GPU: it pays for every point.
- `g_far`: each late picture brings the view distance in a little, down to half; it goes out again by itself.

## Measured

Zero 3W (BXM-4-64), 2026-12-30, the computer flies 36 s of a race in the fastest class, both courses (`docs/A733.md`):

| | pictures a second | late |
|---|---|---|
| 640x480 | 59.7 | 1 or 2 in the first 2 s, then none |
| 800x600 | 59.7 | the same, and 1 later on ALTIMA RIDGE |
| 1024x768 | 59.7 | 2 in the first 2 s, 2 later on ALTIMA RIDGE |

The processor needs 1 to 2 ms a picture. From the start of the program to its title: about 2 to 3 s, about 1.5 s when the course changes. Its memory stays level, 170 to 190 MB, when size and course are changed.
Its speed on the ROCK 2F is NOT measured yet: the board was off. There is `safe_size` 640x480, so no RESOLUTION row.

## For tests

`auto` the computer flies (no records), `race` straight into a race, `track N`, `class N`, `laps N`, `team N`, `seed N`, `at N` starts at that metre, `skip N` starts N seconds in, `still` stops time, `secs N` ends after N s,
`nosound`, `fps`, `samples 0` without smooth edges, `size N` with N lines (480, 600, 768, 960) also where they are not offered, `title`, `menu` and `pausemenu` with `row N`, `icon` with `angle N` the ship from that side,
`savetest` saves after 10 s and ends, `continue` goes on with it, `parts` leaves one part of the picture out after the other and says what each costs.

Since 1.1.0 up to 1920x1080 where the board can, with a wider view at 1280x720 and 1920x1080, as in `docs/DUSTLINE_HD.md`. Raspberry Pi 5: 60 pictures/s at 1920x1080.
