/* Host test for src/switch/texhash_core.h. Synthetic bytes only, no mod files.
   Expected hashes are the desk prototype's (texmod_hash: NOT of the standard
   ZIP CRC32 of the first w*h*bpp/8 bytes) for the same fixtures.
     cc -std=gnu11 -Wall -Wextra -O2 -o /tmp/texhash_test tools/texhash_test.c && /tmp/texhash_test */
#include <stdio.h>
#include <string.h>
#include "../src/switch/texhash_core.h"

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) fails++, printf("FAIL %s\n", name); } while (0)
#define DXT1 0x31545844u
#define DXT5 0x35545844u

int main(void) {
    /* the standard CRC32 check value, un-inverted: ~0xCBF43926 */
    CHECK("crc known vector", texhash_crc((const uint8_t*)"123456789", 9) == 0x340BC6D9u);
    CHECK("crc empty is init", texhash_crc((const uint8_t*)"", 0) == 0xFFFFFFFFu);

    uint8_t data[1024];
    for (int i = 0; i < 1024; i++) data[i] = (uint8_t)i;
    /* prototype: 32x32 DXT1 hashes 512 bytes; bytes past level 0's length are not read */
    CHECK("level0 length 32x32 DXT1", texhash_length(32, 32, DXT1) == 512);
    CHECK("hash equals un-inverted CRC32", texhash_crc(data, 512) == 0xE39ECA89u);
    CHECK("not the ZIP CRC32", texhash_crc(data, 512) != 0x1C613576u);
    uint8_t changed[1024];
    memcpy(changed, data, sizeof data), changed[512] ^= 0xFF;  /* a mip byte, in effect */
    CHECK("past length ignored", texhash_crc(changed, texhash_length(32, 32, DXT1)) == 0xE39ECA89u);
    changed[0] ^= 0xFF;
    CHECK("inside length seen", texhash_crc(changed, 512) != 0xE39ECA89u);

    /* 6x6 DXT1: 18 bytes hashed of a 32-byte block-padded surface */
    CHECK("6x6 DXT1 length 18", texhash_length(6, 6, DXT1) == 18);
    CHECK("6x6 DXT1 hash", texhash_crc(data, 18) == 0x230A807Au);
    CHECK("6x6 eligible against tight 32", texhash_eligible(6, 6, DXT1, 0, 0, 0, 1, 32) == TEXHASH_OK);

    /* pitch caveat, prototype fixture: same 4x2 BGRA image, tight vs padded rows */
    uint8_t tight[32], padded[64] = {0};
    for (int i = 0; i < 32; i++) tight[i] = (uint8_t)i;
    memcpy(padded, tight, 16), memcpy(padded + 32, tight + 16, 16);
    CHECK("tight hash", texhash_crc(tight, texhash_length(4, 2, 21)) == 0x6ED98175u);
    CHECK("padded differs", texhash_crc(padded, texhash_length(4, 2, 21)) == 0x76C53747u);

    /* the whole bpp table, and unknowns stay unknown */
    static const struct { uint32_t fmt, bpp; } table[] = {
        {20,24},{21,32},{22,32},{23,16},{24,16},{25,16},{26,16},{28,8},{29,16},{30,16},
        {36,64},{50,8},{51,16},{113,64},{0x31545844u,4},{0x32545844u,8},{0x33545844u,8},
        {0x34545844u,8},{0x35545844u,8}};
    for (unsigned i = 0; i < sizeof table / sizeof *table; i++)
        CHECK("bpp table", texhash_bpp(table[i].fmt) == table[i].bpp);
    CHECK("bpp unknown 75 (D24S8)", texhash_bpp(75) == 0);
    CHECK("bpp unknown 0", texhash_bpp(0) == 0);
    CHECK("bpp near-miss FourCC", texhash_bpp(0x36545844u) == 0);
    CHECK("length 64-bit no overflow", texhash_length(4096, 4096, 21) == (64ull << 20));
    CHECK("length DXT5", texhash_length(512, 256, DXT5) == 131072);

    /* eligibility: every exclusion the instrument promises */
    CHECK("ok plain", texhash_eligible(256, 256, DXT1, 0, 0, 0, 1, 32768) == TEXHASH_OK);
    CHECK("ok other usage bits", texhash_eligible(256, 256, DXT1, 0x8, 0, 0, 1, 32768) == TEXHASH_OK);
    CHECK("no bits", texhash_eligible(256, 256, DXT1, 0, 0, 0, 0, 32768) == TEXHASH_NO_BITS);
    CHECK("cube", texhash_eligible(256, 256, DXT1, 0, 1, 0, 1, 32768) == TEXHASH_CUBE);
    CHECK("buffer", texhash_eligible(256, 256, DXT1, 0, 0, 4096, 1, 32768) == TEXHASH_BUFFER);
    CHECK("render target", texhash_eligible(256, 256, 21, 0x1, 0, 0, 1, 262144) == TEXHASH_USAGE);
    CHECK("dynamic", texhash_eligible(256, 256, DXT1, 0x200, 0, 0, 1, 32768) == TEXHASH_USAGE);
    CHECK("autogen mips", texhash_eligible(256, 256, DXT1, 0x400, 0, 0, 1, 32768) == TEXHASH_USAGE);
    CHECK("zero width", texhash_eligible(0, 256, DXT1, 0, 0, 0, 1, 32768) == TEXHASH_DIMS);
    CHECK("huge width", texhash_eligible(32768, 8, DXT1, 0, 0, 0, 1, 1ull << 30) == TEXHASH_DIMS);
    CHECK("unknown format", texhash_eligible(256, 256, 75, 0, 0, 0, 1, 262144) == TEXHASH_FORMAT);
    CHECK("length past allocation", texhash_eligible(256, 256, 21, 0, 0, 0, 1, 1024) == TEXHASH_LENGTH);
    CHECK("zero length 1x1 DXT1", texhash_eligible(1, 1, DXT1, 0, 0, 0, 1, 8) == TEXHASH_LENGTH);
    CHECK("over size cap", texhash_eligible(8192, 8192, 21, 0, 0, 0, 1, 256ull << 20) == TEXHASH_LENGTH);
    CHECK("at size cap", texhash_eligible(4096, 4096, 21, 0, 0, 0, 1, 64ull << 20) == TEXHASH_OK);

    printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
