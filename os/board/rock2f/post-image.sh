#!/bin/sh
# Runs after the images are made: assembles sdcard.img. $1 = images directory.
set -eu
D=$(dirname "$0")
# Here and not in Buildroot's uboot-tools, which would make it only once
"$HOST_DIR/bin/mkimage" -C none -A arm64 -T script -d "$D/boot.cmd" "$BINARIES_DIR/boot.scr"
cp "$D/sbc.env" "$D/README.txt" "$BINARIES_DIR/"
exec support/scripts/genimage.sh "$1" -c "$D/genimage.cfg"
