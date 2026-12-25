/* S3: the game of S2 on the primary plane, scaled 2.25x. A menu, 1280x720 with alpha, opens over it on another plane
 * while the game is frozen by its control group.
 * menu <plane name, e.g. Esmart2-win0> [times to open] [seconds open]        Needs draw of S2 beside it. */
#include "../s2_frame_path/msg.h"
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define DIE(...) do { fprintf(stderr, "menu: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)
#define CG "/sys/fs/cgroup/s3app"
enum { APP_GID = 28, NOBODY = 65534, MW = 1280, MH = 720, PLANE = DRM_MODE_OBJECT_PLANE };
#define FADE 12

static int fd, sock, flip_pending;
static struct buf { uint32_t fb, stride, w, h; const uint8_t *map; } bufs[8];
static struct { int index, fence; uint32_t frame; } next = { -1, -1, 0 }, pend = { -1, -1, 0 }, cur = { -1, -1, 0 };
static struct { uint32_t fb, stride; uint32_t *px; } mb[2];
static unsigned long flips, missed, order; static unsigned last_seq; static int count_gaps;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static uint32_t prop(uint32_t obj, uint32_t type, const char *name, uint64_t *val, const char *en)
{
	drmModeObjectProperties *p = drmModeObjectGetProperties(fd, obj, type);
	uint32_t id = 0;
	for (uint32_t i = 0; p && i < p->count_props; i++) {
		drmModePropertyRes *r = drmModeGetProperty(fd, p->props[i]);
		if (r && !strcmp(r->name, name)) {
			id = r->prop_id;
			if (val && !en) *val = p->prop_values[i];
			if (en) { id = 0; for (int k = 0; k < r->count_enums; k++) if (!strcmp(r->enums[k].name, en)) { id = r->prop_id; *val = r->enums[k].value; } }
		}
		drmModeFreeProperty(r);
	}
	drmModeFreeObjectProperties(p);
	return id;
}
static void set(drmModeAtomicReq *q, uint32_t obj, uint32_t type, const char *name, uint64_t v)
{
	uint32_t id = prop(obj, type, name, 0, 0);
	if (!id) DIE("no property %s", name);
	drmModeAtomicAddProperty(q, obj, id, v);
}
static void place(drmModeAtomicReq *q, uint32_t pl, uint32_t crtc, uint32_t fb, uint32_t sw, uint32_t sh, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	set(q, pl, PLANE, "FB_ID", fb); set(q, pl, PLANE, "CRTC_ID", fb ? crtc : 0);
	set(q, pl, PLANE, "SRC_X", 0); set(q, pl, PLANE, "SRC_Y", 0);
	set(q, pl, PLANE, "SRC_W", (uint64_t)sw << 16); set(q, pl, PLANE, "SRC_H", (uint64_t)sh << 16);
	set(q, pl, PLANE, "CRTC_X", x); set(q, pl, PLANE, "CRTC_Y", y); set(q, pl, PLANE, "CRTC_W", w); set(q, pl, PLANE, "CRTC_H", h);
}

static void flipped(int f, unsigned seq, unsigned s, unsigned us, unsigned c, void *u)
{
	(void)f; (void)s; (void)us; (void)c; (void)u;
	if (count_gaps && seq - last_seq > 1) missed += seq - last_seq - 1;
	last_seq = seq; flips++; flip_pending = 0;
	if (pend.index >= 0) {
		if (cur.index >= 0) {
			struct msg m = { .type = RELEASED, .index = cur.index };
			if (pend.frame != cur.frame + 1) order++;
			msg_send(sock, &m, -1);
		}
		cur = pend; pend.index = -1;
	}
}

/* 5x7 letters, one byte per row */
static const struct { char c; uint8_t r[7]; } font[] = {
	{'C',{14,17,16,16,16,17,14}},{'E',{31,16,16,30,16,16,31}},{'H',{17,17,17,31,17,17,17}},{'I',{14,4,4,4,4,4,14}},
	{'L',{16,16,16,16,16,16,31}},{'M',{17,27,21,21,17,17,17}},{'N',{17,25,21,19,17,17,17}},{'O',{14,17,17,17,17,17,14}},
	{'Q',{14,17,17,17,21,18,13}},{'R',{30,17,17,30,20,18,17}},{'S',{15,16,16,14,1,1,30}},{'T',{31,4,4,4,4,4,4}},
	{'U',{17,17,17,17,17,17,14}},{'V',{17,17,17,17,17,10,4}} };
static uint32_t pm(uint32_t a, uint32_t r, uint32_t g, uint32_t b) { return a << 24 | (r * a / 255) << 16 | (g * a / 255) << 8 | b * a / 255; }
static void box(int k, int x, int y, int w, int h, uint32_t c)
{
	for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) mb[k].px[j * (mb[k].stride / 4) + i] = c;
}
static void text(int k, int x, int y, const char *s, uint32_t c)
{
	for (; *s; s++, x += 30)
		for (unsigned f = 0; f < sizeof font / sizeof *font; f++) if (font[f].c == *s)
			for (int j = 0; j < 7; j++) for (int i = 0; i < 5; i++) if (font[f].r[j] >> (4 - i) & 1) box(k, x + i * 5, y + j * 5, 5, 5, c);
}
static void draw_menu(int k, int tick)
{
	static const char *rows[] = { "RESUME", "VOLUME", "SCREENSHOT", "QUIT" };
	int t = tick % 240, y = 180 + (t < 120 ? t : 240 - t) * 2;        /* the marker glides: a stutter would show */
	box(k, 400, 170, 480, 340, pm(200, 20, 60, 50));
	box(k, 410, y, 460, 70, pm(255, 240, 150, 40));
	for (int i = 0; i < 4; i++) text(k, 440, 198 + i * 80, rows[i], pm(255, 255, 255, 255));
}

static int put(const char *path, const char *s) { int f = open(path, O_WRONLY | O_CLOEXEC); int r = f >= 0 && write(f, s, strlen(s)) > 0; if (f >= 0) close(f); return r ? 0 : -1; }
static double freeze(int on)                                      /* seconds until the kernel says it is done */
{
	double t = now(); char b[128];
	if (put(CG "/cgroup.freeze", on ? "1" : "0")) DIE("freeze: %s", strerror(errno));
	while (now() - t < 1) {
		int f = open(CG "/cgroup.events", O_RDONLY | O_CLOEXEC); ssize_t n = read(f, b, sizeof b - 1); close(f);
		b[n > 0 ? n : 0] = 0;
		if (strstr(b, on ? "frozen 1" : "frozen 0")) return now() - t;
		usleep(100);
	}
	DIE("not frozen after 1 s");
}
static uint32_t sum(const struct buf *b) { uint32_t s = 1; for (uint32_t i = 0; i < b->stride * b->h / 4; i++) s = s * 31 + ((const uint32_t *)b->map)[i]; return s; }

int main(int argc, char **argv)
{
	if (argc < 2) DIE("which plane?");
	int times = argc > 2 ? atoi(argv[2]) : 3; double secs = argc > 3 ? atof(argv[3]) : 4;
	setvbuf(stdout, 0, _IOLBF, 0);
	fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0 || (!drmIsMaster(fd) && drmSetMaster(fd))) DIE("no display rights");
	drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1); drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
	drmModeRes *res = drmModeGetResources(fd); drmModeConnector *c = 0;
	for (int i = 0; i < res->count_connectors; i++) {
		c = drmModeGetConnectorCurrent(fd, res->connectors[i]);
		if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes) break;
		drmModeFreeConnector(c); c = 0;
	}
	if (!c) DIE("no monitor");
	uint32_t crtc = res->crtcs[0], game = 0, menu = 0; drmModeModeInfo mode = c->modes[0];
	for (int i = 0; i < c->count_modes; i++) if (c->modes[i].type & DRM_MODE_TYPE_PREFERRED) { mode = c->modes[i]; break; }
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	for (uint32_t i = 0; i < pr->count_planes; i++) {
		uint64_t t = 0, v; prop(pr->planes[i], PLANE, "type", &t, 0);
		if (t == DRM_PLANE_TYPE_PRIMARY) game = pr->planes[i];
		else if (prop(pr->planes[i], PLANE, "NAME", &v, argv[1])) menu = pr->planes[i];
	}
	if (!game || !menu) DIE("no plane %s", argv[1]);

	for (int k = 0; k < 2; k++) {
		uint32_t h, hs[4] = {0}, st[4] = {0}, of[4] = {0}; uint64_t size, off;
		if (drmModeCreateDumbBuffer(fd, MW, MH, 32, 0, &h, &mb[k].stride, &size)) DIE("dumb buffer");
		hs[0] = h; st[0] = mb[k].stride;
		if (drmModeAddFB2(fd, MW, MH, DRM_FORMAT_ARGB8888, hs, st, of, &mb[k].fb, 0) || drmModeMapDumbBuffer(fd, h, &off)) DIE("menu buffer");
		mb[k].px = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, off);
		if (mb[k].px == MAP_FAILED) DIE("mmap");
		box(k, 0, 0, MW, MH, pm(110, 0, 0, 0)); draw_menu(k, 0);   /* the whole picture darkens, the game stays visible */
	}

	int sv[2]; socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
	static const char *nodes[] = { "/dev/dri/card0", "/dev/dri/renderD128", "/dev/dri/renderD129" };
	for (int i = 0; i < 3; i++) if (chown(nodes[i], 0, APP_GID) || chmod(nodes[i], 0660)) DIE("%s", nodes[i]);
	if (mkdir(CG, 0755) && errno != EEXIST) DIE("control group: %s", strerror(errno));
	pid_t kid = fork();
	if (!kid) {
		gid_t g = APP_GID; char s[12], path[256], *slash = strrchr(argv[0], '/');
		if (put(CG "/cgroup.procs", "0") || setgroups(1, &g) || setgid(NOBODY) || setuid(NOBODY)) _exit(9);
		prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0); prctl(PR_SET_PDEATHSIG, SIGKILL);
		snprintf(s, sizeof s, "%d", dup(sv[1]));
		snprintf(path, sizeof path, "%.*sdraw", slash ? (int)(slash - argv[0] + 1) : 0, argv[0]);
		execl(path, "draw", s, "1", "8", "0", (char *)0); _exit(8);
	}
	close(sv[1]); sock = sv[0];

	uint32_t p_fb = prop(game, PLANE, "FB_ID", 0, 0), p_in = prop(game, PLANE, "IN_FENCE_FD", 0, 0);
	uint32_t m_fb = prop(menu, PLANE, "FB_ID", 0, 0), m_al = prop(menu, PLANE, "alpha", 0, 0); uint64_t blend = 0;
	uint32_t m_bl = prop(menu, PLANE, "pixel blend mode", &blend, "Pre-multiplied");
	if (!p_fb || !p_in || !m_fb || !m_al || !m_bl) DIE("plane properties");
	drmEventContext ev = { .version = 3, .page_flip_handler2 = flipped };

	enum { START, PLAY, MENU, CLOSING } st = START;
	double t0 = now(), since = t0, fz = 0, fzmax = 0, resume_at = 0, rsmax = 0; int opened = 0, tick = 0, on_screen = 0, failed = 0;
	uint32_t at_open = 0, frozen_sum = 0; unsigned long moved = 0, changed = 0, menu_flips = 0, menu_missed = 0, play_missed = 0;

	while (1) {
		if (st == START && now() - t0 > 15) DIE("no frame came");
		struct pollfd p[2] = { { fd, POLLIN, 0 }, { sock, next.index < 0 ? POLLIN : 0, 0 } };
		poll(p, 2, 100);
		if (p[0].revents & POLLIN) drmHandleEvent(fd, &ev);
		if (p[1].revents & (POLLIN | POLLHUP)) {
			struct msg m; int f;
			if (msg_recv(sock, &m, &f) <= 0 || m.index >= 8) DIE("draw is gone");
			struct buf *b = &bufs[m.index];
			if (m.type == BUFFER_ADD) {
				uint32_t h = 0, hs[4] = {0}, s4[4] = { m.stride }, of[4] = { m.offset };
				if (drmPrimeFDToHandle(fd, f, &h)) DIE("import");
				hs[0] = h;
				if (drmModeAddFB2(fd, m.width, m.height, m.format, hs, s4, of, &b->fb, 0)) DIE("AddFB2");
				b->stride = m.stride; b->w = m.width; b->h = m.height;
				b->map = mmap(0, m.stride * m.height, PROT_READ, MAP_SHARED, f, 0); close(f);
				if (b->map == MAP_FAILED) DIE("mmap of a game buffer");
			} else { next.index = m.index; next.fence = f; next.frame = m.frame; }
		}
		if (resume_at > 0 && cur.frame > at_open) { double d = now() - resume_at; if (d > rsmax) rsmax = d; resume_at = 0; }

		/* What happens next, decided once per picture */
		if (!flip_pending && st == PLAY && now() - since > 3) {
			play_missed += missed; count_gaps = 0; missed = 0;
			if (opened == times) break;
			fz = freeze(1); if (fz > fzmax) fzmax = fz;
			st = MENU; since = now(); tick = 0; opened++;
		}
		if (!flip_pending && st == MENU && tick == 5) { at_open = cur.frame; frozen_sum = sum(&bufs[cur.index]); }     /* what was under way has arrived */
		if (!flip_pending && st == MENU && now() - since > secs) {
			menu_missed += missed; count_gaps = 0;           /* before the slow check of the picture */
			moved += cur.frame != at_open; changed += sum(&bufs[cur.index]) != frozen_sum;
			st = CLOSING; tick = 0;
		}
		if (flip_pending || (st <= PLAY && next.index < 0 && !on_screen)) continue;

		drmModeAtomicReq *q = drmModeAtomicAlloc();
		uint32_t flags = DRM_MODE_PAGE_FLIP_EVENT | DRM_MODE_ATOMIC_NONBLOCK; int show_menu = 0;
		if (st == START) {
			uint32_t blob; struct buf *b = &bufs[next.index]; uint32_t w = b->w * mode.vdisplay / b->h;
			drmModeCreatePropertyBlob(fd, &mode, sizeof mode, &blob);
			set(q, c->connector_id, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", crtc);
			set(q, crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", blob); set(q, crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE", 1);
			place(q, game, crtc, b->fb, b->w, b->h, (mode.hdisplay - w) / 2, 0, w, mode.vdisplay);
			set(q, game, PLANE, "zpos", 0);
			flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
		}
		if (next.index >= 0) {
			drmModeAtomicAddProperty(q, game, p_fb, bufs[next.index].fb);
			if (next.fence >= 0) drmModeAtomicAddProperty(q, game, p_in, next.fence);
		}
		if (st == MENU || (st == CLOSING && tick < FADE)) {
			int k = tick & 1, a = st == MENU ? (tick < FADE ? tick + 1 : FADE) : FADE - tick;
			draw_menu(k, st == MENU ? tick : 0);
			if (!on_screen) {
				place(q, menu, crtc, mb[k].fb, MW, MH, 0, 0, mode.hdisplay, mode.vdisplay);
				set(q, menu, PLANE, "zpos", 5); drmModeAtomicAddProperty(q, menu, m_bl, blend);
			} else drmModeAtomicAddProperty(q, menu, m_fb, mb[k].fb);
			drmModeAtomicAddProperty(q, menu, m_al, 0xffff * a / FADE);
			show_menu = 1;
		} else if (on_screen) {
			set(q, menu, PLANE, "FB_ID", 0); set(q, menu, PLANE, "CRTC_ID", 0);
		}
		if (drmModeAtomicCommit(fd, q, flags, 0)) {
			fprintf(stderr, "menu: commit in state %d: %s\n", st, strerror(errno));
			if (++failed > 3) { freeze(0); kill(kid, SIGKILL); DIE("giving up on %s", argv[1]); }
			usleep(20000);
		} else {
			flip_pending = 1;
			if (next.index >= 0) { if (next.fence >= 0) close(next.fence); pend = next; next.index = -1; next.fence = -1; }
			if (st == START) { st = PLAY; since = now(); printf("menu: game on plane %u, menu on plane %u (%s)\n", game, menu, argv[1]); }
			else if (show_menu) {
				if (st == MENU && tick == FADE) { count_gaps = 1; missed = 0; }
				menu_flips++; tick++; on_screen = 1;
			} else if (on_screen) {                                      /* menu switched off: the game goes on */
				missed = 0; on_screen = 0;
				freeze(0); resume_at = now(); st = PLAY; since = now();
			}
			if (st == PLAY && !count_gaps && now() - since > 0.5) { count_gaps = 1; missed = 0; }
		}
		drmModeAtomicFree(q);
	}
	kill(kid, SIGTERM); waitpid(kid, 0, 0); rmdir(CG);
	printf("RESULT %s: opened %d times, %lu menu pictures, missed: menu %lu, game %lu; frozen game moved %lu, its picture changed %lu; "
		"frames lost over a pause %lu; failed commits %d\n", argv[1], opened, menu_flips, menu_missed, play_missed, moved, changed, order, failed);
	printf("RESULT freezing took at most %.2f ms, first new game picture at most %.1f ms after resuming\n", fzmax * 1e3, rsmax * 1e3);
	return failed || menu_missed || play_missed || moved || changed || order;
}
