# Loaded by U-Boot from partition 1. sbc.env on the same partition may set extraargs, for example
# extraargs=mem=1G
# loglevel=4: messages cost time while they are printed. They are all in dmesg, and extraargs=loglevel=7 shows them.
setenv extraargs
# Not ${scriptaddr}: this script is running from there
setenv env_addr 0x09000000
if load ${devtype} ${devnum}:${distro_bootpart} ${env_addr} sbc.env; then
	env import -t -r ${env_addr} ${filesize}
fi
part uuid ${devtype} ${devnum}:2 rootuuid
setenv bootargs "root=PARTUUID=${rootuuid} rootfstype=squashfs ro rootwait console=tty1 console=ttyFIQ0,1500000 consoleblank=0 vt.global_cursor_default=0 loglevel=4 cgroup_enable=memory ${extraargs}"
load ${devtype} ${devnum}:${distro_bootpart} ${kernel_addr_r} Image
load ${devtype} ${devnum}:${distro_bootpart} ${fdt_addr_r} rk3528-rock-2f.dtb
fdt addr ${fdt_addr_r}
fdt resize 65536
booti ${kernel_addr_r} - ${fdt_addr_r}
