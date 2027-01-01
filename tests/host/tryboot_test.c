/* core/lxtryboot.h: finds files in a FAT image, and what autoboot.txt, cmdline.txt and user.txt become.
 *   tryboot_test <image> <offset> <NAME    EXT>    prints the file's first sector, as far as it is the file's; exit code 1: not there
 *   tryboot_test                                   the texts */
#define _GNU_SOURCE
#include "../../core/lxtryboot.h"
#include <fcntl.h>
#define OK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(int c, char **v)
{
	char b[512], d[512]; tb_auto_t a; uint32_t n = 0;
	if (c == 4) {
		int fd = open(v[1], O_RDONLY); off_t at = tb_find(fd, atoll(v[2]), v[3], &n);
		if (at < 0 || pread(fd, b, 512, at) != 512) return 1;
		fwrite(b, 1, n < 512 ? n : 512, stdout); return 0;
	}
	static const char flashed[] = "# lx-slots-1 a=1\n[all]\ntryboot_a_b=1\n[tryboot]\nboot_partition=1\n\n\n";
	OK(tb_read(flashed, sizeof flashed - 1, &a) && a.a == 1 && a.normal == 1 && a.once == 1);
	for (int x = 1; x < 8; x += 2) for (int y = 1; y < 8; y += 2) if (x != 3 && y != 3) {      /* 3 is no kernel's */
		tb_make(b, (tb_auto_t){ x < 5 ? 1 : 5, x, y });
		OK(tb_read(b, TB_LEN, &a) && a.a == (x < 5 ? 1 : 5) && a.normal == x && a.once == y);
		OK(strstr(b, "[all]\ntryboot_a_b=1\nboot_partition=") && strlen(b) == TB_LEN && !b[511]);
	}
	uint8_t f[512] = { 0 }; OK(!tb_fat(f)); f[510] = 0x55; f[511] = 0xAA; f[12] = 2; f[13] = 4; OK(tb_fat(f));
	/* the firmware counts only partitions of the kinds it knows: 7 is its fourth */
	tb_make(b, (tb_auto_t){ 5, 5, 7 }); OK(strstr(b, "[all]\ntryboot_a_b=1\nboot_partition=3\n[tryboot]\nboot_partition=4\n"));
	static const char before[] = "# lx-slots-1 a=1\n[all]\ntryboot_a_b=1\nboot_partition=1\n[tryboot]\nboot_partition=7\n"; OK(tb_read(before, sizeof before - 1, &a) && a.normal == 1 && a.once == 7);
	OK(!tb_read("[all]\ntryboot_a_b=1\n", 20, &a) && !tb_read("", 0, &a) && !tb_read("# lx-slots-1 a=3\n", 17, &a));

	strcpy(b, "root=/dev/mmcblk0p2 lx.slot=a rootfstype=squashfs"); strcpy(d, b);
	OK(tb_cmdline(b, 'b') && !strcmp(b, "root=/dev/mmcblk0p6 lx.slot=b rootfstype=squashfs"));
	OK(tb_cmdline(b, 'b') && tb_cmdline(b, 'a') && !strcmp(b, d));
	strcpy(b, "root=PARTUUID=1234 lx.slot=a and so on"); strcpy(d, b); OK(!tb_cmdline(b, 'b') && !strcmp(b, d));

	OK(tb_user(b, "cmdline=shell.txt", 17) && !strncmp(b, "cmdline=shell.txt\n\n", 19) && strlen(b) == TB_LEN);
	OK(tb_user(b, "", 0) && b[0] == '\n' && b[TB_LEN - 1] == '\n' && !b[TB_LEN]);
	char w[1024]; memset(w, '\n', sizeof w); memcpy(w, "# mine\r\n", 8); memcpy(w + TB_LEN, "dtparam=cooling_fan\n", 20);      /* added behind the empty lines: it was lost on the Pi 5, 2027-01-01 */
	OK(tb_user(b, w, TB_LEN + 20) && !strncmp(b, "# mine\ndtparam=cooling_fan\n\n", 28) && strlen(b) == TB_LEN);
	char l[600]; memset(l, 'x', sizeof l); l[100] = '\n'; OK(!tb_user(b, l, 512) && b[99] == 'x' && b[101] == '\n' && b[TB_LEN - 1] == '\n');
	puts("ok"); return 0;
}
