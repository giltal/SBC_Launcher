/* The memory card, or whatever /sd is: that is the card's speed as much as the board's. */
#define _GNU_SOURCE
#include "bench.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define NAME "/sd/data/boardbench/speed.tmp"
#define MB 64

void card_run(void)
{
	const size_t blk = 1 << 20; uint8_t *b = aligned_alloc(4096, blk); if (!b) return; int f = -1; if (!step("Memory card", "writing 64 MB")) goto out;
	uint64_t total, room; if (!papp_fs_space("/sd", &total, &room) || room < 256ull << 20) { papp_log("bench: less than 256 MB free on the card: not tested\n"); goto out; }
	mkdir("/sd/data", 0777); mkdir("/sd/data/boardbench", 0777); uint32_t x = 1; for (size_t i = 0; i < blk / 4; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; ((uint32_t *)b)[i] = x; }      /* no card can shorten this */
	f = open(NAME, O_CREAT | O_TRUNC | O_WRONLY, 0666); if (f < 0) { papp_log("bench: cannot write to the card: %s\n", strerror(errno)); goto out; }
	int64_t t = papp_time_us(); for (int i = 0; i < MB; i++) { if (stopped()) goto out; for (size_t n = 0; n < blk;) { ssize_t r = write(f, b + n, blk - n); if (r <= 0) { papp_log("bench: writing failed: %s\n", strerror(errno)); goto out; } n += (size_t)r; } }
	if (fsync(f)) goto out; res_set("card.write", MB * 1.048576 / ((double)(papp_time_us() - t) * 1e-6), "MB/s"); posix_fadvise(f, 0, 0, POSIX_FADV_DONTNEED); close(f);
	if (!step("Memory card", "reading")) { f = -1; goto out; } f = open(NAME, O_RDONLY | O_DIRECT); bool direct = f >= 0; if (!direct) f = open(NAME, O_RDONLY); if (f < 0) goto out; papp_log("bench: card read %s\n", direct ? "past the system's memory" : "through the system's memory");
	t = papp_time_us(); size_t got = 0; for (int i = 0; i < MB; i++) { ssize_t r = pread(f, b, blk, (off_t)i << 20); if (r <= 0) { papp_log("bench: reading failed: %s\n", strerror(errno)); goto out; } got += (size_t)r; }
	res_set("card.read", (double)got / 1e6 / ((double)(papp_time_us() - t) * 1e-6), "MB/s");
	int n = 0; x = 7; t = papp_time_us(); while (papp_time_us() - t < 2000000) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; off_t at = (off_t)(x % (MB * 256)) * 4096; if (pread(f, b, 4096, at) != 4096) goto out; n++; if (!direct) posix_fadvise(f, at, 4096, POSIX_FADV_DONTNEED); }
	res_set("card.random", n / ((double)(papp_time_us() - t) * 1e-6), "4 KB reads/s");
out: if (f >= 0) close(f); unlink(NAME); free(b);
}
