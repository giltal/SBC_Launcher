#!/bin/sh
# tests/board/run.sh "<ssh command>" <folder with the arm64 lx-core, lx-run, lx-ctl, vpad> <folder with the arm64 apps> [launches]
# Copies them into the board's memory, starts lx-core on the real display and runs tests/launcher.py against it.
set -eu
SSH=$1; BIN=$2; APPS=$3; N=${4:-200}; R=$(cd "$(dirname "$0")/../.." && pwd); PY=${PYTHON:-python3}
$SSH 'mkdir -p /tmp/lx/bin /tmp/lx/apps; /tmp/lx/bin/lx-ctl quit 2>/dev/null; sleep 0.5; dmesg -c > /dev/null' || true
tar -C "$BIN" -cf - lx-core lx-run lx-ctl vpad | $SSH 'tar -C /tmp/lx/bin -xf -'
tar -C "$APPS" -cf - . | $SSH 'tar -C /tmp/lx/apps -xf -'
$SSH 'cat > /tmp/lx/with-sd.sh' < "$R/tests/with-sd.sh"
$SSH 'cd /tmp/lx; mkdir -p sd/roms/doom sd/saves/doom sd/config; [ ! -f apps/doom.wad ] || mv apps/doom.wad sd/roms/doom/; chmod -R a+rwX sd'
$SSH 'cat > /tmp/lx/board.toml' < "$R/boards/rock2f.toml"
$SSH 'cat > /tmp/lx/gamepads.txt' < "$R/core/gamepads.txt"
$SSH 'cd /tmp/lx; chmod 755 . bin apps bin/* apps/*; setsid sh with-sd.sh /tmp/lx/sd /tmp/lx/bin/lx-core --profile /tmp/lx/board.toml --maps /tmp/lx --run /tmp/lx/bin/lx-run > core.log 2>&1 < /dev/null & sleep 1.5; cat /tmp/lx/core.log'
export MSYS_NO_PATHCONV=1                      # Git Bash on Windows would rewrite the board's paths
cd "$R"; r=0; "$PY" tests/launcher.py --remote "$SSH" --bin /tmp/lx/bin --apps /tmp/lx/apps --launches "$N" ${ONLY:+--only "$ONLY"} ${SHOTS:+--keep "$SHOTS"} || r=1
$SSH '/tmp/lx/bin/lx-ctl quit; sleep 0.5; echo "== launcher log"; tail -15 /tmp/lx/core.log; echo "== kernel log"; dmesg | grep -v dclk | tail -15; ls -d /sys/fs/cgroup/sbc-apps/app* 2>/dev/null; pidof lx-run lx-core' || true
exit $r
