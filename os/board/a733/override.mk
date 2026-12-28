# The kernel and Mesa come from the trees that sources.sh prepares. Buildroot does not patch such a tree: the script does.
A733_SRC = $(BR2_EXTERNAL_SBCL_PATH)/output/a733-src
LINUX_OVERRIDE_SRCDIR = $(A733_SRC)/linux
MESA3D_OVERRIDE_SRCDIR = $(A733_SRC)/mesa
HOST_MESA3D_OVERRIDE_SRCDIR = $(A733_SRC)/mesa
# Mesa 26.3 needs this tool too for the PowerVR driver; Buildroot installs only pco_clc
define HOST_MESA3D_INSTALL_PDSC_PRECOMP
	$(INSTALL) -D -m 0755 $(@D)/buildroot-build/src/imagination/pdsc/pdsc_precomp $(HOST_DIR)/bin/pdsc_precomp
endef
HOST_MESA3D_POST_INSTALL_HOOKS += HOST_MESA3D_INSTALL_PDSC_PRECOMP
