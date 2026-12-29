#!/bin/sh
# Starts the A733 card in an emulator as the board does it, from UEFI on: GRUB, its grub.cfg, the board's own kernel, the start-up scripts.
# Needs a finished BOARD=a733 os/build.sh dev and the QEMU that os/test/run.sh builds, and python3-cryptography. Not tested here: the board's firmware, device tree,
# display, GPU, sound, Wi-Fi and Bluetooth.
set -eu
T=$(cd "$(dirname "$0")" && pwd); O=$(dirname "$T")/output; Q=$O/qemu/host
mkdir -p "$O/a733-test"; cd "$O/a733-test"
(/usr/bin/python3 "$T/slots-qemu.py" "$Q/bin/qemu-system-aarch64" - "$Q/share/qemu/edk2-aarch64-code.fd" "$O/dev-a733/images" "$O/dev-a733/host/bin" > slots.log 2>&1 || echo "FAIL updates of the system" >> slots.log) & s=$!
r=0; python3 "$T/boot-qemu.py" "$Q/bin/qemu-system-aarch64" "$Q/share/qemu/edk2-aarch64-code.fd" "${1:-$O/dev-a733/images/sdcard-zero3w.img}" "$O/dev-a733/host/bin" || r=1
wait $s; cat slots.log; ! grep -q ^FAIL slots.log || r=1; exit $r
