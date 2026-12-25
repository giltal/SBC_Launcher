/* Bluetooth for the settings: starts lx-bt while somebody looks at a screen about it, and keeps what it says. */
#include "core.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bt_t s_b; static const char *s_prog; static int s_fd = -1; static bool s_use, s_scan; static int64_t s_again; static char s_in[1024]; static size_t s_n;

const bt_t *bt_state(void) { return &s_b; }
static void say(const char *what, const char *a) { char t[60]; int n = snprintf(t, sizeof t, "%s %s\n", what, a); if (s_fd >= 0 && send(s_fd, t, n, MSG_DONTWAIT | MSG_NOSIGNAL) != n) logf_("bluetooth: lx-bt does not listen"); }
static void note(const char *t) { snprintf(s_b.note, sizeof s_b.note, "%.150s", t); s_b.gen++; }
static void stop(void) { if (s_fd >= 0) close(s_fd); s_fd = -1; s_n = 0; s_b.n = 0; s_b.there = s_b.known = s_b.busy = false; *s_b.key = *s_b.note = 0; s_b.gen++; }
static void start(void)
{
	int s[2]; if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s)) return;
	pid_t p = fork();
	if (!p) {
		sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
		dup2(s[1], 0); dup2(s[1], 1); close_range(3, ~0u, 0);
		execl(s_prog, "lx-bt", (char *)NULL); dprintf(2, "lx-core: %s: %s\n", s_prog, strerror(errno)); _exit(127);
	}
	close(s[1]); if (p < 0) { close(s[0]); return; }
	fcntl(s[0], F_SETFL, O_NONBLOCK); s_fd = s[0]; if (s_scan) say("scan", "1");
}
static int order(const void *a, const void *b)               /* connected, known, then the strongest */
{
	const bt_dev_t *x = a, *y = b; int i = x->on * 2 + x->paired, j = y->on * 2 + y->paired;
	return i != j ? j - i : x->signal / 10 != y->signal / 10 ? y->signal - x->signal : strcmp(x->addr, y->addr);
}
static int find(const char *a) { int i = 0; while (i < s_b.n && strcmp(s_b.dev[i].addr, a)) i++; return i; }
static void line(char *l)
{
	bt_dev_t d; memset(&d, 0, sizeof d); int paired, on, i, at = 0;
	if (*l == 'A') { s_b.there = l[2] == '1'; s_b.known = true; if (!s_b.there) s_b.n = 0; }
	else if (*l == 'D' && sscanf(l, "D %17s %d %d %d %11s %n", d.addr, &paired, &on, &d.signal, d.kind, &at) >= 5 && at) {
		d.paired = paired; d.on = on; snprintf(d.name, sizeof d.name, "%s", l + at); i = find(d.addr);
		if (i == BT_DEVS) return;
		if (i < s_b.n && s_b.dev[i].paired == d.paired && s_b.dev[i].on == d.on && !strcmp(s_b.dev[i].name, d.name)) { s_b.dev[i].signal = d.signal; return; }       /* only the signal: not worth a new picture */
		s_b.dev[i] = d; if (i == s_b.n) s_b.n++;
		qsort(s_b.dev, s_b.n, sizeof d, order);
	}
	else if (*l == 'X') { if ((i = find(l + 2)) < s_b.n) memmove(&s_b.dev[i], &s_b.dev[i + 1], (--s_b.n - i) * sizeof d); }
	else if (*l == 'K') snprintf(s_b.key, sizeof s_b.key, "%.19s", l + 2);
	else if (*l == 'N') { s_b.busy = false; *s_b.key = 0; note(l + 2); }
	s_b.gen++;
}
void bt_init(const char *prog) { s_prog = prog; }
void bt_use(bool on, bool scan)
{
	if (scan != s_scan) { s_scan = scan; say("scan", scan ? "1" : "0"); if (scan && !s_b.busy) *s_b.note = 0; }
	if (on == s_use) return;
	s_use = on; s_again = 0;
	if (!on) stop();
}
static void work(const char *what, const char *t, const char *addr)
{
	int i = find(addr); char b[160]; if (s_b.busy || i == s_b.n || s_fd < 0) return;
	s_b.busy = true; *s_b.key = 0; snprintf(b, sizeof b, t, s_b.dev[i].name); note(b); say(what, addr);
}
void bt_pair(const char *addr) { work("pair", "Pairing with %.60s", addr); }
void bt_connect(const char *addr) { work("connect", "Connecting to %.60s", addr); }
void bt_forget(const char *addr) { say("forget", addr); note(""); }
int bt_pollfd(struct pollfd *p) { *p = (struct pollfd){ s_fd, POLLIN, 0 }; return 1; }
void bt_dispatch(void)
{
	ssize_t r; char *e;
	while (s_fd >= 0 && (r = read(s_fd, s_in + s_n, sizeof s_in - 1 - s_n)) != -1) {
		if (!r) { stop(); s_b.known = true; s_again = now_us() + 2000000; return; }      /* it ended by itself: no BlueZ */
		s_n += r; s_in[s_n] = 0;
		while ((e = strchr(s_in, '\n'))) { *e = 0; line(s_in); s_n -= e + 1 - s_in; memmove(s_in, e + 1, s_n + 1); }
		if (s_n == sizeof s_in - 1) s_n = 0;
	}
}
int bt_tick(void)
{
	if (!s_use || s_fd >= 0) return -1;
	int64_t now = now_us(); if (now >= s_again) { s_again = now + 2000000; start(); return -1; }
	return (s_again - now) / 1000 + 1;
}
