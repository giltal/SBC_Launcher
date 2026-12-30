/* A small LCD on a serial bus is a DRM card of its own, and always "connected". It is for lx-panel: never the launcher's screen, also not while the TV is off. */
#pragma once
#include <stdbool.h>
#include <string.h>
#define PANEL_DRIVER "panel-mipi-dbi"
/* driver: the DRM driver's name; connector: DRM_MODE_CONNECTOR_*, 19 = SPI */
static inline bool panel_not_tv(const char *driver, unsigned connector) { return connector == 19 || (driver && !strcmp(driver, PANEL_DRIVER)); }
