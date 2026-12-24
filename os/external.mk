# Our packages. lx-core, lx-run and gl4es are added here as they are written.
include $(sort $(wildcard $(BR2_EXTERNAL_SBCL_PATH)/package/*/*.mk))
