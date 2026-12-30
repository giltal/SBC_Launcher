# Emulators from libretro cores

Some of the P4's emulators (Neo Geo, Atari 800, Lynx and so on) are built from the P4's source, `docs/APPS.md`. The larger ones, which the P4 is
too small for, are libretro cores: the same ones that RetroArch-PI uses, at the versions it pins, with its patches and its measured options. NES, SNES, Genesis,
Master System, Game Gear, PC Engine, Game Boy, Game Boy Color and Atari 7800 are libretro cores too since 2026-12-28, at the versions of that day.

There is no RetroArch in it. `sdk/libretro/host.c` is the other side of the libretro interface, written against the launcher's own API, and
one core is linked with it into one app. So each emulator is an ordinary app: the launcher's picker, HOME menu, volume, memory limit and
crash report, and nothing to install in the image.

    export LIBRETRO_SRC=~/lr                                 # where the cores' sources are, or get fetched to
    python3 sdk/libretro/build.py dc n64                     # Linux or WSL; without names: all -> build/apps/dc/dc.papp

| App | System | Games in `/sd/roms/` | Core | Licence |
|---|---|---|---|---|
| `nes` | NES | `nes` | FCEUmm | GPL-2.0 |
| `snes` | SNES | `snes` | Snes9x | Snes9x, non-commercial |
| `genesis` | Genesis | `gen` | Genesis Plus GX | its own, non-commercial |
| `sms`, `gg` | Master System, Game Gear | `sms`, `gg` | Genesis Plus GX | its own, non-commercial |
| `pce` | PC Engine | `pce` | Beetle PCE Fast | GPL-2.0 |
| `gb`, `gbc` | Game Boy, Game Boy Color | `gb`, `gbc` | Gambatte | GPL-2.0 |
| `a78` | Atari 7800 | `a78` | ProSystem | GPL-2.0 |
| `a26` | Atari 2600 | `a26` | Stella 2023 | GPL-2.0 |
| `gba` | Game Boy Advance | `gba` | gpSP | GPL-2.0 |
| `sgx` | SuperGrafx, PC Engine | `sgx` | Beetle SuperGrafx | GPL-2.0 |
| `psx` | PlayStation | `psx` | PCSX-ReARMed | GPL-2.0 |
| `n64` | Nintendo 64 | `n64` | ParaLLEl N64, Rice graphics | GPL-2.0 |
| `dc` | Dreamcast | `dc` | Flycast | GPL-2.0 |
| `psp` | PSP | `psp` | PPSSPP | GPL-2.0 |
| `arcade` | Arcade | `arcade` | MAME 2003-Plus | MAME, not for sale |
| `fba` | Neo Geo, Capcom and others | `fba` | FB Alpha 2012 | FB Alpha, not for sale |

The two arcade ones, Snes9x and Genesis Plus GX may be given away, with their licence (it is inside the app) and source, but never be sold or be part of something that is. So they may
be in the Store as long as the Store and the launcher are free of charge. MAME's notice at the start of a game has to stay; whoever builds on FB Alpha may not ask for donations.

The P4's emulators against RetroArch-PI's, game by game: `docs/EMULATOR_COMPARISON.md`.
Speeds on the ROCK 2F: `docs/FACTS_ROCK2F.md`. Nintendo 64, Dreamcast and PSP draw with the GPU and need an image of 2026-12-27 or later.

## Files on the card

- Games in the folder above; the names RetroArch-PI uses (`atari2600`, `pcesupergrafx`, `mame`, `dreamcast`, `neogeo`) work too, if the short one is not there.
- `/sd/bios`: PlayStation BIOS (`SCPH-1001.bin` and the like; without one some games do not start) and the folder `PPSSPP`, PPSSPP's own `assets`, for PSP texts.
  Dreamcast needs none.
- `neogeo.zip` beside the Neo Geo games in `fba`, a complete one (28 files in the newer sets; one with only `neo-geo.rom`, `ng-lo.rom`, `ng-sfix.rom` and `ng-sm1.rom` is too old for many games).
- `/sd/odroid/data/<app>/`: saved games. `<game>.sav` is the menu's "Save game", `<game>.srm` the cartridge's battery, written ten seconds after a change
  at the latest. Memory cards are there too.

- `gamenames.txt` in `arcade` and `fba`: the full names the picker shows ("Metal Slug 3" for `mslug3.zip`). The app writes it when its list opens, from the core's own
  source (`sdk/libretro/names.py`), and renews it with each version. Take out its first line and it is yours: the app then leaves it alone. For the P4's Neo Geo app
  the file is the P4's, `SDcard/roms/neogeo/gamenames.txt`.
- The nine that replaced the P4's (NES, SNES, Genesis, Master System, Game Gear, PC Engine, Game Boy, Game Boy Color, Atari 7800) call the menu's "Save game" `<game>.state`. The P4's `.sav` files are in
  another format: they are not offered and not touched.

## Buttons

A pad's buttons are where the console had them; on the Game Boys, NES, Master System, Game Gear, PC Engine and Atari 7800 A is A (or 2, or I) and B is B, as on the P4. The game menu (save, load, restart, volume, exit) opens
with HOME, Game menu on all of them, also those built from the P4's source. Short cuts: X on Atari 2600 and 7800, the Game Boys, SuperGrafx, NES, Master System, Game Gear and PC Engine, whose games have no X, and with SELECT and START together on the others. HOME always works.

## Adding one

A line in `sdk/libretro/emus.py`: the source and version, how it is built, the file types, and options that differ from the core's own. `build.py` runs the core's
own makefile or CMake with our compiler. Where that would link a library it links an app: the host goes in, the C++ library too, and only `papp_module` is
visible. `papp_check.py` then looks at it as at every app.

What came up, and may again:

- "state loaded: yes" says little: Game Gear came back without its tiles (`patches/genesisplusgx`). Compare a picture before saving with one after Resume.
- Code that a core generates must be within 128 MB of its functions. N64 has 200 MB of tables, so three of them had to go behind the others (`patches/n64`).
- A part of the file that is writable and executable at once is refused. Flycast's code buffer is ordinary memory instead, made executable when it runs (`patches/dc`).
- A core that keeps the time itself must not wait for the sound too, or every picture waits twice: `own_pace`. Dreamcast went from 12 to 30 pictures a second with it.
- A core with functions of its own named like OpenGL's gets them: ours give way.
- `clock="full"` in `emus.py` keeps the processor at its fastest while the emulator runs. Measure first: it helps Nintendo 64 and, on the A733, PSP (Burnout Legends 51 to 57 pictures a second), and does nothing for Dreamcast.
  Which cores is not a question: an app starts on the fast ones, and the threads of an emulator stay there with it.
- A core that reports pictures it has not drawn, or draws only parts, needs `keep`: a frame that stays. Speed and screenshots do not show the fault; `play 30 look=1` does.
- A buffer that is written over while the GPU still reads it makes the core wait: up to 25 ms a picture in Flycast (`patches/dc`).
- Mesa's Lima driver did too much for each draw: `os/patches/mesa3d`. With both, a busy street in Jet Grind Radio went from 13 to 26 pictures a second. That was measured with the driver run from memory: the images had the old one until 2026-12-30 (`docs/A733.md`).
- Lima has a stencil buffer only beside 32-bit pixels. The host asks for that if the core needs one.

## Measuring

    lx-ctl run /sd/apps/dc/dc.papp "/sd/roms/dc/Game.chd" play 60                          # as in the game, for 60 s; the log says how fast every 5 s
    lx-ctl run /sd/apps/dc/dc.papp "/sd/roms/dc/Game.chd" speed 60 reicast_threaded_audio=disabled   # as fast as it can, with an option

Speed is sound made per second: 100 % is the console's own. Dreamcast's sound has a clock of its own, so with it on, only the pictures a second say something.
`EMU_DEBUG=1` builds with a profiler; `sdk/libretro/profile.py` shows which functions the time went to.
