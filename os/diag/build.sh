#!/bin/sh
# Makes output/diag/{diag.gz,boot.scr}: copy both to the card's boot partition. Needs a finished os/build.sh dev.
set -eu
H=$(cd "$(dirname "$0")" && pwd); D=$(dirname "$H")/output/dev; O=$(dirname "$H")/output/diag; T=$D/target
rm -rf "$O"; mkdir -p "$O/r/bin" "$O/r/lib" "$O/r/proc" "$O/r/sys" "$O/r/dev"
cp "$T/bin/busybox" "$O/r/bin/"; ln -s lib "$O/r/lib64"
need() { "$D"/host/bin/aarch64-*-linux-gnu-readelf -d "$1" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'; }
for l in ld-linux-aarch64.so.1 $(need "$T/bin/busybox"); do cp -L "$(find "$T/lib" "$T/usr/lib" -name "$l" | head -n 1)" "$O/r/lib/"; done
for a in sh mount umount cat echo ls sed sleep tr wc free dmesg sync reboot mkdir cp grep chroot switch_root; do
	[ -n "$(find "$T/bin" "$T/sbin" "$T/usr/bin" "$T/usr/sbin" -name $a)" ] || { echo "no $a"; exit 1; }
	ln -s busybox "$O/r/bin/$a"
done
cp "$H/init" "$H/sbc-record" "$O/r/"; chmod 755 "$O/r/init"
(cd "$O/r" && find . | cpio -o -H newc -R 0:0 --quiet | gzip -9) > "$O/diag.gz"
"$D/host/bin/mkimage" -C none -A arm64 -T script -d "$H/boot-diag.cmd" "$O/boot.scr" > /dev/null
ls -l "$O"/diag.gz "$O"/boot.scr
