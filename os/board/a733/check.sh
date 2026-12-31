#!/bin/sh
# Checks the finished A733 images without a board: os/board/a733/check.sh. What it finds: a wrong layout, missing files or options.
set -eu
OS=$(cd "$(dirname "$0")/../.." && pwd); O=$OS/output/dev-a733; I=$O/images
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export PATH="$O/host/bin:$O/host/sbin:$PATH:/sbin:/usr/sbin" MTOOLS_SKIP_CHECK=1
bad=0
t() { n=$1; shift; if "$@" > /dev/null 2>&1; then echo "PASS $n"; else echo "FAIL $n"; bad=1; fi; }
sec() { sfdisk -d "$1" | sed -n "s/.*$2 : start= *\([0-9]*\).*/\1/p"; }

for c in zero3w 4pro; do
	S=$I/sdcard-$c.img; sfdisk -d "$S" > "$W/$c"
	t "$c: MBR with the disk's signature that GRUB names" sh -c "grep -q '^label: dos' '$W/$c' && grep -qi '^label-id: 0x5bc1a733' '$W/$c' && grep -q 'PARTUUID=5bc1a733-02' '$OS/board/a733/grub.cfg'"
	t "$c: the first partition is behind the firmware" test "$(sec "$S" img1)" = 65536
	t "$c: the card's fourth partition has its place" test "$(($(stat -c %s "$S") / 512))" -lt 4194304
	for f in board.cfg grub.cfg lxcount.efi sbc.env README.txt EFI/BOOT/bootaa64.efi; do t "$c: boot partition has $f" mcopy -n -i "$S@@32M" "::$f" "$W/$c-${f##*/}"; done
	A=$(($(sec "$S" img2) * 512)); K=$(stat -c %s "$I/kernel.vfat")
	t "$c: partition 2 is as large as lx-update expects" grep -q "img2 : start= *262144, size= *2361344," "$W/$c"
	t "$c: its kernel and device tree" sh -c "cmp -n $K -i 0:$((A + 1048576 * 512)) '$I/kernel.vfat' '$S' && grep -qx 'set dtb=$c.dtb' '$W/$c-board.cfg' && mcopy -n -i '$I/kernel.vfat' ::Image '$W/$c-Image' && mcopy -n -i '$I/kernel.vfat' ::$c.dtb '$W/$c-board.dtb'"
	for r in 2359296 2359304; do t "$c: slot record at $r" sh -c "dd if='$S' bs=512 skip=\$((262144 + $r)) count=1 2>/dev/null | tr -d '#' | tr '\\n' ' ' | grep -qx ' GRUB Environment Block lx_slot=a lx_try=none lx_left=0 lx_id=0 '"; done
	t "$c: the system is on partition 2" cmp -n "$(stat -c %s "$I/rootfs.squashfs")" -i "0:$(($(sec "$S" img2) * 512))" "$I/rootfs.squashfs" "$S"
done
for c in zero3w 4pro; do t "$c: Bluetooth's port has hardware flow control" sh -c "grep -aq auto-flow-control '$W/$c-board.dtb' && { grep -aq auto-flow-control '$W/$c-Image' || gzip -dc '$W/$c-Image' | grep -aq auto-flow-control; }"; done
t "zero3w: device tree" grep -aqi 'zero *3w' "$W/zero3w-board.dtb"
t "4pro: device tree" grep -aqi 'orange *pi *4 *pro\|orangepi-4-pro' "$W/4pro-board.dtb"
t "zero4: device tree is there too" mcopy -n -i "$I/kernel.vfat" ::zero4.dtb "$W/z4"
if [ -f "$I/card-zero3w.img" ]; then
	C=$I/card-zero3w.img
	t "card: first loader at sector 16" sh -c "dd if='$C' bs=512 skip=16 count=1 2>/dev/null | grep -aq eGON.BT0"
	t "card: boot package at sector 32800" sh -c "dd if='$C' bs=512 skip=32800 count=1 2>/dev/null | grep -aq sunxi-package"
	t "card: the partition table is unchanged" sh -c "sfdisk -d '$C' | sed 's/card-zero3w/sdcard-zero3w/' | cmp - '$W/zero3w'"
	t "card: Wi-Fi and Bluetooth files of the chip" sh -c "[ \$(mdir -b -i '$C@@32M' ::aic8800d80 | grep -c .) -ge 9 ]"
fi

R=$W/root; unsquashfs -n -d "$R" "$I/rootfs.squashfs" > /dev/null 2>&1 || true
KV=$(ls "$R/lib/modules" | head -n 1); K=$(ls -d "$O"/build/linux-custom)
for m in powervr aic8800_bsp aic8800_fdrv cfg80211 r8152 ax88179_178a cdc_ether snd_soc_sunxi_machine; do t "module $m" sh -c "find '$R/lib/modules/$KV' -name '$m.ko*' | grep -q . || grep -q '/$m.ko' '$R/lib/modules/$KV/modules.builtin'"; done
for c in BLK_DEV_DM DM_INIT SQUASHFS SQUASHFS_LZ4 EXFAT_FS VFAT_FS EXT4_FS MMC_SUNXI UHID BT_HIDP BT_HCIUART HID_LOGITECH LOGIWHEELS_FF HID_PLAYSTATION HID_NINTENDO HID_MICROSOFT JOYSTICK_XPAD INPUT_UINPUT MEMCG USER_NS SECCOMP_FILTER; do t "kernel has $c" grep -q "^CONFIG_$c=y" "$K/.config"; done
t "GPU firmware" test -s "$R/lib/firmware/powervr/rogue_36.56.104.183_v1.fw"
t "Wi-Fi firmware comes from the boot partition" test "$(readlink "$R/lib/firmware/aic8800D80")" = /boot/aic8800d80
t "ESP-NOW: the kernel lets a Wi-Fi Direct device send it" sh -c "grep -q 'x18.xfe.x34' '$K/net/wireless/mlme.c' && [ '$K/net/wireless/mlme.o' -nt '$K/net/wireless/mlme.c' ]"
t "ESP-NOW: no waiting in the driver's timer (the board restarted 200 seconds after the first use)" sh -c "find '$R/lib/modules/$KV' -name aic8800_fdrv.ko -exec grep -aq aicwf_p2p_alive_work {} \; -print | grep -q ."
t "ESP-NOW: the driver has the setting that the profile names" sh -c "grep -q '^espnow = \"/sys/module/aic8800_fdrv/parameters/espnow\"' '$R/usr/share/lx/board.toml' && find '$R/lib/modules/$KV' -name aic8800_fdrv.ko -exec grep -aq parmtype=espnow:bool {} \; -print | grep -q ."
t "and the driver looks there" sh -c "find '$R/lib/modules/$KV' -name aic8800_bsp.ko -exec grep -aPq '/lib/firmware\\x00' {} \; -print | grep -q ."
t "the GPU is opened to apps" sh -c "grep -q '^GPU=powervr ' '$R/etc/sbc-board.conf' && grep -q '|| chmod 666' '$R/etc/init.d/S45drivers'"
t "Vulkan driver of the GPU" sh -c "ls '$R'/usr/lib/libvulkan_powervr_mesa.so '$R'/usr/share/vulkan/icd.d/powervr*.json"
for d in zink kmsro; do t "Mesa driver $d" sh -c "strings -a '$R'/usr/lib/libgallium*.so | grep -qx $d"; done
for f in usr/sbin/lx-core usr/sbin/lx-ctl usr/sbin/lx-devlink usr/sbin/lx-update usr/libexec/lx-run usr/libexec/lx-scan usr/libexec/lx-bt usr/libexec/lx-store usr/share/lx/board.toml \
	usr/share/lx/gamepads.txt usr/share/lx/store.conf usr/share/lx/system.txt usr/bin/sbc-bt-uart usr/bin/sbc-wifi-band usr/sbin/mkfs.exfat usr/sbin/fsck.exfat usr/sbin/dropbear usr/sbin/wpa_supplicant \
	usr/libexec/bluetooth/bluetoothd etc/ssl/certs/ca-certificates.crt usr/bin/glmark2-es2-drm usr/bin/modetest; do t "program $f" test -e "$R/$f" -o -L "$R/$f"; done
t "the profile is this chip's" grep -q 'id = "a733"' "$R/usr/share/lx/board.toml"
for f in "$R"/etc/init.d/S* "$R"/usr/bin/sbc-*; do t "script ${f##*/}" sh -n "$f"; done
t "no old copies of a package that was built again" python3 "$OS/fresh.py" "$O"
t "no names of the PC it was built on" sh -c "! grep -rlaE '/home/[a-z]|/mnt/c/|$(id -un)@' '$R/usr/bin' '$R/usr/sbin' '$R/usr/lib' '$R/usr/libexec' '$R/lib' '$R/etc' '$R/usr/share/lx' && ! strings -a '$W/zero3w-Image' | grep -qE '/home/[a-z]|$(id -un)@'"
t "no SSH keys and no Wi-Fi password in the system" sh -c "[ -z \"\$(find '$R' -name 'authorized_keys*' -o -name '*host_key*' -o -name wifi.txt)\" ]"
echo "kernel $KV, $(($(stat -c %s "$W/zero3w-Image") / 1048576)) MB; system $(($(stat -c %s "$I/rootfs.squashfs") / 1048576)) MB; card $(($(stat -c %s "$I/sdcard-zero3w.img") / 1048576)) MB"
exit $bad
