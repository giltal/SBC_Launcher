#!/bin/sh
# Runs after the images are made: assembles the cards. $1 = images directory.
set -eu
D=$(dirname "$0")
cp "$TARGET_DIR/usr/share/lx/system.txt" "$BINARIES_DIR/"
cp "$D/sbc.env" "$D/README.txt" "$D/grub.cfg" "$BINARIES_DIR/"
for c in zero3w 4pro; do echo "set dtb=$c.dtb" > "$BINARIES_DIR/board-$c.cfg"; done
# The slot record of a new card, as GRUB and lx-update read it, and its copy: one sector each
rec() { { printf '# GRUB Environment Block\nlx_slot=a\nlx_try=none\nlx_left=0\nlx_write=no\n'; printf '%512s' '' | tr ' ' '#'; } | head -c 512; }
{ rec; head -c 3584 /dev/zero; rec; } > "$BINARIES_DIR/slots.bin"
exec support/scripts/genimage.sh "$1" -c "$D/genimage.cfg"
