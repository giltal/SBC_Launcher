#!/bin/sh
# Runs before the root file system is packed. $1 = target directory.
set -eu
T=$1; F=rogue_36.56.104.183_v1.fw; S=$BR2_DL_DIR/powervr
sh "$(dirname "$0")/../common/post-build.sh" "$T"
# The GPU's firmware, from Imagination, may be passed on (LICENSE.powervr)
[ -s "$S/$F" ] || { echo "no $S/$F: run os/board/a733/sources.sh" >&2; exit 1; }
install -D -m 644 "$S/$F" "$T/lib/firmware/powervr/$F"; install -D -m 644 "$S/LICENSE.powervr" "$T/lib/firmware/powervr/LICENSE.powervr"
# The Wi-Fi chip's comes with the card, from Orange Pi's image (card.sh)
rm -f "$T/lib/firmware/aic8800d80"; ln -sfn /boot/aic8800d80 "$T/lib/firmware/aic8800D80"        # a capital D: the driver's own spelling
