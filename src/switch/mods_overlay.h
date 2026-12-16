/* Read-only mods overlay: player-installed replacement files under
   sdmc:/switch/usm/mods/<mod name>/Data/..., served only for read/stat
   requests for regular files under Data/. See mods_overlay.c. */
#pragma once

/* What the caller will do with a mapped path. Only MAP_READ may ever
   receive a mod path; plain map_path() is MAP_WRITE, so a caller nobody
   converted can never be handed one by accident. */
typedef enum { MAP_READ, MAP_WRITE, MAP_ENUMERATE } MapIntent;

/* Generous but finite boot-scan caps. Hitting one logs a clear line and
   keeps the game running with what was indexed. */
#define MODS_MAX_FOLDERS 64
#define MODS_MAX_FILES   4096
#define MODS_MAX_DEPTH   10   /* segments below the mod folder, Data included */
#define MODS_MAX_SCAN    16384 /* directory entries looked at, all mods */

/* Build the immutable index. Call once, in main(), before the guest thread
   starts; nothing re-scans or mutates it afterwards (no hot reload: packs
   are streamed and held open). enabled = 0 scans nothing at all. An absent
   folder is one failed opendir and the feature is then completely inert. */
void mods_init(int enabled);
void mods_init_at(const char* root, int enabled); /* root explicit: host tests */

/* The mods= key of settings.ini (default 1: an absent folder is inert and
   a player who made the folder meant it). primary first, fallback only
   when primary cannot be opened, mirroring load_settings(). */
int mods_setting_enabled(const char* primary, const char* fallback);

/* 1 and the mod file's real path in out when intent is MAP_READ and game
   names an indexed Data/ file; 0 otherwise, out untouched. Write and
   enumerate intent always return 0. */
int mods_override(const char* game, MapIntent intent, char* out, unsigned n);

/* The two callers whose intent depends on guest arguments, kept here so
   the decision host-tests with the overlay. */
MapIntent mods_create_file_intent(unsigned access, unsigned disposition);
MapIntent mods_fopen_intent(const char* mode);

/* System tab value: "Off", "None", "2 mods, 5 files", plus conflicts. */
void mods_status(char* out, unsigned n);
