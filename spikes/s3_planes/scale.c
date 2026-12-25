/* Asks the display driver, without showing anything, which scale factors each plane accepts on a 1920x1080 picture. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
static int fd;
static uint32_t prop(uint32_t o, const char *n, uint64_t *v)
{
	drmModeObjectProperties *p = drmModeObjectGetProperties(fd, o, DRM_MODE_OBJECT_PLANE); uint32_t id = 0;
	for (uint32_t i = 0; p && i < p->count_props; i++) {
		drmModePropertyRes *r = drmModeGetProperty(fd, p->props[i]);
		if (r && !strcmp(r->name, n)) { id = r->prop_id; if (v) *v = p->prop_values[i]; }
		drmModeFreeProperty(r);
	}
	return id;
}
int main(void)
{
	fd = open("/dev/dri/card0", O_RDWR);
	if (drmSetMaster(fd) && !drmIsMaster(fd)) return puts("no display rights"), 1;
	drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1); drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
	drmModeRes *res = drmModeGetResources(fd); drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	static const struct { uint32_t w, h, dw, dh; } t[] = { {640,480,1440,1080}, {320,240,1440,1080}, {240,135,1920,1080}, {236,133,1920,1080},
		{160,102,1694,1080}, {160,102,1280,816}, {1280,720,1920,1080}, {1920,1080,960,540}, {1920,1080,240,135} };
	static const struct { uint32_t f; int bpp; } fm[] = { {DRM_FORMAT_RGB565,16}, {DRM_FORMAT_XRGB8888,32}, {DRM_FORMAT_ARGB8888,32} };
	for (uint32_t i = 0; i < pr->count_planes; i++) for (unsigned f = 0; f < 3; f++) {
		uint32_t pl = pr->planes[i]; uint64_t name = 0; prop(pl, "NAME", &name);
		printf("plane %u name bit %llx %.4s:", pl, (unsigned long long)name, (const char *)&fm[f].f);
		for (unsigned k = 0; k < sizeof t / sizeof *t; k++) {
			uint32_t h, st[4] = {0}, hs[4] = {0}, of[4] = {0}, fb = 0; uint64_t size;
			drmModeCreateDumbBuffer(fd, t[k].w, t[k].h, fm[f].bpp, 0, &h, st, &size); hs[0] = h;
			int e = drmModeAddFB2(fd, t[k].w, t[k].h, fm[f].f, hs, st, of, &fb, 0) ? errno : 0;
			if (!e) {
				drmModeAtomicReq *q = drmModeAtomicAlloc();
				struct { const char *n; uint64_t v; } s[] = { {"FB_ID",fb}, {"CRTC_ID",res->crtcs[0]}, {"SRC_X",0}, {"SRC_Y",0}, {"SRC_W",(uint64_t)t[k].w<<16},
					{"SRC_H",(uint64_t)t[k].h<<16}, {"CRTC_X",0}, {"CRTC_Y",0}, {"CRTC_W",t[k].dw}, {"CRTC_H",t[k].dh} };
				for (unsigned j = 0; j < 10; j++) drmModeAtomicAddProperty(q, pl, prop(pl, s[j].n, 0), s[j].v);
				e = drmModeAtomicCommit(fd, q, DRM_MODE_ATOMIC_TEST_ONLY, 0) ? errno : 0;
				drmModeAtomicFree(q); drmModeRmFB(fd, fb);
			}
			drmModeDestroyDumbBuffer(fd, h);
			printf("  %ux%u>%ux%u %s", t[k].w, t[k].h, t[k].dw, t[k].dh, e ? strerror(e) : "ok");
		}
		puts("");
	}
	return 0;
}
