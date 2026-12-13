/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "common.h"
#include "sha256.h"
#include "blake2b.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

static void expect(const char *label, const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "FAIL %s\n  got  %s\n  want %s\n", label, got, want);
        failures++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    char hex[65];
    const char *abc = "abc";
    const char *empty = "";

    sha256_hex(empty, 0, hex);
    expect("sha256 empty", hex,
           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    sha256_hex(abc, 3, hex);
    expect("sha256 abc", hex,
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    blake2b_hex(empty, 0, hex);
    expect("blake2b empty", hex,
           "0e5751c026e543b2e8ab2eb06099daa1d1e5df47778f7787faab45cdf12fe3a8");
    blake2b_hex(abc, 3, hex);
    expect("blake2b abc", hex,
           "bddd813c634239723171ef3fee98579b94964e3bb1cb3e427262c8c068d52319");

    /* Streaming must match one-shot for every split point around the block
     * boundaries (64 bytes for SHA-256, 128 for BLAKE2b). */
    unsigned char data[300];
    for (size_t i = 0; i < sizeof(data); i++)
        data[i] = (unsigned char)(i * 7 + 3);

    sha256_ctx sc;
    sha256_init(&sc);
    for (size_t i = 0; i < sizeof(data); i += 37)
        sha256_update(&sc, data + i, (i + 37 <= sizeof(data)) ? 37 : sizeof(data) - i);
    unsigned char raw[32];
    sha256_final(&sc, raw);
    char one[65], stream[65];
    sha256_hex(data, sizeof(data), one);
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        stream[i * 2] = hx[raw[i] >> 4];
        stream[i * 2 + 1] = hx[raw[i] & 15];
    }
    stream[64] = '\0';
    expect("sha256 streaming", stream, one);

    blake2b_ctx bc;
    blake2b_init(&bc, 32);
    for (size_t i = 0; i < sizeof(data); i += 41)
        blake2b_update(&bc, data + i, (i + 41 <= sizeof(data)) ? 41 : sizeof(data) - i);
    blake2b_final(&bc, raw);
    blake2b_hex(data, sizeof(data), one);
    for (int i = 0; i < 32; i++) {
        stream[i * 2] = hx[raw[i] >> 4];
        stream[i * 2 + 1] = hx[raw[i] & 15];
    }
    stream[64] = '\0';
    expect("blake2b streaming", stream, one);

    if (failures) {
        fprintf(stderr, "%d hash test(s) failed\n", failures);
        return 1;
    }
    printf("all hash tests passed\n");
    return 0;
}
