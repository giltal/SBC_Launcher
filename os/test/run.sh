#!/bin/sh
# Boots the dev image in an emulator and tests our start-up scripts. Needs a finished os/build.sh dev.
# The first run also builds QEMU and a kernel for it (about 10 minutes); both stay in os/output.
set -eu
T=$(cd "$(dirname "$0")" && pwd); OS=$(dirname "$T")
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin BR2_DL_DIR="${BR2_DL_DIR:-$OS/dl}"
D=$OS/output/dev; Q=$OS/output/qemu; K=$OS/output/qemu-kernel; J=$(nproc)

if [ ! -x "$Q/host/bin/qemu-system-aarch64" ]; then
	mkdir -p "$Q"
	printf 'BR2_aarch64=y\nBR2_PACKAGE_HOST_QEMU=y\nBR2_PACKAGE_HOST_QEMU_SYSTEM_MODE=y\n# BR2_PACKAGE_HOST_QEMU_LINUX_USER_MODE is not set\n' > "$Q/def"
	echo "building QEMU, log in $Q/log"
	{ make -C "$OS/buildroot" O="$Q" defconfig BR2_DEFCONFIG="$Q/def" &&
	  make -C "$OS/buildroot" O="$Q" host-qemu; } > "$Q/log" 2>&1
fi

# The board's kernel config without modules, plus the emulated hardware
cat "$OS/board/rock2f/linux.config" "$OS/board/rock2f/linux.fragment" | sed 's/=m$/=n/' > "$D/qemu.config"
cat "$T/qemu.fragment" >> "$D/qemu.config"
if ! cmp -s "$D/qemu.config" "$K/built.config"; then
	mkdir -p "$K/src"
	[ -f "$K/src/Makefile" ] || tar xzf "$(ls "$BR2_DL_DIR"/linux/linux-*.tar.gz)" -C "$K/src" --strip-components=1
	cp "$D/qemu.config" "$K/src/.config"
	X=$(ls "$D"/host/bin/aarch64-*-linux-gnu-gcc | head -n 1); X=${X%gcc}
	echo "building the test kernel, log in $K/log"
	{ make -C "$K/src" ARCH=arm64 CROSS_COMPILE="$X" olddefconfig &&
	  make -C "$K/src" -j"$J" ARCH=arm64 CROSS_COMPILE="$X" Image; } > "$K/log" 2>&1
	cp "$D/qemu.config" "$K/built.config"
fi
cd "$OS/output"
exec python3 "$T/boot-qemu.py" "$Q/host/bin/qemu-system-aarch64" "$K/src/arch/arm64/boot/Image" \
	"$D/images/sdcard.img" "$D/host/bin"
