# Raspberry Pi 5

The fourth chip. **Not started on a board yet.** Made on 2027-01-01 from the Pi 4's system (`docs/RPI4.md`, which also holds for everything not said here), the kernel's source, and the owner's
Speed Dreams Console, which runs on a Pi 5 with the same kernel.

## What is built

| | |
|---|---|
| Boards | Pi 5, every memory size and both kinds of the chip (C1, D0): the firmware takes the right one of two device trees. Not the Pi 500 or Compute Module 5 |
| Kernel | 6.18.57, Raspberry Pi's, the Pi 4's source with the same four patches |
| GPU | V3D 7.1 with Mesa: OpenGL ES 3.1 and desktop OpenGL |
| Picture, sound | HDMI, either socket, 1920x1080 at 60 Hz |
| Network | Ethernet, Wi-Fi 2.4 and 5 GHz, Bluetooth, all on the board: the Pi 4's radio chip |
| Start | the board's own firmware, then the kernel. No `start4.elf`: that is on the board |
| Two systems, update over the network | as on the Pi 4 |
| Power button, cooler with a fan | the board's own, drivers in the kernel |
| Status LCD | the Pi 4's, same pins. May be missing |
| ESP-NOW | the Pi 4's patch, not tried |

## What differs from the Pi 4

- `os/board/rpi5/` has only what differs. The scripts, patches, status LCD and `check.sh` are the Pi 4's, in `os/board/rpi4/`.
- **Pages of 4 KB**, where Raspberry Pi's own kernel for it has 16 KB: apps and emulators are the same files on all our boards. Speed Dreams runs with 16 KB, "measurably faster" by its notes.
- Ethernet, USB, fan and pins are in a second chip, RP1. Its drivers are built in: without them there is no controller and no network.
- The serial console is on the small socket between the two HDMI ones, 115200 baud, and always on.
- Overlays have names of their own: `disable-wifi-pi5`, `disable-bt-pi5`.
- A 5 V, 3 A supply gives all USB sockets together 600 mA. Raspberry Pi's own 5 A supply lifts that by itself; for another one of 5 A write `usb_max_current_enable=1` into `user.txt`.

## Build and check

    BOARD=rpi5 os/build.sh dev                       # -> os/output/dev-rpi5/images/sdcard.img, kernel.vfat, rootfs.squashfs
    BOARD=rpi5 sh os/board/rpi4/check.sh
    BOARD=rpi5 sh os/test/rpi4.sh                    # the card in an emulator, with a stand-in for the firmware
    python3 sdk/tools/firmware.py make OUT os/output/dev-rpi5/images --board rpi5 --text "What is new"

Image 2027.01.01-1027: all 189 checks of `check.sh` and all 94 in the emulator pass. There the board's own kernel starts the very card: setup, home screen, `/sd`, SSH, DevLink, updates in both directions.
The emulator has none of the chip's own parts: display, GPU, sound, RP1, Wi-Fi and the firmware are not tested.

Flash it with SBC Imager (`docs/IMAGER.md`) or as in `docs/RPI4.md`.

## The first start

As in `docs/RPI4.md`. Look at these first:

| To confirm | How | If not |
|---|---|---|
| the picture comes | watch the TV | `cmdline=shell.txt` in `user.txt` gives a login on HDMI; the serial console |
| USB controller, network | setup | `dmesg \| grep -i rp1` |
| GPU "V3D 7.1", not "llvmpipe" | `glmark2-es2-drm --off-screen` | `ls /dev/dri` |
| the fan turns under load | Board Benchmark's heat test | `cat /sys/class/hwmon/hwmon*/fan1_input` |
| sound, on both sockets | any game | `aplay -l`: `vc4hdmi0`, `vc4hdmi1` |
| **an update over the network** | `lx-update install --unsigned` | the old system starts. How the firmware numbers partitions was measured on a Pi 4 only (`docs/UPDATE.md`) |
| `safe_size`, `steady_mhz`, `tier` | the HD games, Board Benchmark | `boards/rpi5.toml`: the Pi 4's values or guesses |

Known from the Speed Dreams Console: the kernel's display driver crashed once in about 40 runs, as the game ended and its picture was taken away (`drm_atomic_helper_cleanup_planes`). Here lx-core keeps the display when an
app ends; if it is seen all the same, its log is in `/data/log`.
