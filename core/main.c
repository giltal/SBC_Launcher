/* lx-core: owns the display, starts apps, always gets the screen back.
 *   lx-core [--headless] [--no-cgroup] [--profile file] [--run lx-run] [--socket path] [--maps folder with gamepads.txt]
 *           [--crashes folder for crash reports] [--home-text file with the board's address, shown in Settings]
 *           [--sd the card, /sd] [--data folder for the settings, /data] [--scan lx-scan]
 *           [--update lx-update]
 *           [--setup file that says how far the card is, "making", "ready" or "failed <why>": a new system then begins with the setup]
 *           [--espnow lx-espnow]
 *           [--sys the kernel's /sys, for tests]
 *           [--store lx-store] [--store-conf its address and keys; store.conf in the data folder goes before it]
 *           [--log file, kept below 1 MB] [--ready file to make when the first picture is on the screen]
 * Exit code 3: there is no monitor.
 * Commands come as one packet each on a local socket (lx-ctl): words separated by NUL. */
#include "core.h"
#include <fcntl.h>
#include <malloc.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>

profile_t g_profile = { .board = "generic", .max_upscale = 8, .app_mem_mb = 704, .safe_w = 640, .safe_h = 480 };

int64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
void logf_(const char *fmt, ...)
{
	char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
	fprintf(stderr, "lx-core: %s\n", b);
}

/* The few lines of TOML a profile uses: [section], key = "text" or number, # comments */
static int load_profile(const char *path)
{
	FILE *f = fopen(path, "r"); char l[256], sec[32] = "";
	if (!f) { logf_("%s: %s", path, strerror(errno)); return -1; }
	while (fgets(l, sizeof l, f)) {
		char k[32], v[160];
		if (sscanf(l, " [%31[^]]", sec) == 1) continue;
		if (sscanf(l, " %31[A-Za-z0-9_] = \"%159[^\"]\"", k, v) != 2 && sscanf(l, " %31[A-Za-z0-9_] = %159[^ #\r\n]", k, v) != 2) continue;
		if (!*sec && !strcmp(k, "name")) snprintf(g_profile.name, sizeof g_profile.name, "%.47s", v);
		if (!*sec && !strcmp(k, "id")) snprintf(g_profile.board, sizeof g_profile.board, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "app_plane")) snprintf(g_profile.app_plane, sizeof g_profile.app_plane, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "menu_plane")) snprintf(g_profile.menu_plane, sizeof g_profile.menu_plane, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "mode")) snprintf(g_profile.mode, sizeof g_profile.mode, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "max_upscale")) g_profile.max_upscale = atoi(v);
		if (!strcmp(sec, "sound") && !strcmp(k, "device")) snprintf(g_profile.sound, sizeof g_profile.sound, "%.127s", v);
		if (!*sec && !strcmp(k, "tier")) g_profile.tier = atoi(v);
		if (!strcmp(sec, "gpu") && !strcmp(k, "safe_size")) sscanf(l, " safe_size = [%d , %d", &g_profile.safe_w, &g_profile.safe_h);
		if (!strcmp(sec, "gpu") && !strcmp(k, "env") && strchr(v, '=')) snprintf(g_profile.gpu_env, sizeof g_profile.gpu_env, "%.159s", v);
		if (!strcmp(sec, "radio") && !strcmp(k, "espnow")) snprintf(g_profile.espnow, sizeof g_profile.espnow, "%.95s", v);
		if (!strcmp(sec, "radio") && !strcmp(k, "espnow_max")) g_profile.espnow_max = atoi(v);
		if (!strcmp(sec, "radio") && !strcmp(k, "bluetooth_stops_24ghz")) g_profile.bt_stops_24ghz = !strcmp(v, "true");
		if (!strcmp(sec, "clocks") && !strcmp(k, "gpu") && !strchr(v, '/')) snprintf(g_profile.gpu_clock, sizeof g_profile.gpu_clock, "%.47s", v);
		if (!strcmp(sec, "clocks") && !strcmp(k, "steady_mhz")) g_profile.steady_mhz = atoi(v);
		if (!strcmp(sec, "memory") && !strcmp(k, "app_mb")) g_profile.app_mem_mb = atoi(v);
	}
	fclose(f);
	if (g_profile.max_upscale < 1 || g_profile.app_mem_mb < 16 || g_profile.safe_w < 1 || g_profile.safe_h < 1) { logf_("%s: bad value", path); return -1; }
	return 0;
}

/* -- control clients: at most a few, one of them may follow the app -- */
enum { MAX_CLIENTS = 8 };
static int s_listen = -1, s_client[MAX_CLIENTS], s_follow = -1;     /* s_follow: who started the app and waits for its end */
static bool s_sub[MAX_CLIENTS];                              /* "log": these hear from every app */
static bool s_quit;
static struct { pid_t pid; int client; } s_job[2] = { { 0, -1 }, { 0, -1 } };     /* a screenshot, a recording: written by a child */

static void drop(int i)
{
	for (int k = 0; k < 2; k++) if (s_job[k].client == s_client[i]) s_job[k].client = -1;
	if (s_follow == s_client[i]) s_follow = -1;
	close(s_client[i]); s_client[i] = -1; s_sub[i] = false;
}
static void reply(int fd, const char *fmt, ...)
{
	char b[4096]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
	if (n >= (int)sizeof b) n = sizeof b - 1;
	send(fd, b, n, MSG_NOSIGNAL | MSG_DONTWAIT);
}
static const char *s_log, *s_ready;
static void log_open(void)
{
	int fd = open(s_log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
	if (fd >= 0) { dup2(fd, 2); close(fd); }
}
static void log_check(void)                                       /* it is in memory, and apps may say a lot */
{
	struct stat st; char old[300];
	if (!s_log || fstat(2, &st) || st.st_size < 512 * 1024) return;
	snprintf(old, sizeof old, "%s.old", s_log); rename(s_log, old); log_open();
}
void ctl_first_picture(void)
{
	if (!s_ready) return;
	int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);             /* the kernel log knows the time since power-on */
	if (fd >= 0) { if (write(fd, "lx-core: first picture on the screen\n", 37) < 0) {} close(fd); }
	if ((fd = open(s_ready, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0) close(fd);
}

static void tell(const char *fmt, const char *a, int n, const char *b)
{
	for (int i = 0; i < MAX_CLIENTS; i++) if (s_sub[i]) reply(s_client[i], fmt, n, a, b);
}

/* The last thing an app said, and how it ended badly: kept for "crash", and written beside the apps for the PC to read */
static char s_tail[2048], s_crash[3584]; static size_t s_tail_n; static const char *s_crash_dir;
static void remember(const char *l, size_t n)
{
	if (n > sizeof s_tail / 2) n = sizeof s_tail / 2;
	while (s_tail_n + n + 1 >= sizeof s_tail) {                 /* the oldest line goes */
		char *e = memchr(s_tail, '\n', s_tail_n); size_t k = e ? (size_t)(e + 1 - s_tail) : s_tail_n;
		memmove(s_tail, s_tail + k, s_tail_n -= k);
	}
	memcpy(s_tail + s_tail_n, l, n); s_tail_n += n; s_tail[s_tail_n++] = '\n'; s_tail[s_tail_n] = 0;
}
static void crashed(const char *path, const char *how)
{
	const char *n = strrchr(path, '/'); n = n ? n + 1 : path;
	int len = snprintf(s_crash, sizeof s_crash, "%.900s\n%.400s\nboard %s\n--- last lines\n%s", path, how, g_profile.board, s_tail);
	if (len >= (int)sizeof s_crash) len = sizeof s_crash - 1;
	if (fork()) return;                                            /* a slow card must not hold up the screen */
	char f[256]; mkdir(s_crash_dir, 0755); snprintf(f, sizeof f, "%.200s.txt", n);
	int dir = open(s_crash_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);      /* an app may have put a link there */
	int fd = openat(dir, f, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK, 0644);
	_exit(fd < 0 || write(fd, s_crash, len) != len);
}

const char *ctl_crash(void) { return s_crash; }
void ctl_app_started(const char *path) { s_tail_n = 0; *s_tail = 0; ui_app_started(path); tell("B%.*s%s", path, 1000, ""); }
void ctl_app_log(const char *l, size_t n)
{
	remember(l, n); tell("L%.*s%s", l, n, "");
	if (s_follow >= 0) reply(s_follow, "L%.*s", (int)n, l); else fprintf(stderr, "app: %.*s\n", (int)n, l);
}
void ctl_app_ended(const char *path, const app_result_t *r)
{
	char b[400];
	snprintf(b, sizeof b, "exit %d signal %d forced %d oom %d frames %ld ms %d%s%s", r->code, r->signal, r->forced, r->oom, r->frames, r->run_ms,
		*r->why ? " why " : "", r->why);
	if (r->signal || r->forced || r->oom) crashed(path, b);
	ui_app_ended(path, r);
	tell("E%.*s%s", b, 400, "");
	if (s_follow >= 0) { reply(s_follow, "E%s", b); s_follow = -1; } else logf_("app ended: %s", b);
}

void ctl_child_ended(pid_t p, int st)
{
	if (ui_child_ended(p, st)) return;
	for (int k = 0; k < 2; k++) if (p == s_job[k].pid) {
		int c = s_job[k].client; s_job[k].pid = 0; s_job[k].client = -1;
		if (c >= 0) { if (st) reply(c, "Xcannot write the file"); else if (k) reply(c, "O"); else reply(c, "O%dx%d", g_disp_w, g_disp_h); }
	}
}

static long rss_kb(void) { long a, b = 0; FILE *f = fopen("/proc/self/statm", "r"); if (f) { if (fscanf(f, "%ld %ld", &a, &b) != 2) b = 0; fclose(f); } return b * (sysconf(_SC_PAGESIZE) / 1024); }
static int open_fds(void) { int n = 0; for (int i = 0; i < 1024; i++) n += fcntl(i, F_GETFD) >= 0; return n; }

static void command(int fd, char *b, size_t n)
{
	char *a[32]; int c = 0;
	for (size_t i = 0; i < n && c < 31;) { a[c++] = b + i; i += strlen(b + i) + 1; }
	if (!c) { reply(fd, "Xempty command"); return; }
	if (!strcmp(a[0], "run") && c > 1) {
		int r = app_start(c - 1, a + 1);
		if (r) reply(fd, "X%s", strerror(-r)); else { s_follow = fd; reply(fd, "S"); }       /* then its log lines, then its end */
	} else if (!strcmp(a[0], "stop")) { app_stop(c > 1 ? atoi(a[1]) : 2000); reply(fd, "O"); }
	else if (!strcmp(a[0], "freeze") || !strcmp(a[0], "thaw")) { int r = app_freeze(a[0][0] == 'f'); if (r) reply(fd, "X%s", strerror(-r)); else reply(fd, "O"); }
	else if (!strcmp(a[0], "shot") && c > 1) {
		pid_t p = s_job[0].pid ? (errno = EBUSY, -1) : display_shot(a[1], true);
		if (p < 0) reply(fd, "X%s", strerror(errno)); else { s_job[0].pid = p; s_job[0].client = fd; }
	}
	else if (!strcmp(a[0], "record") && c > 2) { if (s_job[1].pid || audio_record(a[1], atoi(a[2]))) reply(fd, "X%s", s_job[1].pid ? "busy" : strerror(errno)); else s_job[1].client = fd; }
	else if (!strcmp(a[0], "volume") && c > 1) { audio_volume(atoi(a[1])); reply(fd, "O"); }
	else if (!strcmp(a[0], "input") && c > 1) { int r = input_inject(c - 1, a + 1); if (r) reply(fd, "X%s", strerror(-r)); else reply(fd, "O"); }
	else if (!strcmp(a[0], "inputs")) { char s[600]; input_status(s, sizeof s); reply(fd, "O%s", s); }
	else if (!strcmp(a[0], "log")) { for (int i = 0; i < MAX_CLIENTS; i++) if (s_client[i] == fd) s_sub[i] = true; reply(fd, "S"); }
	else if (!strcmp(a[0], "crash")) { if (c > 1 && !strcmp(a[1], "clear")) *s_crash = 0; reply(fd, "O%s", s_crash); }
	else if (!strcmp(a[0], "home")) { ui_text_changed(); reply(fd, "O"); }
	else if (!strcmp(a[0], "card")) { input_reload(); ui_card(); reply(fd, "O"); }
	else if (!strcmp(a[0], "screen")) { char s[2000]; ui_status(s, sizeof s); reply(fd, "O%s", s); }
	else if (!strcmp(a[0], "info")) reply(fd, "Oboard %s width %d height %d hz %d", g_profile.board, g_disp_w, g_disp_h, g_disp_hz);
	else if (!strcmp(a[0], "status")) {
		char s[1200], u[100]; app_status(s, sizeof s); audio_status(u, sizeof u);
		reply(fd, "O%s %s visible %s buffers %d total_frames %lu replaced %lu present_us %llu rss_kb %ld fds %d clock %s", s, u, display_app_visible() ? "app" : "home", display_app_buffers(), g_frames, g_replaced, (unsigned long long)g_present_us, rss_kb(), open_fds(), clock_name());
	} else if (!strcmp(a[0], "quit")) { s_quit = true; reply(fd, "O"); }
	else reply(fd, "Xunknown command");
}

static int listen_on(const char *path)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (strlen(path) >= sizeof a.sun_path) return -1;
	strcpy(a.sun_path, path); unlink(path);
	int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	mode_t m = umask(0177);                                       /* root only: no app may give commands */
	int r = fd < 0 || bind(fd, (void *)&a, sizeof a) || listen(fd, 4) ? -1 : 0;
	umask(m);
	return r ? -1 : fd;
}

const char *g_sd = "/sd";
int main(int argc, char **argv)
{
	ui_paths_t up = { "/sd", "/data", "/usr/libexec/lx-scan", NULL, NULL, "/usr/share/lx/icons", NULL };
	bool headless = false, cg = true; const char *run = "/usr/libexec/lx-run", *sock = "/run/lx-core.sock", *prof = NULL, *maps = "/usr/share/lx", *wifi = "/run/wpa_supplicant", *bt = "/usr/libexec/lx-bt", *st = "/usr/libexec/lx-store", *stc = "/usr/share/lx/store.conf", *su = "/usr/sbin/lx-update", *sys = "/sys", *espn = "/usr/libexec/lx-espnow";
	for (int i = 1; i < argc; i++) {
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(argv[i], "--headless")) headless = true;
		else if (!strcmp(argv[i], "--no-cgroup")) cg = false;
		else if (!strcmp(argv[i], "--profile") && v) { prof = v; i++; }
		else if (!strcmp(argv[i], "--run") && v) { run = v; i++; }
		else if (!strcmp(argv[i], "--socket") && v) { sock = v; i++; }
		else if (!strcmp(argv[i], "--maps") && v) { maps = v; i++; }
		else if (!strcmp(argv[i], "--home-text") && v) { up.text = v; i++; }
		else if (!strcmp(argv[i], "--sd") && v) { up.sd = g_sd = v; i++; }
		else if (!strcmp(argv[i], "--data") && v) { up.data = v; i++; }
		else if (!strcmp(argv[i], "--scan") && v) { up.scan = v; i++; }
		else if (!strcmp(argv[i], "--icons") && v) { up.icons = v; i++; }
		else if (!strcmp(argv[i], "--log") && v) { s_log = v; i++; }
		else if (!strcmp(argv[i], "--ready") && v) { s_ready = v; i++; }
		else if (!strcmp(argv[i], "--once") && v) { up.boot = v; i++; }        /* made when the app of "At boot" was seen to; without it none starts */
		else if (!strcmp(argv[i], "--setup") && v) { up.setup = v; i++; }
		else if (!strcmp(argv[i], "--bt") && v) { bt = v; i++; }
		else if (!strcmp(argv[i], "--espnow") && v) { espn = v; i++; }
		else if (!strcmp(argv[i], "--store") && v) { st = v; i++; }
		else if (!strcmp(argv[i], "--store-conf") && v) { stc = v; i++; }
		else if (!strcmp(argv[i], "--update") && v) { su = v; i++; }
		else if (!strcmp(argv[i], "--sys") && v) { sys = v; i++; }
		else if (!strcmp(argv[i], "--wifi") && v) { wifi = v; i++; }
		else if (!strcmp(argv[i], "--crashes") && v) { s_crash_dir = v; i++; }
		else { fprintf(stderr, "lx-core: unknown option %s\n", argv[i]); return 2; }
	}
	static char cr[120]; if (!s_crash_dir) { snprintf(cr, sizeof cr, "%s/crash_reports", g_sd); s_crash_dir = cr; }
	if (s_log) log_open();
	setvbuf(stderr, NULL, _IOLBF, 0);
	mallopt(M_MMAP_THRESHOLD, 1 << 20);                           /* a freed screenshot goes back to the system, always */
	for (int i = 0; i < MAX_CLIENTS; i++) s_client[i] = -1;
	if (prof && load_profile(prof)) return 1;
	clock_init(sys);

	sigset_t ss; sigemptyset(&ss); sigaddset(&ss, SIGCHLD); sigaddset(&ss, SIGTERM); sigaddset(&ss, SIGINT); sigaddset(&ss, SIGHUP);
	sigprocmask(SIG_BLOCK, &ss, NULL);
	signal(SIGPIPE, SIG_IGN);
	int sfd = signalfd(-1, &ss, SFD_CLOEXEC | SFD_NONBLOCK);
	const backend_t *be = &backend_headless;
#ifdef LX_KMS
	if (!headless) be = &backend_kms;
#else
	if (!headless) { logf_("built without a display: use --headless"); return 1; }
#endif
	int d = display_init(be);
	if (d) { logf_(d == -2 ? "no monitor (%s)" : "no display (%s)", be->name); return d == -2 ? 3 : 1; }
	wifi_init(wifi); bt_init(bt); store_init(st, stc, up.data); sysup_init(su);
	if (ui_init(&up)) return 1;
	static char own[120]; snprintf(own, sizeof own, "%s/config", g_sd);
	if (input_init(!headless, own, maps, &ui_input)) { logf_("no input: %s", strerror(errno)); return 1; }
	if (app_init(run, cg ? "/sys/fs/cgroup/sbc-apps" : NULL, up.data, espn, wifi)) return 1;
	if ((s_listen = listen_on(sock)) < 0) { logf_("%s: %s", sock, strerror(errno)); return 1; }
#ifdef LX_KMS
	if (audio_init(headless || !*g_profile.sound ? NULL : &audio_alsa)) return 1;
#else
	if (audio_init(NULL)) return 1;
#endif
	logf_("ready: %s, board %s", be->name, g_profile.board);

	while (!s_quit) {
		log_check();
		struct pollfd p[10 + 2 + MAX_CLIENTS + INPUT_MAX_FDS]; int n = 0;
		n += display_pollfd(p + n);
		p[n++] = (struct pollfd){ sfd, POLLIN, 0 }; p[n++] = (struct pollfd){ s_listen, POLLIN, 0 }; n += audio_pollfd(p + n); n += ui_pollfd(p + n); n += wifi_pollfd(p + n); n += bt_pollfd(p + n); n += store_pollfd(p + n); n += sysup_pollfd(p + n);
		int a0 = n, an = app_pollfds(p + n), c0 = n += an;
		for (int i = 0; i < MAX_CLIENTS; i++) p[n++] = (struct pollfd){ s_client[i], POLLIN, 0 };    /* -1 is ignored */
		int f0 = n; n += display_fence(p + n);
		int i0 = n; n += input_pollfds(p + n);
		int t1 = app_tick(), t2 = input_tick(), t3 = ui_tick(), t4 = wifi_tick(), t5 = bt_tick();
		if (t3 < 0 || (t4 >= 0 && t4 < t3)) t3 = t4;
		if (t3 < 0 || (t5 >= 0 && t5 < t3)) t3 = t5;
		if (t2 < 0 || (t3 >= 0 && t3 < t2)) t2 = t3;
		if (poll(p, n, t1 < 0 ? t2 : t2 < 0 || t1 < t2 ? t1 : t2) < 0 && errno != EINTR) { logf_("poll: %s", strerror(errno)); break; }
		if (p[0].revents) display_dispatch();
		if (p[f0].revents) display_fence_done();
		input_dispatch(p + i0, n - i0);
		if (p[3].revents) { pid_t r = audio_recorded(); if (r > 0) s_job[1].pid = r; }
		if (p[4].revents) ui_dispatch();
		if (p[5].revents) wifi_dispatch();
		if (p[6].revents) bt_dispatch();
		if (p[7].revents) store_dispatch();
		if (p[8].revents) sysup_dispatch();
		app_dispatch(p + a0, an);
		if (p[1].revents) {
			struct signalfd_siginfo si; bool chld = false;
			while (read(sfd, &si, sizeof si) == sizeof si) { if (si.ssi_signo == SIGCHLD) chld = true; else s_quit = true; }
			if (chld) app_reap();
		}
		for (int i = 0; i < MAX_CLIENTS; i++) if (p[c0 + i].revents && s_client[i] >= 0 && s_client[i] == p[c0 + i].fd) {
			char b[8192]; ssize_t r = recv(s_client[i], b, sizeof b - 1, MSG_DONTWAIT);
			if (r > 0) { b[r] = 0; command(s_client[i], b, r); } else if (r == 0 || errno != EAGAIN) drop(i);
		}
		if (p[2].revents) {
			int fd = accept4(s_listen, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK), i = 0;
			while (i < MAX_CLIENTS && s_client[i] >= 0) i++;
			if (fd >= 0) { if (i < MAX_CLIENTS) s_client[i] = fd; else close(fd); }
		}
	}
	logf_("ending"); ui_quit();
	app_shutdown(); audio_quit(); display_close(); unlink(sock);
	return 0;
}
