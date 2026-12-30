/* core/panel.h: which DRM card is the small LCD and which one the TV. The numbers are those of drm_mode.h */
#include "../../core/panel.h"
#include <stdio.h>
int main(void)
{
	bool ok = panel_not_tv("panel-mipi-dbi", 0) && panel_not_tv("panel-mipi-dbi", 19) && panel_not_tv(NULL, 19);
	static const char *const tv[] = { "vc4", "rockchip", "sun4i-drm", "sunxi-drm", "virtio_gpu", "" }; static const unsigned con[] = { 0, 11, 12, 10, 14, 7, 16, 17 };      /* HDMI A and B, DisplayPort, eDP, LVDS, DSI, DPI */
	for (int i = 0; i < 6; i++) for (int k = 0; k < 8; k++) ok &= !panel_not_tv(tv[i], con[k]) && !panel_not_tv(NULL, con[k]);
	return puts(ok ? "PASS the status LCD is never taken for the TV" : "FAIL the status LCD is taken for the TV"), !ok;
}
