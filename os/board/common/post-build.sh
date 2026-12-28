#!/bin/sh
# Runs before the root file system is packed, for every board: called by board/<board>/post-build.sh. $1 = target directory.
set -eu
T=$1
mkdir -p "$T/boot" "$T/data" "$T/sd" "$T/usb"
[ -d "$T/etc/dropbear" ] && [ ! -L "$T/etc/dropbear" ] && rmdir "$T/etc/dropbear"
ln -sfn /data/dropbear "$T/etc/dropbear"
ln -sfn /data/ssh "$T/root/.ssh"
if [ -f "$T/etc/securetty" ]; then
	for t in console tty1 ttyFIQ0 ttyS0 ttyGS0; do grep -qx $t "$T/etc/securetty" || echo $t >> "$T/etc/securetty"; done
fi
# Folder names of the PC it was built on (in messages of the compiler's libraries and of drivers): same length, so nothing moves in a file
here=$(cd "$(dirname "$0")/../../.." && pwd); new=$(printf '/launcher%200s' '' | tr ' ' _ | cut -c1-${#here})
grep -rlaF "$here/" "$T" 2>/dev/null | while read -r f; do [ -L "$f" ] || LC_ALL=C sed -i "s|$here/|$new/|g" "$f"; done
chmod 755 "$T"/etc/init.d/S*
chmod 755 "$T"/usr/bin/sbc-* "$T"/usr/share/udhcpc/default.script.d/*
# Which system this is: lx-update compares the number. sdk/tools/firmware.py takes both from here.
mkdir -p "$T/usr/share/lx"
printf 'serial %s\nversion %s\n' "$(date +%s)" "$(date +%Y.%m.%d-%H%M)" > "$T/usr/share/lx/system.txt"
# These are started by our own scripts or not at all
rm -f "$T/etc/init.d/S40network" "$T"/etc/init.d/S*udev*
