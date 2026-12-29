#!/bin/bash
# Builds cfg80211.ko with cfg80211.patch, the Wi-Fi driver with aic8800.patch, and espnow_try for the ROCK 2F, from an image build that is there already
# (os/output/dev; nothing in it is changed). With "test" also runs them in an emulator between two simulated radios.
# build.sh [test]        output: $OUT (default ~/espnow-trial)
set -e
S=$(cd "$(dirname "$0")" && pwd); O=${BUILD:-$HOME/SBC_Launcher/os/output/dev}; W=${OUT:-$HOME/espnow-trial}
K=$(ls -d "$O"/build/linux-[0-9a-f]*/ | grep -v headers | head -n 1); K=$(readlink -f "$K"); X=$O/host/bin/aarch64-buildroot-linux-gnu-
mk() { make -s -j8 -C "$K" ARCH=arm64 CROSS_COMPILE="$X" "$@" modules > "$W/make.log" 2>&1 || { tail -20 "$W/make.log"; exit 1; }; }
fresh() { rm -rf "$W/$1"; cp -r "$2" "$W/$1"; find "$W/$1" \( -name '*.o' -o -name '*.ko' -o -name '.*.cmd' -o -name '*.mod' -o -name '*.mod.c' \) -delete; }
mkdir -p "$W"
gcc -Wall -Wextra "$S/frame_test.c" -o "$W/frame_test"
for v in 1 2; do for n in 0 1 250 251 500 1470; do
	r=$("$W/frame_test" $v 5 77 $n | "$W/frame_test" | cut -d' ' -f1,2)
	[ "$r" = "$n $v" ] || { [ $v = 1 ] && [ $n -gt 250 ] && [ "${r%% *}" = -1 ]; } || { echo "frame test: version $v, $n bytes: $r"; exit 1; }
done; done
"${X}gcc" -std=gnu11 -O2 -Wall -Wextra -static "$S/espnow_try.c" -o "$W/espnow_try"
fresh wireless "$K/net/wireless"
patch -s -d "$W/wireless" -p3 < "$S/cfg80211.patch"
mk M="$W/wireless"
# the Wi-Fi driver on the board takes it only if everything it exports is as before
diff <(awk '$3 == "net/wireless/cfg80211" {print $1, $2}' "$K/Module.symvers" | sort) <(awk '{print $1, $2}' "$W/wireless/Module.symvers" | sort) > /dev/null || { echo "cfg80211 no longer fits the driver"; exit 1; }
fresh aic "$(ls -d "$O"/build/aic8800-usb-*/)src/USB/driver_fw/drivers/aic8800"
patch -s -d "$W/aic/aic8800_fdrv" -p1 < "$S/aic8800.patch"
mk M="$W/aic"
"${X}strip" -g "$W/aic/aic8800_fdrv/aic8800_fdrv.ko"
echo "built: $W/wireless/cfg80211.ko $W/aic/aic8800_fdrv/aic8800_fdrv.ko $W/espnow_try"
[ "$1" = test ] || exit 0

Q=${QEMU:-$HOME/SBC_Launcher/os/output/qemu/host/bin/qemu-system-aarch64}
D='-DCONFIG_MAC80211=1 -DCONFIG_MAC80211_HAS_RC=1 -DCONFIG_MAC80211_RC_MINSTREL=1 -DCONFIG_MAC80211_RC_DEFAULT_MINSTREL=1 -DCONFIG_MAC80211_RC_DEFAULT=\"minstrel_ht\" -DCONFIG_MAC80211_STA_HASH_MAX_SIZE=0'
fresh mac80211 "$K/net/mac80211"
# only for the simulated radios: mac80211 would drop such packets on a Wi-Fi Direct device (the board's driver does without mac80211)
python3 - "$W/mac80211/rx.c" <<'P'
import sys
s = open(sys.argv[1]).read()
a = "	if (!rx->sta && mgmt->u.action.category != WLAN_CATEGORY_PUBLIC &&"
assert s.count(a) == 1
s = s.replace(a, a + " mgmt->u.action.category != WLAN_CATEGORY_VENDOR_SPECIFIC &&")
i = s.index("	case NL80211_IFTYPE_P2P_DEVICE:\n		return ieee80211_is_public_action")
s = s[:i] + s[i:].replace("return ieee80211_is_public_action", "return ieee80211_is_action(hdr->frame_control) || ieee80211_is_public_action", 1)
open(sys.argv[1], "w").write(s)
P
mk M="$W/mac80211" CONFIG_MAC80211=m CONFIG_MAC80211_RC_MINSTREL=y KCFLAGS="$D" KBUILD_EXTRA_SYMBOLS="$W/wireless/Module.symvers"
rm -rf "$W/hwsim"; mkdir "$W/hwsim"; cp "$K"/drivers/net/wireless/mac80211_hwsim.[ch] "$W/hwsim/"; echo 'obj-m += mac80211_hwsim.o' > "$W/hwsim/Makefile"
mk M="$W/hwsim" KCFLAGS="$D" KBUILD_EXTRA_SYMBOLS="$W/wireless/Module.symvers $W/mac80211/Module.symvers"
R=$W/root; rm -rf "$R"; mkdir -p "$R"/{bin,lib,m,proc,sys,dev}; ln -s lib "$R/lib64"
cp "$O/target/bin/busybox" "$R/bin/"; for l in ld-linux-aarch64.so.1 libc.so.6 libresolv.so.2; do cp -L "$O/target/lib/$l" "$R/lib/"; done
for a in sh mount insmod rmmod ip sleep cat dmesg grep dd sync poweroff; do ln -s busybox "$R/bin/$a"; done
cp "$W/wireless/cfg80211.ko" "$W/mac80211/mac80211.ko" "$W/hwsim/mac80211_hwsim.ko" "$K/lib/crypto/libarc4.ko" "$K/drivers/block/virtio_blk.ko" "$W/espnow_try" "$R/m/"
cp "$K/net/wireless/cfg80211.ko" "$R/m/old.ko"
cat > "$R/init" <<'I'
#!/bin/sh
export PATH=/bin; T=/m/espnow_try
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev; cd /m; insmod virtio_blk.ko; exec > /log 2>&1
for m in libarc4 cfg80211 mac80211; do insmod $m.ko; done; insmod mac80211_hwsim.ko radios=2; sleep 1
ok() { r=$?; [ $r = $1 ] && echo "PASS $2" || echo "FAIL $2 ($r)"; }
$T -i wlan1 pong 6 > /p & sleep 1; $T -i wlan0 ping 100 32; ok 0 "100 packets of 32 bytes"; wait
$T -i wlan1 pong 6 > /p & sleep 1; $T -i wlan0 ping 50 1470; ok 0 "50 packets of 1470 bytes"; wait
$T -i wlan1 listen 4 > /p & sleep 1; $T -1 -i wlan0 say hello 2; wait; cat /p; grep -q 'ALL  *v1 .*"hello"' /p; ok 0 "version 1, sent to all"
$T -i wlan1 monitor 4 > /p & sleep 1; $T -i wlan0 say hello 2; wait; cat /p; grep -q 'ALL  *v2 .*"hello"' /p; ok 0 "monitor mode"
$T -i wlan1 listen 3 > /p & sleep 1; $T -i wlan0 say again 1; wait; grep -q again /p; ok 0 "back from monitor mode"
rmmod mac80211_hwsim mac80211 cfg80211; insmod old.ko; insmod mac80211.ko; insmod mac80211_hwsim.ko radios=2; sleep 1
$T -i wlan0 say x 1; ok 1 "the unchanged kernel refuses it"
dmesg | grep -E 'WARNING|BUG|Oops'; ok 1 "no complaint from the kernel"
echo "== END"; dd if=/log of=/dev/vda bs=4096 conv=sync 2>/dev/null; sync; poweroff -f
I
chmod +x "$R/init"; (cd "$R"; find . | cpio -o -H newc --quiet | gzip -1) > "$W/rd.gz"
rm -f "$W/out.img"; truncate -s 1M "$W/out.img"
timeout 75 "$Q" -M virt,gic-version=3,virtualization=on -cpu cortex-a53 -smp 2 -m 512 -display none -serial null -monitor none -no-reboot -kernel "$K/arch/arm64/boot/Image" \
	-initrd "$W/rd.gz" -append "rdinit=/init panic=5 initcall_blacklist=rockchip_drm_init" -drive "if=none,id=d,file=$W/out.img,format=raw" -device virtio-blk-device,drive=d < /dev/null || true
tr -d '\0' < "$W/out.img" > "$W/test.log"; grep -E '^(PASS|FAIL)|came back' "$W/test.log" || true
grep -q '== END' "$W/test.log" && ! grep -q '^FAIL' "$W/test.log" && [ "$(grep -c '^PASS' "$W/test.log")" = 7 ] && echo "all passed" || { echo "FAILED, see $W/test.log"; exit 1; }
