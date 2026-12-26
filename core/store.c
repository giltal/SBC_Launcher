/* The Store for ui.c: starts lx-store while somebody looks at it or something is being installed, and keeps what it says. */
#include "core.h"
#include "store.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

static store_t s_s = { .busy = -1 }; static const char *s_prog, *s_conf; static char s_own[300]; static int s_fd = -1, s_mem = -1; static uint32_t *s_px; static bool s_use; static char s_in[4096]; static size_t s_n;

const store_t *store_state(void) { return &s_s; }
const uint32_t *store_icon(int i) { return s_px + (size_t)i * SCAN_ICON * SCAN_ICON; }
void store_init(const char *prog, const char *conf, const char *data) { s_prog = prog; s_conf = conf; snprintf(s_own, sizeof s_own, "%.280s/store.conf", data); }      /* data: only root writes there */
static void failed(const char *t) { s_s.ready = false; s_s.failed = true; s_s.n = 0; s_s.busy = -1; snprintf(s_s.note, sizeof s_s.note, "%.190s", t); s_s.gen++; }
static void stop(void)
{
	if (s_fd >= 0) close(s_fd);
	s_fd = -1; s_n = 0; s_s.n = 0; s_s.busy = -1; s_s.ready = s_s.failed = false; *s_s.note = 0; s_s.gen++;
	if (s_mem >= 0) fallocate(s_mem, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 0, STORE_ICONS);      /* gives the memory back */
}
static bool memory(void)                             /* once; it cannot shrink under our hands */
{
	if (s_px) return true;
	if (s_mem < 0) s_mem = memfd_create("store", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (s_mem < 0 || ftruncate(s_mem, STORE_ICONS) || fcntl(s_mem, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) return false;
	void *p = mmap(NULL, STORE_ICONS, PROT_READ, MAP_SHARED, s_mem, 0); s_px = p == MAP_FAILED ? NULL : p;
	return s_px;
}
static void start(void)
{
	int s[2]; char seen[24]; snprintf(seen, sizeof seen, "%lld", s_s.serial);
	if (!memory() || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s)) { failed("The Store could not be started."); return; }
	const char *conf = access(s_own, R_OK) ? s_conf : s_own; pid_t p = fork();
	if (!p) {
		sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL); struct rlimit m = { 512 << 20, 512 << 20 }; setrlimit(RLIMIT_AS, &m); setpriority(PRIO_PROCESS, 0, 10);
		int a = fcntl(s[1], F_DUPFD, 10), b = fcntl(s_mem, F_DUPFD, 10), c = open(conf, O_RDONLY | O_CLOEXEC), d = fcntl(c, F_DUPFD, 10);      /* root may have kept the file to itself */
		dup2(a, 0); dup2(b, 3); if (dup2(d, 4) < 0) close(4);
		close_range(5, ~0u, 0); dup2(2, 1); no_rights();
		execl(s_prog, "lx-store", g_sd, seen, (char *)NULL); dprintf(2, "lx-core: %s: %s\n", s_prog, strerror(errno)); _exit(127);
	}
	close(s[1]); if (p < 0) { close(s[0]); failed("The Store could not be started."); return; }
	fcntl(s[0], F_SETFL, O_NONBLOCK); s_fd = s[0]; snprintf(s_s.note, sizeof s_s.note, "Reading the Store"); s_s.gen++;
}
static void field(char **l, char *to, size_t n) { char *t = strsep(l, "\t"); snprintf(to, n, "%s", t ? t : ""); }
static void line(char *l)
{
	char *v = *l && l[1] ? l + 2 : l + strlen(l), t[24]; int i;
	switch (*l) {
	case 'N': snprintf(s_s.note, sizeof s_s.note, "%.190s", v); break;
	case 'K': if (atoll(v) > s_s.serial) s_s.serial = atoll(v); break;
	case 'A': {
		field(&v, t, sizeof t); if (s_s.n == STORE_MAX || atoi(t) != s_s.n) return;
		_Static_assert(sizeof s_s.app / sizeof *s_s.app == STORE_MAX, "one number"); store_app_t *a = &s_s.app[s_s.n++]; s_s.known = 0; memset(a, 0, sizeof *a);
		field(&v, a->id, sizeof a->id); field(&v, a->dir, sizeof a->dir); field(&v, a->name, sizeof a->name); field(&v, a->version, sizeof a->version); field(&v, a->cat, sizeof a->cat);
		field(&v, t, sizeof t); a->size = atoll(t); field(&v, t, sizeof t); a->usable = *t == '1';
		field(&v, a->license, sizeof a->license); field(&v, a->source, sizeof a->source); field(&v, a->text, sizeof a->text); return;
	}
	case 'E': s_s.ready = true; s_s.known = s_s.n; *s_s.note = 0; break;
	case 'I': i = atoi(v); if (i >= 0 && i < s_s.n) s_s.app[i].icon = true; break;
	case 'P': s_s.percent = atoi(v); s_s.moved++; return;
	case 'D': case 'F': if (s_s.busy < 0) return;
		snprintf(s_s.note, sizeof s_s.note, *l == 'D' ? "%.40s %s is installed" : "%.40s: %.140s", s_s.app[s_s.busy].name, *l == 'D' ? s_s.app[s_s.busy].version : v); if (*l == 'D') { s_s.last = s_s.busy; s_s.done++; } s_s.busy = -1; break;
	case 'X': failed(v); return;
	default: return;
	}
	s_s.gen++;
}
void store_use(bool on)                              /* what is being installed goes on, whatever is on the screen */
{
	if (on && !s_use) start();
	if (!on && s_use && s_s.busy >= 0) return;
	if (!on && s_use) stop();
	s_use = on;
}
void store_serial(long long seen) { if (seen > s_s.serial) s_s.serial = seen; }
void store_again(void) { stop(); if (s_use) start(); }
void store_get(int i, const char *have)
{
	char t[330]; int n = snprintf(t, sizeof t, "get %d\t%s\n", i, have);
	if (s_fd < 0 || s_s.busy >= 0 || i < 0 || i >= s_s.n || n >= (int)sizeof t || strchr(have, '\n') || send(s_fd, t, n, MSG_DONTWAIT | MSG_NOSIGNAL) != n) return;
	s_s.busy = i; s_s.percent = 0; *s_s.note = 0; s_s.gen++;
}
void store_stop(void) { if (s_s.busy >= 0 && send(s_fd, "stop\n", 5, MSG_DONTWAIT | MSG_NOSIGNAL) != 5) logf_("lx-store does not listen"); }
int store_pollfd(struct pollfd *p) { *p = (struct pollfd){ s_fd, POLLIN, 0 }; return 1; }
void store_dispatch(void)
{
	ssize_t r; char *b, *e;
	while (s_fd >= 0 && (r = read(s_fd, s_in + s_n, sizeof s_in - 1 - s_n)) != -1) {
		if (!r) { close(s_fd); s_fd = -1; s_n = 0; failed("The Store has stopped working. Try again."); return; }
		s_n += r; s_in[s_n] = 0;
		for (b = s_in; (e = strchr(b, '\n')); b = e + 1) { *e = 0; line(b); }
		s_n -= b - s_in; memmove(s_in, b, s_n + 1);
		if (s_n == sizeof s_in - 1) s_n = 0;
	}
}
