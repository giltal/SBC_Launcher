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
have not played a game: a78, a800, col, gbc, genesis, gg, gw, lynx, neogeo, ngp, pce, snes, spectrum. OpenTyrian started and left again.

| Not yet | Because |
|---|---|
| gba, irq_test, perf_bench, psx | RISC-V assembly or build steps |
| education, internet_archive, muedit | their scripts need `pyelftools` or LVGL on the PC; not tried further |
| arduboy, azip, ws | define `operator new` as `noexcept`, which this compiler refuses |
| a26, c64, descent2 | names that clash with this C or C++ library |
| duke3d, quake | their network code or memory wrapper replaces a part that is missing here |
| hid_test | includes a file from inside the P4 launcher |
