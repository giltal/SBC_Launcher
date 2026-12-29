/* ESP-NOW packets as they are on the air: an 802.11 action frame, vendor specific, with Espressif's number.
 * Version 1 has one element of up to 250 bytes; version 2 has up to six, all but the last marked "more".
 * The form is as in RPINOW (https://github.com/chrmlinux/RPINOW, MIT, (c) 2026 chrmlinux). */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define EN_MAX_LEN    1470
#define EN_V1_LEN     250
#define EN_HDR        24                         /* 802.11 header */
#define EN_ELEM       250                        /* data in one element */
#define EN_MAX_FRAME  (EN_HDR + 8 + 6 * 7 + EN_MAX_LEN)

/* Returns the frame's length, 0 = too much data or wrong version. */
static inline size_t en_build(uint8_t *f, const uint8_t src[6], const uint8_t dst[6], uint16_t seq, uint32_t rnd,
                              int ver, const void *data, size_t len)
{
    static const uint8_t oui[3] = { 0x18, 0xfe, 0x34 };
    if ((ver != 1 && ver != 2) || len > (ver == 1 ? EN_V1_LEN : EN_MAX_LEN)) return 0;
    const uint8_t *d = data;
    uint8_t *p = f;
    *p++ = 0xd0; *p++ = 0; *p++ = 0; *p++ = 0;   /* action; duration */
    memcpy(p, dst, 6); p += 6;
    memcpy(p, src, 6); p += 6;
    memset(p, 0xff, 6); p += 6;                  /* no network */
    *p++ = (uint8_t)(seq << 4); *p++ = (uint8_t)(seq >> 4);
    *p++ = 0x7f; memcpy(p, oui, 3); p += 3;
    memcpy(p, &rnd, 4); p += 4;
    do {
        size_t n = len > EN_ELEM ? EN_ELEM : len;
        len -= n;
        *p++ = 0xdd; *p++ = (uint8_t)(5 + n); memcpy(p, oui, 3); p += 3;
        *p++ = 4; *p++ = ver == 1 ? 1 : (uint8_t)(2 | (len ? 0x10 : 0));
        memcpy(p, d, n); p += n; d += n;
    } while (len);
    return (size_t)(p - f);
}

/* Puts the data of a received frame into out (EN_MAX_LEN bytes). Returns its length, -1 = not ESP-NOW or broken. */
static inline int en_parse(const uint8_t *f, size_t len, uint8_t src[6], uint8_t dst[6], int *ver, uint8_t *out)
{
    static const uint8_t oui[3] = { 0x18, 0xfe, 0x34 };
    if (len < EN_HDR + 15 || (f[0] & 0xfc) != 0xd0 || f[EN_HDR] != 0x7f || memcmp(f + EN_HDR + 1, oui, 3)) return -1;
    size_t o = EN_HDR + 8, n = 0;
    for (;;) {
        if (len < o + 7 || f[o] != 0xdd || f[o + 1] < 5 || len < o + 2 + f[o + 1]) return -1;
        size_t k = f[o + 1] - 5u;
        int v = f[o + 6] & 15;
        if (memcmp(f + o + 2, oui, 3) || f[o + 5] != 4 || (v != 1 && v != 2) || n + k > EN_MAX_LEN) return -1;
        memcpy(out + n, f + o + 7, k);
        n += k;
        *ver = v;
        if (!(f[o + 6] & 0x10)) break;
        o += 7 + k;
    }
    memcpy(dst, f + 4, 6);
    memcpy(src, f + 10, 6);
    return (int)n;
}
