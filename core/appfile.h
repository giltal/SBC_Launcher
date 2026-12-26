#pragma once
#include "papp_abi_sbc.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
bool app_manifest(const char *path, papp_manifest_t *m);
bool icon_read(const void *png, size_t n, uint32_t *out);      /* SCAN_ICON x SCAN_ICON, ARGB; false: nothing was changed, or not a picture */
