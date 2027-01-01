# Work plan

Generated from the architecture document. A phase is done when its gate passes, not when its code
exists. Performance figures are targets: if one is missed, record the number and decide before moving on.

**Current phase: 4. Started: 2026-12-26**, on the owner's word. Phases 2 and 3 and the Store of Phase 5 are built and are on the board since the system update of 2026-12-27. Phase 1: open gate items
below (4 s start, CI, the Orange Pi 4 Pro). Phase 0: S0 to S5 passed; two of its gate items stay open
(idle memory on a 1 GB board, boot times from a serial log) until the hardware is there.

## Phase 0: prove the board

Small throwaway programs. No product code.

**You:** flash two cards (ours and Armbian), connect serial and HDMI, look at the picture.

### Build

- [x] **S0** boot: our Buildroot `dev` image reaches a shell with HDMI on. A ready-made Armbian card serves only as the reference when something fails
- [x] **S1** GPU: lima loads, `glmark2-es2-drm` runs, planes listed
- [x] **S2** frame path: one process draws on GBM without display rights, another shows it
- [x] **S3** planes: 640x480 scaled, alpha menu on top, app frozen beneath
- [x] **S4** loader: the prototype on real arm64
- [x] **S5** OpenGL 2.1: the same fixed-function scene through Mesa and through gl4es

### Gate

- [x] `FACTS_ROCK2F.md` holds real output for each spike
- [x] S2 runs 10 minutes at 60 Hz with no tearing and no kernel error
- [ ] Idle memory measured on the 1 GB board (stand-in done: 81 MB used with `mem=1G`)
- [ ] Boot time recorded per stage from the serial log, before any tuning (stand-in done: kernel log, 11.8 s)
- [x] GL 2.1 provider chosen from numbers

## Phase 1: 2D core

Everything a P4 app needs except 3D. Works even if the GPU spike fails.

**You:** listen to the sound, try a pad, connect the Orange Pi 4 Pro once.

### Build

- [x] lx-core with `kms` and `headless` backends, protocol, control groups
- [x] lx-run with SYS, MEM, FS, THRD, DISP, AUDI, INPT (the owner listened and tried an 8BitDo pad on 2026-12-25: all works)
- [x] SDK target, `papp_check.py`, `strlcpy` and friends (41 of the 57 P4 apps build unchanged: `docs/APPS.md`)
- [x] DevLink and `papp_dev.py`
- [x] Image: lx-core starts first, `lx-devlink` after it; `/sd` is mounted so that apps (user 65534) can write to it
      (on the board since 2026-12-25)

### Gate

- [x] hello, gfx_demo, audio_test, input_test, thread_test and Doom run from P4 source
- [ ] 1,000 launches including crash, hang and leak modes; lx-core memory back to its starting level (passed on 2026-12-25; and with sound and pads, 1,200)
- [ ] Core pinning passes on the ROCK 2F, and on the Orange Pi 4 Pro with its stock system: `PERFORMANCE` threads are only ever seen on an A76
- [ ] Power to first lx-core frame under 4 s (5.5 s on 2026-12-25, of which 3.45 s before Linux starts: `FACTS_ROCK2F.md`)
- [ ] Host tests pass in CI

## Phase 2: GPU interface

The new part of the ABI.

**You:** check for tearing and colour errors by eye.

### Build

- [x] `GPU` v1, generated ES 2.0 forwarders, shader cache on disk (on the board since 2026-12-26)
- [ ] GL 2.1 profile with the chosen provider: Mesa works (2026-12-26); gl4es as an option per game waits for the
      owner and for a game that needs it (proposal in `DECISIONS.md`)
- [x] `gpu_test`: checks every promise in the header; `launcher.py` saves its pictures and compares them
- [x] `gpu_bench`: fill, triangles, draw calls, uploads

### Gate

- [ ] `gpu_test` passes on the board and with software Mesa in CI (board and PC: yes; there is no CI yet)
- [x] Killing an app mid-frame 200 times never needs a reboot (2026-12-26)
- [x] One hour of `gpu_bench` with no GPU fault and no thermal stop (2026-12-26: 172,727 frames, at most 53 degrees C)

## Phase 3: home and menus

From test rig to product.

**You:** judge the look and feel from the sofa.

### Build

- [x] LVGL home at 1280x720, folders, search, settings (volume, developer apps, time zone, shut down; on the board since 2026-12-25)
- [x] HOME overlay with freeze, volume, screenshot
- [x] File picker, message, menu, volume, one app opening another (UI v6; on the board since 2026-12-25). Missing: the picker's
  switch to a USB drive, accented letters in the font, and UI's Wi-Fi and Store calls, which come with those parts
- [x] Controller mapping in the settings, in the P4's file format (on the board since 2026-12-25). A wheel's rotation and force strength since 2026-12-28, tried with a made-up wheel only
- [x] Crash screen with the report and "Start it again"; an app that starts at boot (tried on the board 2026-12-25, not yet from power-on)
- [x] Wi-Fi in the settings: list, join, forget, on and off. The list was seen on the board 2026-12-25, a WPA2 network joined on the TV 2026-12-27
- [x] Bluetooth controllers, keyboards and mice in the settings: pair, connect, forget. Until 2026-12-27 none could have worked: BlueZ was built without its input parts (`docs/FACTS_ROCK2F.md`); fixed in system 2026.12.27-2030, on the board since that evening. A real 8BitDo pad is paired and connects by itself after a restart; keyboards and mice are not tried

### Gate

- [ ] Everything reachable with a pad alone (so in the tests on the PC, a Wi-Fi password too; to be tried by hand on the board)
- [ ] HOME opens within 100 ms over a GL game and over a hung app (29 to 42 ms over 2D apps on the board; 24 to 43 ms over a GL picture, an overloaded GPU and a hung GL app)
- [ ] Tile to first frame under 1 s for gfx_demo (0.1 s for Clock, by injected pad)
- [ ] Power to home under 3 s

## Phase 4: the apps that prove it

One of each kind, before breadth.

**You:** play them.

### Build

- [x] e3d GL backend, then the demo show and Space Karting (`docs/E3D.md`; the engine's nine other games run with it too)
- [x] Space Karting HD, a fork of Space Karting made for this GPU (`docs/SPACE_KARTING_HD.md`, 2026-12-27; in the Store since 2026-12-28)
- [x] Space Karting HD: races between consoles over ESP-NOW, also against a P4 (1.1.0, in the Store since 2026-12-29)
- [x] Dustline HD, the same for Dustline (`docs/DUSTLINE_HD.md`, 2026-12-27; in the Store since 2026-12-28)
- [ ] Quake with a GL renderer, then Descent (both play with their own drawing by the processor since 2026-12-27)
- [x] NES, SNES and Genesis (libretro cores instead of the P4's since 2026-12-28, with Master System, Game Gear and PC Engine: `docs/EMULATOR_COMPARISON.md`)
- [x] GBA and PlayStation, with their cores' ARM JITs replacing the RISC-V ones (libretro cores, `docs/EMULATORS.md`)
- [x] What the P4 is too small for: Nintendo 64, Dreamcast, PSP, Arcade; also Atari 2600 and SuperGrafx (2026-12-27, not yet played by a person)
- [x] Home screen in the P4's order, with its icons

### Gate

- [ ] e3d main scene and Quake demo at 640x480: 60 fps target (e3d: 60 fps, at 1200x720; Quake not yet)
- [x] e3d picture matches the software renderer side by side (eleven scenes: at most 0.01 % of the pixels differ, 0.5 % for edges only)
- [ ] Emulators hold full speed with no audio dropouts for 20 minutes (Nintendo 64 does; the others not run that long)

## Phase 5: Store and image

Someone else can use it.

**You:** publish the release.

### Build

- [x] NET (2026-12-30): `run/net.c`, sockets, TLS and HTTP as on the P4; `tests/net.py`. The P4's own network test and its Speedtest ran on a Zero 3W. Open: scan, join and access point for apps
- [x] Wi-Fi picker, Bluetooth pads
- [x] First-start setup (2026-12-28): the card, a controller found by itself, time zone, network, clock, newer system, apps. `docs/SETUP.md`. Gone through by the owner on a new card with 2026.12.28-1900; what failed there is fixed in 2026.12.28-2017, which is still to be tried on a new card
- [x] Store with an architecture field per app, checksums and signed catalogue (built 2026-12-26, `docs/STORE.md`; open since
      2026-12-26 with four apps, 2026-12-27 with 16 games more)
- [ ] `release` image with two system slots, for SD and eMMC
- [ ] Boot tuning: kernel config, Falcon mode experiment
- [x] System update with rollback: `lx-update` in place of RAUC, brought forward on the owner's word (built 2026-12-27, `docs/UPDATE.md`; passed with a
      real U-Boot in the emulator; first update on the board the same day, then one from GitHub, signed)

### Gate

- [ ] Power to home under 2 s, average of 20 cold starts from eMMC and from SD
- [ ] Fresh card to first game with only a pad
- [ ] Power cut at 20 random moments never stops the board from booting
- [ ] A broken update rolls back by itself

## Phase 6: second board, then freeze

The test of the whole idea.

**You:** bring the H618 board.

**An image for Orange Pi boards with the A733 came first (2026-12-29, `docs/A733.md`): a Zero 3W with 1 GB runs it: menu, Store, games on the GPU. Wi-Fi, Bluetooth and the speed of smooth edges are fixed for the next image.**
**The Raspberry Pi 4 runs since 2026-12-31 (`docs/RPI4.md`).** Next there: "Not proven" in that page: Wi-Fi, Bluetooth, ESP-NOW. Its updates work since 2027-01-01.
**The Raspberry Pi 5 runs (`docs/RPI5.md`), started and measured on 2027-01-01; an update over the network works, the HD games fill the screen at 1920x1080 and 60. Wi-Fi and Bluetooth in use are not tried yet.**
The rest of this phase is not begun.

### Build

- [ ] A second Buildroot config, `zero2w.toml`, panfrost (this one needs LLVM on the build PC), its own plane checks
- [ ] ES 3 path in `gpu_test`
- [ ] Native app type, tried with one SDL game
- [ ] Porting guide and conformance app

### Gate

- [ ] The **same app files** from Phase 4 run on both boards
- [ ] No board name in `core/` or `run/`
- [ ] ABI 3.0 loses "preview"
