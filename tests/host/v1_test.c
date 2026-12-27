/* sdk/v1compat: v1_low.c (memory below 2 GB) and v1_duke3d_pad.c (A and B in menus) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "duke3d.h"
#include "psram_app.h"
void *v1_low_malloc(size_t n); void *v1_low_calloc(size_t n, size_t e); void *v1_low_realloc(void *p, size_t n); void v1_low_free(void *p);
void v1_duke3d_pad(void *state);
struct player ps[1]; int myconnectindex;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static void pad(int menu, int a, int b, int want_a, int want_b, int want_start)
{
	papp_gamepad_state_t s = { 0 }; s.values[PAPP_INPUT_A] = a; s.values[PAPP_INPUT_B] = b;
	ps[0].gm = menu ? MODE_MENU : 4; v1_duke3d_pad(&s);
	CHECK(s.values[PAPP_INPUT_A] == want_a); CHECK(s.values[PAPP_INPUT_B] == want_b); CHECK(s.values[PAPP_INPUT_START] == want_start);
}

int main(void)
{
	/* many pieces of all sizes, taken, changed and given back in any order: each keeps its content, all below 2 GB */
	enum { N = 200 }; static uint8_t *p[N]; static size_t n[N]; unsigned r = 1;
	for (int i = 0; i < 40000; i++) {
		r = r * 1103515245u + 12345u; int k = (r >> 16) % N; size_t want = (r >> 8) % 60000 + 1;
		for (size_t j = 0; j < n[k]; j += 97) CHECK(p[k][j] == (uint8_t)k);
		if (n[k] && (r & 0x4000)) { v1_low_free(p[k]); p[k] = NULL; n[k] = 0; continue; }
		uint8_t *q = v1_low_realloc(p[k], want); CHECK(q);
		for (size_t j = 0; j < (n[k] < want ? n[k] : want); j += 97) CHECK(q[j] == (uint8_t)k);
		CHECK((uintptr_t)q + want < 0x7fffffff && !((uintptr_t)q & 15));
		memset(q, k, want); p[k] = q; n[k] = want;
	}
	for (int k = 0; k < N; k++) v1_low_free(p[k]);
	void *big = v1_low_malloc(300u << 20); CHECK(big); v1_low_free(big);      /* all is one piece again */
	CHECK(!v1_low_malloc(500u << 20)); CHECK(!v1_low_calloc((size_t)1 << 40, (size_t)1 << 40));
	uint8_t *c = v1_low_calloc(100, 10); for (int i = 0; i < 1000; i++) CHECK(!c[i]);
	v1_low_free(c); v1_low_free(NULL); v1_low_free(strdup("from the C library"));

	pad(0, 1, 0, 1, 0, 0); pad(0, 0, 0, 0, 0, 0); pad(0, 0, 1, 0, 1, 0); pad(0, 0, 0, 0, 0, 0);       /* in the game: as they are */
	pad(1, 1, 0, 0, 1, 0); pad(0, 1, 0, 0, 1, 0); pad(0, 0, 0, 0, 0, 0); pad(0, 1, 0, 1, 0, 0);       /* A starts the level, held: no shot */
	pad(0, 0, 0, 0, 0, 0); pad(1, 0, 1, 0, 0, 1); pad(0, 0, 1, 0, 0, 1); pad(0, 0, 0, 0, 0, 0);       /* B goes back */
	puts("ok"); return 0;
}
