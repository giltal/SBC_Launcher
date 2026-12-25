# ROCK 2F facts

Only output from the real board counts here. For each item: the exact command, the raw output, a
one-line conclusion, the date and the image it ran on.

S0 is measured; S1 to S5 are not. What the design assumes from documentation and source code is in the
"ROCK 2F" section of `architecture.html`.

## S0 boot: per-stage times, kernel, U-Boot, Mesa, idle memory

2026-12-25, dev image of commit 8af4b27 (`sdcard.img` sha256 0eb3b89e...), 2 GB board, SanDisk card, 1080p TV,
USB Ethernet. No serial cable.

**It boots to a shell with HDMI on, and SSH works over USB Ethernet.** `cat /proc/version /proc/meminfo`, `cat /proc/cmdline`:

    Linux version 6.1.118 (giltal@AutoMate) (aarch64-buildroot-linux-gnu-gcc.br_real (Buildroot -gfdd5941e) 14.4.0, GNU ld (GNU Binutils) 2.46.1) #2 SMP Thu Dec 24 23:27:34 IST 2026
    MemTotal:        2026756 kB
    MemFree:         1908820 kB
    MemAvailable:    1912972 kB
    androidboot.fwver=ddr-v1.14-c097eb3447,bl31-v1.21,uboot-12/24/2026

**Times.** `dmesg`; its clock already stands at about 3.5 s when the kernel starts. One boot, untuned, no figure for U-Boot alone:

    [   10.609705] mmc0: new ultra high speed SDR104 SDHC card at address aaaa
    [   11.127601] VFS: Mounted root (squashfs filesystem) readonly on device 179:2.
    [   11.839198] userspace ready at 8.08 s
    [   16.740489] sbc: eth0 has address 10.100.102.76

The display driver takes about 5.5 s of this: `initcall_debug` in the diagnostic start-up gave 5524053 us for
`rockchip_drm_init`, with `dwhdmi-rockchip ff8d0000.hdmi: ddc read failed` five times, once a second. Look at this
first when tuning.

**Idle memory**, `free -m` over SSH: 1979 MB total, 83 MB used. Not yet with `mem=1G` or on a 1 GB board.

**Card.** SanDisk SC32G: SDR104, 600 MB read in 10 s, 144 MB written and read back correctly, no errors.
Another card (manfid 0x000011, oemid 0x1111, empty name) stopped answering on the same board and image
(`mmc0: card never left busy state`, `mmcblk0: recovery failed!`). The plain image never started from it. Use a known brand.

**Seen, not fixed.** `rtl_nic/rtl8153b-2.fw` is missing; the adapter works without it. wlan0 exists; no connection tried.
## S1 GPU: lima, glmark2 with GPU clock, planes with formats and scaling limits
## S2 frame path: unprivileged process draws, another shows it
## S3 planes: scaling, menu overlay, frozen app
## S4 loader on real arm64
## S5 OpenGL 2.1: Mesa against gl4es
