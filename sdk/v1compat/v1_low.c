/* Memory below 2 GB for games that keep addresses in 32 bits (Quake, Duke Nukem 3D). Such games take a few big pieces and seldom give
 * one back, so this is a plain list: blocks one after the other, the first free one that is large enough. */
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
void *v1_low_malloc(size_t n);
void  v1_low_free(void *p);

typedef struct { size_t size; size_t used; } head_t;                 /* size: with this head; 16 bytes, so that all is aligned to 16 */
static const size_t ROOM = 384u << 20;                               /* addresses only; memory is taken when it is written */
static uint8_t *s_base; static size_t s_end, s_from;                  /* s_from: nothing is free before it */
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static bool mine(const void *p) { return s_base && (const uint8_t *)p >= s_base && (const uint8_t *)p < s_base + ROOM; }

void *v1_low_malloc(size_t n)
{
	if (n > ROOM) return NULL;
	size_t need = (n + 15 + sizeof(head_t)) & ~(size_t)15; void *r = NULL;
	if (need < 32) need = 32;
	pthread_mutex_lock(&s_mx);
	if (!s_base) {
		void *m = mmap((void *)0x20000000, ROOM, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (m == MAP_FAILED || (uintptr_t)m + ROOM > 0x7fffffff) { fprintf(stderr, "no memory below 2 GB (%p)\n", m); abort(); }
		s_base = m;
	}
	bool first = true;
	for (size_t at = s_from; at < s_end; ) {
		head_t *h = (head_t *)(s_base + at);
		if (!h->used) {
			for (head_t *k; at + h->size < s_end && !(k = (head_t *)(s_base + at + h->size))->used; ) h->size += k->size;
			if (at + h->size == s_end) { s_end = at; break; }        /* free up to the end: as if it had never been given */
			if (first) { first = false; s_from = at; }
			if (h->size >= need) {
				if (h->size >= need + 32) { head_t *k = (head_t *)(s_base + at + need); k->size = h->size - need; k->used = 0; h->size = need; }
				h->used = 1; r = h + 1; goto out;
			}
		}
		at += h->size;
	}
	if (first) s_from = s_end;
	if (s_end + need <= ROOM) { head_t *h = (head_t *)(s_base + s_end); h->size = need; h->used = 1; s_end += need; r = h + 1; }
out:
	pthread_mutex_unlock(&s_mx);
	return r;
}
void v1_low_free(void *p)
{
	if (!mine(p)) { free(p); return; }                               /* from the C library itself, getline() for example */
	pthread_mutex_lock(&s_mx);
	head_t *h = (head_t *)p - 1; h->used = 0;
	size_t at = (uint8_t *)h - s_base; if (at < s_from) s_from = at;
	pthread_mutex_unlock(&s_mx);
}
void *v1_low_calloc(size_t n, size_t each)
{
	size_t all; if (__builtin_mul_overflow(n, each, &all)) return NULL;
	void *p = v1_low_malloc(all); if (p) memset(p, 0, all);
	return p;
}
void *v1_low_realloc(void *p, size_t n)
{
	if (!p) return v1_low_malloc(n);
	if (!mine(p)) return realloc(p, n);
	size_t had = ((head_t *)p - 1)->size - sizeof(head_t); if (n && n <= had) return p;
	if (!n) { v1_low_free(p); return NULL; }
	void *q = v1_low_malloc(n); if (q) { memcpy(q, p, had); v1_low_free(p); }
	return q;
}
char *v1_low_strdup(const char *s) { size_t n = strlen(s) + 1; char *p = v1_low_malloc(n); if (p) memcpy(p, s, n); return p; }
