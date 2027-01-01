# Space Karting HD

A fork of the owner's Space Karting (`game/spacekarting` in ESP32_P4_3D_Engine), drawn anew for this board's GPU at 640x480, on faster boards at up to 1024x768.

    python3 games/spacekarting_hd/build.py

Its id is `giltal.spacekarting_hd` and its data is in `/sd/data/spacekarting_hd`, so it stands beside the original. Whether the two become one is open.

## What is the same, what is new

- Same: the race itself. `sim.c`, `ai.c`, `kart.c`, `items.c`, `track.c` are the original's, without their drawing: speeds, tracks, rivals, items and times are its own.
- New: everything seen and heard. No picture or sound file: models, textures, sky and music are made by the program at its start, in about 5 s on the board.
- Racing other consoles over ESP-NOW, since 1.1.0: see below. Also against a P4 with the original game.

| File | |
|---|---|
| `gl.c` | shaders, buffers, the scene's own picture |
| `geo.c`, `models.c` | the modelling kit; karts and drivers in three finenesses, everything else on the track |
| `tex.c` | rock, sand, metal, water, sky, what the paint mirrors |
| `world.c` | the canyon in 128 pieces, tunnels, river; shadows of the sun, worked out once |
| `fx.c`, `render.c` | light, flames, sparks; camera, karts |
| `ui.c`, `audio.c`, `main.c` | display and menus; sound, music; the game's states |
| `net.c` | races with other consoles, the original's file |

## Races between consoles

Two to four players, each with a console and a screen of their own. In the menu, one picks HOST A RACE, the others JOIN A RACE; the host's track, laps and level count, LEFT and RIGHT choose how many
computer drivers fill the grid. The two rows are there only where the board has ESP-NOW (`docs/ESPNOW.md`). No router is needed.

How it works is told at the top of `net.h`: the host works out the race and sends the whole world 15 times a second; the others fly their own kart at once and are put right by what comes. The packets
are the original's (version 3), so `kart_t`, `obj_t`, `ai_t`, the tracks and the drivers must stay as they are there; whoever changes one of them raises `NET_VERSION`.

Different from the original:

- Who looks for a race tries all channels, half a second each, unless the console is on a 2.4 GHz network. A P4 looks only on its own: channel 1, or its Wi-Fi network's.
- What comes over the air is checked before it is used (`world_ok()`): the packets are not signed, anybody near can send them.
- A player's number is drawn, not taken from the Wi-Fi address.
- START opens the menu, but the race goes on; the computer flies the kart meanwhile. Only the host can restart.

A host that quits in the game's menus says so. One that is ended from the HOME menu cannot (`send()` then returns `PAPP_E_EXIT`): the others see WAITING FOR THE HOST and look for another race after 20 s.

`tests/karts.py` races two launchers on the PC over `tests/air.py`, which loses 8 % of the packets and delays the rest. On the ROCK 2F: `docs/FACTS_ROCK2F.md`.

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

`auto` the computer drives, `host N` offers a race and starts it with N players, `join` joins the first one found, `track N`, `driver N`, `laps N`, `rivals N`, `level N`, `skip N` starts N seconds into the race, `still` stops time, `secs N` ends after N s, `nosound`, `fps`, `log`,
`samples 0` without smooth edges, `show N` the driver's choice, `parts` leaves one part of the picture out after the other and says what each costs.

## Resolution

Since 1.3.0 up to the whole screen: at 1280x720 and 1920x1080 the view is wider (`g_wide`), what stood in a corner of the display goes to the corner of the picture (`ui_side`), menus stay in the middle.
RESOLUTION in the menus: 640x480, 800x600, 1024x768, 1280x720, 1280x960, 1920x1080, at once and saved (`lines=` in the settings). Menus and display are laid out in 640x480 always (`W`, `H`).
What is offered follows the board's `safe_size`; the ROCK 2F has 640x480 only, and no such line in its menus. `size N` on the command line asks for N lines (480, 600, 768, 720, 960, 1080) also where they are not offered.
Zero 3W, 4 samples a point: 59.7 pictures/s, none late after the first two seconds, at 640x480, 1024x768 and 1280x960.
