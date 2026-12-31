/* Memory and caches: how much a second, and how long one access takes. Buffers from 8 KB (inside the first cache) to 64 MB (main memory). */
#include "bench.h"
#include <stdlib.h>
#include <string.h>

typedef uint64_t v2 __attribute__((vector_size(16), aligned(16)));
typedef struct { uint8_t *a, *b; size_t n, at; void **p; } buf_t;
#define PIECE 65536u                                    /* at most so much between two looks at the clock */

static size_t next(buf_t *b, size_t *at) { size_t k = b->n < PIECE ? b->n : PIECE; if (b->at + k > b->n) b->at = 0; *at = b->at; b->at += k; return k; }
static double w_read(void *st)
{
	buf_t *b = st; size_t at, k = next(b, &at); int rep = (int)(PIECE / k); v2 s0 = { 0 }, s1 = s0, s2 = s0, s3 = s0;
	for (int r = 0; r < rep; r++) for (const v2 *p = (const v2 *)(b->a + at), *e = (const v2 *)(b->a + at + k); p < e; p += 8) { s0 ^= p[0]; s1 ^= p[1]; s2 ^= p[2]; s3 ^= p[3]; s0 ^= p[4]; s1 ^= p[5]; s2 ^= p[6]; s3 ^= p[7]; __asm__ volatile("" :: "r"(p)); }
	s0 ^= s1 ^ s2 ^ s3; volatile uint64_t keep = s0[0] ^ s0[1]; (void)keep; return (double)k * rep / 1e9;
}
static double w_write(void *st)
{
	buf_t *b = st; size_t at, k = next(b, &at); int rep = (int)(PIECE / k); v2 x = { at, 1 };
	for (int r = 0; r < rep; r++) for (v2 *p = (v2 *)(b->a + at), *e = (v2 *)(b->a + at + k); p < e; p += 4) { p[0] = x; p[1] = x; p[2] = x; p[3] = x; __asm__ volatile("" :: "r"(p) : "memory"); }
	return (double)k * rep / 1e9;
}
static double w_copy(void *st) { buf_t *b = st; size_t at, k = next(b, &at); int rep = (int)(PIECE / k); for (int r = 0; r < rep; r++) { memcpy(b->b + at, b->a + at, k); __asm__ volatile("" ::: "memory"); } return (double)k * rep / 1e9; }

/* one long way through all lines of the buffer in a random order: no core can guess the next address. Sattolo's shuffle: one circle, no shorter one */
static void chain(uint8_t *a, size_t bytes)
{
	size_t n = bytes / 64; uint32_t *o = malloc(n * 4); if (!o) { papp_log("bench: no memory\n"); papp_exit(3); } uint64_t x = 88172645463325252ull;
	for (size_t i = 0; i < n; i++) o[i] = (uint32_t)i;
	for (size_t i = n - 1; i > 0; i--) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; size_t j = x % i; uint32_t t = o[i]; o[i] = o[j]; o[j] = t; }
	for (size_t i = 0; i < n; i++) *(void **)(a + (size_t)o[i] * 64) = a + (size_t)o[(i + 1) % n] * 64;
	free(o);
}
static double w_chase(void *st) { buf_t *b = st; void **p = b->p; for (int i = 0; i < 250; i++) { p = *p; p = *p; p = *p; p = *p; p = *p; p = *p; p = *p; p = *p; } b->p = p; __asm__ volatile("" :: "r"(p)); return 2000; }

void mem_run(void)
{
	const size_t big = CURVE_BYTES(CURVE - 1); uint8_t *a = aligned_alloc(4096, big), *b = aligned_alloc(4096, big); if (!a || !b) { papp_log("bench: no 128 MB of memory for the test\n"); free(a); free(b); return; }
	memset(a, 1, big); memset(b, 2, big); buf_t t[MAX_T]; void *st[MAX_T]; int8_t c[MAX_T]; char key[40], what[64];
	static const char *const where[3] = { "one fast core", "one small core", "all cores" }; static const struct { const char *name; work_t w; } k_w[3] = { { "read", w_read }, { "write", w_write }, { "copy", w_copy } };
	for (int k = 0; k < 3; k++) {
		int n = cores_of(k, c); if (!n) continue; snprintf(what, sizeof what, "main memory, %s", where[k]); if (!step("Memory", what)) goto out; size_t part = big / (size_t)n & ~(size_t)65535;       /* each core has its own part */
		for (int i = 0; i < n; i++) { t[i] = (buf_t){ .a = a + part * (size_t)i, .b = b + part * (size_t)i, .n = part }; st[i] = &t[i]; }
		for (int w = 0; w < 3; w++) { snprintf(key, sizeof key, "mem.%s.%s", g_kind[k], k_w[w].name); res_set(key, measure(k_w[w].w, st, c, n, 200, 200, 8), "GB/s"); }
	}
	for (int k = 0; k < 2; k++) {
		if (!cores_of(k, c)) continue; snprintf(what, sizeof what, "caches, %s", where[k]); if (!step("Memory", what)) goto out; st[0] = &t[0];
		for (int i = 0; i < CURVE; i++) {
			size_t n = CURVE_BYTES(i); if (stopped()) goto out; t[0] = (buf_t){ .a = a, .n = n, .p = (void **)a }; int kb = (int)(n >> 10);
			snprintf(key, sizeof key, "cache.%s.read.%d", g_kind[k], kb); res_set(key, measure(w_read, st, c, 1, 40, 40, 3), "GB/s");
			chain(a, n); snprintf(key, sizeof key, "cache.%s.ns.%d", g_kind[k], kb); res_set(key, 1e9 / measure(w_chase, st, c, 1, i > 9 ? 150 : 40, 60, 3), "ns");
		}
	}
out: free(a); free(b);
}
