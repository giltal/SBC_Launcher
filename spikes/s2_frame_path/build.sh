#!/bin/sh
# Builds draw and show with the compiler of a finished os/build.sh dev, into os/output/s2.
set -eu
H=$(cd "$(dirname "$0")" && pwd); O=$H/../../os/output; mkdir -p "$O/s2"
CC=$(ls "$O"/dev/host/bin/aarch64-buildroot-linux-gnu-gcc); S=$("$CC" -print-sysroot)
"$CC" -O2 -Wall -Wextra -I"$S/usr/include/libdrm" "$H/draw.c" -o "$O/s2/draw" -lgbm -lEGL -lGLESv2 -ldrm -lm
"$CC" -O2 -Wall -Wextra -I"$S/usr/include/libdrm" "$H/show.c" -o "$O/s2/show" -ldrm
