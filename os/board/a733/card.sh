#!/bin/bash
# Makes the finished card for the Orange Pi Zero 3W: puts the firmware in front of the first partition of sdcard-zero3w.img.
#   os/board/a733/card.sh <Orange Pi's Zero 3W 1.0.2 image, .img> [<file with SSH public keys>]      -> images/card-zero3w.img
# The first loader and the Wi-Fi and Bluetooth chip's files are Orange Pi's own. Nobody may pass them on, so this card is for the
# owner of the board only: never publish it. The UEFI is edk2-a733 v1.2.0. Its tool a733-make-card does the work and checks every part.
set -euo pipefail
[ $# -ge 1 ] || { sed -n '2,6p' "$0"; exit 2; }
OS=$(cd "$(dirname "$0")/../.." && pwd); O=$OS/output/dev-a733; I=$O/images; DL=${BR2_DL_DIR:-$OS/dl}/a733
U=https://github.com/by-ai-for-ai/edk2-a733/releases/download/v1.2.0 KIT=a733-card-maker-v1.2.0.tar.gz FD=edk2-a733-orangepi-zero3w-v1.2.0.fd
fetch() { [ -s "$DL/$1" ] || { curl -fsSL --retry 3 -o "$DL/$1.tmp" "$U/$1" && mv "$DL/$1.tmp" "$DL/$1"; }; echo "$2  $DL/$1" | sha256sum -c --quiet -; }
fetch $KIT aa697b5c34bc29e41527e0357bfb8866153f35b6ed909c5fd243ab3115fe17bb
fetch $FD 8219f958d8dbd17d06014c783e731ace2f310fa73f678e3b4530da08e2ad074c
T=$(mktemp -d "$O/card.XXXXXX"); trap 'rm -rf "$T"' EXIT
mkdir "$T/tool"; tar -C "$T/tool" --strip-components=1 -xzf "$DL/$KIT"
export PATH="$O/host/bin:$PATH:/usr/sbin:/sbin" MTOOLS_SKIP_CHECK=1
/usr/bin/python3 "$T/tool/a733-make-card" --board orangepi-zero3w --vendor-image "$1" --firmware "$DL/$FD" --os-image "$I/sdcard-zero3w.img" --out "$T/card.img" | tee "$T/log"
grep -q 'files from the vendor image' "$T/log" || { echo "the Wi-Fi chip's files are missing: no Wi-Fi and no Bluetooth" >&2; exit 1; }
[ $# -lt 2 ] || mcopy -o -i "$T/card.img@@32M" "$2" ::authorized_keys
mv "$T/card.img" "$I/card-zero3w.img"; ls -l "$I/card-zero3w.img"
