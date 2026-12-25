# Diagnostic boot: runs diag.gz from memory, so it does not need the kernel to see the card.
# If Linux cannot write to the card it restarts once, and this script saves the kernel log that is still in RAM.
setenv buf 0x09000000
setenv pass 1
if test -e ${devtype} ${devnum}:${distro_bootpart} pass1.txt; then
	setenv pass 2
	if test -e ${devtype} ${devnum}:${distro_bootpart} ram.bin; then
		setenv pass 3
	else
		fatwrite ${devtype} ${devnum}:${distro_bootpart} 0x110000 ram.bin 0xe0000
	fi
fi
env export -t ${buf}
fatwrite ${devtype} ${devnum}:${distro_bootpart} ${buf} pass${pass}.txt ${filesize}
part uuid ${devtype} ${devnum}:2 rootuuid
setenv bootargs "root=PARTUUID=${rootuuid} rootfstype=squashfs ro rootwait console=tty1 console=ttyFIQ0,1500000 consoleblank=0 loglevel=7 cgroup_enable=memory log_buf_len=2M printk.devkmsg=on rdinit=/init sbcpass=${pass} sbcgo"
load ${devtype} ${devnum}:${distro_bootpart} ${kernel_addr_r} Image
load ${devtype} ${devnum}:${distro_bootpart} ${fdt_addr_r} rk3528-rock-2f.dtb
fdt addr ${fdt_addr_r}
fdt resize 65536
load ${devtype} ${devnum}:${distro_bootpart} ${ramdisk_addr_r} diag.gz
booti ${kernel_addr_r} ${ramdisk_addr_r}:${filesize} ${fdt_addr_r}
