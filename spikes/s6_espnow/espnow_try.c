/* Spike S6: does ESP-NOW work with this board's own Wi-Fi? Needs root, and cfg80211 with cfg80211.patch to send.
 *
 *   espnow_try [-i wlan0] [-c channel] [-1] info
 *   ... listen [secs]                 prints every packet, and whether it was sent to all or only to us
 *   ... monitor [secs]                the same with the radio in monitor mode (nothing else can use it meanwhile)
 *   ... say <text> [count] [mac]      sends text, once a second
 *   ... pong [secs]                   answers like the P4's espnow_test: "P" -> "R" to the sender, "H" -> "R" to all
 *   ... ping [count] [size] [mac]     finds a pong board (or uses mac), then measures the way there and back
 * -s ms = length of a stay on the channel (400)
 * -1 = packets of ESP-NOW version 1 (at most 250 bytes). Exit 0 = something came in / less than 5 % lost.
 *
 * How: like RPINOW, over a Wi-Fi Direct device (nl80211). The radio is kept on the channel in short stays. */
#define _GNU_SOURCE
#include "../../core/espnow_frame.h"
#include <arpa/inet.h>
#include <errno.h>
#include <linux/genetlink.h>
#include <linux/if_packet.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>


static int nl, fam, ifi;
static uint32_t seq, wiphy;
static uint64_t wdev;
static uint8_t mac[6];
static bool have, made, no_off;
static int ver = 2, chan = 1;
static int stay_ms = 400;                        /* the AIC8800 driver allows 500 at most, unless loaded with roc_dur_max */
static int64_t stay_end;
static uint64_t stay_cookie;
static unsigned stays, stay_err, tx_ok, tx_noack, tx_err;
static uint16_t fseq;
static const uint8_t ALL[6] = { 255, 255, 255, 255, 255, 255 };

typedef struct { struct nlmsghdr h; struct genlmsghdr g; uint8_t b[2400]; } msg_t;
typedef struct { uint8_t src[6], dst[6]; int ver, len, rssi; uint8_t d[EN_MAX_LEN]; } pkt_t;
static pkt_t q[64];
static unsigned qh, qt, qdrop;

static int64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static int64_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
static uint32_t freq(void) { return chan == 14 ? 2484 : 2407 + 5 * (uint32_t)chan; }
static const char *ms6(const uint8_t *m)
{
    static char s[4][18]; static int k;
    k = (k + 1) & 3;
    snprintf(s[k], 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return s[k];
}

static void begin(msg_t *m, int type, int cmd, int flags)
{
    memset(m, 0, sizeof m->h + sizeof m->g);
    m->h.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
    m->h.nlmsg_type = (uint16_t)type;
    m->h.nlmsg_flags = (uint16_t)(NLM_F_REQUEST | NLM_F_ACK | flags);
    m->h.nlmsg_seq = ++seq;
    m->g.cmd = (uint8_t)cmd;
    m->g.version = 1;
}
static void put(msg_t *m, int t, const void *d, size_t n)
{
    struct nlattr *a = (void *)((uint8_t *)m + NLMSG_ALIGN(m->h.nlmsg_len));
    a->nla_type = (uint16_t)t;
    a->nla_len = (uint16_t)(NLA_HDRLEN + n);
    if (n) memcpy((uint8_t *)a + NLA_HDRLEN, d, n);
    m->h.nlmsg_len = NLMSG_ALIGN(m->h.nlmsg_len) + NLA_ALIGN(a->nla_len);
}
static void put32(msg_t *m, int t, uint32_t v) { put(m, t, &v, 4); }
static void put_dev(msg_t *m) { put(m, NL80211_ATTR_WDEV, &wdev, 8); }

static const struct nlattr *get(const void *b, int len, int t)
{
    const uint8_t *p = b;
    while (len >= NLA_HDRLEN) {
        const struct nlattr *a = (const void *)p;
        if (a->nla_len < NLA_HDRLEN || a->nla_len > len) break;
        if ((a->nla_type & NLA_TYPE_MASK) == t) return a;
        p += NLA_ALIGN(a->nla_len);
        len -= NLA_ALIGN(a->nla_len);
    }
    return NULL;
}
#define DATA(a) ((const void *)((const uint8_t *)(a) + NLA_HDRLEN))
#define LEN(a)  ((int)(a)->nla_len - NLA_HDRLEN)

static void got_frame(const uint8_t *f, size_t len, int rssi)
{
    pkt_t *p = &q[qh % 64];
    if (qh - qt == 64) { qdrop++; return; }
    if ((p->len = en_parse(f, len, p->src, p->dst, &p->ver, p->d)) < 0 || !memcmp(p->src, mac, 6)) return;
    p->rssi = rssi;
    qh++;
}

/* Everything the kernel tells us by itself: packets, what became of ours, the end of a stay on the channel. */
static void event(const struct nlmsghdr *h)
{
    if (h->nlmsg_type != fam) return;
    const struct genlmsghdr *g = NLMSG_DATA(h);
    const uint8_t *b = (const uint8_t *)g + GENL_HDRLEN;
    int n = (int)NLMSG_PAYLOAD(h, GENL_HDRLEN);
    const struct nlattr *f = get(b, n, NL80211_ATTR_FRAME), *c = get(b, n, NL80211_ATTR_COOKIE), *s;
    s = get(b, n, NL80211_ATTR_WDEV);
    if (!s || memcmp(DATA(s), &wdev, 8)) return;         /* another device's */
    if (g->cmd == NL80211_CMD_FRAME && f) {
        s = get(b, n, NL80211_ATTR_RX_SIGNAL_DBM);
        got_frame(DATA(f), (size_t)LEN(f), s ? (int)*(const uint32_t *)DATA(s) : 0);
    } else if (g->cmd == NL80211_CMD_FRAME_TX_STATUS) {
        if (get(b, n, NL80211_ATTR_ACK)) tx_ok++; else tx_noack++;
    } else if (g->cmd == NL80211_CMD_CANCEL_REMAIN_ON_CHANNEL && c && !memcmp(DATA(c), &stay_cookie, 8)) {
        stay_end = 0;
    }
}

/* Sends m, waits for its answer; cb gets every message that answers it. Returns 0 or -errno. */
static int ask(msg_t *m, void (*cb)(const uint8_t *b, int n, void *), void *arg)
{
    static uint8_t b[65536] __attribute__((aligned(8)));
    if (send(nl, m, m->h.nlmsg_len, 0) < 0) return -errno;
    int64_t end = ms() + 3000;
    for (;;) {
        struct pollfd p = { nl, POLLIN, 0 };
        int64_t left = end - ms();
        if (left <= 0 || poll(&p, 1, (int)left) <= 0) return -ETIMEDOUT;
        int n = (int)recv(nl, b, sizeof b, 0);
        if (n < 0) { if (errno == ENOBUFS || errno == EINTR) continue; return -errno; }
        for (struct nlmsghdr *h = (void *)b; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) {
            if (h->nlmsg_seq != m->h.nlmsg_seq || (h->nlmsg_type == fam && h->nlmsg_pid == 0 && h->nlmsg_seq == 0)) { event(h); continue; }
            if (h->nlmsg_type == NLMSG_ERROR) {
                int e = ((struct nlmsgerr *)NLMSG_DATA(h))->error;
                /* the rest of what came in with it must not be lost */
                int k = n; struct nlmsghdr *r = NLMSG_NEXT(h, k);
                for (; NLMSG_OK(r, (unsigned)k); r = NLMSG_NEXT(r, k)) event(r);
                return e;
            }
            if (h->nlmsg_type == NLMSG_DONE) return 0;
            if (cb) cb((uint8_t *)NLMSG_DATA(h) + GENL_HDRLEN, (int)NLMSG_PAYLOAD(h, GENL_HDRLEN), arg);
        }
    }
}

static void cb_family(const uint8_t *b, int n, void *arg)
{
    (void)arg;
    const struct nlattr *a = get(b, n, CTRL_ATTR_FAMILY_ID), *g = get(b, n, CTRL_ATTR_MCAST_GROUPS);
    if (a) fam = *(const uint16_t *)DATA(a);
    if (!g) return;
    const uint8_t *p = DATA(g);
    for (int len = LEN(g); len >= NLA_HDRLEN;) {
        const struct nlattr *e = (const void *)p, *nm = get(DATA(e), LEN(e), CTRL_ATTR_MCAST_GRP_NAME), *id = get(DATA(e), LEN(e), CTRL_ATTR_MCAST_GRP_ID);
        if (nm && id && !strcmp(DATA(nm), "mlme")) setsockopt(nl, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, DATA(id), 4);
        p += NLA_ALIGN(e->nla_len);
        len -= NLA_ALIGN(e->nla_len);
    }
}
static void cb_iface(const uint8_t *b, int n, void *arg)
{
    const struct nlattr *w = get(b, n, NL80211_ATTR_WIPHY), *t = get(b, n, NL80211_ATTR_IFTYPE), *d = get(b, n, NL80211_ATTR_WDEV),
                        *a = get(b, n, NL80211_ATTR_MAC), *i = get(b, n, NL80211_ATTR_IFINDEX);
    int pass = *(int *)arg;
    if (!w || !t || !d || !a) return;
    if (pass == 0 && i && *(const int *)DATA(i) == ifi) wiphy = *(const uint32_t *)DATA(w);
    if (pass == 1 && *(const uint32_t *)DATA(w) == wiphy && *(const uint32_t *)DATA(t) == NL80211_IFTYPE_P2P_DEVICE) {
        memcpy(&wdev, DATA(d), 8);
        memcpy(mac, DATA(a), 6);
        have = true;
    }
}
static void cb_cookie(const uint8_t *b, int n, void *arg)
{
    const struct nlattr *c = get(b, n, NL80211_ATTR_COOKIE);
    if (c) memcpy(arg, DATA(c), 8);
}

static int fail(const char *what, int e) { fprintf(stderr, "espnow: %s: %s\n", what, strerror(-e)); return -1; }

static int setup(const char *ifname)
{
    msg_t m;
    struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
    int one = 1 << 20, pass = 0, e;
    if (!(ifi = (int)if_nametoindex(ifname))) return fail(ifname, -ENODEV);
    nl = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (nl < 0 || bind(nl, (void *)&sa, sizeof sa)) return fail("netlink", -errno);
    setsockopt(nl, SOL_SOCKET, SO_RCVBUF, &one, sizeof one);
    begin(&m, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0);
    put(&m, CTRL_ATTR_FAMILY_NAME, "nl80211", 8);
    if ((e = ask(&m, cb_family, NULL)) || !fam) return fail("nl80211", e ? e : -ENOENT);
    begin(&m, fam, NL80211_CMD_GET_INTERFACE, 0);
    put32(&m, NL80211_ATTR_IFINDEX, (uint32_t)ifi);
    if ((e = ask(&m, cb_iface, &pass))) return fail("interface", e);
    return 0;
}

static int updown(const char *ifname, bool up)
{
    struct ifreq r = { 0 };
    int s = socket(AF_INET, SOCK_DGRAM, 0), e = 0;
    snprintf(r.ifr_name, IFNAMSIZ, "%s", ifname);
    if (ioctl(s, SIOCGIFFLAGS, &r)) e = -errno;
    if (up) r.ifr_flags |= IFF_UP; else r.ifr_flags &= ~IFF_UP;
    if (!e && ioctl(s, SIOCSIFFLAGS, &r)) e = -errno;
    close(s);
    return e;
}

/* The Wi-Fi Direct device: the one there is (the driver's or wpa_supplicant's), or one of our own. */
static int open_p2p(const char *ifname)
{
    msg_t m;
    int pass = 1, e;
    if ((e = updown(ifname, true))) return fail("switching the Wi-Fi on", e);
    begin(&m, fam, NL80211_CMD_GET_INTERFACE, NLM_F_DUMP);
    if ((e = ask(&m, cb_iface, &pass))) return fail("interfaces", e);
    if (!have) {
        begin(&m, fam, NL80211_CMD_NEW_INTERFACE, 0);
        put32(&m, NL80211_ATTR_WIPHY, wiphy);
        put(&m, NL80211_ATTR_IFNAME, "p2p-espnow", 11);
        put32(&m, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_P2P_DEVICE);
        if ((e = ask(&m, cb_iface, &pass)) || !have) return fail("making a Wi-Fi Direct device", e ? e : -EIO);
        made = true;
    }
    begin(&m, fam, NL80211_CMD_START_P2P_DEVICE, 0);
    put_dev(&m);
    if ((e = ask(&m, NULL, NULL)) && e != -EBUSY && e != -EALREADY) return fail("starting the Wi-Fi Direct device", e);
    begin(&m, fam, NL80211_CMD_REGISTER_FRAME, 0);
    put_dev(&m);
    uint16_t t = 0xd0;
    put(&m, NL80211_ATTR_FRAME_TYPE, &t, 2);
    put(&m, NL80211_ATTR_FRAME_MATCH, "\x7f\x18\xfe\x34", 4);
    if ((e = ask(&m, NULL, NULL))) return fail("asking for ESP-NOW packets", e);
    printf("espnow: %s, our address %s, channel %d, %s\n", ifname, ms6(mac), chan, made ? "own Wi-Fi Direct device" : "the Wi-Fi Direct device that was there");
    return 0;
}
/* The device we made stays, for the next run. The AIC8800 driver does not end a stay when its device is removed:
 * it uses the freed memory when the time is up, and its receiving thread dies (seen on the ROCK 2F). */
static void close_p2p(void)
{
    msg_t m;
    if (!have || !stay_cookie) return;
    begin(&m, fam, NL80211_CMD_CANCEL_REMAIN_ON_CHANNEL, 0);
    put_dev(&m);
    put(&m, NL80211_ATTR_COOKIE, &stay_cookie, 8);
    ask(&m, NULL, NULL);
}

static void stay(void)
{
    if (ms() < stay_end) return;
    msg_t m;
    begin(&m, fam, NL80211_CMD_REMAIN_ON_CHANNEL, 0);
    put_dev(&m);
    put32(&m, NL80211_ATTR_WIPHY_FREQ, freq());
    put32(&m, NL80211_ATTR_DURATION, stay_ms);
    stay_end = ms() + stay_ms + 100;             /* in case its end is never told; set first: the end may come at once */
    int e = ask(&m, cb_cookie, &stay_cookie);
    if (!e) { stays++; return; }
    if (!stay_err++) fail("staying on the channel (goes on trying)", e);
    stay_end = ms() + 10;
}

/* The next packet within wait ms; NULL = none. */
static pkt_t *next(int wait)
{
    static uint8_t b[65536] __attribute__((aligned(8)));
    int64_t end = ms() + wait;
    for (;;) {
        if (qh != qt) return &q[qt++ % 64];
        stay();
        if (qh != qt) continue;
        int64_t now = ms(), t = end < stay_end ? end : stay_end;
        struct pollfd p = { nl, POLLIN, 0 };
        if (poll(&p, 1, t > now ? (int)(t - now) : 0) > 0) {
            int n = (int)recv(nl, b, sizeof b, 0);
            for (struct nlmsghdr *h = (void *)b; n > 0 && NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) event(h);
            continue;
        }
        if (ms() >= end) return NULL;
    }
}

static int tx(const uint8_t *to, const void *d, size_t len)
{
    msg_t m;
    uint8_t f[EN_MAX_FRAME];
    uint64_t cookie;
    int e;
    size_t n = en_build(f, mac, to, fseq++ & 0xfff, (uint32_t)us() * 2654435761u, ver, d, len);
    if (!n) return -EMSGSIZE;
    stay();                                      /* inside a stay the driver sends at once */
again:
    begin(&m, fam, NL80211_CMD_FRAME, 0);
    put_dev(&m);
    put32(&m, NL80211_ATTR_WIPHY_FREQ, freq());
    if (!no_off) put(&m, NL80211_ATTR_OFFCHANNEL_TX_OK, NULL, 0);
    put(&m, NL80211_ATTR_FRAME, f, n);
    e = ask(&m, cb_cookie, &cookie);
    /* mac80211 wants that flag; a driver that has not announced it, like the AIC8800's, is refused with it */
    if (e == -EINVAL && !no_off) { no_off = true; goto again; }
    if (e && !tx_err++) {
        fail("sending", e);
        if (e == -EOPNOTSUPP) fprintf(stderr, "espnow: the kernel refuses it: cfg80211 without cfg80211.patch\n");
    }
    return e;
}

static void show(const pkt_t *p)
{
    bool all = !memcmp(p->dst, ALL, 6);
    printf("%s -> %-17s v%d %4d bytes %4d dBm  \"", ms6(p->src), all ? "ALL" : ms6(p->dst), p->ver, p->len, p->rssi);
    for (int i = 0; i < p->len && i < 40; i++) putchar(p->d[i] >= 32 && p->d[i] < 127 ? p->d[i] : '.');
    puts("\"");
}
static void totals(void)
{
    printf("espnow: stays %u (%u refused), sent: %u acknowledged, %u not, %u refused; dropped %u\n", stays, stay_err, tx_ok, tx_noack, tx_err, qdrop);
}

static int do_listen(int secs)
{
    unsigned all = 0, us_ = 0;
    for (int64_t end = ms() + secs * 1000LL; ms() < end;) {
        pkt_t *p = next(200);
        if (!p) continue;
        show(p);
        if (!memcmp(p->dst, ALL, 6)) all++; else us_++;
    }
    printf("espnow: heard %u sent to all, %u sent to one address\n", all, us_);
    return all + us_ ? 0 : 3;
}

static int do_monitor(const char *ifname, int secs)
{
    msg_t m;
    static uint8_t b[4096];
    int e, r = 3;
    unsigned frames = 0, all = 0, one = 0, pass = 1;
    /* the AIC8800 driver refuses it while a Wi-Fi Direct device is there; that one may go only when no stay is running */
    begin(&m, fam, NL80211_CMD_GET_INTERFACE, NLM_F_DUMP);
    if (!ask(&m, cb_iface, &pass) && have) {
        usleep(700000);
        begin(&m, fam, NL80211_CMD_STOP_P2P_DEVICE, 0); put_dev(&m); ask(&m, NULL, NULL);
        begin(&m, fam, NL80211_CMD_DEL_INTERFACE, 0); put_dev(&m);
        if ((e = ask(&m, NULL, NULL))) fail("removing the Wi-Fi Direct device", e);
    }
    updown(ifname, false);
    begin(&m, fam, NL80211_CMD_SET_INTERFACE, 0);
    put32(&m, NL80211_ATTR_IFINDEX, (uint32_t)ifi);
    put32(&m, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_MONITOR);
    if ((e = ask(&m, NULL, NULL))) { fail("monitor mode", e); goto back; }
    if ((e = updown(ifname, true))) { fail("switching the Wi-Fi on", e); goto back; }
    begin(&m, fam, NL80211_CMD_SET_CHANNEL, 0);
    put32(&m, NL80211_ATTR_IFINDEX, (uint32_t)ifi);
    put32(&m, NL80211_ATTR_WIPHY_FREQ, freq());
    put32(&m, NL80211_ATTR_CHANNEL_WIDTH, NL80211_CHAN_WIDTH_20_NOHT);
    put32(&m, NL80211_ATTR_CENTER_FREQ1, freq());
    if ((e = ask(&m, NULL, NULL))) { fail("the channel", e); goto back; }
    int s = socket(AF_PACKET, SOCK_RAW, htons(3));   /* ETH_P_ALL */
    struct sockaddr_ll sl = { .sll_family = AF_PACKET, .sll_protocol = htons(3), .sll_ifindex = ifi };
    if (s < 0 || bind(s, (void *)&sl, sizeof sl)) { fail("listening", -errno); goto back; }
    printf("espnow: %s in monitor mode, channel %d\n", ifname, chan);
    for (int64_t end = ms() + secs * 1000LL; ms() < end;) {
        struct pollfd p = { s, POLLIN, 0 };
        if (poll(&p, 1, 200) <= 0) continue;
        ssize_t n = recv(s, b, sizeof b, 0);
        size_t rt = n >= 4 ? b[2] | b[3] << 8 : 0;      /* radiotap header */
        if (rt < 8 || (size_t)n <= rt) continue;
        frames++;
        got_frame(b + rt, (size_t)n - rt, 0);
        if (qh != qt) { pkt_t *k = &q[qt++ % 64]; show(k); if (!memcmp(k->dst, ALL, 6)) all++; else one++; }
    }
    printf("espnow: %u Wi-Fi packets of any kind; ESP-NOW: %u sent to all, %u to one address\n", frames, all, one);
    r = all + one ? 0 : 3;
    close(s);
back:
    updown(ifname, false);
    begin(&m, fam, NL80211_CMD_SET_INTERFACE, 0);
    put32(&m, NL80211_ATTR_IFINDEX, (uint32_t)ifi);
    put32(&m, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_STATION);
    if ((e = ask(&m, NULL, NULL))) fail("back from monitor mode", e);
    updown(ifname, true);
    return r;
}

static int do_pong(int secs)
{
    unsigned n = 0, floods = 0, gaps = 0;
    int64_t last = 0, first = 0, deaf = 0;
    for (int64_t end = ms() + secs * 1000LL; ms() < end;) {
        pkt_t *p = next(200);
        if (p && p->len && p->d[0] == 'F') {             /* the P4's flood: when do we hear nothing? */
            int64_t t = us();
            if (!floods++) first = t;
            else if (t - last > 15000) {
                deaf += t - last;
                if (gaps++ < 40) printf("%lld+%lld ", (long long)(last - first) / 1000, (long long)(t - last) / 1000);
            }
            last = t;
            continue;
        }
        if (!p || p->len < 1 || (p->d[0] != 'P' && p->d[0] != 'H')) continue;
        bool hello = p->d[0] == 'H';
        if (hello) show(p);
        p->d[0] = 'R';
        if (!tx(hello ? ALL : p->src, p->d, (size_t)p->len)) n++;
    }
    if (floods) printf("\nespnow: flood: %u packets in %lld ms, %u gaps of more than 15 ms, %lld ms in all (start+length above)\n", floods, (long long)(last - first) / 1000, gaps, (long long)deaf / 1000);
    printf("espnow: answered %u\n", n);
    return n ? 0 : 3;
}

static int do_ping(int count, int size, const uint8_t *to)
{
    uint8_t peer[6], b[EN_MAX_LEN];
    pkt_t *p;
    bool found = to;
    if (to) memcpy(peer, to, 6);
    for (int i = 0; i < 50 && !found; i++) {
        tx(ALL, "H", 1);
        for (int64_t end = ms() + 200; !found && ms() < end;)
            if ((p = next(50)) && p->len && p->d[0] == 'R') { memcpy(peer, p->src, 6); found = true; printf("espnow: found %s after %d hellos\n", ms6(peer), i + 1); }
    }
    if (!found) { puts("espnow: nobody answered the hellos (give the address if the firmware hides what is sent to all)"); return 3; }
    int back = 0;
    int64_t min = 1 << 30, max = 0, sum = 0;
    for (int i = 0; i < count; i++) {
        for (int k = 0; k < size; k++) b[k] = (uint8_t)(i + k);
        b[0] = 'P'; b[1] = (uint8_t)i; b[2] = (uint8_t)(i >> 8);
        int64_t t = us();
        if (tx(peer, b, (size_t)size)) { next(20); continue; }
        while (us() - t < 300000) {
            if (!(p = next(100)) || p->len != size || p->d[0] != 'R' || memcmp(p->d + 1, b + 1, (size_t)size - 1)) continue;
            t = us() - t;
            back++; sum += t;
            if (t < min) min = t;
            if (t > max) max = t;
            break;
        }
    }
    printf("espnow: ping %d bytes: %d of %d came back", size, back, count);
    if (back) printf(", there and back %.1f / %.1f / %.1f ms (least, average, most)", min / 1e3, sum / 1e3 / back, max / 1e3);
    puts("");
    return back * 100 >= count * 95 ? 0 : 1;
}

static bool rdmac(const char *s, uint8_t *m)
{
    return s && sscanf(s, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", m, m + 1, m + 2, m + 3, m + 4, m + 5) == 6;
}

int main(int argc, char **argv)
{
    const char *ifname = "wlan0";
    int o, r = 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    while ((o = getopt(argc, argv, "+i:c:s:1")) != -1) {
        if (o == 'i') ifname = optarg;
        else if (o == 'c') chan = atoi(optarg);
        else if (o == 's') stay_ms = atoi(optarg);
        else if (o == '1') ver = 1;
        else return 2;
    }
    char **a = argv + optind, *none[4] = { 0 };
    int n = argc - optind;
    if (n < 1 || chan < 1 || chan > 14) { fprintf(stderr, "espnow_try [-i wlan0] [-c 1..14] [-s ms] [-1] info|listen|monitor|say|pong|ping ...\n"); return 2; }
    for (int i = 0; i < n && i < 4; i++) none[i] = a[i];
    a = none;
    uint8_t m[6];
    if (setup(ifname)) return 2;
    if (!strcmp(a[0], "monitor")) return do_monitor(ifname, a[1] ? atoi(a[1]) : 20);
    if (open_p2p(ifname)) { close_p2p(); return 2; }
    if (!strcmp(a[0], "info")) r = 0;
    else if (!strcmp(a[0], "listen")) r = do_listen(a[1] ? atoi(a[1]) : 20);
    else if (!strcmp(a[0], "pong")) r = do_pong(a[1] ? atoi(a[1]) : 60);
    else if (!strcmp(a[0], "say") && a[1]) {
        int k = a[2] ? atoi(a[2]) : 5;
        bool one = rdmac(a[3], m);
        for (int i = 0; i < k; i++) {
            tx(one ? m : ALL, a[1], strlen(a[1]));
            for (int64_t end = ms() + 1000; ms() < end;) { pkt_t *p = next((int)(end - ms())); if (p) show(p); }
        }
        r = tx_err ? 1 : 0;
    } else if (!strcmp(a[0], "ping")) {
        int size = a[2] ? atoi(a[2]) : 32;
        if (size < 8) size = 8;
        if (size > (ver == 1 ? EN_V1_LEN : EN_MAX_LEN)) size = ver == 1 ? EN_V1_LEN : EN_MAX_LEN;
        r = do_ping(a[1] ? atoi(a[1]) : 100, size, rdmac(a[3], m) ? m : NULL);
    }
    totals();
    close_p2p();
    return r;
}
