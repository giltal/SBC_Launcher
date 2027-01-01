#!/bin/sh
# Runs before the root file system is packed, for the Raspberry Pi 4 and (MODEL=5) 5. $1 = target directory.
set -eu
T=$1; M=${MODEL:-4}
sh "$(dirname "$0")/../common/post-build.sh" "$T"
# The status LCD's start-up commands, for the kernel's panel-mipi-dbi: a head, then "command, number of values, values"; command 0 is a wait in ms.
# Out of sleep, 120 ms; 16 bits a point; landscape (0xA0 instead of 0x60: upside down); inverted, as IPS panels need it; on, 20 ms
mkdir -p "$T/lib/firmware"
printf 'MIPI DBI\0\0\0\0\0\0\0\001\021\000\000\001\170\072\001\125\066\001\140\041\000\023\000\051\000\000\001\024' > "$T/lib/firmware/sbc-st7789v.bin"
# Files for other Raspberry Pis
find "$T/lib/firmware/brcm" "$T/lib/firmware/cypress" "$T/lib/firmware/synaptics" \( -type f -o -type l \) ! -name '*4345*' ! -name '*43455*' -delete 2>/dev/null || true
find "$T/lib/firmware/brcm" -name '*raspberrypi,*' ! -name "*raspberrypi,$M-model-b*" -delete
rmdir "$T/lib/firmware/synaptics" 2>/dev/null || true
# The Wi-Fi chip's firmware may be passed on only with its licence beside it
cp "$BUILD_DIR"/brcmfmac_sdio-firmware-rpi-*/LICENSE "$T/lib/firmware/brcm/LICENSE"
for l in $(find "$T/lib/firmware/brcm" -type l); do [ -e "$l" ] || { echo "a firmware link leads nowhere: $l" >&2; exit 1; }; done
