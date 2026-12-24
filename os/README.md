# Operating system image

A Buildroot `BR2_EXTERNAL` tree. `buildroot/` is a submodule at release 2026.11 and is never patched.

    git submodule update --init --depth 1 os/buildroot
    make -C os/buildroot BR2_EXTERNAL=$PWD/os O=$PWD/os/output rock2f_defconfig

Buildroot 2026.11 accepts every option in the config. **It has not been built or booted.** Missing, to be
added in Phase 0:

- `board/rock2f/linux.config`: the kernel config the defconfig points at. Start from Armbian's
  `linux-rk35xx-vendor.config`; keep lima, add `HID_PLAYSTATION`.
- U-Boot: start with Radxa's, the one Armbian pairs with the vendor kernel. Then try mainline
  `rock-2-rk3528_defconfig`.
- The partition layout and image script, and a package for the AIC8800 Wi-Fi/Bluetooth driver.
- A `dev` variant with SSH, gdbserver, strace, modetest and glmark2.

Build on Linux. On Windows use WSL2, with the checkout inside the Linux file system.
