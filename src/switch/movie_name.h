/* Movie names, as BinkOpen_ (bink.c) resolves them, and the startup-logo
   set the QoL "Skip startup logos" row may refuse. Pure string work with
   no port headers, so a host test can include this file as it is.

   The game hands BinkOpen a PC path; the port keeps only the last path
   component, drops one final extension, and opens
   Data/movies/pc/<stem>.dat from the player's own files. The matcher
   below runs that same resolution, so a request is refused exactly when
   it would have opened one of the four startup logo files, whatever
   directory, extension or letter case the game used. Story movies and
   near-miss names never match. The copyright screen is not in the set:
   no movie name or mechanism for it has been identified, so this does
   not claim to skip it. */
#pragma once

#include <stddef.h>

/* The stem buffer BinkOpen_ resolves into. The matcher uses the same size,
   so truncation of an over-long guest name cannot make the two disagree. */
#define USM_MOVIE_STEM_MAX 96

/* The stem of a guest movie path: the part after the last '/' or '\\',
   copied into out (truncated to fit), with one final extension dropped.
   A NULL path, an empty name or a path ending in a separator gives "". */
static inline void usm_movie_stem(const char* path, char* out, size_t n) {
    if (!out || !n) return;
    out[0] = 0;
    if (!path) return;
    const char* b = path;
    for (const char* p = path; *p; p++)
        if (*p == '\\' || *p == '/') b = p + 1;
    size_t i = 0;
    while (b[i] && i + 1 < n) out[i] = b[i], i++;
    out[i] = 0;
    char* dot = NULL;
    for (char* p = out; *p; p++)
        if (*p == '.') dot = p;
    if (dot) *dot = 0;
}

/* ASCII-only case folding: the names are ASCII, and the guest's case must
   not depend on the host locale. */
static inline int usm_movie_name_equal(const char* a, const char* b) {
    for (;; a++, b++) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
}

/* 1 when the guest path resolves to one of the four startup logo movies
   seen in the port's own boot logs, in the order they play. Exact stems
   only: no prefixes, no substrings, no other movie. */
static inline int usm_is_startup_logo_movie(const char* path) {
    static const char* const logos[] = {
        "mlogonosound",
        "ATVI spin logo 640 none",
        "Treyarch_USM_logo",
        "beenox_short",
    };
    char stem[USM_MOVIE_STEM_MAX];
    usm_movie_stem(path, stem, sizeof stem);
    if (!stem[0]) return 0;
    for (size_t i = 0; i < sizeof logos / sizeof *logos; i++)
        if (usm_movie_name_equal(stem, logos[i])) return 1;
    return 0;
}
