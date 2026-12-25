#!/bin/sh
# Builds gl4es, the scene (named draw, because show starts that) and show into os/output/s5.
# Needs a finished os/build.sh dev, git and cmake. Usage: build.sh [gl4es source directory]
set -eu
H=$(cd "$(dirname "$0")" && pwd); O=$H/../../os/output; mkdir -p "$O/s5"; G=${1:-$O/gl4es-src}
CC=$(ls "$O"/dev/host/bin/aarch64-buildroot-linux-gnu-gcc)
[ -d "$G" ] || git clone -q https://github.com/ptitSeb/gl4es.git "$G"
git -C "$G" checkout -q afa2a3466a91b6e84c284e95e7586107c4cbd869
cmake -S "$G" -B "$G/b" -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER="$CC" -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DNOX11=ON -DNOEGL=ON -DNO_LOADER=ON -DNO_INIT_CONSTRUCTOR=ON -DGBM=OFF "-DCMAKE_C_FLAGS=-mcpu=cortex-a53 -DEGL_NO_X11 -DMESA_EGL_NO_X11_HEADERS" > "$O/s5/gl4es.log" 2>&1
make -C "$G/b" -j8 >> "$O/s5/gl4es.log" 2>&1
cp "$G/lib/libGL.so.1" "$O/s5/"
"$CC" -O2 -mcpu=cortex-a53 -Wall -Wextra -idirafter "$G/include" "$H/scene.c" -o "$O/s5/draw" -lgbm -lEGL -lm -ldl
sh "$H/../s2_frame_path/build.sh"; cp "$O/s2/show" "$O/s5/"
