/* lx-espnow with a Wi-Fi driver like the Raspberry Pi's (brcmfmac): every packet sent has the number 0, what became of it is told before the call
 * returns, and received packets say nothing of whom they were for. A child stands in for the kernel. Prints PASS or FAIL lines. */
#define main lxespn_main
#include "../../core/lxespn.c"
#undef main
#include <sys/wait.h>

static int s_bad;
static void check(const char *what, bool y) { printf("%s ESP-NOW, a driver like the Pi 4's: %s\n", y ? "PASS" : "FAIL", what); s_bad += !y; }
static const uint8_t THERE[6] = { 2, 1, 1, 1, 1, 1 }, AWAY[6] = { 2, 9, 9, 9, 9, 9 };

static void out(int fd, msg_t *m) { if (send(fd, m, m->h.nlmsg_len, 0) < 0) _exit(1); }
static void kernel(int fd)
{
	static union { msg_t m; uint8_t b[8192]; } q; static int stays; uint64_t zero = 0; int n;
	while ((n = recv(fd, &q, sizeof q, 0)) > 0) {
		msg_t m; const uint8_t *b = q.m.b; int len = n - NLMSG_LENGTH(GENL_HDRLEN), cmd = q.m.g.cmd; uint32_t seq = q.m.h.nlmsg_seq;
		if (cmd == NL80211_CMD_FRAME) {
			const uint8_t *f = DATA(get(b, len, NL80211_ATTR_FRAME));
			begin(&m, s_fam, NL80211_CMD_FRAME_TX_STATUS, 0); m.h.nlmsg_seq = 0; put_dev(&m); put(&m, NL80211_ATTR_COOKIE, &zero, 8);
			if (memcmp(f + 4, AWAY, 6)) put(&m, NL80211_ATTR_ACK, NULL, 0);
			out(fd, &m);
		}
		if (cmd == NL80211_CMD_REMAIN_ON_CHANNEL) stays++;
		begin(&m, s_fam, cmd, 0); m.h.nlmsg_seq = seq; uint64_t k = cmd == NL80211_CMD_REMAIN_ON_CHANNEL ? (uint64_t)stays : 0; put(&m, NL80211_ATTR_COOKIE, &k, 8); out(fd, &m);
		memset(&m, 0, sizeof m.h + 64); m.h.nlmsg_len = NLMSG_LENGTH(sizeof(struct nlmsgerr)); m.h.nlmsg_type = NLMSG_ERROR; m.h.nlmsg_seq = seq; out(fd, &m);
	}
	_exit(0);
}
static bool told(int fd, uint32_t id, int how)
{
	uint8_t b[2000]; espn_msg_t m; if (recv(fd, b, sizeof b, MSG_DONTWAIT) < (ssize_t)sizeof m) return false;
	memcpy(&m, b, sizeof m); return m.type == ESPN_SENT && m.id == id && m.ok == how;
}
static void send_to(const uint8_t *mac, uint32_t id) { espn_msg_t q = { .type = ESPN_SEND, .id = id, .len = 5 }; memcpy(q.mac, mac, 6); send_packet(&q, (const uint8_t *)"hello"); }

int main(void)
{
	int nl[2], app[2]; if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, nl) || socketpair(AF_UNIX, SOCK_SEQPACKET, 0, app)) return 2;
	fflush(stdout); s_fam = 30; s_wdev = 1; s_if = 3; s_nl = nl[0]; dup2(app[1], APP); pid_t p = fork(); if (!p) { close(nl[0]); kernel(nl[1]); }
	close(nl[1]); s_started = s_open = true; s_chan = 6; memcpy(s_mac, "\2\0\0\0\0\7", 6);
	send_to(THERE, 11); check("sent to one: arrived", told(app[0], 11, SENT_OK));
	send_to(AWAY, 12); check("to somebody who is away: said so at once", told(app[0], 12, SENT_NO_ACK));
	send_to(ALL, 13); check("to all", told(app[0], 13, SENT_OK));
	bool y = true; for (uint32_t i = 100; i < 200; i++) { send_to(i % 3 ? THERE : AWAY, i); y &= told(app[0], i, i % 3 ? SENT_OK : SENT_NO_ACK); }
	check("a hundred in a row, each with its own answer", y);
	uint64_t was = s_cookie; stay(STAY_MS); check("no second stay while one runs: it would not be longer", s_cookie == was);
	msg_t m; begin(&m, s_fam, NL80211_CMD_CANCEL_REMAIN_ON_CHANNEL, 0); put_dev(&m); put(&m, NL80211_ATTR_COOKIE, &s_cookie, 8); event(&m.h);
	stay(STAY_MS); check("a new one as soon as it is over", s_cookie == was + 1);
	uint8_t f[EN_MAX_FRAME], b[2000]; espn_msg_t g; y = true;
	for (int i = 0; i < 3; i++) {                            /* the driver leaves the packet's own number at 0 */
		size_t n = en_build(f, THERE, s_mac, 0, 1, 1, "ab", 2); got_frame(f, n, -40);
		y &= recv(app[0], b, sizeof b, MSG_DONTWAIT) == (ssize_t)sizeof g + 2; memcpy(&g, b, sizeof g); y &= g.type == ESPN_RX && g.rssi == -40;
	}
	check("three packets without numbers are three packets", y);
	close(nl[0]); waitpid(p, NULL, 0); return s_bad != 0;
}
