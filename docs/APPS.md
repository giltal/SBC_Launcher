# Making apps

An app is written against the P4 launcher's API and is built from the same source. On the PC you need Python and
the compiler, which is one Python package:

    python -m pip install ziglang

## Build

    python sdk/tools/papp_build.py --name hello --src ../ESP32_P4_Launcher/apps/hello/main.c
    python sdk/tools/papp_build.py ../ESP32_P4_Launcher/apps/clock/build.py        # an app with its own build script

Some P4 scripts also keep generated files in their own repository's `build/`.

This leaves `hello.papp` (the app) and `hello.elf` (the same with debug information) in `build/apps/hello/`.
The version comes from a `version.txt` beside the source, the icon from an `icon.png`.

`papp_check.py` runs after every build and before every upload. It refuses what would fail on the board: another
processor, a function nobody provides, an interface this launcher lacks, a C library newer than glibc 2.36.

What differs from the P4:
- The whole C library is there, threads too; `strlcpy`, `strlcat`, `itoa` and `utoa` are added. `mkdir` always lets the app into its new folder.
- In a C++ file `PAPP_MANIFEST(...)` works as it is. The P4 needs the record written out by hand.
- Flags for RISC-V are left out. Assembly and codec modules for the P4 cannot be used.

## OpenGL

    #include <papp/papp.h>
    #include <papp/gpu.h>
    #include <GLES2/gl2.h>            /* or <GL/gl.h> for OpenGL 2.1, where papp_gpu()->info() offers it */

The processor goes as fast as an app needs by itself. An app that still stutters may ask for more with `papp_build.py --clock steady` (never slow) or `--clock full`
(always at its fastest), or `clock=` in its own `build.py`. Settings -> Speed display shows the clocks and the pictures a second over the app; use it to see whether that helps.

Some boards have two kinds of cores: the A733 has 2 fast ones (Cortex-A76) and 6 small ones (Cortex-A55). How an app sees and uses them (`papp/papp.h`, interface THRD):

    papp_cpu_info_t c; papp_if_thrd()->cpu_info(&c);
    c.count                                 /* 8 */
    c.performance_mask, c.efficiency_mask   /* 0x03 and 0xFC: bit n = core n. No second kind: efficiency_mask is 0 */
    c.cpu[n].kind, .part, .capacity, .max_mhz, .cluster      /* PAPP_CPU_PERFORMANCE, 0xD0B (A76; 0xD05 = A55), 1024 = the fastest, MHz, same number = same clock */

- Cores are numbered fastest first: 0 is always a fast one. On other chips the kernel's numbers differ; apps never see those.
- The main thread starts on the fast cores. A thread says where it wants to be: `papp_thread_cfg_t.core` = `PAPP_CORE_PERFORMANCE`, `PAPP_CORE_EFFICIENCY`, `PAPP_CORE_ANY` or a number;
  `set_affinity` moves it later. Where there is one kind, both kinds mean every core.
- Threads made with `pthread_create` stay where their maker is: on the two fast ones, if that is the main thread. Work for many cores needs `PAPP_CORE_ANY` or `set_affinity`.
- `clock=` raises the fast cores only. The speed display, the home screen and Settings show both kinds.

An app with a menu of its own can have it in the HOME menu, as "Game menu": `papp_build.py --menu <button>` (or `menu=`) names the button that opens it, as a number of
`PAPP_BTN_*`. The launcher presses it for the first player for 0.2 s. `PAPP_BTN_MENU` (0x80000000) is on no pad, so it takes no button from the game. Not shown while the app is
asking something, a file for example. The P4's emulators get it by themselves (`MENUS` in `papp_build.py`).

`papp/gpu.h` shows the whole frame loop; `tests/apps/gpu_test.c` uses every function. No flags or libraries: `papp_build.py` sees that an
app calls OpenGL. For functions of extensions, look in `glGetString(GL_EXTENSIONS)` first, then ask `papp_gpu()->get_proc()`: it may also answer
for functions that do not work here.

On the ROCK 2F: draw at 640x480 and let the display enlarge it. A frame at 60 Hz has room for about 850 draw calls and nothing else, or for
17 textured layers over the whole picture. So sort by texture and join small pieces. Vertex shaders cannot read textures.

In C++ write `int main(int argc, char **argv)`; `int main()` is not found.

3D games made with the owner's e3d engine are drawn by the GPU without a change: `docs/E3D.md`.

## The network

`papp_net()` works as on the P4: sockets, TLS, HTTP(S). Apps from the P4 need only to be built again; Speedtest runs unchanged (`papp_build.py ../ESP32_P4_Launcher/apps/speedtest/build.py`).

| | Here |
|---|---|
| `scan`, `join`, `ap_start` | `PAPP_E_UNSUPPORTED`: an app has no rights over the radio. The user joins networks in Settings |
| `info` | the network in use; `ssid` is "Ethernet" for a cable, as on the P4. With cable and Wi-Fi together the cable is used |
| `up` | the system connects by itself, so this only waits: 30 s at most, then `PAPP_E_NOT_CONNECTED` |
| TLS | the system's OpenSSL and certificates, TLS 1.2 or newer. The board's clock must be right |

Any wait ends at once when the app is asked to end.

## Send and run

The dev image starts `lx-devlink`; Settings shows the board's address and the PIN (also in `/data/devlink/pin`).

    set PAPP_HOST=192.168.1.50              ($env:PAPP_HOST = "192.168.1.50" in PowerShell)
    set PAPP_DEVLINK_TOKEN=123456
    python sdk/tools/papp_dev.py deploy build/apps/hello/hello.papp -- some arguments

`deploy` checks the app, sends it to `/sd/apps/<name>/`, runs it and shows its log until it ends. Its exit code is
the app's; 124 = stopped after `--timeout`, 125 = no contact, 1 = also a crash. After a crash it names the functions.

| Command | Does |
|---|---|
| `log` | what every app says, until Ctrl+C |
| `shot screen.png` | picture of the screen |
| `frames` | frames per second, and the delay from present to screen |
| `input pad A+START`, `key ENTER`, `text hello`, `mouse 20,-5` | presses buttons; `deploy --inject 500:pad:A` does it 500 ms after the start |
| `crash` | how the last app crashed; reports are also in `/sd/crash_reports` |
| `ls`, `put`, `get`, `rm`, `mv`, `mkdir`, `stat` | files, below `/sd` and `/usb` only |
| `run`, `stop`, `status`, `info`, `reboot` | |

Nothing is encrypted, and who has the PIN can run programs on the board: use it on a network you trust. Five wrong
PINs lock everybody out for a minute, then longer each time.

## Which P4 apps build

`papp_build.py` on each of the 57 P4 apps, source unchanged, 2026-12-25: **41 build and pass the checker**. That they
build does not say that they run: the ones in the tests do, and
clock, calc, files and fast_bench were tried on the ROCK 2F. NES, Game Boy
and Master System play a small game made by `tests/tiny_roms.py`, on the board too. 13 more emulators open their file picker there and
have not played a game: a78, a800, col, gbc, genesis, gg, gw, lynx, neogeo, ngp, pce, snes, spectrum. Later ones: `docs/EMULATORS.md`.
Doom, Quake, Duke Nukem 3D, OpenTyrian, Descent and Descent II (its demo) are played on the board (2026-12-27); what they need is below.

| Not yet | Because |
|---|---|
| gba, irq_test, perf_bench, psx | RISC-V assembly or build steps |
| education, internet_archive, muedit | their scripts need `pyelftools` or LVGL on the PC; not tried further |
| arduboy, azip, ws | define `operator new` as `noexcept`, which this compiler refuses |
| a26, c64 | names that clash with this C or C++ library |
| hid_test | includes a file from inside the P4 launcher |

### The P4's own games

`papp_build.py` knows them by name; `sdk/v1compat/games.py` says what each needs. Their source stays as it is.

| Game | Needs here |
|---|---|
| Quake, Duke Nukem 3D | They keep addresses in 32 bits. The app is linked for 256 MB (`low.ld`), and all memory it asks for comes from below 2 GB (`v1_low.c`) |
| Quake | the folders for saved games and settings (`v1_quake.c`) |
| Duke Nukem 3D | A selects and B goes back in its menus (`v1_duke3d_pad.c`): it knows only Space and Enter |
| OpenTyrian | `long` is 8 bytes here, 4 in its files (`v1_tyrian.h`) |
| Descent, Descent II | a pilot's name, PLAYER, which a pad cannot type (`pilot.h`) |
| Whack-a-Mole 3D | a cross for the pad and the mouse, as there is no touch screen (`sdk/e3d/pad_touch.h`) |

Where a licence asks for its text to go along (Duke's BUILD engine, Descent, the emulators that may not be sold), the text is inside the app (`legal.c`).
