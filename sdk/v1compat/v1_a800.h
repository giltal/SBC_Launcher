/* v1_a800.h - Atari 5200 cartridges of every size. The P4's program starts each .a52 as one of 32 KB (-cart-type 4); others then show the system's own
 * screen. Included before atari800_run.cpp by games.py. Tested by tests/a800_cart.py. */
#pragma once
#include <stdio.h>
#include <string.h>

/* 16 KB come on one chip, at 0x8000, or on two, at 0x4000 and, twice, at 0x8000. The last two bytes are the start address. Below 0x8000: two chips.
 * From there up to 0xa000: one chip if a program can begin with what lies there, else two. Above, both look the same: one. */
static const char *v1_a800_cart_type(const char *file)
{
	FILE *f = fopen(file, "rb"); unsigned char e[2] = { 0, 0 }; long n = 0; int first = 0;
	if (!f) return "4";
	if (!fseek(f, -2, SEEK_END) && fread(e, 1, 2, f) == 2) n = ftell(f);
	if (n == 0x4000 && e[1] >= 0x80 && e[1] < 0xa0 && !fseek(f, ((e[1] << 8) | e[0]) - 0x8000, SEEK_SET)) first = fgetc(f);
	fclose(f);
	if (n != 0x4000) return n == 0x1000 ? "20" : n == 0x2000 ? "19" : n == 0xa000 ? "7" : "4";
	return e[1] >= 0xa0 || (first > 0 && strchr("\x20\x4c\x58\x78\xa0\xa2\xa9\xd8", first)) ? "16" : "6";      /* JSR JMP CLI SEI LDY LDX LDA CLD */
}

#ifndef V1_A800_TEST
extern "C" {
int libatari800_init(int argc, char **argv);
static int v1_a800_init(int argc, char **argv)
{
	for (int i = 1; i + 3 < argc; i++)
		if (!strcmp(argv[1], "-5200") && !strcmp(argv[i], "-cart-type")) argv[i + 1] = (char *)v1_a800_cart_type(argv[i + 3]);
	return libatari800_init(argc, argv);
}
}
#define libatari800_init(n, v) v1_a800_init(n, v)
#endif
