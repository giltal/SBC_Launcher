#!/bin/sh
# Builds menu and scale, and draw of S2 beside them, into os/output/s3. Needs a finished os/build.sh dev.
set -eu
H=$(cd "$(dirname "$0")" && pwd); O=$H/../../os/output; mkdir -p "$O/s3"
sh "$H/../s2_frame_path/build.sh"; cp "$O/s2/draw" "$O/s3/"
CC=$(ls "$O"/dev/host/bin/aarch64-buildroot-linux-gnu-gcc); S=$("$CC" -print-sysroot)
for p in menu scale; do "$CC" -O2 -Wall -Wextra -I"$S/usr/include/libdrm" "$H/$p.c" -o "$O/s3/$p" -ldrm; done
