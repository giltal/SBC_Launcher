# SBC Launcher: guide for Claude Code

App launcher for small ARM Linux boards (OpenGL ES 2.0 GPU, 1 GB RAM). First board: Radxa ROCK 2F.
Sister project of `giltal/ESP32_P4_Launcher`, whose app API it keeps.

Read first: `docs/architecture.html` (the design), then `docs/WORKPLAN.md` (where we are),
`docs/DECISIONS.md` and `docs/FACTS_ROCK2F.md`. To begin a phase, see `docs/START_HERE.md`.

## Rules
- A claim about the board needs output from the board. Do not assume a feature: query it.
- lx-core never opens a GL context. Apps never get display master rights.
- Nothing may start before lx-core or delay it. Record boot time at every phase gate.
- Never patch Buildroot itself: everything of ours lives in `os/`.
- Kernel CPU numbers never reach an app: core 0 is always the fastest.
- No board names in `core/` or `run/`. Differences go in `boards/*.toml`.
- `abi/papp_abi.h` is the P4 header plus `abi/thrd_v2.patch`, nothing else. Propose other changes to it
  in `docs/DECISIONS.md`.
- ABI functions are only ever appended, with a version bump and a test.
- Every bug fixed on the board gets a test that runs without the board, if possible.
- Commit after each passing step. Do not start the next phase without the owner's yes.

## Test
`tests/host/run.sh` runs without a board; its header lists what it needs. On Windows use WSL2.
`tests/board/run.sh` runs the same launcher tests on the board, from its memory: no new image needed.

## Layout
- `abi/` interfaces; `sdk/` app SDK (headers and runtime from the P4 repo, plus the module record and OpenGL: standard headers, and `runtime/gl_calls.c` made by `tools/gl_calls.py`; `v1compat/` for the P4's own games, `games.py` says what each needs; `e3d/` draws the e3d engine's 3D with the GPU, `docs/E3D.md`; `libretro/` makes an app of a libretro emulator core, `docs/EMULATORS.md`)
- `boards/` board profiles; `os/` Buildroot external tree, with Buildroot as a submodule; `os/board/common/` what all boards share; `os/board/a733/` the Orange Pi boards (`docs/A733.md`, tried on a Zero 3W); `os/board/rpi4/` the Raspberry Pi 4 (`docs/RPI4.md`); `os/board/rpi5/` the Raspberry Pi 5, only what differs from the 4 (`docs/RPI5.md`, not started on a board yet); `os/patches/` our changes to its packages
- `games/` games made for this launcher: `spacekarting_hd/`, the P4's Space Karting drawn anew for the GPU (`docs/SPACE_KARTING_HD.md`); `dustline_hd/`, the same for Dustline (`docs/DUSTLINE_HD.md`); `gorgewing_hd/`, the same for Gorgewing (`docs/GORGEWING_HD.md`); `skyrift_hd/`, the same for Skyrift (`docs/SKYRIFT_HD.md`)
- `apps/boardbench/` the board benchmark: what each board can do, side by side in `docs/BENCHMARKS.md`
- `prototypes/` throwaway proofs, not product code: replace them, do not grow them
- `spikes/` Phase 0 experiments; `tests/` tests
- `sdk/tools/` `papp_build.py`, `papp_check.py`, `papp_dev.py`: how to use them is in `docs/APPS.md`
- `devlink/` lx-devlink, the network side of `papp_dev.py`
- `core/lxupdate.c` lx-update, installs a new system into the unused half of the card; `sdk/tools/firmware.py` makes one (`docs/UPDATE.md`)
- `core/lxpanel.c` lx-panel, the running game's cover and some values on a small SPI LCD beside the board; `core/panel.h` keeps lx-core off it (`docs/RPI4.md`)
- `imager/` SBC Imager, a Windows program that writes a new system to a card and keeps the games (`docs/IMAGER.md`)
- `core/cover.c`, `sdk/tools/covers.py` covers in the emulators' file picker (`docs/COVERS.md`)
- `docs/SETUP.md` the first start: the setup, in `core/ui.c`
- `store/` the Store's address, keys and app texts; `sdk/tools/store.py` makes its list (`docs/STORE.md`)
- `core/` lx-core, lx-ctl (its command line) and lx-scan (reads the card), lx-bt (Bluetooth, `lxbt.c`), lx-store (`lxstore.c`: downloads apps), lx-espnow (`lxespn.c`: ESP-NOW for one app, `docs/ESPNOW.md`); `ui.c` is the home screen, the only file that calls LVGL; `run/` lx-run, one file per interface; `CMakeLists.txt` builds them
