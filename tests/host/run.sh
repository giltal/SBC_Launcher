#!/bin/sh
# Runs without a board. Needs: gcc, python3 with ziglang (pip install ziglang).
# The loader test also needs qemu-aarch64-static and an arm64 glibc (Debian/Ubuntu:
# qemu-user-static, libc6-arm64-cross); it is skipped without them.
# The launcher test needs cmake, EGL's headers (libegl-dev), LVGL 9.6.1 unpacked in ~/lvgl (or LVGL=<folder>), libpng's and libjpeg's headers, for Bluetooth also those of dbus-1 with dbus-daemon, python3-dbus and python3-gi, and the ESP32_P4_Launcher checkout beside this repository (or P4=<folder>).
set -eu
cd "$(dirname "$0")/../.."
B=build/host; rm -rf $B; mkdir -p $B
I="-Iabi -Isdk/include"
A64="python3 -m ziglang cc -target aarch64-linux-gnu.2.36"
F="-O2 -fPIC -fvisibility=hidden -mcpu=cortex_a53 -DPAPP_APP_VERSION=\"1.0.0\""

echo '#include "papp_abi_sbc.h"' > $B/h.c
$A64 $I -Wall -c $B/h.c -o $B/h64.o
python3 -m ziglang cc -target arm-linux-gnueabihf.2.36 $I -Wall -c $B/h.c -o $B/h32.o
echo "PASS headers compile for arm64 and 32-bit ARM"

gcc -Wall $I prototypes/cpu_rank/cpu.c -o $B/cpu
mk() { d=$B/$1/cpu$2; mkdir -p $d/cpufreq $d/regs/identification $d/topology
  echo $3 > $d/cpufreq/cpuinfo_max_freq; echo $4 > $d/regs/identification/midr_el1; echo $5 > $d/topology/cluster_id; }
for c in 0 1 2 3 4 5; do mk a733 $c 1794000 0x412fd050 0; done
for c in 6 7; do mk a733 $c 2002000 0x413fd0b1 1; done
for c in 0 1 2 3; do mk rock2f $c 2016000 0x410fd034 0; done
$B/cpu $B/a733 A733 | grep -q 'perf 0x3 eff 0xfc; order: 0->cpu6(d0b) 1->cpu7(d0b)'
$B/cpu $B/rock2f ROCK2F | grep -q 'perf 0xf eff 0;'
echo "PASS core ranking (simulated A733 and ROCK 2F)"
if command -v ip >/dev/null && unshare -rn true 2>/dev/null; then sh tests/two_networks.sh; else echo "SKIP two networks: needs ip and unshare"; fi

L=prototypes/loader; S=sdk/runtime/sdk_module.c
$A64 -w -O2 -rdynamic $I $L/host.c -o $B/lx-run -ldl
$A64 -w $F -Dmain=papp_main -shared $I $L/hello.c $S -Wl,--allow-shlib-undefined -o $B/hello.arm64.papp
python3 -m ziglang c++ -target aarch64-linux-gnu.2.36 -w $F -Dmain=papp_main -shared -fno-exceptions $I $L/ctor.cpp -x c $S -Wl,--allow-shlib-undefined -o $B/ctor.arm64.papp
echo "PASS loader prototype and apps build for arm64"
if command -v qemu-aarch64-static >/dev/null && [ -e /usr/aarch64-linux-gnu/lib/libc.so.6 ]; then
  qemu-aarch64-static -L /usr/aarch64-linux-gnu $B/lx-run $B/hello.arm64.papp $B/ctor.arm64.papp > $B/log 2>&1 || true
  cat $B/log | sed 's/^/  | /'
  grep -q '200 launches: 0 failures' $B/log; grep -q 'missing required interface: exit 125' $B/log
  grep -q 'hang, forced: exit -1 signal 9' $B/log; grep -q 'after crash: exit 0' $B/log; grep -q 'app process: ok' $B/log
  echo "PASS loader prototype runs (emulated)"
else echo "SKIP loader run: qemu or arm64 glibc missing"; fi

gcc -Wall -Wextra -Iabi tests/host/pad_test.c core/pad.c -o $B/pad_test; $B/pad_test > $B/log || { cat $B/log; exit 1; }
echo "PASS pads, sticks, wheels and keys as the kernel reports them"

gcc -Wall -Wextra tests/host/espnow_frame.c -o $B/espnow_frame
for v in 1 2; do for n in 0 1 250 251 500 1470; do
  r=$($B/espnow_frame $v 5 77 $n | $B/espnow_frame | cut -d' ' -f1,2)
  [ "$r" = "$n $v" ] || { [ $v = 1 ] && [ $n -gt 250 ] && [ "${r%% *}" = -1 ]; } || { echo "FAIL ESP-NOW frame: version $v, $n bytes: $r"; exit 1; }
done; done
echo "PASS ESP-NOW packets, made and read"
gcc -std=gnu11 -Wall -Wextra -Icore tests/host/espnow_brcm.c -o $B/espnow_brcm && $B/espnow_brcm

gcc -Wall -Wextra -Wno-unused-parameter -g -fsanitize=address,undefined -Itests/host/v1stub tests/host/v1_test.c sdk/v1compat/v1_low.c sdk/v1compat/v1_duke3d_pad.c -lpthread -o $B/v1_test && $B/v1_test > $B/log 2>&1 || { cat $B/log; exit 1; }
echo "PASS P4 games that keep addresses in 32 bits: their memory, and Duke's pad"
gcc -Wall -Wextra -g -fsanitize=address,undefined tests/host/tryboot_test.c -o $B/tryboot_test; python3 tests/tryboot.py $B/tryboot_test
gcc -Wall -Wextra tests/host/panel_test.c -o $B/panel_test; $B/panel_test
for t in kms sound; do gcc -Wall -Wextra -g -fsanitize=address,undefined -Itests/host/hwfake -Icore -Iabi tests/host/${t}_test.c -o $B/${t}_test; ASAN_OPTIONS=detect_leaks=0 $B/${t}_test; done      # the display and the sound card are made up
python3 tests/a800_cart.py gcc
python3 tests/v1_quit.py gcc
python3 tests/net_guard.py
python3 tests/build_fresh.py

python3 tests/host/check_test.py $B/check > $B/log 2>&1 || { cat $B/log; exit 1; }
echo "PASS papp_build and papp_check: good apps pass, bad ones are named"

P4=${P4:-$PWD/../ESP32_P4_Launcher}; export P4
E3D=${E3D:-$PWD/../ESP32_P4_3D_Engine}; export E3D
if command -v cmake >/dev/null && [ -d "$P4/apps/hello" ]; then
  cmake -S . -B $B/pc -DLVGL_DIR="${LVGL:-$HOME/lvgl}" > $B/cmake.log && make -C $B/pc -j"$(nproc)" >> $B/cmake.log 2>&1 || { tail -30 $B/cmake.log; exit 1; }
  sh tests/build-apps.sh $B/apps gcc
  [ -f $B/apps/e3d_test.papp ] || echo "SKIP the e3d engine on the GPU: no ESP32_P4_3D_Engine beside this repository (or E3D=<folder>)"
  SD=
  if [ -f $B/apps/doom.wad ] && unshare -rm true 2>/dev/null; then
    SD=$PWD/$B/sd; mkdir -p $SD/roms/doom $SD/saves/doom; cp $B/apps/doom.wad $SD/roms/doom/
  else echo "SKIP Doom and DevLink: no doom1.wad in the P4 repository, or unshare is not allowed here"; fi
  EMU=
  if unshare -rm true 2>/dev/null; then                    # the console emulators, with small games of our own
    for t in nes gb sms; do (PAPP_CC=gcc PAPP_OUT=$PWD/$B/emu python3 sdk/tools/papp_build.py "$P4/apps/$t/build.py" > $B/emu-$t.log 2>&1 || { tail -5 $B/emu-$t.log; touch $B/emu-$t.failed; }) & done
    (PAPP_CC=gcc PAPP_OUT=$PWD/$B/emu python3 sdk/libretro/build.py --test "$PWD/tests/apps/retro_core.c" > $B/emu-test.log 2>&1 || { tail -5 $B/emu-test.log; touch $B/emu-test.failed; }) & wait; EMU="nes gb sms test"
    PAPP_CC=gcc PAPP_OUT=$PWD/$B/emu python3 sdk/libretro/build.py --test "$PWD/tests/apps/retro_core.c" gl > $B/emu-testgl.log 2>&1 || { tail -5 $B/emu-testgl.log; touch $B/emu-testgl.failed; }
  else echo "SKIP console emulators: unshare is not allowed here"; fi
  GPU=gpu; ldconfig -p | grep -q libEGL_mesa || { GPU=; echo "SKIP GPU: no Mesa EGL here (Debian/Ubuntu: libegl-mesa0, libegl-dev, libgles-dev)"; }
  [ -z "$GPU" ] || [ -z "$EMU" ] || EMU="$EMU testgl"
  python3 tests/panel.py "$B/pc" "$B/apps" || touch $B/panel.failed
  python3 tests/app_env.py "$PWD/$B/pc" || touch $B/appenv.failed
  STORE="store sysup"; NET=net; PYS=python3; $PYS -c "import cryptography" 2>/dev/null || PYS=/usr/bin/python3       # it may be there but not in a virtual environment
  $PYS -c "import cryptography" 2>/dev/null || { NET=; echo "SKIP the network for apps: needs python3-cryptography"; }
  [ -x $B/pc/lx-store ] && [ -n "$NET" ] || { STORE=; echo "SKIP Store: needs libcurl and OpenSSL headers (libcurl4-openssl-dev) and python3-cryptography"; }
  # each part has a launcher of its own, so they can run side by side
  for t in apps screen sound input life $GPU ui setup setup2 setup3 nopad clock wifi bt espnow $NET $STORE picker covers others radio radio2 radio3 ${SD:+doom devlink} $EMU; do o=; A=apps; Y=python3; T=tests/launcher.py; X="--headless --only $t"; [ $t != devlink ] || { T=tests/devlink.py; X="--sd $PWD/$B/sd2"; }; case $t in ui) T=tests/ui.py; X=;; setup|setup2|setup3|nopad) T=tests/ui_setup.py; X="--part $t";; clock) T=tests/ui_clock.py; X=;; wifi) T=tests/ui_wifi.py; X=;; radio) T=tests/ui_radio.py; X="--part told";; radio2) T=tests/ui_radio.py; X="--part quiet";; radio3) T=tests/ui_radio.py; X="--part other";; bt) T=tests/ui_bt.py; X=;; espnow) T=tests/espnow.py; X=;; store) T=tests/ui_store.py; X=; Y=$PYS;; sysup) T=tests/ui_sysup.py; X=; Y=$PYS;; net) T=tests/net.py; X=; Y=$PYS;; picker|covers|others) T=tests/ui_ask.py; X="--part $t";; nes|gb|sms|test|testgl) T=tests/emulators.py; X="--part $t"; A=emu;; esac; [ $t != doom ] || o="--sd $SD"; ($Y $T $X $o --bin "$PWD/$B/pc" --apps "$PWD/$B/$A" > $B/$t.log 2>&1 || touch $B/$t.failed) & done; wait
  for t in apps screen sound input life $GPU ui setup setup2 setup3 nopad clock wifi bt espnow $NET $STORE picker covers others radio radio2 radio3 ${SD:+doom devlink} $EMU; do cat $B/$t.log; done
  if [ -n "$NET" ] && unshare -cn true 2>/dev/null; then unshare -cn $PYS tests/net.py --part none --bin "$PWD/$B/pc" --apps "$PWD/$B/apps" > $B/net-none.log 2>&1 || touch $B/net-none.failed; cat $B/net-none.log; fi
  # two consoles in one race, after the others: it needs the computer's time
  if [ -n "$GPU" ]; then
    for t in race menu gone junk; do (timeout 280 python3 tests/karts.py --part $t --bin "$PWD/$B/pc" --apps "$PWD/$B/apps" > $B/karts-$t.log 2>&1 || touch $B/karts-$t.failed) & done; wait
    for t in race menu gone junk; do cat $B/karts-$t.log; done
    timeout 200 python3 tests/bench.py --bin "$PWD/$B/pc" --apps "$PWD/$B/apps" > $B/bench.log 2>&1 || touch $B/bench.failed; cat $B/bench.log
  fi
  if ls $B/*.failed >/dev/null 2>&1; then echo "FAIL launcher"; exit 1; fi
  echo "PASS launcher and DevLink: P4 apps under lx-core, headless"
else echo "SKIP launcher: cmake or the P4 repository missing"; fi
