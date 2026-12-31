/* core/kms.c on displays that are only made up: which planes it takes, and that a commit with a menu holds nothing the kernel would refuse.
 * cc -Itests/host/hwfake -Icore -Iabi tests/host/kms_test.c -o kms && ./kms */
#include "../../core/kms.c"
#include <stdarg.h>
profile_t g_profile; int g_disp_w, g_disp_h; static int bad, refused; static char why[80];
#define CHECK(what, ok) do { bool o_ = ok; printf("%s %s%s%s\n", o_ ? "PASS" : "FAIL", what, o_ || !*why ? "" : ": ", o_ ? "" : why); bad += !o_; } while (0)
void logf_(const char *f, ...) { va_list a; va_start(a, f); printf("  "); vprintf(f, a); va_end(a); putchar('\n'); }
void display_flipped(int64_t t) { (void)t; }
/* a display: CRTC 1, connector 2, a plane below (10) and one above (20). Properties: the same 11 for both, then type and zpos, which each plane has of its own */
static const char *const names_[] = { "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "IN_FENCE_FD", "MODE_ID", "ACTIVE", "type" };
static struct { uint32_t flags; uint64_t lo, hi; } z[2]; static uint64_t is[40][32];      /* the value of a property of an object, once committed */
struct req { int n; struct { uint32_t o, p; uint64_t v; } a[64]; };
static uint32_t one = 1, two = 2, three = 3, planes[] = { 10, 20 }, argb = DRM_FORMAT_ARGB8888; static drmModeModeInfo mode_ = { 1920, 1080, 60, 0, 8 };
drmVersionPtr drmGetVersion(int f) { (void)f; static drmVersion v = { "made-up" }; return &v; } void drmFreeVersion(drmVersionPtr v) { (void)v; }
int drmIsMaster(int f) { (void)f; return 1; } int drmSetMaster(int f) { (void)f; return 0; } int drmSetClientCap(int f, uint64_t c, uint64_t v) { (void)f; (void)c; (void)v; return 0; } int drmHandleEvent(int f, drmEventContext *e) { (void)f; (void)e; return 0; }
int drmPrimeFDToHandle(int f, int d, uint32_t *h) { (void)f; (void)d; (void)h; return -1; } int drmCloseBufferHandle(int f, uint32_t h) { (void)f; (void)h; return 0; }
drmModeRes *drmModeGetResources(int f) { (void)f; static drmModeRes r = { 1, 1, &one, &two }; return &r; } void drmModeFreeResources(drmModeRes *r) { (void)r; }
drmModeConnector *drmModeGetConnector(int f, uint32_t i) { (void)f; (void)i; static drmModeConnector c = { 2, 11, DRM_MODE_CONNECTED, 1, 1, &mode_, &three }; return &c; } drmModeConnector *drmModeGetConnectorCurrent(int f, uint32_t i) { return drmModeGetConnector(f, i); } void drmModeFreeConnector(drmModeConnector *c) { (void)c; }
drmModeEncoder *drmModeGetEncoder(int f, uint32_t i) { (void)f; (void)i; static drmModeEncoder e = { 1 }; return &e; } void drmModeFreeEncoder(drmModeEncoder *e) { (void)e; }
drmModePlaneRes *drmModeGetPlaneResources(int f) { (void)f; static drmModePlaneRes r = { 2, planes }; return &r; } void drmModeFreePlaneResources(drmModePlaneRes *r) { (void)r; }
drmModePlane *drmModeGetPlane(int f, uint32_t i) { (void)f; drmModePlane *p = calloc(1, sizeof *p); *p = (drmModePlane){ 1, &argb, i, 1 }; return p; } void drmModeFreePlane(drmModePlane *p) { free(p); }
drmModeObjectProperties *drmModeObjectGetProperties(int f, uint32_t o, uint32_t t)
{
	(void)f; (void)t; static drmModeObjectProperties p; static uint32_t id[16]; static uint64_t v[16]; p = (drmModeObjectProperties){ 0, id, v };
	for (uint32_t i = 0; i < 14; i++) { v[p.count_props] = i == 13 ? o == 10 : is[o][i]; id[p.count_props++] = 100 + i; }
	if (o >= 10 && z[o / 20].hi != 99) { v[p.count_props] = is[o][20]; id[p.count_props++] = 120 + o / 20; } return &p;
}
void drmModeFreeObjectProperties(drmModeObjectProperties *p) { (void)p; }
drmModePropertyRes *drmModeGetProperty(int f, uint32_t i)
{
	(void)f; drmModePropertyRes *r = calloc(1, sizeof *r); r->prop_id = i; r->values = calloc(2, 8);
	if (i < 120) strcpy(r->name, names_[i - 100]); else { strcpy(r->name, "zpos"); r->flags = DRM_MODE_PROP_RANGE | z[i - 120].flags; r->count_values = 2; r->values[0] = z[i - 120].lo; r->values[1] = z[i - 120].hi; }
	return r;
}
void drmModeFreeProperty(drmModePropertyRes *r) { if (r) { free(r->values); free(r); } }
drmModeAtomicReq *drmModeAtomicAlloc(void) { return calloc(1, sizeof(drmModeAtomicReq)); } void drmModeAtomicFree(drmModeAtomicReq *q) { free(q); }
int drmModeAtomicAddProperty(drmModeAtomicReq *q, uint32_t o, uint32_t p, uint64_t v) { q->a[q->n].o = o; q->a[q->n].p = p; q->a[q->n++].v = v; return q->n; }
int drmModeAtomicCommit(int f, drmModeAtomicReq *q, uint32_t fl, void *u)      /* as the kernel: one wrong value, and nothing of it happens */
{
	(void)f; (void)fl; (void)u;
	for (int i = 0; i < q->n; i++) if (q->a[i].p >= 120) {
		int k = (int)q->a[i].p - 120; bool fix = z[k].flags & DRM_MODE_PROP_IMMUTABLE;
		if (fix || q->a[i].v < z[k].lo || q->a[i].v > z[k].hi) { snprintf(why, sizeof why, "zpos of plane %u: %s", q->a[i].o, fix ? "cannot be changed" : "out of its range"); refused++; errno = EINVAL; return -1; }
	}
	for (int i = 0; i < q->n; i++) is[q->a[i].o][q->a[i].p >= 120 ? 20 : q->a[i].p - 100] = q->a[i].v;
	return 0;
}
int drmModeCreatePropertyBlob(int f, const void *d, unsigned long n, uint32_t *id) { (void)f; (void)d; (void)n; *id = 7; return 0; }
int drmModeAddFB2(int f, uint32_t w, uint32_t h, uint32_t fmt, const uint32_t a[4], const uint32_t b[4], const uint32_t c[4], uint32_t *id, uint32_t fl) { (void)f; (void)w; (void)h; (void)fmt; (void)a; (void)b; (void)c; (void)fl; *id = 1; return 0; }
int drmModeRmFB(int f, uint32_t i) { (void)f; (void)i; return 0; } int drmModeCreateDumbBuffer(int f, uint32_t w, uint32_t h, uint32_t b, uint32_t fl, uint32_t *a, uint32_t *c, uint64_t *l) { (void)f; (void)w; (void)h; (void)b; (void)fl; (void)a; (void)c; (void)l; return -1; }
int drmModeMapDumbBuffer(int f, uint32_t h, uint64_t *o) { (void)f; (void)h; (void)o; return -1; }

static void display(const char *what, uint32_t f0, uint64_t lo0, uint64_t hi0, uint32_t f1, uint64_t lo1, uint64_t hi1, bool sorted)
{
	printf("%s\n", what); z[0].flags = f0; z[0].lo = lo0; z[0].hi = hi0; z[1].flags = f1; z[1].lo = lo1; z[1].hi = hi1;
	memset(is, 0, sizeof is); is[10][20] = lo0; is[20][20] = lo1; if (sorted) { is[10][20] = 0; is[20][20] = lo1; }
	plane = over = zp = zo = 0; mode_set = false; z_top = 5; why[0] = 0; refused = 0;
	/* what init() finds out, without /dev/dri */
	fd = 3; crtc = 1; conn = 2; plane = 10; over = 20; planes_props();
	fb_t home = { .w = 1280, .h = 720, .kms_fb = 50 }, menu = { .w = 1280, .h = 720, .kms_fb = 60 }; rect_t all = { 0, 0, 1920, 1080 }; g_disp_w = 1920; g_disp_h = 1080;
	CHECK("a picture alone", !commit(&home, all, -1, NULL) && is[10][0] == 50 && !is[20][0]);
	CHECK("a menu above it", !commit(&home, all, -1, &menu) && is[20][0] == 60 && is[20][8] == 1920 && is[20][20] > is[10][20]);
	CHECK("the picture changes below the menu", !commit(&home, all, -1, &menu) && is[20][0] == 60);
	CHECK("the menu goes", !commit(&home, all, -1, NULL) && !is[20][0] && is[10][0] == 50);
	CHECK("a menu in a part of the picture, and none refused", (menu.part = (rect_t){ 640, 0, 320, 180 }, !commit(&home, all, -1, &menu)) && is[20][6] == 960 && is[20][8] == 480 && !refused);
}
int main(void)
{
	display("Raspberry Pi 4: the lower plane's place is fixed", DRM_MODE_PROP_IMMUTABLE, 0, 0, 0, 1, 17, true);
	display("Rockchip: both can be moved", 0, 0, 7, 0, 0, 7, false);
	display("few planes: ends below 5", 0, 0, 3, 0, 0, 3, false);
	display("both fixed, already in order", DRM_MODE_PROP_IMMUTABLE, 0, 0, DRM_MODE_PROP_IMMUTABLE, 1, 1, true);
	printf(bad ? "%d failed\n" : "all passed\n", bad); return bad != 0;
}
