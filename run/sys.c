/* SYS, MEM and FS */
#include "run.h"
#include <dirent.h>
#include <malloc.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

/* -- SYS -- */
static void log_write(const char *s, size_t n)
{
	if (!s) return;
	fflush(stdout);                                            /* keeps printf and papp_log in order */
	while (n) { ssize_t r = write(1, s, n); if (r <= 0) { if (r < 0 && errno == EINTR) continue; return; } s += r; n -= r; }
}
static int log_vprintf(const char *fmt, va_list ap)
{
	char b[1024]; int n = vsnprintf(b, sizeof b, fmt, ap);
	if (n > 0) log_write(b, n < (int)sizeof b ? (size_t)n : sizeof b - 1);
	return n;
}
static int64_t time_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
static void delay_ms(uint32_t ms)
{
	struct timespec t = deadline(ms);
	if (!ms) { sched_yield(); return; }
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {}
}
static bool exit_requested(void) { return atomic_load_explicit(&g_exit, memory_order_relaxed); }
static const char *board_id(void) { return g_cfg.board; }
static bool utc_time(int64_t *s) { time_t t = time(NULL); if (t < 1700000000) return false; *s = t; return true; }     /* clock never set: as on the P4 */
static bool local_time(papp_datetime_t *o)
{
	int64_t s; struct tm t;
	if (!utc_time(&s)) return false;
	time_t tt = s; localtime_r(&tt, &t);
	*o = (papp_datetime_t){ .year = t.tm_year + 1900, .month = t.tm_mon + 1, .day = t.tm_mday, .hour = t.tm_hour, .minute = t.tm_min, .second = t.tm_sec, .weekday = t.tm_wday };
	return true;
}
static int chip_rev(void) { return -1; }
static void random_(void *b, size_t n)
{
	uint8_t *p = b;
	while (b && n) { ssize_t r = getrandom(p, n, 0); if (r < 0) { if (errno == EINTR) continue; abort(); } p += r; n -= r; }
}
const papp_if_sys_t g_if_sys = { { PAPP_IF_SYS, PAPP_IF_SYS_VER, sizeof(papp_if_sys_t) }, 0x00030000, log_write, log_vprintf, time_us, delay_ms,
	exit_requested, board_id, local_time, utc_time, chip_rev, random_ };

/* -- MEM: one kind of memory; the control group sets the limit -- */
static void *alloc(size_t size, uint32_t caps, size_t align)
{
	void *p;
	if (caps & PAPP_MEM_LPRAM) return NULL;
	if (caps & PAPP_MEM_DMA && align < PAPP_CACHE_LINE) align = PAPP_CACHE_LINE;
	if (align <= 16) return malloc(size);
	if (align & (align - 1)) return NULL;
	return posix_memalign(&p, align, size) ? NULL : p;
}
static size_t free_size(uint32_t caps)
{
	if (caps & PAPP_MEM_LPRAM) return 0;
	struct mallinfo2 m = mallinfo2(); uint64_t used = m.uordblks + m.hblkhd;
	return used < g_cfg.mem_limit ? g_cfg.mem_limit - used : 0;
}
enum { CODE_PAGE = 65536 };
static struct code { uint8_t *p; size_t n; struct code *next; } *s_code;
static pthread_mutex_t s_code_mx = PTHREAD_MUTEX_INITIALIZER;
static void *code_alloc(size_t size)
{
	if (!size || size > g_cfg.mem_limit) return NULL;
	size = (size + CODE_PAGE - 1) & ~(size_t)(CODE_PAGE - 1);
	struct code *c = malloc(sizeof *c); if (!c) return NULL;
	void *p = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) { free(c); return NULL; }
	pthread_mutex_lock(&s_code_mx); *c = (struct code){ p, size, s_code }; s_code = c; pthread_mutex_unlock(&s_code_mx);
	return p;
}
static void code_free(void *p)
{
	pthread_mutex_lock(&s_code_mx);
	for (struct code **c = &s_code; *c; c = &(*c)->next) if ((*c)->p == p) { struct code *d = *c; *c = d->next; munmap(d->p, d->n); free(d); break; }
	pthread_mutex_unlock(&s_code_mx);
}
static int code_sync(void *p, size_t n)
{
	int r = PAPP_E_ARG; uint8_t *b = p;
	pthread_mutex_lock(&s_code_mx);
	for (struct code *c = s_code; c; c = c->next) if (b >= c->p && b < c->p + c->n && n <= (size_t)(c->p + c->n - b)) r = PAPP_E_OK;
	pthread_mutex_unlock(&s_code_mx);
	if (!r) __builtin___clear_cache((char *)b, (char *)b + n);
	return r;
}
static int cache_autoload(int s, const void *a, size_t n) { (void)s; (void)a; (void)n; return PAPP_E_UNSUPPORTED; }
const papp_if_mem_t g_if_mem = { { PAPP_IF_MEM, PAPP_IF_MEM_VER, sizeof(papp_if_mem_t) }, alloc, realloc, free, free_size, code_alloc, code_free, code_sync, cache_autoload };

/* -- FS: the system's files. "/usb0" is another name of "/usb" -- */
static const char *fix(const char *p, char b[1024])
{
	if (!p) return "";
	if (strncmp(p, "/usb0", 5) || (p[5] && p[5] != '/')) return p;
	snprintf(b, 1024, "/usb%s", p + 5);
	return b;
}
#define FIX(p) fix(p, (char[1024]){0})
static papp_file_t *f_open(const char *p, const char *m) { return p && m ? (papp_file_t *)fopen(FIX(p), m) : NULL; }
static int    f_close(papp_file_t *f) { return f ? fclose((FILE *)f) : -1; }
static size_t f_read(papp_file_t *f, void *b, size_t n) { return f ? fread(b, 1, n, (FILE *)f) : 0; }
static size_t f_write(papp_file_t *f, const void *b, size_t n) { return f ? fwrite(b, 1, n, (FILE *)f) : 0; }
static int    f_seek(papp_file_t *f, long o, int w) { return f ? fseek((FILE *)f, o, w) : -1; }
static long   f_tell(papp_file_t *f) { return f ? ftell((FILE *)f) : -1; }
static long   f_size(const char *p) { struct stat s; return stat(FIX(p), &s) ? -1 : (long)s.st_size; }
static int    f_remove(const char *p) { return unlink(FIX(p)); }
static int    f_mkdir(const char *p) { return mkdir(FIX(p), 0777); }
static int    f_stat(const char *p, papp_stat_t *o)
{
	struct stat s; if (!o || stat(FIX(p), &s)) return -1;
	*o = (papp_stat_t){ .size = S_ISDIR(s.st_mode) ? 0 : s.st_size, .mtime = s.st_mtime, .is_dir = S_ISDIR(s.st_mode) };
	return 0;
}
static int    f_rename(const char *a, const char *b) { return rename(FIX(a), FIX(b)); }
static int    f_rmdir(const char *p) { return rmdir(FIX(p)); }
static atomic_int s_dirs;
static papp_dir_t *f_opendir(const char *p)
{
	if (atomic_fetch_add(&s_dirs, 1) >= PAPP_FS_MAX_DIRS) { atomic_fetch_sub(&s_dirs, 1); return NULL; }
	DIR *d = opendir(FIX(p)); if (!d) atomic_fetch_sub(&s_dirs, 1);
	return (papp_dir_t *)d;
}
static int f_readdir(papp_dir_t *d, papp_dirent_t *o)
{
	struct dirent *e; struct stat s;
	if (!d || !o) return 0;
	do { if (!(e = readdir((DIR *)d))) return 0; } while (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."));
	memset(o, 0, sizeof *o); strcpy(o->name, e->d_name);       /* both 256 */
	o->is_dir = e->d_type == DT_DIR || ((e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) && !fstatat(dirfd((DIR *)d), e->d_name, &s, 0) && S_ISDIR(s.st_mode));
	return 1;
}
static void f_closedir(papp_dir_t *d) { if (d) { closedir((DIR *)d); atomic_fetch_sub(&s_dirs, 1); } }
static int f_space(const char *p, uint64_t *t, uint64_t *f)
{
	struct statvfs v; if (statvfs(FIX(p), &v)) return -1;
	if (t) *t = (uint64_t)v.f_blocks * v.f_frsize;
	if (f) *f = (uint64_t)v.f_bavail * v.f_frsize;
	return 0;
}
const papp_if_fs_t g_if_fs = { { PAPP_IF_FS, PAPP_IF_FS_VER, sizeof(papp_if_fs_t) }, f_open, f_close, f_read, f_write, f_seek, f_tell, f_size, f_remove, f_mkdir,
	f_stat, f_rename, f_rmdir, f_opendir, f_readdir, f_closedir, f_space };
