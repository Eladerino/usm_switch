/* Installed-language choice: the pure part of the overlay's Language row.
   The mechanism itself is older than the row (shims_misc.c): at boot,
   language.txt holds one number, 0..4, the game's own Settings\Language;
   the text for it comes from Data/usm_lt<letter>.usm, which only that
   language's PC install has, and a missing file falls back to English.
   Label order is the Vita Settings menu's (src/vita/settings.c), the same
   files and numbers: 0 English, 1 French, 2 German, 3 Spanish, 4 Italian,
   letters "efgsi" as shims_misc.c spells them.
   Kept free of Switch headers so the enumeration, fallback and file
   contents can be host-tested with fake listings. The caller does the
   file-presence checks through map_path, exactly as the boot check does,
   so a language is only offered when the boot check would accept it. */
#pragma once
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define USM_LANGUAGE_COUNT 5

static inline const char* usm_language_label(int id) {
    static const char* labels[USM_LANGUAGE_COUNT] = {"English", "French", "German", "Spanish", "Italian"};
    return id >= 0 && id < USM_LANGUAGE_COUNT ? labels[id] : "";
}

/* The game path the boot check looks for, before map_path. 1 when written. */
static inline int usm_language_game_path(char* out, size_t n, int id) {
    if (!out || !n || id < 0 || id >= USM_LANGUAGE_COUNT) return 0;
    int w = snprintf(out, n, "Data/usm_lt%c.usm", "efgsi"[id]);
    return w >= 0 && w < (int)n;
}

/* The ids whose files are present, in id order. Returns how many. */
static inline int usm_language_installed(const int present[USM_LANGUAGE_COUNT], int ids[USM_LANGUAGE_COUNT]) {
    int count = 0;
    for (int id = 0; id < USM_LANGUAGE_COUNT; id++)
        if (present[id]) ids[count++] = id;
    return count;
}

/* language.txt as the boot reader takes it (fscanf "%d", anything else or
   out of 0..4 means English): leading space and trailing text are fine,
   no number at all is English. strtol rather than %d only so a huge
   hand-edited number clamps instead of overflowing. */
static inline int usm_language_parse(const char* text) {
    if (!text) return 0;
    char* end = NULL;
    long v = strtol(text, &end, 10);
    if (end == text || v < 0 || v >= USM_LANGUAGE_COUNT) return 0;
    return (int)v;
}

/* Which installed position the row starts on. saved is the language.txt
   number, or -1 when there is no file. The saved language when it is
   installed; else English when it is (the boot fallback); else the first
   installed one, so a French-only install shows French rather than a
   language it does not have. -1 when nothing is installed. */
static inline int usm_language_position(const int* ids, int count, int saved) {
    if (count <= 0) return -1;
    for (int i = 0; i < count; i++)
        if (ids[i] == saved) return i;
    for (int i = 0; i < count; i++)
        if (ids[i] == 0) return i;
    return 0;
}

/* language.txt contents for an id: the one number the boot reader scans,
   newline-ended like resolution.txt. 1 when written; a bad id writes
   nothing, so a caller bug cannot put a number in the file that the boot
   reader would silently turn into English. */
static inline int usm_language_format(char* out, size_t n, int id) {
    if (!out || !n || id < 0 || id >= USM_LANGUAGE_COUNT) return 0;
    int w = snprintf(out, n, "%d\n", id);
    return w >= 0 && w < (int)n;
}
