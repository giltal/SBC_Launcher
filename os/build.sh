#!/bin/sh
# Builds the image on Linux or WSL2, inside the Linux file system.
#   os/build.sh dev            the whole dev image -> os/output/dev/images/sdcard.img
#   os/build.sh dev <target>   one Buildroot target, such as linux-rebuild or menuconfig
# BOARD=a733 before it: another board, in os/output/dev-a733 (its board/<board>/sources.sh, if there is one, comes first)
set -eu
OS=$(cd "$(dirname "$0")" && pwd)
V=${1:?usage: os/build.sh dev [target]}; shift
[ "$V" = dev ] || { echo "only the dev image exists so far"; exit 1; }
BOARD=${BOARD:-rock2f}; O=$OS/output/$V; [ $BOARD = rock2f ] || O=$O-$BOARD
[ ! -f "$OS/board/$BOARD/sources.sh" ] || [ -d "$OS/output/$BOARD-src/mesa" ] || { echo "first: os/board/$BOARD/sources.sh"; exit 1; }
mkdir -p "$O"
# WSL adds Windows folders to PATH; Buildroot refuses the spaces in them.
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
# The kernel keeps who built it, and where: not for everybody to read
export KBUILD_BUILD_USER=sbc KBUILD_BUILD_HOST=launcher
export BR2_DL_DIR="${BR2_DL_DIR:-$OS/dl}"
F=$OS/configs/${BOARD}_$V.fragment
# A fragment line "# replaces X" takes X out of the defconfig
sed -n 's/^# replaces //p' "$F" > "$O/replaced"
{ grep -vxFf "$O/replaced" "$OS/configs/${BOARD}_defconfig"; cat "$F"; } > "$O/combined_defconfig"
B="make -C $OS/buildroot BR2_EXTERNAL=$OS O=$O"
# Again when an option changes, also one of our own packages
if ! cmp -s "$O/combined_defconfig" "$O/.applied_defconfig" || [ ! -f "$O/.config" ] ||
	[ -n "$(find "$OS/Config.in" "$OS/package" -name Config.in -newer "$O/.applied_defconfig")" ]; then
	$B defconfig BR2_DEFCONFIG="$O/combined_defconfig"
	# Buildroot drops an option it does not accept without a word
	bad=0
	while read -r l; do case $l in BR2_*) grep -qxF -- "$l" "$O/.config" || { echo "NOT ACCEPTED: $l"; bad=1; };; esac
	done < "$O/combined_defconfig"
	[ $bad = 0 ] || exit 1
	cp "$O/combined_defconfig" "$O/.applied_defconfig"
fi
# The launcher comes from this repository: always as it is now
# One target alone goes step by step: side by side, "mesa3d-rebuild" forgets what is built and does not build it again
[ $# = 0 ] || exec $B "$@"
$B sbc-launcher-dirclean
# Five packages at a time, eight jobs each (BR2_JLEVEL): about 6 GB of memory
$B -j5
# A package that was built again: its old copies with the others would be in the image
python3 "$OS/fresh.py" "$O" fix || { echo "again, with the new files"; $B -j5; }
