/* Prints a frame as hex: espnow_frame <ver> <seq> <rnd> <len>; with -p reads hex and prints what is in it. */
#include "../../core/espnow_frame.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v)
{
    static uint8_t f[EN_MAX_FRAME + 64], d[EN_MAX_LEN + 8], s[6] = { 2, 1, 2, 3, 4, 5 }, t[6] = { 255, 255, 255, 255, 255, 255 };
    if (c == 5) {
        size_t n = (size_t)atoi(v[4]);
        for (size_t i = 0; i < n; i++) d[i] = (uint8_t)(i * 7 + 3);
        n = en_build(f, s, t, (uint16_t)atoi(v[2]), (uint32_t)strtoul(v[3], 0, 0), atoi(v[1]), d, n);
        for (size_t i = 0; i < n; i++) printf("%02x", f[i]);
        puts("");
        return 0;
    }
    size_t n = 0; unsigned b; int ver = 0;
    while (n < sizeof f && scanf("%2x", &b) == 1) f[n++] = (uint8_t)b;
    int k = en_parse(f, n, s, t, &ver, d);
    printf("%d %d ", k, ver);
    for (int i = 0; i < k; i++) printf("%02x", d[i]);
    puts("");
}
