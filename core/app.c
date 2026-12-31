/* The app manager: starts lx-run for one app at a time, and takes everything back when it ends. */
#include "core.h"
#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>

enum { APP_UID = 65534, APP_GID = 65534, KILL_AFTER_EXIT_MS = 1000 };
#define EXIT_RELAUNCH 0x52454C41                 /* PAPP_EXIT_RELAUNCH */
#define EXIT_OPEN 0x4F50454E                     /* PAPP_EXIT_OPEN_APP */

static const char *s_data = "/data"; static char s_cache[200];                        /* "MESA_SHADER_CACHE_DIR=..." */
static const char *s_espn, *s_wifi; static bool s_radio;      /* lx-espnow; this app has asked for it */
static const char *s_run, *s_cg_root;            /* s_cg_root: our control group for apps, or NULL */
static char s_cg[160];                           /* the running app's */
static pid_t s_pid;                              /* 0 = no app */
static bool s_reaped, s_frozen;
static int s_sock = -1, s_log = -1, s_status;
static int64_t s_start, s_deadline;              /* of the grace time; 0 = none */
static unsigned long s_frames0;
static app_result_t s_res;
static char s_line[512]; static size_t s_len;
static char *s_path;                             /* for RELAUNCH */
static unsigned s_launches; static uint32_t s_menu;
static char *s_next, *s_next_arg, *s_back, *s_back_arg; static bool s_back_new;     /* UI open_app: what to run next, and what to come back to */

static int wr(const char *dir, const char *file, const char *text)
{
	char p[256]; snprintf(p, sizeof p, "%s/%s", dir, file);
	int fd = open(p, O_WRONLY | O_CLOEXEC); if (fd < 0) return -1;
	int r = write(fd, text, strlen(text)) == (ssize_t)strlen(text) ? 0 : -1, e = errno;
	close(fd); errno = e;
	return r;
}
static long rd_key(const char *dir, const char *file, const char *key)
{
	char p[256], b[1024]; snprintf(p, sizeof p, "%s/%s", dir, file);
	int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return -1;
	ssize_t n = read(fd, b, sizeof b - 1); close(fd);
	if (n < 0) return -1;
	b[n] = 0;
	if (!key) return atol(b);
	size_t k = strlen(key);
	for (char *l = b; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) if (!strncmp(l, key, k) && l[k] == ' ') return atol(l + k);
	return -1;
}

static int kill_group(void)
{
	if (s_cg_root) return wr(s_cg, "cgroup.kill", "1");
	return s_reaped ? 0 : kill(s_pid, SIGKILL);
}

/* Compiled shaders are kept between starts. The folder belongs to the apps' user, like nothing else in data.
 * Not at the start of lx-core: data is mounted only after that. */
static void shader_folder(void)
{
	char c[160]; snprintf(c, sizeof c, "%.140s/shaders", s_data); *s_cache = 0;
	if ((mkdir(c, 0700) == 0 || errno == EEXIST) && (geteuid() || lchown(c, APP_UID, APP_GID) == 0)) snprintf(s_cache, sizeof s_cache, "MESA_SHADER_CACHE_DIR=%s", c);
	else logf_("%s: %s", c, strerror(errno));
}

int app_init(const char *run, const char *root, const char *data, const char *espnow, const char *wifi)
{
	s_run = run; s_cg_root = root; s_espn = espnow; s_wifi = wifi;
	s_data = data;
	if (!root) return 0;
	if (mkdir(root, 0755) && errno != EEXIST) { logf_("%s: %s", root, strerror(errno)); return -1; }
	/* Limits work only if every level above hands the controllers down */
	char up[160]; snprintf(up, sizeof up, "%s", root); *strrchr(up, '/') = 0;
	if (wr(up, "cgroup.subtree_control", "+memory +pids") || wr(root, "cgroup.subtree_control", "+memory +pids")) {
		logf_("%s: no memory and pids controllers: %s", root, strerror(errno)); return -1;
	}
	/* What a crashed lx-core left behind */
	DIR *d = opendir(root); struct dirent *e;
	while (d && (e = readdir(d))) if (!strncmp(e->d_name, "app", 3)) {
		snprintf(s_cg, sizeof s_cg, "%.100s/%.40s", root, e->d_name);
		wr(s_cg, "cgroup.kill", "1");
		for (int i = 0; i < 200 && rmdir(s_cg); i++) usleep(5000);
	}
	if (d) closedir(d);
	return 0;
}

static int make_group(void)
{
	char v[32];
	snprintf(s_cg, sizeof s_cg, "%.100s/app%u", s_cg_root, s_launches);
	if (mkdir(s_cg, 0755)) return -1;
	snprintf(v, sizeof v, "%lld", g_profile.app_mem_mb * 1048576LL);
	if (wr(s_cg, "memory.max", v) || wr(s_cg, "memory.oom.group", "1") || wr(s_cg, "pids.max", "64")) { int e = errno; rmdir(s_cg); errno = e; return -1; }
	wr(s_cg, "memory.swap.max", "0");            /* not there without swap support */
	return 0;
}

static void child(int sock, int logw, int drm, pid_t core, char **argv) __attribute__((noreturn));
static void child(int sock, int logw, int drm, pid_t core, char **argv)
{
	static char *env[] = { "PATH=/usr/bin:/bin", "HOME=/tmp", "LANG=C.UTF-8", "MESA_SHADER_CACHE_MAX_SIZE=32M", [12] = NULL };
	const char *m; static char mem[200];
	if (s_cg_root && wr(s_cg, "cgroup.procs", "0")) { m = "control group"; goto bad; }
	/* Move the descriptors out of the way of 0..4 first */
	sock = fcntl(sock, F_DUPFD, 10); logw = fcntl(logw, F_DUPFD, 10); if (drm >= 0) drm = fcntl(drm, F_DUPFD, 10);
	int null = open("/dev/null", O_RDONLY);
	dup2(null, 0); dup2(logw, 1); dup2(logw, 2); dup2(sock, LX_FD_SOCKET);
	if (drm >= 0) dup2(drm, LX_FD_DRM); else close(LX_FD_DRM);
	close_range(LX_FD_DRM + 1, ~0u, 0);
	setsid();
	struct rlimit nice_ = { 30, 30 }, core_ = { 0, 0 }, files = { 256, 256 };      /* threads may go up to nice -10 */
	setrlimit(RLIMIT_NICE, &nice_); setrlimit(RLIMIT_CORE, &core_); setrlimit(RLIMIT_NOFILE, &files);
	if (geteuid() == 0 && (setgroups(0, NULL) || setresgid(APP_GID, APP_GID, APP_GID) || setresuid(APP_UID, APP_UID, APP_UID))) { m = "giving up rights"; goto bad; }
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) { m = "no_new_privs"; goto bad; }
	prctl(PR_SET_PDEATHSIG, SIGKILL);            /* after the change of user, which clears it */
	if (getppid() != core) _exit(127);           /* lx-core died before that */
	sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
	signal(SIGPIPE, SIG_DFL);
	int e = 4;
	if (*s_cache) env[e++] = s_cache;
	for (char *v = strtok(g_profile.gpu_env, " "); v && e < 11; v = strtok(NULL, " ")) env[e++] = v;      /* a copy: this is the child */
	if (s_cg_root) { snprintf(mem, sizeof mem, "LX_CGROUP=%s", s_cg); env[e] = mem; }
	if (chdir("/tmp")) { m = "/tmp"; goto bad; }
	execve(s_run, argv, env);
	m = s_run;
bad:	dprintf(2, "lx-core: %s: %s\n", m, strerror(errno));
	_exit(127);
}

int app_start(int argc, char **argv)
{
	if (s_pid) return -EBUSY;
	if (argc < 1 || argc > 30) return -EINVAL;
	int sv[2] = { -1, -1 }, lp[2] = { -1, -1 }, drm = -1, err;
	char *av[34] = { "lx-run" };
	for (int i = 0; i < argc; i++) av[i + 1] = argv[i];
	s_launches++; shader_folder();
	if (s_cg_root && make_group()) return -errno;
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) || pipe2(lp, O_CLOEXEC)) goto fail;
	drm = display_app_fd();
	lx_msg_t w = { .type = LX_WELCOME, .welcome = { .version = LX_PROTO_VERSION, .width = g_disp_w, .height = g_disp_h, .refresh_hz = g_disp_hz,
		.max_upscale = g_profile.max_upscale, .mem_limit = g_profile.app_mem_mb * 1048576ull, .audio_rate = AUDIO_RATE, .safe_w = g_profile.safe_w, .safe_h = g_profile.safe_h, .tier = g_profile.tier } };
	memcpy(w.welcome.board, g_profile.board, sizeof w.welcome.board); snprintf(w.welcome.sd, sizeof w.welcome.sd, "%s", g_sd);
	if (lx_send(sv[0], &w, input_shm(), 0)) goto fail;
	pid_t me = getpid();
	s_pid = fork();
	if (s_pid < 0) { s_pid = 0; goto fail; }
	if (!s_pid) child(sv[1], lp[1], drm, me, av);
	close(sv[1]); close(lp[1]); if (drm >= 0) close(drm);
	s_sock = sv[0]; s_log = lp[0];
	fcntl(s_sock, F_SETFL, O_NONBLOCK); fcntl(s_log, F_SETFL, O_NONBLOCK);
	s_reaped = s_frozen = s_radio = false; s_deadline = 0; s_len = 0; s_status = 0;
	s_start = now_us(); s_frames0 = g_frames; s_menu = 0;
	s_res = (app_result_t){ .running = true };
	if (argv[0] != s_path) { free(s_path); s_path = strdup(argv[0]); }
	input_focus(true);                           /* what is still pressed from the menu is not for it */
	ctl_app_started(s_path);
	return 0;
fail:	err = errno;
	for (int i = 0; i < 2; i++) { if (sv[i] >= 0) close(sv[i]); if (lp[i] >= 0) close(lp[i]); }
	if (drm >= 0) close(drm);
	if (s_cg_root) rmdir(s_cg);
	return -err;
}

uint32_t app_menu(void) { return s_pid ? s_menu : 0; }
bool app_running(void) { return s_pid != 0; }
bool app_frozen(void) { return s_pid && s_frozen; }
bool app_stopping(void) { return s_pid && (s_deadline || s_reaped); }

int app_freeze(bool on)
{
	if (!s_pid) return -ESRCH;
	if (s_cg_root ? wr(s_cg, "cgroup.freeze", on ? "1" : "0") : kill(s_pid, on ? SIGSTOP : SIGCONT)) return -errno;
	s_frozen = on;
	audio_hold(on); input_focus(!on && !ui_asking()); clock_on(!on);
	return 0;
}

void app_stop(int grace_ms)
{
	if (!s_pid) return;
	if (s_frozen) app_freeze(false);
	lx_msg_t m = { .type = LX_EXIT_REQUEST, .exit_request = { grace_ms } };
	if (s_sock >= 0) lx_send(s_sock, &m, -1, MSG_DONTWAIT);
	int64_t t = now_us() + grace_ms * 1000LL;
	if (!s_deadline || t < s_deadline) s_deadline = t;
}

void app_buffer_released(uint32_t id, int64_t shown)
{
	lx_msg_t m = { .type = LX_RELEASED, .released = { .id = id, .shown_us = shown } };
	if (s_sock >= 0) lx_send(s_sock, &m, -1, MSG_DONTWAIT);     /* full = it reads nothing: its own loss */
}

void app_answer(int what, int index)
{
	lx_msg_t m = { .type = LX_ANSWER, .answer = { what, index } };
	if (s_sock >= 0) lx_send(s_sock, &m, -1, MSG_DONTWAIT);
}
static void set(char **p, const char *v) { char *n = v ? strdup(v) : NULL; free(*p); *p = n; }
int app_open(const char *path, const char *arg, const char *back)
{
	if (!s_pid || s_next) return PAPP_E_LIMIT;
	set(&s_next, path); set(&s_next_arg, arg);
	if (back && !s_back) { set(&s_back, s_path); set(&s_back_arg, back); s_back_new = true; }        /* only the first of a chain is kept */
	return s_next ? PAPP_E_OK : PAPP_E_NOMEM;
}

/* ESP-NOW: a program of its own has the rights over the radio. It talks to the app and ends with it, so there is nothing more to do here */
static void radio(void)
{
	lx_msg_t m = { .type = LX_RADIO }; int s[2] = { -1, -1 }; pid_t p = -1;
	if (*g_profile.espnow && !access(s_espn, X_OK) && !socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) {
		if (!(p = fork())) {
			sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
			dup2(s[1], 0); close_range(3, ~0u, 0); bool set = strcmp(g_profile.espnow, "none");
			char max[12]; snprintf(max, sizeof max, "%d", g_profile.espnow_max);
			execl(s_espn, "lx-espnow", "--wpa", s_wifi, "--max", max, set ? "--knob" : NULL, g_profile.espnow, (char *)NULL);
			dprintf(2, "lx-core: %s: %s\n", s_espn, strerror(errno)); _exit(127);
		}
		close(s[1]);
	}
	lx_send(s_sock, &m, p > 0 ? s[0] : -1, MSG_DONTWAIT);
	if (s[0] >= 0) close(s[0]);
}

static void refuse(const char *what)
{
	logf_("app: %s: ending it", what);
	if (!*s_res.why) snprintf(s_res.why, sizeof s_res.why, "launcher: %s", what);
	kill_group();
}

static void message(lx_msg_t *m, int *fd)
{
	fb_t *b;
	switch (m->type) {
	case LX_HELLO:
		if (m->hello.version != LX_PROTO_VERSION) refuse("lx-run and lx-core are not from one build");
		clock_app(m->hello.clock); if (s_frozen) clock_on(false);
		s_menu = m->hello.menu;
		break;
	case LX_FAIL:
		m->fail.text[sizeof m->fail.text - 1] = 0;
		s_res.failed = true; memcpy(s_res.why, m->fail.text, sizeof s_res.why);
		break;
	case LX_BUFFER_ADD:
		if (*fd < 0 || display_app_buffers() >= LX_MAX_BUFFERS) { refuse("too many buffers"); break; }
		if (!display_add(m->add.id, m->add.width, m->add.height, m->add.stride, m->add.offset, m->add.format, *fd)) refuse("a buffer the display cannot use");
		break;
	case LX_BUFFER_DROP:
		if ((b = display_find(m->buf.id))) display_drop(b);
		break;
	case LX_PRESENT:
		b = display_find(m->present.id);
		if (!b || !m->present.width || !m->present.height || m->present.width > b->w || m->present.height > b->h || m->present.scale > 3) { refuse("bad present"); break; }
		display_present(b, m->present.width, m->present.height, m->present.scale, m->present.interval, *fd);
		*fd = -1;
		break;
	case LX_EXIT:
		s_res.exited = true; s_res.code = m->exit.code;
		if (!s_deadline) s_deadline = now_us() + KILL_AFTER_EXIT_MS * 1000LL;
		break;
	case LX_AUDIO_OPEN:
		if (*fd < 0 || audio_open(m->audio.id, m->audio.rate, m->audio.frames, *fd)) refuse("bad sound stream");
		break;
	case LX_AUDIO_CLOSE: audio_close(m->audio.id); break;
	case LX_RUMBLE: input_rumble(m->rumble.player & 3, m->rumble.strong, m->rumble.weak, m->rumble.ms); break;
	case LX_RADIO: if (s_radio) refuse("asked for the radio twice"); else { s_radio = true; radio(); } break;
	case LX_WHEEL: input_wheel(m->wheel.player & 3, m->wheel.what, m->wheel.value); break;
	case LX_ASK: if (*fd < 0 || !ui_ask(*fd)) refuse("a question it cannot ask"); break;
	case LX_ASK_DONE: ui_ask_done(m->done.loading); break;
	default: refuse("unknown message");
	}
}

static void read_log(void)
{
	char b[4096]; ssize_t n = 0;
	for (int k = 0; k < 16 && (n = read(s_log, b, sizeof b)) > 0; k++)        /* bounded: a flood must not hold up the screen */
		for (ssize_t i = 0; i < n; i++) {
			if (b[i] != '\n') s_line[s_len++] = b[i];
			if (b[i] == '\n' || s_len == sizeof s_line) { ctl_app_log(s_line, s_len); s_len = 0; }
		}
	if (n == 0) { close(s_log); s_log = -1; }
}

static void read_socket(void)
{
	lx_msg_t m; int fd, r = 1;
	for (int k = 0; k < 32 && s_sock >= 0 && (r = lx_recv(s_sock, &m, &fd, MSG_DONTWAIT)) > 0; k++) { message(&m, &fd); if (fd >= 0) close(fd); }
	if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
		if (r < 0 && errno == EBADMSG) refuse("malformed message");
		close(s_sock); s_sock = -1;
	}
}

int app_pollfds(struct pollfd *p)
{
	int n = 0;
	if (s_sock >= 0) p[n++] = (struct pollfd){ s_sock, POLLIN, 0 };
	if (s_log >= 0) p[n++] = (struct pollfd){ s_log, POLLIN, 0 };
	return n;
}
void app_dispatch(const struct pollfd *p, int n)
{
	for (int i = 0; i < n; i++) if (p[i].revents) { if (p[i].fd == s_sock) read_socket(); else if (p[i].fd == s_log) read_log(); }
}

static void finish(void)
{
	while (s_sock >= 0) { int before = s_sock; read_socket(); struct pollfd p = { s_sock, POLLIN, 0 }; if (s_sock == before && poll(&p, 1, 0) <= 0) break; }
	while (s_log >= 0) { read_log(); struct pollfd p = { s_log, POLLIN, 0 }; if (s_log >= 0 && poll(&p, 1, 0) <= 0) break; }
	if (s_len) ctl_app_log(s_line, s_len);
	if (s_sock >= 0) close(s_sock);
	if (s_log >= 0) close(s_log);
	s_sock = s_log = -1; s_len = 0;
	if (s_cg_root) { s_res.oom = rd_key(s_cg, "memory.events", "oom_kill") > 0; if (rmdir(s_cg)) logf_("%s: %s", s_cg, strerror(errno)); }
	if (WIFSIGNALED(s_status)) s_res.signal = WTERMSIG(s_status);
	else if (!s_res.exited) s_res.code = WEXITSTATUS(s_status);
	audio_close_all(); audio_hold(false); input_app_ended(); clock_app(CLOCK_AUTO);
	s_res.running = false;
	s_res.frames = g_frames - s_frames0; s_res.run_ms = (now_us() - s_start) / 1000;
	s_pid = 0; s_deadline = 0;
	app_result_t r = s_res;
	bool own_end = r.exited && !r.signal && !r.forced && !r.oom;
	if (s_back_new && !(own_end && r.code == EXIT_OPEN)) set(&s_back, NULL);       /* asked, but then it ended in another way */
	s_back_new = false;
	if (r.code == EXIT_RELAUNCH) set(&s_next, NULL);
	if (own_end && r.code == EXIT_RELAUNCH && s_path && app_start(1, &s_path) == 0) { logf_("app starts again, as it asked"); display_next_app(); return; }
	if (own_end && r.code == EXIT_OPEN && s_next) {
		char *v[2] = { s_next, s_next_arg }; int e = app_start(*s_next_arg ? 2 : 1, v);
		logf_("app hands over to %s%s%s", s_next, e ? ": " : "", e ? strerror(-e) : "");
		set(&s_next, NULL);
		if (!e) { display_next_app(); return; }
		r.code = 0; r.failed = true; snprintf(r.why, sizeof r.why, "The app it wanted to open cannot start: %s", strerror(-e));
	}
	if (s_back && ((own_end && r.code == 0) || r.failed)) {
		char *v[2] = { s_back, s_back_arg }; s_back = NULL;
		bool ok = app_start(2, v) == 0; free(v[0]);
		if (ok) { logf_("back to the app before: %s", s_path); display_next_app(); return; }
	}
	set(&s_next, NULL); set(&s_back, NULL);
	display_home();
	ctl_app_ended(s_path, &r);
}

void app_reap(void)
{
	int st; pid_t p;
	while ((p = waitpid(-1, &st, WNOHANG)) > 0) { if (p == s_pid) { s_reaped = true; s_status = st; } else ctl_child_ended(p, st); }
	if (s_reaped && s_pid && s_cg_root) kill_group();       /* anything the app itself had started */
	app_tick();
}

int app_tick(void)
{
	if (!s_pid) return -1;
	if (s_reaped) {
		if (!s_cg_root || rd_key(s_cg, "cgroup.events", "populated") == 0) { finish(); return app_running() ? app_tick() : -1; }
		return 2;
	}
	if (!s_deadline) return -1;
	int64_t left = s_deadline - now_us();
	if (left > 0) return left / 1000 + 1;
	s_res.forced = true;
	kill_group();
	s_deadline = now_us() + 1000000;                        /* again, should it still be there */
	return 1000;
}

void app_status(char *b, size_t n)
{
	if (!s_pid) { snprintf(b, n, "app none launches %u", s_launches); return; }
	snprintf(b, n, "app %s pid %d frozen %d frames %lu memory %ld launches %u", s_path, s_pid, s_frozen, g_frames - s_frames0,
		s_cg_root ? rd_key(s_cg, "memory.current", NULL) : -1, s_launches);
}

void app_shutdown(void)
{
	if (!s_pid) return;
	clock_app(CLOCK_AUTO); kill_group();
	if (!s_reaped) waitpid(s_pid, &s_status, 0);
	for (int i = 0; s_cg_root && i < 200 && rmdir(s_cg); i++) usleep(5000);
}
