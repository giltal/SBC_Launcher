#!/bin/sh
# Runs before the root file system is packed. $1 = target directory.
set -eu
T=$1
mkdir -p "$T/boot" "$T/data" "$T/sd" "$T/usb"
[ -d "$T/etc/dropbear" ] && [ ! -L "$T/etc/dropbear" ] && rmdir "$T/etc/dropbear"
ln -sfn /data/dropbear "$T/etc/dropbear"
ln -sfn /data/ssh "$T/root/.ssh"
if [ -f "$T/etc/securetty" ]; then
	for t in console tty1 ttyFIQ0 ttyGS0; do grep -qx $t "$T/etc/securetty" || echo $t >> "$T/etc/securetty"; done
fi
chmod 755 "$T"/etc/init.d/S*
chmod 755 "$T"/usr/bin/sbc-* "$T"/usr/share/udhcpc/default.script.d/*
# These are started by our own scripts or not at all
rm -f "$T/etc/init.d/S40network" "$T"/etc/init.d/S*udev*
