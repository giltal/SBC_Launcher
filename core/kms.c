/* The real display: DRM atomic commits. The plane scales; nothing is copied. */
#include "core.h"
#include "panel.h"
#include <drm_fourcc.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static int fd = -1;
static char node[32];
static uint32_t conn, crtc, plane, over, mode_blob;
static bool mode_set;
enum { P_FB, P_CRTC, P_SX, P_SY, P_SW, P_SH, P_X, P_Y, P_W, P_H, P_FENCE, P_N };
static uint64_t z_top = 5;
static uint32_t pp[P_N], op[P_N], zp, zo;                   /* properties of the app's plane and of the menu's */

static uint32_t prop(uint32_t obj, uint32_t type, const char *name, uint64_t *val)
{
	drmModeObjectProperties *p = drmModeObjectGetProperties(fd, obj, type);
	uint32_t id = 0;
	for (uint32_t i = 0; p && i < p->count_props && !id; i++) {
		drmModePropertyRes *r = drmModeGetProperty(fd, p->props[i]);
		if (r && !strcmp(r->name, name)) { id = r->prop_id; if (val) *val = p->prop_values[i]; }
		drmModeFreeProperty(r);
	}
	drmModeFreeObjectProperties(p);
	return id;
}
/* The plane's place in the pile, 0 if the chip does not let it be changed: a Raspberry Pi's lowest one. One such value in it, and the whole commit is refused */
static uint32_t zpos(uint32_t id)
{
	uint32_t pid = prop(id, DRM_MODE_OBJECT_PLANE, "zpos", NULL); drmModePropertyRes *r = pid ? drmModeGetProperty(fd, pid) : NULL;
	if (!r || r->flags & DRM_MODE_PROP_IMMUTABLE) pid = 0;
	drmModeFreeProperty(r); return pid;
}
static bool plane_named(uint32_t id, const char *want)          /* "Esmart0" fits the plane "Esmart0-win0" */
{
	uint64_t v; uint32_t pid = *want ? prop(id, DRM_MODE_OBJECT_PLANE, "NAME", &v) : 0; bool hit = false;
	drmModePropertyRes *r = pid ? drmModeGetProperty(fd, pid) : NULL;
	size_t n = strlen(want);
	for (int i = 0; r && i < r->count_enums; i++) {
		const char *s = r->enums[i].name;
		bool named = !strncmp(s, want, n) && (!s[n] || s[n] == '-');
		if (named && (r->flags & DRM_MODE_PROP_BITMASK ? v >> r->enums[i].value & 1 : v == r->enums[i].value)) hit = true;
	}
	drmModeFreeProperty(r);
	return hit;
}

static int open_display(drmModeRes **res, drmModeConnector **con)
{
	for (int i = 0; i < 8; i++) {
		snprintf(node, sizeof node, "/dev/dri/card%d", i);
		fd = open(node, O_RDWR | O_CLOEXEC | O_NONBLOCK);
		if (fd < 0) continue;
		drmVersionPtr v = drmGetVersion(fd); bool small = v && panel_not_tv(v->name, 0); drmFreeVersion(v);
		*res = small ? NULL : drmModeGetResources(fd);
		for (int k = 0; *res && k < (*res)->count_connectors; k++) {
			drmModeConnector *c = drmModeGetConnectorCurrent(fd, (*res)->connectors[k]);
			if (c && c->connection == DRM_MODE_UNKNOWNCONNECTION) { drmModeFreeConnector(c); c = drmModeGetConnector(fd, (*res)->connectors[k]); }
			if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes && !panel_not_tv(NULL, c->connector_type)) { *con = c; return 0; }
			drmModeFreeConnector(c);
		}
		drmModeFreeResources(*res); close(fd); fd = -1;
	}
	return -1;
}

/* what a commit sets on the two planes; a menu plane that lacks something is not used */
static int planes_props(void)
{
	static const char *names[P_N] = { "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "IN_FENCE_FD" };
	for (int i = 0; i < P_N; i++) if (!(pp[i] = prop(plane, DRM_MODE_OBJECT_PLANE, names[i], NULL)) && i != P_FENCE) { logf_("plane %u has no %s", plane, names[i]); return -1; }
	for (int i = 0; over && i < P_FENCE; i++) if (!(op[i] = prop(over, DRM_MODE_OBJECT_PLANE, names[i], NULL))) over = 0;
	zp = zpos(plane); zo = over ? zpos(over) : 0;
	drmModePropertyRes *zr = zo ? drmModeGetProperty(fd, zo) : NULL;       /* a chip with few planes ends below 5 */
	if (zr && zr->flags & DRM_MODE_PROP_RANGE && zr->count_values > 1 && zr->values[1] < z_top) z_top = zr->values[1];
	drmModeFreeProperty(zr);
	return 0;
}

static int init(int *w, int *h, int *hz)
{
	drmModeRes *res = NULL; drmModeConnector *c = NULL;
	if (open_display(&res, &c)) { return -2; }
	if (!drmIsMaster(fd) && drmSetMaster(fd)) { logf_("%s: another program has the display", node); return -1; }
	if (drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1)) { logf_("%s: no atomic commits", node); return -1; }
	int mw = 0, mh = 0, mr = 0; drmModeModeInfo *m = NULL;
	sscanf(g_profile.mode, "%dx%d@%d", &mw, &mh, &mr);
	for (int i = 0; i < c->count_modes; i++) {
		drmModeModeInfo *x = &c->modes[i];
		if (x->flags & DRM_MODE_FLAG_INTERLACE) continue;
		if (x->hdisplay == mw && x->vdisplay == mh && (int)x->vrefresh == mr) { m = x; break; }
		if (!m || (x->type & DRM_MODE_TYPE_PREFERRED && !(m->type & DRM_MODE_TYPE_PREFERRED))) m = x;
	}
	if (!m) { logf_("the monitor offers no usable mode"); return -1; }
	conn = c->connector_id;

	/* the plane from the profile, else any primary one, on a CRTC it and the connector can both use */
	uint32_t crtcs = 0;
	for (int i = 0; i < c->count_encoders; i++) { drmModeEncoder *e = drmModeGetEncoder(fd, c->encoders[i]); if (e) crtcs |= e->possible_crtcs; drmModeFreeEncoder(e); }
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd); int best = 0;
	for (uint32_t i = 0; pr && i < pr->count_planes; i++) {
		drmModePlane *p = drmModeGetPlane(fd, pr->planes[i]); uint64_t t = 99;
		uint32_t ok = p ? p->possible_crtcs & crtcs : 0;
		if (ok) prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "type", &t);
		int score = !ok ? 0 : plane_named(p->plane_id, g_profile.app_plane) ? 2 : t == DRM_PLANE_TYPE_PRIMARY ? 1 : 0;
		if (score > best) { best = score; plane = p->plane_id; crtc = res->crtcs[__builtin_ctz(ok)]; }
		drmModeFreePlane(p);
	}
	int obest = 0;                                         /* the menu's: the one from the profile, else any overlay */
	for (uint32_t i = 0; best && pr && i < pr->count_planes; i++) {
		drmModePlane *p = drmModeGetPlane(fd, pr->planes[i]); uint64_t t = 99; bool alpha = false; int ci = 0;
		while (res->crtcs[ci] != crtc) ci++;
		for (uint32_t k = 0; p && k < p->count_formats; k++) alpha |= p->formats[k] == DRM_FORMAT_ARGB8888;
		if (p && p->plane_id != plane && alpha && p->possible_crtcs >> ci & 1) {
			prop(p->plane_id, DRM_MODE_OBJECT_PLANE, "type", &t);
			int score = plane_named(p->plane_id, g_profile.menu_plane) ? 2 : t == DRM_PLANE_TYPE_OVERLAY ? 1 : 0;
			if (score > obest) { obest = score; over = p->plane_id; }
		}
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pr);
	if (!best) { logf_("no plane for the app's picture"); return -1; }
	if (best < 2 && *g_profile.app_plane) logf_("warning: no plane named %s, using plane %u", g_profile.app_plane, plane);

	if (planes_props()) return -1;
	if (drmModeCreatePropertyBlob(fd, m, sizeof *m, &mode_blob)) return -1;
	*w = m->hdisplay; *h = m->vdisplay; *hz = m->vrefresh;
	logf_("%s: %dx%d at %d Hz, plane %u, menu on plane %u, CRTC %u", node, *w, *h, *hz, plane, over, crtc);
	drmModeFreeConnector(c); drmModeFreeResources(res);
	return 0;
}

static bool has_menu(void) { return over != 0; }
static int commit(fb_t *b, rect_t to, int fence, fb_t *menu)
{
	drmModeAtomicReq *q = drmModeAtomicAlloc();
	uint32_t flags = DRM_MODE_PAGE_FLIP_EVENT | DRM_MODE_ATOMIC_NONBLOCK;
	if (!q) return -1;
	if (!mode_set) {
		drmModeAtomicAddProperty(q, conn, prop(conn, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", NULL), crtc);
		drmModeAtomicAddProperty(q, crtc, prop(crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", NULL), mode_blob);
		drmModeAtomicAddProperty(q, crtc, prop(crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE", NULL), 1);
		flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
	}
	const uint64_t v[P_N] = { b->kms_fb, crtc, 0, 0, (uint64_t)b->w << 16, (uint64_t)b->h << 16, to.x, to.y, to.w, to.h, 0 };
	for (int i = 0; i < P_FENCE; i++) drmModeAtomicAddProperty(q, plane, pp[i], v[i]);
	if (fence >= 0 && pp[P_FENCE]) drmModeAtomicAddProperty(q, plane, pp[P_FENCE], fence);
	static bool menu_on;
	if (over && (menu || menu_on || !mode_set)) {
		uint64_t o[P_N] = { 0 };
		if (menu) {
			rect_t p = menu->part.w ? menu->part : (rect_t){ 0, 0, menu->w, menu->h }; int mw = menu->w, mh = menu->h;
			const uint64_t m[P_FENCE] = { menu->kms_fb, crtc, (uint64_t)p.x << 16, (uint64_t)p.y << 16, (uint64_t)p.w << 16, (uint64_t)p.h << 16,
				p.x * g_disp_w / mw, p.y * g_disp_h / mh, p.w * g_disp_w / mw, p.h * g_disp_h / mh };
			memcpy(o, m, sizeof m);
		}
		for (int i = 0; i < P_FENCE; i++) drmModeAtomicAddProperty(q, over, op[i], o[i]);
		if (menu && !menu_on && zp) drmModeAtomicAddProperty(q, plane, zp, 0);
		if (menu && !menu_on && zo) drmModeAtomicAddProperty(q, over, zo, z_top);
	}
	int r = drmModeAtomicCommit(fd, q, flags, NULL), e = errno;
	drmModeAtomicFree(q);
	static int told;
	if (r) { if (told++ < 10) logf_("commit %ux%u -> %dx%d failed: %s", b->w, b->h, to.w, to.h, strerror(e)); return -1; }
	mode_set = true; menu_on = menu != NULL;
	return 0;
}

static void on_flip(int f, unsigned seq, unsigned s, unsigned us, unsigned c, void *u)
{
	(void)f; (void)seq; (void)c; (void)u;
	display_flipped(s * 1000000LL + us);
}
static void dispatch(void)
{
	drmEventContext ev = { .version = 3, .page_flip_handler2 = on_flip };
	drmHandleEvent(fd, &ev);
}

static int add_fb(fb_t *b)
{
	uint32_t hs[4] = { b->kms_handle }, st[4] = { b->stride }, of[4] = { b->offset };
	return drmModeAddFB2(fd, b->w, b->h, b->format, hs, st, of, &b->kms_fb, 0);
}
static int import(fb_t *b, int dfd)
{
	if (drmPrimeFDToHandle(fd, dfd, &b->kms_handle)) return -1;
	if (add_fb(b)) { int e = errno; drmCloseBufferHandle(fd, b->kms_handle); errno = e; return -1; }
	b->map_len = (size_t)b->stride * b->h;
	void *p = mmap(NULL, b->map_len, PROT_READ, MAP_SHARED, dfd, 0);
	b->map = p == MAP_FAILED ? NULL : p;
	return 0;
}
static int alloc(fb_t *b)
{
	uint64_t off, len;
	if (drmModeCreateDumbBuffer(fd, b->w, b->h, 32, 0, &b->kms_handle, &b->stride, &len) || add_fb(b) || drmModeMapDumbBuffer(fd, b->kms_handle, &off)) return -1;
	b->map_len = len;
	b->map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, off);
	return b->map == MAP_FAILED ? -1 : 0;
}
static void release(fb_t *b)
{
	if (b->map) munmap(b->map, b->map_len);
	if (b->kms_fb) drmModeRmFB(fd, b->kms_fb);
	if (b->kms_handle) drmCloseBufferHandle(fd, b->kms_handle);
	b->map = NULL; b->kms_fb = b->kms_handle = 0;
}
static int app_fd(void) { return open(node, O_RDWR | O_CLOEXEC); }      /* never becomes master while ours lives */
static int fd_(void) { return fd; }
static void close_(void) { close(fd); }

const backend_t backend_kms = { "kms", init, fd_, dispatch, import, alloc, release, commit, has_menu, app_fd, close_ };
