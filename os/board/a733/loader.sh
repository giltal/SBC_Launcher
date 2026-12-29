#!/bin/sh
# Runs on an A733 board: puts another GRUB, grub.cfg and lxcount.efi on partition 1, for a card flashed before they could count tries (docs/UPDATE.md).
# $1 = folder with bootaa64.efi, grub.cfg, lxcount.efi. Each file is written beside the old one, compared, then takes its name; the old ones stay as *.old.
# The order matters: the old GRUB passes over what it does not know in the new grub.cfg, so the board starts after every step.
set -eu
N=$1; B=/boot; E=$(ls -d $B/EFI/BOOT/[Bb][Oo][Oo][Tt][Aa][Aa]64.[Ee][Ff][Ii])
grep -q 'lx-slots-1' "$B/grub.cfg" || { echo "This card has one place for a system: it has to be flashed"; exit 1; }
for f in bootaa64.efi grub.cfg lxcount.efi; do [ -s "$N/$f" ] || { echo "no $N/$f"; exit 1; }; done
[ "$(head -c 2 "$N/bootaa64.efi")$(head -c 2 "$N/lxcount.efi")" = MZMZ ] && grep -q lxcount "$N/grub.cfg" || { echo "these are not the right files"; exit 1; }
mount -o remount,rw $B; trap 'sync; mount -o remount,ro $B' EXIT
put() { cp "$1" "$2.new"; sync; echo 3 > /proc/sys/vm/drop_caches; cmp "$1" "$2.new"; if [ -e "$2" ] && [ ! -e "$2.old" ]; then cp "$2" "$2.old"; sync; fi; mv "$2.new" "$2"; sync; cmp "$1" "$2"; }
put "$N/lxcount.efi" $B/lxcount.efi; put "$N/grub.cfg" $B/grub.cfg; put "$N/bootaa64.efi" "$E"
echo "the loader is the new one"
