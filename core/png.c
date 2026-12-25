/* A PNG without compression: no library needed, and any viewer opens it. */
#include "core.h"
#include <stdlib.h>

static uint32_t crc_t[256];
static uint32_t crc(uint32_t c, const uint8_t *p, size_t n) { while (n--) c = crc_t[(c ^ *p++) & 255] ^ c >> 8; return c; }
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *tag, const uint8_t *d, size_t n)
{
	uint8_t b[8]; be32(b, n); memcpy(b + 4, tag, 4); fwrite(b, 1, 8, f); fwrite(d, 1, n, f);
	be32(b, ~crc(crc(~0u, (const uint8_t *)tag, 4), d, n)); fwrite(b, 1, 4, f);
}

int png_write(const char *path, const uint32_t *px, int w, int h)
{
	for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; crc_t[i] = c; }
	size_t line = 1 + (size_t)w * 3, raw = line * h, blocks = (raw + 65534) / 65535, n = 0;
	uint8_t *r = malloc(raw), *z = malloc(raw + blocks * 5 + 6), hd[13] = { [8] = 8, [9] = 2 };
	FILE *f = r && z ? fopen(path, "wb") : NULL;
	if (!f) { free(r); free(z); return -1; }
	uint32_t a = 1, b = 0;
	for (int y = 0; y < h; y++) {
		uint8_t *q = r + y * line; *q++ = 0;
		for (int x = 0; x < w; x++) { uint32_t c = px[(size_t)y * w + x]; *q++ = c >> 16; *q++ = c >> 8; *q++ = c; }
	}
	for (size_t i = 0; i < raw; i++) { a = (a + r[i]) % 65521; b = (b + a) % 65521; }
	z[n++] = 0x78; z[n++] = 1;
	for (size_t o = 0; o < raw; o += 65535) {
		uint32_t l = raw - o < 65535 ? raw - o : 65535;
		z[n++] = o + l == raw; z[n++] = l; z[n++] = l >> 8; z[n++] = ~l; z[n++] = ~l >> 8; memcpy(z + n, r + o, l); n += l;
	}
	be32(z + n, b << 16 | a); n += 4;
	be32(hd, w); be32(hd + 4, h);
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f); chunk(f, "IHDR", hd, 13); chunk(f, "IDAT", z, n); chunk(f, "IEND", hd, 0);
	free(r); free(z);
	int bad = ferror(f);
	return fclose(f) || bad ? -1 : 0;
}
