# SBC Launcher

An app launcher for small, cheap ARM single-board computers: it boots straight to a home screen, starts
apps from the card at full speed with OpenGL ES 2.0, and always gives the screen back.

First board: **Radxa ROCK 2F** (RK3528A, Mali-450). It keeps the app API of the
[ESP32-P4 Launcher](https://github.com/giltal/ESP32_P4_Launcher).

**Status: under construction. P4 apps, Doom among them, run on the ROCK 2F with picture, sound and pads; as do
OpenGL ES 2.0 and 2.1 test programs. The image starts into a home screen with settings, Wi-Fi and Bluetooth. The Store is built but not open yet.**

| What | State |
|---|---|
| `docs/architecture.html` | The design. Open it in a browser |
| `abi/`, `sdk/` | ABI 3.0-preview headers and SDK runtime. Compile for arm64 and 32-bit ARM |
| `prototypes/loader` | App loading, crash and hang handling. Works in an arm64 emulator |
| `prototypes/cpu_rank` | Fast and slow core detection. Works on simulated layouts |
| `os/` | Buildroot dev image. Boots on the ROCK 2F with HDMI and SSH |
| `core/`, `run/` | The launcher and what runs an app: home screen, menus, sound, pads, GPU |
| `sdk/tools/`, `devlink/` | Build apps, check them, send them over the network: [docs/APPS.md](docs/APPS.md) |

To continue with Claude Code, see [docs/START_HERE.md](docs/START_HERE.md).

MIT licence. The app headers, SDK runtime and `hello.c` come from the ESP32-P4 Launcher.
