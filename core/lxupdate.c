/* lx-update: puts a new system into the unused one of two places on the card, while the board runs. docs/UPDATE.md
 *   lx-update status | trying | good | back                  trying: exit code 0 while a new system has to prove itself; back: the other system again
 *   lx-update last | user                                    where the firmware chooses the system (lxtryboot.h): the last step before a restart; the user's changed settings for the firmware
 *   lx-update check                                          is there a newer one?
 *   lx-update install [--unsigned <folder>] [--boot <boot.scr>]
 * To lx-core, lines: V version\tsomething to say   N (nothing newer)   O version\ttext   P percent   D (restart now)   F why
 * It never writes to the system that runs, to the settings or to /sd. What it writes is read back from the card and compared
 * before the boot script is told of it. Root; only the download is a process of its own without rights. */
#define _GNU_SOURCE
#define CURL_DISABLE_DEPRECATION
#include <curl/curl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <openssl/evp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>
#include "lxtryboot.h"
#define FLUSH _IO(0x12, 97)                                  /* BLKFLSBUF; linux/fs.h and sys/mount.h do not go together */

/* The card, in sectors. Partitions 1 to 4 are as os/README.md says; 5 to 7 go between "data" and "sd". */
enum { SEC = 512, REC = 0x7000, REC_COPY = 0x7008, FREE = 1802240, SD = 4194304, KEYS = 4, LIST_MAX = 64 << 10, BUF = 1 << 20 };
static const struct { int n; long start, size; const char *name; } k_part[3] = { { 5, FREE, 131072, "kernel_a" }, { 6, FREE + 131072, 1048576, "system_b" }, { 7, FREE + 131072 + 1048576, 131072, "kernel_b" } };
/* Where the firmware lies in a GPT's place (a733) there is an MBR with four partitions, and 2 holds both systems. Sectors from its start, as in os/board/a733/genimage.cfg. */
enum { ENV = 2359296, ENV_COPY = ENV + 8, AREA = 2361344 }; static const long k_in[2][2] = { { 0, 1048576 }, { 1179648, 2228224 } };      /* [b][kernel] */
typedef struct { char name[200]; long long size; unsigned char sha[32]; } file_t;
typedef struct { char slot, next; int left; unsigned id; } rec_t;   /* next: being tried, 0 = none; id: of the try, where the firmware counts */
static char s_disk[64], s_card[32], s_run, s_url[300], s_board[32], s_ca[200], *s_text; static unsigned char s_key[KEYS][32]; static int s_keys;
static bool s_mbr; static long s_area;                            /* the second kind of card */
static bool s_try; static int s_left = 1; static char s_flag[64] = "/dev/vcio";      /* the third kind: a GPT, and the firmware chooses and tries, once. The profile says so */
static const char *s_dir;                                         /* --unsigned: the files are here */
static char s_version[40] = "unknown"; static long long s_serial;
static struct { char board[32], version[40], text[300]; long long serial; file_t root, kernel; } s_new;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); putchar('\n'); fflush(stdout); }
static void fail(const char *fmt, ...) __attribute__((format(printf, 1, 2), noreturn));
static void fail(const char *fmt, ...) { va_list ap; va_start(ap, fmt); printf("F "); vprintf(fmt, ap); va_end(ap); putchar('\n'); fflush(stdout); exit(1); }

/* -- the card -- */
static long sysnum(int part, const char *what)
{
	char p[160], t[32] = ""; snprintf(p, sizeof p, part ? "/sys/class/block/%.30sp%d/%s" : "/sys/class/block/%.30s%.0d/%s", s_card, part, what);
	FILE *f = fopen(p, "r"); if (!f) return -1;
	char *r = fgets(t, sizeof t, f); fclose(f); return r ? atol(t) : -1;
}
static void find_card(void)                                      /* the one that / is on, and which system this is */
{
	struct stat st; char l[64], b[256], *e; if (stat("/", &st)) fail("no root");
	snprintf(l, sizeof l, "/sys/dev/block/%u:%u", major(st.st_dev), minor(st.st_dev));
	ssize_t n = readlink(l, b, sizeof b - 1); b[n > 0 ? n : 0] = 0; e = strrchr(b, '/'); bool in2 = e && !strncmp(e, "/dm-", 4);
	if (in2) {                                                    /* system b inside partition 2: the partition is what it is made of */
		char d[320]; snprintf(d, sizeof d, "%s/slaves", l); DIR *o = opendir(d); struct dirent *x; *b = 0; while (o && (x = readdir(o))) if (*x->d_name != '.') snprintf(b, sizeof b, "/%.60s", x->d_name);
		if (o) closedir(o);
		e = strrchr(b, '/');
	}
	if (!e || strlen(e + 1) > 30 || (e = strrchr(b, 'p')) == NULL || (strcmp(e, "p2") && strcmp(e, "p6"))) fail("This system was not started from a card with two places for a system.");
	s_run = e[1] == '2' && !in2 ? 'a' : 'b'; *e = 0; snprintf(s_card, sizeof s_card, "%.30s", strrchr(b, '/') + 1); snprintf(s_disk, sizeof s_disk, "/dev/%s", s_card);
}
static void rec_word(const char *p, rec_t *r, bool *ok)
{
	if (!strncmp(p, "lx_slot=", 8)) { r->slot = p[8]; *ok = p[8] == 'a' || p[8] == 'b'; } else if (!strncmp(p, "lx_try=", 7)) r->next = strcmp(p + 7, "none") ? p[7] : 0;
	else if (!strncmp(p, "lx_left=", 8)) r->left = atoi(p + 8); else if (!strncmp(p, "lx_id=", 6)) r->id = (unsigned)strtoul(p + 6, NULL, 10);
}
#define GRUB "# GRUB Environment Block\n"
static uint32_t crc(const unsigned char *d, size_t n) { uint32_t c = ~0u; while (n--) { c ^= *d++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return ~c; }
static void rec_make(unsigned char b[SEC], char slot, char next, int left, unsigned id)      /* as U-Boot's "env import -c" reads it */
{
	char t[8] = "none"; if (next) { t[0] = next; t[1] = 0; }
	if (s_mbr) { char x[200]; int n = snprintf(x, sizeof x, GRUB "lx_slot=%c\nlx_try=%s\nlx_left=%d\nlx_id=%u\n", slot, t, left, id); memset(b, '#', SEC); memcpy(b, x, n); return; }
	memset(b, 0, SEC); char *p = (char *)b + 4; p += sprintf(p, "lx_slot=%c", slot) + 1; p += sprintf(p, "lx_try=%s", t) + 1; sprintf(p, "lx_left=%d", left);
	uint32_t c = crc(b + 4, SEC - 4); for (int i = 0; i < 4; i++) b[i] = c >> 8 * i;
}
static bool rec_from(const unsigned char b[SEC], rec_t *r)
{
	bool ok = false;
	if (s_mbr) {
		char x[SEC + 1], *at = x; memcpy(x, b, SEC); x[SEC] = 0; if (strncmp(x, GRUB, sizeof GRUB - 1)) return false;
		*r = (rec_t){ .slot = 'a' }; for (char *p; (p = strsep(&at, "\n"));) rec_word(p, r, &ok);
		return ok;
	}
	uint32_t c = crc(b + 4, SEC - 4); for (int i = 0; i < 4; i++) if (b[i] != (c >> 8 * i & 255)) return false;
	*r = (rec_t){ .slot = 'a' };
	for (const char *p = (const char *)b + 4; p < (const char *)b + SEC && *p; p += strlen(p) + 1) {
		rec_word(p, r, &ok);
	}
	return ok;
}
static int disk_open(int how) { int fd = open(s_disk, how | O_CLOEXEC); if (fd < 0) fail("%s: %s", s_disk, strerror(errno)); return fd; }
static bool gpt(void) { unsigned char b[SEC]; int fd = disk_open(O_RDONLY); bool y = pread(fd, b, SEC, SEC) == SEC && !memcmp(b, "EFI PART", 8); close(fd); return y; }      /* the slot record's sectors belong to the firmware on other cards */
static bool two_places(void) { return s_mbr || gpt(); }
static void kind(void) { s_area = sysnum(2, "start"); s_mbr = !gpt() && sysnum(2, "size") == AREA && s_area > 0; }
/* Their UEFI does not write to the card. So os/board/a733/count, which GRUB starts, counts in two UEFI variables; here they are only read. */
static bool uefi(const char *name, void *v, size_t n)
{
	static const char dir[] = "/sys/firmware/efi/efivars"; char p[160]; unsigned char b[64]; snprintf(p, sizeof p, "%s/%s-5bc1a733-1c0e-4a7b-9d21-6c782d747279", dir, name);
	int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0 && !mount("efivarfs", dir, "efivarfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL)) fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return false;
	ssize_t r = read(fd, b, sizeof b); close(fd); if (r != (ssize_t)n + 4) return false;      /* four bytes of attributes first */
	memcpy(v, b + 4, n); return true;
}
static int tried(unsigned id) { uint32_t t[2]; return uefi("LxTry", t, sizeof t) && t[0] == id ? t[1] > 3 ? 3 : (int)t[1] : 0; }
static int keeps(void) { unsigned char k; return uefi("LxKeeps", &k, 1) ? k : 0; }      /* 2: what is written there outlives a restart; 1: found out at the next start */
static rec_t rec_read(void)
{
	unsigned char b[SEC]; rec_t r = { .slot = 'a' }; if (!two_places()) return r; long at = s_mbr ? s_area + ENV : REC, copy = s_mbr ? s_area + ENV_COPY : REC_COPY; int fd = disk_open(O_RDONLY); ioctl(fd, FLUSH, 0);
	if (pread(fd, b, SEC, (off_t)at * SEC) != SEC || !rec_from(b, &r)) { if (pread(fd, b, SEC, (off_t)copy * SEC) != SEC || !rec_from(b, &r)) r = (rec_t){ .slot = 'a' }; }
	close(fd); if (s_mbr && r.next) r.left = 3 - tried(r.id);
	return r;
}
static void rec_write(char slot, char next)          /* the copy and what comes after a try first; the record itself last, one sector */
{
	if (!two_places()) fail("This card has one place for a system.");
	unsigned char b[SEC], c[SEC]; int fd = disk_open(O_RDWR | O_DSYNC); long at[5] = { REC_COPY, REC + 3, REC + 2, REC + 1, REC }; static const int left[5] = { 3, 0, 1, 2, 3 };
	unsigned id = 0; if (s_mbr) { at[0] = s_area + ENV_COPY; at[4] = s_area + ENV; if (next) { while (getrandom(&id, sizeof id, 0) != sizeof id || !id) ; } }      /* counted elsewhere */
	for (int i = 0; i < 5; i += s_mbr || s_try ? 4 : 1) { rec_make(b, slot, next, !next ? 0 : s_try ? s_left : left[i], id); if (pwrite(fd, b, SEC, (off_t)at[i] * SEC) != SEC || fsync(fd)) fail("The card cannot be written to: %s", strerror(errno)); }
	ioctl(fd, FLUSH, 0); if (pread(fd, c, SEC, (off_t)at[4] * SEC) != SEC || memcmp(b, c, SEC)) fail("The card does not keep what is written to it.");
	close(fd);
}
/* -- the third kind of card: lxtryboot.h -- */
static void sector(off_t at, const char b[SEC])                   /* written, and read back from the card */
{
	char c[SEC]; int fd = disk_open(O_RDWR | O_DSYNC); if (at <= 0 || pwrite(fd, b, SEC, at) != SEC || fsync(fd)) fail("The card cannot be written to: %s", strerror(errno));
	ioctl(fd, FLUSH, 0); if (pread(fd, c, SEC, at) != SEC || memcmp(b, c, SEC)) fail("The card does not keep what is written to it.");
	close(fd);
}
static off_t fat_file(int part, const char *name, char b[SEC], uint32_t *size)      /* its first sector -> b */
{
	long s = sysnum(part, "start"); int fd = disk_open(O_RDONLY); ioctl(fd, FLUSH, 0); off_t at = s > 0 ? tb_find(fd, (off_t)s * SEC, name, size) : -1;
	if (at > 0 && pread(fd, b, SEC, at) != SEC) at = -1;
	close(fd); return at;
}
static bool auto_there(tb_auto_t *a, off_t *at) { char b[SEC]; uint32_t n = 0; *at = fat_file(1, "AUTOBOOTTXT", b, &n); return *at > 0 && n >= TB_LEN && tb_read(b, n, a); }
static tb_auto_t auto_read(off_t *at) { tb_auto_t a; if (!auto_there(&a, at)) fail("autoboot.txt on partition 1 is not the one of this system. Put the new one on the card with a PC. Apps and games stay."); return a; }
static int kernel_of(char slot, const tb_auto_t *a) { return slot == 'b' ? 7 : a->a; }
static void auto_write(char slot, char once, bool fresh)          /* fresh: "once" was written a moment ago, to a place of its own */
{
	off_t at; char b[SEC]; tb_auto_t a = auto_read(&at); if (fresh && once == 'a') a.a = 5;
	a.normal = kernel_of(slot, &a); a.once = kernel_of(once, &a); tb_make(b, a); sector(at, b);
}
static void user_copy(int part)                                   /* user.txt of partition 1 -> the one beside this kernel. The firmware reads only that */
{
	char b[SEC], c[SEC], t[SEC], u[2 * SEC]; uint32_t n = 0, m = 0; off_t from = fat_file(1, "USER    TXT", b, &n), to = fat_file(part, "USER    TXT", c, &m); if (to < 0 || m != TB_LEN) return;
	int fd = disk_open(O_RDONLY); bool all = from < 0 || (n <= sizeof u && pread(fd, u, sizeof u, from) == (ssize_t)sizeof u); close(fd);      /* two sectors: a cluster has four or more */
	if (!all) { memcpy(u, b, SEC); n = SEC; while (n && u[n - 1] != '\n') n--; }
	if (!tb_user(t, u, from < 0 ? 0 : n) || !all) say("user.txt is longer than %d characters: the rest is left out", TB_LEN);
	if (memcmp(t, c, TB_LEN)) { sector(to, t); say("user.txt has changed: it counts from the next start on"); }
}
static void slot_files(char slot)                                 /* a kernel's partition, just written: which system it goes on with, and the user's settings */
{
	static const char *const name[] = { "CMDLINE TXT", "SHELL   TXT" }; char b[SEC]; uint32_t n; int part = slot == 'b' ? 7 : 5;
	for (int i = 0; i < 2; i++) { off_t at = fat_file(part, name[i], b, &n); if (at < 0 || !tb_cmdline(b, slot)) fail("This update does not know that there are two systems on the card. The running system was not changed."); sector(at, b); }
	user_copy(part);
}
static bool ask_once(void)                                        /* tells the firmware: the next start is a try. It forgets that after one start, and without power */
{
	if (!strcmp(s_flag, "none")) return true;                     /* a test in an emulator */
	uint32_t m[7] = { sizeof m, 0, 0x00038064, 4, 0, 1, 0 };      /* RPI_FIRMWARE_SET_REBOOT_FLAGS, as the kernel does it for reboot("0 tryboot") */
	int fd = open(s_flag, O_RDWR | O_CLOEXEC); bool ok = fd >= 0 && ioctl(fd, _IOWR(100, 0, char *), m) >= 0 && m[1] == 0x80000000u; if (fd >= 0) close(fd);
	return ok;
}
static bool part_right(int i) { return sysnum(k_part[i].n, "start") == k_part[i].start && sysnum(k_part[i].n, "size") == k_part[i].size; }
static void parts(void)                                           /* makes 5 to 7 the first time */
{
	if (s_mbr) return;
	if (part_right(0) && part_right(1) && part_right(2)) return;
	for (int i = 5; i < 16; i++) if (sysnum(i, "start") >= 0) fail("The card has a partition %d that is not ours. Nothing was changed.", i);
	if (sysnum(3, "start") + sysnum(3, "size") != FREE || sysnum(4, "start") != SD) fail("The card is not divided as expected. Nothing was changed.");
	char c[400]; int fd = -1, w; size_t at = 0; snprintf(c, sizeof c, "sfdisk -d %s > /data/partitions-before-update.txt && sync && sfdisk --no-reread --no-tell-kernel --force --append %s > /dev/null", s_disk, s_disk);
	FILE *p = popen(c, "w"); if (!p) fail("sfdisk cannot be started.");
	for (int i = 0; i < 3; i++) fprintf(p, "start=%ld, size=%ld, type=%s, name=%s\n", k_part[i].start, k_part[i].size, s_try && i != 1 ? "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, attrs=\"GUID:63\"" : "0FC63DAF-8483-4772-8E79-3D69D8477DE4", k_part[i].name);      /* a firmware looks for FAT in partitions for it; 63: Windows gives it no letter */
	w = pclose(p); sync(); if (w) fail("The card could not be divided. Its old table is in /data/partitions-before-update.txt.");
	snprintf(c, sizeof c, "partx -a -n 5:7 %s", s_disk); if (system(c)) fprintf(stderr, "partx did not like it\n");
	for (int i = 0; i < 40 && !(part_right(0) && part_right(1) && part_right(2)); i++) usleep(100000);
	if (!part_right(0) || !part_right(1) || !part_right(2)) fail("The new places for a system did not appear. Restart the board and try again.");
	char d[80]; snprintf(d, sizeof d, "%sp7", s_disk); while ((fd = open(d, O_RDONLY)) < 0 && at++ < 40) usleep(100000);
	if (fd >= 0) close(fd);
}

/* -- getting files -- */
static size_t to_pipe(char *d, size_t one, size_t n, void *arg) { size_t k = 0; (void)one; while (k < n) { ssize_t r = write(*(int *)arg, d + k, n - k); if (r <= 0) return 0; k += r; } return n; }
static pid_t s_child;
static int fetch(const char *name)                                /* -> a descriptor to read it from */
{
	char u[600]; int p[2];
	if (s_dir) { snprintf(u, sizeof u, "%.300s/%.200s", s_dir, name); int fd = open(u, O_RDONLY | O_CLOEXEC); if (fd < 0) fail("%s: %s", u, strerror(errno)); return fd; }
	if (strstr(name, "://")) snprintf(u, sizeof u, "%s", name); else snprintf(u, sizeof u, "%.*s%s", (int)(strrchr(s_url, '/') + 1 - s_url), s_url, name);
	if (pipe2(p, O_CLOEXEC)) fail("no pipe");
	if (!(s_child = fork())) {
		close(p[0]); if (geteuid() == 0 && (setgroups(0, NULL) || setresgid(65534, 65534, 65534) || setresuid(65534, 65534, 65534))) _exit(99);
		CURL *c = curl_easy_init(); long proto = strncmp(s_url, "http://", 7) ? CURLPROTO_HTTPS : CURLPROTO_HTTP | CURLPROTO_HTTPS;      /* only a test comes without TLS */
		if (!c || curl_easy_setopt(c, CURLOPT_URL, u) || curl_easy_setopt(c, CURLOPT_PROTOCOLS, proto) || curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, proto) || curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L)
			|| curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L) || curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L) || curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L) || curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L)
			|| curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L) || curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 100L) || curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L) || curl_easy_setopt(c, CURLOPT_USERAGENT, "sbc-launcher")
			|| curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, to_pipe) || curl_easy_setopt(c, CURLOPT_WRITEDATA, &p[1]) || (*s_ca && curl_easy_setopt(c, CURLOPT_CAINFO, s_ca))) _exit(98);
		CURLcode r = curl_easy_perform(c); if (r) fprintf(stderr, "lx-update: %s: %s\n", u, curl_easy_strerror(r));
		_exit(!r ? 0 : r == CURLE_HTTP_RETURNED_ERROR ? 2 : r == CURLE_COULDNT_RESOLVE_HOST || r == CURLE_COULDNT_CONNECT ? 3 : r == CURLE_PEER_FAILED_VERIFICATION ? 4 : 5);
	}
	close(p[1]); if (s_child < 0) fail("no process"); return p[0];
}
static void fetched(int fd)                                        /* all of it came, or it ends here */
{
	int w = 0; close(fd); if (s_dir) return;
	if (waitpid(s_child, &w, 0) < 0 || !WIFEXITED(w)) fail("The download has stopped.");
	switch (WEXITSTATUS(w)) {
	case 0: return;
	case 2: fail("There is no update to be had at the moment. Try again later.");
	case 3: fail("The update server cannot be reached. Is the board connected to the internet?");
	case 4: fail("The connection is not safe: the server could not prove who it is.");
	default: fail("The connection was lost. Nothing was changed.");
	}
}
static bool file(const char *v, file_t *f)
{
	char h[65]; int at = 0; if (sscanf(v, "%199s %lld %64[0-9a-f]%n", f->name, &f->size, h, &at) != 3 || v[at] || strlen(h) != 64 || f->size <= 0) return false;
	for (int i = 0; i < 32; i++) sscanf(h + i * 2, "%2hhx", &f->sha[i]);
	return *f->name != '.' && strspn(f->name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == strlen(f->name);
}
static void words(char *b, void (*on)(const char *w, const char *v)) { for (char *l; (l = strsep(&b, "\n"));) { char *v = strchr(l, ' '); if (v && *l != '#') { *v++ = 0; v[strcspn(v, "\r")] = 0; on(l, v); } } }
#define COPY(to, v) snprintf(to, sizeof to, "%s", v)
#pragma GCC diagnostic ignored "-Wformat-truncation"
static void on_conf(const char *w, const char *v)
{
	unsigned char k[36];
	if (!strcmp(w, "url")) COPY(s_url, v); else if (!strcmp(w, "board")) COPY(s_board, v); else if (!strcmp(w, "ca")) COPY(s_ca, v); else if (!strcmp(w, "flag")) COPY(s_flag, v);
	else if (!strcmp(w, "key") && strlen(v) == 44 && s_keys < KEYS && EVP_DecodeBlock(k, (const unsigned char *)v, 44) == 33) memcpy(s_key[s_keys++], k, 32);
}
static void on_key(const char *w, const char *v) { if (!strcmp(w, "key")) on_conf(w, v); }
static void on_profile(const char *w, const char *v) { if (!strcmp(w, "tryboot")) s_try = !strncmp(v, "= true", 6); }
static void on_here(const char *w, const char *v) { if (!strcmp(w, "serial")) s_serial = atoll(v); else if (!strcmp(w, "version")) COPY(s_version, v); }
static void on_new(const char *w, const char *v)
{
	if (!strcmp(w, "system")) COPY(s_new.board, v); else if (!strcmp(w, "serial")) s_new.serial = atoll(v); else if (!strcmp(w, "version")) COPY(s_new.version, v); else if (!strcmp(w, "text")) COPY(s_new.text, v);
	else if (!strcmp(w, "rootfs")) { if (!file(v, &s_new.root)) s_new.root.size = 0; } else if (!strcmp(w, "kernel")) { if (!file(v, &s_new.kernel)) s_new.kernel.size = 0; }
}
static void load(const char *path, void (*on)(const char *, const char *))
{
	static char b[8192]; FILE *f = fopen(path, "r"); if (!f) return;
	b[fread(b, 1, sizeof b - 1, f)] = 0; fclose(f); words(b, on);
}
static bool signed_right(const char *sig, const char *t, size_t n)
{
	unsigned char g[68]; bool ok = false; if (EVP_DecodeBlock(g, (const unsigned char *)sig, 88) != 66) return false;
	for (int i = 0; i < s_keys && !ok; i++) {
		EVP_PKEY *k = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, s_key[i], 32); EVP_MD_CTX *c = EVP_MD_CTX_new();
		ok = k && c && EVP_DigestVerifyInit(c, NULL, NULL, NULL, k) == 1 && EVP_DigestVerify(c, g, 64, (const unsigned char *)t, n) == 1; EVP_MD_CTX_free(c); EVP_PKEY_free(k);
	}
	return ok;
}
static void offer(void)                                            /* reads what there is into s_new; nothing of it is believed before the signature is right */
{
	static const char head[] = "lx-system-1 "; enum { H = sizeof head - 1 };
	if (!s_dir && !*s_url) fail("This system does not know where to look for updates.");
	if (!s_dir && !s_keys) fail("This system has no key to check an update with.");
	s_text = malloc(LIST_MAX + 1); size_t n = 0; ssize_t r; int fd = fetch(s_dir ? "system.lxu" : s_url);
	while (n < LIST_MAX && (r = read(fd, s_text + n, LIST_MAX - n)) > 0) n += r;
	fetched(fd); s_text[n] = 0; char *body = s_text;
	if (n == LIST_MAX || strlen(s_text) != n) fail("What came is not a description of an update.");
	if (n > H + 89 && !strncmp(s_text, head, H) && s_text[H + 88] == '\n') body = s_text + H + 89; else if (!s_dir) fail("What came is not a description of an update.");
	if (!s_dir && !signed_right(s_text + H, body, n - (body - s_text))) fail("The update is not signed by the maker of this launcher. Nothing was changed.");
	if (strncmp(body, "system ", 7)) fail("What came is not a description of an update.");
	words(body, on_new);
	if (strcmp(s_new.board, s_board)) fail("This update is for another board.");
	if (!s_new.serial || !*s_new.version || !s_new.root.size || !s_new.kernel.size || s_new.root.size > k_part[1].size * (long long)SEC || s_new.kernel.size > k_part[0].size * (long long)SEC) fail("The description of the update is damaged.");
}

/* -- installing -- */
static long long s_all, s_done; static int s_pc = -1;
static void step(size_t n) { s_done += n; int p = s_done * 100 / s_all; if (p != s_pc) say("P %d", s_pc = p); }
static off_t place(char slot, bool kernel, char *d, size_t n)      /* -> the device, and where in it */
{
	if (s_mbr) { snprintf(d, n, "%s", s_disk); return (off_t)(s_area + k_in[slot == 'b'][kernel]) * SEC; }
	snprintf(d, n, "%sp%d", s_disk, slot == 'b' ? kernel ? 7 : 6 : kernel ? 5 : 2); return 0;
}
static void put_file(const file_t *f, char slot, bool kernel)
{
	if (slot == s_run) fail("not over the running system");
	char d[80]; static unsigned char *b; unsigned char sha[EVP_MAX_MD_SIZE]; if (!b && posix_memalign((void **)&b, 4096, BUF)) fail("no memory");
	off_t base = place(slot, kernel, d, sizeof d); int in = fetch(f->name), out = open(d, O_WRONLY | (s_mbr ? 0 : O_EXCL) | O_CLOEXEC);      /* O_EXCL: not if it is mounted; the whole card always is */
	if (out < 0 || lseek(out, base, SEEK_SET) != base) fail("%s: %s", d, strerror(errno));
	EVP_MD_CTX *c = EVP_MD_CTX_new(); EVP_DigestInit_ex(c, EVP_sha256(), NULL); long long n = 0, m = 0;
	for (;;) {
		size_t k = 0; ssize_t r; while (k < BUF && (r = read(in, b + k, BUF - k)) > 0) k += r;
		if (!k) break;
		n += k; if (n > f->size) fail("The download is larger than it should be. The running system was not changed.");
		EVP_DigestUpdate(c, b, k); if (write(out, b, k) != (ssize_t)k) fail("The card cannot be written to: %s", strerror(errno));
		if (n % (8 * BUF) == 0) fdatasync(out);                     /* so that the percent are true */
		step(k);
	}
	fetched(in); EVP_DigestFinal_ex(c, sha, NULL); if (n != f->size || memcmp(sha, f->sha, 32)) fail("The download is damaged. The running system was not changed.");
	if (fsync(out)) fail("The card cannot be written to: %s", strerror(errno));
	ioctl(out, FLUSH, 0); close(out);
	int in2 = open(d, O_RDONLY | O_DIRECT | O_CLOEXEC); if (in2 < 0 || lseek(in2, base, SEEK_SET) != base) fail("%s: %s", d, strerror(errno));      /* from the card itself, not from memory */
	EVP_DigestInit_ex(c, EVP_sha256(), NULL);
	while (m < n) { ssize_t r = read(in2, b, BUF); if (r <= 0) fail("The card cannot be read."); if (r > n - m) r = n - m; EVP_DigestUpdate(c, b, r); m += r; step(r); }
	close(in2); EVP_DigestFinal_ex(c, sha, NULL); EVP_MD_CTX_free(c); if (memcmp(sha, f->sha, 32)) fail("The card does not keep what is written to it. The running system was not changed.");
}
static void counted(char slot)                                    /* the other kernel's place may never have been written: the firmware needs a first sector there to count past it (lxtryboot.h) */
{
	char from[80], to[80]; uint8_t b[SEC], h[SEC]; static uint8_t z[1 << 20]; place(slot, true, from, sizeof from); place(slot == 'a' ? 'b' : 'a', true, to, sizeof to);
	int in = open(from, O_RDONLY | O_CLOEXEC), out = open(to, O_RDWR | O_CLOEXEC); if (in < 0 || out < 0 || pread(in, h, SEC, 0) != SEC || !tb_fat(h) || pread(out, b, SEC, 0) != SEC) fail("The card cannot be read.");
	if (!tb_fat(b)) {                                             /* an empty file system: nothing of an older use of the card is left in its tables */
		for (int i = 0; i < 4; i++) if (pwrite(out, z, sizeof z, (off_t)i << 20) != sizeof z) fail("The card cannot be written to: %s", strerror(errno));
		if (pwrite(out, h, SEC, 0) != SEC) fail("The card cannot be written to: %s", strerror(errno));
	}
	if (fsync(out)) fail("The card cannot be written to: %s", strerror(errno));
	close(in); close(out);
}
static bool knows_slots(const char *path) { static char b[8192]; FILE *f = fopen(path, "r"); if (!f) return false; size_t n = fread(b, 1, sizeof b, f); fclose(f); return memmem(b, n, "lx-slots-1", 10); }
static void boot_script(const char *from)                         /* a card from before there were two systems gets the script that can start both */
{
	if (knows_slots("/boot/boot.scr")) return;
	if (!knows_slots(from)) fail("There is no boot script that knows two systems.");
	if (mount(NULL, "/boot", NULL, MS_REMOUNT | MS_NOSUID | MS_NODEV, NULL)) fail("/boot: %s", strerror(errno));
	char c[500]; snprintf(c, sizeof c, "cp /boot/boot.scr /boot/boot.old && cp '%.200s' /boot/boot.new && sync && cmp '%.200s' /boot/boot.new && mv /boot/boot.new /boot/boot.scr && sync", from, from);
	int r = system(c); sync(); mount(NULL, "/boot", NULL, MS_REMOUNT | MS_RDONLY | MS_NOSUID | MS_NODEV, NULL);
	if (r || !knows_slots("/boot/boot.scr")) fail("The boot script could not be replaced. The old one is boot.old on partition 1.");
}
static void alone(void) { int fd = open("/run/lx-update.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0600); if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB)) fail("An update is already running."); }

int main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "", *boot = "/usr/share/lx/boot.scr"; signal(SIGPIPE, SIG_IGN); umask(077);
	for (int i = 2; i + 1 < argc; i += 2) { if (!strcmp(argv[i], "--unsigned")) s_dir = argv[i + 1]; else if (!strcmp(argv[i], "--boot")) boot = argv[i + 1]; else if (!strcmp(argv[i], "--board")) COPY(s_board, argv[i + 1]); else fail("unknown option %s", argv[i]); }
	load("/usr/share/lx/store.conf", on_key); load(access("/data/update.conf", R_OK) ? "/usr/share/lx/update.conf" : "/data/update.conf", on_conf); load("/usr/share/lx/system.txt", on_here); load("/usr/share/lx/board.toml", on_profile);
	find_card(); kind(); s_try = s_try && !s_mbr && gpt(); rec_t r = rec_read(); tb_auto_t boots; off_t none; if (s_try) r.slot = auto_there(&boots, &none) && boots.normal == 7 ? 'b' : 'a';      /* the firmware does not read the record */
	char other = s_run == 'a' ? 'b' : 'a'; bool proving = r.next && r.next == s_run && r.slot != s_run, fell = r.next && r.next != s_run && !r.left;
	if (!strcmp(what, "trying")) return !proving;
	if (!strcmp(what, "good")) { alone(); if (proving || r.slot != s_run) { if (s_try) auto_write(s_run, other, false); rec_write(s_run, 0); } say("system %c is the one to start from now on", s_run); return 0; }
	if (!strcmp(what, "status")) { say("running %c version %s\nstarts %c trying %s tries left %d%s", s_run, s_version, r.slot, r.next == 'a' ? "a" : r.next == 'b' ? "b" : "none", r.left, fell ? "\nthe last update did not start" : ""); if (s_mbr) say("the firmware can count tries: %s", keeps() > 1 ? "yes" : keeps() ? "known after a restart" : "no"); return 0; }
	if (!strcmp(what, "last")) {                                      /* init, at the end of a restart. Shutting down is no try: the firmware would forget it */
		if (!s_try || !r.next || r.next == s_run || r.left < 1 || !access("/run/lx-poweroff", F_OK)) return 0;
		if (!ask_once()) { say("lx-update: the firmware does not take the wish to try the new system"); return 1; }
		s_left = 0; rec_write(r.slot, r.next); say("lx-update: the next start is a try"); return 0;      /* whatever ends that try, the start after it is this system again */
	}
	if (!strcmp(what, "user")) { if (s_try) { off_t at; tb_auto_t a = auto_read(&at); int k = kernel_of(s_run, &a); if (k != 1) { alone(); user_copy(k); } } return 0; }
	say("V %s\t%s", s_version, fell ? "The last update did not start, so the old system is running again." : "");
	if (!strcmp(what, "check")) { offer(); if (s_new.serial > s_serial) say("O %s\t%s", s_new.version, s_new.text); else say("N"); return 0; }
	alone();
	if (!two_places()) fail("This board cannot install a system by itself yet: put the new one on the card with a PC. Apps and games stay.");
	if (s_mbr && keeps() == 1) fail("Restart the board once, then try again. It finds out whether it could go back to this system.");
	if (s_mbr && keeps() < 2) fail("This board's firmware does not count how often a system was started, so it could not go back if a new system does not start. Put the new one on the card with a PC. Apps and games stay.");
	if (access(s_mbr ? "/boot/grub.cfg" : s_try ? "/boot/config.txt" : "/boot/boot.scr", R_OK)) fail("The board is still starting. Try again in a moment.");
	if (proving) fail("This system was installed just now and is still being checked. Try again in a minute.");
	if (!strcmp(what, "back")) {
		char d[80], m[4] = ""; off_t at = place(other, false, d, sizeof d); int fd = open(d, O_RDONLY | O_CLOEXEC); if (fd < 0 || pread(fd, m, 4, at) != 4 || memcmp(m, "hsqs", 4)) fail("There is no other system on this card.");
		if (!s_mbr && !s_try && !knows_slots("/boot/boot.scr")) fail("The boot script on this card knows one system only.");
		if (s_try) auto_write(s_run, other, false);
		rec_write(s_run, other); say("D"); return 0;
	}
	if (strcmp(what, "install")) { fprintf(stderr, "usage: lx-update status | trying | good | back | last | user | check | install [--unsigned <folder>] [--boot <boot.scr>] [--board <name>]\n"); return 2; }
	offer(); if (!s_dir && s_new.serial <= s_serial) fail("This update is not newer than the system that is running.");
	if (s_try) { off_t at; auto_read(&at); }
	parts(); s_all = 2 * (s_new.root.size + s_new.kernel.size);
	rec_write(s_run, 0);                                              /* from here on the other place holds half a system */
	put_file(&s_new.kernel, other, true); put_file(&s_new.root, other, false);
	if (s_try) { slot_files(other); counted(other); auto_write(s_run, other, true); } else if (!s_mbr) boot_script(boot);
	rec_write(s_run, other); say("D");
	return 0;
}
