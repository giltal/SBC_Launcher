# Raspberry Pi 4 Model B

The third chip. **Started on the owner's board on 2026-12-31** (Pi 4 Model B Rev 1.5, 1 GB, system 2026.12.31-1425): picture, setup, games, emulators, a USB controller, Ethernet and the status LCD work.
What the first evening found is under "Found on the board"; what nobody tried yet under "Not proven".

## What is built

| | |
|---|---|
| Boards | Pi 4 Model B, 1 GB and more. Not the Pi 400 or Compute Module 4: their device trees are not on the card |
| Kernel | 6.18.57, Raspberry Pi's, with our two patches for controllers and exFAT |
| GPU | V3D 4.2 with Mesa: OpenGL ES 3.1 and OpenGL 2.1 |
| Picture | HDMI, either socket (seen on the second one, HDMI 1), 1920x1080 at 60 Hz |
| Sound | HDMI, the socket with the TV |
| Network | Ethernet, Wi-Fi 2.4 and 5 GHz, Bluetooth, all on the board |
| Start | the Pi's own firmware, then the kernel. No U-Boot |
| Two systems, update over the network | yes, `docs/UPDATE.md` |
| Status LCD, power button | yes, both may be missing |
| ESP-NOW | built in, with a patch of ours for the Wi-Fi driver; not tried on a board: `docs/ESPNOW.md` |

## Build and check

    BOARD=rpi4 os/build.sh dev                       # -> os/output/dev-rpi4/images/sdcard.img, kernel.vfat, rootfs.squashfs
    sh os/board/rpi4/check.sh                        # the image: partitions, files, kernel options, firmware
    sh os/test/rpi4.sh                               # the card in an emulator, with a stand-in for the firmware
    python3 sdk/tools/firmware.py make OUT os/output/dev-rpi4/images --board rpi4 --text "What is new"

Image 2026.12.31-1425, 2026-12-31 (SBC Imager with an earlier one, 0036): all 182 checks of `check.sh` and all 94 in the emulator pass, and SBC Imager's test writes it over a card and keeps the games. In the emulator the board's own kernel starts the very card:
setup, home screen, `/sd`, SSH, DevLink, a cover read without rights, updates in both directions, a system that does not start, the plug pulled at bad moments.

## Flash

SBC Imager (`docs/IMAGER.md`) keeps games and settings of a card that is already ours. Any other works too: Raspberry Pi Imager with "Use custom" and **no** settings,
balenaEtcher, or `dd`. For SSH put your public key into `authorized_keys` on the partition the PC shows. The Pi's boot chip should have a firmware of 2022 or later;
Raspberry Pi Imager's "Bootloader" card brings an old one up to date.

## The first start

1. Card in, TV on either HDMI socket, a controller or keyboard on USB, network cable if there is one. Then power: a 5 V, 3 A supply.
2. The setup should be on the TV after some seconds. It finds a controller, asks for Wi-Fi, and makes the games' partition from the rest of the card.
3. Look at these, in this order. Settings and `/data/log` tell most of it; over SSH `dmesg`, `/run/lx-core.log`, `/run/drivers.log`, `/run/panel.log`.

| To confirm | How | If not |
|---|---|---|
| the picture comes, once | watch the TV | `cmdline=shell.txt` in `user.txt` gives a login on HDMI in place of the launcher |
| the time to the first picture | `dmesg \| grep "first picture"` | note it on this page |
| both planes: menu over a game, a small game made large | HOME in any game | `/run/lx-core.log` |
| GPU: "V3D 4.2" and not "llvmpipe" | `gpu_test` | `ls /dev/dri` |
| sound | any game | `aplay -l`: `vc4hdmi0` |
| Wi-Fi, Bluetooth controller | setup | `dmesg \| grep -e brcm -e hci` |
| 1 GB is enough | `free -m` beside a large game | less `app_mb` in `boards/rpi4.toml` |
| **a system update is tried, kept, and taken back** | Settings, or `lx-update install --unsigned`, before the card holds anything dear | the old system starts: send `lx-update status` |
| heat and `safe_size` | `gpu_test`; the status LCD | a heat sink; `boards/rpi4.toml` |

## Status LCD

As on the RetroArch-PI: a 2.4" ST7789V, 320x240. It shows the running game's cover, name and system, or "In the menu", and the address, temperature, clock, load and time since the start,
once a second. There is no menu on it and no copy of the TV's picture. Covers are the file picker's: `covers/<system>/<game>.jpg` on the card.
It goes dark when the board shuts down.

| LCD | Pi 4 |
|---|---|
| VCC, GND | 3.3 V (pin 17), GND (pin 20) |
| SCL, SDA | GPIO11 (pin 23), GPIO10 (pin 19) |
| CS | GPIO8 (pin 24) |
| DC | GPIO25 (pin 22) |
| RES | GPIO27 (pin 13) |
| BLK | GPIO18 (pin 12) |

The board cannot tell whether an LCD is there. Without one the pins are driven all the same, so **put nothing else on them**, and `lx-panel` draws for nobody. To free them, take the five lines of the status LCD out of
`config.txt`; the next system update brings them back. Upside down: `0x60` to `0xA0` in `os/board/rpi4/post-build.sh`.

## Power button

Between GPIO3 (pin 5) and ground (pin 6). It ends a running app, shuts down, and starts the board again.

## May the image be passed on?

By our reading of the licences, yes, for use on a Raspberry Pi, with the licence texts that are on it: the start-up files are Broadcom's (`LICENCE.broadcom` beside them), the Wi-Fi and
Bluetooth firmware too (`/lib/firmware/brcm/LICENSE`: unchanged, only for their chips). Not an image with somebody's `authorized_keys` on it, such as the owner's own. Nothing was published.

## Found on the board

- **The picture stood still once a menu, a question or a file list came up** (system 1425). The chip's lowest plane has a `zpos` that cannot be changed, and lx-core set it: the kernel then refuses the whole
  commit with "Invalid argument". lx-core leaves such a `zpos` alone now. `tests/host/kms_test.c` has a made-up display that refuses as the kernel does.
- **No sound with the TV on HDMI 1**: each socket is a sound card of its own, and one without a TV answers "Unknown error 524". `[sound] device` in the board profile may name several now; the first that opens is used.
- init tried the serial port of a USB cable every second, on a board that has none, and filled the system log.
- FB Alpha: 137 of the owner's 141 files play, at 59 to 60 pictures/s, the largest after 6 s of loading. Three lack a part, one is no game. Many Neo Geo games had failed because of an incomplete `neogeo.zip` beside them.
- Space Karting, Dustline, Gorgewing and Skyrift HD: 60.0 pictures/s at 1024x768. Benchmark: `docs/BENCHMARKS.md`.
- **The first update over the network did not start** (2248): the firmware does not number partitions as we did. The old system stayed, as meant. `docs/UPDATE.md` has the rule. Corrected in 2027.01.01-0032, which was installed over the network, tried,
  kept, and started again after an ordinary restart. A Pi 4 with an older system needs the new `lx-update` for this one step, or a card written anew.
- First picture 1.4 s after the kernel starts, `userspace ready` after 2.1 s; what the Pi's firmware needs before that was not timed.

## Not proven

- An update of system a (its kernel then goes to partition 5), and a new system that breaks in the middle of its try, on the board itself. In the emulator both work; its stand-in for the firmware now counts partitions as the real one does.
- Wi-Fi with traffic, Bluetooth controllers, ESP-NOW, the button, the picture on HDMI 0, memory with the largest games. That the sound is clean: the device takes it without a gap, nobody listened yet.
