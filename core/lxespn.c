/* lx-espnow: ESP-NOW for one app, with the board's own Wi-Fi. lx-core starts it when an app first asks, with a socket to the app on
 * descriptor 0; it ends with the app. It alone may use the radio, so the app needs no rights for that.
 *   lx-espnow [--max bytes] [--knob file] [--wpa folder of wpa_supplicant's sockets] [-i interface]
 * --max: the largest packet this Wi-Fi chip sends; 0 = as ESP-NOW's.
 * --knob: a setting of the Wi-Fi driver, 1 while ESP-NOW is on. Without that file the driver cannot do it.
 *
 * As in RPINOW (https://github.com/chrmlinux/RPINOW), packets go through a Wi-Fi Direct device (nl80211) that is kept on the channel in
 * short stays. The kernel must let such a device send them: os/patches/linux. What each board needs is in docs/ESPNOW.md. */
#define _GNU_SOURCE
#include "espnow_frame.h"
#include "lx_espn.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

enum { APP = 0, STAY_MS = 400, SENT_MS = 1000, PEND = 32, SENDERS = 32,
	WINDOW = 4 };   /* packets in the chip at once. The AIC8800 on SDIO stops now and then until the next stay, and what is in it then counts as lost: 4 are as fast as 16 */       /* the AIC8800's driver allows stays up to 500 ms */
enum { SENT_OK, SENT_NO_ACK, SENT_FAILED };                                      /* PAPP_ESPN_SENT_* */

static int s_nl = -1, s_fam, s_if, s_max = EN_MAX_LEN; static char s_ifname[IFNAMSIZ]; static const char *s_knob, *s_wpa = "/run/wpa_supplicant";
static uint32_t s_seq, s_wiphy; static uint64_t s_wdev, s_cookie; static uint8_t s_mac[6];
static bool s_have, s_open, s_started, s_only, s_paused, s_joined, s_look, s_no_off, s_said; static int s_chan, s_want; static uint32_t s_net;      /* s_net: MHz of the network it is on, 0 = none */
static int64_t s_stay_end; static uint16_t s_fseq;
static struct { uint64_t cookie; uint32_t id; uint8_t mac[6]; int64_t end; } s_p[PEND];     /* sent, and not heard of yet; id 0 = free */
static struct { uint64_t cookie; bool ack; } s_early[8]; static int s_earlyn;      /* what became of a packet can be told before the kernel has said its number */
static struct { uint8_t mac[6]; uint16_t seq; } s_from[SENDERS]; static unsigned s_fromn;
static const uint8_t ALL[6] = { 255, 255, 255, 255, 255, 255 };

typedef struct { struct nlmsghdr h; struct genlmsghdr g; uint8_t b[2400]; } msg_t;

static int64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static uint32_t mhz(int c) { return c == 14 ? 2484 : 2407 + 5 * (uint32_t)c; }
static int fail(const char *what, int e) { fprintf(stderr, "lx-espnow: %s: %s\n", what, strerror(-e)); return -1; }

/* -- to the app -- */
static void tell(espn_msg_t *m, const void *d)
{
	struct iovec v[2] = { { m, sizeof *m }, { (void *)d, m->len } }; struct msghdr h = { .msg_iov = v, .msg_iovlen = 2 };
	sendmsg(APP, &h, MSG_DONTWAIT | MSG_NOSIGNAL);                /* full: it reads nothing (it is frozen), and packets are lost as on the air */
}
static void tell_sent(uint32_t id, const uint8_t *mac, int how) { espn_msg_t m = { .type = ESPN_SENT, .id = id, .ok = how }; memcpy(m.mac, mac, 6); tell(&m, NULL); }

/* -- netlink -- */
static void begin(msg_t *m, int type, int cmd, int flags)
{
	memset(m, 0, sizeof m->h + sizeof m->g);
	m->h.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN); m->h.nlmsg_type = type; m->h.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK | flags; m->h.nlmsg_seq = ++s_seq;
	m->g.cmd = cmd; m->g.version = 1;
}
static void put(msg_t *m, int t, const void *d, size_t n)
{
	struct nlattr *a = (void *)((uint8_t *)m + NLMSG_ALIGN(m->h.nlmsg_len));
	a->nla_type = t; a->nla_len = NLA_HDRLEN + n;
	if (n) memcpy((uint8_t *)a + NLA_HDRLEN, d, n);
	m->h.nlmsg_len = NLMSG_ALIGN(m->h.nlmsg_len) + NLA_ALIGN(a->nla_len);
}
static void put32(msg_t *m, int t, uint32_t v) { put(m, t, &v, 4); }
static void put_dev(msg_t *m) { put(m, NL80211_ATTR_WDEV, &s_wdev, 8); }
static const struct nlattr *get(const void *b, int len, int t)
{
	for (const uint8_t *p = b; len >= NLA_HDRLEN;) {
		const struct nlattr *a = (const void *)p;
		if (a->nla_len < NLA_HDRLEN || a->nla_len > len) break;
		if ((a->nla_type & NLA_TYPE_MASK) == t) return a;
		p += NLA_ALIGN(a->nla_len); len -= NLA_ALIGN(a->nla_len);
	}
	return NULL;
}
#define DATA(a) ((const void *)((const uint8_t *)(a) + NLA_HDRLEN))
#define LEN(a)  ((int)(a)->nla_len - NLA_HDRLEN)

static bool again(const uint8_t *f, const uint8_t *src)              /* our acknowledgement was lost, and it sent the packet once more */
{
	uint16_t seq = f[22] | f[23] << 8; unsigned i = 0;
	while (i < s_fromn && memcmp(s_from[i].mac, src, 6)) i++;
	if (i < s_fromn && f[1] & 8 && s_from[i].seq == seq) return true;
	if (i == s_fromn) { if (s_fromn < SENDERS) s_fromn++; else i = seq % SENDERS; memcpy(s_from[i].mac, src, 6); }
	s_from[i].seq = seq;
	return false;
}
static void got_frame(const uint8_t *f, size_t len, int rssi)
{
	espn_msg_t m = { .type = ESPN_RX }; static uint8_t d[EN_MAX_LEN]; uint8_t to[6]; int ver, n = en_parse(f, len, m.mac, to, &ver, d);
	if (n <= 0 || !s_started || !memcmp(m.mac, s_mac, 6) || again(f, m.mac)) return;
	m.all = !memcmp(to, ALL, 6);
	if (!m.all && memcmp(to, s_mac, 6)) return;                   /* the receive filter lets other boards' packets through */
	m.len = n; m.channel = s_chan; m.rssi = rssi < -128 ? -128 : rssi > 0 ? 0 : rssi;
	tell(&m, d);
}
static bool sent(uint64_t cookie, bool ack)
{
	for (int i = 0; i < PEND; i++) if (s_p[i].id && s_p[i].cookie == cookie) { tell_sent(s_p[i].id, s_p[i].mac, ack || !memcmp(s_p[i].mac, ALL, 6) ? SENT_OK : SENT_NO_ACK); s_p[i].id = 0; return true; }
	return false;
}
/* what the kernel tells by itself: packets, what became of ours, the end of a stay, the network */
static void event(const struct nlmsghdr *h)
{
	if (h->nlmsg_type != s_fam) return;
	const struct genlmsghdr *g = NLMSG_DATA(h); const uint8_t *b = (const uint8_t *)g + GENL_HDRLEN; int n = NLMSG_PAYLOAD(h, GENL_HDRLEN);
	const struct nlattr *f = get(b, n, NL80211_ATTR_FRAME), *c = get(b, n, NL80211_ATTR_COOKIE), *s = get(b, n, NL80211_ATTR_WDEV);
	if (g->cmd == NL80211_CMD_CONNECT || g->cmd == NL80211_CMD_ROAM || g->cmd == NL80211_CMD_DISCONNECT || g->cmd == NL80211_CMD_CH_SWITCH_NOTIFY) { s_look = true; return; }
	if (!s || LEN(s) != 8 || memcmp(DATA(s), &s_wdev, 8)) return;
	if (g->cmd == NL80211_CMD_FRAME && f) { s = get(b, n, NL80211_ATTR_RX_SIGNAL_DBM); got_frame(DATA(f), LEN(f), s ? (int)*(const uint32_t *)DATA(s) : 0); }
	else if (g->cmd == NL80211_CMD_FRAME_TX_STATUS && c) {
		uint64_t k; memcpy(&k, DATA(c), 8); bool ack = get(b, n, NL80211_ATTR_ACK);
		if (!sent(k, ack) && s_earlyn < 8) { s_early[s_earlyn].cookie = k; s_early[s_earlyn++].ack = ack; }
	} else if (g->cmd == NL80211_CMD_CANCEL_REMAIN_ON_CHANNEL && c && !memcmp(DATA(c), &s_cookie, 8)) s_stay_end = 0;
}
/* Sends m and waits for its answer; cb gets every message that answers it. 0 or -errno */
static int ask(msg_t *m, void (*cb)(const uint8_t *b, int n, void *), void *arg)
{
	static uint8_t b[65536] __attribute__((aligned(8)));
	if (send(s_nl, m, m->h.nlmsg_len, 0) < 0) return -errno;
	for (int64_t end = ms() + 3000;;) {
		struct pollfd p = { s_nl, POLLIN, 0 }; int64_t left = end - ms();
		if (left <= 0 || poll(&p, 1, left) == 0) return -ETIMEDOUT;
		int n = recv(s_nl, b, sizeof b, MSG_DONTWAIT);
		if (n < 0) { if (errno == ENOBUFS || errno == EINTR || errno == EAGAIN) continue; return -errno; }
		for (struct nlmsghdr *h = (void *)b; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) {
			if (h->nlmsg_seq != m->h.nlmsg_seq) { event(h); continue; }
			if (h->nlmsg_type == NLMSG_DONE) return 0;
			if (h->nlmsg_type != NLMSG_ERROR) { if (cb) cb((uint8_t *)NLMSG_DATA(h) + GENL_HDRLEN, NLMSG_PAYLOAD(h, GENL_HDRLEN), arg); continue; }
			int e = ((struct nlmsgerr *)NLMSG_DATA(h))->error;
			for (h = NLMSG_NEXT(h, n); NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) event(h);
			return e;
		}
	}
}
static void drain(void)
{
	static uint8_t b[65536] __attribute__((aligned(8))); int n;
	for (int k = 0; k < 64 && (n = recv(s_nl, b, sizeof b, MSG_DONTWAIT)) > 0; k++) for (struct nlmsghdr *h = (void *)b; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) event(h);
}

static void cb_family(const uint8_t *b, int n, void *arg)
{
	(void)arg; const struct nlattr *a = get(b, n, CTRL_ATTR_FAMILY_ID), *g = get(b, n, CTRL_ATTR_MCAST_GROUPS);
	if (a) s_fam = *(const uint16_t *)DATA(a);
	if (!g) return;
	const uint8_t *p = DATA(g);
	for (int len = LEN(g); len >= NLA_HDRLEN;) {
		const struct nlattr *e = (const void *)p, *nm = get(DATA(e), LEN(e), CTRL_ATTR_MCAST_GRP_NAME), *id = get(DATA(e), LEN(e), CTRL_ATTR_MCAST_GRP_ID);
		if (nm && id && !strcmp(DATA(nm), "mlme")) setsockopt(s_nl, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, DATA(id), 4);
		p += NLA_ALIGN(e->nla_len); len -= NLA_ALIGN(e->nla_len);
	}
}
static void cb_iface(const uint8_t *b, int n, void *arg)
{
	const struct nlattr *w = get(b, n, NL80211_ATTR_WIPHY), *t = get(b, n, NL80211_ATTR_IFTYPE), *d = get(b, n, NL80211_ATTR_WDEV), *a = get(b, n, NL80211_ATTR_MAC),
		*i = get(b, n, NL80211_ATTR_IFINDEX), *f = get(b, n, NL80211_ATTR_WIPHY_FREQ);
	if (!w || !t || !d || !a) return;
	if (!arg) { if (i && *(const int *)DATA(i) == s_if) { s_wiphy = *(const uint32_t *)DATA(w); s_net = f && get(b, n, NL80211_ATTR_SSID) ? *(const uint32_t *)DATA(f) : 0; } return; }
	if (*(const uint32_t *)DATA(w) == s_wiphy && *(const uint32_t *)DATA(t) == NL80211_IFTYPE_P2P_DEVICE) { memcpy(&s_wdev, DATA(d), 8); memcpy(s_mac, DATA(a), 6); s_have = true; }
}
static void cb_cookie(const uint8_t *b, int n, void *arg) { const struct nlattr *c = get(b, n, NL80211_ATTR_COOKIE); if (c) memcpy(arg, DATA(c), 8); }
static int look(void)                                                 /* which network, if any */
{
	msg_t m; begin(&m, s_fam, NL80211_CMD_GET_INTERFACE, 0); put32(&m, NL80211_ATTR_IFINDEX, s_if); s_look = false;
	int e = ask(&m, cb_iface, NULL); if (e) s_net = 0;
	s_joined = s_net >= 2412 && s_net <= 2472;                    /* others are on 2.4 GHz only: a network at 5 GHz does not count */
	return e;
}

/* -- the driver's setting, and wpa_supplicant -- */
static int knob(const char *v)
{
	if (!s_knob) return 0;
	int fd = open(s_knob, O_WRONLY | O_CLOEXEC); if (fd < 0) return -errno;
	int r = write(fd, v, strlen(v)) < 0 ? -errno : 0; close(fd); return r;
}
static void wpa(const char *cmd)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX }, me = { .sun_family = AF_UNIX }; char b[200];
	int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (fd < 0) return;
	if (snprintf(a.sun_path, sizeof a.sun_path, "%s/%s", s_wpa, s_ifname) < (int)sizeof a.sun_path && !bind(fd, (void *)&me, sizeof(sa_family_t)) &&
	    !connect(fd, (void *)&a, sizeof a) && send(fd, cmd, strlen(cmd), MSG_DONTWAIT | MSG_NOSIGNAL) > 0) { struct pollfd p = { fd, POLLIN, 0 }; if (poll(&p, 1, 2000) > 0 && recv(fd, b, sizeof b, 0) < 0) {} }
	close(fd);
}
/* Without a network wpa_supplicant looks for one all the time, on every channel. Not while ESP-NOW is on */
static void pause_wifi(void)
{
	if (s_paused || !(s_only || (s_started && !s_net))) return;
	wpa("ABORT_SCAN"); wpa("DISCONNECT"); s_paused = true;
	for (int k = 0; k < 50 && !look() && s_net; k++) usleep(20000);
}
static void resume_wifi(void) { if (s_paused) wpa("RECONNECT"); s_paused = false; }      /* networks the user has switched off stay off */

/* -- the radio -- */
static int up(void)
{
	struct ifreq r = { 0 }; int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), e = 0; snprintf(r.ifr_name, IFNAMSIZ, "%s", s_ifname);
	if (ioctl(s, SIOCGIFFLAGS, &r)) e = -errno; else if (!(r.ifr_flags & IFF_UP)) { r.ifr_flags |= IFF_UP; if (ioctl(s, SIOCSIFFLAGS, &r)) e = -errno; }
	close(s); return e;
}
static int open_radio(void)                                           /* 0, or -1: not on this board */
{
	msg_t m; struct sockaddr_nl sa = { .nl_family = AF_NETLINK }; int big = 1 << 20, e; bool made = false;
	if (s_open) return 0;
	if (!*s_ifname) {
		DIR *d = opendir("/sys/class/net"); struct dirent *f;
		while (d && (f = readdir(d))) if (!strncmp(f->d_name, "wl", 2) && strlen(f->d_name) < IFNAMSIZ) strcpy(s_ifname, f->d_name);
		if (d) closedir(d);
	}
	if (!(s_if = if_nametoindex(s_ifname))) { if (!s_said) fprintf(stderr, "lx-espnow: no Wi-Fi\n"); s_said = true; return -1; }
	if ((e = s_knob && access(s_knob, W_OK) ? -errno : 0)) { if (!s_said) fail(s_knob, e); s_said = true; return -1; }
	if (s_nl >= 0) close(s_nl);
	s_nl = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
	if (s_nl < 0 || bind(s_nl, (void *)&sa, sizeof sa)) return fail("netlink", -errno);
	setsockopt(s_nl, SOL_SOCKET, SO_RCVBUF, &big, sizeof big);
	begin(&m, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0); put(&m, CTRL_ATTR_FAMILY_NAME, "nl80211", 8);
	if ((e = ask(&m, cb_family, NULL)) || !s_fam) return fail("nl80211", e ? e : -ENOENT);
	if ((e = up())) return fail("switching the Wi-Fi on", e);
	if ((e = look())) return fail("the Wi-Fi interface", e);
	/* The device stays when we end: the AIC8800's driver uses a removed one again when its stay is over, and dies of it */
	begin(&m, s_fam, NL80211_CMD_GET_INTERFACE, NLM_F_DUMP);
	if ((e = ask(&m, cb_iface, &made))) return fail("interfaces", e);
	if (!s_have) {
		begin(&m, s_fam, NL80211_CMD_NEW_INTERFACE, 0); put32(&m, NL80211_ATTR_WIPHY, s_wiphy); put(&m, NL80211_ATTR_IFNAME, "p2p-espnow", 11); put32(&m, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_P2P_DEVICE);
		if ((e = ask(&m, cb_iface, &made)) || !s_have) return fail("making a Wi-Fi Direct device", e ? e : -EIO);
	}
	begin(&m, s_fam, NL80211_CMD_START_P2P_DEVICE, 0); put_dev(&m);
	if ((e = ask(&m, NULL, NULL)) && e != -EBUSY && e != -EALREADY) return fail("starting the Wi-Fi Direct device", e);
	uint16_t t = 0xd0; begin(&m, s_fam, NL80211_CMD_REGISTER_FRAME, 0); put_dev(&m); put(&m, NL80211_ATTR_FRAME_TYPE, &t, 2); put(&m, NL80211_ATTR_FRAME_MATCH, "\x7f\x18\xfe\x34", 4);
	if ((e = ask(&m, NULL, NULL))) return fail("asking for ESP-NOW packets", e);
	s_open = true; return 0;
}
static int stay(int len)
{
	if (ms() < s_stay_end) return 0;
	msg_t m; begin(&m, s_fam, NL80211_CMD_REMAIN_ON_CHANNEL, 0); put_dev(&m); put32(&m, NL80211_ATTR_WIPHY_FREQ, mhz(s_chan)); put32(&m, NL80211_ATTR_DURATION, len);
	s_stay_end = ms() + len + 100;                                /* in case its end is never told; set first: the end may come at once */
	int e = ask(&m, cb_cookie, &s_cookie); if (e) s_stay_end = ms() + 45;
	return e;
}
static void end_stay(void)                                            /* and wait for it */
{
	if (!s_open || ms() >= s_stay_end) return;
	msg_t m; begin(&m, s_fam, NL80211_CMD_CANCEL_REMAIN_ON_CHANNEL, 0); put_dev(&m); put(&m, NL80211_ATTR_COOKIE, &s_cookie, 8); ask(&m, NULL, NULL);
	for (int64_t end = ms() + 700, now; s_stay_end && (now = ms()) < end;) { struct pollfd p = { s_nl, POLLIN, 0 }; if (poll(&p, 1, end - now) > 0) drain(); }
	s_stay_end = 0;
}
static void set_channel(void) { int c = s_joined ? ((int)s_net - 2407) / 5 : s_want ? s_want : s_chan ? s_chan : 1; if (c != s_chan) { end_stay(); s_chan = c; } }
static void stop(void);
static int start(int chan)
{
	if (open_radio()) return 0;
	int e = knob("1"); if (e) { fail("the driver's setting", e); return 0; }
	s_want = chan; s_started = true; look(); pause_wifi(); set_channel();
	for (int k = 0; k < 160 && (e = stay(STAY_MS)); k++) usleep(50000);     /* a search for networks that has begun has the radio for seconds */
	if (e) { fail("staying on the channel", e); stop(); return 2; }
	return 1;
}
static void stop(void)
{
	if (!s_started) return;
	s_started = false; end_stay();
	for (int i = 0; i < PEND; i++) s_p[i].id = 0;
	knob("0"); if (s_knob && !stay(100)) end_stay();              /* the driver puts the chip's settings back with the next stay */
	if (!s_only) resume_wifi();
}
static void send_packet(const espn_msg_t *q, const uint8_t *d)
{
	msg_t m; uint8_t f[EN_MAX_FRAME]; uint64_t cookie = 0; int e, i = 0;
	while (i < PEND && s_p[i].id) i++;
	size_t n = en_build(f, s_mac, q->mac, s_fseq++ & 0xfff, (uint32_t)random(), 2, d, q->len);
	if (!s_started || !n || !q->len || i == PEND) { tell_sent(q->id, q->mac, SENT_FAILED); return; }
	for (int k = 0; k < 6; k++) {
		s_earlyn = 0; stay(STAY_MS);                          /* inside a stay the driver sends at once */
		begin(&m, s_fam, NL80211_CMD_FRAME, 0); put_dev(&m); put32(&m, NL80211_ATTR_WIPHY_FREQ, mhz(s_chan));
		if (!s_no_off) put(&m, NL80211_ATTR_OFFCHANNEL_TX_OK, NULL, 0);
		put(&m, NL80211_ATTR_FRAME, f, n); e = ask(&m, cb_cookie, &cookie);
		/* mac80211 wants that flag; a driver that has not announced it, like the AIC8800's, is refused with it */
		if (e == -EINVAL && !s_no_off) { s_no_off = true; continue; }
		if (e != -EBUSY) break;
		usleep(10000);
	}
	if (e) { if (!s_said) fail("sending", e); s_said = true; tell_sent(q->id, q->mac, SENT_FAILED); return; }
	s_p[i].cookie = cookie; s_p[i].id = q->id; memcpy(s_p[i].mac, q->mac, 6); s_p[i].end = ms() + SENT_MS;
	for (int k = 0; k < s_earlyn; k++) if (s_early[k].cookie == cookie) { sent(cookie, s_early[k].ack); break; }
}

static void info(int ok)
{
	espn_msg_t m = { .type = ESPN_INFO, .ok = ok, .channel = s_joined ? ((int)s_net - 2407) / 5 : s_chan, .joined = s_joined, .started = s_started, .only = s_only, .id = (uint32_t)s_max }; memcpy(m.mac, s_mac, 6); tell(&m, NULL);
}
static void from_app(uint8_t *b, ssize_t n)
{
	espn_msg_t m; if (n < (ssize_t)sizeof m) return;
	memcpy(&m, b, sizeof m); if (n != (ssize_t)sizeof m + m.len || m.len > s_max) return;
	switch (m.type) {
	case ESPN_INFO: if (!open_radio()) { if (!s_started) look(); info(1); } else info(0); break;
	case ESPN_START: info(m.channel > 13 ? 2 : start(m.channel)); break;
	case ESPN_STOP: stop(); info(1); break;
	case ESPN_ONLY:
		if (open_radio()) { info(0); break; }
		s_only = m.ok; if (s_only) pause_wifi(); else if (!s_started) { resume_wifi(); look(); }
		info(1); break;
	case ESPN_SEND: if (m.id) send_packet(&m, b + sizeof m); break;
	}
}

int main(int argc, char **argv)
{
	for (int i = 1; i + 1 < argc; i += 2) {
		if (!strcmp(argv[i], "--knob")) s_knob = argv[i + 1];
		else if (!strcmp(argv[i], "--max")) { int v = atoi(argv[i + 1]); if (v > 0 && v < EN_MAX_LEN) s_max = v; }
		else if (!strcmp(argv[i], "--wpa")) s_wpa = argv[i + 1];
		else if (!strcmp(argv[i], "-i")) snprintf(s_ifname, sizeof s_ifname, "%s", argv[i + 1]);
		else { fprintf(stderr, "lx-espnow: started by lx-core, not by hand\n"); return 2; }
	}
	/* The app before may have ended just now: its lx-espnow still puts things back */
	char l[80]; snprintf(l, sizeof l, "/run/lx-espnow%s.lock", s_ifname); int lock = open(l, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	for (int k = 0; lock >= 0 && k < 100 && flock(lock, LOCK_EX | LOCK_NB); k++) usleep(50000);
	setpriority(PRIO_PROCESS, 0, -5); srandom(ms() ^ getpid());
	for (;;) {
		static uint8_t b[sizeof(espn_msg_t) + EN_MAX_LEN + 1]; int64_t now = ms(), next = now + 60000;
		if (s_started) { if (s_look) { look(); if (s_only && s_net) wpa("DISCONNECT"); set_channel(); } if (now >= s_stay_end) stay(STAY_MS); next = s_stay_end; }
		for (int i = 0; i < PEND; i++) if (s_p[i].id) { if (now >= s_p[i].end) { tell_sent(s_p[i].id, s_p[i].mac, SENT_NO_ACK); s_p[i].id = 0; } else if (s_p[i].end < next) next = s_p[i].end; }
		int out = 0; for (int i = 0; i < PEND; i++) out += s_p[i].id != 0;
		struct pollfd p[2] = { { APP, out < WINDOW ? POLLIN : 0, 0 }, { s_nl, POLLIN, 0 } }; now = ms();
		if (poll(p, 2, next > now ? next - now : 0) < 0 && errno != EINTR) break;
		if (p[1].revents) drain();
		if (p[0].revents) { ssize_t n = recv(APP, b, sizeof b, MSG_DONTWAIT); if (n > 0) from_app(b, n); else if (n == 0 || (errno != EAGAIN && errno != EINTR)) break; }
	}
	stop(); s_only = false; resume_wifi();
	return 0;
}
