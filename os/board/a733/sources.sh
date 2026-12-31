#!/bin/bash
# Prepares the kernel and Mesa for the Allwinner A733 in os/output/a733-src. Once, and again when a patch changes.
# From giltal/speed-dreams-console (scripts/opi4pro-sources.sh); everything is pinned and checked. The A733 support is the work of
# github.com/by-ai-for-ai/linux-a733 and github.com/alexcaoys/allwinner-bsp.
set -euo pipefail
D=$(cd "$(dirname "$0")" && pwd); OS=$(cd "$D/../.." && pwd); W=$OS/output/a733-src; DL=${BR2_DL_DIR:-$OS/dl}
mkdir -p "$W" "$DL/a733" "$DL/powervr"
KVER=6.18.65 KSHA=c92606f956f09dc50b5a0e2af9e86763fce27ada1647de97f8d1ac8cfc95801d
BSP=656a550c826787e7e72fae58ca793df9e0988ac8 A733=661bb9401517ce1b7b29c0762bbdbb4846225319
MVER=26.3.1 MSHA=4e4e438eac7b840a9383988cbb7c08dad8041da544b9319fc26d319fa7348961
FW=rogue_36.56.104.183_v1.fw FWURL=https://gitlab.freedesktop.org/imagination/linux-firmware/-/raw/powervr
fetch() { [ -s "$2" ] || { curl -fsSL --retry 3 -o "$2.tmp" "$1" && mv "$2.tmp" "$2"; }; [ -z "${3:-}" ] || echo "$3  $2" | sha256sum -c --quiet -; }
fetch "https://github.com/by-ai-for-ai/linux-a733/archive/$A733.tar.gz" "$DL/a733/linux-a733-$A733.tar.gz"
fetch "https://github.com/alexcaoys/allwinner-bsp/archive/$BSP.tar.gz" "$DL/a733/allwinner-bsp-$BSP.tar.gz"
fetch "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-$KVER.tar.xz" "$DL/a733/linux-$KVER.tar.xz" $KSHA
fetch "https://archive.mesa3d.org/mesa-$MVER.tar.xz" "$DL/a733/mesa-$MVER.tar.xz" $MSHA
fetch "$FWURL/powervr/$FW" "$DL/powervr/$FW"; fetch "$FWURL/LICENSE.powervr" "$DL/powervr/LICENSE.powervr"
unpack() { rm -rf "$2"; mkdir -p "$2"; tar -C "$2" --strip-components=1 -xf "$1"; }
L=$W/linux-a733-${1:-all}; unpack "$DL/a733/linux-a733-$A733.tar.gz" "$L"        # "kernel" and "mesa" may run side by side

kernel() {
	K=$W/linux.tmp; unpack "$DL/a733/linux-$KVER.tar.xz" "$K"; unpack "$DL/a733/allwinner-bsp-$BSP.tar.gz" "$K/bsp"
	( cd "$K/bsp"; git init -q; git add -A; git -c user.name=build -c user.email=build@localhost commit -qm bsp
	  git -c user.name=build -c user.email=build@localhost am -q "$L"/patches/*.patch; rm -rf .git )
	printf '#ifndef __SUNXI_AUTOGEN_H__\n#define __SUNXI_AUTOGEN_H__\n#define AW_BSP_VERSION "allwinner-bsp-%s"\n#endif\n' "${BSP:0:7}" > "$K/bsp/include/sunxi-autogen.h"
	cd "$K"
	for p in bsp/patches/*.patch; do patch -s -p1 < "$p"; done
	cp bsp/configs/linux-6.18/*.dts* arch/arm64/boot/dts/allwinner/
	# The BSP's Kconfig files take their place from the environment: write it in
	grep -rl '$(BSP_TOP)' bsp --include='Kconfig*' | xargs sed -i 's|\$(BSP_TOP)|bsp/|g'
	for b in orangepi-4-pro orangepi-zero3w orangepi-zero4; do
		cp "$L/dts/sun60i-a733-$b.dts" arch/arm64/boot/dts/allwinner/
		grep -q "+= sun60i-a733-$b.dtb" arch/arm64/boot/dts/allwinner/Makefile || echo "dtb-\$(CONFIG_ARCH_SUNXI) += sun60i-a733-$b.dtb" >> arch/arm64/boot/dts/allwinner/Makefile
	done
	# Of os/patches/linux only this one: the kernel has the other guard already
	for p in "$OS"/patches/linux/0002-*.patch "$D"/linux-patches/*.patch; do echo "kernel: $(basename "$p")"; patch -s -p1 < "$p"; done
	rm -rf "$W/linux"; mv "$K" "$W/linux"; echo "kernel ready"
}
mesa() {
	M=$W/mesa.tmp; unpack "$DL/a733/mesa-$MVER.tar.xz" "$M"; cd "$M"
	for p in "$L"/mesa/0*.patch; do patch -s -p1 < "$p"; done
	for p in "$OS"/buildroot/package/mesa3d/0*.patch; do                    # Buildroot's own: some are in this Mesa already
		if patch -p1 -R -s -f --dry-run < "$p" > /dev/null 2>&1; then echo "Mesa has $(basename "$p")"; else patch -s -p1 < "$p"; fi
	done
	for p in "$D"/mesa/*.patch; do patch -s -p1 < "$p"; done
	rm -rf "$W/mesa"; mv "$M" "$W/mesa"; echo "Mesa ready"
}
case ${1:-all} in kernel) kernel;; mesa) mesa;; all) kernel; mesa;; esac
