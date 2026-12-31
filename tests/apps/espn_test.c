/* ESP-NOW's rules, against tests/fake_espnow.py. Exit code = number of failed checks.
 *   espn_test          checks
 *   espn_test none     where there is no ESP-NOW
 *   espn_test wait     waits for a packet until it is asked to end, then returns 7
 *   espn_test only     on a board: off its Wi-Fi network and back
 *   espn_test gone     the radio's program ends meanwhile */
#include "papp/papp.h"
#include <string.h>
PAPP_MANIFEST(.id = "test.espn", .name = "ESPN rules", .version = PAPP_APP_VERSION, .flags = PAPP_MF_HIDDEN);
static int bad;
#define CHECK(c) do { if (!(c)) { papp_log("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static const uint8_t A[6] = { 2, 0, 0, 0, 0, 10 }, B[6] = { 2, 0, 0, 0, 0, 11 }, C[6] = { 2, 0, 0, 0, 0, 12 };
static uint8_t out[PAPP_ESPN_MAX_LEN + 1], in[PAPP_ESPN_MAX_LEN];

int main(int argc, char **argv)
{
	const papp_if_espn_t *E = papp_espn(); papp_espn_info_t i; papp_espn_rx_t rx; papp_espn_sent_t s; papp_espn_stats_t st; papp_espn_peer_t p = { .mac = { 2, 1 } }; int id, r;
	CHECK(E && E->hdr.version == 2); if (!E) return 1;
	if (argc > 1 && !strcmp(argv[1], "none")) {
		CHECK(E->info(&i) == PAPP_E_OK && !i.present); CHECK(E->start(1) == PAPP_E_UNSUPPORTED); CHECK(E->send(NULL, "x", 1) == PAPP_E_UNSUPPORTED); CHECK(E->recv(&rx, in, 9, 50) == PAPP_E_UNSUPPORTED);
		CHECK(E->get_only() == PAPP_E_UNSUPPORTED); E->stop(); return bad;
	}
	if (argc > 1 && !strcmp(argv[1], "wait")) { CHECK(E->start(1) == PAPP_E_OK); return E->recv(&rx, in, sizeof in, PAPP_WAIT_FOREVER) == PAPP_E_EXIT ? 7 : 1; }
	if (argc > 1 && !strcmp(argv[1], "gone")) {
		CHECK(E->start(1) == PAPP_E_OK && E->send(NULL, "gone", 4) > 0); while ((r = E->recv(&rx, in, sizeof in, 3000)) >= 0) {}
		CHECK(r == PAPP_E_UNSUPPORTED); CHECK(E->start(1) == PAPP_E_UNSUPPORTED); CHECK(E->info(&i) == PAPP_E_OK && !i.present); return bad;
	}
	if (argc > 1 && !strcmp(argv[1], "only")) {                          /* on a board that is on a Wi-Fi network */
		CHECK(E->info(&i) == PAPP_E_OK && i.present && i.joined); CHECK(E->set_only(true) == PAPP_E_OK && E->get_only() == 1); CHECK(E->start(6) == PAPP_E_OK);
		papp_delay_ms(3000); CHECK(E->info(&i) == PAPP_E_OK && !i.joined && i.channel == 6); CHECK(E->send(NULL, "x", 1) > 0); CHECK(E->sent(&s, 2000) == 1 && s.status == PAPP_ESPN_SENT_OK);
		E->stop(); CHECK(E->set_only(false) == PAPP_E_OK && E->get_only() == 0);
		for (r = 0; r < 150 && !(E->info(&i) == PAPP_E_OK && i.joined); r++) papp_delay_ms(100);
		papp_log("back on the network after %d ms\n", r * 100); CHECK(i.joined); return bad;
	}
	if (argc > 1 && !strcmp(argv[1], "small")) {
		CHECK(E->info(&i) == PAPP_E_OK && i.present && i.max_len == 1420); CHECK(E->start(3) == PAPP_E_OK); CHECK(E->send(A, out, 1421) == PAPP_E_ARG && E->send(NULL, out, 1470) == PAPP_E_ARG);
		CHECK((id = E->send(A, out, 1420)) > 0); CHECK(E->sent(&s, 2000) == 1 && (int)s.id == id && s.status == PAPP_ESPN_SENT_OK); CHECK(E->recv(&rx, in, sizeof in, 2000) == 1420); return bad;
	}
	for (int k = 0; k < (int)sizeof out; k++) out[k] = k * 7;
	CHECK(E->send(NULL, out, 1) == PAPP_E_UNSUPPORTED); CHECK(E->recv(&rx, in, 9, 0) == PAPP_E_UNSUPPORTED); CHECK(E->set_rate(NULL, 0) == PAPP_E_UNSUPPORTED); CHECK(E->start(14) == PAPP_E_ARG);
	CHECK(E->info(&i) == PAPP_E_OK && i.present && !i.started && i.max_len == 1470 && !memcmp(i.mac, "\2\0\0\0\0\1", 6));
	CHECK(E->get_only() == 0); CHECK(E->set_only(true) == PAPP_E_OK && E->get_only() == 1); CHECK(E->set_only(false) == PAPP_E_OK && E->get_only() == 0);
	CHECK(E->start(3) == PAPP_E_OK); CHECK(E->set_only(true) < 0); CHECK(E->info(&i) == PAPP_E_OK && i.started && i.channel == 3 && !i.peers); CHECK(E->set_rate(NULL, 6) == PAPP_E_ARG && E->set_rate(NULL, 0) == PAPP_E_OK);
	CHECK(E->send(A, out, 0) == PAPP_E_ARG && E->send(A, out, 1471) == PAPP_E_ARG && E->send(A, NULL, 5) == PAPP_E_ARG);
	CHECK(E->recv(&rx, in, 9, 0) == PAPP_E_TIMEOUT); CHECK(E->sent(&s, 0) == PAPP_E_TIMEOUT);
	/* there and back, the largest and the smallest; more than fits is cut */
	int64_t t = papp_time_us();
	CHECK((id = E->send(A, out, 1470)) > 0); CHECK(E->sent(&s, 2000) == 1 && (int)s.id == id && s.status == PAPP_ESPN_SENT_OK && !memcmp(s.mac, A, 6) && s.time_us >= t);
	CHECK(E->recv(&rx, in, sizeof in, 2000) == 1470 && !memcmp(in, out, 1470) && !memcmp(rx.mac, A, 6) && !rx.broadcast && rx.rssi == -40 && rx.channel == 3 && rx.len == 1470 && rx.time_us >= t && rx.time_us <= papp_time_us());
	CHECK(E->send(A, out, 1470) > id); memset(in, 9, 20); CHECK(E->recv(&rx, in, 10, 2000) == 10 && rx.len == 1470 && in[10] == 9 && !memcmp(in, out, 10)); CHECK(E->sent(&s, 2000) == 1);
	CHECK((id = E->send(B, out, 1)) > 0); CHECK(E->sent(&s, 2000) == 1 && (int)s.id == id && s.status == PAPP_ESPN_SENT_NO_ACK);
	/* 100 come while nobody reads: 64 are kept, the oldest first */
	CHECK(E->send(NULL, "flood", 5) > 0); papp_delay_ms(400);
	for (r = 0; r < 64; r++) CHECK(E->recv(&rx, in, sizeof in, 0) == 1470 && in[0] == r && in[1469] == r && rx.broadcast);
	CHECK(E->recv(&rx, in, sizeof in, 0) == PAPP_E_TIMEOUT); CHECK(E->stats(&st) == PAPP_E_OK && st.received == 102 && st.rx_dropped == 36 && st.sent == 4 && st.delivered == 3 && st.no_ack == 1);
	/* the queue of 16 */
	for (r = 0; r < 16; r++) CHECK(E->send(C, "x", 1) > 0);
	t = papp_time_us(); CHECK(E->send(C, "x", 1) == PAPP_E_LIMIT && papp_time_us() - t > 90000); E->info(&i); CHECK(E->send(C, "x", 1) > 0); CHECK(i.peers == 3);
	/* peers */
	E->del_peer(C); CHECK(E->del_peer(C) == PAPP_E_ARG); for (r = 0; r < 17; r++) { p.mac[5] = r; CHECK(E->add_peer(&p) == PAPP_E_OK); }
	CHECK(E->add_peer(&p) == PAPP_E_OK); p.mac[5] = 99; CHECK(E->add_peer(&p) == PAPP_E_LIMIT); CHECK(E->send(p.mac, "x", 1) == PAPP_E_LIMIT); p.mac[5] = 0; p.encrypt = 1; CHECK(E->add_peer(&p) == PAPP_E_UNSUPPORTED);
	/* the last 32 reports are kept */
	E->info(&i); while (E->sent(&s, 50) == 1) {}
	for (r = 0; r < 40; r++) { CHECK((id = E->send(B, "x", 1)) > 0); papp_delay_ms(2); }
	papp_delay_ms(200); for (r = 0; E->sent(&s, 0) == 1; r++) if (!r) CHECK((int)s.id == id - 31);
	CHECK(r == 32 && (int)s.id == id);
	CHECK(E->start(11) == PAPP_E_OK); CHECK(E->info(&i) == PAPP_E_OK && i.channel == 11 && i.peers == 19);          /* another channel, the peers stay */
	CHECK(E->send(A, "x", 1) > 0); papp_delay_ms(100); E->stop(); CHECK(E->recv(&rx, in, 9, 0) == PAPP_E_UNSUPPORTED);
	CHECK(E->start(1) == PAPP_E_OK && E->info(&i) == PAPP_E_OK && !i.peers); CHECK(E->recv(&rx, in, 9, 0) == PAPP_E_TIMEOUT); CHECK(E->stats(&st) == PAPP_E_OK && !st.sent && !st.received);
	papp_log("espn_test: %d failed\n", bad);
	return bad;
}
