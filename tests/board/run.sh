#!/bin/sh
# tests/board/run.sh "<ssh command>" <folder with the arm64 lx-core, lx-scan, lx-run, lx-ctl, lx-devlink, vpad> <folder with the arm64 apps> [launches]
# Copies them into the board's memory, starts lx-core on the real display and runs tests/launcher.py against it,
# then tests/devlink.py over the network. HOST = the board's address, if it is not the end of the ssh command.
set -eu
# The image's own launcher and DevLink are held back meanwhile.
SSH=$1; BIN=$2; APPS=$3; N=${4:-200}; R=$(cd "$(dirname "$0")/../.." && pwd); PY=${PYTHON:-python3}
$SSH '[ ! -x /usr/bin/sbc-launch ] || { touch /run/sbc-launch.off; lx-ctl quit; kill $(pidof lx-devlink); sleep 1.5; }' > /dev/null 2>&1 || true
trap "$SSH 'rm -f /run/sbc-launch.off /tmp/lx-shot.png /tmp/doom.wav /tmp/frozen.wav /tmp/mix.wav /tmp/quiet.wav /tmp/thawed.wav'" EXIT      # /tmp is the board's memory: nothing large stays
$SSH 'mkdir -p /tmp/lx/bin /tmp/lx/apps; /tmp/lx/bin/lx-ctl quit 2>/dev/null; [ ! -f /tmp/lx/devlink.pid ] || kill $(cat /tmp/lx/devlink.pid) 2>/dev/null; sleep 0.5; dmesg -c > /dev/null' || true
tar -C "$BIN" -cf - lx-core lx-scan lx-run lx-ctl lx-devlink vpad $([ ! -f "$BIN/lx-store" ] || echo lx-store) $([ ! -f "$BIN/lx-espnow" ] || echo lx-espnow) | $SSH 'tar -C /tmp/lx/bin -xf -'
tar -C "$APPS" -cf - . | $SSH 'tar -C /tmp/lx/apps -xf -'
$SSH 'for r in /sys/class/drm/renderD*; do [ "$(basename "$(readlink "$r/device/driver")")" != lima ] || chmod 666 "/dev/dri/${r##*/}"; done'      # an image from before Phase 2 does not do this itself
$SSH 'cat > /tmp/lx/with-sd.sh' < "$R/tests/with-sd.sh"
$SSH 'cd /tmp/lx; mkdir -p sd/roms/doom sd/saves/doom sd/config sd/apps; [ ! -f apps/doom.wad ] || mv apps/doom.wad sd/roms/doom/; chmod -R a+rwX sd'
$SSH 'cat > /tmp/lx/board.toml' < "$R/boards/rock2f.toml"
$SSH 'cat > /tmp/lx/gamepads.txt' < "$R/core/gamepads.txt"
$SSH 'cd /tmp/lx; chmod 755 . bin apps bin/* apps/*; setsid sh with-sd.sh /tmp/lx/sd /tmp/lx/bin/lx-core --profile /tmp/lx/board.toml --maps /tmp/lx --run /tmp/lx/bin/lx-run --scan /tmp/lx/bin/lx-scan --espnow /tmp/lx/bin/lx-espnow --data /tmp/lx > core.log 2>&1 < /dev/null & sleep 1.5; cat /tmp/lx/core.log'
export MSYS_NO_PATHCONV=1                      # Git Bash on Windows would rewrite the board's paths
cd "$R"; r=0; [ "${ONLY:-}" = devlink ] || "$PY" tests/launcher.py --remote "$SSH" --bin /tmp/lx/bin --apps /tmp/lx/apps --launches "$N" ${ONLY:+--only "$ONLY"} ${SHOTS:+--keep "$SHOTS"} || r=1
if [ "${ONLY:-devlink}" = devlink ]; then
  $SSH 'cd /tmp/lx; setsid sh with-sd.sh /tmp/lx/sd /tmp/lx/bin/lx-devlink --pin-file /tmp/lx/pin > devlink.log 2>&1 < /dev/null & echo $! > /tmp/lx/devlink.pid; sleep 1; cat /tmp/lx/devlink.log'
  "$PY" tests/devlink.py --host "${HOST:-${SSH##*@}}" --pin "$($SSH 'cat /tmp/lx/pin')" --apps "$APPS" || r=1
  $SSH 'kill $(cat /tmp/lx/devlink.pid); rm /tmp/lx/devlink.pid'
fi
$SSH '/tmp/lx/bin/lx-ctl quit; sleep 0.5; echo "== launcher log"; tail -15 /tmp/lx/core.log; echo "== kernel log"; dmesg | grep -v dclk | tail -15; ls -d /sys/fs/cgroup/sbc-apps/app* 2>/dev/null; pidof lx-run lx-core' || true
exit $r
