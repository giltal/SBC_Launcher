#!/bin/sh
# Starts the Raspberry Pi 4's card, or with BOARD=rpi5 the Pi 5's, in an emulator: its own kernel, command line and start-up scripts on QEMU's "virt" machine. pifw.py stands for the firmware.
# Needs a finished BOARD=... os/build.sh dev and the QEMU that os/test/run.sh builds (or QEMU=<its host folder>), and python3-cryptography. Not tested here: the Pi's
# firmware, device tree, display, GPU, sound, Wi-Fi, Bluetooth and status LCD.
set -eu
B=${BOARD:-rpi4}; T=$(cd "$(dirname "$0")" && pwd); O=$(dirname "$T")/output; Q=${QEMU:-$O/qemu/host}; I=$O/dev-$B/images; H=$O/dev-$B/host/bin
mkdir -p "$O/$B-test"; cd "$O/$B-test"
(/usr/bin/python3 "$T/slots-qemu.py" "$Q/bin/qemu-system-aarch64" - pifw "$I" "$H" $B > slots.log 2>&1 || echo "FAIL updates of the system" >> slots.log) & s=$!
r=0; python3 "$T/boot-qemu.py" "$Q/bin/qemu-system-aarch64" - "$I/sdcard.img" "$H" || r=1
wait $s; cat slots.log; ! grep -q ^FAIL slots.log || r=1; exit $r
