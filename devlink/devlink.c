/* lx-devlink: lets a PC on the network send files, run apps, read their log, see the screen and press buttons.
 *   lx-devlink [--port 3234] [--bind address] [--socket lx-core's] [--pin-file /data/devlink/pin]
 * The P4's protocol (papp_dev.py): A5 44 | type u8 | flags u8 | seq u16 | len u32 | payload | crc32 of type..payload.
 * A client sends the six-digit PIN first. Nothing is encrypted: for a network you trust.
 * A program of its own, started after lx-core: it asks lx-core over the same socket as lx-ctl, and can never delay it.
 * It runs as root, so files are only served below /sd and /usb. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

enum { PING = 1, INFO, TIME, AUTH, LS = 0x10, STAT, MKDIR, RM, RENAME, PUT_BEGIN = 0x20, PUT_DATA, PUT_END, GET = 0x28, RUN = 0x30, STOP, STATUS,
	REBOOT = 0x40, CRASH, CRASH_CLEAR, SHOT = 0x50, INPUT, LOG = 0x70, EVENT };
enum { F_ERROR = 1, F_APP = 2, HDR = 8, MAX_PAYLOAD = 32 * 1024 + 256, CHUNK = 16 * 1024, SHOT_PNG = 2,
	CLIENTS = 4, TIMERS = 16, AUTH_MS = 10000, WRONG_MAX = 5, LOCK_MS = 60000, LOCK_MAX_MS = 3600000 };

typedef struct {
	int fd; bool in; int64_t since;
	uint8_t rx[2 + HDR + MAX_PAYLOAD + 4]; size_t n;
	FILE *put; char path[512]; uint32_t size, crc, done, run;     /* the upload */
	char *shot; size_t shot_n;
	bool pads[4];                                                  /* buttons it has pressed */
} client_t;
static client_t s_c[CLIENTS];
static const char *s_sock = "/run/lx-core.sock";
static char s_pin[8], s_app[1024];
static int s_feed = -1;                                                /* lx-core's log of all apps */
static int s_wrong, s_locks; static int64_t s_locked;
static struct { int64_t due; char cmd[48]; } s_t[TIMERS];              /* buttons to let go of */
static uint8_t s_tx[2 + HDR + MAX_PAYLOAD + 4];

static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void say(const char *fmt, ...) { va_list a; va_start(a, fmt); fputs("lx-devlink: ", stderr); vfprintf(stderr, fmt, a); fputc('\n', stderr); va_end(a); }
static uint32_t crc32_(uint32_t c, const uint8_t *p, size_t n)
{
	static uint32_t t[256];
	if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xEDB88320u : 0); t[i] = v; }
	for (c = ~c; n--; p++) c = t[(c ^ *p) & 255] ^ c >> 8;
	return ~c;
}
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = v >> i * 8; }

/* -- frames -- */
static void leave(client_t *c, const char *why);
static void send_frame(client_t *c, int type, int flags, int seq, const void *p, size_t n)
{
	if (c->fd < 0) return;
	if (n > MAX_PAYLOAD) n = MAX_PAYLOAD;
	uint8_t *b = s_tx; b[0] = 0xA5; b[1] = 0x44; b[2] = type; b[3] = flags; b[4] = seq; b[5] = seq >> 8; wr32(b + 6, n);
	if (n) memmove(b + 2 + HDR, p, n);
	wr32(b + 2 + HDR + n, crc32_(0, b + 2, HDR + n));
	for (size_t o = 0, all = 2 + HDR + n + 4; o < all;) {
		ssize_t r = send(c->fd, b + o, all - o, MSG_NOSIGNAL);      /* SO_SNDTIMEO bounds it */
		if (r <= 0) { if (r < 0 && errno == EINTR) continue; leave(c, "does not read"); return; }
		o += r;
	}
}
typedef struct { client_t *c; int type, seq; } req_t;
static void ok(req_t *q, const void *p, size_t n) { send_frame(q->c, q->type | 0x80, 0, q->seq, p, n); }
static void ok_s(req_t *q, const char *s) { ok(q, s, strlen(s)); }
static void err(req_t *q, const char *fmt, ...) { char b[600]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); send_frame(q->c, q->type | 0x80, F_ERROR, q->seq, b, strlen(b)); }

/* -- JSON -- */
typedef struct { char *b; size_t n, cap; bool full; } js_t;
static void jf(js_t *j, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); int r = vsnprintf(j->b + j->n, j->cap - j->n, fmt, a); va_end(a);
	if (r < 0 || (size_t)r >= j->cap - j->n) { j->full = true; j->b[j->n] = 0; } else j->n += r;
}
static void jstr(js_t *j, const char *s)
{
	jf(j, "\"");
	for (; *s && !j->full; s++) { uint8_t c = *s; if (c == '"' || c == '\\') jf(j, "\\%c", c); else if (c < 32) jf(j, "\\u%04x", c); else jf(j, "%c", c); }
	jf(j, "\"");
}

/* -- lx-core -- */
static void drain(void);
static int core_open(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX }; snprintf(a.sun_path, sizeof a.sun_path, "%s", s_sock);
	int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0); struct timeval t = { 10, 0 };
	if (fd < 0) return -1;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
	if (connect(fd, (void *)&a, sizeof a)) { close(fd); return -1; }
	return fd;
}
static void feed_open(void)                                             /* returns once lx-core has taken us in: nothing after that is missed */
{
	char m[8];
	if (s_feed >= 0 || (s_feed = core_open()) < 0) return;
	if (send(s_feed, "log", 4, MSG_NOSIGNAL) != 4 || recv(s_feed, m, sizeof m, 0) != 1) { close(s_feed); s_feed = -1; }
}
/* words separated by NUL, n bytes -> 0 and the answer, or -1 and why */
static int core_ask(const char *w, size_t n, char *out, size_t cap)
{
	int fd = core_open(); ssize_t r = -1;
	*out = 0;
	if (fd >= 0 && send(fd, w, n, MSG_NOSIGNAL) == (ssize_t)n) r = recv(fd, out, cap - 1, 0);
	if (fd >= 0) close(fd);
	drain();                                                       /* the end of an app is told before "idle" is */
	if (r <= 0) { snprintf(out, cap, "the launcher does not answer"); return -1; }
	int x = *out == 'X'; memmove(out, out + 1, r - 1); out[r - 1] = 0;
	return x ? -1 : 0;
}
static int core(char *out, size_t cap, const char *fmt, ...)                /* words separated by spaces */
{
	char w[600]; va_list a; va_start(a, fmt); int n = vsnprintf(w, sizeof w, fmt, a); va_end(a);
	for (char *p = w; *p; p++) if (*p == ' ') *p = 0;
	return core_ask(w, n + 1, out, cap);
}
/* "key value key value ..." -> the value of key */
static const char *word(const char *s, const char *key, char *out, size_t cap)
{
	size_t k = strlen(key); *out = 0;
	for (const char *p = s; (p = strstr(p, key)); p += k)
		if ((p == s || p[-1] == ' ') && p[k] == ' ') { p += k + 1; size_t n = strcspn(p, " \n"); snprintf(out, cap, "%.*s", (int)n, p); break; }
	return out;
}

/* -- files -- */
/* Only below /sd and /usb, and not through a link that an app may have left there. NULL = refused */
static const char *allowed(req_t *q, const uint8_t *p, size_t n, char out[512])
{
	size_t l = strnlen((const char *)p, n); char dir[512], real[4096];
	if (!l || l >= 512) { err(q, "bad path"); return NULL; }
	memcpy(out, p, l); out[l] = 0;
	while (l > 1 && out[l - 1] == '/') out[--l] = 0;
	bool under = !strncmp(out, "/sd", 3) && (!out[3] || out[3] == '/');
	if (!strncmp(out, "/usb", 4)) { const char *r = out + 4; while (*r >= '0' && *r <= '9') r++; under = !*r || *r == '/'; }
	if (!under || strstr(out, "/../") || (l >= 3 && !strcmp(out + l - 3, "/.."))) { err(q, "only paths below /sd and /usb"); return NULL; }
	/* the deepest folder that exists must be where its name says */
	strcpy(dir, out);
	while (!realpath(dir, real)) { char *s = strrchr(dir, '/'); if (!s || s == dir) { err(q, "%s: no such drive", out); return NULL; } *s = 0; }
	if (strcmp(real, dir)) { err(q, "%s goes through a link", out); return NULL; }
	return out;
}
static void parents(const char *path)
{
	char b[512]; snprintf(b, sizeof b, "%s", path);
	for (char *s = b + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(b, 0755); *s = '/'; }
}
static void put_abort(client_t *c)
{
	if (!c->put) return;
	char part[520]; snprintf(part, sizeof part, "%s.part", c->path);
	fclose(c->put); c->put = NULL; unlink(part);
}

static void h_ls(req_t *q, const char *path)
{
	static char b[MAX_PAYLOAD]; js_t j = { b, 0, sizeof b - 32, false }; DIR *d = opendir(path); struct dirent *e; bool first = true;
	if (!d) { err(q, "%s: %s", path, strerror(errno)); return; }
	jf(&j, "[");
	while ((e = readdir(d)) && !j.full) {
		struct stat s; size_t mark = j.n;
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fstatat(dirfd(d), e->d_name, &s, AT_SYMLINK_NOFOLLOW)) continue;
		jf(&j, "%s{\"n\":", first ? "" : ","); jstr(&j, e->d_name); jf(&j, ",\"s\":%lld,\"d\":%d}", (long long)s.st_size, S_ISDIR(s.st_mode));
		if (j.full) j.n = mark; else first = false;
	}
	closedir(d);
	bool cut = j.full; j.full = false; j.cap = sizeof b;
	jf(&j, "]%s", cut ? "\n#truncated" : "");
	ok(q, b, j.n);
}

static void h_put(req_t *q, const uint8_t *p, size_t n)
{
	client_t *c = q->c; char part[520];
	if (q->type == PUT_BEGIN) {
		put_abort(c);
		if (n < 9) { err(q, "bad request"); return; }
		if (!allowed(q, p + 8, n - 8, c->path)) return;
		c->size = rd32(p); c->crc = rd32(p + 4); c->done = c->run = 0;
		parents(c->path); snprintf(part, sizeof part, "%s.part", c->path); unlink(part);
		int fd = open(part, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
		if (fd < 0 || !(c->put = fdopen(fd, "wb"))) { int e = errno; if (fd >= 0) close(fd); err(q, "cannot create %s: %s", part, strerror(e)); return; }
		ok_s(q, "ready");
		return;
	}
	if (!c->put) { err(q, "no transfer in progress"); return; }
	if (q->type == PUT_DATA) {
		if (n > c->size - c->done) { put_abort(c); err(q, "too much data"); return; }
		if (fwrite(p, 1, n, c->put) != n) { int e = errno; put_abort(c); err(q, "write failed: %s", strerror(e)); return; }
		c->run = crc32_(c->run, p, n); c->done += n;
		uint8_t b[4]; wr32(b, c->done); ok(q, b, 4);
		return;
	}
	if (c->done != c->size || c->run != c->crc) { put_abort(c); err(q, "verify failed: got %u of %u bytes, or damaged ones", c->done, c->size); return; }
	snprintf(part, sizeof part, "%s.part", c->path);
	/* on the card before the old file goes: the power may be cut any time */
	if (fflush(c->put) || fsync(fileno(c->put))) { int e = errno; put_abort(c); err(q, "write failed: %s", strerror(e)); return; }
	fclose(c->put); c->put = NULL;
	if (rename(part, c->path)) { int e = errno; unlink(part); err(q, "rename failed: %s", strerror(e)); return; }
	ok_s(q, "ok");
}

static void h_get(req_t *q, const uint8_t *p, size_t n)
{
	static uint8_t b[4 + CHUNK]; char path[512]; struct stat s;
	if (n < 9) { err(q, "bad request"); return; }
	uint32_t off = rd32(p), max = rd32(p + 4);
	if (!allowed(q, p + 8, n - 8, path)) return;
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0 || fstat(fd, &s) || !S_ISREG(s.st_mode)) { int e = fd < 0 ? errno : EISDIR; if (fd >= 0) close(fd); err(q, "%s: %s", path, strerror(e)); return; }
	ssize_t r = pread(fd, b + 4, max < CHUNK ? max : CHUNK, off);
	close(fd);
	if (r < 0) { err(q, "%s: read failed", path); return; }
	wr32(b, s.st_size); ok(q, b, 4 + r);
}

/* -- the screen: lx-core writes a PNG, it is sent in parts. Header as on the P4: width, height, format, rotation, bytes -- */
static void h_shot(req_t *q, const uint8_t *p, size_t n)
{
	client_t *c = q->c; static uint8_t b[12 + CHUNK]; char a[256];
	uint32_t off = n >= 8 ? rd32(p) : 0, max = n >= 8 ? rd32(p + 4) : CHUNK;
	if (!off) {
		char f[] = "/tmp/lx-devlink-XXXXXX"; int fd = mkstemp(f); struct stat s;      /* a fresh name, root's: lx-core writes into it */
		free(c->shot); c->shot = NULL; c->shot_n = 0;
		if (fd < 0) { err(q, "no room for the picture"); return; }
		if (core(a, sizeof a, "shot %s", f)) err(q, "%s", a);
		else if (fstat(fd, &s) || s.st_size < 33 || !(c->shot = malloc(s.st_size)) || pread(fd, c->shot, s.st_size, 0) != s.st_size) err(q, "no picture");
		else c->shot_n = s.st_size;
		close(fd); unlink(f);
		if (!c->shot_n) { free(c->shot); c->shot = NULL; return; }
	}
	if (!c->shot || off >= c->shot_n) { err(q, "no picture: ask for offset 0 first"); return; }
	const uint8_t *g = (uint8_t *)c->shot;
	size_t k = c->shot_n - off; if (k > max) k = max; if (k > CHUNK) k = CHUNK;
	b[0] = g[19]; b[1] = g[18]; b[2] = g[23]; b[3] = g[22]; b[4] = SHOT_PNG; b[5] = b[6] = b[7] = 0; wr32(b + 8, c->shot_n);
	memcpy(b + 12, c->shot + off, k); ok(q, b, 12 + k);
	if (off + k >= c->shot_n) { free(c->shot); c->shot = NULL; c->shot_n = 0; }
}

/* -- input: lx-core only knows "down" and "up"; how long it is held is kept here -- */
static void later(int64_t ms, const char *cmd)
{
	int i = 0; while (i < TIMERS - 1 && s_t[i].due) i++;
	if (s_t[i].due) { char a[64]; core(a, sizeof a, "%s", s_t[i].cmd); }
	s_t[i].due = now_ms() + ms; snprintf(s_t[i].cmd, sizeof s_t[i].cmd, "%s", cmd);
}
static void forget(const char *cmd) { for (int i = 0; i < TIMERS; i++) if (s_t[i].due && !strcmp(s_t[i].cmd, cmd)) s_t[i].due = 0; }
static void h_input(req_t *q, const uint8_t *p, size_t n)
{
	char a[700] = "", up[48]; int bad = 0;
	if (n >= 10 && p[0] == 1) {                                     /* pad: player, buttons, ms */
		int pl = p[1] & 3;
		snprintf(up, sizeof up, "input pad %d 0", pl + 1); forget(up); q->c->pads[pl] = true;
		bad = core(a, sizeof a, "input pad %d %x", pl + 1, rd32(p + 2)); later(rd32(p + 6), up);
	} else if (n >= 9 && p[0] == 2) {                               /* key: HID usage, modifiers, ms */
		int u = p[1] | p[2] << 8, mods = p[3] | p[4] << 8; uint32_t ms = rd32(p + 5);
		for (int i = 0; i < 8; i++) if (mods >> i & 1) { snprintf(up, sizeof up, "input key %d 0", 0xE0 + i); forget(up); core(a, sizeof a, "input key %d 1", 0xE0 + i); }
		snprintf(up, sizeof up, "input key %d 0", u); forget(up); bad = core(a, sizeof a, "input key %d 1", u); if (!bad) later(ms, up);
		for (int i = 0; i < 8; i++) if (mods >> i & 1) { snprintf(up, sizeof up, "input key %d 0", 0xE0 + i); later(ms, up); }
	} else if (n >= 11 && p[0] == 7) {                              /* mouse: dx, dy, wheel, buttons, ms */
		snprintf(up, sizeof up, "input mouse 0 0 0 0"); forget(up);
		bad = core(a, sizeof a, "input mouse %d %d %d %d", (int16_t)(p[1] | p[2] << 8), (int16_t)(p[3] | p[4] << 8), (int8_t)p[5], p[6]); if (!bad && p[6]) later(rd32(p + 7), up);
	} else if (n >= 1 && p[0] == 3) {                               /* what is connected */
		char b[1500]; js_t j = { b, 0, sizeof b, false };
		if (core(a, sizeof a, "inputs")) { err(q, "%s", a); return; }
		jf(&j, "{\"devices\":"); jstr(&j, a); jf(&j, ",\"players\":[]}"); ok(q, b, j.n); return;
	} else { err(q, "this launcher cannot do that"); return; }
	if (bad) err(q, "%s", a); else ok(q, NULL, 0);
}

static void h_status(req_t *q)
{
	char a[2048], w[1024], b[4096]; js_t j = { b, 0, sizeof b, false };
	if (core(a, sizeof a, "status")) { err(q, "%s", a); return; }
	word(a, "app", w, sizeof w); bool idle = !strcmp(w, "none");
	jf(&j, "{\"state\":\"%s\",\"app\":", idle ? "idle" : "running"); if (idle) jf(&j, "null"); else jstr(&j, s_app[0] ? s_app : w);
	static const char *num[] = { "pid", "frozen", "frames", "memory", "launches", "lost", "volume", "total_frames", "replaced", "present_us", "rss_kb" };
	for (size_t i = 0; i < sizeof num / sizeof *num; i++) if (*word(a, num[i], w, sizeof w)) jf(&j, ",\"%s\":%lld", num[i], atoll(w));
	jf(&j, ",\"visible\":"); jstr(&j, word(a, "visible", w, sizeof w)); jf(&j, ",\"sound\":"); jstr(&j, word(a, "sound", w, sizeof w));
	jf(&j, ",\"time_ms\":%lld}", (long long)now_ms());
	ok(q, b, j.n);
}
static void h_info(req_t *q)
{
	char a[512], w[100], b[2048]; js_t j = { b, 0, sizeof b, false }; struct utsname u; uname(&u);
	if (core(a, sizeof a, "info")) { err(q, "%s", a); return; }
	jf(&j, "{\"launcher\":\"sbc\",\"board\":"); jstr(&j, word(a, "board", w, sizeof w));
	jf(&j, ",\"arch\":"); jstr(&j, strcmp(u.machine, "aarch64") ? u.machine : "arm64"); jf(&j, ",\"kernel\":"); jstr(&j, u.release);
	jf(&j, ",\"display_w\":%d", atoi(word(a, "width", w, sizeof w))); jf(&j, ",\"display_h\":%d", atoi(word(a, "height", w, sizeof w))); jf(&j, ",\"display_hz\":%d", atoi(word(a, "hz", w, sizeof w)));
	jf(&j, ",\"uptime_s\":%lld,\"sd\":%s}", (long long)now_ms() / 1000, access("/sd", F_OK) ? "false" : "true");
	ok(q, b, j.n);
}

static void auth(req_t *q, const uint8_t *p, size_t n)
{
	client_t *c = q->c; int bad = n != 6;
	if (q->type != AUTH) { err(q, "send the PIN first"); leave(c, "no PIN"); return; }
	for (size_t i = 0; i < 6 && n == 6; i++) bad |= p[i] ^ s_pin[i];
	if (!bad) { c->in = true; s_wrong = s_locks = 0; ok_s(q, "ok"); say("client in"); return; }
	err(q, "wrong PIN");
	leave(c, "wrong PIN");
	if (++s_wrong < WRONG_MAX) return;
	int64_t t = (int64_t)LOCK_MS << (s_locks < 6 ? s_locks : 6); if (t > LOCK_MAX_MS) t = LOCK_MAX_MS;
	s_locks++; s_wrong = 0; s_locked = now_ms() + t; say("%d wrong PINs: nobody gets in for %lld s", WRONG_MAX, (long long)t / 1000);
	for (int i = 0; i < CLIENTS; i++) if (s_c[i].fd >= 0 && !s_c[i].in) leave(&s_c[i], "locked");
}

static void request(req_t *q, const uint8_t *p, size_t n)
{
	client_t *c = q->c; char a[4096], path[512], to[512]; struct stat s;
	if (!c->in) { auth(q, p, n); return; }
	switch (q->type) {
	case PING: ok_s(q, "pong"); break;
	case AUTH: ok_s(q, "ok"); break;
	case INFO: h_info(q); break;
	case TIME:                                                      /* local, UTC: only for a clock that was never set */
		if (n >= 16 && time(NULL) < 1700000000) { int64_t t; memcpy(&t, p + 8, 8); struct timespec ts = { t, 0 }; if (t > 1700000000) clock_settime(CLOCK_REALTIME, &ts); }
		ok_s(q, "ok"); break;
	case LS: if (allowed(q, n ? p : (const uint8_t *)"/sd", n ? n : 3, path)) h_ls(q, path); break;
	case STAT:
		if (!allowed(q, p, n, path)) break;
		if (lstat(path, &s)) { err(q, "not found: %s", path); break; }
		snprintf(a, sizeof a, "{\"s\":%lld,\"d\":%d,\"mtime\":%lld}", (long long)s.st_size, S_ISDIR(s.st_mode), (long long)s.st_mtime); ok_s(q, a); break;
	case MKDIR:
		if (!allowed(q, p, n, path)) break;
		parents(path);
		if (mkdir(path, 0755) && errno != EEXIST) err(q, "%s: %s", path, strerror(errno)); else ok_s(q, "ok");
		break;
	case RM:
		if (!allowed(q, p, n, path)) break;
		if (remove(path)) err(q, "%s: %s", path, strerror(errno)); else ok_s(q, "ok");
		break;
	case RENAME: {
		size_t k = strnlen((const char *)p, n);
		if (k >= n) { err(q, "bad request"); break; }
		if (!allowed(q, p, n, path) || !allowed(q, p + k + 1, n - k - 1, to)) break;
		if (rename(path, to)) err(q, "%s: %s", path, strerror(errno)); else ok_s(q, "ok");
		break; }
	case PUT_BEGIN: case PUT_DATA: case PUT_END: h_put(q, p, n); break;
	case GET: h_get(q, p, n); break;
	case RUN: {
		if (!allowed(q, p, n, path)) break;
		char w[4 + 8192]; memcpy(w, "run", 4);
		if (n > 8000) { err(q, "too many arguments"); break; }
		memcpy(w + 4, p, n); size_t k = n + 4; if (w[k - 1]) w[k++] = 0;
		feed_open();                                    /* lx-core may have started a moment ago */
		if (core_ask(w, k, a, sizeof a)) err(q, "%s", a); else ok_s(q, "started");
		break; }
	case STOP: if (core(a, sizeof a, "stop %u", n >= 4 ? rd32(p) : 2000)) err(q, "%s", a); else ok_s(q, "stopping"); break;
	case STATUS: h_status(q); break;
	case CRASH: {
		char b[8192]; js_t j = { b, 0, sizeof b, false };
		if (core(a, sizeof a, "crash")) { err(q, "%s", a); break; }
		jf(&j, "{\"text\":"); jstr(&j, a); jf(&j, "}"); ok(q, b, j.n); break; }
	case CRASH_CLEAR: core(a, sizeof a, "crash clear"); ok_s(q, "ok"); break;
	case SHOT: h_shot(q, p, n); break;
	case INPUT: h_input(q, p, n); break;
	case REBOOT: ok_s(q, "restarting"); say("restart, as asked"); core(a, sizeof a, "quit"); sync(); kill(1, SIGTERM); break;      /* init's "restart" */
	default: err(q, "this launcher does not know command 0x%02x", q->type);
	}
}

/* -- clients -- */
static void leave(client_t *c, const char *why)
{
	if (c->fd < 0) return;
	char a[64];
	for (int i = 0; i < 4; i++) if (c->pads[i]) { snprintf(a, sizeof a, "input pad %d 0", i + 1); forget(a); core(a, sizeof a, "input pad %d off", i + 1); }
	put_abort(c); free(c->shot);
	if (c->in || strcmp(why, "gone")) say("client left: %s", why);
	close(c->fd); memset(c, 0, offsetof(client_t, rx)); c->fd = -1; c->n = 0; c->shot = NULL; c->shot_n = 0; memset(c->pads, 0, sizeof c->pads);
}
static void incoming(client_t *c)
{
	ssize_t r = recv(c->fd, c->rx + c->n, sizeof c->rx - c->n, MSG_DONTWAIT);
	if (r <= 0) { if (r == 0 || (errno != EAGAIN && errno != EINTR)) leave(c, "gone"); return; }
	c->n += r;
	while (c->fd >= 0 && c->n >= 2 + HDR) {
		uint8_t *b = c->rx; size_t n = rd32(b + 6), all = 2 + HDR + n + 4;
		if (b[0] != 0xA5 || b[1] != 0x44 || n > MAX_PAYLOAD) { leave(c, "not DevLink"); return; }     /* TCP loses nothing: no hunting for the next frame */
		if (c->n < all) return;
		if (crc32_(0, b + 2, HDR + n) != rd32(b + 2 + HDR + n)) { leave(c, "damaged data"); return; }
		req_t q = { c, b[2], b[4] | b[5] << 8 };
		b[2 + HDR + n] = 0;                                      /* paths end here */
		request(&q, b + 2 + HDR, n);
		if (c->fd >= 0) { memmove(b, b + all, c->n - all); c->n -= all; }
	}
}
static void all_clients(int type, int flags, const void *p, size_t n) { for (int i = 0; i < CLIENTS; i++) if (s_c[i].fd >= 0 && s_c[i].in) send_frame(&s_c[i], type, flags, 0, p, n); }

/* lx-core's "log": B path, L line, E result */
static void from_core(char *m, size_t n)
{
	if (*m == 'B') snprintf(s_app, sizeof s_app, "%.1000s", m + 1);
	else if (*m == 'L') { m[n] = '\n'; all_clients(LOG, F_APP, m + 1, n); }
	else if (*m == 'E') {
		char b[4096], w[32]; js_t j = { b, 0, sizeof b, false }; const char *why = strstr(m, " why ");
		jf(&j, "{\"ev\":\"app_exit\",\"path\":"); jstr(&j, s_app); jf(&j, ",\"leaked_allocs\":0,\"leaked_files\":0");
		jf(&j, ",\"forced\":%s", *word(m + 1, "forced", w, sizeof w) == '1' ? "true" : "false");
		jf(&j, ",\"code\":%d", atoi(word(m + 1, "exit", w, sizeof w)));
		static const char *k[] = { "signal", "oom", "frames", "ms" };
		for (int i = 0; i < 4; i++) jf(&j, ",\"%s\":%ld", k[i], atol(word(m + 1, k[i], w, sizeof w)));
		jf(&j, ",\"why\":"); jstr(&j, why ? why + 5 : ""); jf(&j, "}");
		*s_app = 0; all_clients(EVENT, 0, b, j.n);
	}
}

static void drain(void)
{
	static char m[8192]; static bool busy; ssize_t r = -1;
	if (busy || s_feed < 0) return;
	busy = true;
	while ((r = recv(s_feed, m, sizeof m - 2, MSG_DONTWAIT)) > 0) { m[r] = 0; from_core(m, r); }
	if (r == 0 || (errno != EAGAIN && errno != EINTR)) { close(s_feed); s_feed = -1; }
	busy = false;
}

static int load_pin(const char *path)
{
	FILE *f = fopen(path, "r"); char dir[512], *s;
	if (f) { bool good = fgets(s_pin, sizeof s_pin, f) && strspn(s_pin, "0123456789") >= 6; fclose(f); s_pin[6] = 0; if (good) return 0; }
	uint32_t v; do if (getrandom(&v, sizeof v, 0) != sizeof v) return -1; while (v >= 4294000000u);
	snprintf(s_pin, sizeof s_pin, "%06u", v % 1000000);
	snprintf(dir, sizeof dir, "%s", path); if ((s = strrchr(dir, '/')) && s != dir) { *s = 0; mkdir(dir, 0700); }
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0 || dprintf(fd, "%s\n", s_pin) != 7 || fsync(fd)) { say("%s: %s", path, strerror(errno)); if (fd >= 0) close(fd); return -1; }
	close(fd);
	return 0;
}
static int listen_on(const char *addr, int port)
{
	struct sockaddr_in6 a6 = { .sin6_family = AF_INET6, .sin6_port = htons(port), .sin6_addr = in6addr_any };
	struct sockaddr_in a4 = { .sin_family = AF_INET, .sin_port = htons(port) };
	bool v4 = addr && inet_pton(AF_INET, addr, &a4.sin_addr) == 1; int on = 1, off = 0;
	if (addr && !v4 && inet_pton(AF_INET6, addr, &a6.sin6_addr) != 1) { errno = EINVAL; return -1; }
	int fd = socket(v4 ? AF_INET : AF_INET6, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd < 0 && !addr) { v4 = true; fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); }      /* a kernel without IPv6 */
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on); if (!v4) setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof off);
	if (fd < 0 || (v4 ? bind(fd, (void *)&a4, sizeof a4) : bind(fd, (void *)&a6, sizeof a6)) || listen(fd, 4)) return -1;
	return fd;
}
static void welcome(int l)
{
	int fd = accept4(l, NULL, NULL, SOCK_CLOEXEC), i = 0, on = 1, idle = 5; struct timeval t = { 5, 0 };
	if (fd < 0) return;
	while (i < CLIENTS && s_c[i].fd >= 0) i++;
	if (i == CLIENTS || now_ms() < s_locked) { close(fd); return; }
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
	setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);           /* a PC that vanished is noticed after 20 s */
	setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle); setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &idle, sizeof idle);
	int cnt = 3; setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof cnt);
	s_c[i].fd = fd; s_c[i].since = now_ms();
}

int main(int argc, char **argv)
{
	const char *pin = "/data/devlink/pin", *addr = NULL; int port = 3234; int64_t retry = 0;
	for (int i = 1; i < argc; i++) {
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(argv[i], "--port") && v) { port = atoi(v); i++; }
		else if (!strcmp(argv[i], "--bind") && v) { addr = v; i++; }
		else if (!strcmp(argv[i], "--socket") && v) { s_sock = v; i++; }
		else if (!strcmp(argv[i], "--pin-file") && v) { pin = v; i++; }
		else { fprintf(stderr, "lx-devlink: unknown option %s\n", argv[i]); return 2; }
	}
	setvbuf(stderr, NULL, _IOLBF, 0); signal(SIGPIPE, SIG_IGN); umask(022);
	if (nice(10) == -1) {}                                          /* a deploy must not take time from the game */
	for (int i = 0; i < CLIENTS; i++) s_c[i].fd = -1;
	if (load_pin(pin)) return 1;
	int l = listen_on(addr, port);
	if (l < 0) { say("port %d: %s", port, strerror(errno)); return 1; }
	say("port %d, the PIN is in %s", port, pin);
	for (;;) {
		int64_t t = now_ms(), next = t + 60000;
		if (s_feed < 0 && t >= retry) {                             /* also after lx-core was restarted */
			feed_open();
			retry = t + 1000;
		}
		if (s_feed < 0) next = retry;
		for (int i = 0; i < TIMERS; i++) if (s_t[i].due) {
			if (s_t[i].due <= t) { char a[64]; s_t[i].due = 0; core(a, sizeof a, "%s", s_t[i].cmd); } else if (s_t[i].due < next) next = s_t[i].due;
		}
		for (int i = 0; i < CLIENTS; i++) if (s_c[i].fd >= 0 && !s_c[i].in) {
			if (t - s_c[i].since >= AUTH_MS) leave(&s_c[i], "no PIN in time"); else if (s_c[i].since + AUTH_MS < next) next = s_c[i].since + AUTH_MS;
		}
		struct pollfd p[2 + CLIENTS] = { { l, POLLIN, 0 }, { s_feed, POLLIN, 0 } };
		for (int i = 0; i < CLIENTS; i++) p[2 + i] = (struct pollfd){ s_c[i].fd, POLLIN, 0 };
		int ms = next - now_ms(); if (poll(p, 2 + CLIENTS, ms < 0 ? 0 : ms) < 0) { if (errno == EINTR) continue; return 1; }
		if (p[1].revents) drain();
		for (int i = 0; i < CLIENTS; i++) if (p[2 + i].revents && s_c[i].fd == p[2 + i].fd) incoming(&s_c[i]);
		if (p[0].revents) welcome(l);
	}
}
