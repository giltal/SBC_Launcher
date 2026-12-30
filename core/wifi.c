/* Wi-Fi for the settings: talks to wpa_supplicant's control socket, never waits for it, and only while somebody looks at a screen about it.
 * The networks and their passwords are wpa_supplicant's, in a file only root can read. */
#include "core.h"
#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>

enum { QUEUE = 24, REPLY_US = 5000000, JOIN_US = 30000000, SCAN_US = 12000000 };
typedef void (*done_t)(char *reply);                                     /* NULL = it did not answer */
static struct { char cmd[200]; done_t f; } s_q[QUEUE]; static int s_qn;
static int s_fd = -1; static const char *s_dir; static bool s_use, s_look, s_sent; static int64_t s_reply_at, s_scan_at, s_join_at, s_open_at;
static wifi_t s_w; static int s_id[WIFI_NETS]; static int s_nid; static char s_known[WIFI_NETS][33];       /* the networks it knows: number and name */
static bool s_sae = true;                                               /* the driver can do WPA3 */
static char s_join[33], s_psk[80]; static bool s_open_net, s_new; static int s_join_id = -1;

const wifi_t *wifi_state(void) { return &s_w; }
static void changed(void) { s_w.gen++; }
static void note(const char *t) { if (strcmp(s_w.note, t)) { snprintf(s_w.note, sizeof s_w.note, "%s", t); changed(); } }

static void close_it(void)
{
	if (s_fd >= 0) close(s_fd);
	s_fd = -1; s_qn = 0; s_sent = false; s_join_at = 0; explicit_bzero(s_q, sizeof s_q); explicit_bzero(s_psk, sizeof s_psk);
}
static void pump(void)
{
	if (s_fd < 0 || s_sent || !s_qn) return;
	if (send(s_fd, s_q[0].cmd, strlen(s_q[0].cmd), MSG_DONTWAIT | MSG_NOSIGNAL) < 0) { close_it(); s_w.there = false; changed(); return; }
	s_sent = true; s_reply_at = now_us() + REPLY_US;
}
static void ask(done_t f, const char *fmt, ...)
{
	if (s_fd < 0 || s_qn == QUEUE) return;
	va_list a; va_start(a, fmt); vsnprintf(s_q[s_qn].cmd, sizeof s_q[0].cmd, fmt, a); va_end(a);
	s_q[s_qn++].f = f; pump();
}

/* names come as text with \\ \" \e \n \r \t \xNN */
static void name_of(const char *s, char *o)
{
	int n = 0;
	for (; *s && n < 32; s++) {
		if (*s != '\\' || !s[1]) { o[n++] = *s; continue; }
		s++;
		if (*s == 'x' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) { char h[3] = { s[1], s[2], 0 }; o[n++] = strtol(h, NULL, 16); s += 2; }
		else o[n++] = *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s == 't' ? '\t' : *s == 'e' ? 27 : *s;
	}
	o[n] = 0;
}
static int known(const char *ssid) { for (int i = 0; i < s_nid; i++) if (!strcmp(s_known[i], ssid)) return s_id[i]; return -1; }
static void mark(void) { for (int i = 0; i < s_w.n; i++) { s_w.net[i].known = known(s_w.net[i].ssid) >= 0; s_w.net[i].on = s_w.on && !strcmp(s_w.net[i].ssid, s_w.ssid); } changed(); }
static int stronger(const void *a, const void *b) { const wifi_net_t *x = a, *y = b; return y->signal - x->signal; }

static void got_list(char *r)
{
	int off = 0; s_nid = 0;
	for (char *l = r ? strchr(r, '\n') : NULL; l && s_nid < WIFI_NETS; l = strchr(l, '\n')) {
		char *f[4] = { ++l, "", "", "" }; char *e = strchr(l, '\n'), line[300]; if (!*l) break;
		snprintf(line, sizeof line, "%.*s", (int)(e ? e - l : (long)strlen(l)), l);
		char *p = line; for (int i = 0; i < 4; i++) { f[i] = p; p = strchr(p, '\t'); if (!p) { for (int k = i + 1; k < 4; k++) f[k] = ""; break; } *p++ = 0; }
		s_id[s_nid] = atoi(f[0]); name_of(f[1], s_known[s_nid]); off += strstr(f[3], "[DISABLED]") != NULL; s_nid++;
	}
	s_w.off = s_nid && off == s_nid && !s_join_at; s_w.nknown = s_nid; mark();
}
static void got_status(char *r)
{
	char *s = r, *l; s_w.on = false; s_w.mhz = 0; *s_w.ssid = *s_w.ip = 0;
	while (r && (l = strsep(&s, "\n"))) {
		if (!strcmp(l, "wpa_state=COMPLETED")) s_w.on = true;
		else if (!strncmp(l, "freq=", 5)) s_w.mhz = atoi(l + 5);
		else if (!strncmp(l, "ssid=", 5)) name_of(l + 5, s_w.ssid);
		else if (!strncmp(l, "ip_address=", 11)) snprintf(s_w.ip, sizeof s_w.ip, "%s", l + 11);
	}
	if (!s_w.on) *s_w.ip = 0;
	mark();
}
static void got_scan(char *r)
{
	char *s = r, *l; if (!r) return;
	s_w.n = 0; strsep(&s, "\n");
	while ((l = strsep(&s, "\n"))) {
		char *f[5]; int k = 0; for (; k < 5 && (f[k] = strsep(&l, "\t")); k++) {}
		char n[33]; if (k < 5 || !*f[4]) continue;             /* a hidden network has no name */
		name_of(f[4], n); int sig = atoi(f[2]), i = 0;
		if (!*n) continue;
		while (i < s_w.n && strcmp(s_w.net[i].ssid, n)) i++;
		if (i == WIFI_NETS) continue;
		if (i < s_w.n) { if (sig > s_w.net[i].signal) s_w.net[i].signal = sig; continue; }     /* another access point of the same one */
		wifi_net_t *w = &s_w.net[s_w.n++]; memset(w, 0, sizeof *w); strcpy(w->ssid, n); w->signal = sig;
		w->lock = strstr(f[3], "WPA") || strstr(f[3], "RSN") || strstr(f[3], "WEP") || strstr(f[3], "SAE");
		w->other = w->lock && !strstr(f[3], "PSK") && !(s_sae && strstr(f[3], "SAE"));       /* a company's, WEP, or WPA3 alone */
	}
	qsort(s_w.net, s_w.n, sizeof *s_w.net, stronger); s_w.scanned = true; mark();
}
static void got_kinds(char *r) { s_sae = !r || strstr(r, "SAE"); }
static void look(void) { ask(got_list, "LIST_NETWORKS"); ask(got_status, "STATUS"); }

/* -- joining -- */
static void join_failed(const char *why)
{
	if (!s_join_at) return;
	s_join_at = 0; note(why); if (s_new && s_join_id >= 0) ask(NULL, "REMOVE_NETWORK %d", s_join_id);
	ask(NULL, "ENABLE_NETWORK all"); look();                          /* back to those that work */
}
static void joined(void)
{
	if (!s_join_at) return;
	s_join_at = 0; note(""); ask(NULL, "ENABLE_NETWORK all"); ask(NULL, "SAVE_CONFIG");
}
static void got_ok(char *r) { if (!r || strncmp(r, "OK", 2)) join_failed("This network cannot be joined"); }
static void got_id(char *r)
{
	char hex[65] = "";
	if (!r || !isdigit((unsigned char)*r)) { join_failed("This network cannot be joined"); return; }
	s_join_id = atoi(r); for (size_t i = 0; s_join[i]; i++) sprintf(hex + 2 * i, "%02x", (uint8_t)s_join[i]);
	ask(got_ok, "SET_NETWORK %d ssid %s", s_join_id, hex); ask(got_ok, "SET_NETWORK %d scan_ssid 1", s_join_id);
	if (s_open_net) ask(got_ok, "SET_NETWORK %d key_mgmt NONE", s_join_id);
	else {
		bool raw = strlen(s_psk) == 64;
		ask(got_ok, "SET_NETWORK %d key_mgmt WPA-PSK WPA-PSK-SHA256 SAE", s_join_id); ask(got_ok, "SET_NETWORK %d ieee80211w 1", s_join_id);
		ask(got_ok, raw ? "SET_NETWORK %d psk %s" : "SET_NETWORK %d psk \"%s\"", s_join_id, s_psk); explicit_bzero(s_psk, sizeof s_psk);
	}
	ask(got_ok, "SELECT_NETWORK %d", s_join_id);
}
void wifi_join(const char *ssid, const char *psk)                      /* psk: NULL = open, or one it knows */
{
	char t[80]; int id = known(ssid);
	if (s_fd < 0 || s_join_at) return;
	snprintf(s_join, sizeof s_join, "%s", ssid); snprintf(s_psk, sizeof s_psk, "%s", psk ? psk : ""); s_open_net = !psk; s_new = id < 0 || psk;
	s_join_at = now_us() + JOIN_US; snprintf(t, sizeof t, "Connecting to %s", ssid); note(t);
	if (s_new) { s_join_id = -1; if (id >= 0) ask(NULL, "REMOVE_NETWORK %d", id); ask(got_id, "ADD_NETWORK"); } else { s_join_id = id; ask(got_ok, "SELECT_NETWORK %d", id); }
}
void wifi_forget(const char *ssid) { int id = known(ssid); if (id < 0) return; ask(NULL, "REMOVE_NETWORK %d", id); ask(NULL, "SAVE_CONFIG"); note(""); look(); }
void wifi_off(bool off) { note(""); ask(NULL, off ? "DISABLE_NETWORK all" : "ENABLE_NETWORK all"); if (!off) ask(NULL, "REASSOCIATE"); ask(NULL, "SAVE_CONFIG"); look(); }

static void event(char *e)
{
	const char *id;
	if (!strncmp(e, "CTRL-EVENT-SCAN-RESULTS", 23)) ask(got_scan, "SCAN_RESULTS");
	else if (!strncmp(e, "CTRL-EVENT-CONNECTED", 20)) { if ((id = strstr(e, "[id=")) && atoi(id + 4) == s_join_id) joined(); look(); s_scan_at = now_us() + 1000000; }
	else if (!strncmp(e, "CTRL-EVENT-DISCONNECTED", 23)) look();
	else if (!strncmp(e, "CTRL-EVENT-SSID-TEMP-DISABLED", 29)) { if ((id = strstr(e, "id=")) && atoi(id + 3) == s_join_id) join_failed(strstr(e, "WRONG_KEY") ? "The password is wrong" : "It does not let us in. Is the password right?"); }
	else if (!strncmp(e, "CTRL-EVENT-TERMINATING", 22)) { close_it(); s_w.there = false; changed(); }
}
static bool open_it(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX }, me = { .sun_family = AF_UNIX }; struct dirent *e; DIR *d = opendir(s_dir); bool found = false;
	while (d && !found && (e = readdir(d))) if (*e->d_name != '.' && strncmp(e->d_name, "p2p", 3) && strlen(e->d_name) < 16)
		found = snprintf(a.sun_path, sizeof a.sun_path, "%s/%s", s_dir, e->d_name) < (int)sizeof a.sun_path;
	if (d) closedir(d);
	if (!found) return false;
	s_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	/* the kernel gives us a name to answer to */
	if (s_fd < 0 || bind(s_fd, (void *)&me, sizeof(sa_family_t)) || connect(s_fd, (void *)&a, sizeof a)) { close_it(); return false; }
	s_w.there = true; ask(NULL, "ATTACH"); ask(got_kinds, "GET_CAPABILITY key_mgmt"); look(); ask(got_scan, "SCAN_RESULTS"); s_scan_at = now_us(); changed();
	return s_fd >= 0;
}
void wifi_init(const char *dir) { s_dir = dir; }
void wifi_use(bool on, bool scan)
{
	if (scan && !s_look) s_scan_at = 0;
	s_look = scan;
	if (on == s_use) return;
	s_use = on; s_open_at = 0;
	if (!on && !s_join_at) close_it();
	if (on) { *s_w.note = 0; if (s_fd < 0) { s_w.there = s_w.scanned = false; s_w.n = 0; } }
}
int wifi_pollfd(struct pollfd *p) { *p = (struct pollfd){ s_fd, POLLIN, 0 }; return 1; }
void wifi_dispatch(void)
{
	static char b[8192]; ssize_t n;
	while (s_fd >= 0 && (n = recv(s_fd, b, sizeof b - 1, 0)) > 0) {
		b[n] = 0;
		if (*b == '<') { char *e = strchr(b, '>'); if (e) event(e + 1); continue; }
		if (!s_sent) continue;
		done_t f = s_q[0].f; s_sent = false; explicit_bzero(s_q[0].cmd, sizeof s_q[0].cmd); memmove(s_q, s_q + 1, --s_qn * sizeof *s_q); explicit_bzero(&s_q[s_qn], sizeof *s_q);
		if (f) f(b);
		pump();
	}
}
int wifi_tick(void)                                                    /* ms until it wants to be called again, -1 = no need */
{
	int64_t now = now_us(), next = INT64_MAX;
	if (s_fd < 0) {
		if (!s_use) return -1;
		if (now >= s_open_at) { s_open_at = now + 1000000; if (open_it()) return 0; }
		return (s_open_at - now) / 1000 + 1;
	}
	if (s_sent) { if (now >= s_reply_at) { logf_("wifi: no answer to a command"); close_it(); s_w.there = false; changed(); return 1000; } next = s_reply_at; }
	if (s_join_at) { if (now >= s_join_at) join_failed("It does not answer. Is it near enough?"); else if (s_join_at < next) next = s_join_at; }
	else if (!s_use) { if (!s_qn) { close_it(); return -1; } }
	else if (now >= s_scan_at) { s_scan_at = now + (s_w.on && !*s_w.ip ? 1000000 : SCAN_US); if (s_look && (!s_w.on || *s_w.ip)) ask(NULL, "SCAN"); ask(got_status, "STATUS"); }
	if (s_use && !s_join_at && s_scan_at < next) next = s_scan_at;
	now = now_us();
	return next == INT64_MAX ? -1 : next <= now ? 0 : (next - now) / 1000 + 1;
}
