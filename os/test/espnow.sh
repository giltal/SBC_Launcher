#!/bin/bash
# ESP-NOW between two simulated radios in an emulator: the finished image's own kernel, cfg80211, launcher with the P4's test
# app and our lx-espnow, against espnow_try on the other radio. Needs a finished os/build.sh dev, the emulator of os/test/run.sh, ziglang (sdk/tools/papp_build.py)
# and the P4 repository beside this one (or P4=<folder>). About 2 minutes.
# The board's driver takes packets by itself; the simulated radios need mac80211, which is built here and would drop them (see below).
set -e
T=$(cd "$(dirname "$0")" && pwd); R=$(cd "$T/../.." && pwd); O=$T/../output/dev; W=$T/../output/espnow; P4=${P4:-$R/../ESP32_P4_Launcher}; mkdir -p "$W"
K=$(readlink -f "$(ls -d "$O"/build/linux-*/ | grep -v headers | head -n 1)"); X=$(readlink -f "$O")/host/bin/aarch64-buildroot-linux-gnu-; Q=$T/../output/qemu/host/bin/qemu-system-aarch64
mk() { make -s -j8 -C "$K" ARCH=arm64 CROSS_COMPILE="$X" "$@" modules > "$W/make.log" 2>&1 || { tail -20 "$W/make.log"; exit 1; }; }
"${X}gcc" -std=gnu11 -O2 -Wall -static "$R/spikes/s6_espnow/espnow_try.c" -o "$W/espnow_try"
"${X}gcc" -std=gnu11 -O2 -Wall -I"$R/core" "$R/core/lxespn.c" -o "$W/lx-espnow"      # as in the image, or newer
PAPP_OUT=$W/app python3 "$R/sdk/tools/papp_build.py" --name espnow_test --src "$P4/apps/espnow_test/main.c" > "$W/app.log" 2>&1 || { cat "$W/app.log"; exit 1; }
D='-DCONFIG_MAC80211=1 -DCONFIG_MAC80211_HAS_RC=1 -DCONFIG_MAC80211_RC_MINSTREL=1 -DCONFIG_MAC80211_RC_DEFAULT_MINSTREL=1 -DCONFIG_MAC80211_RC_DEFAULT=\"minstrel_ht\" -DCONFIG_MAC80211_STA_HASH_MAX_SIZE=0'
W=$(readlink -f "$W"); rm -rf "$W/mac80211"; cp -r "$K/net/mac80211" "$W/mac80211"; find "$W/mac80211" \( -name '*.o' -o -name '.*.cmd' \) -delete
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
mk M="$W/mac80211" CONFIG_MAC80211=m CONFIG_MAC80211_RC_MINSTREL=y KCFLAGS="$D"
rm -rf "$W/hwsim"; mkdir "$W/hwsim"; cp "$K"/drivers/net/wireless/mac80211_hwsim.[ch] "$W/hwsim/"; echo 'obj-m += mac80211_hwsim.o' > "$W/hwsim/Makefile"
mk M="$W/hwsim" KCFLAGS="$D" KBUILD_EXTRA_SYMBOLS="$W/mac80211/Module.symvers"
I=$W/root; rm -rf "$I"; mkdir -p "$I"/{bin,lib,m,r,proc,sys,dev}; ln -s lib "$I/lib64"
cp "$O/target/bin/busybox" "$I/bin/"; for l in ld-linux-aarch64.so.1 libc.so.6 libresolv.so.2; do cp -L "$O/target/lib/$l" "$I/lib/"; done
for a in sh mount insmod ip sleep cat dmesg grep dd sync poweroff chroot cp chmod mkdir ls find ps; do ln -s busybox "$I/bin/$a"; done
cp "$W/mac80211/mac80211.ko" "$W/hwsim/mac80211_hwsim.ko" "$K/lib/crypto/libarc4.ko" "$K/drivers/block/virtio_blk.ko" "$W/espnow_try" "$W/lx-espnow" "$W/app/espnow_test/espnow_test.papp" "$I/m/"
cat > "$I/init" <<'I'
#!/bin/sh
export PATH=/bin; T="/m/espnow_try -i other0"
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev; insmod /m/virtio_blk.ko; exec > /log 2>&1
save() { for d in a b; do [ "$(dd if=/dev/vd$d bs=4 count=1 2>/dev/null)" = hsqs ] || dd if=/log of=/dev/vd$d bs=4096 conv=sync 2>/dev/null; done; sync; }
(sleep 110; echo "stuck"; ps; save; poweroff -f) &
ok() { r=$?; [ $r = $1 ] && echo "PASS $2" || echo "FAIL $2 ($r)"; }
mount -t squashfs -o ro /dev/vda /r || mount -t squashfs -o ro /dev/vdb /r; for d in proc sys dev; do mount -o bind /$d /r/$d; done; mount -t tmpfs t /r/tmp; mount -t tmpfs t /r/run; mount -t tmpfs t /r/data; mount -t tmpfs t /r/sd
insmod /m/libarc4.ko; insmod "$(find /r/lib/modules -name cfg80211.ko)"; ok 0 "the image's cfg80211"; insmod /m/mac80211.ko; insmod /m/mac80211_hwsim.ko radios=2; sleep 1; ip link set wlan1 name other0
cp /m/espnow_test.papp /m/lx-espnow /r/tmp/; chmod 755 /r/tmp /r/tmp/*; { cat /r/usr/share/lx/board.toml | grep -v '^espnow'; echo '[radio]'; echo 'espnow = "none"'; } > /r/tmp/b.toml
chroot /r /usr/sbin/lx-core --headless --no-cgroup --profile /tmp/b.toml --espnow /tmp/lx-espnow --socket /run/s 2> /corelog & 
n=0; while [ ! -S /r/run/s ] && [ $n -lt 40 ]; do sleep 0.5; n=$((n + 1)); done
app() { chroot /r /usr/sbin/lx-ctl -s /run/s run /tmp/espnow_test.papp "$@" > /a; grep -E 'espn: (ping|pong|flood|found|stats)|END' /a; grep -q 'END exit 0 ' /a; }
$T pong 7 > /p & sleep 1; app ping 100 32; ok 0 "an app asks, 100 packets of 32 bytes"; wait $!
$T pong 7 > /p & sleep 1; app ping 50 1470 11; grep -q 'END exit 3 ' /a; ok 0 "nobody on another channel"; wait $!
$T -c 11 pong 9 > /p & sleep 1; app ping 50 1470 11; ok 0 "50 packets of 1470 bytes on channel 11"; wait $!
app pong 7 > /pong & sleep 2; $T ping 100 250; ok 0 "an app answers"; wait $!; cat /pong
$T listen 4 > /p & sleep 1; app say hello 2 > /dev/null; wait $!; grep -q 'ALL .*"hello"' /p; ok 0 "sent to all"
app flood 3 1470 & F=$!; $T pong 5 > /p; wait $F
ls /r/proc | grep -c x > /dev/null; ! grep -l lx-espnow /proc/[0-9]*/comm 2>/dev/null; ok 0 "no helper left"
dmesg | grep -E 'WARNING|BUG|Oops'; ok 1 "no complaint from the kernel"; grep -i espnow /corelog
echo "== END"; save; poweroff -f
I
chmod +x "$I/init"; (cd "$I"; find . | cpio -o -H newc --quiet | gzip -1) > "$W/rd.gz"
rm -f "$W/out.img"; truncate -s 1M "$W/out.img"
timeout 150 "$Q" -M virt,gic-version=3,virtualization=on -cpu cortex-a53 -smp 4 -m 1024 -display none -serial "file:$W/serial.log" -monitor none -no-reboot -kernel "$K/arch/arm64/boot/Image" \
	-initrd "$W/rd.gz" -append "rdinit=/init panic=5 console=ttyAMA0 initcall_blacklist=rockchip_drm_init" -drive "if=none,id=r,file=$O/images/rootfs.squashfs,format=raw,readonly=on" -device virtio-blk-device,drive=r \
	-drive "if=none,id=d,file=$W/out.img,format=raw" -device virtio-blk-device,drive=d < /dev/null || true
tr -d '\0' < "$W/out.img" > "$W/test.log"; cat "$W/test.log"
grep -q '== END' "$W/test.log" && ! grep -q '^FAIL' "$W/test.log" && echo "PASS ESP-NOW in the emulator" || { echo "FAIL ESP-NOW in the emulator, see $W"; exit 1; }
