################################################################################
#
# sbc-launcher: this repository. os/build.sh always builds it again.
#
################################################################################

SBC_LAUNCHER_VERSION = local
SBC_LAUNCHER_SITE = $(BR2_EXTERNAL_SBCL_PATH)/..
SBC_LAUNCHER_SITE_METHOD = local
SBC_LAUNCHER_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS = --exclude=/os --exclude=/build --exclude=/docs
SBC_LAUNCHER_LICENSE = MIT
SBC_LAUNCHER_DEPENDENCIES = host-pkgconf libdrm alsa-lib libpng jpeg dbus libegl libgbm libcurl openssl lvgl-src
SBC_LAUNCHER_CONF_OPTS = -DLX_KMS=ON -DLVGL_DIR=$(LVGL_SRC_DIR) -DLX_BOARD=$(call qstrip,$(BR2_PACKAGE_SBC_LAUNCHER_BOARD))

$(eval $(cmake-package))
