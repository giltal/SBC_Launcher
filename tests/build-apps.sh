#!/bin/sh
# build-apps.sh <output folder> <C compiler and its flags...>: the P4 apps, from their unchanged source, and ours
# P4 = the ESP32_P4_Launcher checkout (default: beside this repository)
set -eu
O=$1; shift; R=$(cd "$(dirname "$0")/.." && pwd); P4=${P4:-$R/../ESP32_P4_Launcher}; mkdir -p "$O"
F="-w -O2 -fPIC -shared -fvisibility=hidden -Dmain=papp_main -I$R/abi -I$R/sdk/include -DPAPP_APP_VERSION=\"1.0.0\""
app() { n=$1; shift; "$@" $F "$SRC" "$R/sdk/runtime/sdk_module.c" -Wl,--allow-shlib-undefined -o "$O/$n.papp" -lm; }
for a in hello gfx_demo thread_test audio_test input_test; do SRC=$P4/apps/$a/main.c; app $a "$@"; done
for a in selftest padshow; do SRC=$R/tests/apps/$a.c; app $a "$@"; done
D=$P4/apps/doom; V=$P4/apps/common/v1compat; T=$O/doom.tmp; rm -rf "$T"; mkdir "$T"
DF="-DPAPP_APP_SIDE=1 -DRETRO_GO=1 -DHAVE_CONFIG_H=1 -DIRAM_ATTR= -fno-common -I$D/compat -I$D/prboom -I$V"
GF="$DF -Dpapp_exit_requested=v1_exit_requested -Dmain=v1_game_main -Dopl_synth_player=v1_doom_player"
one() { s=$1; shift; "$@" -w -Werror=incompatible-pointer-types -Wno-error=implicit-function-declaration -O2 -fPIC -fvisibility=hidden -I"$R/abi" -I"$R/sdk/include" -c "$s" -o "$T/$(basename "$s" .c).o"; }
one "$V/v1_host.c" "$@" $DF -Dmain=papp_main -DPAPP_APP_VERSION='"1.0.0"' -DV1_MENU_BUTTON=PAPP_BTN_X -DV1_VOLUME_BUTTON=0 '-DV1_ID="game.doom"' '-DV1_NAME="Doom"'
one "$R/sdk/v1compat/v1_doom.c" "$@" $DF; one "$R/sdk/v1compat/v1_linux.c" "$@" $DF
for s in main i_video i_sound i_system rg_stubs; do one "$D/papp_$s.c" "$@" $GF; done
for s in $(sed -n '/^GAME = /,/\]/p' "$D/build.py" | grep -o '[a-z0-9_]*\.c'); do echo "$D/prboom/$s"; done |
  xargs -P 6 -I{} sh -c 's=$1; shift; case $s in */d_client.c) set -- "$@" -DI_GetTime=v1_doom_time;; esac; "$@" -c "$s" -o "$0/$(basename "$s" .c).o"' "$T" {} "$@" -w -O2 -fPIC -fvisibility=hidden $DF -Dmain=v1_game_main
"$@" $F "$T"/*.o "$R/sdk/runtime/sdk_module.c" -Wl,--allow-shlib-undefined -o "$O/doom.papp" -lm; rm -rf "$T"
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
