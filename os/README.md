# Operating system image

A Buildroot `BR2_EXTERNAL` tree. `buildroot/` is a submodule at release 2026.11 and is never patched.

    git submodule update --init --depth 1 os/buildroot
    os/build.sh dev            # -> os/output/dev/images/sdcard.img
    os/check-image.sh          # layout and contents
    os/test/run.sh             # boots it in QEMU and tests the start-up scripts

Build on Linux. On Windows use WSL2, with the checkout inside the Linux file system. The first build takes
about an hour, most of it downloads, the compiler and the kernel.

Another board: `BOARD=a733 os/build.sh dev`, for Orange Pi Zero 3W and 4 Pro, `docs/A733.md`; `BOARD=rpi4 os/build.sh dev`, for the Raspberry Pi 4, `docs/RPI4.md`; `BOARD=rpi5`, for the Pi 5, `docs/RPI5.md`. The rest of this page is about the ROCK 2F.

**Boots on a ROCK 2F** (`docs/FACTS_ROCK2F.md`). The emulator uses other kernel options and has no U-Boot, HDMI, GPU
or Wi-Fi, so only the board tests those.

## Dev image

| Partition | Holds |
|---|---|
| raw, sector 64 and 16384 | Rockchip memory set-up + SPL; U-Boot + secure firmware |
| 1 `boot`, FAT | Kernel, device tree, boot script, and settings a PC can edit: see `board/rock2f/README.txt` |
| 2 `system_a`, squashfs | The system, read-only |
| 3 `data`, ext4 | SSH keys, DevLink's PIN, boot logs |
| 5 `kernel_a`, 6 `system_b`, 7 `kernel_b` | Not in the image: the first system update makes them, before 2 GiB. `docs/UPDATE.md` |
| 4 `sd`, exFAT, from 2 GiB to the end of the card | `/sd`: apps, ROMs, saves. Not in the image: the board makes it on its first start, and finds it again after the card was flashed again. `sbc-sd` tells the launcher how far it is in `/run/card.txt`: `docs/SETUP.md` |

Order of the start: `/etc/inittab` mounts the basics and starts `sbc-launch`, which keeps lx-core running. `sbc-services`
runs the scripts in `/etc/init.d` only when lx-core's first picture is on the screen, or after 5 s without one.
`S15sd` prepares and mounts `/sd` in the background; `S60devlink` starts lx-devlink. The picture shows the address and
the PIN. Logs: `/run/lx-core.log`, `/run/sd.log`, `/run/devlink.log`, all kept in `/data/log`.
`lx-core: first picture on the screen` in `dmesg` tells the boot time.

Ways in: a USB Ethernet adapter in a USB-A port, also plugged in later (the address appears on HDMI);
HDMI with a USB keyboard after `extraargs=sbc.shell` in `sbc.env` (root, no password); a USB-C cable to a PC (serial port, and SSH to 10.55.0.1);
Wi-Fi; the serial header at 1,500,000 baud. SSH takes keys only, from `authorized_keys` on partition 1.
It also has gdbserver, strace, modetest, kmscube, glmark2 and evtest. Boot logs are kept in `/data/log`.

## Files

- `configs/rock2f_defconfig` + `configs/rock2f_dev.fragment`: the Buildroot options. `build.sh` stops if one is dropped.
- `board/common/`: the start-up scripts and settings every board has. What differs is in `board/<board>/overlay/etc/sbc-board.conf`.
- `board/rock2f/boot.cmd`: the boot script, which starts one of two systems.
- `board/rock2f/linux.config`: Armbian's `linux-rk35xx-vendor.config`, unmodified. Our changes are in `linux.fragment`.
- `package/uboot-rock2f`: Radxa's U-Boot with the firmware versions Armbian uses for this board.
- `package/sbc-launcher`: the programs of this repository; `build.sh dev` always builds them again.
- `board/rock2f/linux-patches`: our changes to the kernel.
- `package/aic8800-usb`: Wi-Fi and Bluetooth driver from Radxa.

## When a board does not start

Try another card of a known brand first: a bad one looked just like a system that does not start.

`diag/build.sh` makes `output/diag/boot.scr` and `diag.gz`. Copy both to partition 1. The board then starts from
memory, writes `diag1.txt` (hardware, kernel log), starts the normal system and records it in `go.txt`.
If Linux cannot write to the card it restarts once and U-Boot saves the kernel log as `ram.bin`. Not seen on a
board yet. To go back, copy `output/dev/images/boot.scr` to partition 1.

## Later

Release image (Phase 5), mainline U-Boot, LZ4 kernel, kernel trim: about
1,900 modules are still built.
