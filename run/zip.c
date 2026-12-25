/* Zipped games: Zelda.zip with a .nes inside also opens as Zelda.nes, as on the P4. The apps call the C library's fopen() and
 * stat() directly, so ours stand in front of them: this program's symbols come first when the app is loaded. A file that is
 * there is never touched; only when a file to be read is missing do we look for the zip beside it. */
#undef _FILE_OFFSET_BITS                     /* or the headers turn one name into the other */
#include "run.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#define ZLIB_CONST
#include <zlib.h>                            /* the types: the library itself is loaded when the first zip is opened, and only for us */

enum { MAX_DIR = 1 << 20, KEEP = 32 << 20, CHUNK = 65536 };
typedef struct { uint32_t usize, csize, off, crc; int method; char ext[16]; } member_t;

static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

bool ext_in(const char *list, const char *ext)
{
	size_t n = strlen(ext);
	if (!list || !*list) return true;
	for (const char *p = list; *p;) {
		size_t k = strcspn(p, ",");
		if (k == n && !strncasecmp(p, ext, n)) return true;
		p += k; if (*p) p++;
	}
	return false;
}

/* The first file in the zip whose extension is in the list. No encryption, no ZIP64 */
static bool find(int fd, const char *exts, member_t *m)
{
	struct stat st; bool ok = false; uint8_t *b = NULL;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 22) return false;
	size_t tail = st.st_size < 22 + 65535 ? st.st_size : 22 + 65535; long e = -1;
	if (!(b = malloc(tail)) || pread(fd, b, tail, st.st_size - tail) != (ssize_t)tail) goto out;
	for (long i = tail - 22; i >= 0; i--) if (rd32(b + i) == 0x06054b50) { e = i; break; }
	if (e < 0) goto out;
	uint32_t count = rd16(b + e + 10), size = rd32(b + e + 12), off = rd32(b + e + 16);
	if (size > MAX_DIR || (uint64_t)off + size > (uint64_t)st.st_size) goto out;
	free(b); b = malloc(size + 1);
	if (!b || pread(fd, b, size, off) != (ssize_t)size) goto out;
	for (uint32_t i = 0, p = 0; i < count && p + 46 <= size && !ok; i++) {
		const uint8_t *h = b + p; uint32_t n = rd16(h + 28), method = rd16(h + 10); char name[1024];
		if (rd32(h) != 0x02014b50 || p + 46 + n > size) break;
		p += 46 + n + rd16(h + 30) + rd16(h + 32);
		if (!n || n >= sizeof name || rd16(h + 8) & 1 || (method != 0 && method != 8)) continue;
		memcpy(name, h + 46, n); name[n] = 0;
		const char *s = strrchr(name, '/'), *dot = strrchr(s ? s + 1 : name, '.');
		if (name[n - 1] == '/' || !dot || strlen(dot) >= sizeof m->ext || !ext_in(exts, dot)) continue;
		*m = (member_t){ rd32(h + 24), rd32(h + 20), rd32(h + 42), rd32(h + 16), method, "" }; strcpy(m->ext, dot);
		ok = m->usize != ~0u && m->csize != ~0u && m->off != ~0u;
	}
out:	free(b);
	return ok;
}
bool zip_ext(const char *zip, const char *exts, char ext[16])
{
	member_t m; int fd = open(zip, O_RDONLY | O_CLOEXEC | O_NONBLOCK); bool ok = fd >= 0 && find(fd, exts, &m);
	if (fd >= 0) close(fd);
	if (ok) memcpy(ext, m.ext, 16);
	return ok;
}

/* "/x/Zelda.nes" -> "/x/Zelda.zip", open, and what is in it; -1 if there is none. Keeps errno */
static int beside(const char *path, member_t *m)
{
	char z[1024]; int e = errno, fd = -1; const char *s = strrchr(path, '/'), *dot = strrchr(s ? s + 1 : path, '.');
	if (dot && dot != path && dot - path + 5 < (long)sizeof z && strcasecmp(dot, ".zip")) {
		memcpy(z, path, dot - path); strcpy(z + (dot - path), ".zip");
		fd = open(z, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
		if (fd >= 0 && !find(fd, dot, m)) { close(fd); fd = -1; }
	}
	errno = e;
	return fd;
}

static int unpack(int fd, const member_t *m)
{
	static int (*init)(z_streamp, int, const char *, int), (*go)(z_streamp, int), (*end)(z_streamp); static uLong (*crc_)(uLong, const Bytef *, uInt);
	uint8_t h[30], *in = NULL, *o = MAP_FAILED; bool ok = false; int out = memfd_create("unzipped", MFD_CLOEXEC); struct stat st;
	if (out < 0) return -1;
	if (!crc_) {
		void *z = dlopen("libz.so.1", RTLD_NOW | RTLD_LOCAL);
		if (!z) { fprintf(stderr, "lx-run: no zlib: %s\n", dlerror()); goto done; }
		init = (int (*)(z_streamp, int, const char *, int))dlsym(z, "inflateInit2_"); go = (int (*)(z_streamp, int))dlsym(z, "inflate");
		end = (int (*)(z_streamp))dlsym(z, "inflateEnd"); crc_ = (uLong (*)(uLong, const Bytef *, uInt))dlsym(z, "crc32");
	}
	if (fstat(fd, &st) || pread(fd, h, 30, m->off) != 30 || rd32(h) != 0x04034b50) goto done;
	off_t at = (off_t)m->off + 30 + rd16(h + 26) + rd16(h + 28); uint32_t left = m->csize;
	if (at + (off_t)left > st.st_size || (m->method == 0 && left != m->usize) || m->usize > g_cfg.mem_limit) goto done;
	if (!m->usize) { ok = true; goto done; }
	if (ftruncate(out, m->usize) || (o = mmap(NULL, m->usize, PROT_READ | PROT_WRITE, MAP_SHARED, out, 0)) == MAP_FAILED) goto done;
	if (m->method == 0) { uint32_t n = 0; ssize_t r; while (n < left && (r = pread(fd, o + n, left - n, at + n)) > 0) n += r; if (n != left) goto done; }
	else {
		z_stream s = { .next_out = o, .avail_out = m->usize }; int r = Z_OK;
		if (!(in = malloc(CHUNK)) || init(&s, -15, ZLIB_VERSION, sizeof s) != Z_OK) goto done;
		while (r == Z_OK) {
			if (!s.avail_in) { ssize_t n = pread(fd, in, left < CHUNK ? left : CHUNK, at); if (n <= 0) break; at += n; left -= n; s.next_in = in; s.avail_in = n; }
			r = go(&s, Z_NO_FLUSH);
		}
		uint32_t rest = s.avail_out; end(&s);
		if (r != Z_STREAM_END || rest) goto done;
	}
	ok = crc_(0, o, m->usize) == m->crc;
done:	free(in);
	if (o != MAP_FAILED) munmap(o, m->usize);
	if (!ok) { close(out); return -1; }
	return out;
}

/* The one unpacked last stays: emulators open a game several times */
static FILE *zopen(const char *path, FILE *(*open_)(const char *, const char *))
{
	static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; static char last[1024]; static int kept = -1; static struct stat was;
	member_t m; char p[40]; FILE *f = NULL; int e = errno, zip = beside(path, &m), fd; struct stat st;
	if (zip < 0) return NULL;
	fstat(zip, &st);
	pthread_mutex_lock(&mx);
	if (kept >= 0 && !strcmp(last, path) && st.st_mtime == was.st_mtime && st.st_size == was.st_size) fd = kept;
	else fd = unpack(zip, &m);
	if (fd >= 0) { snprintf(p, sizeof p, "/proc/self/fd/%d", fd); f = open_(p, "rb"); }      /* a position of its own each time */
	if (fd >= 0 && fd != kept) {
		if (m.usize <= KEEP && strlen(path) < sizeof last) { if (kept >= 0) close(kept); kept = fd; strcpy(last, path); was = st; }
		else close(fd);
	}
	pthread_mutex_unlock(&mx);
	close(zip);
	if (fd < 0) { fprintf(stderr, "lx-run: the zip of %s is damaged\n", path); e = EIO; }
	errno = e;
	return f;
}

#define FRONT __attribute__((visibility("default")))
#define NEXT(type, name) static type next; if (!next) next = (type)dlsym(RTLD_NEXT, name)
typedef FILE *(*fopen_t)(const char *, const char *);
typedef int (*stat_t)(const char *, struct stat *);
static FILE *open2(fopen_t next, const char *p, const char *m)
{
	FILE *f = next(p, m);
	return !f && errno == ENOENT && *m == 'r' && !strchr(m, '+') ? zopen(p, next) : f;
}
static int stat2(stat_t next, const char *p, struct stat *s)
{
	int r = next(p, s), z; member_t m;
	if (!r || errno != ENOENT || (z = beside(p, &m)) < 0) return r;
	r = fstat(z, s); s->st_size = m.usize; close(z);
	return r;
}
#undef fopen
#undef fopen64
#undef stat
#undef stat64
FRONT FILE *fopen(const char *restrict p, const char *restrict m) { NEXT(fopen_t, "fopen"); return open2(next, p, m); }
FRONT int stat(const char *restrict p, struct stat *restrict s) { NEXT(stat_t, "stat"); return stat2(next, p, s); }
#if __WORDSIZE == 64                         /* there the two pairs are the same */
FRONT FILE *fopen64(const char *restrict p, const char *restrict m) { NEXT(fopen_t, "fopen64"); return open2(next, p, m); }
FRONT int stat64(const char *restrict p, struct stat64 *restrict s) { NEXT(stat_t, "stat64"); return stat2(next, p, (struct stat *)s); }
#endif
