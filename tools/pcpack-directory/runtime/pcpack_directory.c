#include "pcpack_directory.h"

#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static uint64_t level_bytes(int fmt, uint32_t w, uint32_t h)
{
    if (fmt == PCPACK_DDS_BGRA32)
        return (uint64_t)w * h * 4;
    uint64_t blocks = (uint64_t)((w + 3) / 4 ? (w + 3) / 4 : 1) *
                      ((h + 3) / 4 ? (h + 3) / 4 : 1);
    return blocks * (fmt == PCPACK_DDS_DXT1 ? 8 : 16);
}

/* Strict standard-DDS validation, identical in intent to the desk scanner:
 * the linear-size field must equal the computed level 0, and the only
 * uncompressed shape accepted is the observed null-FourCC BGRA ramp. */
static int validate_dds(const uint8_t *d, size_t len, uint32_t off,
                        pcpack_entry *e, uint64_t *total)
{
    if ((uint64_t)off + 128 > len || memcmp(d + off, "DDS ", 4) != 0)
        return -1;
    const uint8_t *h = d + off;
    uint32_t flags = rd32(h + 8), height = rd32(h + 12), width = rd32(h + 16);
    uint32_t linear = rd32(h + 20), depth = rd32(h + 24), mips = rd32(h + 28);
    if (rd32(h + 4) != 124 || rd32(h + 76) != 32)
        return -1;
    if (!width || !height || width > 8192 || height > 8192 || depth > 1)
        return -1;
    uint32_t maxdim = width > height ? width : height, chain = 0;
    while ((1u << chain) <= maxdim)
        chain++;
    if (mips > chain)
        return -1;

    uint32_t pf = rd32(h + 80);
    int fmt;
    if (pf & 0x4) { /* DDPF_FOURCC */
        if (memcmp(h + 84, "DXT1", 4) == 0) fmt = PCPACK_DDS_DXT1;
        else if (memcmp(h + 84, "DXT3", 4) == 0) fmt = PCPACK_DDS_DXT3;
        else if (memcmp(h + 84, "DXT5", 4) == 0) fmt = PCPACK_DDS_DXT5;
        else return -1;
    } else if (rd32(h + 84) == 0 && (pf & 0x40) && rd32(h + 88) == 32 &&
               rd32(h + 92) == 0x00FF0000u && rd32(h + 96) == 0x0000FF00u &&
               rd32(h + 100) == 0x000000FFu && rd32(h + 104) == 0xFF000000u) {
        fmt = PCPACK_DDS_BGRA32;
    } else {
        return -1;
    }
    if ((flags & 0x00080000u) && linear != level_bytes(fmt, width, height))
        return -1;

    uint32_t levels = mips ? mips : 1, w = width, hh = height;
    uint64_t payload = 0;
    for (uint32_t i = 0; i < levels; i++) {
        payload += level_bytes(fmt, w, hh);
        w = w / 2 ? w / 2 : 1;
        hh = hh / 2 ? hh / 2 : 1;
    }
    *total = 128 + payload;
    if ((uint64_t)off + *total > len)
        return -1;
    e->width = width;
    e->height = height;
    e->levels = levels;
    e->format = fmt;
    return 0;
}

int pcpack_directory_parse(const uint8_t *d, size_t len,
                           pcpack_entry *out, size_t cap, size_t *count)
{
    if (!d || !count || len < 768)
        return -1;
    *count = 0;
    if (rd32(d + 24) != 48)
        return -1;
    uint32_t base = rd32(d + 28);
    if ((uint64_t)base != 48ull + rd32(d + 56) || base < 768 || base > len ||
        rd32(d + 60) != 0xFFFF)
        return -1;

    uint32_t counts[15];
    for (int i = 0; i < 15; i++) {
        uint32_t raw = rd32(d + 64 + i * 8 + 4);
        if (rd32(d + 64 + i * 8) != 0 || raw >> 24 != 1)
            return -1;
        counts[i] = raw & 0xFFFFFF;
    }
    uint32_t n = counts[1], ntex = counts[2];
    if (n > PCPACK_MAX_ENTRIES || n > len / 16 || ntex > n)
        return -1;
    if (n > cap) {
        *count = n;
        return -2;
    }
    if (!out && n)
        return -1;

    /* count[0] element size inferred from two observed values (0 and 11);
     * everything below must validate or the whole directory is rejected. */
    uint64_t start = 768 + (((uint64_t)counts[0] * 4 + 7) & ~7ull);
    uint64_t sub = start + (uint64_t)n * 16;
    if (sub + (uint64_t)ntex * 12 > base)
        return -1;

    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *r = d + start + (uint64_t)i * 16;
        pcpack_entry *e = &out[i];
        memset(e, 0, sizeof *e);
        e->id = rd32(r);
        e->type = rd32(r + 4);
        uint64_t off = (uint64_t)base + rd32(r + 8);
        e->size = rd32(r + 12);
        e->scan_index = -1;
        if (!e->size || off < base || off + e->size > len || off > 0xFFFFFFFFull)
            return -1;
        e->offset = (uint32_t)off;
    }
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = i + 1; j < n; j++)
            if ((uint64_t)out[i].offset < (uint64_t)out[j].offset + out[j].size &&
                (uint64_t)out[j].offset < (uint64_t)out[i].offset + out[i].size)
                return -1;

    uint32_t seen = 0;
    for (uint32_t i = 0; i < n; i++) {
        pcpack_entry *e = &out[i];
        if (e->type != PCPACK_TEXTURE_TYPE)
            continue;
        if (seen >= ntex)
            return -1;
        const uint8_t *s = d + sub + (uint64_t)seen * 12;
        if (rd32(s) != e->id || rd32(s + 8) != e->offset - base ||
            e->size >= (1u << 24) || rd32(s + 4) != ((e->size << 8) | 1))
            return -1;
        uint64_t total;
        if (validate_dds(d, len, e->offset, e, &total) != 0 || total != e->size)
            return -1;
        seen++;
    }
    if (seen != ntex)
        return -1;

    for (uint32_t i = 0; i < n; i++) {
        if (out[i].type != PCPACK_TEXTURE_TYPE)
            continue;
        int idx = 0;
        for (uint32_t j = 0; j < n; j++)
            if (out[j].type == PCPACK_TEXTURE_TYPE &&
                out[j].offset < out[i].offset)
                idx++;
        out[i].scan_index = idx;
    }
    *count = n;
    return 0;
}

const pcpack_entry *pcpack_find_texture(const pcpack_entry *entries,
                                        size_t count, uint32_t id,
                                        uint32_t width, uint32_t height,
                                        int format)
{
    for (size_t i = 0; i < count; i++) {
        const pcpack_entry *e = &entries[i];
        if (e->type == PCPACK_TEXTURE_TYPE && e->id == id &&
            e->width == width && e->height == height && e->format == format)
            return e;
    }
    return NULL;
}
