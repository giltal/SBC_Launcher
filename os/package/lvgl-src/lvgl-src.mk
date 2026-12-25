################################################################################
#
# lvgl-src: only downloaded, checked and unpacked. sbc-launcher compiles it with core/lv_conf.h.
#
################################################################################

LVGL_SRC_VERSION = 9.6.1
LVGL_SRC_SOURCE = lvgl-$(LVGL_SRC_VERSION).tar.gz
LVGL_SRC_SITE = $(call github,lvgl,lvgl,v$(LVGL_SRC_VERSION))
LVGL_SRC_LICENSE = MIT
LVGL_SRC_LICENSE_FILES = LICENCE.txt
LVGL_SRC_EXCLUDES = */tests/* */examples/* */demos/* */docs/*
LVGL_SRC_INSTALL_TARGET = NO

$(eval $(generic-package))
