#!/bin/bash
# Builds glmark2 2023.01 (GPL-3.0+, not ours, not in the Store) in its "gbm" variant, to compare a board's GPU with numbers others have published.
#   apps/boardbench/glmark2.sh os/output/dev-rpi4 out/glmark2-es2-gbm       (in WSL or Linux, after a build of the dev image)
# The dev image has glmark2-es2-drm, which always draws at the TV's size. This variant draws at any size, without the display, so lx-core goes on running.
# On the board: copy it to /tmp, then   /tmp/glmark2-es2-gbm -s 800x600 -b :duration=3      (its scenes are in the dev image, /usr/share/glmark2)
set -e
O=$(cd "$1" && pwd); OUT=$(realpath -m "$2"); S=$O/build/glmark2-2023.01; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
[ -f "$S/buildroot-build/cross-compilation.conf" ] || { echo "no glmark2 in $O: build the dev image first"; exit 1; }
cp -r "$S" "$W/src"; C=$S/buildroot-build/cross-compilation.conf; cd "$W/src"; export PATH=$O/per-package/glmark2/host/bin:$O/host/bin:$PATH
meson setup "$W/b" --cross-file "$C" --buildtype=release --prefix=/usr -Dflavors=gbm-glesv2 > "$W/log" || { tail -20 "$W/log"; exit 1; }
ninja -j4 -C "$W/b" > "$W/log" || { tail -20 "$W/log"; exit 1; }
mkdir -p "$(dirname "$OUT")"; aarch64-linux-strip -o "$OUT" "$W/b/src/glmark2-es2-gbm"; ls -l "$OUT"
