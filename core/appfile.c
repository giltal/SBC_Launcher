/* What lx-scan and lx-store both read out of files that anybody may have made: an app's manifest, and icons. */
#include "scan.h"
#include "appfile.h"
#include <elf.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The record PAPP_MANIFEST put into its own section */
bool app_manifest(const char *path, papp_manifest_t *m)
{
	FILE *f = fopen(path, "rb"); Elf64_Ehdr h; Elf64_Shdr n, x; char name[32]; bool ok = false;
	if (!f) return false;
	if (fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.e_ident, ELFMAG, SELFMAG) && h.e_ident[EI_CLASS] == ELFCLASS64 && h.e_shentsize == sizeof n && h.e_shstrndx < h.e_shnum
	    && !fseek(f, h.e_shoff + (long)h.e_shstrndx * sizeof n, SEEK_SET) && fread(&n, sizeof n, 1, f) == 1)
		for (int i = 0; i < h.e_shnum && !ok; i++) {
			memset(name, 0, sizeof name);
			if (fseek(f, h.e_shoff + (long)i * sizeof x, SEEK_SET) || fread(&x, sizeof x, 1, f) != 1) break;
			if (fseek(f, n.sh_offset + x.sh_name, SEEK_SET) || !fread(name, 1, sizeof name - 1, f) || strcmp(name, ".papp_manifest")) continue;
			ok = !fseek(f, x.sh_offset, SEEK_SET) && fread(m, sizeof *m, 1, f) == 1 && m->magic == PAPP_MANIFEST_MAGIC;
			break;
		}
	fclose(f);
	return ok;
}

/* Any PNG, made to fit the square, with round corners */
bool icon_read(const void *png, size_t n, uint32_t *out)
{
	png_image im = { .version = PNG_IMAGE_VERSION };
	if (!png_image_begin_read_from_memory(&im, png, n)) return false;
	im.format = PNG_FORMAT_BGRA;                          /* bytes B G R A = 0xAARRGGBB */
	uint32_t *px = im.width && im.height && im.width <= 1024 && im.height <= 1024 ? malloc(PNG_IMAGE_SIZE(im)) : NULL;
	if (!px || !png_image_finish_read(&im, NULL, px, 0, NULL)) { png_image_free(&im); free(px); return false; }
	int W = im.width, H = im.height, big = W > H ? W : H, w = W * SCAN_ICON / big, h = H * SCAN_ICON / big, x0 = (SCAN_ICON - w) / 2, y0 = (SCAN_ICON - h) / 2;
	memset(out, 0, SCAN_ICON * SCAN_ICON * 4);
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		/* the average of the area it covers, in 1/16 of a source pixel */
		int ax = x * W * 16 / w, bx = (x + 1) * W * 16 / w, ay = y * H * 16 / h, by = (y + 1) * H * 16 / h; uint64_t c[4] = { 0 }, all = 0;
		if (bx <= ax) bx = ax + 1;
		if (by <= ay) by = ay + 1;
		for (int v = ay / 16; v * 16 < by && v < H; v++) for (int u = ax / 16; u * 16 < bx && u < W; u++) {
			int cw = ((u + 1) * 16 < bx ? (u + 1) * 16 : bx) - (u * 16 > ax ? u * 16 : ax), ch = ((v + 1) * 16 < by ? (v + 1) * 16 : by) - (v * 16 > ay ? v * 16 : ay);
			uint32_t q = px[(size_t)v * W + u], a = q >> 24; uint64_t k = (uint64_t)cw * ch;
			all += k; c[3] += k * a; for (int i = 0; i < 3; i++) c[i] += k * a * (q >> i * 8 & 255);
		}
		uint32_t o = c[3] ? (uint32_t)(c[3] / all) << 24 : 0;
		for (int i = 0; i < 3 && c[3]; i++) o |= (uint32_t)(c[i] / c[3]) << i * 8;
		out[(y0 + y) * SCAN_ICON + x0 + x] = o;
	}
	const int R = SCAN_ICON / 5;
	for (int y = 0; y < R; y++) for (int x = 0; x < R; x++) {
		int in = 0;                                    /* of 16 points */
		for (int k = 0; k < 16; k++) { int dx = R * 8 - (x * 8 + 1 + k % 4 * 2), dy = R * 8 - (y * 8 + 1 + k / 4 * 2); in += dx * dx + dy * dy <= R * R * 64; }
		uint32_t *q[4] = { &out[y * SCAN_ICON + x], &out[y * SCAN_ICON + SCAN_ICON - 1 - x], &out[(SCAN_ICON - 1 - y) * SCAN_ICON + x], &out[(SCAN_ICON - 1 - y) * SCAN_ICON + SCAN_ICON - 1 - x] };
		for (int k = 0; k < 4; k++) *q[k] = (*q[k] & 0xFFFFFF) | (*q[k] >> 24) * in / 16 << 24;
	}
	free(px);
	return true;
}
