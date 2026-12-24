# Decisions

| Date | Decision | Why |
|---|---|---|
| 2026-12-24 | One Linux process per app; lx-core never uses the GPU | A crash or GPU hang cannot take the menus down, and the GPU driver can load after home is visible |
| 2026-12-24 | OpenGL ES 2.0 is mandatory, OpenGL 2.1 optional | The Mali-450 has nothing higher |
| 2026-12-24 | P4 interfaces keep names, IDs and versions | One source tree for both machines |
| 2026-12-24 | Buildroot base, 2 s target from power to home | Owner's choice, for boot time |
| 2026-12-24 | Rockchip vendor kernel 6.1 first | HDMI on the ROCK 2F mainline port did not work when it was merged |
| 2026-12-24 | `THRD` v2: ask for a kind of core; core 0 is the fastest | A733-class boards; P4 apps already use core 0 and 1 |

## Assumed, waiting for the owner

- Development board is the 1 GB ROCK 2F.
- Version 1 is arm64 only; 32-bit boards come later.
- gl4es only where the driver offers ES alone. Phase 0, spike S5 measures it against Mesa.

## Proposed changes to interfaces shared with the P4

- `abi/thrd_v2.patch`. The P4 Launcher must add a `cpu_info` (two equal cores) and a `set_affinity` that
  returns `PAPP_E_UNSUPPORTED` before it reports `THRD` version 2.
