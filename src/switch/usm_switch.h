/* Ultimate Spider-Man on Nintendo Switch (libnx / Horizon OS).
   Maps 32-bit guest x86 memory, threads, and Windows/Direct3D shims onto Horizon. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "rt.h"

#define USM_DIR "save:/"
/* On the SD card, never in save:/ (journaled, small, and the wrong partition under the NRO): log.txt, log_prev.txt,
   crash.txt and debug.txt (the log gate), rt_switch.c; the shader cache, gl.c */
#define USM_SD_DIR "sdmc:/switch/usm/"

static inline uint32_t G(const void* p) { return p ? (uint32_t)((uintptr_t)p - (uintptr_t)rc_guest) : 0; }
static inline void* H(uint32_t a) { return a ? (void*)RC_P(a) : NULL; }
void negative_guest(uint32_t a);
static inline uint32_t GA(const void* p) { uint32_t a = G(p); if (a >= 0x80000000u) negative_guest(a); return a; }

#define SHIM_BASE 0xfff00000u
#define ARG(i) LD32(c->esp + 4 * (i))
typedef void (*shim_fn)(Ctx* c);

typedef struct { const char* dll; const char* name; int pops; } ImportInfo;
extern const ImportInfo g_imports[];
extern const unsigned g_nimports;

typedef struct { const char* name; shim_fn fn; } ShimDef;
uint32_t shim_addr(const char* dll, const char* name, int pops);
uint32_t shim_new(const char* name, shim_fn fn, int pops);
int shim_call(Ctx* c, uint32_t target);
void shim_log_recent(int n);

uint32_t guest_call(uint32_t fn, int n, const uint32_t* args);
uint32_t crt_data_import(const char* name);
void* crt_file(uint32_t f);
void apc_run(Ctx* c);
void vlog(const char* fmt, ...);
void vcrash(const char* fmt, ...);
int log_on(void);
void log_flush(void);
void reg_flush(void);
void* guest_alloc(uint32_t n);
/* util.c: crash-safe whole-file writes. f = file_begin(path, tmp, sizeof tmp); fprintf(f, ...);
   ok = file_commit(f, tmp, path). Readers call file_recover(path) before fopen. */
FILE* file_begin(const char* path, char* tmp, unsigned n);
int file_commit(FILE* f, const char* tmp, const char* path);
void file_recover(const char* path);
/* util.c: guest writes mark the save partition dirty; the guest close shims commit only when it is. */
void save_mark_dirty(void);
void save_commit_if_dirty(void);
/* frame-report counters for the close-commit path (util.c) */
extern uint32_t g_save_commit_calls, g_close_calls;
extern uint64_t g_save_commit_us;

extern uint32_t g_game_bytes;
void* game_mem(void* p);
void* game_realloc(void* p, uint32_t n);
void game_free(void* p);
Ctx* ctx_new(uint32_t stack_size);

char* gstrdup(const char* s);
void fatal(const char* msg);
