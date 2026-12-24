################################################################################
#
# uboot-rock2f
#
# Radxa's branch next-dev-v2024.10 is based on U-Boot 2017.09. Buildroot's own
# U-Boot package cannot make the first-stage image (memory set-up + SPL) that it
# needs, so it is built here the way Armbian does.
#
################################################################################

UBOOT_ROCK2F_VERSION = 39cd993e5d6296635438e84f4576b3a9bf76f86e
UBOOT_ROCK2F_SITE = $(call github,radxa,u-boot,$(UBOOT_ROCK2F_VERSION))
UBOOT_ROCK2F_LICENSE = GPL-2.0+, PROPRIETARY (Rockchip firmware)
UBOOT_ROCK2F_LICENSE_FILES = Licenses/gpl-2.0.txt
UBOOT_ROCK2F_INSTALL_TARGET = NO
UBOOT_ROCK2F_INSTALL_IMAGES = YES
UBOOT_ROCK2F_DEPENDENCIES = host-bison host-flex host-openssl host-pkgconf

UBOOT_ROCK2F_RKBIN = https://raw.githubusercontent.com/armbian/rkbin/4c487a6693403c13d852281edd6a4b883185bebc/rk35
UBOOT_ROCK2F_DDR = rk3528_ddr_1056MHz_v1.14.bin
UBOOT_ROCK2F_BL31 = rk3528_bl31_v1.21.elf
UBOOT_ROCK2F_EXTRA_DOWNLOADS = \
	$(UBOOT_ROCK2F_RKBIN)/$(UBOOT_ROCK2F_DDR) \
	$(UBOOT_ROCK2F_RKBIN)/$(UBOOT_ROCK2F_BL31)

UBOOT_ROCK2F_MAKE_OPTS = \
	ARCH=arm \
	CROSS_COMPILE="$(TARGET_CROSS)" \
	HOSTCC="$(HOSTCC) $(HOST_CFLAGS) $(HOST_LDFLAGS)" \
	KCFLAGS="-w -Wno-error" \
	BL31=$(UBOOT_ROCK2F_DL_DIR)/$(UBOOT_ROCK2F_BL31)

define UBOOT_ROCK2F_CONFIGURE_CMDS
	$(TARGET_CONFIGURE_OPTS) $(MAKE1) -C $(@D) $(UBOOT_ROCK2F_MAKE_OPTS) rock-2-rk3528_defconfig
endef

# The tree is not safe to build with one parallel make for all targets, so u-boot.itb comes last.
define UBOOT_ROCK2F_BUILD_CMDS
	$(TARGET_CONFIGURE_OPTS) $(MAKE) -C $(@D) $(UBOOT_ROCK2F_MAKE_OPTS) spl/u-boot-spl.bin u-boot.dtb
	$(TARGET_CONFIGURE_OPTS) $(MAKE1) -C $(@D) $(UBOOT_ROCK2F_MAKE_OPTS) u-boot.itb
	cd $(@D) && tools/mkimage -n rk3528 -T rksd \
		-d $(UBOOT_ROCK2F_DL_DIR)/$(UBOOT_ROCK2F_DDR):spl/u-boot-spl.bin idbloader.img
endef

define UBOOT_ROCK2F_INSTALL_IMAGES_CMDS
	$(INSTALL) -D -m 0644 $(@D)/idbloader.img $(BINARIES_DIR)/idbloader.img
	$(INSTALL) -D -m 0644 $(@D)/u-boot.itb $(BINARIES_DIR)/u-boot.itb
endef

$(eval $(generic-package))
