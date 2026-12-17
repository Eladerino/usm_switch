/* Read-only mods overlay.
 *
 * Players install replacement game files themselves, one folder per mod:
 *
 *   sdmc:/switch/usm/mods/white-webs/Data/packs/pc/<the pack file>
 *   sdmc:/switch/usm/mods/my-music/Data/Sound/PC/STREAMS/STREAMS_MUSIC.WBK
 *
 * Only a mod's Data/ subtree is read, and only regular files in it. A
 * folder whose name ends in .disabled is skipped; the settings.ini mods=
 * key turns the whole feature off. Both apply at the next boot: there is
 * no hot reload, because packs are streamed and held open.
 *
 * The load-bearing part is intent (mods_overlay.h). map_path() is also
 * used for write-capable opens, deletes, mkdir/rmdir and enumeration, so
 * a naive "check mods/ first" patch could hand a mod file to a guest
 * write or delete. Here only MAP_READ can receive a mod path, and plain
 * map_path() defaults to MAP_WRITE. Enumeration keeps listing the real
 * directory in version 1, so replacing a file the game asks for by name
 * works and adding a file it would only find by listing a folder does not.
 *
 * Never overridden, by the Data/ restriction rather than a blocklist:
 * USM.exe, saves in either root, settings/registry/resolution and the
 * other port files, logs, the shader cache, port assets outside Data/,
 * directories, and absolute save:/ paths. An absolute romfs:/Data/...
 * read is the same file by another name and goes through the same lookup.
 *
 * The index is built once at boot (directory entries only, no file reads)
 * and is immutable afterwards, so guest threads need no lock: a miss is
 * one hash lookup and no extra stat, which matters in a streaming game
 * that probes many files that do not exist. An absent mods folder, which
 * is most players, is one failed opendir and then completely inert.
 * Folder names sort case-insensitively and the later name wins a conflict,
 * so 10-base and 20-tweak read the way players expect. Whole files only:
 * two mods that replace the same pack cannot be combined.
 */
#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "mods_overlay.h"

void vlog(const char* fmt, ...); /* rt_switch.c; declared here so this file host-tests alone */

typedef struct {
    char* key;  /* Data/... relative path, lowercased, forward slashes */
    char* path; /* the real path as found on the card, player case kept */
    char* mod;  /* winning folder name, for the log */
    int served, write_noted, fit_noted; /* log-once flags, atomic exchange */
} ModEntry;

static ModEntry* s_entries;
static int s_count, s_cap;
static int* s_slots; /* open addressing over s_entries, -1 = empty */
#define MODS_SLOTS 8192 /* twice MODS_MAX_FILES */
static int s_enabled = 1, s_folders, s_disabled, s_conflicts, s_ignored, s_rejected, s_scanned;
static int s_cap_noted; /* bit per cap, so each is logged once */
enum { CAP_FOLDERS = 1, CAP_FILES = 2, CAP_DEPTH = 4, CAP_SCAN = 8 };

static void cap_note(int bit, const char* what, int cap) {
    if (s_cap_noted & bit) return;
    s_cap_noted |= bit;
    vlog("mods: %s cap (%d) hit, keeping what was indexed\n", what, cap);
}

static char* xstrdup(const char* s) {
    size_t n = strlen(s) + 1;
    char* d = malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}

static void lower_into(char* out, const char* s) {
    for (; *s; s++, out++) *out = (char)tolower((unsigned char)*s);
    *out = 0;
}

/* A relative path the overlay will touch: no empty, . or .. segment, no
   colon, wildcard, backslash or control character, no leading or trailing
   slash. Scanned paths are built by walking down from the mods root, so
   they cannot escape by construction; the guest side is where this earns
   its keep, and a rejected guest path simply falls through to the real
   mapping exactly as before this feature. */
static int valid_rel(const char* s) {
    if (!*s || *s == '/') return 0;
    const char* seg = s;
    for (const char* p = s;; p++) {
        unsigned char c = (unsigned char)*p;
        if (c && c != '/' && (c < 0x20 || c == 0x7f || strchr(":*?\\", c))) return 0;
        if (c == '/' || !c) {
            size_t n = (size_t)(p - seg);
            if (!n || (n == 1 && seg[0] == '.') || (n == 2 && seg[0] == '.' && seg[1] == '.')) return 0;
            if (!c) return 1;
            seg = p + 1;
        }
    }
}

/* The Data/... key of a guest path, normalised the way map_path() roots
   one (drive letter, leading USM/ and ./ segments), or 0 when the path is
   not a Data/ file at all and -1 when it names Data/ but is not a path
   the overlay will touch. */
static int guest_key(const char* game, char key[512]) {
    if (!game || strlen(game) >= 512) return 0;
    char p[512];
    unsigned k = 0;
    for (; game[k]; k++) p[k] = game[k] == '\\' ? '/' : game[k];
    p[k] = 0;
    const char* s = p;
    if (!strncasecmp(s, "save:/", 6)) return 0;
    if (!strncasecmp(s, "romfs:/", 7)) {
        s += 7;
    } else if (isalpha((unsigned char)s[0]) && s[1] == ':') {
        s += 2;
    } else if (strstr(s, ":/")) {
        return 0; /* sdmc:/ and friends are port paths, never the game's */
    }
    while (*s == '/') s++;
    if (!strcasecmp(s, "USM")) s += 3;
    else if (!strncasecmp(s, "USM/", 4)) s += 4;
    while (s[0] == '.' && s[1] == '/') s += 2;
    while (*s == '/') s++;
    if (strncasecmp(s, "data/", 5)) return 0;
    if (!s[5] || !valid_rel(s)) return -1;
    lower_into(key, s);
    return 1;
}

static unsigned hash_key(const char* s) {
    unsigned h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static ModEntry* lookup(const char* key) {
    if (!s_slots) return NULL;
    unsigned i = hash_key(key) & (MODS_SLOTS - 1);
    while (s_slots[i] >= 0) {
        if (!strcmp(s_entries[s_slots[i]].key, key)) return &s_entries[s_slots[i]];
        i = (i + 1) & (MODS_SLOTS - 1);
    }
    return NULL;
}

/* Rejected guest paths are logged once each, bounded: a game probing a
   bad path every frame must not flood the 64 KB buffered log. */
static void note_rejected_guest(const char* game) {
    static unsigned seen[32];
    static int nseen;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    unsigned h = hash_key(game) | 1u;
    pthread_mutex_lock(&lock);
    int known = 0;
    for (int i = 0; i < nseen; i++) known |= seen[i] == h;
    if (!known && nseen < 32) seen[nseen++] = h;
    pthread_mutex_unlock(&lock);
    if (!known) vlog("mods: rejected guest path %s (real file used)\n", game);
}

int mods_override(const char* game, MapIntent intent, char* out, unsigned n) {
    if (!s_enabled || !s_count || intent == MAP_ENUMERATE) return 0;
    char key[512];
    int r = guest_key(game, key);
    if (r < 0) { note_rejected_guest(game); return 0; }
    if (!r) return 0;
    ModEntry* e = lookup(key);
    if (!e) return 0;
    if (intent != MAP_READ) {
        /* Also the answer to "does the guest ever open Data/ for writing,
           or with a creating disposition, in normal play": one line per
           file, and a mod that never serves explains itself in the log. */
        if (!__atomic_exchange_n(&e->write_noted, 1, __ATOMIC_RELAXED))
            vlog("mods: %s opened with write intent, mod '%s' not served\n", key, e->mod);
        return 0;
    }
    if (strlen(e->path) >= n) { /* never a truncated mod path */
        if (!__atomic_exchange_n(&e->fit_noted, 1, __ATOMIC_RELAXED))
            vlog("mods: %s does not fit the caller's %u byte buffer, real file used\n", e->path, n);
        return 0;
    }
    snprintf(out, n, "%s", e->path);
    if (!__atomic_exchange_n(&e->served, 1, __ATOMIC_RELAXED))
        vlog("mods: serving %s from mod '%s' (%s)\n", key, e->mod, e->path);
    return 1;
}

MapIntent mods_create_file_intent(unsigned access, unsigned disposition) {
    /* Any write-ish access (GENERIC_WRITE/ALL, MAXIMUM_ALLOWED, DELETE,
       FILE_WRITE_DATA/APPEND/EA/DELETE_CHILD/ATTRIBUTES, WRITE_DAC/OWNER)
       or a disposition that creates or truncates (CREATE_NEW/ALWAYS,
       OPEN_ALWAYS, TRUNCATE_EXISTING) is a write, so the game can never
       modify, truncate or delete a mod file. Only a plain read of an
       existing file (OPEN_EXISTING) may be served from the overlay. */
    if (access & 0x520d0156u) return MAP_WRITE;
    return disposition == 1 || disposition == 2 || disposition == 4 || disposition == 5 ? MAP_WRITE : MAP_READ;
}

MapIntent mods_fopen_intent(const char* mode) {
    /* "r" without "+" is the only read; w/a/x and every "+" mode can write. */
    return mode && mode[0] == 'r' && !strchr(mode, '+') ? MAP_READ : MAP_WRITE;
}

int mods_setting_enabled(const char* primary, const char* fallback) {
    FILE* f = fopen(primary, "r");
    if (!f && fallback) f = fopen(fallback, "r");
    if (!f) return 1;
    int enabled = 1, v;
    char line[128];
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "mods=%d", &v) == 1 && (v == 0 || v == 1)) enabled = v;
    fclose(f);
    return enabled;
}

void mods_status(char* out, unsigned n) {
    if (!s_enabled) snprintf(out, n, "Off");
    else if (!s_folders) snprintf(out, n, "None");
    else if (s_conflicts)
        snprintf(out, n, "%d mod%s, %d file%s, %d conflict%s", s_folders, s_folders == 1 ? "" : "s",
                 s_count, s_count == 1 ? "" : "s", s_conflicts, s_conflicts == 1 ? "" : "s");
    else
        snprintf(out, n, "%d mod%s, %d file%s", s_folders, s_folders == 1 ? "" : "s",
                 s_count, s_count == 1 ? "" : "s");
}

/* ---- the boot scan ---- */

static int cmp_names(const void* a, const void* b) {
    const char* x = *(char* const*)a, *y = *(char* const*)b;
    int r = strcasecmp(x, y);
    return r ? r : strcmp(x, y); /* case tie: still deterministic */
}

/* One directory's entry names, sorted, dot entries skipped. 0 when the
   directory cannot be opened. Caller frees the names and the array. */
static int list_dir(const char* path, char*** names, int* count) {
    *names = NULL, *count = 0;
    DIR* d = opendir(path);
    if (!d) return 0;
    int cap = 0;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
        if (++s_scanned > MODS_MAX_SCAN) { cap_note(CAP_SCAN, "scan", MODS_MAX_SCAN); break; }
        if (*count == cap) {
            char** bigger = realloc(*names, (size_t)(cap = cap ? cap * 2 : 16) * sizeof *bigger);
            if (!bigger) break;
            *names = bigger;
        }
        char* name = xstrdup(ent->d_name);
        if (name) (*names)[(*count)++] = name;
    }
    closedir(d);
    qsort(*names, (size_t)*count, sizeof **names, cmp_names);
    return 1;
}

static void free_names(char** names, int count) {
    for (int i = 0; i < count; i++) free(names[i]);
    free(names);
}

static int join(char out[512], const char* a, const char* b) {
    int w = snprintf(out, 512, "%s/%s", a, b);
    return w >= 0 && w < 512;
}

static void index_file(const char* mod, const char* rel, const char* path, long long size) {
    char key[512];
    lower_into(key, rel);
    if (!size) vlog("mods: warning, %s is empty (indexed anyway: a bad copy should say so, not silently fall back)\n", path);
    ModEntry* e = lookup(key);
    if (e) { /* sorted folders, so the one in hand is the later name */
        s_conflicts++;
        vlog("mods: conflict on %s: '%s' wins over '%s'\n", key, mod, e->mod);
        char* p = xstrdup(path), *m = xstrdup(mod);
        if (!p || !m) { free(p); free(m); return; }
        free(e->path), free(e->mod);
        e->path = p, e->mod = m, e->served = e->write_noted = e->fit_noted = 0;
        return;
    }
    if (s_count >= MODS_MAX_FILES) { cap_note(CAP_FILES, "file", MODS_MAX_FILES); return; }
    if (!s_slots) {
        s_slots = malloc(MODS_SLOTS * sizeof *s_slots);
        if (!s_slots) return;
        for (int i = 0; i < MODS_SLOTS; i++) s_slots[i] = -1;
    }
    if (s_count == s_cap) {
        ModEntry* bigger = realloc(s_entries, (size_t)(s_cap = s_cap ? s_cap * 2 : 64) * sizeof *bigger);
        if (!bigger) return;
        s_entries = bigger;
    }
    e = &s_entries[s_count];
    e->key = xstrdup(key), e->path = xstrdup(path), e->mod = xstrdup(mod);
    e->served = e->write_noted = e->fit_noted = 0;
    if (!e->key || !e->path || !e->mod) { free(e->key); free(e->path); free(e->mod); return; }
    unsigned i = hash_key(key) & (MODS_SLOTS - 1);
    while (s_slots[i] >= 0) i = (i + 1) & (MODS_SLOTS - 1);
    s_slots[i] = s_count++;
}

/* Files outside Data/: counted, because the commonest install mistake is
   one folder level too many or too few, and the boot summary should show it. */
static void count_ignored(const char* path, int depth) {
    char** names;
    int count;
    if (depth > MODS_MAX_DEPTH || !list_dir(path, &names, &count)) return;
    for (int i = 0; i < count; i++) {
        char child[512];
        struct stat st;
        if (!join(child, path, names[i]) || lstat(child, &st)) continue;
        if (S_ISDIR(st.st_mode)) count_ignored(child, depth + 1);
        else if (S_ISREG(st.st_mode)) s_ignored++;
    }
    free_names(names, count);
}

static void walk_data(const char* mod, const char* path, const char* rel, int depth) {
    char** names;
    int count;
    if (!list_dir(path, &names, &count)) return;
    for (int i = 0; i < count; i++) {
        char child[512], child_rel[512];
        struct stat st;
        if (depth + 1 > MODS_MAX_DEPTH) { cap_note(CAP_DEPTH, "depth", MODS_MAX_DEPTH); s_rejected++; continue; }
        if (!join(child, path, names[i]) || !join(child_rel, rel, names[i])) {
            s_rejected++;
            vlog("mods: rejected over-long path under %s (%s)\n", path, names[i]);
            continue;
        }
        if (lstat(child, &st)) continue;
        if (!valid_rel(child_rel)) {
            s_rejected++;
            vlog("mods: rejected %s\n", child);
        } else if (S_ISDIR(st.st_mode)) {
            walk_data(mod, child, child_rel, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            index_file(mod, child_rel, child, (long long)st.st_size);
        } else { /* a link or device is not a replacement file */
            s_rejected++;
            vlog("mods: rejected %s (not a regular file)\n", child);
        }
    }
    free_names(names, count);
}

static void scan_mod(const char* root, const char* mod) {
    char path[512];
    char** names;
    int count, have_data = 0;
    if (!join(path, root, mod) || !list_dir(path, &names, &count)) return;
    s_folders++;
    for (int i = 0; i < count; i++) {
        char child[512];
        struct stat st;
        if (!join(child, path, names[i]) || lstat(child, &st)) continue;
        if (S_ISDIR(st.st_mode) && !strcasecmp(names[i], "data")) {
            have_data = 1;
            walk_data(mod, child, names[i], 1);
        } else if (S_ISDIR(st.st_mode)) {
            count_ignored(child, 2);
        } else if (S_ISREG(st.st_mode)) {
            s_ignored++;
        }
    }
    free_names(names, count);
    if (!have_data) vlog("mods: '%s' has no Data/ folder, nothing in it can serve\n", mod);
}

void mods_init_at(const char* root_in, int enabled) {
    for (int i = 0; i < s_count; i++) free(s_entries[i].key), free(s_entries[i].path), free(s_entries[i].mod);
    free(s_entries), free(s_slots);
    s_entries = NULL, s_slots = NULL;
    s_count = s_cap = s_folders = s_disabled = s_conflicts = s_ignored = s_rejected = s_scanned = s_cap_noted = 0;
    s_enabled = enabled;
    if (!enabled) { vlog("mods: off by setting, nothing scanned\n"); return; }

    char root[512];
    snprintf(root, sizeof root, "%s", root_in);
    size_t len = strlen(root);
    while (len > 1 && root[len - 1] == '/') root[--len] = 0;

    char** names;
    int count;
    if (!list_dir(root, &names, &count)) { /* the one failed opendir */
        vlog("mods: none (no %s)\n", root);
        return;
    }
    int kept = 0;
    for (int i = 0; i < count; i++) {
        char child[512];
        struct stat st;
        size_t n = strlen(names[i]);
        if (!join(child, root, names[i]) || lstat(child, &st)) { free(names[i]); continue; }
        if (!S_ISDIR(st.st_mode)) {
            if (S_ISREG(st.st_mode)) s_ignored++;
            free(names[i]);
            continue;
        }
        if (n >= 9 && !strcasecmp(names[i] + n - 9, ".disabled")) { s_disabled++; free(names[i]); continue; }
        if (!valid_rel(names[i])) {
            s_rejected++;
            vlog("mods: rejected folder %s\n", child);
            free(names[i]);
            continue;
        }
        names[kept++] = names[i];
    }
    if (kept > MODS_MAX_FOLDERS) {
        cap_note(CAP_FOLDERS, "folder", MODS_MAX_FOLDERS);
        for (int i = MODS_MAX_FOLDERS; i < kept; i++) free(names[i]);
        kept = MODS_MAX_FOLDERS;
    }
    for (int i = 0; i < kept; i++) scan_mod(root, names[i]);
    free_names(names, kept);
    vlog("mods: %d folder%s, %d file%s indexed, %d conflict%s, %d ignored outside Data/, %d rejected, %d disabled\n",
         s_folders, s_folders == 1 ? "" : "s", s_count, s_count == 1 ? "" : "s",
         s_conflicts, s_conflicts == 1 ? "" : "s", s_ignored, s_rejected, s_disabled);
}

void mods_init(int enabled) { mods_init_at("sdmc:/switch/usm/mods", enabled); }
