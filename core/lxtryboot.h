/* Two systems on a card whose firmware chooses by itself (docs/UPDATE.md): autoboot.txt on partition 1 names the partition it starts from, and another one for
 * a single try. Each of these partitions is a FAT with all that the firmware needs. The files that change are shorter than one sector, and only that sector is
 * written: a plug pulled at that moment cannot hurt the file system. Included by lxupdate.c and tests/host/tryboot_test.c. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { TB_LEN = 480 };                                            /* the length of autoboot.txt and user.txt, filled up with empty lines. The firmware reads 512 bytes at most */
typedef struct { int a, normal, once; } tb_auto_t;                /* partition numbers. a: where system a's kernel is: 1 as flashed, 5 after an update */

static uint32_t tb_le(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
/* name: "USER    TXT". -> where its first sector is on fd, -1 = no such file; fs: where the file system begins */
static off_t tb_find(int fd, off_t fs, const char *name, uint32_t *size)
{
	uint8_t b[512], e[512]; if (pread(fd, b, 512, fs) != 512 || b[510] != 0x55 || b[511] != 0xAA || tb_le(b + 11, 2) != 512 || !b[13]) return -1;
	uint32_t spc = b[13], res = tb_le(b + 14, 2), fats = b[16], root = tb_le(b + 17, 2), per = tb_le(b + 22, 2), all = tb_le(b + 19, 2); if (!per) per = tb_le(b + 36, 4);
	if (!all) all = tb_le(b + 32, 4);
	uint32_t data = res + fats * per + (root * 32 + 511) / 512, cl = root ? 0 : tb_le(b + 44, 4), n = root ? (root * 32 + 511) / 512 : spc, at = root ? res + fats * per : data + (cl - 2) * spc;
	bool f32 = !root; if (data >= all) return -1;
	for (int hops = 0; hops < 1000; hops++) {
		for (uint32_t s = 0; s < n; s++) {
			if (pread(fd, e, 512, fs + (off_t)(at + s) * 512) != 512) return -1;
			for (int i = 0; i < 512; i += 32) {
				if (!e[i]) return -1;
				if (e[i] == 0xE5 || e[i + 11] & 0x18 || memcmp(e + i, name, 11)) continue;      /* deleted, a folder, a label or a part of a long name */
				uint32_t c = tb_le(e + i + 26, 2) | (f32 ? tb_le(e + i + 20, 2) << 16 : 0); *size = tb_le(e + i + 28, 4);
				if (c < 2 || data + (c - 1) * spc > all) return -1;
				return fs + (off_t)(data + (c - 2) * spc) * 512;
			}
		}
		if (!f32 || pread(fd, e, 512, fs + (off_t)(res + cl / 128) * 512) != 512) return -1;
		cl = tb_le(e + cl % 128 * 4, 4) & 0x0FFFFFFF; if (cl < 2 || cl >= 0x0FFFFFF8) return -1;
		at = data + (cl - 2) * spc;
	}
	return -1;
}
/* On a GPT boot_partition=N is not the partition's number: the firmware counts only those of the kinds it looks for FAT in ("Microsoft basic data", "EFI system").
 * On our card these are 1 boot, 4 sd (exFAT, but of that kind), 5 and 7, so N is 1, 2, 3 and 4. Seen on a Pi 4: with N = 7 it started partition 1.
 * And one of them without a sound first sector makes all after it impossible to start: 4 did not work while 5 was empty. */
static bool tb_fat(const uint8_t *b) { return b[510] == 0x55 && b[511] == 0xAA && tb_le(b + 11, 2) == 512 && b[13]; }
static int tb_number(int part) { return part == 5 ? 3 : part == 7 ? 4 : part; }
static int tb_part(int number) { return number == 3 ? 5 : number == 4 ? 7 : number; }      /* 5 and 7 stay: written by a system before 2027 */
static void tb_make(char t[512], tb_auto_t a)
{
	char x[300]; int n = snprintf(x, sizeof x, "# lx-slots-1 a=%d\n[all]\ntryboot_a_b=1\nboot_partition=%d\n[tryboot]\nboot_partition=%d\n", a.a, tb_number(a.normal), tb_number(a.once));
	memset(t, 0, 512); memset(t, '\n', TB_LEN); memcpy(t, x, n);
}
static bool tb_read(const char *b, uint32_t size, tb_auto_t *a)
{
	char t[513]; if (size > 512) size = 512; memcpy(t, b, size); t[size] = 0; *a = (tb_auto_t){ 1, 1, 1 };
	if (sscanf(t, "# lx-slots-1 a=%d", &a->a) != 1) return false;
	int *to = &a->normal; char *at = t, *l; while ((l = strsep(&at, "\n"))) { if (*l == '[') to = !strncmp(l, "[tryboot]", 9) ? &a->once : &a->normal; else if (!strncmp(l, "boot_partition=", 15)) *to = tb_part(atoi(l + 15)); }
	return (a->a == 1 || a->a == 5) && a->normal > 0 && a->once > 0;
}
/* The first words of cmdline.txt say which system the kernel goes on with. false: they are not ours */
static bool tb_cmdline(char *b, char slot)
{
	if (strncmp(b, "root=/dev/mmcblk0p", 18) || (b[18] != '2' && b[18] != '6') || strncmp(b + 19, " lx.slot=", 9) || (b[28] != 'a' && b[28] != 'b')) return false;
	b[18] = slot == 'b' ? '6' : '2'; b[28] = slot; return true;
}
/* The user's file, size bytes of it, as it goes over the TB_LEN bytes of the other one. Without its empty lines: the file on the card is filled up with them, and what somebody
   adds at its end comes after all those. false: it was cut */
static bool tb_user(char to[512], const char *from, uint32_t size)
{
	uint32_t n = 0, i = 0; memset(to, 0, 512); memset(to, '\n', TB_LEN);
	while (i < size) {
		uint32_t e = i; while (e < size && from[e] != '\n') e++;
		uint32_t l = e - i; if (l && from[e - 1] == '\r') l--;
		if (n + l + 1 > TB_LEN) return false;                     /* no half line */
		if (l) { memcpy(to + n, from + i, l); n += l + 1; }
		i = e + 1;
	}
	return true;
}
