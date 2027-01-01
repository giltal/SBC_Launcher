# Raspberry Pi 5

The fourth chip. **Runs** on the owner's Pi 5 (Rev 1.1, 1 GB) since 2027-01-01, from the first start on. Made on 2027-01-01 from the Pi 4's system (`docs/RPI4.md`, which also holds for everything not said here), the kernel's source, and the owner's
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
The emulator has none of the chip's own parts: display, GPU, sound, RP1, Wi-Fi and the firmware are tested only on the board.

Flash it with SBC Imager (`docs/IMAGER.md`) or as in `docs/RPI4.md`.

## Measured on the board, 2027-01-01

- The owner flashed 1027, went through setup, installed the emulators from the Store, and played Dustline and an FB Alpha game.
- **First picture 0.72 s after the kernel, everything started 1.31 s** (Pi 4: 1.49 and 2.16). Ethernet has an address at 5.1 s.
- GPU "V3D 7.1.10.2", OpenGL by Mesa 26.2.8. Picture 1920x1080 at 60 Hz. Sound opens on `vc4hdmi0`.
- Space Karting, Dustline, Gorgewing and Skyrift HD: 60.0 pictures/s, 0 late, at 1024x768. One picture's scene takes the GPU about 2 to 3 ms of the 16.7.
- Emulators at the game's speed: Dreamcast, N64, PSP, PlayStation, FB Alpha, SNES, GBA. As fast as they can, in the first 12 to 25 s of one game each: Dreamcast 11 times, N64 7.5, PSP 8.9, PlayStation 10, FB Alpha 27, SNES 10, GBA 77. Those are
  intros and menus, not play: a race in the same game asks for more.
- Numbers of the chip: `docs/BENCHMARKS.md`. About 1.9 times a Pi 4 in CoreMark, 2.9 in an interpreter, 2.6 in the GPU.
- Wi-Fi finds networks (2.4 GHz; no 5 GHz one was seen), Bluetooth starts. Neither was used yet.
- The boot log has one warning with a call trace at 0.29 s (`__request_module`, from `macb_probe`): the Ethernet driver asks for a module while it starts in parallel. Its driver is built in, and Ethernet runs at 1 Gbit/s.

**An update over the network works** (2027-01-01): 1027 installed 1228 with `lx-update install --unsigned`, tried it once from the second half of the card, kept it, and it stayed after an ordinary restart. So the firmware numbers
the partitions as on the Pi 4. First picture 0.74 s, everything started 1.27 s. Image 1228: 189 checks of `check.sh`, 94 in the emulator.

**The fan**: the owner's has two wires, 5 V (pins 4 and 6 of the 40): no speed control, no count, always on. `cooling_fan` stays "disabled" and there is no `fan1_input`, which is right for it. A four-wire fan on the
board's own socket is not tried; `dtparam=cooling_fan` in `user.txt` switches its driver on if the firmware does not (tried without such a fan: the driver starts, `fan1_input` 0).

| Three minutes of everything | Processor keeps | GPU keeps | Hottest |
|---|---|---|---|
| bare chip | 83 % | 84 % | 85 C |
| heat sink and the two-wire fan, started at 39 C | 94 % | 98 % | 84 C |

It slows down after two minutes instead of 40 seconds. Still climbing to 84 C with air moving is more than expected: whether the fan turned during that test was not seen.

**The HD games at 1920x1080**: all four 60.0 pictures/s, at most 1 late in 5 s, processor 1 ms a picture.

Not tried: Wi-Fi with traffic, Bluetooth pads, the second HDMI socket, the power button, the status LCD, ESP-NOW.

## The first start

As in `docs/RPI4.md`. Look at these first:

| To confirm | How | If not |
|---|---|---|
| the picture comes | watch the TV | `cmdline=shell.txt` in `user.txt` gives a login on HDMI; the serial console |
| USB controller, network | setup | `dmesg \| grep -i rp1` |
| GPU "V3D 7.1", not "llvmpipe" | `glmark2-es2-drm --off-screen` | `ls /dev/dri` |
| the fan turns under load | Board Benchmark's heat test | `cat /sys/class/hwmon/hwmon*/fan1_input` |
| sound, on both sockets | any game | `aplay -l`: `vc4hdmi0`, `vc4hdmi1` |
| `safe_size`, `steady_mhz`, `tier` | the HD games, Board Benchmark | `boards/rpi5.toml`: the Pi 4's values or guesses |

Known from the Speed Dreams Console: the kernel's display driver crashed once in about 40 runs, as the game ended and its picture was taken away (`drm_atomic_helper_cleanup_planes`). Here lx-core keeps the display when an
app ends; if it is seen all the same, its log is in `/data/log`.
