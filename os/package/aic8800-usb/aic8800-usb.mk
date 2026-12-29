################################################################################
#
# aic8800-usb
#
################################################################################

AIC8800_USB_VERSION = d13d07963cd15d731e2895e8288a04cca6152ac9
AIC8800_USB_SITE = $(call github,radxa-pkg,aic8800,$(AIC8800_USB_VERSION))
AIC8800_USB_LICENSE = GPL-2.0 (driver), PROPRIETARY (firmware)
AIC8800_USB_DRV = src/USB/driver_fw/drivers
AIC8800_USB_MODULE_SUBDIRS = $(AIC8800_USB_DRV)/aic8800 $(AIC8800_USB_DRV)/aic_btusb

# Radxa keeps its fixes as a Debian patch series. Some sources and patches have DOS line ends
# and do not match each other, so both are converted first. Our own change comes after them.
define AIC8800_USB_APPLY_DEBIAN_SERIES
	cd $(@D) && find src debian/patches -type f \
		\( -name '*.c' -o -name '*.h' -o -name Makefile -o -name '*.patch' -o -name series \) \
		-exec sed -i 's/\r$$//' {} +
	cd $(@D) && while read -r p; do \
		[ -n "$$p" ] || continue; \
		patch -p1 -s --no-backup-if-mismatch < debian/patches/$$p || exit 1; \
	done < debian/patches/series
	cd $(@D) && patch -p1 -s --no-backup-if-mismatch < $(AIC8800_USB_PKGDIR)/after/espnow.patch
endef
AIC8800_USB_POST_PATCH_HOOKS += AIC8800_USB_APPLY_DEBIAN_SERIES

define AIC8800_USB_INSTALL_TARGET_CMDS
	mkdir -p $(TARGET_DIR)/lib/firmware/aic8800_fw/USB
	cp -r $(@D)/src/USB/driver_fw/fw/. $(TARGET_DIR)/lib/firmware/aic8800_fw/USB/
endef

$(eval $(kernel-module))
$(eval $(generic-package))
