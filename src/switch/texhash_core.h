/* TexMod-compatible texture hash: the pure part, host-testable (tools/texhash_test.c).
   Instrument only: this computes and classifies hashes, it reads no mod file and
   replaces nothing. Original code from the documented format facts: level 0 only,
   the first w*h*bpp/8 contiguous bytes (pitch ignored, as TexMod did), reflected
   CRC-32 polynomial 0xEDB88320, initial value 0xFFFFFFFF, NO final inversion
   (equivalently the bitwise NOT of the standard ZIP CRC32 of the same bytes).
   Facts as published in MikuArt/ds2-mod-loader (MIT, Copyright (c) 2026 MikuArt),
   cross-checked against gwdevhub/gMod (GPL-3.0, facts only, no code copied);
   the original TexMod is closed and nothing was taken from it. */
#pragma once
#include <stdint.h>
#include <stddef.h>

/* Bits per pixel by D3DFORMAT, 0 = not hashed. Deliberately only the formats the
   documented hash table covers; anything else is counted and skipped rather than
   guessed at (the port's pitch_of defaults unknown formats to 4 bytes a pixel,
   which is an allocation choice, not a format fact). */
static inline uint32_t texhash_bpp(uint32_t fmt) {
    switch (fmt) {
    case 0x31545844u: return 4;                    /* DXT1 */
    case 0x32545844u: case 0x33545844u:
    case 0x34545844u: case 0x35545844u: return 8;  /* DXT2/3/4/5 */
    case 20: return 24;                            /* R8G8B8 */
    case 21: case 22: return 32;                   /* A8R8G8B8, X8R8G8B8 */
    case 23: case 24: case 25: case 26:
    case 29: case 30: case 51: return 16;          /* 16-bit colour, A8L8 */
    case 28: case 50: return 8;                    /* A8, L8 */
    case 36: case 113: return 64;                  /* 64-bit */
    default: return 0;
    }
}

/* The TexMod length, integer arithmetic: for DXT sizes that are not a multiple of 4
   this is shorter than the block-padded surface (6x6 DXT1: 18 of 32 bytes), and
   hashing the surface instead would never match a real pack. */
static inline uint64_t texhash_length(uint32_t w, uint32_t h, uint32_t fmt) {
    return (uint64_t)texhash_bpp(fmt) * w * h / 8;
}

enum {
    TEXHASH_OK = 0, TEXHASH_NO_BITS, TEXHASH_CUBE, TEXHASH_USAGE, TEXHASH_BUFFER,
    TEXHASH_DIMS, TEXHASH_FORMAT, TEXHASH_LENGTH
};

/* One decision per texture. usage & 0x601 is render target (1) / dynamic (0x200) /
   autogenerate-mipmaps (0x400), the same mask the texture cap exempts: their level 0
   at first unlock is not a finished image TexMod would have hashed. tight is the
   port's own level-0 allocation (pitch_of * rows_of); a hash length past it, a zero
   length (1x1 DXT1 hashes no bytes and identifies nothing), or an implausible size
   is skipped, never read. */
static inline int texhash_eligible(uint32_t w, uint32_t h, uint32_t fmt, uint32_t usage,
                                   uint32_t cube, uint32_t size, int has_bits, uint64_t tight) {
    if (!has_bits) return TEXHASH_NO_BITS;
    if (cube) return TEXHASH_CUBE;
    if (size) return TEXHASH_BUFFER;
    if (usage & 0x601) return TEXHASH_USAGE;
    if (!w || !h || w > 16384 || h > 16384) return TEXHASH_DIMS;
    if (!texhash_bpp(fmt)) return TEXHASH_FORMAT;
    uint64_t n = texhash_length(w, h, fmt);
    if (!n || n > tight || n > (64ull << 20)) return TEXHASH_LENGTH;
    return TEXHASH_OK;
}

/* Table-driven, built on first call: the caller serialises (texhash.c holds its lock). */
static inline uint32_t texhash_crc(const uint8_t* p, uint64_t n) {
    static uint32_t table[256];
    static int built;
    if (!built) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        built = 1;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (uint64_t i = 0; i < n; i++) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc;  /* no final inversion: that is the TexMod number */
}
