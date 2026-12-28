#!/bin/sh
# Runs before the root file system is packed. $1 = target directory.
set -eu
T=$1
sh "$(dirname "$0")/../common/post-build.sh" "$T"
# In the system too: lx-update gives it to a card that knows one system only.
# Here and not in Buildroot's uboot-tools, which would make it only once
"$HOST_DIR/bin/mkimage" -C none -A arm64 -T script -d "$(dirname "$0")/boot.cmd" "$T/usr/share/lx/boot.scr"
