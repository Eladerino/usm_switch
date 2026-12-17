/* Host test: pass player-supplied packs.  Mutations are in memory only. */
#include "pcpack_directory.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(name, cond) do { \
    printf("  %-28s %s\n", name, (cond) ? "ok" : "FAIL"); \
    if (!(cond)) failures++; } while (0)

int main(int argc, char **argv)
{
    static pcpack_entry entries[PCPACK_MAX_ENTRIES];
    for (int a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb");
        if (!f) { perror(argv[a]); return 2; }
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        uint8_t *d = malloc(n), *m = malloc(n);
        if (!d || !m || fread(d, 1, n, f) != (size_t)n) return 2;
        fclose(f);

        size_t count = 0;
        int rc = pcpack_directory_parse(d, n, entries, PCPACK_MAX_ENTRIES, &count);
        size_t tex = 0;
        for (size_t i = 0; i < count; i++)
            tex += entries[i].type == PCPACK_TEXTURE_TYPE;
        printf("%s: rc=%d entries=%zu textures=%zu\n", argv[a], rc, count, tex);
        CHECK("parses", rc == 0);
        if (rc != 0) continue;
        for (size_t i = 0; i < count; i++)
            if (entries[i].type == PCPACK_TEXTURE_TYPE)
                printf("  tex scan=%d id=0x%08x off=%u size=%u %ux%u fmt=%d lv=%u\n",
                       entries[i].scan_index, entries[i].id, entries[i].offset,
                       entries[i].size, entries[i].width, entries[i].height,
                       entries[i].format, entries[i].levels);

        size_t c;
        CHECK("truncated header", pcpack_directory_parse(d, 400, entries, 8192, &c) == -1);
        CHECK("truncated payload", pcpack_directory_parse(d, n - 4096, entries, 8192, &c) == -1);
        CHECK("empty", pcpack_directory_parse(d, 0, entries, 8192, &c) == -1);
        memcpy(m, d, n); m[28] ^= 0x10;
        CHECK("corrupt base", pcpack_directory_parse(m, n, entries, 8192, &c) == -1);
        memcpy(m, d, n); m[64 + 8 + 4]++; /* count[1] */
        CHECK("corrupt entry count", pcpack_directory_parse(m, n, entries, 8192, &c) == -1);
        memcpy(m, d, n); m[68] = 3; /* count[0]: formula must not be trusted */
        CHECK("unexpected count[0]", pcpack_directory_parse(m, n, entries, 8192, &c) == -1);
        if (tex) {
            /* re-parse clean, then corrupt the first texture in copies */
            pcpack_directory_parse(d, n, entries, 8192, &count);
            const pcpack_entry *t = NULL;
            for (size_t i = 0; i < count; i++)
                if (entries[i].type == PCPACK_TEXTURE_TYPE) { t = &entries[i]; break; }
            uint32_t off = t->offset;
            memcpy(m, d, n); m[off] = 'X';
            CHECK("corrupt DDS magic", pcpack_directory_parse(m, n, entries, 8192, &c) == -1);
            memcpy(m, d, n); m[off + 16] ^= 0x40; /* width */
            CHECK("corrupt DDS width", pcpack_directory_parse(m, n, entries, 8192, &c) == -1);
        }
        free(d); free(m);
    }
    printf(failures ? "FAILURES: %d\n" : "all host checks passed\n", failures);
    return failures != 0;
}
