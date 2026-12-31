#!/bin/sh
# build-apps.sh <output folder> <C compiler and its flags...>: the P4 apps, from their unchanged source, and ours.
# With gcc they are for this computer. P4 = the ESP32_P4_Launcher checkout (default: beside this repository)
set -eu
O=$1; shift; R=$(cd "$(dirname "$0")/.." && pwd); P4=${P4:-$R/../ESP32_P4_Launcher}; mkdir -p "$O"
unset PAPP_CC; case $1 in *gcc) export PAPP_CC="$*";; esac
export PAPP_OUT="$O/out"
app() { n=$1; shift; python3 "$R/sdk/tools/papp_build.py" "$@" > "$O/$n.log" 2>&1 && mv "$O/out/$n/$n.papp" "$O/out/$n/$n.elf" "$O/" || { cat "$O/$n.log"; touch "$O/failed"; }; }
rm -f "$O/failed"
for a in hello gfx_demo thread_test audio_test input_test libc_test browse_test espnow_test; do app $a --name $a --src $P4/apps/$a/main.c & done
for a in selftest padshow uitest crasher gpu_test gpu_bench espn_test net_test; do app $a --name $a --src $R/tests/apps/$a.c & done; wait
app fast --name fast --clock full --src $P4/apps/gfx_demo/main.c; app steady --name steady --clock steady --src $P4/apps/gfx_demo/main.c
app doom "$P4/apps/doom/build.py"
app spacekarting_hd "$R/games/spacekarting_hd/build.py"
app dustline_hd "$R/games/dustline_hd/build.py"
app gorgewing_hd "$R/games/gorgewing_hd/build.py"
app skyrift_hd "$R/games/skyrift_hd/build.py"
app boardbench "$R/apps/boardbench/build.py"
E3D=${E3D:-$R/../ESP32_P4_3D_Engine}; e=$E3D/e3d              # the 3D engine's own repository
if [ -f "$e/src/e3d_render.c" ]; then app e3d_test --name e3d_test --src "$R/tests/apps/e3d_test.c" $e/src/e3d.c $e/src/e3d_render.c $e/src/e3d_simd_pie.c $e/src/e3d_simd_espv.c --inc $e/include $e/src
else rm -f "$O/e3d_test.papp"; fi
[ ! -e "$O/failed" ]; rm -rf "$O/out"
if [ -f "$P4/SDcard/roms/doom/doom1.wad" ]; then cp "$P4/SDcard/roms/doom/doom1.wad" "$O/doom.wad"; fi      # the free first episode
echo 'just text' > "$O/text.papp"
echo 'int nothing;' > "$O/x.c"; "$@" -w -fPIC -shared "$O/x.c" -o "$O/plain.papp"
cat > "$O/x.c" <<'E'
#include "papp_abi_sbc.h"
static papp_import_t im[] = { { PAPP_FOURCC('N','O','P','E'), 3, PAPP_IMPORT_REQUIRED, 0 } }; static const papp_manifest_t mf = { PAPP_MANIFEST_MAGIC };
static int m(int c, char **v) { return 0; }
__attribute__((visibility("default"))) papp_module_t papp_module = { PAPP_MODULE_MAGIC, PAPP_MODULE_FMT, 1, im, &mf, m };
__attribute__((constructor)) static void b(void) { papp_host_bind(&papp_module); }
E
"$@" -w -fPIC -shared -I"$R/abi" "$O/x.c" -Wl,--allow-shlib-undefined -o "$O/needs.papp"; rm "$O/x.c"
