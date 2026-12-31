/* ESPN: ESP-NOW. The radio is lx-espnow's: lx-core starts it when the app first asks, and hands over a socket to it. Here are the app's
 * queues, and the list of peers, which ESP-NOW over this radio does not need: any address can be sent to.
 * Not here: encrypted peers (PAPP_E_UNSUPPORTED), and the air rate, which the Wi-Fi driver chooses by itself. */
#include "lx_espn.h"
#include "run.h"
#include <stdlib.h>

enum { RXQ = 64, SENTQ = 32, SENDING = 16 };
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER, s_call = PTHREAD_MUTEX_INITIALIZER;     /* s_call: one question at a time */
static pthread_cond_t s_cv;
static int s_fd = -1; static uint32_t s_max = PAPP_ESPN_MAX_LEN;     /* what this Wi-Fi chip sends at most */
static enum { NO, ASKED, YES, GONE } s_radio;      /* GONE: this board has none, or lx-espnow has ended */
static espn_msg_t s_info; static bool s_answered, s_started;
static struct { papp_espn_rx_t r; uint8_t d[PAPP_ESPN_MAX_LEN]; } *s_rx; static unsigned s_rh, s_rt, s_sh, s_st;
static papp_espn_sent_t s_sent[SENTQ]; static papp_espn_stats_t s_stats; static uint32_t s_id; static int s_sending;
static uint8_t s_peer[PAPP_ESPN_MAX_PEERS][6]; static int s_peers;
static const uint8_t ALL[6] = { 255, 255, 255, 255, 255, 255 };

static bool wait_until(const struct timespec *t) { return pthread_cond_timedwait(&s_cv, &s_mx, t) == 0; }
static bool exiting(void) { return atomic_load(&g_exit); }

static void *reader(void *arg)
{
	static uint8_t b[sizeof(espn_msg_t) + PAPP_ESPN_MAX_LEN]; ssize_t n; (void)arg;
	while ((n = recv(s_fd, b, sizeof b, 0)) != 0) {
		espn_msg_t m; if (n < 0) { if (errno == EINTR) continue; break; }
		if (n < (ssize_t)sizeof m) continue;
		memcpy(&m, b, sizeof m); if (n != (ssize_t)sizeof m + m.len) continue;
		pthread_mutex_lock(&s_mx);
		if (m.type == ESPN_INFO) { s_info = m; s_answered = true; if (m.id && m.id < PAPP_ESPN_MAX_LEN) s_max = m.id; }
		else if (m.type == ESPN_RX && s_started) {
			s_stats.received++;
			if (s_rh - s_rt == RXQ) s_stats.rx_dropped++;
			else {
				s_rx[s_rh % RXQ].r = (papp_espn_rx_t){ .broadcast = m.all, .rssi = m.rssi, .channel = m.channel, .len = m.len, .time_us = papp_now() };
				memcpy(s_rx[s_rh % RXQ].r.mac, m.mac, 6); memcpy(s_rx[s_rh % RXQ].d, b + sizeof m, m.len); s_rh++;
			}
		} else if (m.type == ESPN_SENT && s_started) {
			if (s_sending) s_sending--;
			if (m.ok == PAPP_ESPN_SENT_OK) s_stats.delivered++; else if (m.ok == PAPP_ESPN_SENT_NO_ACK) s_stats.no_ack++; else s_stats.failed++;
			if (s_sh - s_st == SENTQ) s_st++;                 /* the last ones are kept */
			s_sent[s_sh % SENTQ] = (papp_espn_sent_t){ .id = m.id, .status = m.ok, .time_us = papp_now() }; memcpy(s_sent[s_sh++ % SENTQ].mac, m.mac, 6);
		}
		pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx);
	}
	pthread_mutex_lock(&s_mx); s_radio = GONE; s_started = false; pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx);
	return NULL;
}
void espn_radio(int fd)                                               /* from the socket thread: lx-core's answer. -1 = none here; takes fd */
{
	pthread_t t; pthread_attr_t a;
	pthread_mutex_lock(&s_mx);
	if (s_radio == ASKED && fd >= 0) {
		s_fd = fd; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 65536); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
		s_radio = pthread_create(&t, &a, reader, NULL) ? GONE : YES; pthread_attr_destroy(&a);
	} else { if (fd >= 0) close(fd); if (s_radio == ASKED) s_radio = GONE; }
	pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx);
}
void espn_wake(void) { pthread_mutex_lock(&s_mx); pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx); }
void espn_init(void) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&s_cv, &a); }

/* Asks lx-espnow and waits for its answer, which is then in *o. false = there is none. s_mx is held */
static bool ask(espn_msg_t m, uint32_t ms, espn_msg_t *o)
{
	struct timespec t = deadline(ms);
	if (s_radio == NO) {
		lx_msg_t q = { .type = LX_RADIO }; s_radio = ASKED;
		if ((!s_rx && !(s_rx = calloc(RXQ, sizeof *s_rx))) || core_send(&q, -1)) s_radio = GONE;
	}
	while (s_radio == ASKED) if (!wait_until(&t)) return false;
	if (s_radio != YES) return false;
	s_answered = false; if (send(s_fd, &m, sizeof m, MSG_NOSIGNAL) != sizeof m) return false;
	while (!s_answered && s_radio == YES) if (!wait_until(&t)) return false;
	*o = s_info; return s_answered;
}
#define CALL pthread_mutex_lock(&s_call); pthread_mutex_lock(&s_mx)
#define DONE pthread_mutex_unlock(&s_mx); pthread_mutex_unlock(&s_call)

static int info(papp_espn_info_t *o)
{
	espn_msg_t a; if (!o) return PAPP_E_ARG;
	memset(o, 0, sizeof *o); CALL;
	if (ask((espn_msg_t){ .type = ESPN_INFO }, 8000, &a) && a.ok) { o->present = 1; o->started = s_started; o->channel = a.channel; o->joined = a.joined; memcpy(o->mac, a.mac, 6); o->peers = s_peers; }
	o->max_len = (uint16_t)s_max;
	DONE;
	return PAPP_E_OK;
}
static void forget(void) { s_started = false; s_rh = s_rt = s_sh = s_st = 0; s_sending = s_peers = 0; }
static int start(uint8_t channel)
{
	espn_msg_t a; int r; if (channel > 13) return PAPP_E_ARG;
	CALL;
	bool was = s_started; if (!was) memset(&s_stats, 0, sizeof s_stats);
	s_started = true;                                             /* before the answer: packets may come at once */
	r = !ask((espn_msg_t){ .type = ESPN_START, .channel = channel }, 12000, &a) ? s_radio == YES ? PAPP_E_IO : PAPP_E_UNSUPPORTED : a.ok == 1 ? PAPP_E_OK : a.ok ? PAPP_E_IO : PAPP_E_UNSUPPORTED;
	if (r) forget();
	DONE;
	return r;
}
static void stop(void)
{
	espn_msg_t a; CALL;
	if (s_started) { forget(); pthread_cond_broadcast(&s_cv); ask((espn_msg_t){ .type = ESPN_STOP }, 4000, &a); }
	DONE;
}
static int peer(const uint8_t *mac) { int i = 0; while (i < s_peers && memcmp(s_peer[i], mac, 6)) i++; return i; }
static int add(const uint8_t *mac)
{
	int i = peer(mac); if (i < s_peers) return PAPP_E_OK;
	if (i == PAPP_ESPN_MAX_PEERS) return PAPP_E_LIMIT;
	memcpy(s_peer[s_peers++], mac, 6); return PAPP_E_OK;
}
static int set_pmk(const uint8_t pmk[16]) { return pmk ? PAPP_E_OK : PAPP_E_ARG; }
static int add_peer(const papp_espn_peer_t *p)
{
	if (!p || p->rate > PAPP_ESPN_RATE_54M || p->mac[0] & 1) return PAPP_E_ARG;
	if (p->encrypt) return PAPP_E_UNSUPPORTED;                    /* rather than send readable what should be secret */
	pthread_mutex_lock(&s_mx); int r = s_started ? add(p->mac) : PAPP_E_UNSUPPORTED; pthread_mutex_unlock(&s_mx); return r;
}
static int del_peer(const uint8_t mac[6])
{
	if (!mac) return PAPP_E_ARG;
	pthread_mutex_lock(&s_mx); int i = peer(mac), r = i < s_peers ? PAPP_E_OK : PAPP_E_ARG; if (!r) memmove(s_peer[i], s_peer[i + 1], (--s_peers - i) * 6); pthread_mutex_unlock(&s_mx); return r;
}
static int send_(const uint8_t *mac, const void *data, size_t len)
{
	espn_msg_t m = { .type = ESPN_SEND, .len = len }; struct timespec t = deadline(100); int r = 0;
	if (!data || !len || len > PAPP_ESPN_MAX_LEN) return PAPP_E_ARG;
	memcpy(m.mac, mac ? mac : ALL, 6);
	pthread_mutex_lock(&s_mx); if (len > s_max) { pthread_mutex_unlock(&s_mx); return PAPP_E_ARG; }
	while (s_started && !exiting() && s_sending >= SENDING) if (!wait_until(&t)) break;
	if (exiting()) r = PAPP_E_EXIT; else if (!s_started) r = PAPP_E_UNSUPPORTED; else if (s_sending >= SENDING) r = PAPP_E_LIMIT; else if (!(m.mac[0] & 1)) r = add(m.mac);
	if (!r) {
		struct iovec v[2] = { { &m, sizeof m }, { (void *)data, len } }; struct msghdr h = { .msg_iov = v, .msg_iovlen = 2 };
		if (++s_id > INT32_MAX) s_id = 1;
		m.id = s_id;
		if (sendmsg(s_fd, &h, MSG_DONTWAIT | MSG_NOSIGNAL) < 0) r = PAPP_E_LIMIT; else { s_sending++; s_stats.sent++; r = m.id; }
	}
	pthread_mutex_unlock(&s_mx);
	return r;
}
static int recv_(papp_espn_rx_t *rx, void *buf, size_t size, uint32_t timeout_ms)
{
	struct timespec t = deadline(timeout_ms); int r; if (!buf && size) return PAPP_E_ARG;
	pthread_mutex_lock(&s_mx);
	while (s_started && !exiting() && s_rh == s_rt && timeout_ms) if (!wait_until(&t)) break;
	if (exiting()) r = PAPP_E_EXIT; else if (!s_started) r = PAPP_E_UNSUPPORTED; else if (s_rh == s_rt) r = PAPP_E_TIMEOUT;
	else { unsigned i = s_rt++ % RXQ; r = s_rx[i].r.len < size ? s_rx[i].r.len : (int)size; if (rx) *rx = s_rx[i].r; if (r) memcpy(buf, s_rx[i].d, r); }
	pthread_mutex_unlock(&s_mx);
	return r;
}
static int sent(papp_espn_sent_t *o, uint32_t timeout_ms)
{
	struct timespec t = deadline(timeout_ms); int r; if (!o) return PAPP_E_ARG;
	pthread_mutex_lock(&s_mx);
	while (s_started && !exiting() && s_sh == s_st && timeout_ms) if (!wait_until(&t)) break;
	if (exiting()) r = PAPP_E_EXIT; else if (s_sh == s_st) r = PAPP_E_TIMEOUT; else { *o = s_sent[s_st++ % SENTQ]; r = 1; }
	pthread_mutex_unlock(&s_mx);
	return r;
}
static int stats(papp_espn_stats_t *o) { if (!o) return PAPP_E_ARG; pthread_mutex_lock(&s_mx); *o = s_stats; pthread_mutex_unlock(&s_mx); return PAPP_E_OK; }
static int set_rate(const uint8_t *mac, uint8_t rate) { (void)mac; return rate > PAPP_ESPN_RATE_54M ? PAPP_E_ARG : s_started ? PAPP_E_OK : PAPP_E_UNSUPPORTED; }
static int only(int type, bool on)
{
	espn_msg_t a; int r; CALL;
	r = type == ESPN_ONLY && s_started ? PAPP_E_ARG : !ask((espn_msg_t){ .type = type, .ok = on }, 8000, &a) || !a.ok ? PAPP_E_UNSUPPORTED : type == ESPN_ONLY ? PAPP_E_OK : a.only;
	DONE; return r;
}
static int get_only(void) { return only(ESPN_INFO, false); }
static int set_only(bool on) { return only(ESPN_ONLY, on); }
const papp_if_espn_t g_if_espn = { { PAPP_IF_ESPN, PAPP_IF_ESPN_VER, sizeof(papp_if_espn_t) }, info, start, stop, set_pmk, add_peer, del_peer, send_, recv_, sent, stats, set_rate, get_only, set_only };
