/* Read-only PCPACK directory parser, derived 2026-12-15 from the player's
 * own held packs with a strict DDS scan as ground truth.  No third-party
 * parser code or format constants.  See ../RECORD.md for evidence/limits.
 *
 * Contract: any structural, bounds, overlap, subtable or DDS mismatch
 * rejects the whole directory (return -1) and the caller must fall back
 * to the existing DDS scan, then to original procedural art.  Nothing is
 * written, repacked, or allocated.  Entries carry 32-bit ids, not names:
 * no in-pack name mapping was validated.
 */
#ifndef PCPACK_DIRECTORY_H
#define PCPACK_DIRECTORY_H

#include <stddef.h>
#include <stdint.h>

#define PCPACK_TEXTURE_TYPE 6u
#define PCPACK_MAX_ENTRIES 8192u

enum pcpack_dds_format {
    PCPACK_DDS_NONE = 0,
    PCPACK_DDS_DXT1,
    PCPACK_DDS_DXT3,
    PCPACK_DDS_DXT5,
    PCPACK_DDS_BGRA32 /* null-FourCC one-pixel ramps */
};

typedef struct {
    uint32_t id;
    uint32_t type;
    uint32_t offset; /* absolute, payload base already added */
    uint32_t size;
    int32_t scan_index; /* DDS file order for textures, -1 otherwise */
    uint32_t width;     /* textures only, 0 otherwise */
    uint32_t height;
    uint32_t levels;
    int format; /* enum pcpack_dds_format */
} pcpack_entry;

/* 0 on success (*count entries written), -1 directory rejected (use the
 * scan), -2 caller buffer too small (*count = entries needed). */
int pcpack_directory_parse(const uint8_t *data, size_t len,
                           pcpack_entry *out, size_t cap, size_t *count);

/* Find a texture by id, requiring the expected dimensions/format.
 * NULL if absent or mismatched; caller then tries scan index. */
const pcpack_entry *pcpack_find_texture(const pcpack_entry *entries,
                                        size_t count, uint32_t id,
                                        uint32_t width, uint32_t height,
                                        int format);

#endif
