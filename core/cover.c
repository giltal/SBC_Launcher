/* A game's cover for the file picker: a JPEG or PNG, read and made to fit. Part of lx-scan, so without rights: anybody may have put it on the card. */
#include "scan.h"
#include "appfile.h"
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jpeglib.h>

enum { MAX_SIDE = 4096, MAX_FILE = 16 << 20 };
typedef struct { struct jpeg_error_mgr m; jmp_buf out; } err_t;
static void fail(j_common_ptr c) { longjmp(((err_t *)c->err)->out, 1); }
static void quiet(j_common_ptr c, int l) { (void)c; (void)l; }

/* B G R bytes, w x h. want_*: it may come smaller than it is, but not smaller than this */
static uint8_t *jpeg_px(const uint8_t *b, size_t n, int *w, int *h, int want_w, int want_h)
{
	struct jpeg_decompress_struct c; err_t e; uint8_t *volatile px = NULL;
	c.err = jpeg_std_error(&e.m); e.m.error_exit = fail; e.m.emit_message = quiet;
	if (setjmp(e.out)) { jpeg_destroy_decompress(&c); free(px); return NULL; }
	jpeg_create_decompress(&c); jpeg_mem_src(&c, (unsigned char *)b, n); jpeg_read_header(&c, TRUE);
	if (c.image_width > MAX_SIDE || c.image_height > MAX_SIDE) longjmp(e.out, 1);
	c.out_color_space = JCS_RGB; c.scale_num = 1; c.scale_denom = 1;
	while (c.scale_denom < 8 && ((int)c.image_width / (int)(c.scale_denom * 2) >= want_w || (int)c.image_height / (int)(c.scale_denom * 2) >= want_h)) c.scale_denom *= 2;
	jpeg_start_decompress(&c); size_t row = (size_t)c.output_width * 3;
	if (c.output_components != 3 || !(px = malloc(row * c.output_height))) longjmp(e.out, 1);
	while (c.output_scanline < c.output_height) { JSAMPROW r = px + row * c.output_scanline; jpeg_read_scanlines(&c, &r, 1); for (int i = 0; i < (int)row; i += 3) { uint8_t t = r[i]; r[i] = r[i + 2]; r[i + 2] = t; } }
	*w = c.output_width; *h = c.output_height; jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c);
	return px;
}
static uint8_t *png_px(const uint8_t *b, size_t n, int *w, int *h)
{
	png_image im = { .version = PNG_IMAGE_VERSION }; png_color black = { 0, 0, 0 };
	if (!png_image_begin_read_from_memory(&im, b, n)) return NULL;
	im.format = PNG_FORMAT_BGR;
	uint8_t *px = im.width && im.height && im.width <= MAX_SIDE && im.height <= MAX_SIDE ? malloc(PNG_IMAGE_SIZE(im)) : NULL;
	if (!px || !png_image_finish_read(&im, &black, px, 0, NULL)) { png_image_free(&im); free(px); return NULL; }
	*w = im.width; *h = im.height; return px;
}
static uint8_t *load(const char *base, const char *ext, size_t *n)
{
	char p[600]; if (snprintf(p, sizeof p, "%s%s", base, ext) >= (int)sizeof p) return NULL;
	FILE *f = fopen(p, "rb"); uint8_t *b = f ? malloc(MAX_FILE) : NULL; *n = b ? fread(b, 1, MAX_FILE, f) : 0; if (f) fclose(f);
	if (*n < 8 || *n == MAX_FILE) { free(b); return NULL; }
	return b;
}

/* base: the path without .jpg, .jpeg or .png. The picture fits into bw x bh and is never made larger. 0: written to standard output */
int cover(const char *base, int bw, int bh)
{
	static const char *const ext[] = { ".jpg", ".png", ".jpeg" }; int W = 0, H = 0; uint8_t *px = NULL;
	if (bw < 1 || bh < 1 || bw > COVER_MAX || bh > COVER_MAX) return 2;
	for (int i = 0; i < 3 && !px; i++) {               /* what is inside counts, not the name */
		size_t n; uint8_t *b = load(base, ext[i], &n); if (!b) continue;
		px = b[0] == 0xFF && b[1] == 0xD8 ? jpeg_px(b, n, &W, &H, bw, bh) : png_px(b, n, &W, &H); free(b);
	}
	if (!px) return 3;
	int w = W, h = H;
	if (w > bw || h > bh) { if ((int64_t)W * bh > (int64_t)H * bw) { w = bw; h = (int64_t)H * bw / W; } else { h = bh; w = (int64_t)W * bh / H; } }
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	cover_t t = { COVER_MAGIC, (uint32_t)w, (uint32_t)h }; uint32_t *o = malloc((size_t)w * h * 4); if (!o) return 1;
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		/* the average of the area it covers, in 1/16 of a source pixel */
		int ax = x * W * 16 / w, bx = (x + 1) * W * 16 / w, ay = y * H * 16 / h, by = (y + 1) * H * 16 / h; uint32_t c[3] = { 0 }, all = 0;
		for (int v = ay / 16; v * 16 < by && v < H; v++) for (int u = ax / 16; u * 16 < bx && u < W; u++) {
			int cw = ((u + 1) * 16 < bx ? (u + 1) * 16 : bx) - (u * 16 > ax ? u * 16 : ax), ch = ((v + 1) * 16 < by ? (v + 1) * 16 : by) - (v * 16 > ay ? v * 16 : ay);
			const uint8_t *q = px + ((size_t)v * W + u) * 3; uint32_t k = (uint32_t)cw * ch; all += k; for (int i = 0; i < 3; i++) c[i] += k * q[i];
		}
		o[(size_t)y * w + x] = 0xFF000000u | c[2] / all << 16 | c[1] / all << 8 | c[0] / all;
	}
	bool ok = fwrite(&t, sizeof t, 1, stdout) == 1 && fwrite(o, (size_t)w * h * 4, 1, stdout) == 1 && !fflush(stdout);
	free(o); free(px); return !ok;
}
