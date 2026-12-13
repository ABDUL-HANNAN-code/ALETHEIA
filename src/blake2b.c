/* SPDX-License-Identifier: GPL-3.0-or-later */
/* BLAKE2b (RFC 7693), keyless, variable digest length. */
#include "blake2b.h"

#include <string.h>

static const uint64_t IV[8] = {
    0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
    0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
    0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
    0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL
};

static const uint8_t sigma[12][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
    { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
    { 11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4 },
    { 7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8 },
    { 9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13 },
    { 2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9 },
    { 12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11 },
    { 13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10 },
    { 6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5 },
    { 10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0 },
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
    { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 }
};

#define ROTR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

#define G(a, b, c, d, x, y)                 \
    do {                                    \
        v[a] = v[a] + v[b] + (x);           \
        v[d] = ROTR64(v[d] ^ v[a], 32);     \
        v[c] = v[c] + v[d];                 \
        v[b] = ROTR64(v[b] ^ v[c], 24);     \
        v[a] = v[a] + v[b] + (y);           \
        v[d] = ROTR64(v[d] ^ v[a], 16);     \
        v[c] = v[c] + v[d];                 \
        v[b] = ROTR64(v[b] ^ v[c], 63);     \
    } while (0)

static uint64_t load64(const unsigned char *p)
{
    return ((uint64_t)p[0]) | ((uint64_t)p[1] << 8) |
           ((uint64_t)p[2] << 16) | ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) | ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) | ((uint64_t)p[7] << 56);
}

static void compress(blake2b_ctx *c, const unsigned char block[128], int last)
{
    uint64_t v[16], m[16];
    for (int i = 0; i < 8; i++)
        v[i] = c->h[i];
    for (int i = 0; i < 8; i++)
        v[i + 8] = IV[i];
    v[12] ^= c->t[0];
    v[13] ^= c->t[1];
    if (last)
        v[14] = ~v[14];

    for (int i = 0; i < 16; i++)
        m[i] = load64(block + i * 8);

    for (int r = 0; r < 12; r++) {
        G(0, 4, 8, 12, m[sigma[r][0]], m[sigma[r][1]]);
        G(1, 5, 9, 13, m[sigma[r][2]], m[sigma[r][3]]);
        G(2, 6, 10, 14, m[sigma[r][4]], m[sigma[r][5]]);
        G(3, 7, 11, 15, m[sigma[r][6]], m[sigma[r][7]]);
        G(0, 5, 10, 15, m[sigma[r][8]], m[sigma[r][9]]);
        G(1, 6, 11, 12, m[sigma[r][10]], m[sigma[r][11]]);
        G(2, 7, 8, 13, m[sigma[r][12]], m[sigma[r][13]]);
        G(3, 4, 9, 14, m[sigma[r][14]], m[sigma[r][15]]);
    }

    for (int i = 0; i < 8; i++)
        c->h[i] ^= v[i] ^ v[i + 8];
}

void blake2b_init(blake2b_ctx *c, size_t outlen)
{
    memset(c, 0, sizeof(*c));
    c->outlen = (uint8_t)outlen;
    for (int i = 0; i < 8; i++)
        c->h[i] = IV[i];
    c->h[0] ^= 0x01010000ULL ^ (uint64_t)outlen;
}

static void add_counter(blake2b_ctx *c, uint64_t n)
{
    c->t[0] += n;
    if (c->t[0] < n)
        c->t[1]++;
}

void blake2b_update(blake2b_ctx *c, const void *data, size_t len)
{
    const unsigned char *p = data;

    if (c->buflen) {
        size_t take = 128 - c->buflen;
        if (take > len)
            take = len;
        memcpy(c->buf + c->buflen, p, take);
        c->buflen += take;
        p += take;
        len -= take;
        if (c->buflen == 128) {
            add_counter(c, 128);
            compress(c, c->buf, 0);
            c->buflen = 0;
        }
    }

    while (len > 128) {
        add_counter(c, 128);
        compress(c, p, 0);
        p += 128;
        len -= 128;
    }

    if (len) {
        memcpy(c->buf + c->buflen, p, len);
        c->buflen += len;
    }
}

void blake2b_final(blake2b_ctx *c, unsigned char *out)
{
    add_counter(c, (uint64_t)c->buflen);
    memset(c->buf + c->buflen, 0, 128 - c->buflen);
    compress(c, c->buf, 1);

    unsigned char full[64];
    for (int i = 0; i < 8; i++) {
        for (int j = 0; j < 8; j++)
            full[i * 8 + j] = (unsigned char)(c->h[i] >> (8 * j));
    }
    memcpy(out, full, c->outlen);
}

void blake2b_hex(const void *data, size_t len, char out[65])
{
    static const char hexdigits[] = "0123456789abcdef";
    unsigned char digest[64];
    blake2b_ctx c;
    blake2b_init(&c, 32);
    blake2b_update(&c, data, len);
    blake2b_final(&c, digest);
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hexdigits[digest[i] >> 4];
        out[i * 2 + 1] = hexdigits[digest[i] & 15];
    }
    out[64] = '\0';
}
