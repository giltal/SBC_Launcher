#!/bin/sh
# Runs after the images are made: assembles the card, for the Raspberry Pi 4 and (BOARD_DIR) 5. $1 = images directory.
set -eu
D=${BOARD_DIR:-$(dirname "$0")}
cp "$TARGET_DIR/usr/share/lx/system.txt" "$BINARIES_DIR/"
# Copied here and not by the package rpi-firmware: that one copies them once, and an edited file would not reach the card
cp "$D/config.txt" "$D/cmdline.txt" "$D/shell.txt" "$D/README.txt" "$BINARIES_DIR/"; cp "$D/config.txt" "$BINARIES_DIR/tryboot.txt"
cp "$BUILD_DIR"/rpi-firmware-*/boot/LICENCE.broadcom "$BINARIES_DIR/"
[ "$(wc -l < "$D/cmdline.txt")" = 1 ] && [ "$(head -c 34 "$D/cmdline.txt")" = "root=/dev/mmcblk0p2 lx.slot=a root" ] || { echo "cmdline.txt: one line, and lx-update changes its first words" >&2; exit 1; }
# Files that lx-update writes to later, in place: padded, each within one sector of the card
pad() { { cat "$1"; head -c 480 /dev/zero | tr '\0' '\n'; } | head -c 480 > "$2"; [ "$(wc -c < "$1")" -le 480 ] || { echo "$1 is too long" >&2; exit 1; }; }
pad "$D/user.txt" "$BINARIES_DIR/user.txt"
# Which system starts. As flashed: the one whose kernel is beside this file. core/lxtryboot.h writes the later ones
printf '# lx-slots-1 a=1\n[all]\ntryboot_a_b=1\n[tryboot]\nboot_partition=1\n' > "$BUILD_DIR/autoboot.txt"
pad "$BUILD_DIR/autoboot.txt" "$BINARIES_DIR/autoboot.txt"
exec support/scripts/genimage.sh "$1" -c "$D/genimage.cfg"
