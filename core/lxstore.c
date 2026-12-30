/* lx-store <card> <highest list number seen>: the Store's network side, for lx-core. A program of its own, run without
 * rights, only while somebody looks at the Store: it talks to the internet and writes apps to the card.
 * Descriptor 0: the socket to lx-core, lines both ways. 3: memory for the icons, SCAN_ICON squares in the order of the list. 4: store.conf.
 *   from lx-core: get <n>\t<installed .papp, or nothing>    stop    (closing the socket ends everything)
 *   to lx-core:   N text   K <list number>   A n\tid\tdir\tname\tversion\tcategory\tsize\tusable\tlicense\tsource\ttext   E (end of list)
 *                 I n (icon is there)   P percent   D (installed)   F why (not installed)   X why (no Store)
 * The list: "lx-store-1 <Ed25519 signature, base64>\n", then what is signed. Nothing of it is read before the signature is right.
 * docs/STORE.md describes it; sdk/tools/store.py makes it. */
#define _GNU_SOURCE
#define CURL_DISABLE_DEPRECATION                     /* CURLOPT_PROTOCOLS: also in the libcurl of older PCs */
#include "appfile.h"
#include "scan.h"
#include "store.h"
#include <curl/curl.h>
#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#if defined __aarch64__
#define ARCH "arm64"
#define MACHINE EM_AARCH64
#elif defined __x86_64__
#define ARCH "x86_64"
#define MACHINE EM_X86_64
#else
#define ARCH "arm"
#define MACHINE EM_ARM
#endif
#pragma GCC diagnostic ignored "-Wformat-truncation"     /* the card is /sd; names have their limits in parse() */
enum { LIST_MAX = 1 << 20, ICONS_MAX = 32 << 20, KEYS = 4, LINE = 600 };
#define APP_MAX (1024ll << 20)

typedef struct { char name[200]; long long size; unsigned char sha[32]; } file_t;
typedef struct { char id[32], dir[40], name[40], version[16], cat[16], license[60], source[200], text[240]; bool usable; long icon_at, icon_n; file_t f; } item_t;
static item_t s_a[STORE_MAX]; static int s_n; static long long s_serial;
static char s_url[300], s_ca[200], s_offers[200]; static unsigned char s_key[KEYS][32]; static int s_keys;
static const char *s_sd; static file_t s_pack; static char *s_icons;
static CURL *s_c;

/* -- lx-core -- */
static char s_in[1024]; static size_t s_in_n; static bool s_stop;
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
	char b[1400]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b - 1, fmt, ap); va_end(ap);
	if (n > (int)sizeof b - 2) n = sizeof b - 2;
	b[n++] = '\n';
	for (int k = 0; k < n;) { ssize_t r = send(0, b + k, n - k, MSG_NOSIGNAL); if (r <= 0) _exit(0); k += r; }
}
static void scrap(void);
static void hear(int ms)                             /* what lx-core says goes to s_in; "stop" counts at once */
{
	struct pollfd p = { 0, POLLIN, 0 }; char *e;
	if (poll(&p, 1, ms) <= 0) return;
	ssize_t r = recv(0, s_in + s_in_n, sizeof s_in - 1 - s_in_n, MSG_DONTWAIT);
	if (r == 0) { scrap(); _exit(0); }
	if (r < 0) return;
	s_in_n += r; s_in[s_in_n] = 0;
	if ((e = strstr(s_in, "stop\n"))) { s_stop = true; memmove(e, e + 5, strlen(e + 5) + 1); s_in_n -= 5; }
	if (s_in_n == sizeof s_in - 1) s_in_n = 0;
}

/* -- downloads -- */
typedef struct { char *mem; size_t max; int fd; long long n, size; EVP_MD_CTX *md; int percent; bool full, big; } sink_t;
static size_t on_data(char *d, size_t one, size_t n, void *arg)
{
	sink_t *s = arg; (void)one;
	if (s->n + (long long)n > (long long)s->max) { s->big = true; return 0; }
	if (s->mem) memcpy(s->mem + s->n, d, n);
	else for (size_t k = 0; k < n;) { ssize_t r = write(s->fd, d + k, n - k); if (r <= 0) { s->full = errno == ENOSPC; return 0; } k += r; }
	if (s->md) EVP_DigestUpdate(s->md, d, n);
	s->n += n;
	int p = s->size && !s->mem ? s->n * 100 / s->size : -1; if (p > s->percent) say("P %d", s->percent = p);
	return n;
}
static int on_time(void *a, curl_off_t b, curl_off_t c, curl_off_t d, curl_off_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; hear(0); return s_stop; }
static const char *get(const char *name, sink_t *s)          /* NULL = all of it came. name: beside the list, or an address of its own */
{
	char u[600]; long code = 0; static char why[160]; bool plain = !strncmp(s_url, "http://", 7);      /* only a list for tests comes without TLS */
	if (strstr(name, "://")) snprintf(u, sizeof u, "%s", name); else snprintf(u, sizeof u, "%.*s%s", (int)(strrchr(s_url, '/') + 1 - s_url), s_url, name);
	long proto = plain ? CURLPROTO_HTTP | CURLPROTO_HTTPS : CURLPROTO_HTTPS;
	curl_easy_reset(s_c);                              /* keeps the connection */
	int bad = curl_easy_setopt(s_c, CURLOPT_URL, u) | curl_easy_setopt(s_c, CURLOPT_PROTOCOLS, proto) | curl_easy_setopt(s_c, CURLOPT_REDIR_PROTOCOLS, proto)
		| curl_easy_setopt(s_c, CURLOPT_FOLLOWLOCATION, 1L) | curl_easy_setopt(s_c, CURLOPT_MAXREDIRS, 5L) | curl_easy_setopt(s_c, CURLOPT_FAILONERROR, 1L)
		| curl_easy_setopt(s_c, CURLOPT_SSL_VERIFYPEER, 1L) | curl_easy_setopt(s_c, CURLOPT_SSL_VERIFYHOST, 2L) | curl_easy_setopt(s_c, CURLOPT_NOSIGNAL, 1L)
		| curl_easy_setopt(s_c, CURLOPT_CONNECTTIMEOUT, 15L) | curl_easy_setopt(s_c, CURLOPT_LOW_SPEED_LIMIT, 100L) | curl_easy_setopt(s_c, CURLOPT_LOW_SPEED_TIME, 15L)
		| curl_easy_setopt(s_c, CURLOPT_USERAGENT, "sbc-launcher") | curl_easy_setopt(s_c, CURLOPT_WRITEFUNCTION, on_data) | curl_easy_setopt(s_c, CURLOPT_WRITEDATA, s)
		| curl_easy_setopt(s_c, CURLOPT_NOPROGRESS, 0L) | curl_easy_setopt(s_c, CURLOPT_XFERINFOFUNCTION, on_time);
	if (*s_ca) bad |= curl_easy_setopt(s_c, CURLOPT_CAINFO, s_ca);
	if (bad) return "This libcurl is too old.";
	CURLcode r = curl_easy_perform(s_c); curl_easy_getinfo(s_c, CURLINFO_RESPONSE_CODE, &code);
	if (!r) return NULL;
	fprintf(stderr, "lx-store: %s: curl %d, %s (%ld)\n", u, (int)r, curl_easy_strerror(r), code);
	if (r == CURLE_ABORTED_BY_CALLBACK) return "Stopped.";
	if (r == CURLE_WRITE_ERROR) return s->full ? "The card is full." : s->big ? "The file is larger than the Store said." : "The card cannot be written to.";
	if (r == CURLE_COULDNT_RESOLVE_HOST || r == CURLE_COULDNT_CONNECT) return "The Store cannot be reached. Is the board connected to the internet?";
	if (r == CURLE_PEER_FAILED_VERIFICATION || r == CURLE_SSL_CACERT_BADFILE) return "The connection is not safe: the server could not prove who it is.";
	if (r == CURLE_HTTP_RETURNED_ERROR) { snprintf(why, sizeof why, "The Store does not have this file at the moment (error %ld). Try again later.", code); return why; }
	if (r == CURLE_OPERATION_TIMEDOUT || r == CURLE_PARTIAL_FILE || r == CURLE_RECV_ERROR || r == CURLE_GOT_NOTHING) return "The connection was lost.";
	snprintf(why, sizeof why, "The download failed: %.100s.", curl_easy_strerror(r)); return why;
}
static const char *get_checked(const file_t *f, sink_t *s)   /* and it is what the signed list promised */
{
	unsigned char sha[EVP_MAX_MD_SIZE]; s->size = f->size; s->max = f->size; s->md = EVP_MD_CTX_new(); EVP_DigestInit_ex(s->md, EVP_sha256(), NULL);
	const char *e = get(f->name, s); EVP_DigestFinal_ex(s->md, sha, NULL); EVP_MD_CTX_free(s->md);
	return e ? e : s->n != f->size || memcmp(sha, f->sha, 32) ? "The download is damaged. Nothing was changed. Try again later." : NULL;
}

/* -- the list -- */
static bool name_ok(const char *t, size_t max)       /* safe as a file name */
{
	size_t n = strlen(t); return n && n < max && *t != '.' && *t != '-' && t[n - 1] != '.' && strspn(t, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == n;
}
static bool file(const char *v, file_t *f)           /* name size sha256 */
{
	char h[65]; int at = 0; if (sscanf(v, "%199s %lld %64[0-9a-f]%n", f->name, &f->size, h, &at) != 3 || v[at] || strlen(h) != 64 || f->size <= 0 || f->size > APP_MAX) return false;
	for (int i = 0; i < 32; i++) sscanf(h + i * 2, "%2hhx", &f->sha[i]);
	return name_ok(f->name, sizeof f->name) || !strncmp(f->name, "https://", 8);
}
static bool offered(const char *needs)               /* "UI6 GPU1": all there, at least in this version? */
{
	char n[16], h[16]; int v, w, k, j; bool ok = true;
	for (; ok && sscanf(needs, " %15[A-Z]%d%n", n, &v, &k) == 2; needs += k) { ok = false; for (const char *o = s_offers; sscanf(o, " %15[A-Z]%d%n", h, &w, &j) == 2; o += j) ok |= !strcmp(n, h) && w >= v; }
	return ok && !needs[strspn(needs, " ")];
}
static void copy(char *to, size_t n, const char *t) { snprintf(to, n, "%s", t); for (char *p = to; *p; p++) if ((unsigned char)*p < 32) *p = ' '; }
#define COPY(to) copy(to, sizeof to, v)
static bool parse(char *b)
{
	item_t *a = NULL; char *l, *v;
	while ((l = strsep(&b, "\n"))) {
		if (!*l) continue;
		v = strchr(l, ' '); if (v) *v++ = 0; else v = "";
		if (!strcmp(l, "serial")) s_serial = atoll(v);
		else if (!strcmp(l, "icons")) { if (!file(v, &s_pack) || s_pack.size > ICONS_MAX) return false; }
		else if (!strcmp(l, "app")) {
			if (a && !a->f.size) s_n--;                     /* the one before: nothing for this processor */
			if (s_n == STORE_MAX) break;
			memset(a = &s_a[s_n++], 0, sizeof *a); a->usable = true;
			if (!name_ok(v, sizeof a->id)) return false;
			COPY(a->id); COPY(a->name);
		}
		else if (!a) continue;                           /* words from a later time are passed over */
		else if (!strcmp(l, "dir")) { if (!name_ok(v, sizeof a->dir)) return false; COPY(a->dir); }
		else if (!strcmp(l, "name")) COPY(a->name);
		else if (!strcmp(l, "version")) COPY(a->version);
		else if (!strcmp(l, "category")) COPY(a->cat);
		else if (!strcmp(l, "license")) COPY(a->license);
		else if (!strcmp(l, "source")) COPY(a->source);
		else if (!strcmp(l, "text")) COPY(a->text);
		else if (!strcmp(l, "needs")) a->usable = offered(v);
		else if (!strcmp(l, "icon")) { if (sscanf(v, "%ld %ld", &a->icon_at, &a->icon_n) != 2 || a->icon_at < 0 || a->icon_n < 0 || a->icon_n > s_pack.size || a->icon_at > s_pack.size - a->icon_n) return false; }
		else if (!strcmp(l, ARCH)) { if (!file(v, &a->f)) return false; }
	}
	if (a && !a->f.size) s_n--;
	for (int i = 0; i < s_n; i++) if (!*s_a[i].dir) return false;
	return s_serial > 0;
}
static bool signed_right(const unsigned char *sig, const char *t, size_t n)
{
	bool ok = false;
	for (int i = 0; i < s_keys && !ok; i++) {
		EVP_PKEY *k = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, s_key[i], 32); EVP_MD_CTX *c = EVP_MD_CTX_new();
		ok = k && c && EVP_DigestVerifyInit(c, NULL, NULL, NULL, k) == 1 && EVP_DigestVerify(c, sig, 64, (const unsigned char *)t, n) == 1;
		EVP_MD_CTX_free(c); EVP_PKEY_free(k);
	}
	return ok;
}
static const char *list(long long seen)
{
	static char b[LIST_MAX + 1]; unsigned char sig[72]; sink_t s = { .mem = b, .max = LIST_MAX }; const char *e = get(strrchr(s_url, '/') + 1, &s), head[] = "lx-store-1 ";
	if (e) return e;
	b[s.n] = 0; char *t = strchr(b, '\n'); size_t h = sizeof head - 1;
	if (!t || strncmp(b, head, h) || t - b != (long)h + 88 || EVP_DecodeBlock(sig, (unsigned char *)b + h, 88) != 66) return "What came is not the Store's list. Does the network ask for a sign-in first?";
	t++; size_t n = b + s.n - t;
	if (!signed_right(sig, t, n)) return "The Store's list is not signed by its owner. Nothing was read.";
	if (strlen(t) != n || !parse(t)) { s_n = 0; return "The Store's list cannot be read. A newer launcher may be needed."; }
	if (s_serial < seen) { s_n = 0; return "The Store sent an older list than before. Try again later."; }
	return NULL;
}
static bool config(void)
{
	char l[LINE], w[16], v[LINE]; FILE *f = fdopen(4, "r"); unsigned char k[36];
	while (f && fgets(l, sizeof l, f)) {
		if (sscanf(l, " %15[a-z] %599[^\r\n]", w, v) != 2) continue;
		if (!strcmp(w, "url")) snprintf(s_url, sizeof s_url, "%.299s", v);
		else if (!strcmp(w, "ca")) snprintf(s_ca, sizeof s_ca, "%.199s", v);
		else if (!strcmp(w, "offers")) snprintf(s_offers, sizeof s_offers, "%.199s", v);
		else if (!strcmp(w, "key") && strlen(v) == 44 && s_keys < KEYS && EVP_DecodeBlock(k, (unsigned char *)v, 44) == 33) memcpy(s_key[s_keys++], k, 32);
	}
	if (f) fclose(f);
	return (!strncmp(s_url, "https://", 8) || !strncmp(s_url, "http://", 7)) && strrchr(s_url, '/')[1];
}
static void icons(uint32_t *px)
{
	if (!s_pack.size || !(s_icons = malloc(s_pack.size))) return;
	sink_t s = { .mem = s_icons }; const char *e = get_checked(&s_pack, &s);
	if (e) { free(s_icons); s_icons = NULL; return; }     /* the list is of use without them */
	for (int i = 0; i < s_n; i++) if (s_a[i].icon_n && icon_read(s_icons + s_a[i].icon_at, s_a[i].icon_n, px + i * SCAN_ICON * SCAN_ICON)) say("I %d", i);
}

/* -- installing: everything is made ready in <card>/apps/.store, then moved to its place in one step -- */
static char s_tmp[300];
static void scrap(void)
{
	static const char *const n[] = { "app", "icon.png" }; char p[320];
	if (*s_tmp) { for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s/%s", s_tmp, n[i]); unlink(p); } rmdir(s_tmp); }
}
static bool settle(int fd) { bool ok = !fsync(fd); return !close(fd) && ok; }
static void dir_sync(const char *d) { int fd = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (fd >= 0) settle(fd); }
static bool holds(const char *dir, bool dirs)              /* is there an app in it, or (dirs) another directory? */
{
	DIR *d = opendir(dir); struct dirent *e; bool yes = false;
	while (d && (e = readdir(d))) { size_t n = strlen(e->d_name); yes |= *e->d_name != '.' && ((n > 5 && !strcasecmp(e->d_name + n - 5, ".papp")) || (dirs && e->d_type == DT_DIR)); }
	if (d) closedir(d);
	return yes || (!d && dirs);
}
static const char *home_of(const item_t *a)               /* the folder of the home screen for a new app: by its id, as on the P4, else by its category; NULL = the main page */
{
	const char *id = a->id; static const char *const cat[][2] = { { "games", "Games" }, { "emulators", "Emulators" }, { "education", "Education" } };
	static const struct { const char *id, *folder; } k[] = { { "emu.", "Emulators" }, { "game.", "Games" }, { "edu.", "Education" }, { "tool.files", "Tools" } };
	for (unsigned i = 0; i < sizeof k / sizeof *k; i++) { size_t n = strlen(k[i].id); if (!strncmp(id, k[i].id, k[i].id[n - 1] == '.' ? n : n + 1)) return k[i].folder; }
	for (unsigned i = 0; i < sizeof cat / sizeof *cat; i++) if (!strcmp(a->cat, cat[i][0])) return cat[i][1];
	return NULL;
}
static const char *install(const item_t *a, const char *have)
{
	static char why[160]; char dir[300], to[340], p[320], q[360]; struct statvfs v; struct stat st; papp_manifest_t m; Elf64_Ehdr h; bool fresh, pic = false;
	snprintf(p, sizeof p, "%s/apps", s_sd); mkdir(p, 0777); snprintf(s_tmp, sizeof s_tmp, "%s/.store", p);
	const char *in = home_of(a); char fold[300]; struct stat fs; snprintf(fold, sizeof fold, "%s/%s", p, in ? in : "");
	if (in && !*have) { snprintf(q, sizeof q, "%s/%s", p, a->dir); if (!lstat(q, &fs)) in = NULL; else if (!lstat(fold, &fs) && (!S_ISDIR(fs.st_mode) || holds(fold, false))) in = NULL; }
	if (*have) snprintf(to, sizeof to, "%s", have); else snprintf(to, sizeof to, "%s/%s/%s.papp", in ? fold : p, a->dir, a->dir);
	snprintf(dir, sizeof dir, "%.*s", (int)(strrchr(to, '/') - to), to); fresh = lstat(dir, &st);
	if (!fresh && !*have) {                            /* whose is it? */
		if (holds(dir, true)) { snprintf(why, sizeof why, "The card has something else in apps/%s. Move or remove it first.", a->dir); return why; }
	}
	if (!statvfs(p, &v) && (long long)(v.f_bavail * v.f_frsize) < a->f.size + (1 << 20)) { snprintf(why, sizeof why, "There is not enough room on the card: %lld MB are needed.", a->f.size / 1000000 + 2); return why; }
	scrap();
	if (mkdir(s_tmp, 0777) && errno != EEXIST) return "The card cannot be written to.";
	snprintf(p, sizeof p, "%s/app", s_tmp); sink_t s = { .fd = open(p, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0666), .percent = -1 };
	if (s.fd < 0) return "The card cannot be written to.";
	const char *e = get_checked(&a->f, &s); bool kept = settle(s.fd);
	if (e) return e;
	if (!kept) return "The card cannot be written to.";
	/* read again from the card: the file is what the list says it is */
	int fd = open(p, O_RDONLY | O_CLOEXEC); bool elf = fd >= 0 && pread(fd, &h, sizeof h, 0) == sizeof h && !memcmp(h.e_ident, ELFMAG, SELFMAG) && h.e_machine == MACHINE; if (fd >= 0) close(fd);
	if (!elf || !app_manifest(p, &m) || strncmp(m.id, a->id, sizeof m.id) || strncmp(m.version, a->version, sizeof m.version)) return "The Store has the wrong file for this app. Nothing was changed.";
	if (s_icons && a->icon_n) {
		snprintf(q, sizeof q, "%s/icon.png", s_tmp); fd = open(q, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
		pic = fd >= 0 && write(fd, s_icons + a->icon_at, a->icon_n) == a->icon_n; if (fd >= 0) pic &= settle(fd);
		if (!pic) unlink(q);
	}
	if (s_stop) return "Stopped.";
	if (fresh) {                                       /* the whole directory appears at once: never half an app */
		snprintf(q, sizeof q, "%s/%s", s_tmp, strrchr(to, '/') + 1);
		if (in && !*have) mkdir(fold, 0777);         /* only now: a download that was stopped leaves nothing */
		if (rename(p, q) || rename(s_tmp, dir)) { unlink(q); return "The app could not be put in its place on the card."; }
	} else {
		if (pic) { snprintf(q, sizeof q, "%s/icon.png", s_tmp); char r[340]; snprintf(r, sizeof r, "%s/icon.png", dir); if (rename(q, r)) unlink(q); }
		if (rename(p, to)) return "The app could not be put in its place on the card.";
		dir_sync(dir);
	}
	snprintf(p, sizeof p, "%s/apps", s_sd); dir_sync(p);
	return NULL;
}

int main(int argc, char **argv)
{
	if (argc != 3) return 2;
	s_sd = argv[1]; umask(0);
	uint32_t *px = mmap(NULL, STORE_ICONS, PROT_READ | PROT_WRITE, MAP_SHARED, 3, 0);
	if (px == MAP_FAILED || curl_global_init(CURL_GLOBAL_DEFAULT) || !(s_c = curl_easy_init())) return 1;
	const char *e = !config() ? "This image has no Store address." : !s_keys ? "The Store is not open yet." : NULL;
	for (int i = 0; !e && time(NULL) < 1735689600; i++) {     /* 2025: a certificate cannot be checked without the time */
		if (!i) say("N Waiting for the time from the internet");
		if (i == 150) e = "The clock is not set: the board has not reached the internet.";
		hear(200);
	}
	if (!e) { say("N Reading the Store"); e = list(atoll(argv[2])); }
	if (e) { say("X %s", e); for (;;) hear(-1); }
	say("K %lld", s_serial);
	for (int i = 0; i < s_n; i++) { const item_t *a = &s_a[i]; say("A %d\t%s\t%s\t%s\t%s\t%s\t%lld\t%d\t%s\t%s\t%s", i, a->id, a->dir, a->name, a->version, a->cat, a->f.size, a->usable, a->license, a->source, a->text); }
	say("E"); icons(px);
	for (;;) {
		char *l = s_in, *end = strchr(s_in, '\n'), have[300] = ""; int i = -1;
		if (!end) { s_stop = false; hear(-1); continue; }
		*end = 0; sscanf(l, "get %d\t%299[^\n]", &i, have);
		s_in_n -= end + 1 - s_in; memmove(s_in, end + 1, s_in_n + 1);
		if (i < 0 || i >= s_n) continue;
		s_stop = false; e = s_a[i].usable ? install(&s_a[i], have) : "It needs a newer launcher."; scrap();
		if (e) say("F %s", e); else say("D");
	}
}
