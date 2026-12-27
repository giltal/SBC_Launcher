# lx-slots-1: starts one of two systems, docs/UPDATE.md. Loaded by U-Boot from partition 1; an update leaves this file alone.
# sbc.env on the same partition may set extraargs, for example extraargs=mem=1G
# loglevel=4: messages cost time while they are printed. They are all in dmesg, and extraargs=loglevel=7 shows them.
# panic=10: a system that cannot start restarts, and that counts as a failed try.
setenv extraargs
# Not ${scriptaddr}: this script is running from there
setenv env_addr ${pxefile_addr_r}
if load ${devtype} ${devnum}:${distro_bootpart} ${env_addr} sbc.env; then
	env import -t -r ${env_addr} ${filesize}
fi
# Which system: lx-update keeps it in single sectors before partition 1, each with a checksum. 0x7000: now, 0x7008: a copy.
# 0x7001 to 0x7003: what comes after a try, prepared by lx-update, for this U-Boot cannot make a checksum for one sector.
setenv lx_slot a
setenv lx_try none
setenv lx_left 0
mmc dev ${devnum}
if mmc read ${env_addr} 0x7000 1 && env import -c ${env_addr} 0x200; then
	echo "slot record read"
elif mmc read ${env_addr} 0x7008 1 && env import -c ${env_addr} 0x200; then
	echo "slot record read from its copy"
fi
setenv lx_use ${lx_slot}
setenv lx_next
if test "${lx_try}" = "a" || test "${lx_try}" = "b"; then
	if test "${lx_left}" = "3"; then setenv lx_next 0x7001; fi
	if test "${lx_left}" = "2"; then setenv lx_next 0x7002; fi
	if test "${lx_left}" = "1"; then setenv lx_next 0x7003; fi
fi
# The try is counted before it is made. If that cannot be written down, there is no try.
if test -n "${lx_next}"; then
	if mmc read ${env_addr} ${lx_next} 1 && env import -c ${env_addr} 0x200 && mmc write ${env_addr} 0x7000 1; then
		setenv lx_use ${lx_try}
	fi
fi
for s in ${lx_use} ${lx_slot}; do
	echo "starting system ${s}"
	if test "${s}" = "b"; then setenv lx_root 6; setenv lx_kernel 7; else setenv lx_root 2; setenv lx_kernel 5; fi
	part uuid ${devtype} ${devnum}:${lx_root} rootuuid
	setenv bootargs "root=PARTUUID=${rootuuid} rootfstype=squashfs ro rootwait console=tty1 console=ttyFIQ0,1500000 consoleblank=0 vt.global_cursor_default=0 loglevel=4 panic=10 cgroup_enable=memory ${extraargs}"
	setenv lx_ok
	if load ${devtype} ${devnum}:${lx_kernel} ${kernel_addr_r} Image && load ${devtype} ${devnum}:${lx_kernel} ${fdt_addr_r} rk3528-rock-2f.dtb; then
		setenv lx_ok 1
	elif test "${s}" = "a"; then
		# As it was flashed: the first kernel of system A is on partition 1
		if load ${devtype} ${devnum}:${distro_bootpart} ${kernel_addr_r} Image && load ${devtype} ${devnum}:${distro_bootpart} ${fdt_addr_r} rk3528-rock-2f.dtb; then setenv lx_ok 1; fi
	fi
	if test -n "${lx_ok}"; then
		fdt addr ${fdt_addr_r}
		fdt resize 65536
		booti ${kernel_addr_r} - ${fdt_addr_r}
	fi
done
