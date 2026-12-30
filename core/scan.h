/* What lx-scan tells lx-core about the apps on the card: a file of these records, folders and apps mixed.
 * The first one is not an app: it holds the picture of the Store's tile (store = 1). */
#pragma once
#include <stdint.h>
enum { SCAN_ICON = 112, SCAN_MAX = 400 };
typedef struct {
	char path[224];                      /* the .papp, or the directory of a folder */
	char name[32], id[32], version[16];
	char parent[40];                     /* the folder it is in; "" = main page */
	uint8_t folder, hidden, has_icon, store, done;      /* done: 1, written last */
	uint32_t icon[SCAN_ICON * SCAN_ICON];        /* ARGB, not premultiplied */
} scan_app_t;

/* lx-scan --cover: this, then w * h pixels, 0xFFRRGGBB */
enum { COVER_MAGIC = 0x3152564C, COVER_MAX = 1024 };
typedef struct { uint32_t magic, w, h; } cover_t;
