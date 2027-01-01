# Dustline HD

A fork of the owner's rally game Dustline (`game/dustline` in ESP32_P4_3D_Engine), drawn anew for the GPU at 640x480, on faster boards at up to 1024x768.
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

## Resolution

Since 1.2.0 up to the whole screen: at 1280x720 and 1920x1080 the view is wider (`g_wide`), what stood in a corner of the display goes to the corner of the picture (`ui_side`), menus stay in the middle.
RESOLUTION in both menus: 640x480, 800x600, 1024x768, 1280x720, 1280x960, 1920x1080, at once and saved (`lines=` in the settings). The menus and the race display are laid out in 640x480 always (`W`, `H`);
`g_size` says how many points are drawn, and the display enlarges them. The game offers no more points than `safe_size` in the board's profile and starts with the most it offers:
the ROCK 2F has 640x480 only, and no such line in its menus. A faster board needs only a larger `safe_size`: the Raspberry Pi 5 has 1920x1080 and holds 60 there. 1280x720 is offered where 1024x768 is good (a fifth more points than `safe_size` at most), but the game does not start with it by itself.

Zero 3W (BXM-4-64), system 2026.12.30-2005, 2026-12-30, the computer drives, without smooth edges (`docs/A733.md`):

| | pictures a second | view distance |
|---|---|---|
| 640x480 | 59.7, 0 late in 2 s | full |
| 800x600 | 59.7, 0 late | full |
| 1024x768 | 59.7, 0 late; the three stages, evening too | full |
| 1280x960 | 54, 10 late | brought in to half |

In the first seconds of a run 1 to 4 pictures are late at every size. `parts` is no way to compare sizes there: its times do not follow the size (640x480 24.8 ms,
800x600 17.4, 1024x768 24.6 for the scene drawn twice), so how much room is left is not known. Changing the size needs `mesa/0118` (`docs/A733.md`): without it each change loses 6 MB.

## For tests

`auto` the computer drives, `stage N`, `laps N`, `evening`, `cam N`, `at N` starts at that place on the road, `skip N` starts N seconds into the race, `still` stops time, `secs N` ends after N s, `nosound`, `fps`,
`samples 0` without smooth edges, `size N` with N lines (480, 600, 768, 960) also where they are not offered, `title`, `menu`, `pausemenu`, `icon` with `angle N` the car from that side, `parts` leaves one part of the picture out after the other and says what each costs.
