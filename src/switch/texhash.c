/* TexMod hash-log instrument: logging only, no TPF reading, no replacement, no
   promise that either follows. It answers one question on hardware: do the
   level-0 hashes this port computes (texhash_core.h) appear in a player-supplied
   pack's texmod.def hash list? TexMod hashed contiguous bytes on the PC driver
   ignoring pitch; our surfaces are tight, so where the PC padded rows the numbers
   cannot match. Until a logged boot is compared on the desk (tools/texhash_compare.py)
   the match rate is unknown and a loader would be built on a guess.

   Off by default. On only when sdmc:/switch/usm/texmod_hash_log.txt exists before
   launch (checked once, on the first texture); off means zero hashing and no file
   but that one check. On, hashes go to sdmc:/switch/usm/texmod_hashes.txt, overwritten
   each enabled boot, one line per unique (hash, w, h, format), capped, with summary
   lines; the session log gets one line saying so. Game thread, before the texture
   size cap: gl_upload at level 0 (unlock, surface unlock, UpdateTexture; it is
   called even when the cap will upload a smaller level instead), plus the draw-path
   fallback where the port itself uploads level 0 because nothing was ever sent
   (a texture sent from its capped level whose level 0 was never unlocked is not
   covered: its level-0 copy may only be an allocation, GetSurfaceLevel makes one).
   Decided once per Res; a later level-0 unlock is counted, not rehashed, because TexMod hashed
   at first bind and a late fill is exactly what that count is there to reveal. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "d3d9.h"
#include "texhash_core.h"

#define GATE USM_SD_DIR "texmod_hash_log.txt"
#define OUT USM_SD_DIR "texmod_hashes.txt"
#define MAX_UNIQUE 32768u
#define SLOTS 65536u  /* twice the cap: probing stays short */

typedef struct { uint32_t hash, w, h, fmt; int used; } Seen;
static Seen* g_seen;          /* allocated only when enabled */
static FILE* g_out;
static volatile int g_state;           /* 0 unchecked, 1 off, 2 on */
static int g_dirty;           /* counters moved since the last summary */
static uint32_t g_since_summary;
static uint64_t g_bytes;      /* bytes actually hashed */
static uint32_t g_decided, g_hashed, g_unique, g_dup, g_over_cap, g_repeat, g_draw_src;
static uint32_t g_skip[TEXHASH_LENGTH + 1];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* Caller holds g_lock. */
static void summary_locked(const char* why) {
    if (!g_out) return;
    fprintf(g_out,
            "# summary %s: decided=%u hashed=%u unique=%u duplicates=%u over_cap=%u "
            "repeat_level0=%u draw_fallback=%u bytes_hashed=%llu skipped(cube=%u "
            "usage=%u buffer=%u dims=%u format=%u length=%u)%s\n",
            why, g_decided, g_hashed, g_unique, g_dup, g_over_cap, g_repeat, g_draw_src,
            (unsigned long long)g_bytes, g_skip[TEXHASH_CUBE],
            g_skip[TEXHASH_USAGE], g_skip[TEXHASH_BUFFER], g_skip[TEXHASH_DIMS],
            g_skip[TEXHASH_FORMAT], g_skip[TEXHASH_LENGTH],
            g_over_cap ? " TRUNCATED: an absent hash proves nothing" : "");
    fflush(g_out);
    g_dirty = 0;
}

/* Caller holds g_lock. The gate is read once a session, so the file must be there
   before launch; creating it mid-session does nothing until the next boot. */
static int enabled_locked(void) {
    if (g_state) return g_state == 2;
    g_state = 1;
    FILE* f = fopen(GATE, "r");
    if (!f) return 0;
    fclose(f);
    g_seen = calloc(SLOTS, sizeof *g_seen);
    if (!g_seen) return 0;
    mkdir(USM_SD_DIR, 0777);
    g_out = fopen(OUT, "w");
    if (!g_out) { free(g_seen), g_seen = NULL; return 0; }
    fprintf(g_out, "# TexMod hash log: level 0, first w*h*bpp/8 contiguous bytes, "
                   "reflected CRC-32 0xEDB88320 init FFFFFFFF, no final inversion, "
                   "before the texture cap. One line per unique hash+w+h+format, cap %u.\n"
                   "# hash w h format levels usage pool bytes tight source\n", MAX_UNIQUE);
    fflush(g_out);
    g_state = 2;
    vlog("texmod hash log on (%s): hashes to %s, instrument only\n", GATE, OUT);
    return 1;
}

void texhash_note(Res* r, int from_draw) {
    if (!r || g_state == 1) return;  /* off: one int read, no hashing, no I/O */
    if (from_draw && r->texhash_decided) return;  /* the draw path asks often; only an unlock repeat counts */
    pthread_mutex_lock(&g_lock);
    if (!enabled_locked()) { pthread_mutex_unlock(&g_lock); return; }
    if (r->texhash_decided) {
        if (!from_draw) g_repeat++, g_dirty = 1;  /* level 0 unlocked again: a possible late fill */
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (!r->bits[0]) { pthread_mutex_unlock(&g_lock); return; }  /* not filled yet: no decision burned */
    r->texhash_decided = 1;
    g_decided++, g_dirty = 1;
    if (from_draw) g_draw_src++;
    uint64_t tight = (uint64_t)pitch_of(r->fmt, r->w) * rows_of(r->fmt, r->h);
    int why = texhash_eligible(r->w, r->h, r->fmt, r->usage, r->cube, r->size, 1, tight);
    if (why != TEXHASH_OK) {
        g_skip[why]++;
    } else {
        uint64_t n = texhash_length(r->w, r->h, r->fmt);
        uint32_t hash = texhash_crc(r->bits[0], n);
        g_hashed++, g_bytes += n;
        uint32_t i = (hash ^ r->w * 2654435761u ^ r->h * 40503u ^ r->fmt) & (SLOTS - 1);
        while (g_seen[i].used &&
               !(g_seen[i].hash == hash && g_seen[i].w == r->w && g_seen[i].h == r->h && g_seen[i].fmt == r->fmt))
            i = (i + 1) & (SLOTS - 1);
        if (g_seen[i].used) g_dup++;
        else if (g_unique >= MAX_UNIQUE) g_over_cap++;  /* still hashed and counted; only the line is dropped */
        else {
            g_seen[i] = (Seen){hash, r->w, r->h, r->fmt, 1};
            g_unique++;
            fprintf(g_out, "0x%08X %u %u 0x%08X %u 0x%X %u %llu %llu %s\n", hash, r->w, r->h, r->fmt,
                    r->levels, r->usage, r->pool, (unsigned long long)n, (unsigned long long)tight,
                    from_draw ? "draw" : "upload");
            if (!(g_unique & 127)) fflush(g_out);  /* a killed session keeps all but the last burst */
        }
    }
    if (!(g_decided & 511)) summary_locked("periodic");
    pthread_mutex_unlock(&g_lock);
}

/* From gl_present: a summary shortly after the last new texture, so the totals in
   the file are final without a clean-exit hook (there may not be one). */
void texhash_present(void) {
    if (g_state != 2 || ++g_since_summary < 120) return;
    g_since_summary = 0;
    pthread_mutex_lock(&g_lock);
    if (g_dirty) summary_locked("settled");
    pthread_mutex_unlock(&g_lock);
}
