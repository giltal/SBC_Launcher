#!/bin/sh
# Checks the finished Raspberry Pi 4 image without a board: os/board/rpi4/check.sh [<card image>]. What it finds: a wrong layout, missing files or options.
set -eu
OS=$(cd "$(dirname "$0")/../.." && pwd); D=$OS/board/rpi4; O=$OS/output/dev-rpi4; I=$O/images; S=${1:-$I/sdcard.img}
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export PATH="$O/host/bin:$O/host/sbin:$PATH:/sbin:/usr/sbin" MTOOLS_SKIP_CHECK=1
bad=0
t() { n=$1; shift; if "$@" > /dev/null 2>&1; then echo "PASS $n"; else echo "FAIL $n"; bad=1; fi; }

sfdisk -d "$S" > "$W/table"; sfdisk -V "$S" > "$W/verify" 2>&1 || true
t "the partition table is a GPT and sound" sh -c "grep -q '^label: gpt' '$W/table' && grep -q 'No errors' '$W/verify'"
t "1 boot: the kind of partition a firmware looks for FAT in" grep -q 'img1 : start= *32768, size= *196608, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7.*name="boot"' "$W/table"
t "2 system_a, where lx-update expects it" grep -q 'img2 : .*size= *1048576, .*name="system_a"' "$W/table"
t "3 data ends where lx-update puts more" sh -c "sed -n 's/.*img3 : start= *\([0-9]*\), size= *\([0-9]*\),.*/\1 \2/p' '$W/table' | { read -r a b; [ \$((a + b)) = 1802240 ]; }"
t "the card's fourth partition has its place" test "$(($(stat -c %s "$S") / 512))" -le 4194304
t "the system is on partition 2" cmp -n "$(stat -c %s "$I/rootfs.squashfs")" -i "0:$(($(sed -n 's/.*img2 : start= *\([0-9]*\).*/\1/p' "$W/table") * 512))" "$I/rootfs.squashfs" "$S"

for v in boot kernel; do
	if [ $v = boot ]; then V=$S@@16M; else V=$I/kernel.vfat; fi
	for f in start4.elf fixup4.dat config.txt tryboot.txt cmdline.txt shell.txt user.txt LICENCE.broadcom bcm2711-rpi-4-b.dtb Image.gz; do t "$v: has $f" mcopy -n -i "$V" "::$f" "$W/$v-$f"; done
	mkdir "$W/$v-ov"; for f in vc4-kms-v3d-pi4 gpio-shutdown mipi-dbi-spi disable-wifi disable-bt dwc2; do t "$v: overlay $f" mcopy -n -i "$V" "::overlays/$f.dtbo" "$W/$v-ov/"; done
	t "$v: every overlay that config.txt names is there" sh -c "sed -n 's/^dtoverlay=\([^,]\{1,\}\).*/\1/p' '$W/$v-config.txt' | while read -r o; do [ -s '$W/$v-ov/'\$o.dtbo ] || exit 1; done"
	t "$v: config.txt and cmdline.txt are the current ones" sh -c "cmp '$W/$v-config.txt' '$D/config.txt' && cmp '$W/$v-tryboot.txt' '$D/config.txt' && cmp '$W/$v-cmdline.txt' '$D/cmdline.txt' && cmp '$W/$v-shell.txt' '$D/shell.txt'"
	t "$v: user.txt can be rewritten in place" test "$(stat -c %s "$W/$v-user.txt")" = 480
done
t "autoboot.txt: at most 512 bytes, partition 1, one system to try" sh -c "mcopy -n -i '$S@@16M' ::autoboot.txt '$W/auto' && [ \$(stat -c %s '$W/auto') = 480 ] && head -n 5 '$W/auto' | tr '\n' ' ' | grep -qxF '# lx-slots-1 a=1 [all] tryboot_a_b=1 [tryboot] boot_partition=1 '"
t "the kernel for an update is the one of the card" cmp "$W/boot-Image.gz" "$W/kernel-Image.gz"
gzip -dc "$W/boot-Image.gz" > "$W/Image"
t "kernel is an arm64 Image" sh -c "dd if='$W/Image' bs=1 skip=56 count=4 2>/dev/null | grep -q ARMd"
t "command line: one line, root on partition 2" sh -c "[ \$(wc -l < '$W/boot-cmdline.txt') = 1 ] && grep -q '^root=/dev/mmcblk0p2 lx.slot=a rootfstype=squashfs ro rootwait ' '$W/boot-cmdline.txt'"
t "device tree is for the Raspberry Pi 4 Model B" grep -aq 'raspberrypi,4-model-b' "$W/boot-bcm2711-rpi-4-b.dtb"
t "no slot record on a new card" sh -c "dd if='$S' bs=512 skip=28672 count=9 2>/dev/null | tr -d '\000' | wc -c | grep -qx 0"
# The overlays fit the device tree: what the firmware will make of config.txt
for o in vc4-kms-v3d-pi4 gpio-shutdown mipi-dbi-spi; do
	# Without the overlay's own list of labels: fdtoverlay cannot do a label on a whole overlay ("cma"), which Raspberry Pi's own files have
	cp "$W/boot-ov/$o.dtbo" "$W/ov.dtbo"; fdtput -r "$W/ov.dtbo" /__symbols__ 2>/dev/null || true
	t "overlay $o goes onto the device tree" fdtoverlay -i "$W/boot-bcm2711-rpi-4-b.dtb" -o "$W/dt" "$W/ov.dtbo"; done
t "the start-up commands of the status LCD have its first name" grep -aq '^dtparam=compatible=sbc-st7789v\\0panel-mipi-dbi-spi$' "$W/boot-config.txt"

R=$W/root; unsquashfs -n -d "$R" "$I/rootfs.squashfs" > /dev/null 2>&1 || true
KV=$(ls "$R/lib/modules" | head -n 1); K=$O/build/linux-custom; M=$R/lib/modules/$KV
for m in brcmfmac brcmfmac-wcc cfg80211 hci_uart spi-bcm2835 panel-mipi-dbi gpio_backlight; do t "module $m" sh -c "find '$M' -name '$m.ko' | grep -q ."; done
t "ESP-NOW: the kernel lets a Wi-Fi Direct device send it" sh -c "grep -q 'x18.xfe.x34' '$K/net/wireless/mlme.c' && [ '$K/net/wireless/mlme.o' -nt '$K/net/wireless/mlme.c' ]"
t "ESP-NOW: the driver has the setting that the profile names" sh -c "grep -q '^espnow = \"/sys/module/brcmfmac/parameters/espnow\"' '$R/usr/share/lx/board.toml' && find '$M' -name brcmfmac.ko -exec grep -aq parmtype=espnow:bool {} \; -print | grep -q ."
t "module index" grep -q brcmfmac "$M/modules.dep"
t "the panel's driver answers to the second name" sh -c "find '$M' -name panel-mipi-dbi.ko -exec strings {} \; | grep -q panel-mipi-dbi-spi"
for c in SQUASHFS SQUASHFS_LZ4 EXFAT_FS VFAT_FS EXT4_FS MMC_SDHCI_IPROC DRM DRM_VC4 DRM_VC4_HDMI_CEC DRM_V3D I2C_BRCMSTB BCMGENET BROADCOM_PHY PCIE_BRCMSTB RESET_RASPBERRYPI USB_XHCI_PCI USB_RTL8152 SOUND SND SND_SOC SND_USB_AUDIO RASPBERRYPI_FIRMWARE BCM_VCIO \
	ARM_RASPBERRYPI_CPUFREQ BCM2711_THERMAL KEYBOARD_GPIO UHID HIDRAW RFKILL BT BT_HIDP BT_HCIUART_BCM HID_LOGITECH LOGIWHEELS_FF HID_PLAYSTATION HID_SONY HID_NINTENDO HID_MICROSOFT HID_APPLE JOYSTICK_XPAD INPUT_UINPUT MEMCG USER_NS SECCOMP_FILTER; do t "kernel has $c" grep -q "^CONFIG_$c=y" "$K/.config"; done
t "every line of linux.fragment is in the kernel" sh -c "bad=0; grep -E '^(CONFIG_|# CONFIG_.* is not set)' '$D/linux.fragment' | while read -r l; do grep -qxF -- \"\$l\" '$K/.config' && continue; case \$l in '#'*) l=\${l#\# }; ! grep -q \"^\${l% is not set}=\" '$K/.config' || exit 1;; *) exit 1;; esac; done"
t "kernel has our patches" sh -c "grep -q le_asked_refused '$K/net/bluetooth/l2cap_core.c' && grep -q blk_finish_plug '$K/fs/exfat/dir.c'"
F=$R/lib/firmware
for f in brcm/brcmfmac43455-sdio.raspberrypi,4-model-b.bin brcm/brcmfmac43455-sdio.raspberrypi,4-model-b.txt brcm/brcmfmac43455-sdio.raspberrypi,4-model-b.clm_blob brcm/BCM4345C0.raspberrypi,4-model-b.hcd brcm/LICENSE regulatory.db; do t "firmware $f" test -s "$F/$f"; done
t "no firmware link leads nowhere" sh -c "[ -z \"\$(find -L '$F' -type l)\" ]"
t "the status LCD's start-up commands" sh -c "od -An -v -tx1 '$F/sbc-st7789v.bin' | tr -d ' \n' | grep -qx 4d49504920444249000000000000000111000001783a0155360160210013002900000114"
t "HDMI sound: alsa-lib's own file for this card" sh -c "grep -rqs 'IEC958\|iec958' '$R/usr/share/alsa/cards/vc4-hdmi.conf'"
t "the GPU is opened to apps" sh -c "grep -q '^GPU=v3d ' '$R/etc/sbc-board.conf' && grep -q '|| chmod 666' '$R/etc/init.d/S45drivers'"
for d in 'V3D_DEBUG' 'VC4 V3D %d.%d' kmsro; do t "Mesa has its driver: $d" sh -c "strings -a '$R'/usr/lib/libgallium*.so | grep -qxF '$d'"; done
for f in usr/sbin/lx-core usr/sbin/lx-ctl usr/sbin/lx-devlink usr/sbin/lx-update usr/libexec/lx-run usr/libexec/lx-scan usr/libexec/lx-bt usr/libexec/lx-store usr/libexec/lx-panel usr/share/lx/board.toml \
	usr/share/lx/gamepads.txt usr/share/lx/store.conf usr/share/lx/system.txt usr/bin/sbc-rpi4-late usr/bin/sbc-wifi-band usr/sbin/mkfs.exfat usr/sbin/fsck.exfat usr/sbin/dropbear usr/sbin/wpa_supplicant \
	usr/libexec/bluetooth/bluetoothd etc/ssl/certs/ca-certificates.crt etc/init.d/S50lxpanel usr/bin/glmark2-es2-drm usr/bin/modetest; do t "program $f" test -e "$R/$f" -o -L "$R/$f"; done
t "lx-scan reads covers, for the file picker and the status LCD" sh -c "strings -a '$R/usr/libexec/lx-scan' | grep -qx -- --cover && strings -a '$R/usr/libexec/lx-panel' | grep -qx -- --cover && strings -a '$R/usr/libexec/lx-scan' | grep -q '^libjpeg' && ls '$R'/usr/lib/libjpeg.so.*"
t "the profile is this board's, and the firmware chooses the system" sh -c "grep -q 'id = \"rpi4\"' '$R/usr/share/lx/board.toml' && grep -q '^tryboot = true' '$R/usr/share/lx/board.toml' && grep -q 'lx-update last' '$R/etc/inittab'"
t "the update looks for this board, over TLS" sh -c "grep -q '^board rpi4\$' '$R/usr/share/lx/update.conf' && grep -q '^url https://' '$R/usr/share/lx/update.conf'"
for f in "$R"/etc/init.d/S* "$R"/usr/bin/sbc-*; do t "script ${f##*/}" sh -n "$f"; done
t "no old copies of a package that was built again" python3 "$OS/fresh.py" "$O"
t "no names of the PC it was built on" sh -c "! grep -rlaE '/home/[a-z]|/mnt/c/|$(id -un)@' '$R/usr/bin' '$R/usr/sbin' '$R/usr/lib' '$R/usr/libexec' '$R/lib' '$R/etc' '$R/usr/share/lx' && ! strings -a '$W/Image' | grep -qE '/home/[a-z]|$(id -un)@'"
t "no SSH keys and no Wi-Fi password in the system" sh -c "[ -z \"\$(find '$R' -name 'authorized_keys*' -o -name '*host_key*' -o -name wifi.txt)\" ]"
echo "kernel $KV, $(($(stat -c %s "$W/boot-Image.gz") / 1048576)) MB packed, $(($(stat -c %s "$W/Image") / 1048576)) MB; system $(($(stat -c %s "$I/rootfs.squashfs") / 1048576)) MB; card $(($(stat -c %s "$S") / 1048576)) MB"
exit $bad
