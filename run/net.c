/* NET: sockets, TLS and an HTTP/1.1 client, all inside the app's own process; the system has the network up by itself. What a call does and
 * answers is as on the P4 (its lx_svc_net.c). A wait ends at once when the app is asked to end: the descriptor s_bell is in every poll().
 * OpenSSL is loaded at the first TLS connection, so that other apps do not pay for it.
 * Not here (PAPP_E_UNSUPPORTED): scan(), join() and ap_start(), which need rights over the radio that an app does not have. */
#include "run.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <linux/genetlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/eventfd.h>

enum { WAIT_MS = 15000, HOST_MAX = 254, URL_MAX = 2048, HDR_MAX = 16384 };     /* the P4's: release downloads redirect to long addresses, with long headers */
#define CA_FILE "/etc/ssl/certs/ca-certificates.crt"

struct papp_sock { bool used; uint8_t type; int fd; SSL *ssl; };
struct papp_http { bool used, chunked, eof, done; struct papp_sock *s; char *hdr; uint8_t *buf; int pos, len; long length, left, chunk; uint32_t ms; };
static struct papp_sock s_socks[PAPP_NET_MAX_SOCKETS]; static struct papp_http s_http[PAPP_NET_MAX_HTTP];
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER; static int s_bell = -1;

void net_init(void) { s_bell = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK); }
void net_wake(void) { uint64_t one = 1; if (write(s_bell, &one, 8) < 0) return; }       /* never read: it stays rung */

/* -- waiting -- */
static int64_t until(uint32_t ms) { return ms == PAPP_WAIT_FOREVER ? INT64_MAX : papp_now() + ms * 1000LL; }
static int err_of(int e)
{
	switch (e) {
	case ECONNREFUSED: return PAPP_E_REFUSED;
	case ECONNRESET: case ECONNABORTED: case EPIPE: case ENOTCONN: return PAPP_E_RESET;
	case EHOSTUNREACH: case ENETUNREACH: case ENETDOWN: return PAPP_E_NOT_CONNECTED;
	case ENOMEM: case ENOBUFS: return PAPP_E_NOMEM;
	case ETIMEDOUT: return PAPP_E_TIMEOUT;
	case ENFILE: case EMFILE: return PAPP_E_LIMIT;
	case EINVAL: case EADDRINUSE: case EADDRNOTAVAIL: case EAFNOSUPPORT: case EACCES: case EPERM: return PAPP_E_ARG;
	default: return PAPP_E_IO;
	}
}
/* How many of p[0..n-1] are ready, 0 = the time is over, or PAPP_E_EXIT. p[n] is the bell's place */
static int wait_all(struct pollfd *p, int n, int64_t end)
{
	p[n] = (struct pollfd){ s_bell, POLLIN, 0 };
	for (;;) {
		if (atomic_load(&g_exit)) return PAPP_E_EXIT;
		int64_t left = end == INT64_MAX ? -1 : (end - papp_now() + 999) / 1000; if (end != INT64_MAX && left < 0) left = 0;
		int r = poll(p, n + 1, left > 60000 ? 60000 : (int)left);
		if (p[n].revents && r > 0) return PAPP_E_EXIT;
		if (r > 0) return r;
		if (r < 0 && errno != EINTR) return PAPP_E_IO;
		if (end != INT64_MAX && papp_now() >= end) return 0;
	}
}
static int wait_fd(int fd, short what, int64_t end)
{
	struct pollfd p[2] = { { fd, what, 0 } }; int r = wait_all(p, 1, end);
	return r ? r : PAPP_E_TIMEOUT;
}

/* -- the sockets of the app -- */
static struct papp_sock *slot_new(int type, int fd)                   /* takes fd */
{
	struct papp_sock *s = NULL;
	pthread_mutex_lock(&s_mx);
	for (int i = 0; i < PAPP_NET_MAX_SOCKETS && !s; i++) if (!s_socks[i].used) { s = &s_socks[i]; *s = (struct papp_sock){ .used = true, .type = type, .fd = fd }; }
	pthread_mutex_unlock(&s_mx);
	if (!s) close(fd);
	return s;
}
static struct papp_sock *slot(papp_sock_t *h)
{
	for (int i = 0; i < PAPP_NET_MAX_SOCKETS; i++) if (h == &s_socks[i]) return h->used ? h : NULL;
	return NULL;
}

/* -- TLS -- */
#define SSL_CALLS(F) F(TLS_client_method) F(SSL_CTX_new) F(SSL_CTX_free) F(SSL_CTX_ctrl) F(SSL_CTX_set_options) F(SSL_CTX_set_verify) \
	F(SSL_CTX_load_verify_locations) F(SSL_CTX_get_cert_store) F(SSL_new) F(SSL_free) F(SSL_set_fd) F(SSL_ctrl) F(SSL_get0_param) \
	F(SSL_set_alpn_protos) F(SSL_connect) F(SSL_read) F(SSL_write) F(SSL_pending) F(SSL_shutdown) F(SSL_get_error) F(SSL_get_verify_result)
#define CRYPTO_CALLS(F) F(ERR_clear_error) F(ERR_get_error) F(ERR_error_string_n) F(BIO_new_mem_buf) F(BIO_free) F(PEM_read_bio_X509) F(X509_free) \
	F(X509_STORE_add_cert) F(X509_VERIFY_PARAM_set1_host) F(X509_VERIFY_PARAM_set1_ip_asc)
static struct {
#define F(n) __typeof__(&n) n;
	SSL_CALLS(F) CRYPTO_CALLS(F)
#undef F
} o;
static SSL_CTX *s_ctx, *s_open; static bool s_ssl;                    /* with the system's certificates; without any check */

static bool load_ssl(void)
{
	void *ssl = dlopen("libssl.so.3", RTLD_NOW | RTLD_LOCAL), *crypto = ssl ? dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL) : NULL;
	if (!crypto) { fprintf(stderr, "lx-run: TLS: %s\n", dlerror()); return false; }
#define F(n) if (!(*(void **)&o.n = dlsym(ssl, #n))) { fprintf(stderr, "lx-run: TLS: no " #n "\n"); return false; }
	SSL_CALLS(F)
#undef F
#define F(n) if (!(*(void **)&o.n = dlsym(crypto, #n))) { fprintf(stderr, "lx-run: TLS: no " #n "\n"); return false; }
	CRYPTO_CALLS(F)
#undef F
	signal(SIGPIPE, SIG_IGN);                                     /* OpenSSL writes with write(): a lost connection would end the app */
	return true;
}
static SSL_CTX *new_ctx(bool check)
{
	SSL_CTX *c = o.SSL_CTX_new(o.TLS_client_method()); if (!c) return NULL;
	o.SSL_CTX_ctrl(c, SSL_CTRL_MODE, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER, NULL);
	o.SSL_CTX_ctrl(c, SSL_CTRL_SET_MIN_PROTO_VERSION, TLS1_2_VERSION, NULL);
	o.SSL_CTX_set_options(c, SSL_OP_IGNORE_UNEXPECTED_EOF);       /* many servers just close: the P4 calls that the end, too */
	o.SSL_CTX_set_verify(c, check ? SSL_VERIFY_PEER : SSL_VERIFY_NONE, NULL);
	return c;
}
/* PAPP_E_OK and the settings to connect with; *own: they are only for this connection */
static int ctx_for(const papp_tls_cfg_t *cfg, SSL_CTX **out, bool *own)
{
	int r = PAPP_E_OK; *own = false; *out = NULL;
	pthread_mutex_lock(&s_mx);
	if (!s_ssl && !(s_ssl = load_ssl())) r = PAPP_E_UNSUPPORTED;
	else if (cfg && cfg->insecure) { if (!s_open) s_open = new_ctx(false); *out = s_open; }
	else if (cfg && cfg->ca_pem) {
		SSL_CTX *c = new_ctx(true); BIO *b = o.BIO_new_mem_buf(cfg->ca_pem, -1); X509 *x; int n = 0;
		while (c && b && (x = o.PEM_read_bio_X509(b, NULL, NULL, NULL))) { n += o.X509_STORE_add_cert(o.SSL_CTX_get_cert_store(c), x); o.X509_free(x); }
		if (b) o.BIO_free(b);
		if (c && !n) { o.SSL_CTX_free(c); c = NULL; r = PAPP_E_ARG; }
		*out = c; *own = true;
	} else {
		if (!s_ctx && (s_ctx = new_ctx(true)) && !o.SSL_CTX_load_verify_locations(s_ctx, CA_FILE, NULL)) fprintf(stderr, "lx-run: TLS: no certificates in " CA_FILE "\n");
		*out = s_ctx;
	}
	pthread_mutex_unlock(&s_mx);
	return r ? r : *out ? PAPP_E_OK : PAPP_E_NOMEM;
}
/* After a call that did not succeed: waits if it only has to go on, and then says 1; 0 = the other side has ended it; else PAPP_E_* */
static int tls_wait(struct papp_sock *s, int r, int64_t end)
{
	int saved = errno, e = o.SSL_get_error(s->ssl, r), w;
	switch (e) {
	case SSL_ERROR_WANT_READ: w = wait_fd(s->fd, POLLIN, end); return w < 0 ? w : 1;
	case SSL_ERROR_WANT_WRITE: w = wait_fd(s->fd, POLLOUT, end); return w < 0 ? w : 1;
	case SSL_ERROR_ZERO_RETURN: return 0;
	case SSL_ERROR_SYSCALL: return saved ? err_of(saved) : PAPP_E_RESET;
	default: return PAPP_E_TLS;
	}
}
static int handshake(struct papp_sock *s, const char *host, const papp_tls_cfg_t *cfg, int64_t end)
{
	SSL_CTX *c; bool own; struct in_addr ip; int r = ctx_for(cfg, &c, &own); if (r) return r;
	SSL *l = o.SSL_new(c); if (own) o.SSL_CTX_free(c);            /* the connection keeps it */
	if (!l) return PAPP_E_NOMEM;
	bool num = inet_pton(AF_INET, host, &ip) == 1, ok = o.SSL_set_fd(l, s->fd) == 1;
	if (num) ok &= o.X509_VERIFY_PARAM_set1_ip_asc(o.SSL_get0_param(l), host) == 1;
	else ok &= o.X509_VERIFY_PARAM_set1_host(o.SSL_get0_param(l), host, 0) == 1 && o.SSL_ctrl(l, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name, (void *)host) == 1;
	if (cfg && cfg->alpn) {
		uint8_t a[256]; size_t n = 0;
		for (const char **p = cfg->alpn; *p && ok; p++) { size_t k = strlen(*p); if (!k || n + k + 1 > sizeof a || k > 255) ok = false; else { a[n++] = k; memcpy(a + n, *p, k); n += k; } }
		ok = ok && !o.SSL_set_alpn_protos(l, a, n);           /* 0 is success here */
	}
	s->ssl = l; if (!ok) return PAPP_E_ARG;
	for (;;) {
		o.ERR_clear_error(); errno = 0;
		int k = o.SSL_connect(l); if (k == 1) return PAPP_E_OK;
		r = tls_wait(s, k, end); if (r == 1) continue;
		if (r != PAPP_E_TLS) return r ? r : PAPP_E_RESET;
		char t[160]; o.ERR_error_string_n(o.ERR_get_error(), t, sizeof t);
		long v = cfg && cfg->insecure ? X509_V_OK : o.SSL_get_verify_result(l);
		fprintf(stderr, "lx-run: TLS: %s%s\n", v != X509_V_OK ? "certificate not trusted: " : "", t);
		return v != X509_V_OK ? PAPP_E_CERT : PAPP_E_TLS;
	}
}
static void slot_close(struct papp_sock *s)
{
	if (s->ssl) { o.ERR_clear_error(); o.SSL_shutdown(s->ssl); o.SSL_free(s->ssl); }       /* says good-bye if there is room; does not wait */
	close(s->fd);
	pthread_mutex_lock(&s_mx); *s = (struct papp_sock){ .fd = -1 }; pthread_mutex_unlock(&s_mx);
}

/* -- names: getaddrinfo() cannot be stopped, so a thread of its own does it, and may finish after nobody waits any more -- */
typedef struct { char host[HOST_MAX]; uint32_t ip; int err, bell; atomic_int refs; } name_t;
static void name_put(name_t *j) { if (atomic_fetch_sub(&j->refs, 1) == 1) { close(j->bell); free(j); } }
static void *name_thread(void *arg)
{
	name_t *j = arg; struct addrinfo h = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *a = NULL; uint64_t one = 1;
	j->err = getaddrinfo(j->host, NULL, &h, &a) || !a ? PAPP_E_DNS : PAPP_E_OK;
	if (!j->err) j->ip = ((struct sockaddr_in *)a->ai_addr)->sin_addr.s_addr;
	if (a) freeaddrinfo(a);
	if (write(j->bell, &one, 8) < 0) perror("lx-run: eventfd");
	name_put(j); return NULL;
}
static int find(const char *host, uint32_t *ip, int64_t end)
{
	struct in_addr n; if (!host || !*host || strlen(host) >= HOST_MAX) return PAPP_E_ARG;
	if (inet_pton(AF_INET, host, &n) == 1) { *ip = n.s_addr; return PAPP_E_OK; }
	name_t *j = calloc(1, sizeof *j); pthread_t t; pthread_attr_t a; if (!j) return PAPP_E_NOMEM;
	strcpy(j->host, host); atomic_init(&j->refs, 2); j->bell = eventfd(0, EFD_CLOEXEC); if (j->bell < 0) { free(j); return PAPP_E_LIMIT; }
	pthread_attr_init(&a); pthread_attr_setstacksize(&a, 262144); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	int r = pthread_create(&t, &a, name_thread, j); pthread_attr_destroy(&a);
	if (r) { close(j->bell); free(j); return PAPP_E_NOMEM; }
	r = wait_fd(j->bell, POLLIN, end);
	if (r > 0 && !(r = j->err)) *ip = j->ip;
	name_put(j); return r;
}

/* -- sending and receiving, with and without TLS -- */
static int do_connect(int fd, const struct sockaddr_in *a, int64_t end)
{
	int e = 0; socklen_t l = sizeof e;
	if (!connect(fd, (const void *)a, sizeof *a)) return PAPP_E_OK;
	if (errno != EINPROGRESS) return err_of(errno);
	int r = wait_fd(fd, POLLOUT, end); if (r < 0) return r;
	getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l);
	return e ? err_of(e) : PAPP_E_OK;
}
static int do_send(struct papp_sock *s, const void *b, size_t n, int64_t end)
{
	if (n > 1 << 30) n = 1 << 30;
	for (;;) {
		int r;
		if (s->ssl) {
			o.ERR_clear_error(); errno = 0;
			if ((r = o.SSL_write(s->ssl, b, n)) > 0) return r;
			if ((r = tls_wait(s, r, end)) != 1) return r ? r : PAPP_E_RESET;
		} else {
			if ((r = send(s->fd, b, n, MSG_DONTWAIT | MSG_NOSIGNAL)) >= 0) return r;
			if (errno == EINTR) continue;
			if (errno != EAGAIN) return err_of(errno);
			if ((r = wait_fd(s->fd, POLLOUT, end)) < 0) return r;
		}
	}
}
static int send_all(struct papp_sock *s, const void *b, size_t n, uint32_t ms)       /* ms: without any progress */
{
	for (const uint8_t *p = b; n;) { int r = do_send(s, p, n, until(ms)); if (r < 0) return r; p += r; n -= r; }
	return PAPP_E_OK;
}
static int do_recv(struct papp_sock *s, void *b, size_t n, int64_t end)
{
	if (n > 1 << 30) n = 1 << 30;
	for (;;) {
		int r;
		if (s->ssl) {
			o.ERR_clear_error(); errno = 0;
			if ((r = o.SSL_read(s->ssl, b, n)) > 0) return r;
			if ((r = tls_wait(s, r, end)) != 1) return r;
		} else {
			if ((r = recv(s->fd, b, n, MSG_DONTWAIT)) >= 0) return r;
			if (errno == EINTR) continue;
			if (errno != EAGAIN) return err_of(errno);
			if ((r = wait_fd(s->fd, POLLIN, end)) < 0) return r;
		}
	}
}
static struct papp_sock *open_stream(const char *host, uint16_t port, bool tls, const papp_tls_cfg_t *cfg, uint32_t ms, int *err)
{
	int64_t end = until(ms); struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) }; int n = 0, r, fd; struct papp_sock *s;
	for (int i = 0; i < PAPP_NET_MAX_SOCKETS; i++) n += s_socks[i].used && s_socks[i].ssl;
	if (tls && n >= PAPP_NET_MAX_TLS) { *err = PAPP_E_LIMIT; return NULL; }
	if ((r = find(host, &a.sin_addr.s_addr, end))) { *err = r; return NULL; }
	if ((fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) < 0) { *err = err_of(errno); return NULL; }
	if (!(s = slot_new(PAPP_SOCK_TCP, fd))) { *err = PAPP_E_LIMIT; return NULL; }
	r = do_connect(fd, &a, end); if (!r && tls) r = handshake(s, host, cfg, end);
	*err = r; if (r) { slot_close(s); return NULL; }
	return s;
}

/* -- which network this is -- */
typedef struct { struct nlmsghdr h; struct genlmsghdr g; uint8_t b[256]; } nl_t;
static void nl_put(nl_t *m, int t, const void *d, size_t n)
{
	struct nlattr *a = (void *)((uint8_t *)m + NLMSG_ALIGN(m->h.nlmsg_len));
	a->nla_type = t; a->nla_len = NLA_HDRLEN + n; memcpy(a + 1, d, n); m->h.nlmsg_len = NLMSG_ALIGN(m->h.nlmsg_len) + NLA_ALIGN(a->nla_len);
}
static const struct nlattr *nl_get(const void *b, int len, int t)
{
	for (const uint8_t *p = b; len >= NLA_HDRLEN;) {
		const struct nlattr *a = (const void *)p; if (a->nla_len < NLA_HDRLEN || a->nla_len > len) break;
		if ((a->nla_type & NLA_TYPE_MASK) == t) return a;
		p += NLA_ALIGN(a->nla_len); len -= NLA_ALIGN(a->nla_len);
	}
	return NULL;
}
#define DATA(a) ((const void *)((const uint8_t *)(a) + NLA_HDRLEN))
#define LEN(a)  ((int)(a)->nla_len - NLA_HDRLEN)
/* One question to the kernel; the first answer's attributes are then in b. Their length, or -1. Anybody may ask these */
static int nl_ask(int fd, int type, int cmd, int flags, int attr, const void *d, size_t n, uint8_t *b, size_t max)
{
	nl_t m = { .h = { .nlmsg_type = type, .nlmsg_flags = NLM_F_REQUEST | flags, .nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN) }, .g = { .cmd = cmd, .version = 1 } };
	_Alignas(8) uint8_t r[8192]; int got = -1; nl_put(&m, attr, d, n);
	if (send(fd, &m, m.h.nlmsg_len, 0) < 0) return -1;
	for (;;) {
		struct pollfd p = { fd, POLLIN, 0 }; if (poll(&p, 1, 300) <= 0) return got;
		int len = recv(fd, r, sizeof r, 0); if (len <= 0) return got;
		for (const struct nlmsghdr *h = (void *)r; NLMSG_OK(h, (unsigned)len); h = NLMSG_NEXT(h, len)) {
			if (h->nlmsg_type == NLMSG_DONE || h->nlmsg_type == NLMSG_ERROR) return got;
			int k = NLMSG_PAYLOAD(h, GENL_HDRLEN);
			if (got < 0 && k >= 0 && k <= (int)max) { memcpy(b, (const uint8_t *)NLMSG_DATA(h) + GENL_HDRLEN, k); got = k; }
			if (!(flags & NLM_F_DUMP)) return got;
		}
	}
}
static void radio(int index, papp_net_info_t *i)
{
	_Alignas(8) static uint8_t b[8192]; const struct nlattr *a, *s; struct sockaddr_nl k = { .nl_family = AF_NETLINK }; uint32_t dev = index, f; int n, fam;
	int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC); if (fd < 0) return;
	if (!connect(fd, (void *)&k, sizeof k) && (n = nl_ask(fd, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0, CTRL_ATTR_FAMILY_NAME, "nl80211", 8, b, sizeof b)) > 0 &&
	    (a = nl_get(b, n, CTRL_ATTR_FAMILY_ID)) && LEN(a) >= 2) {
		fam = *(const uint16_t *)DATA(a);
		if ((n = nl_ask(fd, fam, NL80211_CMD_GET_INTERFACE, 0, NL80211_ATTR_IFINDEX, &dev, 4, b, sizeof b)) > 0) {
			if ((a = nl_get(b, n, NL80211_ATTR_SSID)) && LEN(a) < (int)sizeof i->ssid) memcpy(i->ssid, DATA(a), LEN(a));
			if ((a = nl_get(b, n, NL80211_ATTR_WIPHY_FREQ)) && LEN(a) >= 4) { f = *(const uint32_t *)DATA(a); i->channel = f == 2484 ? 14 : f < 2484 ? (f - 2407) / 5 : (f - 5000) / 5; }
		}
		if ((n = nl_ask(fd, fam, NL80211_CMD_GET_STATION, NLM_F_DUMP, NL80211_ATTR_IFINDEX, &dev, 4, b, sizeof b)) > 0 &&
		    (a = nl_get(b, n, NL80211_ATTR_STA_INFO)) && (s = nl_get(DATA(a), LEN(a), NL80211_STA_INFO_SIGNAL)) && LEN(s) >= 1) i->rssi = *(const int8_t *)DATA(s);
	}
	close(fd);
}
/* The device whose way out is the first, or, where there is none, a device with an address. Its name; false = no network */
static bool way_out(char dev[IFNAMSIZ], uint32_t *gw)
{
	char l[256], d[17]; unsigned to, via, flags, metric, best = ~0u; bool have = false; FILE *f = fopen("/proc/net/route", "re");
	while (f && fgets(l, sizeof l, f)) if (sscanf(l, "%16s %x %x %x %*s %*s %u", d, &to, &via, &flags, &metric) == 5 && !to && flags & 1 && (!have || metric < best)) { have = true; best = metric; *gw = via; snprintf(dev, IFNAMSIZ, "%.15s", d); }
	if (f) fclose(f);
	return have;
}
static void look(papp_net_info_t *i, bool all)
{
	char dev[IFNAMSIZ] = "", p[96], l[128]; uint32_t gw = 0; struct ifaddrs *a = NULL; struct sockaddr_in *s; FILE *f; bool have = way_out(dev, &gw);
	memset(i, 0, sizeof *i); i->state = PAPP_NET_IDLE;
	if (getifaddrs(&a)) return;
	for (struct ifaddrs *x = a; x; x = x->ifa_next) {
		if (!x->ifa_addr || x->ifa_addr->sa_family != AF_INET || !(x->ifa_flags & IFF_UP) || x->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT) || (have && strcmp(x->ifa_name, dev))) continue;
		if (!have && !strncmp(x->ifa_name, "usb", 3)) continue;       /* the cable to a PC is no network */
		s = (void *)x->ifa_addr; memcpy(i->ip, &s->sin_addr, 4);
		if ((s = (void *)x->ifa_netmask)) memcpy(i->mask, &s->sin_addr, 4);
		snprintf(dev, sizeof dev, "%.15s", x->ifa_name); i->state = PAPP_NET_CONNECTED; break;
	}
	freeifaddrs(a);
	if (i->state != PAPP_NET_CONNECTED || !all) return;
	memcpy(i->gateway, &gw, 4);
	snprintf(p, sizeof p, "/sys/class/net/%s/address", dev);
	if ((f = fopen(p, "re"))) { if (fscanf(f, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &i->mac[0], &i->mac[1], &i->mac[2], &i->mac[3], &i->mac[4], &i->mac[5]) != 6) memset(i->mac, 0, 6); fclose(f); }
	if ((f = fopen("/etc/resolv.conf", "re"))) { while (fgets(l, sizeof l, f)) if (sscanf(l, "nameserver %hhu.%hhu.%hhu.%hhu", &i->dns[0], &i->dns[1], &i->dns[2], &i->dns[3]) == 4) break; fclose(f); }
	snprintf(p, sizeof p, "/sys/class/net/%s/phy80211", dev);
	if (access(p, F_OK)) strcpy(i->ssid, "Ethernet");             /* the P4's word for it */
	else { pthread_mutex_lock(&s_mx); radio(if_nametoindex(dev), i); pthread_mutex_unlock(&s_mx); }
	if (!i->rssi && (f = fopen("/proc/net/wireless", "re"))) {    /* the AIC8800's driver says it only here to who does not know the access point's address */
		char d[17]; float v; while (fgets(l, sizeof l, f)) if (sscanf(l, " %16[^:]: %*s %*f %f", d, &v) == 2 && !strcmp(d, dev) && v < 0 && v > -128) i->rssi = v;
		fclose(f);
	}
}

static int n_up(uint32_t ms)
{
	papp_net_info_t i; int64_t end = until(ms > 30000 ? 30000 : ms);      /* a network that is not there does not come by waiting longer */
	for (;;) {
		look(&i, false); if (i.state == PAPP_NET_CONNECTED) return PAPP_E_OK;
		if (papp_now() >= end) return PAPP_E_NOT_CONNECTED;
		struct pollfd p[1]; int64_t next = papp_now() + 250000; if (wait_all(p, 0, next < end ? next : end) < 0) return PAPP_E_EXIT;
	}
}
static void n_info(papp_net_info_t *i) { if (i) look(i, true); }
static int n_scan(papp_net_ap_t *a, int max, uint32_t ms) { (void)ms; return a && max > 0 ? PAPP_E_UNSUPPORTED : PAPP_E_ARG; }
static int n_join(const char *ssid, const char *pw, uint32_t ms) { (void)pw; (void)ms; return ssid && *ssid ? PAPP_E_UNSUPPORTED : PAPP_E_ARG; }
static int n_ap_start(const char *ssid, const char *pw, uint8_t ch, uint8_t max) { (void)pw; (void)ch; (void)max; return ssid && *ssid ? PAPP_E_UNSUPPORTED : PAPP_E_ARG; }
static void n_ap_stop(void) { }
static bool n_event(papp_net_event_t *e)                              /* found by looking, at most twice a second */
{
	static int64_t next; static bool on; papp_net_info_t i; bool was; int64_t now = papp_now();
	if (!e) return false;
	pthread_mutex_lock(&s_mx); bool due = now >= next; if (due) next = now + 500000; was = on; pthread_mutex_unlock(&s_mx);
	if (!due) return false;
	look(&i, false); if ((i.state == PAPP_NET_CONNECTED) == was) return false;
	pthread_mutex_lock(&s_mx); on = !was; pthread_mutex_unlock(&s_mx);
	*e = (papp_net_event_t){ .type = was ? PAPP_NET_EV_DISCONNECTED : PAPP_NET_EV_CONNECTED, .time_ms = now / 1000 };
	return true;
}

/* -- the app's calls -- */
static void to_sin(const papp_addr_t *a, struct sockaddr_in *s) { *s = (struct sockaddr_in){ .sin_family = AF_INET, .sin_port = htons(a->port) }; memcpy(&s->sin_addr, a->ip, 4); }
static void from_sin(const struct sockaddr_in *s, papp_addr_t *a) { *a = (papp_addr_t){ .family = PAPP_AF_INET, .port = ntohs(s->sin_port) }; memcpy(a->ip, &s->sin_addr, 4); }

static int n_resolve(const char *host, papp_addr_t *a, uint32_t ms)
{
	uint32_t ip; int r = a ? find(host, &ip, until(ms)) : PAPP_E_ARG;
	if (!r) { *a = (papp_addr_t){ .family = PAPP_AF_INET }; memcpy(a->ip, &ip, 4); }
	return r;
}
static papp_sock_t *n_socket(int type, int *err)
{
	struct papp_sock *s = NULL; int r = PAPP_E_OK, fd;
	if (type != PAPP_SOCK_TCP && type != PAPP_SOCK_UDP) r = PAPP_E_ARG;
	else if ((fd = socket(AF_INET, (type == PAPP_SOCK_TCP ? SOCK_STREAM : SOCK_DGRAM) | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) < 0) r = err_of(errno);
	else if (!(s = slot_new(type, fd))) r = PAPP_E_LIMIT;
	if (err) *err = r;
	return s;
}
static int n_connect(papp_sock_t *h, const papp_addr_t *to, uint32_t ms)
{
	struct papp_sock *s = slot(h); struct sockaddr_in a; if (!s || s->ssl || !to || to->family != PAPP_AF_INET) return PAPP_E_ARG;
	to_sin(to, &a); return do_connect(s->fd, &a, until(ms));
}
static int n_bind(papp_sock_t *h, uint16_t port)
{
	struct papp_sock *s = slot(h); struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) };
	return !s ? PAPP_E_ARG : bind(s->fd, (void *)&a, sizeof a) ? err_of(errno) : PAPP_E_OK;
}
static int n_listen(papp_sock_t *h, int n) { struct papp_sock *s = slot(h); return !s || s->type != PAPP_SOCK_TCP ? PAPP_E_ARG : listen(s->fd, n > 0 ? n : 4) ? err_of(errno) : PAPP_E_OK; }
static papp_sock_t *n_accept(papp_sock_t *h, papp_addr_t *from, uint32_t ms, int *err)
{
	struct papp_sock *s = slot(h), *c = NULL; int r = s && s->type == PAPP_SOCK_TCP ? PAPP_E_OK : PAPP_E_ARG; int64_t end = until(ms);
	while (!r && !c) {
		struct sockaddr_in a; socklen_t l = sizeof a; int fd = accept4(s->fd, (void *)&a, &l, SOCK_CLOEXEC | SOCK_NONBLOCK);
		if (fd >= 0) { if (!(c = slot_new(PAPP_SOCK_TCP, fd))) r = PAPP_E_LIMIT; else if (from) from_sin(&a, from); }
		else if (errno == EAGAIN) { if ((r = wait_fd(s->fd, POLLIN, end)) > 0) r = 0; }
		else if (errno != EINTR && errno != ECONNABORTED) r = err_of(errno);
	}
	if (err) *err = r;
	return c;
}
static int n_send(papp_sock_t *h, const void *b, size_t n, uint32_t ms) { struct papp_sock *s = slot(h); return !s || (!b && n) ? PAPP_E_ARG : n ? do_send(s, b, n, until(ms)) : 0; }
static int n_recv(papp_sock_t *h, void *b, size_t n, uint32_t ms) { struct papp_sock *s = slot(h); return !s || !b || !n ? PAPP_E_ARG : do_recv(s, b, n, until(ms)); }
static int n_sendto(papp_sock_t *h, const void *b, size_t n, const papp_addr_t *to)
{
	struct papp_sock *s = slot(h); struct sockaddr_in a; int64_t end = until(1000);
	if (!s || s->type != PAPP_SOCK_UDP || !to || to->family != PAPP_AF_INET || (!b && n)) return PAPP_E_ARG;
	for (to_sin(to, &a);;) {
		int r = sendto(s->fd, b, n, MSG_DONTWAIT | MSG_NOSIGNAL, (void *)&a, sizeof a); if (r >= 0) return r;
		if (errno == EINTR) continue;
		if (errno != EAGAIN) return err_of(errno);
		if ((r = wait_fd(s->fd, POLLOUT, end)) < 0) return r;
	}
}
static int n_recvfrom(papp_sock_t *h, void *b, size_t n, papp_addr_t *from, uint32_t ms)
{
	struct papp_sock *s = slot(h); int64_t end = until(ms); if (!s || s->type != PAPP_SOCK_UDP || !b || !n) return PAPP_E_ARG;
	for (;;) {
		struct sockaddr_in a = { 0 }; socklen_t l = sizeof a; int r = recvfrom(s->fd, b, n, MSG_DONTWAIT, (void *)&a, &l);
		if (r >= 0) { if (from) from_sin(&a, from); return r; }
		if (errno == EINTR) continue;
		if (errno != EAGAIN) return err_of(errno);
		if ((r = wait_fd(s->fd, POLLIN, end)) < 0) return r;
	}
}
static int n_set_opt(papp_sock_t *h, int opt, int v)
{
	struct papp_sock *s = slot(h); int one = v != 0, e = -1, every = 5, times = 3; if (!s) return PAPP_E_ARG;
	bool tcp = s->type == PAPP_SOCK_TCP; struct ip_mreq m = { .imr_multiaddr.s_addr = v };
	if (opt == PAPP_SO_NODELAY && tcp) e = setsockopt(s->fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
	else if (opt == PAPP_SO_KEEPALIVE && tcp) {
		e = setsockopt(s->fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
		if (!e && v > 0) { e = setsockopt(s->fd, IPPROTO_TCP, TCP_KEEPIDLE, &v, sizeof v); setsockopt(s->fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof every); setsockopt(s->fd, IPPROTO_TCP, TCP_KEEPCNT, &times, sizeof times); }
	}
	else if (opt == PAPP_SO_BROADCAST && !tcp) e = setsockopt(s->fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
	else if (opt == PAPP_SO_REUSEADDR) e = setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	else if ((opt == PAPP_SO_MCAST_JOIN || opt == PAPP_SO_MCAST_LEAVE) && !tcp) e = setsockopt(s->fd, IPPROTO_IP, opt == PAPP_SO_MCAST_JOIN ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof m);
	return e ? PAPP_E_ARG : PAPP_E_OK;
}
static int n_poll(papp_poll_t *set, int n, uint32_t ms)
{
	struct pollfd p[PAPP_NET_MAX_SOCKETS + 1]; int ready = 0, r; if (!set || n <= 0 || n > PAPP_NET_MAX_SOCKETS) return PAPP_E_ARG;
	for (int i = 0; i < n; i++) {
		struct papp_sock *s = slot(set[i].sock); set[i].got = 0;
		p[i] = (struct pollfd){ s ? s->fd : -1, (set[i].want & PAPP_POLL_IN ? POLLIN : 0) | (set[i].want & PAPP_POLL_OUT ? POLLOUT : 0), 0 };
		if (!s) set[i].got = PAPP_POLL_ERR;
		else if (set[i].want & PAPP_POLL_IN && s->ssl && o.SSL_pending(s->ssl) > 0) set[i].got = PAPP_POLL_IN;      /* already decrypted: the socket would not tell */
		ready += set[i].got != 0;
	}
	if ((r = wait_all(p, n, ready ? 0 : until(ms))) < 0) return r;
	for (int i = ready = 0; i < n; i++) {
		int e = p[i].revents, w = set[i].want;
		if (w & PAPP_POLL_IN && e & (POLLIN | POLLHUP)) set[i].got |= PAPP_POLL_IN;
		if (w & PAPP_POLL_OUT && e & POLLOUT) set[i].got |= PAPP_POLL_OUT;
		if (e & (POLLERR | POLLNVAL) || (e & POLLHUP && !(w & PAPP_POLL_IN))) set[i].got |= PAPP_POLL_ERR;
		ready += set[i].got != 0;
	}
	return ready;
}
static int n_local(papp_sock_t *h, papp_addr_t *a)
{
	struct papp_sock *s = slot(h); struct sockaddr_in i; socklen_t l = sizeof i; if (!s || !a) return PAPP_E_ARG;
	if (getsockname(s->fd, (void *)&i, &l)) return err_of(errno);
	from_sin(&i, a); return PAPP_E_OK;
}
static void n_close(papp_sock_t *h)
{
	struct papp_sock *s = slot(h);
	for (int i = 0; i < PAPP_NET_MAX_HTTP; i++) if (s_http[i].used && s_http[i].s == s) return;      /* a request's socket stays its own */
	if (s) slot_close(s);
}
static papp_sock_t *n_tls(const char *host, uint16_t port, const papp_tls_cfg_t *cfg, int *err)
{
	int r = PAPP_E_ARG; struct papp_sock *s = host && port ? open_stream(host, port, true, cfg, cfg && cfg->timeout_ms ? cfg->timeout_ms : WAIT_MS, &r) : NULL;
	if (err) *err = r;
	return s;
}

/* -- HTTP/1.1 -- */
static struct papp_http *req(papp_http_t *h) { for (int i = 0; i < PAPP_NET_MAX_HTTP; i++) if (h == &s_http[i]) return h->used ? h : NULL; return NULL; }
static void http_free(struct papp_http *h)
{
	if (h->s) slot_close(h->s);
	free(h->hdr); free(h->buf);
	pthread_mutex_lock(&s_mx); *h = (struct papp_http){ 0 }; pthread_mutex_unlock(&s_mx);
}
static bool split(const char *u, bool *tls, char *host, uint16_t *port, const char **path)
{
	if (!strncasecmp(u, "https://", 8)) { *tls = true; *port = 443; u += 8; } else if (!strncasecmp(u, "http://", 7)) { *tls = false; *port = 80; u += 7; } else return false;
	size_t n = strcspn(u, ":/?#"); if (!n || n >= HOST_MAX) return false;
	memcpy(host, u, n); host[n] = 0; u += n;
	if (*u == ':') { char *e; long p = strtol(u + 1, &e, 10); if (p <= 0 || p > 65535) return false; *port = p; u = e; }
	*path = u;
	for (; *u; u++) if ((unsigned char)*u <= ' ') return false;   /* a line of its own in the request */
	return true;
}
static const char *header(const char *h, const char *name, int *len)
{
	size_t n = strlen(name); const char *p = h, *e;
	while ((p = strstr(p, "\r\n")) && p[2] && p[2] != '\r') {
		p += 2; if (strncasecmp(p, name, n) || p[n] != ':') continue;
		for (p += n + 1; *p == ' ' || *p == '\t'; p++) { }
		e = strstr(p, "\r\n"); *len = e ? (int)(e - p) : (int)strlen(p); return p;
	}
	return NULL;
}
static int body(struct papp_http *h, void *b, size_t n)
{
	if (h->pos >= h->len) {
		if (h->eof) return 0;
		if (n >= 4096) { int r = do_recv(h->s, b, n, until(h->ms)); h->eof = !r; return r; }      /* straight to the app */
		int r = do_recv(h->s, h->buf, HDR_MAX, until(h->ms)); if (r <= 0) { h->eof = !r; return r; }
		h->pos = 0; h->len = r;
	}
	size_t k = h->len - h->pos; if (k > n) k = n;
	memcpy(b, h->buf + h->pos, k); h->pos += k; return k;
}
static int line(struct papp_http *h, char *l, int max)
{
	int n = 0, r; char c;
	while ((r = body(h, &c, 1)) > 0 && c != '\n') if (c != '\r' && n < max - 1) l[n++] = c;
	l[n] = 0; return r > 0 ? n : r ? r : PAPP_E_RESET;
}
static int once(struct papp_http *h, const char *method, const char *url, const papp_http_req_t *q, bool with_body, char *to, int *status)
{
	bool tls; char host[HOST_MAX], *t, *end = NULL; uint16_t port; const char *path, *v; int r, n, got = 0, l; papp_tls_cfg_t tc = { .insecure = q->insecure };
	if (!split(url, &tls, host, &port, &path)) return PAPP_E_ARG;
	if (!(h->s = open_stream(host, port, tls, &tc, h->ms, &r))) return r;
	char at[8] = ""; if (port != (tls ? 443 : 80)) snprintf(at, sizeof at, ":%u", port);
	int cut = strcspn(path, "#"); char cl[48] = ""; if (with_body) snprintf(cl, sizeof cl, "Content-Length: %zu\r\n", q->body ? q->body_len : 0);
	n = asprintf(&t, "%s %s%.*s HTTP/1.1\r\nHost: %s%s\r\nUser-Agent: SBC-Launcher-App\r\nConnection: close\r\n%s%s\r\n", method, *path == '/' ? "" : "/", cut, path, host, at, q->headers ? q->headers : "", cl);
	if (n < 0) return PAPP_E_NOMEM;
	r = send_all(h->s, t, n, h->ms); free(t);
	if (!r && with_body && q->body) r = send_all(h->s, q->body, q->body_len, h->ms);
	if (r) return r;
	while (!end) {
		if (got >= HDR_MAX - 1) return PAPP_E_HTTP;
		if ((r = do_recv(h->s, h->hdr + got, HDR_MAX - 1 - got, until(h->ms))) <= 0) return r ? r : PAPP_E_HTTP;
		got += r; h->hdr[got] = 0; end = strstr(h->hdr, "\r\n\r\n");
	}
	int head = end - h->hdr + 4; h->len = got - head; h->pos = 0; memcpy(h->buf, h->hdr + head, h->len); h->hdr[head] = 0;
	if (strncmp(h->hdr, "HTTP/1.", 7) || !isdigit((unsigned char)h->hdr[9])) return PAPP_E_HTTP;
	*status = atoi(h->hdr + 9);
	*to = 0;
	if ((v = header(h->hdr, "Location", &l)) && l > 0 && l < URL_MAX - HOST_MAX - 16) {
		if (!strncasecmp(v, "http://", 7) || !strncasecmp(v, "https://", 8)) snprintf(to, URL_MAX, "%.*s", l, v);
		else snprintf(to, URL_MAX, "%s://%s%s%s%.*s", tls ? "https" : "http", host, at, *v == '/' ? "" : "/", l, v);
	}
	h->length = (v = header(h->hdr, "Content-Length", &l)) ? atol(v) : -1; h->left = h->length;
	h->chunked = (v = header(h->hdr, "Transfer-Encoding", &l)) && l >= 7 && !strncasecmp(v, "chunked", 7); h->chunk = 0;
	h->eof = false; h->done = !strcasecmp(method, "HEAD") || *status == 204 || *status == 304;
	return PAPP_E_OK;
}
static papp_http_t *n_http(const papp_http_req_t *q, int *status)
{
	struct papp_http *h = NULL; char *url = NULL, *to = NULL; int st = 0, r = q && q->url && strlen(q->url) < URL_MAX ? PAPP_E_OK : PAPP_E_ARG;
	if (!r) {
		pthread_mutex_lock(&s_mx); for (int i = 0; i < PAPP_NET_MAX_HTTP && !h; i++) if (!s_http[i].used) { h = &s_http[i]; *h = (struct papp_http){ .used = true }; } pthread_mutex_unlock(&s_mx);
		if (!h) r = PAPP_E_LIMIT;
	}
	if (!r) { h->ms = q->timeout_ms ? q->timeout_ms : WAIT_MS; h->hdr = malloc(HDR_MAX); h->buf = malloc(HDR_MAX); url = strdup(q->url); to = malloc(URL_MAX); if (!h->hdr || !h->buf || !url || !to) r = PAPP_E_NOMEM; }
	if (!r) {
		const char *m = q->method ? q->method : "GET"; int hops = q->max_redirects ? q->max_redirects : 5;
		bool b = q->body || !strcasecmp(m, "POST") || !strcasecmp(m, "PUT") || !strcasecmp(m, "PATCH");
		while (!(r = once(h, m, url, q, b, to, &st)) && (st == 301 || st == 302 || st == 303 || st == 307 || st == 308) && *to) {
			if (hops-- <= 0) { r = PAPP_E_HTTP; break; }
			if (st == 303 || (st < 303 && strcasecmp(m, "GET") && strcasecmp(m, "HEAD"))) { m = "GET"; b = false; }
			slot_close(h->s); h->s = NULL; free(url); if (!(url = strdup(to))) { r = PAPP_E_NOMEM; break; }
		}
	}
	free(url); free(to);
	if (r && h) { http_free(h); h = NULL; }
	if (status) *status = r ? r : st;
	return h;
}
static int n_header(papp_http_t *hh, const char *name, char *out, size_t max)
{
	struct papp_http *h = req(hh); int l; const char *v = h && name ? header(h->hdr, name, &l) : NULL;
	if (!v) return -1;
	if (out && max) snprintf(out, max, "%.*s", l, v);
	return l;
}
static long n_length(papp_http_t *hh) { struct papp_http *h = req(hh); return h && !h->chunked ? h->length : -1; }
static int n_read(papp_http_t *hh, void *b, size_t n)
{
	struct papp_http *h = req(hh); int r, e; char l[32]; if (!h || !b || !n) return PAPP_E_ARG;
	if (h->done) return 0;
	if (!h->chunked) {
		if (h->length >= 0 && (long)n > h->left) n = h->left;
		r = n ? body(h, b, n) : 0;
		if (r > 0 && h->length >= 0) h->left -= r;
		if (!r && h->length >= 0 && h->left > 0) return PAPP_E_RESET;       /* cut short */
		if (!r || (r > 0 && h->length >= 0 && !h->left)) h->done = true;
		return r;
	}
	if (!h->chunk) {
		if ((r = line(h, l, sizeof l)) < 0) return r;
		if (!isxdigit((unsigned char)*l) || (h->chunk = strtol(l, NULL, 16)) < 0) return PAPP_E_HTTP;
		if (!h->chunk) { while ((r = line(h, l, sizeof l)) > 0) { } h->done = true; return 0; }
	}
	if ((r = body(h, b, (long)n > h->chunk ? (size_t)h->chunk : n)) <= 0) return r ? r : PAPP_E_RESET;
	if (!(h->chunk -= r) && (e = line(h, l, sizeof l)) < 0) return e;
	return r;
}
static void n_http_close(papp_http_t *hh) { struct papp_http *h = req(hh); if (h) http_free(h); }

const papp_if_net_t g_if_net = {
	.hdr = { PAPP_IF_NET, PAPP_IF_NET_VER, sizeof(papp_if_net_t) }, .up = n_up, .info = n_info, .scan = n_scan, .join = n_join, .poll_event = n_event, .ap_start = n_ap_start, .ap_stop = n_ap_stop,
	.resolve = n_resolve, .socket = n_socket, .connect = n_connect, .bind = n_bind, .listen = n_listen, .accept = n_accept, .send = n_send, .recv = n_recv, .sendto = n_sendto, .recvfrom = n_recvfrom,
	.set_opt = n_set_opt, .poll = n_poll, .local_addr = n_local, .close = n_close, .tls_connect = n_tls,
	.http_open = n_http, .http_header = n_header, .http_length = n_length, .http_read = n_read, .http_close = n_http_close,
};
