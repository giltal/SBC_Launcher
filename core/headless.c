/* A display that is not there: 60 pictures a second by a timer, so tests need no board. App buffers are memfds. */
#include "core.h"
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/timerfd.h>

static int tfd = -1; static bool waiting; static unsigned long late;

static int init(int *w, int *h, int *hz)
{
	*w = 1920; *h = 1080; *hz = 60;
	const char *e = getenv("LX_HEADLESS_SIZE");
	if (e && (sscanf(e, "%dx%d", w, h) != 2 || *w < 64 || *h < 64 || *w > 4096 || *h > 4096)) return -1;
	tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
	struct itimerspec t = { { 0, 16666667 }, { 0, 16666667 } };
	return tfd < 0 || timerfd_settime(tfd, 0, &t, NULL) ? -1 : 0;
}
static int fd_(void) { return tfd; }
static void dispatch(void)
{
	uint64_t n;
	if (read(tfd, &n, sizeof n) != sizeof n) return;
	if (n > 1) late += n - 1;                                  /* a busy PC woke us late: a real display would have gone on */
	for (; n && waiting; n--) { waiting = false; display_flipped(now_us()); }
}
static int import(fb_t *b, int fd)
{
	struct stat st; int seals = fcntl(fd, F_GET_SEALS);
	size_t len = (size_t)b->stride * b->h;
	/* A file the app could still shorten would be a trap for our reads */
	if (seals < 0 || !(seals & F_SEAL_SHRINK) || fstat(fd, &st) || (uint64_t)st.st_size < len) { errno = EINVAL; return -1; }
	void *p = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
	if (p == MAP_FAILED) return -1;
	b->map = p; b->map_len = len;
	return 0;
}
static int alloc(fb_t *b)
{
	b->stride = b->w * 4; b->map_len = (size_t)b->stride * b->h;
	b->map = mmap(NULL, b->map_len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	return b->map == MAP_FAILED ? -1 : 0;
}
static void release(fb_t *b) { if (b->map) munmap(b->map, b->map_len); b->map = NULL; }
static int commit(fb_t *b, rect_t to, int fence, fb_t *menu) { (void)b; (void)to; (void)fence; (void)menu; waiting = true; return 0; }
static bool has_menu(void) { return true; }
static int app_fd(void) { return -1; }
static void close_(void) { logf_("headless: %lu refreshes came late", late); close(tfd); }

const backend_t backend_headless = { "headless", init, fd_, dispatch, import, alloc, release, commit, has_menu, app_fd, close_ };
