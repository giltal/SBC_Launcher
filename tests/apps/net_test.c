/* NET against tests/net.py's own server on this machine: net_test <port> <tls port> <file with its certificate> | wait <port> | info */
#include "papp/papp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
PAPP_MANIFEST(.id = "test.net_sbc", .name = "Net test", .version = PAPP_APP_VERSION, .flags = PAPP_MF_HIDDEN);
static const papp_if_net_t *net; static int bad, port, tport; static char ca[8192];
#define OK(c, ...) do { bool y = (c); if (!y) bad++; printf("%s ", y ? "ok  " : "FAIL"); printf(__VA_ARGS__); putchar('\n'); } while (0)
static papp_addr_t at(int p) { return (papp_addr_t){ .family = PAPP_AF_INET, .port = p, .ip = { 127, 0, 0, 1 } }; }
static int ms(int64_t t) { return (int)((papp_time_us() - t) / 1000); }

static papp_sock_t *dial(int p) { int e; papp_addr_t a = at(p); papp_sock_t *s = net->socket(PAPP_SOCK_TCP, &e); if (s && (e = net->connect(s, &a, 3000))) { net->close(s); s = NULL; } return s; }
/* sends n bytes and gets them back at the same time, as a program with one thread does */
static bool echo(papp_sock_t *s, size_t n)
{
	static uint8_t b[65536], c[65536]; size_t out = 0, in = 0; uint32_t x = 1, y = 1;
	while (in < n) {
		papp_poll_t p = { s, PAPP_POLL_IN | (out < n ? PAPP_POLL_OUT : 0), 0 }; int r = net->poll(&p, 1, 5000); if (r != 1) return false;
		if (p.got & PAPP_POLL_OUT && out < n) {
			size_t k = n - out < sizeof b ? n - out : sizeof b; uint32_t z = x; for (size_t i = 0; i < k; i++) b[i] = (z = z * 1103515245 + 12345) >> 16;
			r = net->send(s, b, k, 0); if (r < 0 && r != PAPP_E_TIMEOUT) return false;
			if (r > 0) { for (int i = 0; i < r; i++) x = x * 1103515245 + 12345; out += r; }
		}
		if (p.got & PAPP_POLL_IN) {
			r = net->recv(s, c, sizeof c, 5000); if (r <= 0) return false;
			for (int i = 0; i < r; i++) if (c[i] != (uint8_t)((y = y * 1103515245 + 12345) >> 16)) return false;
			in += r;
		}
	}
	return true;
}
static char body[70000];
static int get(const char *method, const char *path, int p, bool tls, const char *data, int *got, long *len)
{
	char u[200]; int st, n; snprintf(u, sizeof u, "%s://127.0.0.1:%d%s", tls ? "https" : "http", p, path); *got = 0;
	papp_http_req_t q = { .method = method, .url = u, .body = data, .body_len = data ? strlen(data) : 0, .timeout_ms = 3000, .insecure = tls, .headers = "X-Test: yes\r\n" };
	papp_http_t *h = net->http_open(&q, &st); if (!h) return st;
	if (len) *len = net->http_length(h);
	while ((n = net->http_read(h, body + *got, sizeof body - 1 - *got > 1000 ? 1000 : sizeof body - 1 - *got)) > 0) *got += n;
	body[*got] = 0; net->http_close(h); return n < 0 ? n : st;
}

int main(int argc, char **argv)
{
	int e, r, n; papp_sock_t *s, *l, *c, *many[9]; papp_addr_t a; char b[256]; int64_t t; long len; papp_net_info_t i;
	if (!(net = papp_net())) return 100;
	if (argc > 1 && !strcmp(argv[1], "info")) {
		r = net->up(argc > 2 ? atoi(argv[2]) : 1000); net->info(&i);
		printf("up %d state %d ssid %s rssi %d channel %d ip %d.%d.%d.%d gw %d.%d.%d.%d dns %d.%d.%d.%d\n", r, i.state, i.ssid[0] ? !strcmp(i.ssid, "Ethernet") ? "Ethernet" : "(a Wi-Fi name)" : "-", i.rssi, i.channel,
		       i.ip[0], i.ip[1], i.ip[2], i.ip[3], i.gateway[0], i.gateway[1], i.gateway[2], i.gateway[3], i.dns[0], i.dns[1], i.dns[2], i.dns[3]);
		papp_net_event_t v; while (net->poll_event(&v)) printf("event %d\n", v.type);
		return 0;
	}
	if (argc > 2 && !strcmp(argv[1], "wait")) { s = dial(atoi(argv[2])); puts("waiting"); r = s ? net->recv(s, b, 10, PAPP_WAIT_FOREVER) : -99; printf("recv %d\n", r); return r == PAPP_E_EXIT ? 7 : 1; }
	if (argc < 4) return 2;
	port = atoi(argv[1]); tport = atoi(argv[2]); FILE *f = fopen(argv[3], "r"); if (f) { ca[fread(ca, 1, sizeof ca - 1, f)] = 0; fclose(f); }

	r = net->resolve("localhost", &a, 5000); OK(!r && a.ip[0] == 127, "a name is found (%d)", r);
	r = net->resolve("no-such-host.invalid", &a, 10000); OK(r == PAPP_E_DNS || r == PAPP_E_TIMEOUT, "a name that is not there (%d)", r);
	OK(net->resolve("", &a, 100) == PAPP_E_ARG && net->resolve(NULL, &a, 100) == PAPP_E_ARG, "no name");

	s = dial(port); OK(s != NULL, "TCP connects"); if (!s) return 1;
	net->set_opt(s, PAPP_SO_NODELAY, 1); OK(net->set_opt(s, PAPP_SO_KEEPALIVE, 10) == 0 && net->set_opt(s, PAPP_SO_BROADCAST, 1) == PAPP_E_ARG, "options");
	r = net->send(s, "echo\n", 5, 1000); OK(r == 5 && echo(s, 4 << 20), "4 MB there and back over TCP");
	t = papp_time_us(); r = net->recv(s, b, sizeof b, 300); OK(r == PAPP_E_TIMEOUT && ms(t) >= 290 && ms(t) < 800, "nothing comes: %d after %d ms", r, ms(t));
	r = net->recv(s, b, sizeof b, 0); OK(r == PAPP_E_TIMEOUT, "not waiting at all: %d", r);
	papp_poll_t p = { s, PAPP_POLL_IN, 9 }; t = papp_time_us(); r = net->poll(&p, 1, 200); OK(r == 0 && !p.got && ms(t) >= 190, "poll with nothing to read: %d", r);
	OK(net->local_addr(s, &a) == 0 && a.port && a.ip[0] == 127, "its own address"); net->close(s);
	OK(net->send(s, "x", 1, 0) == PAPP_E_ARG && net->recv(NULL, b, 1, 0) == PAPP_E_ARG, "a closed socket is refused");
	s = dial(port); net->send(s, "bye\n", 4, 1000); OK(net->recv(s, b, sizeof b, 2000) == 0, "the other side closes");
	for (r = n = 0; n < 50 && r >= 0; n++) { r = net->send(s, b, sizeof b, 100); papp_delay_ms(5); } OK(r == PAPP_E_RESET, "sending to nobody: %d", r); net->close(s);
	a = at(1); s = net->socket(PAPP_SOCK_TCP, &e); r = net->connect(s, &a, 2000); OK(r == PAPP_E_REFUSED, "nobody listens: %d", r); net->close(s);
	for (n = 0; n < 9; n++) many[n] = net->socket(PAPP_SOCK_UDP, &e);
	OK(many[7] && !many[8] && e == PAPP_E_LIMIT, "eight sockets, no more"); for (n = 0; n < 8; n++) net->close(many[n]);

	l = net->socket(PAPP_SOCK_TCP, &e); net->bind(l, 0); r = net->listen(l, 2); net->local_addr(l, &a); a.ip[0] = 127; a.ip[3] = 1;
	t = papp_time_us(); OK(!r && !net->accept(l, NULL, 200, &e) && e == PAPP_E_TIMEOUT && ms(t) >= 190, "nobody calls: %d", e);
	c = net->socket(PAPP_SOCK_TCP, &e); r = net->connect(c, &a, 1000); papp_addr_t from; s = net->accept(l, &from, 1000, &e);
	OK(!r && s && from.ip[0] == 127 && net->send(c, "ping", 4, 100) == 4 && net->recv(s, b, 9, 1000) == 4 && !memcmp(b, "ping", 4), "being a server"); net->close(s); net->close(c); net->close(l);

	s = net->socket(PAPP_SOCK_UDP, &e); a = at(port); r = net->sendto(s, "hello", 5, &a); n = net->recvfrom(s, b, sizeof b, &from, 2000);
	OK(r == 5 && n == 5 && !memcmp(b, "HELLO", 5) && from.port == port, "UDP there and back"); OK(net->set_opt(s, PAPP_SO_BROADCAST, 1) == 0 && net->listen(s, 1) == PAPP_E_ARG, "UDP options"); net->close(s);

	papp_tls_cfg_t own = { .ca_pem = ca, .timeout_ms = 5000 }, open = { .insecure = 1, .timeout_ms = 5000 }, junk = { .ca_pem = "nonsense", .timeout_ms = 5000 };
	s = net->tls_connect("localhost", tport, &own, &e); OK(s != NULL, "TLS with a certificate of our own (%d)", e);
	if (s) { net->send(s, "echo\n", 5, 1000); OK(echo(s, 4 << 20), "4 MB there and back over TLS"); r = net->recv(s, b, 9, 200); OK(r == PAPP_E_TIMEOUT, "TLS, nothing comes: %d", r); net->close(s); }
	s = net->tls_connect("127.0.0.1", tport, &own, &e); OK(s != NULL, "TLS by address (%d)", e); if (s) net->close(s);
	s = net->tls_connect("localhost", tport, NULL, &e); OK(!s && e == PAPP_E_CERT, "TLS: a certificate nobody vouches for: %d", e);
	s = net->tls_connect("127.0.0.2", tport, &own, &e); OK(!s && e == PAPP_E_CERT, "TLS: a certificate for another address: %d", e);
	s = net->tls_connect("localhost", tport, &junk, &e); OK(!s && e == PAPP_E_ARG, "TLS: nonsense for a certificate: %d", e);
	s = net->tls_connect("localhost", port, &open, &e); OK(!s && (e == PAPP_E_TLS || e == PAPP_E_RESET), "TLS to a server without it: %d", e);
	s = net->tls_connect("localhost", tport, &open, &e); OK(s != NULL, "TLS without a check (%d)", e);
	if (s) {
		net->send(s, "ten\n", 4, 1000); r = net->recv(s, b, 3, 2000); papp_poll_t q = { s, PAPP_POLL_IN, 0 };
		OK(r == 3 && net->poll(&q, 1, 0) == 1 && net->recv(s, b, 9, 0) == 7, "TLS: poll knows what is already decrypted");
		c = net->tls_connect("localhost", tport, &open, &e); papp_sock_t *d = net->tls_connect("localhost", tport, &open, &e); OK(c && !d && e == PAPP_E_LIMIT, "two TLS connections, no more"); net->close(c);
		net->send(s, "bye\n", 4, 1000); r = net->recv(s, b, 9, 2000); OK(r == 0, "TLS: the other side closes: %d", r);
		for (r = n = 0; n < 50 && r >= 0; n++) { r = net->send(s, b, sizeof b, 100); papp_delay_ms(5); } OK(r < 0, "TLS: sending to nobody does not end the app: %d", r); net->close(s);
	}

	for (int tls = 0; tls < 2; tls++) {
		int q = tls ? tport : port; const char *w = tls ? "https" : "http";
		r = get(NULL, "/len", q, tls, NULL, &n, &len); OK(r == 200 && n == 50000 && len == n && body[49999] == 'z', "%s: length known: %d, %d bytes", w, r, n);
		r = get(NULL, "/chunked", q, tls, NULL, &n, &len); OK(r == 200 && n == 50000 && len == -1 && body[49999] == 'z', "%s: in chunks: %d, %d bytes", w, r, n);
		r = get(NULL, "/close", q, tls, NULL, &n, &len); OK(r == 200 && n == 50000 && len == -1, "%s: until it closes: %d, %d bytes", w, r, n);
		r = get(NULL, "/go", q, tls, NULL, &n, &len); OK(r == 200 && n == 50000, "%s: sent on, twice: %d", w, r);
		r = get(NULL, "/loop", q, tls, NULL, &n, &len); OK(r == PAPP_E_HTTP, "%s: sent on for ever: %d", w, r);
		r = get("POST", "/post", q, tls, "some text", &n, &len); OK(r == 200 && !strcmp(body, "POST yes some text"), "%s: POST: %d \"%.40s\"", w, r, body);
		r = get("POST", "/post303", q, tls, "x", &n, &len); OK(r == 200 && n == 50000, "%s: POST, then GET: %d", w, r);
		r = get("HEAD", "/len", q, tls, NULL, &n, &len); OK(r == 200 && !n && len == 50000, "%s: HEAD: %d", w, r);
		r = get(NULL, "/nothing", q, tls, NULL, &n, &len); OK(r == 404, "%s: not there: %d", w, r);
		r = get(NULL, "/short", q, tls, NULL, &n, &len); OK(r == PAPP_E_RESET, "%s: cut short: %d", w, r);
		r = get(NULL, "/shortchunk", q, tls, NULL, &n, &len); OK(r == PAPP_E_RESET, "%s: cut short in a chunk: %d", w, r);
		r = get(NULL, "/garbage", q, tls, NULL, &n, &len); OK(r == PAPP_E_HTTP, "%s: nonsense: %d", w, r);
		r = get(NULL, "/huge", q, tls, NULL, &n, &len); OK(r == PAPP_E_HTTP, "%s: headers without end: %d", w, r);
		r = get(NULL, "/a b", q, tls, NULL, &n, &len); OK(r == PAPP_E_ARG, "%s: a space in the address: %d", w, r);
		t = papp_time_us(); r = get(NULL, "/slow", q, tls, NULL, &n, &len); OK(r == PAPP_E_TIMEOUT && ms(t) >= 2900 && ms(t) < 5000, "%s: no answer: %d after %d ms", w, r, ms(t));
	}
	snprintf(b, sizeof b, "https://localhost:%d/len", tport); papp_http_req_t q = { .url = b, .timeout_ms = 3000 }; OK(!net->http_open(&q, &e) && e == PAPP_E_CERT, "https: a certificate nobody vouches for: %d", e);
	snprintf(b, sizeof b, "http://localhost:%d/len", port); papp_http_t *h = net->http_open(&q, &e), *h2 = net->http_open(&q, &r), *h3 = net->http_open(&q, &n);
	OK(h && h2 && !h3 && n == PAPP_E_LIMIT, "two requests at once, no more"); char v[8]; OK(net->http_header(h, "content-type", v, sizeof v) == 10 && !strcmp(v, "text/pl") && net->http_header(h, "Nope", v, 8) == -1, "a header"); net->http_close(h); net->http_close(h2);
	for (n = r = 0; n < 200; n++) { if ((s = dial(port))) r++; net->close(s); } OK(r == 200, "200 connections one after the other");
	OK(net->scan((papp_net_ap_t[1]){ 0 }, 1, 100) == PAPP_E_UNSUPPORTED && net->join("x", NULL, 100) == PAPP_E_UNSUPPORTED && net->ap_start("x", NULL, 0, 1) == PAPP_E_UNSUPPORTED, "what an app may not do says so");
	printf("%d failed\n", bad); return bad;
}
