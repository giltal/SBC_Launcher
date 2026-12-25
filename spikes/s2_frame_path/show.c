/* The "lx-core": owns the display, starts draw as nobody and shows its frames, scaled by the display hardware.
 * show <seconds> [fence 1|0] [layers] [spoil] */
#include "msg.h"
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define DIE(...) do { fprintf(stderr, "show: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)
enum { APP_GID = 28, NOBODY = 65534 };

static int fd;
static struct buf { uint32_t fb, stride, w, h; const uint8_t *map; } bufs[8];
static uint32_t crtc, conn, plane;
static struct { int index, fence; uint32_t frame; } next = { -1, -1, 0 }, pend = { -1, -1, 0 }, cur = { -1, -1, 0 };
static int sock;
static unsigned long shown, missed, wrong, early_missed, order;
static unsigned last_seq; static double last_t, dmin = 1e9, dmax;
static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static uint32_t prop(uint32_t obj, uint32_t type, const char *name, uint64_t *val)
{
	drmModeObjectProperties *p = drmModeObjectGetProperties(fd, obj, type);
	uint32_t id = 0;
	for (uint32_t i = 0; p && i < p->count_props; i++) {
		drmModePropertyRes *r = drmModeGetProperty(fd, p->props[i]);
		if (r && !strcmp(r->name, name)) { id = r->prop_id; if (val) *val = p->prop_values[i]; }
		drmModeFreeProperty(r);
	}
	drmModeFreeObjectProperties(p);
	return id;
}
static void set(drmModeAtomicReq *q, uint32_t obj, uint32_t type, const char *name, uint64_t v)
{
	uint32_t id = prop(obj, type, name, 0);
	if (!id) DIE("no property %s", name);
	drmModeAtomicAddProperty(q, obj, id, v);
}

static void flipped(int f, unsigned seq, unsigned s, unsigned us, unsigned c, void *u)
{
	(void)f; (void)c; (void)u;
	double t = s + us / 1e6;
	if (shown) {
		unsigned gap = seq - last_seq;
		if (gap > 1) { if (shown < 60) early_missed += gap - 1; else missed += gap - 1; }
		if (shown >= 60) { double d = t - last_t; if (d < dmin) dmin = d; if (d > dmax) dmax = d; }
		if (pend.frame != cur.frame + 1) order++;
	}
	last_seq = seq; last_t = t; shown++;
	/* The scan-out of this frame starts now: is every corner finished? No cache sync, which would wait for the GPU. */
	struct buf *b = &bufs[pend.index];
	if (b->map) {
		int bad = 0;
		for (int i = 0; i < 4; i++) {
			uint32_t x = i & 1 ? b->w - 4 : 4, y = i & 2 ? b->h - 4 : 4;
			if (*(volatile const uint16_t *)(b->map + y * b->stride + x * 2) != (uint16_t)pend.frame) bad = 1;
		}
		wrong += bad;
	}
	if (cur.index >= 0) { struct msg m = { .type = RELEASED, .index = cur.index }; msg_send(sock, &m, -1); }
	cur = pend; pend.index = -1;
}

int main(int argc, char **argv)
{
	double secs = argc > 1 ? atof(argv[1]) : 10;
	const char *fence = argc > 2 ? argv[2] : "1", *layers = argc > 3 ? argv[3] : "8", *spoil = argc > 4 ? argv[4] : "0";
	setvbuf(stdout, 0, _IOLBF, 0);
	fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0 || (!drmIsMaster(fd) && drmSetMaster(fd))) DIE("no display rights: %s", strerror(errno));
	if (drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1)) DIE("no atomic");

	drmModeRes *res = drmModeGetResources(fd);
	drmModeConnector *c = 0;
	for (int i = 0; i < res->count_connectors; i++) {
		c = drmModeGetConnectorCurrent(fd, res->connectors[i]);
		if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes) break;
		drmModeFreeConnector(c); c = 0;
	}
	if (!c) DIE("no monitor");
	conn = c->connector_id; crtc = res->crtcs[0];
	drmModeModeInfo mode = c->modes[0];
	for (int i = 0; i < c->count_modes; i++)
		if (c->modes[i].type & DRM_MODE_TYPE_PREFERRED) { mode = c->modes[i]; break; }
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	for (uint32_t i = 0; i < pr->count_planes; i++) {
		uint64_t t = 0; prop(pr->planes[i], DRM_MODE_OBJECT_PLANE, "type", &t);
		if (t == DRM_PLANE_TYPE_PRIMARY) plane = pr->planes[i];
	}
	if (!plane) DIE("no primary plane");

	int sv[2];
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) DIE("socketpair");
	static const char *nodes[] = { "/dev/dri/card0", "/dev/dri/renderD128", "/dev/dri/renderD129" };
	for (int i = 0; i < 3; i++) if (chown(nodes[i], 0, APP_GID) || chmod(nodes[i], 0660)) DIE("%s", nodes[i]);
	pid_t kid = fork();
	if (!kid) {
		gid_t g = APP_GID; char s[12];
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		if (setgroups(1, &g) || setgid(NOBODY) || setuid(NOBODY) || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) _exit(9);
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		int d = dup(sv[1]); snprintf(s, sizeof s, "%d", d);         /* without close-on-exec */
		char *slash = strrchr(argv[0], '/'), path[256];
		snprintf(path, sizeof path, "%.*sdraw", slash ? (int)(slash - argv[0] + 1) : 0, argv[0]);
		execl(path, "draw", s, fence, layers, spoil, (char *)0);
		_exit(8);
	}
	close(sv[1]); sock = sv[0];
	signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);

	uint32_t p_fb = prop(plane, DRM_MODE_OBJECT_PLANE, "FB_ID", 0), p_in = prop(plane, DRM_MODE_OBJECT_PLANE, "IN_FENCE_FD", 0);
	if (!p_fb || !p_in) DIE("plane properties");
	drmEventContext ev = { .version = 3, .page_flip_handler2 = flipped };
	double start = 0, begin = now(), report = 0; int first = 1; unsigned long fences = 0, failed = 0;

	while (!stop && (!start || now() - start < secs)) {
		if (!start && now() - begin > 15) { fprintf(stderr, "show: no frame came\n"); break; }
		struct pollfd p[2] = { { fd, POLLIN, 0 }, { sock, next.index < 0 ? POLLIN : 0, 0 } };
		if (poll(p, 2, 1000) == 0 && start) fprintf(stderr, "show: nothing for 1 s, frame %u\n", cur.frame);
		if (p[0].revents & POLLIN) drmHandleEvent(fd, &ev);
		if (p[1].revents & (POLLIN | POLLHUP)) {
			struct msg m; int f;
			if (msg_recv(sock, &m, &f) <= 0) { fprintf(stderr, "show: draw is gone\n"); break; }
			if (m.index >= 8) DIE("bad index");
			struct buf *b = &bufs[m.index];
			if (m.type == BUFFER_ADD) {
				uint32_t h = 0, hs[4] = {0}, st[4] = { m.stride }, of[4] = { m.offset };
				if (drmPrimeFDToHandle(fd, f, &h)) DIE("import: %s", strerror(errno));
				hs[0] = h;
				if (drmModeAddFB2(fd, m.width, m.height, m.format, hs, st, of, &b->fb, 0)) DIE("AddFB2: %s", strerror(errno));
				b->stride = m.stride; b->w = m.width; b->h = m.height;
				b->map = mmap(0, m.stride * m.height, PROT_READ, MAP_SHARED, f, 0);
				if (b->map == MAP_FAILED) { b->map = 0; fprintf(stderr, "show: cannot look into the buffer: %s\n", strerror(errno)); }
				printf("show: buffer %u: %ux%u %.4s stride %u modifier %llx\n", m.index, m.width, m.height,
					(char *)&m.format, m.stride, (unsigned long long)m.modifier);
				close(f);
			} else if (m.type == PRESENT) {
				if (!b->fb) DIE("unknown buffer");
				next.index = m.index; next.fence = f; next.frame = m.frame; fences += f >= 0;
			}
		}
		if (next.index >= 0 && pend.index < 0) {
			drmModeAtomicReq *q = drmModeAtomicAlloc();
			struct buf *b = &bufs[next.index];
			uint32_t flags = DRM_MODE_PAGE_FLIP_EVENT | DRM_MODE_ATOMIC_NONBLOCK;
			if (first) {
				uint32_t blob, dh = mode.vdisplay, dw = b->w * dh / b->h, O = DRM_MODE_OBJECT_PLANE;
				drmModeCreatePropertyBlob(fd, &mode, sizeof mode, &blob);
				set(q, conn, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", crtc);
				set(q, crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", blob); set(q, crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE", 1);
				set(q, plane, O, "CRTC_ID", crtc);
				set(q, plane, O, "SRC_X", 0); set(q, plane, O, "SRC_Y", 0);
				set(q, plane, O, "SRC_W", (uint64_t)b->w << 16); set(q, plane, O, "SRC_H", (uint64_t)b->h << 16);
				set(q, plane, O, "CRTC_X", (mode.hdisplay - dw) / 2); set(q, plane, O, "CRTC_Y", 0);
				set(q, plane, O, "CRTC_W", dw); set(q, plane, O, "CRTC_H", dh);
				flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
				printf("show: %s %u Hz, %ux%u scaled to %ux%u by plane %u\n", mode.name, mode.vrefresh, b->w, b->h, dw, dh, plane);
			}
			drmModeAtomicAddProperty(q, plane, p_fb, b->fb);
			if (next.fence >= 0) drmModeAtomicAddProperty(q, plane, p_in, next.fence);
			if (drmModeAtomicCommit(fd, q, flags, 0)) {
				if (first || ++failed > 5) DIE("commit: %s", strerror(errno));
				fprintf(stderr, "show: commit of frame %u: %s\n", next.frame, strerror(errno));
				usleep(2000);
			} else {
				if (next.fence >= 0) close(next.fence);
				pend = next; next.index = -1; next.fence = -1;
				if (first) { start = report = now(); first = 0; }
			}
			drmModeAtomicFree(q);
		}
		if (start && now() - report >= 60) {
			report += 60;
			printf("show: %4.0f s, %lu shown, %lu missed, %lu wrong\n", now() - start, shown, missed, wrong);
		}
	}
	double t = start ? now() - start : 0; int st = 0;
	kill(kid, SIGTERM); waitpid(kid, &st, 0);
	struct rusage a, b; getrusage(RUSAGE_SELF, &a); getrusage(RUSAGE_CHILDREN, &b);
#define CPU(r) (((r).ru_utime.tv_sec + (r).ru_stime.tv_sec + ((r).ru_utime.tv_usec + (r).ru_stime.tv_usec) / 1e6) * 100 / (t > 0 ? t : 1))
	printf("RESULT %.1f s, %lu shown (%.2f per s), first second missed %lu, later missed %lu, wrong corners %lu, out of order %lu, "
		"failed commits %lu, fences %lu\n", t, shown, t > 0 ? shown / t : 0, early_missed, missed, wrong, order, failed, fences);
	printf("RESULT frame time %.3f to %.3f ms, CPU show %.1f %%, draw %.1f %%, memory show %ld KB, draw %ld KB\n",
		dmin * 1e3, dmax * 1e3, CPU(a), CPU(b), a.ru_maxrss, b.ru_maxrss);
	return !(shown > 60 && !missed && !wrong && !order && !failed);
}
