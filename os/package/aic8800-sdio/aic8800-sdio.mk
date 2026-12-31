################################################################################
#
# aic8800-sdio: the same sources as aic8800-usb, another driver in them
#
################################################################################

AIC8800_SDIO_VERSION = d13d07963cd15d731e2895e8288a04cca6152ac9
AIC8800_SDIO_SITE = $(call github,radxa-pkg,aic8800,$(AIC8800_SDIO_VERSION))
AIC8800_SDIO_SOURCE = aic8800-usb-$(AIC8800_SDIO_VERSION).tar.gz
AIC8800_SDIO_DL_SUBDIR = aic8800-usb
AIC8800_SDIO_LICENSE = GPL-2.0
AIC8800_SDIO_MODULE_SUBDIRS = src/SDIO/driver_fw/driver/aic8800
# Where the driver looks for the chip's firmware is compiled in; it adds the chip's name to it: /lib/firmware/aic8800D80
AIC8800_SDIO_MODULE_MAKE_OPTS = CONFIG_AIC_FW_PATH=/lib/firmware
# The kernel has Allwinner's drivers, but this slot is run by the normal one, which switches the chip on itself
AIC8800_SDIO_MODULE_MAKE_OPTS += CONFIG_AW_BSP=n

define AIC8800_SDIO_APPLY_DEBIAN_SERIES
	cd $(@D) && find src debian/patches -type f \
		\( -name '*.c' -o -name '*.h' -o -name Makefile -o -name '*.patch' -o -name series \) \
		-exec sed -i 's/\r$$//' {} +
	cd $(@D) && while read -r p; do \
		[ -n "$$p" ] || continue; \
		patch -p1 -s --no-backup-if-mismatch < debian/patches/$$p || exit 1; \
	done < debian/patches/series
	cd $(@D) && patch -p1 -s --no-backup-if-mismatch < $(AIC8800_SDIO_PKGDIR)/after/espnow.patch
endef
AIC8800_SDIO_POST_PATCH_HOOKS += AIC8800_SDIO_APPLY_DEBIAN_SERIES

$(eval $(kernel-module))
$(eval $(generic-package))
