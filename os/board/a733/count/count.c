/* lx-count: counts how often a new system was started, for boards whose UEFI does not write to the card (edk2-a733).
   GRUB starts it and goes on when it ends; docs/UPDATE.md. It keeps two UEFI variables:
     LxKeeps   1 after the first start with it, 2 once a later start has found that: the variables outlive a restart
     LxTry     <id of the try> <how often it was started>
   Command line: "probe", or "try <id>": ends well if the system may be tried once more, and that has been written down.
   Linux only reads them (core/lxupdate.c). No data that changes outside the stack: see count.lds. */
#include <stdint.h>
typedef uint64_t st_t; typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } guid_t;
enum { TRIES = 3, KEEP = 7 };                                     /* kept, readable for the loader and for Linux */
#define ERR(n) (1ull << 63 | (n))
#define AT(p, o) (*(void **)((char *)(p) + (o)))
typedef st_t (*get_t)(const uint16_t *, const guid_t *, uint32_t *, st_t *, void *); typedef st_t (*set_t)(const uint16_t *, const guid_t *, uint32_t, st_t, const void *);
typedef st_t (*handle_t)(void *, const guid_t *, void **);
static const guid_t OURS = { 0x5bc1a733, 0x1c0e, 0x4a7b, { 0x9d, 0x21, 0x6c, 0x78, 0x2d, 0x74, 0x72, 0x79 } }, IMAGE = { 0x5b1b31a1, 0x9562, 0x11d2, { 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
static const uint16_t KEEPS[] = u"LxKeeps", TRY[] = u"LxTry";
typedef struct { uint32_t id, n; } try_t;

static int keep(void *rt, const uint16_t *name, const void *v, st_t n)      /* written, and read back */
{
	uint8_t b[8]; uint32_t attr; st_t m = sizeof b;
	if (((set_t)AT(rt, 88))(name, &OURS, KEEP, n, v) || ((get_t)AT(rt, 72))(name, &OURS, &attr, &m, b) || m != n) return 0;
	for (st_t i = 0; i < n; i++) if (b[i] != ((const uint8_t *)v)[i]) return 0;
	return 1;
}
st_t efi_main(void *image, void *sys)
{
	void *rt = AT(sys, 88), *li; get_t get = (get_t)AT(rt, 72); uint32_t attr;
	if (((handle_t)AT(AT(sys, 96), 152))(image, &IMAGE, &li)) return ERR(3);
	const uint16_t *o = AT(li, 56); uint32_t n = *(uint32_t *)((char *)li + 48) / 2, i = 0;
	while (i < n && o[i] == ' ') i++;
	if (i < n && o[i] == 'p') {
		uint8_t k = 0; st_t m = 1; st_t r = get(KEEPS, &OURS, &attr, &m, &k); if (r || m != 1) k = 0;
		if (k >= 2) return 0;
		k++; return keep(rt, KEEPS, &k, 1) ? 0 : ERR(7);
	}
	if (i >= n || o[i] != 't') return ERR(2);
	while (i < n && o[i] != ' ') i++;
	while (i < n && o[i] == ' ') i++;
	uint32_t id = 0; for (; i < n && o[i] >= '0' && o[i] <= '9'; i++) id = id * 10 + (o[i] - '0');
	if (!id) return ERR(2);
	try_t t; st_t m = sizeof t; if (get(TRY, &OURS, &attr, &m, &t) || m != sizeof t || t.id != id) { t.id = id; t.n = 0; }
	if (t.n >= TRIES) return ERR(21);                              /* enough */
	t.n++; return keep(rt, TRY, &t, sizeof t) ? 0 : ERR(7);
}
