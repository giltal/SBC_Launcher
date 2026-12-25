/* lx-core: owns the display, starts apps, always gets the screen back.
 *   lx-core [--headless] [--no-cgroup] [--profile file] [--run lx-run] [--socket path]
 * Commands come as one packet each on a local socket (lx-ctl): words separated by NUL. */
#include "core.h"
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>

profile_t g_profile = { .board = "generic", .max_upscale = 8, .app_mem_mb = 704 };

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
		char k[32], v[96];
		if (sscanf(l, " [%31[^]]", sec) == 1) continue;
		if (sscanf(l, " %31[A-Za-z0-9_] = \"%95[^\"]\"", k, v) != 2 && sscanf(l, " %31[A-Za-z0-9_] = %95[^ #\r\n]", k, v) != 2) continue;
		if (!*sec && !strcmp(k, "id")) snprintf(g_profile.board, sizeof g_profile.board, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "app_plane")) snprintf(g_profile.app_plane, sizeof g_profile.app_plane, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "mode")) snprintf(g_profile.mode, sizeof g_profile.mode, "%.31s", v);
		if (!strcmp(sec, "display") && !strcmp(k, "max_upscale")) g_profile.max_upscale = atoi(v);
		if (!strcmp(sec, "memory") && !strcmp(k, "app_mb")) g_profile.app_mem_mb = atoi(v);
	}
	fclose(f);
	if (g_profile.max_upscale < 1 || g_profile.app_mem_mb < 16) { logf_("%s: bad value", path); return -1; }
	return 0;
}

/* -- control clients: at most a few, one of them may follow the app -- */
enum { MAX_CLIENTS = 8 };
static int s_listen = -1, s_client[MAX_CLIENTS], s_follow = -1;
static bool s_quit;
static pid_t s_shot; static int s_shot_client = -1;

static void drop(int i)
{
	if (s_shot_client == s_client[i]) s_shot_client = -1;
	if (s_follow == s_client[i]) s_follow = -1;
	close(s_client[i]); s_client[i] = -1;
}
static void reply(int fd, const char *fmt, ...)
{
	char b[1024]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
	if (n >= (int)sizeof b) n = sizeof b - 1;
	send(fd, b, n, MSG_NOSIGNAL | MSG_DONTWAIT);
}
void ctl_app_log(const char *l, size_t n)
{
	if (s_follow >= 0) reply(s_follow, "L%.*s", (int)n, l); else fprintf(stderr, "app: %.*s\n", (int)n, l);
}
void ctl_app_ended(const app_result_t *r)
{
	char b[400];
	snprintf(b, sizeof b, "exit %d signal %d forced %d oom %d frames %ld ms %d%s%s", r->code, r->signal, r->forced, r->oom, r->frames, r->run_ms,
		*r->why ? " why " : "", r->why);
	if (s_follow >= 0) { reply(s_follow, "E%s", b); s_follow = -1; } else logf_("app ended: %s", b);
}

void ctl_child_ended(pid_t p, int st)
{
	if (p != s_shot) return;
	s_shot = 0;
	if (s_shot_client >= 0) { if (st) reply(s_shot_client, "Xcannot write the picture"); else reply(s_shot_client, "O%dx%d", g_disp_w, g_disp_h); }
	s_shot_client = -1;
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
		if (r) reply(fd, "X%s", strerror(-r)); else s_follow = fd;       /* its log lines, then its end */
	} else if (!strcmp(a[0], "stop")) { app_stop(c > 1 ? atoi(a[1]) : 2000); reply(fd, "O"); }
	else if (!strcmp(a[0], "freeze") || !strcmp(a[0], "thaw")) { int r = app_freeze(a[0][0] == 'f'); if (r) reply(fd, "X%s", strerror(-r)); else reply(fd, "O"); }
	else if (!strcmp(a[0], "shot") && c > 1) {
		pid_t p = s_shot ? (errno = EBUSY, -1) : display_shot(a[1]);
		if (p < 0) reply(fd, "X%s", strerror(errno)); else { s_shot = p; s_shot_client = fd; }
	}
	else if (!strcmp(a[0], "status")) {
		char s[300]; app_status(s, sizeof s);
		reply(fd, "O%s visible %s buffers %d total_frames %lu replaced %lu rss_kb %ld fds %d", s, display_app_visible() ? "app" : "home", display_app_buffers(), g_frames, g_replaced, rss_kb(), open_fds());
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

int main(int argc, char **argv)
{
	bool headless = false, cg = true; const char *run = "/usr/libexec/lx-run", *sock = "/run/lx-core.sock", *prof = NULL;
	for (int i = 1; i < argc; i++) {
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(argv[i], "--headless")) headless = true;
		else if (!strcmp(argv[i], "--no-cgroup")) cg = false;
		else if (!strcmp(argv[i], "--profile") && v) { prof = v; i++; }
		else if (!strcmp(argv[i], "--run") && v) { run = v; i++; }
		else if (!strcmp(argv[i], "--socket") && v) { sock = v; i++; }
		else { fprintf(stderr, "lx-core: unknown option %s\n", argv[i]); return 2; }
	}
	setvbuf(stderr, NULL, _IOLBF, 0);
	for (int i = 0; i < MAX_CLIENTS; i++) s_client[i] = -1;
	if (prof && load_profile(prof)) return 1;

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
	if (display_init(be)) { logf_("no display (%s)", be->name); return 1; }
	if (app_init(run, cg ? "/sys/fs/cgroup/sbc-apps" : NULL)) return 1;
	if ((s_listen = listen_on(sock)) < 0) { logf_("%s: %s", sock, strerror(errno)); return 1; }
	logf_("ready: %s, board %s", be->name, g_profile.board);

	while (!s_quit) {
		struct pollfd p[4 + 2 + MAX_CLIENTS]; int n = 0;
		n += display_pollfd(p + n);
		p[n++] = (struct pollfd){ sfd, POLLIN, 0 }; p[n++] = (struct pollfd){ s_listen, POLLIN, 0 };
		int a0 = n, an = app_pollfds(p + n), c0 = n += an;
		for (int i = 0; i < MAX_CLIENTS; i++) p[n++] = (struct pollfd){ s_client[i], POLLIN, 0 };    /* -1 is ignored */
		if (poll(p, n, app_tick()) < 0 && errno != EINTR) { logf_("poll: %s", strerror(errno)); break; }
		if (p[0].revents) display_dispatch();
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
	logf_("ending");
	app_shutdown(); display_close(); unlink(sock);
	return 0;
}
