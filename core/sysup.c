/* A new system for ui.c: starts lx-update, which does the work, and keeps what it says. */
#include "core.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

static sysup_t s_u; static const char *s_prog; static int s_fd = -1; static pid_t s_pid; static char s_in[1024]; static size_t s_n;

void sysup_init(const char *prog) { s_prog = prog; }
const sysup_t *sysup_state(void) { return &s_u; }
static void state(int s) { s_u.state = s; s_u.gen++; }
static void failed(const char *t) { snprintf(s_u.note, sizeof s_u.note, "%.190s", t); state(SYS_FAILED); }
void sysup_run(bool install)
{
	int p[2]; if (s_fd >= 0) return;
	*s_u.note = 0; s_n = 0; s_u.percent = 0; if (pipe2(p, O_CLOEXEC)) { failed("The update could not be started."); return; }
	if (!(s_pid = fork())) {
		sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL); setpriority(PRIO_PROCESS, 0, 10); setpgid(0, 0);
		dup2(p[1], 1); int z = open("/dev/null", O_RDONLY); dup2(z, 0); close_range(3, ~0u, 0);
		execl(s_prog, "lx-update", install ? "install" : "check", (char *)NULL); dprintf(2, "lx-core: %s: %s\n", s_prog, strerror(errno)); _exit(127);
	}
	close(p[1]); if (s_pid < 0) { close(p[0]); failed("The update could not be started."); return; }
	setpgid(s_pid, s_pid); fcntl(p[0], F_SETFL, O_NONBLOCK); s_fd = p[0]; state(install ? SYS_WORKING : SYS_LOOKING);
}
void sysup_stop(void)                                /* safe at any moment: the running system is never touched, and the new one counts only when it is complete */
{
	if (s_fd < 0) return;
	kill(-s_pid, SIGKILL); close(s_fd); s_fd = -1; failed("Stopped. Nothing was changed.");
}
static void two(char *v, char *a, size_t an, char *b, size_t bn) { char *t = strsep(&v, "\t"); snprintf(a, an, "%s", t); if (v) snprintf(b, bn, "%s", v); }
static void line(char *l)
{
	char *v = *l && l[1] ? l + 2 : l + strlen(l);
	switch (*l) {
	case 'V': two(v, s_u.now, sizeof s_u.now, s_u.note, sizeof s_u.note); s_u.gen++; break;
	case 'O': two(v, s_u.next, sizeof s_u.next, s_u.text, sizeof s_u.text); state(SYS_OFFER); break;
	case 'N': state(SYS_NEWEST); break;
	case 'P': s_u.percent = atoi(v); s_u.gen++; break;
	case 'D': *s_u.note = 0; state(SYS_READY); break;
	case 'F': failed(v); break;
	}
}
int sysup_pollfd(struct pollfd *p) { *p = (struct pollfd){ s_fd, POLLIN, 0 }; return 1; }
void sysup_dispatch(void)
{
	ssize_t r; char *b, *e;
	while (s_fd >= 0 && (r = read(s_fd, s_in + s_n, sizeof s_in - 1 - s_n)) != -1) {
		if (!r) { close(s_fd); s_fd = -1; if (s_u.state == SYS_WORKING || s_u.state == SYS_LOOKING) failed("The update has stopped. The running system was not changed."); return; }
		s_n += r; s_in[s_n] = 0;
		for (b = s_in; (e = strchr(b, '\n')); b = e + 1) { *e = 0; line(b); }
		s_n = strlen(b); memmove(s_in, b, s_n + 1); if (s_n == sizeof s_in - 1) s_n = 0;
	}
}
