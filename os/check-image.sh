#!/bin/sh
# Checks a finished image without a board: os/check-image.sh [images directory]
# It cannot tell whether the board boots. It finds a wrong layout, missing files and an empty device tree.
set -eu
OS=$(cd "$(dirname "$0")" && pwd)
I=${1:-$OS/output/dev/images}
H=$I/../host
IMG=$I/sdcard.img
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export PATH="$H/bin:$H/sbin:$PATH" MTOOLS_SKIP_CHECK=1
bad=0
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; bad=1; }
t() { n=$1; shift; if "$@" > /dev/null 2>&1; then ok "$n"; else no "$n"; fi; }
same() { cmp -n "$(stat -c %s "$1")" -i "0:$2" "$1" "$IMG"; }

# Loader
t "first loader at sector 64" same "$I/idbloader.img" 32768
t "first loader has Rockchip's RKNS header" sh -c "head -c 4 '$I/idbloader.img' | grep -q RKNS"
t "U-Boot at sector 16384" same "$I/u-boot.itb" 8388608
t "first loader ends before U-Boot" test "$(stat -c %s "$I/idbloader.img")" -lt 8355840
t "U-Boot ends before the boot partition" test "$(stat -c %s "$I/u-boot.itb")" -lt 8388608
"$(ls "$I"/../build/uboot-rock2f-*/tools/mkimage)" -l "$I/u-boot.itb" > "$W/itb" 2>&1 || true
if grep -q 'Data Size: *[1-9]' "$W/itb" && ! grep -q 'Data Size: *0 Bytes' "$W/itb"; then ok "U-Boot parts are not empty"; else no "U-Boot parts are not empty"; fi
t "U-Boot holds the secure firmware" grep -qi 'atf\|trusted' "$W/itb"

# Partitions
sgdisk -p "$IMG" > "$W/gpt"; sgdisk -v "$IMG" > "$W/verify" 2>&1 || true
t "partition table is sound" grep -q 'No problems found' "$W/verify"
for p in "1 boot" "2 system_a" "3 data"; do t "partition $p" grep -Eq "^ +${p% *} .* ${p#* }\$" "$W/gpt"; done
t "partition 1 is marked bootable" sh -c "sgdisk -A 1:show '$IMG' | grep -q ':2:1\|legacy BIOS bootable\|0000000000000004'"

# Boot partition
V=$I/boot.vfat
for f in Image rk3528-rock-2f.dtb boot.scr sbc.env README.txt; do
	t "boot partition has $f" mcopy -n -i "$V" "::$f" "$W/$f"
done
t "kernel is an arm64 Image" sh -c "dd if='$W/Image' bs=1 skip=56 count=4 2>/dev/null | grep -q 'ARMd'"
t "kernel fits below the device tree in memory" test "$(stat -c %s "$W/Image")" -lt $((0x08300000 - 0x00280000))
t "device tree is for the ROCK 2F" grep -q 'radxa,rock-2f' "$W/rk3528-rock-2f.dtb"
# A script image is a 64-byte header, two 32-bit sizes, then the text
tail -c +73 "$W/boot.scr" > "$W/boot.txt"
t "boot script is the current boot.cmd" cmp "$W/boot.txt" "$OS/board/rock2f/boot.cmd"

# System partition
R=$W/root; unsquashfs -n -d "$R" "$I/rootfs.squashfs" > /dev/null 2>&1 || true     # device nodes need root
KV=$(ls "$R/lib/modules" | head -n 1)
for m in r8152 ax88179_178a asix cdc_ether lima aic_load_fw aic8800_fdrv aic_btusb cfg80211; do
	t "module $m" sh -c "find '$R/lib/modules/$KV' -name '$m.ko*' | grep -q ."
done
t "module index" test -s "$R/lib/modules/$KV/modules.dep"
t "Wi-Fi firmware" test -d "$R/lib/firmware/aic8800_fw/USB/aic8800D80"
for f in usr/bin/modetest usr/bin/glmark2-es2-drm usr/bin/gdbserver usr/bin/strace usr/bin/evtest \
	usr/sbin/lx-core usr/sbin/lx-ctl usr/sbin/lx-devlink usr/libexec/lx-run usr/libexec/lx-scan usr/share/lx/board.toml usr/share/lx/gamepads.txt \
	usr/sbin/mkfs.exfat usr/sbin/fsck.exfat usr/sbin/dropbear usr/sbin/wpa_supplicant usr/sbin/udhcpd usr/libexec/lx-bt usr/libexec/lx-store usr/share/lx/store.conf etc/ssl/certs/ca-certificates.crt usr/libexec/bluetooth/bluetoothd usr/sbin/wpa_cli usr/bin/sbc-wifi usr/bin/sbc-wifi-event; do
	t "program $f" test -e "$R/$f" -o -L "$R/$f"
done
# kmsro joins a GPU without a display (lima) to a display without a GPU (rockchip-drm)
for d in lima kmsro; do t "Mesa driver $d" sh -c "strings -a '$R'/usr/lib/libgallium*.so | grep -qx $d"; done
t "Mesa has our patches" sh -c "[ \$(grep -c '^$OS/patches/mesa3d/.*patch\$' '$I'/../build/mesa3d-*/.applied_patches_list) = \$(ls '$OS'/patches/mesa3d/*.patch | wc -l) ]"
for n in store emu.dc emu.fba; do t "icon $n" test -s "$R/usr/share/lx/icons/$n.png"; done
t "the Store trusts certificates, and asks over TLS" sh -c "[ \$(grep -c BEGIN '$R/etc/ssl/certs/ca-certificates.crt') -gt 50 ] && grep -q '^url https://' '$R/usr/share/lx/store.conf' && strings -a '$R'/usr/lib/libcurl.so.4 | grep -q /etc/ssl/certs"
t "Bluetooth connects controllers and keyboards, old kind and new" sh -c "strings -a '$R/usr/libexec/bluetooth/bluetoothd' > '$W/bz' && grep -q input-hid '$W/bz' && grep -q input-hog '$W/bz' && grep -q '^CONFIG_HID_MICROSOFT=y' '$I'/../build/linux-[!h]*/.config"
for f in usr/sbin/lx-update usr/bin/sbc-healthy usr/bin/sbc-wifi-band usr/share/lx/system.txt; do t "system has $f" test -s "$R/$f"; done
t "the update looks for this board, over TLS" sh -c "grep -q '^board rock2f\$' '$R/usr/share/lx/update.conf' && grep -q '^url https://' '$R/usr/share/lx/update.conf'"
t "the boot script knows two systems, and is the same on both partitions" sh -c "grep -aq lx-slots-1 '$W/boot.scr' && cmp '$W/boot.scr' '$R/usr/share/lx/boot.scr'"
t "the kernel for an update is the one of the card" sh -c "mcopy -n -i '$I/kernel.vfat' ::Image '$W/k2' && cmp '$W/k2' '$W/Image'"
t "no names of the PC it was built on" sh -c "! grep -rlaE '/home/[a-z]|/mnt/c/|$(id -un)@' '$R/usr/bin' '$R/usr/sbin' '$R/usr/lib' '$R/usr/libexec' '$R/lib' '$R/etc' '$R/usr/share/lx' && ! strings -a '$W/Image' | grep -qE '/home/[a-z]|$(id -un)@'"
t "no SSH keys and no Wi-Fi password" sh -c "[ -z \"\$(find '$R' -name 'authorized_keys*' -o -name '*host_key*' -o -name wifi.txt)\" ]"
t "the Store knows two keys" sh -c "[ \$(grep -cE '^key [A-Za-z0-9+/]{43}=\$' '$R/usr/share/lx/store.conf') = 2 ]"
t "Logitech wheels: their driver, with force" sh -c "for c in HID_LOGITECH LOGIWHEELS_FF INPUT_FF_MEMLESS; do grep -q ^CONFIG_\$c=y '$I'/../build/linux-[!h]*/.config || exit 1; done"
t "Bluetooth says once that a device connected" grep -q 'test_and_set_bit(HCI_CONN_MGMT_CONNECTED, &conn->flags))' "$I"/../build/linux-[!h]*/net/bluetooth/hci_core.c
t "the GPU is opened to apps" sh -c "grep -q '^GPU=lima ' '$R/etc/sbc-board.conf' && grep -q '|| chmod 666' '$R/etc/init.d/S45drivers'"
for f in "$R"/etc/init.d/S* "$R"/usr/bin/sbc-* "$R"/usr/share/udhcpc/default.script.d/*; do t "script ${f##*/}" sh -n "$f"; done
for f in partx sfdisk blkid; do t "program $f of util-linux" sh -c "ls '$R'/sbin/$f '$R'/usr/sbin/$f '$R'/bin/$f '$R'/usr/bin/$f 2>/dev/null | while read -r p; do [ -L \$p ] || echo \$p; done | grep -q ."; done
t "lx-core can use a real display and sound" sh -c "strings -a '$R/usr/sbin/lx-core' | grep -q libdrm.so && strings -a '$R/usr/sbin/lx-core' | grep -q libasound.so"
t "kernel does not wait for the TV after switching it on" sh -c "! sed -n '/^static void handle_plugged_change/,/^}/p' '$I'/../build/linux-[!h]*/drivers/gpu/drm/bridge/synopsys/dw-hdmi.c | grep -q drm_get_edid"
t "no old copies of a package that was built again" python3 "$OS/fresh.py" "$I/.."
t "SSH refuses empty passwords" sh -c "! grep -rq -- '-B' '$R/etc/default/dropbear' '$R/etc/init.d/S50dropbear'"
echo "image: $(($(stat -c %s "$IMG") / 1048576)) MB, kernel $KV, system $(($(stat -c %s "$I/rootfs.squashfs") / 1048576)) MB"
exit $bad
