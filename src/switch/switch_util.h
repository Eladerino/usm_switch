/* Helpers shared by the Switch shims. */
#pragma once
#include <stdint.h>

#include "mods_overlay.h" /* MapIntent */

#define GAME_CWD "C:\\USM"

/* Set in main() from the running title ID: 1 when this is an NRO (forwarder /
   hbmenu), so map_path() roots game saves at sdmc:/switch/usm/save instead of
   the mounted save:/ partition, which under an NRO is the wrong (empty) one. */
extern int g_save_on_sdmc;

char* gstrdup(const char* s);
int gformat(char* out, uint32_t n, const char* fmt, uint32_t ap);
/* map_path_intent: only MAP_READ may be served a file from the read-only
   mods overlay (mods_overlay.c). Plain map_path() is the write-safe
   default, so an unconverted caller can never receive a mod path. */
void map_path_intent(const char* game, char* out, unsigned n, MapIntent intent);
void map_path(const char* game, char* out, unsigned n);
