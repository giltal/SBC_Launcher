#!/bin/sh
# Runs after the images are made: assembles sdcard.img. $1 = images directory.
set -eu
D=$(dirname "$0")
cp "$D/sbc.env" "$D/README.txt" "$BINARIES_DIR/"
exec support/scripts/genimage.sh "$1" -c "$D/genimage.cfg"
