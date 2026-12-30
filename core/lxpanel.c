/* lx-panel: a small LCD beside the board, for the game's cover and some values. The launcher and every app stay on the TV: this program shows no menu and copies no
 * picture, and lx-core never takes the LCD for the TV (panel.h).
 *   lx-panel [--sd <card>] [--scan <lx-scan>]            waits up to a minute for the LCD's driver, and ends quietly if there is none
 *   lx-panel --ppm <file> [--root <folder>] [...]        draws one page into a picture, with <folder>/proc and <folder>/sys: for tests
 * Which app runs is read from /proc, the game from the top line of <card>/launcher/recent.txt, which the file picker writes when a game starts.
 * It opens the LCD as root and then gives up all rights. SIGTERM: the LCD is cleared and its light goes off. */
#define _GNU_SOURCE
#include "appfile.h"
#include "panel.h"
#include "panel_font.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef LX_KMS
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#endif
#pragma GCC diagnostic ignored "-Wformat-truncation"

enum { ART_W = 90, ART_H = 100, PAD = 10, CPUS = 8 };
enum { BG = 0x050A14, BAR = 0x0E1A30, LINE = 0x24406E, ACCENT = 0x3BC9F5, TEXT = 0xFFFFFF, DIM = 0x8FA3BF, HOT = 0xFF6B6B };
static int W = 320, H = 240; static uint32_t *s_px, *s_was;
static const char *s_sd = "/sd", *s_scan = "/usr/libexec/lx-scan", *s_root = "", *s_ip;
static volatile sig_atomic_t s_stop;
static void on_signal(int n) { (void)n; s_stop = 1; }

/* -- drawing -- */
static void fill(int x, int y, int w, int h, uint32_t c) { for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++) for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++) s_px[j * W + i] = c; }
static unsigned next(const char **p)                              /* one character of UTF-8; nonsense is a "?" */
{
	const unsigned char *s = (const unsigned char *)*p; unsigned c = *s; int n = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : -1;
	(*p)++; if (n < 1) return n ? '?' : c;
	c &= 0x3F >> n; for (int i = 1; i <= n; i++) { if (s[i] >> 6 != 2) return '?'; c = c << 6 | (s[i] & 63); (*p)++; }
	return c;
}
static const glyph_t *glyph(const font_t *f, unsigned c) { const glyph_t *q = NULL; for (int i = 0; i < f->n; i++) { if (f->g[i].code == c) return &f->g[i]; if (f->g[i].code == '?') q = &f->g[i]; } return q; }
static int width(const font_t *f, const char *s, const char *end) { int w = 0; while (*s && (!end || s < end)) w += glyph(f, next(&s))->step; return w; }
static int draw(const font_t *f, const char *s, const char *end, int x, int y, uint32_t c)
{
	while (*s && (!end || s < end)) {
		const glyph_t *g = glyph(f, next(&s)); const uint8_t *b = f->px + g->at; int row = (g->w + 1) / 2;
		for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
			int px = x + g->x + i, py = y + g->y + j; uint32_t a = (b[j * row + i / 2] >> (i & 1 ? 0 : 4) & 15) * 17; if (!a || px < 0 || px >= W || py < 0 || py >= H) continue;
			uint32_t *p = &s_px[py * W + px], o = 0; for (int k = 0; k < 24; k += 8) o |= (((c >> k & 255) * a + (*p >> k & 255) * (255 - a)) / 255) << k;
			*p = o;
		}
		x += g->step;
	}
	return x;
}
/* Whole words on up to "lines" lines; what does not fit ends in "..." */
static void text(const font_t *f, const char *s, int x, int y, int w, int lines, uint32_t c)
{
	for (; *s && lines > 0; lines--, y += f->line) {
		const char *end = NULL, *p = s; if (width(f, s, NULL) <= w) { draw(f, s, NULL, x, y, c); return; }
		if (lines > 1) for (; *p; next(&p)) if (*p == ' ') { if (width(f, s, p) > w) break; end = p; }
		if (end) { draw(f, s, end, x, y, c); s = end + strspn(end, " "); continue; }
		int dots = width(f, "\xE2\x80\xA6", NULL); end = p = s; while (*p) { next(&p); if (width(f, s, p) > w - dots) break; end = p; }
		while (end > s && end[-1] == ' ') end--;
		draw(f, "\xE2\x80\xA6", NULL, draw(f, s, end, x, y, c), y, c); return;
	}
}

/* -- what runs -- */
static bool line_of(const char *path, char *b, size_t n)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK); ssize_t r = fd < 0 ? -1 : read(fd, b, n - 1); if (fd >= 0) close(fd);
	b[r > 0 ? r : 0] = 0; b[strcspn(b, "\r\n")] = 0; return r > 0;
}
static bool under(const char *root, const char *file, char *b, size_t n) { char p[600]; snprintf(p, sizeof p, "%s%s", root, file); return line_of(p, b, n); }
static int s_pid; static char s_app[300], s_arg[300], s_name[80], s_game[300], s_title[160], s_sys[80]; static struct { time_t s; long ns; ino_t i; } s_seen;      /* recent.txt as it was when the app came */
static bool app_of(int pid)                                       /* its command line: lx-run <app> [words] */
{
	char p[600], b[1200]; snprintf(p, sizeof p, "%s/proc/%d/cmdline", s_root, pid); int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return false;
	ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return false;
	b[n] = 0; const char *e = b + n, *a = b, *q = strrchr(b, '/'); if (strcmp(q ? q + 1 : b, "lx-run") || (a += strlen(a) + 1) >= e) return false;
	snprintf(s_app, sizeof s_app, "%s", a); *s_arg = 0; size_t k = strlen(s_sd);
	while ((a += strlen(a) + 1) < e) if (!strncmp(a, s_sd, k) && !strncmp(a + k, "/roms/", 6)) snprintf(s_arg, sizeof s_arg, "%s", a);
	return true;
}
static int find_app(void)
{
	char p[600]; int best = 0; if (s_pid && app_of(s_pid)) return s_pid;
	snprintf(p, sizeof p, "%s/proc", s_root); DIR *d = opendir(p); struct dirent *e;
	while (d && (e = readdir(d))) { int n = atoi(e->d_name); if (n > 0 && (!best || n < best) && app_of(n)) best = n; }
	if (d) closedir(d);
	return best && app_of(best) ? best : 0;
}
static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static void stem(const char *p, char *b, size_t n) { snprintf(b, n, "%s", base(p)); char *d = strrchr(b, '.'); if (d && d != b) *d = 0; }
static void title(void)                                           /* of s_game, as the picker shows it: gamenames.txt of its system, else the file's name */
{
	char p[600], l[400], key[200]; stem(s_game, key, sizeof key); snprintf(s_title, sizeof s_title, "%s", key); for (char *c = s_title; *c; c++) if (*c == '_') *c = ' ';
	snprintf(p, sizeof p, "%s/roms/%.*s/gamenames.txt", s_sd, (int)strcspn(s_game + strlen(s_sd) + 6, "/"), s_game + strlen(s_sd) + 6);
	FILE *f = fopen(p, "re"); size_t k = strlen(key);
	while (f && fgets(l, sizeof l, f)) if (!strncasecmp(l, key, k) && l[k] == '=' && l[k + 1] > ' ') { l[strcspn(l, "\r\n")] = 0; snprintf(s_title, sizeof s_title, "%s", l + k + 1); break; }
	if (f) fclose(f);
}
static uint32_t *s_art; static int s_aw, s_ah;
static void cover_read(void)                                      /* lx-scan --cover: a program without rights reads the picture. What it answers: core/scan.h */
{
	char p[700], key[300]; struct { uint32_t magic, w, h; } t; int io[2], w, h; free(s_art); s_art = NULL; if (!*s_game) return;
	stem(s_game, key, sizeof key); const char *sys = s_game + strlen(s_sd) + 6; snprintf(p, sizeof p, "%s/covers/%.*s/%s", s_sd, (int)strcspn(sys, "/"), sys, key);
	if (pipe2(io, O_CLOEXEC)) return;
	pid_t c = fork(); if (!c) { char a[8], b[8]; sprintf(a, "%d", ART_W); sprintf(b, "%d", ART_H); dup2(io[1], 1); execl(s_scan, s_scan, "--cover", p, a, b, (char *)NULL); _exit(127); }
	close(io[1]); FILE *f = fdopen(io[0], "r");
	if (f && c > 0 && fread(&t, sizeof t, 1, f) == 1 && t.magic == 0x3152564C && t.w && t.h && t.w <= ART_W && t.h <= ART_H && (s_art = malloc((size_t)t.w * t.h * 4))) {
		w = t.w; h = t.h; if (fread(s_art, 4, (size_t)w * h, f) == (size_t)w * h) { s_aw = w; s_ah = h; } else { free(s_art); s_art = NULL; }
	}
	if (f) fclose(f); else close(io[0]);
	if (c > 0) { kill(c, SIGKILL); waitpid(c, NULL, 0); }
}
static void look(void)
{
	char p[600], l[300] = "", want[300]; struct stat st = { 0 }; int was = s_pid; s_pid = find_app();
	snprintf(p, sizeof p, "%s/launcher/recent.txt", s_sd); bool there = s_pid && !stat(p, &st) && line_of(p, l, sizeof l);
	if (s_pid != was) {
		papp_manifest_t m; *s_name = 0; *s_game = 0; free(s_art); s_art = NULL; if (!s_pid) return;
		if (app_manifest(s_app, &m)) snprintf(s_name, sizeof s_name, "%.*s", (int)sizeof m.name, m.name); else stem(s_app, s_name, sizeof s_name);
		s_seen.s = st.st_mtim.tv_sec; s_seen.ns = st.st_mtim.tv_nsec; s_seen.i = st.st_ino;      /* that game was an earlier app's */
	}
	if (!s_pid) return;
	size_t k = strlen(s_sd); bool new = there && (st.st_mtim.tv_sec != s_seen.s || st.st_mtim.tv_nsec != s_seen.ns || st.st_ino != s_seen.i) && !strncmp(l, s_sd, k) && !strncmp(l + k, "/roms/", 6) && strchr(l + k + 6, '/');
	snprintf(want, sizeof want, "%s", new ? l : *s_arg ? s_arg : s_game);
	if (!strcmp(want, s_game)) return;
	snprintf(s_game, sizeof s_game, "%s", want); title(); cover_read();
	snprintf(s_sys, sizeof s_sys, "%s", s_name);
}

/* -- the values -- */
static void address(char *b, size_t n)
{
	struct ifaddrs *all, *i; int best = 0; snprintf(b, n, "%s", s_ip ? s_ip : "no network"); if (s_ip || getifaddrs(&all)) return;
	for (i = all; i; i = i->ifa_next) if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !(i->ifa_flags & IFF_LOOPBACK)) {
		int v = strncmp(i->ifa_name, "usb", 3) ? 2 : 1; if (v > best) { best = v; inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, b, n); }      /* the cable to a PC only if there is nothing else */
	}
	freeifaddrs(all);
}
static int load(int pc[CPUS + 1])                                 /* percent since the last call: [0] all of them. -> how many */
{
	static unsigned long long t0[CPUS + 1], i0[CPUS + 1]; char p[600], l[300]; int n = 0; snprintf(p, sizeof p, "%s/proc/stat", s_root); FILE *f = fopen(p, "re"); if (!f) return 0;
	while (fgets(l, sizeof l, f) && !strncmp(l, "cpu", 3)) {
		unsigned long long v[8] = { 0 }, t = 0; int i = l[3] == ' ' ? 0 : atoi(l + 3) + 1; if (i > CPUS) continue;
		sscanf(l + strcspn(l, " "), "%llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); for (int k = 0; k < 8; k++) t += v[k];
		unsigned long long id = v[3] + v[4]; pc[i] = t > t0[i] && id >= i0[i] ? 100 - (int)(100 * (id - i0[i]) / (t - t0[i])) : 0; if (pc[i] < 0) pc[i] = 0;
		t0[i] = t; i0[i] = id; if (i > n) n = i;
	}
	fclose(f); return n;
}
static void page(void)
{
	char b[80], v[80], c[160]; int y = 46, x = PAD, w = W - 2 * PAD, pc[CPUS + 1] = { 0 }, n = load(pc);
	fill(0, 0, W, H, BG); fill(0, 0, W, 38, BAR); fill(0, 38, W, 1, LINE); text(&font25, "SBC Launcher", PAD, 3, w, 1, ACCENT);
	if (*s_game && s_pid) {
		if (s_art) { int ax = PAD + (ART_W - s_aw) / 2, ay = y + (ART_H - s_ah) / 2; for (int j = 0; j < s_ah; j++) for (int i = 0; i < s_aw; i++) s_px[(ay + j) * W + ax + i] = s_art[j * s_aw + i] & 0xFFFFFF; x += ART_W + 10; w = W - x - PAD; }
		text(&font15, s_sys, x, y + 4, w, 1, DIM); text(&font19, s_title, x, y + 25, w, 3, TEXT);
	} else if (s_pid) { text(&font15, "Running", x, y + 18, w, 1, DIM); text(&font19, s_name, x, y + 39, w, 2, TEXT); }
	else text(&font19, "In the menu", x, y + 36, w, 1, TEXT);
	fill(PAD, 152, W - 2 * PAD, 1, LINE); y = 159; w = W - 2 * PAD;

	double up = under(s_root, "/proc/uptime", b, sizeof b) ? atof(b) : 0; long t = (long)up; address(v, sizeof v); draw(&font15, v, NULL, PAD, y, TEXT);
	if (t >= 86400) snprintf(c, sizeof c, "Up %ldd %ld:%02ld", t / 86400, t / 3600 % 24, t / 60 % 60); else snprintf(c, sizeof c, "Up %ld:%02ld:%02ld", t / 3600, t / 60 % 60, t % 60);
	draw(&font15, c, NULL, W - PAD - width(&font15, c, NULL), y, DIM);

	long temp = under(s_root, "/sys/class/thermal/thermal_zone0/temp", b, sizeof b) ? atol(b) / 1000 : -1, khz = under(s_root, "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", b, sizeof b) ? atol(b) : 0;
	y += 24; if (temp >= 0) snprintf(v, sizeof v, "%ld \xC2\xB0""C", temp); else strcpy(v, "--");
	x = draw(&font15, "CPU  ", NULL, PAD, y, DIM); draw(&font15, v, NULL, x, y, temp >= 80 ? HOT : TEXT);      /* 80: from there the chip slows itself down */
	if (khz) snprintf(v, sizeof v, "%.1f GHz", khz / 1e6); else strcpy(v, "--");
	draw(&font15, v, NULL, (W - width(&font15, v, NULL)) / 2, y, TEXT); snprintf(v, sizeof v, "load %d%%", pc[0]); draw(&font15, v, NULL, W - PAD - width(&font15, v, NULL), y, TEXT);
	y += 28;
	for (int i = 0; i < n; i++) {                                 /* one bar for each core: one that is full does not show in the average */
		int slot = (w + 8) / n, bw = slot - 8, bx = PAD + i * slot; fill(bx, y, bw, 12, 0x16243D); fill(bx, y, bw * pc[i + 1] / 100, 12, pc[i + 1] >= 90 ? HOT : ACCENT);
	}
}

/* -- the LCD -- */
#ifdef LX_KMS
static int s_fd = -1, s_light[4], s_nlight; static uint32_t s_fb, s_pitch; static uint8_t *s_map;
static int lcd_open(void)
{
	char p[32];
	for (int i = 0; i < 8; i++) {
		snprintf(p, sizeof p, "/dev/dri/card%d", i); int fd = open(p, O_RDWR | O_CLOEXEC); if (fd < 0) continue;
		drmVersionPtr v = drmGetVersion(fd); bool ok = v && !strcmp(v->name, PANEL_DRIVER); drmFreeVersion(v); if (ok) return fd;
		close(fd);
	}
	return -1;
}
static bool lcd_start(void)
{
	drmModeRes *r = drmModeGetResources(s_fd); drmModeConnector *c = r && r->count_connectors && r->count_crtcs ? drmModeGetConnector(s_fd, r->connectors[0]) : NULL; if (!c || !c->count_modes) return false;
	drmModeModeInfo m = c->modes[0]; uint32_t con = c->connector_id, crtc = r->crtcs[0]; W = m.hdisplay; H = m.vdisplay; drmModeFreeConnector(c); drmModeFreeResources(r);
	struct drm_mode_create_dumb d = { .width = W, .height = H, .bpp = 32 }; if (W < 320 || H < 240 || drmIoctl(s_fd, DRM_IOCTL_MODE_CREATE_DUMB, &d)) return false;
	uint32_t hd[4] = { d.handle }, pt[4] = { d.pitch }, of[4] = { 0 }; struct drm_mode_map_dumb q = { .handle = d.handle }; s_pitch = d.pitch;
	if (drmModeAddFB2(s_fd, W, H, DRM_FORMAT_XRGB8888, hd, pt, of, &s_fb, 0) || drmIoctl(s_fd, DRM_IOCTL_MODE_MAP_DUMB, &q)) return false;
	s_map = mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, s_fd, q.offset); if (s_map == MAP_FAILED) return false;
	memset(s_map, 0, d.size); return !drmModeSetCrtc(s_fd, crtc, s_fb, 0, 0, &con, 1, &m);
}
static void lcd_show(void)
{
	if (!memcmp(s_px, s_was, (size_t)W * H * 4)) return;
	memcpy(s_was, s_px, (size_t)W * H * 4); for (int y = 0; y < H; y++) memcpy(s_map + (size_t)y * s_pitch, s_px + y * W, W * 4);
	drmModeDirtyFB(s_fd, s_fb, NULL, 0);
}
static void light_open(void)                                      /* kept open: later there are no rights to do it */
{
	DIR *d = opendir("/sys/class/backlight"); struct dirent *e; char p[320];
	while (d && (e = readdir(d))) if (*e->d_name != '.' && s_nlight < 4) { snprintf(p, sizeof p, "/sys/class/backlight/%s/bl_power", e->d_name); int fd = open(p, O_WRONLY | O_CLOEXEC); if (fd >= 0) s_light[s_nlight++] = fd; }
	if (d) closedir(d);
}
static void light(bool on) { for (int i = 0; i < s_nlight; i++) if (pwrite(s_light[i], on ? "0" : "4", 1, 0) < 0) {} }
static int lcd(void)
{
	for (int i = 0; (s_fd = lcd_open()) < 0; i++) { if (i == 60 || s_stop) return 0; sleep(1); }
	if (!lcd_start()) { fprintf(stderr, "lx-panel: the LCD does not start: %s\n", strerror(errno)); return 1; }
	light_open(); if (geteuid() == 0 && (setgroups(0, NULL) || setresgid(65534, 65534, 65534) || setresuid(65534, 65534, 65534))) return 1;
	if (!(s_px = calloc(W * H, 4)) || !(s_was = calloc(W * H, 4))) return 1;
	bool first = true; int pc[CPUS + 1]; load(pc); if (nice(10)) {}
	while (!s_stop) { look(); page(); lcd_show(); if (first) light(true); first = false; poll(NULL, 0, 1000); }
	fill(0, 0, W, H, 0); lcd_show(); light(false); return 0;
}
#endif

int main(int c, char **v)
{
	const char *ppm = NULL;
	for (int i = 1; i < c; i++) {
		const char *a = v[i], *b = i + 1 < c ? v[i + 1] : NULL;
		if (!b) { fprintf(stderr, "usage: lx-panel [--sd folder] [--scan lx-scan] [--ppm file [--root folder] [--ip address]]\n"); return 2; }
		if (!strcmp(a, "--sd")) s_sd = b; else if (!strcmp(a, "--scan")) s_scan = b; else if (!strcmp(a, "--ppm")) ppm = b; else if (!strcmp(a, "--root")) s_root = b; else if (!strcmp(a, "--ip")) s_ip = b; else return 2;
		i++;
	}
	struct sigaction s = { .sa_handler = on_signal }; sigaction(SIGTERM, &s, NULL); sigaction(SIGINT, &s, NULL);
	if (ppm) {                                                    /* two looks, as a second apart: a line on standard input, or its end, goes on to the second */
		if (!(s_px = calloc(W * H, 4)) || !(s_was = calloc(W * H, 4))) return 1;
		int pc[CPUS + 1]; load(pc); look(); puts("ready"); fflush(stdout); if (getchar() == EOF) {} look(); page();
		FILE *f = fopen(ppm, "wb"); if (!f) return 1;
		fprintf(f, "P6\n%d %d\n255\n", W, H); for (int i = 0; i < W * H; i++) { fputc(s_px[i] >> 16, f); fputc(s_px[i] >> 8, f); fputc(s_px[i], f); }
		return fclose(f) != 0;
	}
#ifdef LX_KMS
	return lcd();
#else
	fprintf(stderr, "lx-panel: built without a display: use --ppm\n"); return 1;
#endif
}
