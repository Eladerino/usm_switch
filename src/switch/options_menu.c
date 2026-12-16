/* In-game Options Menu for Ultimate Spider-Man on Nintendo Switch.
   Accessible by pressing Minus (-) in-game. Provides granular controls over graphics,
   controls, performance, QoL, system, and debug settings (modeled on SwitchWaker). */
#include "options_menu.h"
#include <glad/glad.h>
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <pthread.h>
#include <string.h>
#include <math.h>
#include "menu_font.h"
#include "usm_switch.h"
#include "switch_util.h"
#include "draw_distance.h"
#include "language_ui.h"
#include <zlib.h>
/* Generated every build by switch/build_info.cmake: USM_BUILD_SHA and
   USM_BUILD_BRANCH, when git was available. Absent in other builds. */
#if defined(__has_include)
#if __has_include("usm_build_info.h")
#include "usm_build_info.h"
#endif
#endif

static int g_open = 0;
static int g_tab = 0;
static int g_row = 0;

enum { TAB_GRAPHICS, TAB_CONTROLS, TAB_PERF, TAB_QOL, TAB_SYSTEM, TAB_DEBUG, NUM_TABS };
static const char* kTabNames[NUM_TABS] = {
    "Graphics", "Controls", "Performance", "QoL", "System", "Debug"
};

typedef struct {
    const char* name;
    int cur;
    int num_opts;
    const char* opts[8];
    const char* help;
} MenuRow;

static MenuRow s_graphics_rows[] = {
    {"View distance", 2, 6, {"80 m", "100 m", "120 m (Default)", "150 m", "200 m", "240 m"}, "How far the city is drawn - save, then restart to apply in full"},
    {"Far city fog", 1, 2, {"Off", "On"}, "Show distance fog over Manhattan"},
    {"Particle detail", 1, 3, {"Low", "Medium (Default)", "High"}, "Smoke, fire, and explosion effects"},
    {"Resolution mode", 0, 4, {"Native 720p (1280x720) [Crisp]", "1080p Docked (1920x1080)", "Performance 544p (960x544)", "Low 480p (640x480)"}, "Internal 3D rendering resolution - restart the game to apply"},
    {"Anti-Aliasing (FXAA)", 0, 4, {"Off", "Low (Light)", "Medium (Smooth)", "High (Ultra Smooth)"}, "Removes pixelated edges and jaggies from character and city"},
    /* Was "Rescaling / Sharpening" with Bilinear / Bicubic Sharp / FSR 1.0 (EASU+RCAS) / FSR Ultra Sharp: there is
       no upscaler and no FSR, only a 5-tap contrast-adaptive sharpen at window resolution (gl.c apply_sharpen),
       and options 1 and 3 were the same strength. Same indices, so saved sharpen= values keep their meaning. */
    {"Sharpening", 0, 4, {"Off", "Light", "Strong", "Stronger"}, "Sharpens the final image. No upscaling: lower resolutions are scaled up as they are"},
    /* [6] this overlay's own look, drawn at once (no restart). Appended so indices 0..5 never move; saved as menu_look=. */
    {"Menu look", 0, 2, {"Classic", "Comic"}, "How this overlay looks. Comic inks it like a comic panel, with a web behind the list"}
};

static MenuRow s_controls_rows[] = {
    /* Model indices: getters/save/load read these by number — never reorder.
       Invert X/Y were removed (Brandon's call, §3.4 fallback): camera invert lives
       in the game's own Options menu, which is the single source of truth.
       Rumble row removed: placebo, no vibration path (CreateEffect = E_NOTIMPL);
       keeping an honest "not supported" row instead is a one-line change. */
    {"Camera Stick Sensitivity", 2, 5, {"0.5x", "0.75x", "1.0x (Normal)", "1.25x", "1.5x"}, "Right-stick camera speed"},
    {"Swap A/B buttons", 0, 2, {"Off (B: Jump, A: Action)", "On (A: Jump, B: Action)"}, "Swap A and B button functions"},
    {"--- Controller Map ---", 0, 1, {"[ Switch Layout ]"}, "Read-only gamepad button mapping reference"},
    {"Button 1 (B)", 0, 1, {"Jump (B)"}, "Jump, release web swing - also confirms in menus"},
    {"Button 2 (A)", 0, 1, {"Wall Crawl / Web (A)"}, "Stick to walls, wall crawl, sprint - also cancels in menus"},
    {"Button 3 (Y)", 0, 1, {"Punch / Light (Y)"}, "Punch, light attack combos"},
    {"Button 4 (X)", 0, 1, {"Kick / Heavy (X)"}, "Kick, heavy attack combos"},
    {"Button 5 (L / ZL)", 0, 1, {"Web Zip (L / ZL)"}, "Quick web zip forward"},
    {"Button 6 (R / ZR)", 0, 1, {"Web Swing (R / ZR)"}, "Web swing, shoot web"},
    {"Button 7 (-)", 0, 1, {"(Unused)"}, "No action bound to Button 7"},
    {"Button 8 (Plus)", 0, 1, {"Pause Game (Plus)"}, "Pause menu and in-game options"},
    {"Button 9 (LS Click)", 0, 1, {"Open Map (LS Click)"}, "In-game city map overview (Left Stick click)"},
    {"Button 10 (RS Click)", 0, 1, {"Center Camera (RS Click)"}, "Reset camera behind Spider-Man (Right Stick click)"},
    {"Minus (-)", 0, 1, {"This overlay menu"}, "Open or close this overlay - L/R or ZL/ZR switch tabs"},
    {"Move", 0, 1, {"Left Stick / D-Pad"}, "Run around the city - Left Stick or D-Pad"},
    {"Look", 0, 1, {"Right Stick"}, "Rotate camera - Right Stick only. Camera invert lives in the game's Options menu"}
};

static MenuRow s_perf_rows[] = {
    {"Frame rate cap", 1, 3, {"20 FPS", "30 FPS (Stock)", "40 FPS (Boost)"}, "Target game update rate - 40 FPS shows 30 real frames plus 10 blended ones (turns Frame Generation on)"},
    {"Frame Generation", 0, 2, {"Off", "On (+10 FPS Boost to 40)"}, "Adds an in-between frame (a blend of two real ones) every 3rd frame: 30 real show as 40. Moving things ghost a little"},
    {"Display sync (VSync)", 1, 2, {"Off", "On (Double-buffered)"}, "Synchronize frame presentation"},
    {"FPS Counter", 0, 2, {"Hidden", "Visible"}, "On-screen frame rate overlay"},
    {"GPU Performance Profile", 0, 3, {"Stock (307 MHz)", "Boost (384 MHz)", "High (460 MHz)"}, "Official Nintendo GPU clock profile"},
    {"CPU Overclock", 0, 4, {"Stock (1020 MHz)", "Boost (1224 MHz)", "High (1581 MHz)", "Max (1785 MHz)"}, "CPU clock speed (clkrst)"},
    /* Drives density_cap() (d3d9_null.c). Default = 0.15, the crowd level the port has always run at (Brandon's call,
       2026-11-24). Saved as density2=: the old density= index belonged to a dead row with different steps. */
    {"Pedestrian & Traffic", 1, 5, {"None", "Low (Default)", "Medium", "High", "Full (PC)"}, "How many people and cars the city spawns - higher costs frame rate, new areas fill in first"}
};

static MenuRow s_qol_rows[] = {
    /* [0] back in the view now that BinkOpen_ can refuse the startup logos (movie_name.h). Same model index and
       skip_intro= key as the hidden row it replaces, so settings.ini keeps its meaning; the name says only what
       it does, the copyright screen is not identified and not claimed. Latched at boot, so it applies next boot. */
    {"Skip startup logos", 0, 2, {"Off", "On"}, "Skip the four startup logos on the next boot - story movies still play"},
    {"Fast map pause", 0, 2, {"Off", "On"}, "Speed up minimap transition"},
    /* [2] read-only note. Row 1 still has no consumer anywhere in the port (handoff 1.11), so it stays out of
       the view; it stays in the model so settings.ini keeps its key and indices never shift. */
    {"Fast map pause", 0, 1, {"Not on Switch yet"}, "It did nothing on Switch, so it is hidden until it works (read-only)"},
    /* [3] Comic look only. Here rather than Graphics: one more Graphics row would make that tab scroll
       or crush the Comic geometry that was just fitted whole. Saved as menu_pointer=. */
    {"Comic pointer", 0, 2, {"Spider token", "UMP marker"}, "The marker on the selected row in the Comic menu look, loaded from your own game files"},
    /* [4] game language, appended so 0..3 never move. Filled in at menu init from the Data/usm_lt*.usm files
       actually installed (language_row_init): cur is a position in that installed list, not a language number,
       and there is no settings.ini key - language.txt, which the boot reader already owns, is the only store. */
    {"Language", 0, 1, {"-"}, "Game language from your installed files - restart to apply. This overlay stays English"}
};

static MenuRow s_system_rows[] = {
    {"Save settings to SD", 0, 1, {"[ Press to Save ]"}, "Save current options to settings.ini"},
    {"Reset all settings", 0, 1, {"[ Press to Reset ]"}, "Delete settings.ini and registry.txt - guest settings reset on next boot"},
    {"Quit Game", 0, 1, {"[ Press to Exit ]"}, "Cleanly restore clocks and exit to Horizon OS"},
    /* SESSION (model 3..5): read-only. num_opts == 1, and the System action
       branch in options_menu_update only fires on 0..2. Values are built
       live in options_menu_render. */
    {"Build", 0, 1, {"-"}, "Commit this build was made from (read-only)"},
    {"Clocks", 0, 1, {"-"}, "Selected CPU/GPU profiles, set on the Performance tab (read-only)"},
    /* Plain file name until the NRO/NSP USM_DIR switch lands: the full
       save:/ path would be wrong for NRO users. */
    {"Settings file", 0, 1, {"settings.ini"}, "Holds these settings - registry.txt and resolution.txt sit beside it (read-only)"},
    /* [6] mods overlay switch, [7] its read-only boot status (mods_overlay.c).
       Appended so indices 0..5 never move; saved as mods=. Default On: an
       absent mods folder is inert. Boot-time only, no hot reload. */
    {"Mods enabled", 1, 2, {"Off", "On"}, "Replacement files in switch/usm/mods - save and relaunch to apply"},
    {"Mods", 0, 1, {"-"}, "Mods found at startup - adding or changing one needs a relaunch (read-only)"}
};

static MenuRow s_debug_rows[] = {
    {"Wireframe mode", 0, 2, {"Off", "On"}, "Draws the 3D world as wireframe - HUD and menus stay solid"},
    {"Write session log.txt", 0, 2, {"Off", "On"}, "Writes sdmc:/switch/usm/log.txt, frame report every 2 s - save and relaunch to log the boot"},
    {"Test prompts", 0, 1, {"[ Show sample ]"}, "Show one sample prompt line with live Switch button names"},
    /* RUNTIME (model 3..4): read-only, values built live from s_fps. */
    {"FPS", 0, 1, {"-"}, "Presented frames per second, generated frames included (read-only)"},
    {"Frame time", 0, 1, {"-"}, "Average time between presented frames (read-only)"},
    /* Warp (model 5): session-only action, nothing persisted. The destination
       is the game's own region list, selected by the downtown name
       rectangle at press time (below). */
    {"Warp to Downtown", 0, 1, {"[ Warp ]"}, "Teleport to the Downtown region, the dense Manhattan core - closes the menu"}
};

static MenuRow* s_tab_rows[NUM_TABS] = {
    s_graphics_rows, s_controls_rows, s_perf_rows, s_qol_rows, s_system_rows, s_debug_rows
};

/* Grouped views over the unchanged model arrays.
   A view entry >= 0 is an index into the tab's model array; < 0 is a section
   header, shown as a banner and never selectable. Getters keep reading the
   model by number, so grouping can never shift an index under them.
   Controls model (16 rows): [0] Sensitivity, [1] Swap, [2] Map header,
   [3] Button 1, [4] Button 2, [5] Button 3, [6] Button 4, [7] Button 5,
   [8] Button 6, [9] Button 7, [10] Button 8 (Plus), [11] Button 9 (LS),
   [12] Button 10 (RS), [13] Minus, [14] Move, [15] Look.
   The Map header row [2] is not in the view: the group banners replace it. */
#define HDR_MOVEMENT -1
#define HDR_COMBAT   -2
#define HDR_WEB      -3
#define HDR_CAMERA   -4
#define HDR_SYSTEM   -5
#define HDR_PICTURE  -6
#define HDR_CITY     -7
#define HDR_SPEED    -8
#define HDR_HARDWARE -9
#define HDR_GENERAL  -10
#define HDR_SESSION  -11
#define HDR_RUNTIME  -12
#define HDR_WARP     -13
#define HDR_OVERLAY  -14

static const char* header_name(int h) {
    switch (h) {
        case HDR_MOVEMENT: return "MOVEMENT";
        case HDR_COMBAT:   return "COMBAT";
        case HDR_WEB:      return "WEB";
        case HDR_CAMERA:   return "CAMERA";
        case HDR_SYSTEM:   return "SYSTEM";
        case HDR_PICTURE:  return "PICTURE";
        case HDR_CITY:     return "CITY";
        case HDR_SPEED:    return "SPEED";
        case HDR_HARDWARE: return "HARDWARE";
        case HDR_GENERAL:  return "GENERAL";
        case HDR_SESSION:  return "SESSION";
        case HDR_RUNTIME:  return "RUNTIME";
        case HDR_WARP:     return "WARP";
        case HDR_OVERLAY:  return "OVERLAY";
        default: return "";
    }
}

/* Graphics [1] Far city fog and [2] Particle detail are out of the view: no consumer exists (handoff 1.11 D1/D2).
   Fog returns as the unified distance-fog row (handoff 2.1 / section 5). */
static const int8_t s_graphics_view[] = {
    HDR_PICTURE, 3, 4, 5,
    HDR_CITY, 0,
    HDR_OVERLAY, 6,
};
static const int8_t s_controls_view[] = {
    HDR_MOVEMENT, 14,
    HDR_COMBAT, 5, 6,
    HDR_WEB, 4, 3, 7, 8, 9,
    HDR_CAMERA, 15, 12, 0,
    HDR_SYSTEM, 10, 11, 13, 1,
};
static const int8_t s_perf_view[] = {
    HDR_SPEED, 0, 1, 2, 3,
    HDR_HARDWARE, 4, 5, 6,
};
static const int8_t s_qol_view[] = {
    HDR_OVERLAY, 3,
    HDR_GENERAL, 0, 4, 2,
};
/* 2 headers + 8 rows: Classic shows 10 entries, so this fits exactly with
   no scroll. Comic fitted the old 8 entries exactly (last row ended 505 of
   506), so Comic System now scrolls under its existing scrollbar rule. */
static const int8_t s_system_view[] = {
    HDR_GENERAL, 0, 1, 2, 6,
    HDR_SESSION, 3, 4, 5, 7,
};
/* Debug [0] Wireframe is out of the view again: wired to glPolygonMode(GL_LINE) it soft-locked the whole title on
   hardware (2026-11-24 test, F1: presents stopped, log stopped, no crash file). Back only once the hang is understood. */
static const int8_t s_debug_view[] = {
    HDR_GENERAL, 1, 2,
    HDR_WARP, 5,
    HDR_RUNTIME, 3, 4,
};

static const int8_t* s_tab_views[NUM_TABS] = {
    s_graphics_view, s_controls_view, s_perf_view, s_qol_view, s_system_view, s_debug_view
};

static int s_tab_view_counts[NUM_TABS] = {
    (int)(sizeof(s_graphics_view)/sizeof(s_graphics_view[0])),
    (int)(sizeof(s_controls_view)/sizeof(s_controls_view[0])),
    (int)(sizeof(s_perf_view)/sizeof(s_perf_view[0])),
    (int)(sizeof(s_qol_view)/sizeof(s_qol_view[0])),
    (int)(sizeof(s_system_view)/sizeof(s_system_view[0])),
    (int)(sizeof(s_debug_view)/sizeof(s_debug_view[0]))
};

/* First selectable (non-header) view position of a tab. */
static int view_first_selectable(int tab) {
    const int8_t* v = s_tab_views[tab];
    for (int i = 0; i < s_tab_view_counts[tab]; i++) {
        if (v[i] >= 0) return i;
    }
    return 0;
}

/* Move g_row one selectable entry in dir (+1 down, -1 up). Taps wrap; a held
   repeat (wrap = 0) stops at the first/last selectable entry instead, so
   holding Down through the long Controls list can't fly past the end. */
static void view_move(int dir, int wrap) {
    const int8_t* v = s_tab_views[g_tab];
    int count = s_tab_view_counts[g_tab];
    int pos = g_row;
    for (int i = 0; i < count; i++) {
        pos += dir;
        if (pos < 0 || pos >= count) {
            if (!wrap) return;
            pos = (pos + count) % count;
        }
        if (v[pos] >= 0) { g_row = pos; return; }
    }
}

/* Overlay Confirm = the Jump button, Back = the Action button — the game's own
   menu convention. With Swap OFF that is Confirm = B, Back = A; with Swap ON,
   Confirm = A, Back = B. */
static u64 confirm_btn(void) { return options_get_swap_ab() ? HidNpadButton_A : HidNpadButton_B; }
static u64 back_btn(void)    { return options_get_swap_ab() ? HidNpadButton_B : HidNpadButton_A; }
static char confirm_letter(void) { return options_get_swap_ab() ? 'A' : 'B'; }
static char back_letter(void)    { return options_get_swap_ab() ? 'B' : 'A'; }

/* Live Switch label for a game button, Swap-aware for Buttons 1/2 (input.c map).
   Buttons 3..10 are fixed. The static opts[0] strings stay as fallbacks.
   {(B)} is a button-icon token: drawn as the Kenney icon when the icon
   texture is available, as the text "(B)" otherwise (see draw_text_shear).
   Plus and the stick clicks have no icon slot yet, so they stay words. */
static void map_label(int button /* 1..10 */, char* out, size_t n) {
    int swap = options_get_swap_ab();
    switch (button) {
        case 1:  snprintf(out, n, "Jump {(%c)}", swap ? 'A' : 'B'); break;
        case 2:  snprintf(out, n, "Wall Crawl / Web {(%c)}", swap ? 'B' : 'A'); break;
        case 3:  snprintf(out, n, "Punch / Light {(Y)}"); break;
        case 4:  snprintf(out, n, "Kick / Heavy {(X)}"); break;
        case 5:  snprintf(out, n, "Web Zip {(L)} / ZL"); break;
        case 6:  snprintf(out, n, "Web Swing {(R)} / ZR"); break;
        case 7:  snprintf(out, n, "(Unused)"); break;
        case 8:  snprintf(out, n, "Pause Game (Plus)"); break;
        case 9:  snprintf(out, n, "Open Map (LS Click)"); break;
        case 10: snprintf(out, n, "Center Camera (RS Click)"); break;
        default: snprintf(out, n, ""); break;
    }
}

/* Live Switch name for a game button, Swap-aware for Buttons 1/2 -- the row
   names the Controller Map draws, so they flip with the values (map_label). */
static void map_name(int button /* 1..10 */, char* out, size_t n) {
    int swap = options_get_swap_ab();
    switch (button) {
        case 1:  snprintf(out, n, "Button 1 {(%c)}", swap ? 'A' : 'B'); break;
        case 2:  snprintf(out, n, "Button 2 {(%c)}", swap ? 'B' : 'A'); break;
        case 3:  snprintf(out, n, "Button 3 {(Y)}"); break;
        case 4:  snprintf(out, n, "Button 4 {(X)}"); break;
        case 5:  snprintf(out, n, "Button 5 {(L)} / ZL"); break;
        case 6:  snprintf(out, n, "Button 6 {(R)} / ZR"); break;
        case 7:  snprintf(out, n, "Button 7 (-)"); break;
        case 8:  snprintf(out, n, "Button 8 (Plus)"); break;
        case 9:  snprintf(out, n, "Button 9 (LS Click)"); break;
        case 10: snprintf(out, n, "Button 10 (RS Click)"); break;
        default: snprintf(out, n, ""); break;
    }
}

/* One-shot "Test prompts" sample line, shown via the status message. */
static char s_test_line[160];

static uint64_t now_ns(void) { return armTicksToNs(armGetSystemTick()); }

/* Status line: shown in place of the help text until s_status_until. */
static uint64_t s_status_until = 0;
static const char* s_status_msg = NULL;
static void set_status(const char* msg, uint32_t ms) {
    s_status_msg = msg;
    s_status_until = now_ns() + (uint64_t)ms * 1000000ull;
}

/* GPU/CPU rows apply on release (see options_menu_update). */
static void apply_pending_clocks(void);

/* Remembered row per tab (view position), -1 = first selectable. */
static int g_row_per_tab[NUM_TABS] = {-1, -1, -1, -1, -1, -1};

int options_menu_is_open(void) { return g_open; }
void options_menu_toggle(void) {
    g_open = !g_open;
    if (!g_open) apply_pending_clocks();
    /* g_row is kept across close/open: reopening lands on the last row. */
    vlog("options_menu: toggle called, now g_open = %d\n", g_open);
}

float options_get_density(void) {
    static const float d[] = {0.0f, 0.15f, 0.35f, 0.6f, 1.0f};
    int idx = s_perf_rows[6].cur;
    if (idx < 0 || idx >= 5) idx = 1;
    return d[idx];
}

static bool s_apm_inited = false;
static bool s_clkrst_inited = false;
static ClkrstSession s_clk_cpu;

void options_apply_gpu_profile(int idx) {
    static const u32 configs[] = {0x00020003, 0x00020004, 0x92220008};
    if (idx < 0 || idx >= 3) idx = 0;
    if (!s_apm_inited) {
        if (R_SUCCEEDED(apmInitialize())) s_apm_inited = true;
    }
    if (s_apm_inited) {
        Result rc = apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, configs[idx]);
        vlog("options: GPU profile %d (0x%08x): rc 0x%x\n", idx, configs[idx], (unsigned)rc);
    }
}

void options_apply_cpu_clock(int idx) {
    static const u32 freqs[] = {1020000000u, 1224000000u, 1581000000u, 1785000000u};
    if (idx < 0 || idx >= 4) idx = 0;
    if (!s_clkrst_inited) {
        if (hosversionAtLeast(8, 0, 0) && R_SUCCEEDED(clkrstInitialize())) {
            if (R_SUCCEEDED(clkrstOpenSession(&s_clk_cpu, PcvModuleId_CpuBus, 3))) {
                s_clkrst_inited = true;
            }
        }
    }
    if (s_clkrst_inited) {
        Result rc = clkrstSetClockRate(&s_clk_cpu, freqs[idx]);
        u32 actual = 0;
        clkrstGetClockRate(&s_clk_cpu, &actual);
        vlog("options: CPU clock set to %u MHz (rc 0x%x, actual %.1f MHz)\n",
             (unsigned)(freqs[idx] / 1000000u), (unsigned)rc, actual / 1e6);
    }
}

static void comic_art_cleanup(void);
void options_menu_cleanup(void) {
    comic_art_cleanup();
    if (s_clkrst_inited) {
        clkrstSetClockRate(&s_clk_cpu, 1020000000u);
        clkrstCloseSession(&s_clk_cpu);
        clkrstExit();
        s_clkrst_inited = false;
        vlog("options: CPU clock restored to stock (1020 MHz)\n");
    }
    if (s_apm_inited) {
        apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, 0x00020003);
        apmExit();
        s_apm_inited = false;
        vlog("options: GPU profile restored to stock (307 MHz)\n");
    }
    log_flush();  /* usm_exit_cleanly() calls exit(0), whose atexit flush runs after this; flush here so the log is complete even if exit hangs */
}

/* Clean exit for every quit path (F2): USM-side cleanup first, then libc
   exit(0) so libnx __appExit runs (appletExit, service teardown, loader
   return). Killing the process directly skips all of that, and Horizon flags the
   exit with the "software closed due to an error" screen even though the
   game itself logged a clean exit. */
__attribute__((noreturn)) void usm_exit_cleanly(void) {
    /* One caller only, first one wins: if two threads see the quit flag at
       once (Present and watchdog), the second must wait, not run exit() twice. */
    static volatile int g_exiting = 0;
    if (__atomic_exchange_n(&g_exiting, 1, __ATOMIC_ACQ_REL)) {
        for (;;) svcSleepThread(1000000000ull);
    }

    /* USM-side cleanup first: __appExit (inside exit()) unmounts the
       filesystems, so anything not flushed/committed before exit(0) is lost. */
    reg_flush();
    fsdevCommitDevice("save");
    vlog("usm_exit_cleanly: registry flushed, save committed -> exit(0)\n");
    options_menu_cleanup();  /* clocks to stock, log_flush() last */

    /* libc exit: atexit handlers, C++ destructors, then __libnx_exit ->
       __appExit (fsdevUnmountAll, fsExit, timeExit, hidExit, appletExit,
       smExit) -> __nx_exit -> loader/HOME. This is the call every previous
       exit path skipped by killing the process directly. */
    exit(0);
}

float options_get_view_distance(void) {
    return draw_distance_metres(s_graphics_rows[0].cur);
}

/* The frame rate cap is latched: the Perf row is a pending choice, and the
   value pace() runs at changes only when the loaded settings are applied at
   boot (options_menu_init) or when a save succeeds (save_settings). Unsaved
   row edits, including stray inputs delivered to a stuck-open overlay, never
   reach the engine. */
static int s_fps_cap_applied = 30;

static int fps_cap_for_row(int idx) {
    static const int c[] = {20, 30, 40};
    if (idx < 0 || idx >= 3) idx = 1;
    return c[idx];
}

int options_get_fps_cap(void) {
    return s_fps_cap_applied;
}

int options_get_frame_gen(void) {
    if (s_perf_rows[1].cur == 1 || s_fps_cap_applied == 40) {
        return 1;
    }
    return 0;
}

int options_get_vsync(void) {
    int idx = s_perf_rows[2].cur;
    return (idx == 1);
}

int options_show_fps(void) {
    int idx = s_perf_rows[3].cur;
    return (idx == 1);
}

int options_get_fxaa(void) {
    return s_graphics_rows[4].cur;
}

int options_get_sharpen(void) {
    return s_graphics_rows[5].cur;
}

int options_get_log(void) {
    return s_debug_rows[1].cur;
}

int options_get_wireframe(void) {
    int idx = s_debug_rows[0].cur;
    return (idx == 1);
}

/* Camera invert is owned by the game's own Options menu (Brandon's call,
   §3.4 fallback) — there is no overlay invert setting any more, so the
   overlay invert getters and the rx/ry flip in input.c are removed with it. */

float options_get_sensitivity(void) {
    static const float s[] = {0.5f, 0.75f, 1.0f, 1.25f, 1.5f};
    int idx = s_controls_rows[0].cur;
    if (idx < 0 || idx >= 5) idx = 2;
    return s[idx];
}

int options_get_swap_ab(void) {
    int idx = s_controls_rows[1].cur;
    return (idx == 1);
}

static void reset_defaults(void) {
    s_graphics_rows[0].cur = 2; /* 120 m (Default) */
    s_graphics_rows[1].cur = 1; /* On */
    s_graphics_rows[2].cur = 1; /* Medium (Default) */
    s_graphics_rows[3].cur = 0; /* Native 720p */
    s_graphics_rows[4].cur = 0; /* FXAA Off */
    s_graphics_rows[5].cur = 0; /* Bilinear */
    s_graphics_rows[6].cur = 0; /* Classic look */

    s_controls_rows[0].cur = 2; /* 1.0x (Normal) */
    s_controls_rows[1].cur = 0; /* Off (B: Jump, A: Action) */

    s_perf_rows[0].cur = 1; /* 30 FPS (Stock) */
    s_perf_rows[1].cur = 0; /* Frame Gen Off */
    s_perf_rows[2].cur = 1; /* On (Double-buffered) */
    s_perf_rows[3].cur = 0; /* Hidden */
    s_perf_rows[4].cur = 0; /* Stock (307 MHz) */
    s_perf_rows[5].cur = 0; /* Stock (1020 MHz) */
    s_perf_rows[6].cur = 1; /* Low (Default): 0.15, today's level */

    s_qol_rows[0].cur = 0; /* Off */
    s_qol_rows[1].cur = 0; /* Off */
    s_qol_rows[3].cur = 0; /* Spider token */
    /* [4] Language is not reset: Reset preserves language.txt (see the System action), so the row keeps
       showing the language the next boot will use. At boot it is filled in by language_row_init. */

    s_system_rows[0].cur = 0;
    s_system_rows[1].cur = 0;
    s_system_rows[2].cur = 0;
    s_system_rows[6].cur = 1; /* Mods On (absent folder is inert) */

    s_debug_rows[0].cur = 0; /* Off */
    s_debug_rows[1].cur = 0; /* Off */
    s_debug_rows[2].cur = 0; /* Test prompts is one-shot, no stored state */
}

/* The res index load_settings read at boot (the reset_defaults value when
   no file or key was present). save_settings writes resolution.txt only
   when the Resolution row differs from it, so a port save cannot stomp the
   guest's own resolution.txt choice (written by the registry shim when the
   guest changes resolution in its own Options menu) with a stale row. */
static int s_res_at_load = 0;

/* 1 when every file was written (each crash-safe on its own, util.c file_begin / file_commit; the
   set is not truly atomic) and committed */
static int save_settings(void) {
    char tmp[64];
    int ok = 1;
    /* Save resolution choice to resolution.txt, but only when the row
       changed since load: resolution.txt is also the guest's own store. */
    static const char* kResNames[] = {"1280x720", "1920x1080", "960x544", "640x480"};
    int r_idx = s_graphics_rows[3].cur;
    if (r_idx >= 0 && r_idx < 4 && r_idx != s_res_at_load) {
        FILE* rf = file_begin(USM_DIR "resolution.txt", tmp, sizeof tmp);
        if (rf) {
            fprintf(rf, "%s\n", kResNames[r_idx]);
            if (file_commit(rf, tmp, USM_DIR "resolution.txt")) s_res_at_load = r_idx;
            else ok = 0;
        } else ok = 0;
    }
    FILE* f = file_begin(USM_DIR "settings.ini", tmp, sizeof tmp);
    if (!f) {
        vlog("options: cannot open %s for writing\n", tmp);
        return 0;
    }
    fprintf(f, "[graphics]\nview_dist=%d\nfog=%d\nparticles=%d\nres=%d\nfxaa=%d\nsharpen=%d\nmenu_look=%d\n\n",
            s_graphics_rows[0].cur, s_graphics_rows[1].cur, s_graphics_rows[2].cur, s_graphics_rows[3].cur,
            s_graphics_rows[4].cur, s_graphics_rows[5].cur, s_graphics_rows[6].cur);
    fprintf(f, "[controls]\nsens=%d\nswap_ab=%d\n\n",
            s_controls_rows[0].cur, s_controls_rows[1].cur);
    fprintf(f, "[performance]\nfps_cap=%d\nframe_gen=%d\nvsync=%d\nshow_fps=%d\ngpu_profile=%d\ncpu_clock=%d\ndensity2=%d\n\n",
            s_perf_rows[0].cur, s_perf_rows[1].cur, s_perf_rows[2].cur, s_perf_rows[3].cur, s_perf_rows[4].cur, s_perf_rows[5].cur, s_perf_rows[6].cur);
    fprintf(f, "[qol]\nskip_intro=%d\nfast_map=%d\nmenu_pointer=%d\n\n",
            s_qol_rows[0].cur, s_qol_rows[1].cur, s_qol_rows[3].cur);
    fprintf(f, "[debug]\nwireframe=%d\nlog=%d\n\n",
            s_debug_rows[0].cur, s_debug_rows[1].cur);
    fprintf(f, "[system]\nmods=%d\n", s_system_rows[6].cur);
    ok &= file_commit(f, tmp, USM_DIR "settings.ini");
    /* The boot copy for the guest clip (shims_misc.c reg_defaults). Unlike
       resolution.txt no guest writer owns this file, so every save writes
       the chosen metres; renderer fog/culling already moved live, and the
       guest city follows on the next boot. Either file failing fails the
       save, but the two writes together are not atomic. */
    FILE* df = file_begin(USM_DIR "distance.txt", tmp, sizeof tmp);
    if (df) {
        fprintf(df, "%.0f\n", draw_distance_metres(s_graphics_rows[0].cur));
        ok &= file_commit(df, tmp, USM_DIR "distance.txt");
    } else ok = 0;
    ok &= R_SUCCEEDED(fsdevCommitDevice("save"));
    if (ok) s_fps_cap_applied = fps_cap_for_row(s_perf_rows[0].cur);
    vlog("options: settings %s " USM_DIR "settings.ini\n", ok ? "saved to" : "NOT saved to");
    return ok;
}

static void load_settings(void) {
    /* Until a res= key says otherwise, the loaded value is the row's current
       one (reset_defaults ran just before this at boot). */
    s_res_at_load = s_graphics_rows[3].cur;
    file_recover(USM_DIR "settings.ini");
    FILE* f = fopen(USM_DIR "settings.ini", "r");
    if (!f) f = fopen("romfs:/settings.ini", "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        int v;
        if (sscanf(line, "view_dist=%d", &v) == 1) {
            /* Index-preserving migration (draw_distance.h): old index 5 is now 240 m. */
            s_graphics_rows[0].cur = draw_distance_migrate_saved_index(v, s_graphics_rows[0].cur);
        } else if (sscanf(line, "fog=%d", &v) == 1) {
            if (v >= 0 && v < s_graphics_rows[1].num_opts) s_graphics_rows[1].cur = v;
        } else if (sscanf(line, "particles=%d", &v) == 1) {
            if (v >= 0 && v < s_graphics_rows[2].num_opts) s_graphics_rows[2].cur = v;
        } else if (sscanf(line, "res=%d", &v) == 1) {
            if (v >= 0 && v < s_graphics_rows[3].num_opts) s_graphics_rows[3].cur = v;
        } else if (sscanf(line, "fxaa=%d", &v) == 1) {
            if (v >= 0 && v < s_graphics_rows[4].num_opts) s_graphics_rows[4].cur = v;
        } else if (sscanf(line, "sharpen=%d", &v) == 1) {
            if (v >= 0 && v < s_graphics_rows[5].num_opts) s_graphics_rows[5].cur = v;
        } else if (sscanf(line, "menu_look=%d", &v) == 1) {  /* new key: older files simply lack it and keep Classic */
            if (v >= 0 && v < s_graphics_rows[6].num_opts) s_graphics_rows[6].cur = v;
        } else if (sscanf(line, "sens=%d", &v) == 1) {
            if (v >= 0 && v < s_controls_rows[0].num_opts) s_controls_rows[0].cur = v;
        } else if (sscanf(line, "swap_ab=%d", &v) == 1) {
            if (v >= 0 && v < s_controls_rows[1].num_opts) s_controls_rows[1].cur = v;
        } else if (sscanf(line, "fps_cap=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[0].num_opts) s_perf_rows[0].cur = v;
        } else if (sscanf(line, "frame_gen=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[1].num_opts) s_perf_rows[1].cur = v;
        } else if (sscanf(line, "vsync=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[2].num_opts) s_perf_rows[2].cur = v;
        } else if (sscanf(line, "show_fps=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[3].num_opts) s_perf_rows[3].cur = v;
        } else if (sscanf(line, "gpu_profile=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[4].num_opts) s_perf_rows[4].cur = v;
        } else if (sscanf(line, "cpu_clock=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[5].num_opts) s_perf_rows[5].cur = v;
        } else if (sscanf(line, "density2=%d", &v) == 1) {
            if (v >= 0 && v < s_perf_rows[6].num_opts) s_perf_rows[6].cur = v;
        } else if (sscanf(line, "skip_intro=%d", &v) == 1) {
            if (v >= 0 && v < s_qol_rows[0].num_opts) s_qol_rows[0].cur = v;
        } else if (sscanf(line, "fast_map=%d", &v) == 1) {
            if (v >= 0 && v < s_qol_rows[1].num_opts) s_qol_rows[1].cur = v;
        } else if (sscanf(line, "menu_pointer=%d", &v) == 1) {
            if (v >= 0 && v < s_qol_rows[3].num_opts) s_qol_rows[3].cur = v;
        } else if (sscanf(line, "wireframe=%d", &v) == 1) {
            if (v >= 0 && v < s_debug_rows[0].num_opts) s_debug_rows[0].cur = v;
        } else if (sscanf(line, "log=%d", &v) == 1) {
            if (v >= 0 && v < s_debug_rows[1].num_opts) s_debug_rows[1].cur = v;
        } else if (sscanf(line, "mods=%d", &v) == 1) {  /* new key: older files keep the default */
            if (v >= 0 && v < s_system_rows[6].num_opts) s_system_rows[6].cur = v;
        }
    }
    fclose(f);
    s_res_at_load = s_graphics_rows[3].cur;
}

/* ---- Language row (QoL model [4]) ----
   The boot mechanism is shims_misc.c's: language.txt holds 0..4, the text
   comes from Data/usm_lt<letter>.usm, a missing file falls back to English.
   This row only offers what is installed, checked once at menu init through
   the same map_path and the same open the boot check makes, so it cannot
   offer a language the next boot would refuse. The pure part (labels,
   enumeration, fallback, file contents) is language_ui.h. Overlay strings
   stay English either way; only the game's text changes, on restart. */
static int s_lang_ids[USM_LANGUAGE_COUNT];
static int s_lang_count = 0;
static char s_lang_msg[96];

static void language_row_init(void) {
    int present[USM_LANGUAGE_COUNT] = {0};
    for (int id = 0; id < USM_LANGUAGE_COUNT; id++) {
        char raw[32], file[96];  /* the boot check's own buffer size */
        if (!usm_language_game_path(raw, sizeof raw, id)) continue;
        map_path(raw, file, sizeof file);
        FILE* f = fopen(file, "r");
        if (f) present[id] = 1, fclose(f);
    }
    s_lang_count = usm_language_installed(present, s_lang_ids);

    int saved = -1;  /* no file: the row shows English when installed, else the first installed language */
    file_recover(USM_DIR "language.txt");
    FILE* f = fopen(USM_DIR "language.txt", "r");
    if (f) {
        char buf[32] = {0};
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        buf[n] = 0;
        fclose(f);
        saved = usm_language_parse(buf);
    }

    MenuRow* r = &s_qol_rows[4];
    if (!s_lang_count) {
        /* No language file at all: say so rather than offer an English the install does not have. */
        r->cur = 0, r->num_opts = 1, r->opts[0] = "None found";
        r->help = "No Data/usm_lt*.usm language file found in your game files (read-only)";
    } else {
        for (int i = 0; i < s_lang_count; i++) r->opts[i] = usm_language_label(s_lang_ids[i]);
        r->num_opts = s_lang_count;
        r->cur = usm_language_position(s_lang_ids, s_lang_count, saved);
        /* One installed language stays visible as fixed information (num_opts == 1, so Left/Right do
           nothing and no arrows are drawn): hiding it would leave a French-only player no way to see
           what was detected, or to write it when language.txt is absent or names a missing file. */
        r->help = s_lang_count == 1
            ? "Only language in your installed files - Confirm sets it for the next restart"
            : "Game language from your installed files - restart to apply. This overlay stays English";
    }
    vlog("options: language files installed %d, language.txt %d, row shows %s\n",
         s_lang_count, saved, r->opts[r->cur]);
}

/* Write the row's language to language.txt now, crash-safe like the other
   small files (file_begin / file_commit, file_recover on the boot read), so
   a restart-only choice cannot be lost by forgetting Save settings. Only
   an installed id can reach here. 1 when written and committed. */
static int language_write_selected(void) {
    MenuRow* r = &s_qol_rows[4];
    char contents[8], tmp[64];
    if (r->cur < 0 || r->cur >= s_lang_count ||
        !usm_language_format(contents, sizeof contents, s_lang_ids[r->cur])) return 0;
    FILE* f = file_begin(USM_DIR "language.txt", tmp, sizeof tmp);
    int ok = 0;
    if (f) {
        fputs(contents, f);
        ok = file_commit(f, tmp, USM_DIR "language.txt");
        ok &= R_SUCCEEDED(fsdevCommitDevice("save"));
    }
    if (ok) snprintf(s_lang_msg, sizeof s_lang_msg, "Language: %s - restart the game to apply",
                     usm_language_label(s_lang_ids[r->cur]));
    else snprintf(s_lang_msg, sizeof s_lang_msg, "Language not saved - language.txt could not be written");
    set_status(s_lang_msg, 4000);
    vlog("options: language.txt %s (%s)\n", ok ? "written" : "NOT written", usm_language_label(s_lang_ids[r->cur]));
    return ok;
}

static void init_gui_gl(void);

/* Settings load exactly once, from whichever thread needs them first.
   options_menu_init runs on the render thread when the queued GL init is
   processed, and nothing in that queue orders it before the game thread's
   first BinkOpen, so the startup-logo check must be able to load them
   itself. This is file work only (save:/ and romfs:/ are mounted in main
   before the game thread starts); clocks and GL stay in options_menu_init.
   Skip startup logos is latched here, like the frame rate cap: a row edit,
   saved or not, never changes the session already running, it applies on
   the next boot. */
static int s_skip_logos_applied = 0;
static pthread_once_t s_settings_once = PTHREAD_ONCE_INIT;
static void load_settings_once(void) {
    reset_defaults();
    load_settings();
    language_row_init();
    s_fps_cap_applied = fps_cap_for_row(s_perf_rows[0].cur);
    s_skip_logos_applied = s_qol_rows[0].cur == 1;
}

int options_get_skip_startup_logos(void) {
    pthread_once(&s_settings_once, load_settings_once);
    return s_skip_logos_applied;
}

void options_menu_init(void) {
    pthread_once(&s_settings_once, load_settings_once);
    g_row = view_first_selectable(g_tab);
    options_apply_gpu_profile(s_perf_rows[4].cur);
    options_apply_cpu_clock(s_perf_rows[5].cur);
    init_gui_gl();
}

/* GPU/CPU rows: each step used to call apm/clkrst immediately, so a held
   Left/Right would re-clock at ~11 Hz and every change can hitch a frame.
   Now the displayed value cycles while held and the clock is set once,
   when Left/Right are released (or the menu closes, or the tab changes). */
static int s_pending_gpu = 0, s_pending_cpu = 0;
static void apply_pending_clocks(void) {
    if (s_pending_gpu) { s_pending_gpu = 0; options_apply_gpu_profile(s_perf_rows[4].cur); }
    if (s_pending_cpu) { s_pending_cpu = 0; options_apply_cpu_clock(s_perf_rows[5].cur); }
}

/* Two-press actions (Reset, Quit): the first Confirm arms, a second within
   2 s fires. Any navigation disarms. */
static int s_armed_row = -1;
static uint64_t s_armed_until = 0;
static char s_arm_msg[64];

static void change_tab(int dir) {
    apply_pending_clocks();
    g_row_per_tab[g_tab] = g_row;
    g_tab = (g_tab + dir + NUM_TABS) % NUM_TABS;
    g_row = g_row_per_tab[g_tab] >= 0 ? g_row_per_tab[g_tab] : view_first_selectable(g_tab);
    s_armed_row = -1;
}

static void change_value(MenuRow* r, int midx, int dir) {
    if (r->num_opts <= 1) return;
    /* Clamp at the ends, never wrap: one stray Left on the Resolution row
       used to wrap Native 720p straight to Low 480p, and one on the Frame
       rate cap row wrapped 20 FPS to 40. A step past an end is now a no-op. */
    int old = r->cur;
    r->cur += dir;
    if (r->cur < 0) r->cur = 0;
    if (r->cur > r->num_opts - 1) r->cur = r->num_opts - 1;
    if (r->cur != old) vlog("options: change_value %s %d -> %d\n", r->name, old, r->cur);
    if (g_tab == TAB_PERF && midx == 4) s_pending_gpu = 1;
    if (g_tab == TAB_PERF && midx == 5) s_pending_cpu = 1;
    /* Language writes on the step itself (restart-only, no Save settings to forget); a failed write
       puts the row back, so it never shows a language the next boot will not use. */
    if (g_tab == TAB_QOL && midx == 4 && r->cur != old && !language_write_selected()) r->cur = old;
}

#define BTN_UP    (HidNpadButton_Up | HidNpadButton_StickLUp)
#define BTN_DOWN  (HidNpadButton_Down | HidNpadButton_StickLDown)
#define BTN_LEFT  (HidNpadButton_Left | HidNpadButton_StickLLeft)
#define BTN_RIGHT (HidNpadButton_Right | HidNpadButton_StickLRight)
#define REPEAT_DELAY_NS 350000000ull
#define REPEAT_RATE_NS   90000000ull

/* Tap = one step now; hold = repeat after REPEAT_DELAY, then every
   REPEAT_RATE. Returns the step to take this poll (0 = none) and whether
   it came from a repeat (*rep = 1) rather than a tap. */
static int repeat_axis(uint64_t kDown, uint64_t kHeld, u64 neg, u64 pos,
                       int* dir_state, uint64_t* next, uint64_t now, int* rep) {
    *rep = 0;
    int step = (kDown & neg) ? -1 : (kDown & pos) ? +1 : 0;
    if (step) { *dir_state = step; *next = now + REPEAT_DELAY_NS; return step; }
    int held = (kHeld & neg) ? -1 : (kHeld & pos) ? +1 : 0;
    if (!held) { *dir_state = 0; return 0; }
    if (held != *dir_state) { *dir_state = held; *next = now + REPEAT_DELAY_NS; return 0; }
    if (now >= *next) { *next = now + REPEAT_RATE_NS; *rep = 1; return held; }
    return 0;
}


/* ---- Warp to Downtown (Debug tab, session-only) ----
   The dense Manhattan core cannot be reached by scripted locomotion (the
   spawn district is a peninsula, roughly 1 km of open water away), so the
   overlay teleports the hero there through the game's own machinery, the
   same calls the PC debug menu uses:
   - The hero entity comes from the chain the game's own "hero" script
     function (0x67BBA0) reads: world = [0x95C770] (the
     world_dynamics_system singleton), player object = [world + 0x230],
     and the value at [player + 0x1C]. That value is not the entity
     pointer: it is the hero's entity HANDLE, the script VM's entity
     reference. The game's own resolver fi_601580 (0x601580) turns a
     handle into the entity: index = handle & 0x3FFF (valid only below
     0x2800), the entity handle table at [0x95A0D0] holds 8-byte entries
     {entity pointer, handle}, and the entry's pointer may be used only
     when the handle stored in the entry equals the handle presented
     (the handle's high bits are a generation counter, so a stale handle
     for a recycled slot fails the compare). The handler replicates that
     resolution as reads; it calls no guest function for it.
   - Destinations are the game's region list: count at [0x95C920], array
     base at [0x95C924], each region 0x134 bytes with its name pointer at
     +0x2C, status byte at +0x50 (bit 0 = locked) and anchor position at
     +0xA4/+0xA8/+0xAC. The layout is the one the debug menu's region
     struct documents; the struct size and the status and anchor offsets
     match what this build's flight logs show. The dword at +0xC0 is a
     per-region cell id (near-unique, running in row-major order over
     the world grid), not a borough index: the game stores no borough
     in the region struct (region_get_district_variant, 0x5503D0,
     computes it through a name-keyed map lookup, with the dword at
     +0xC4 as its miss fallback). The +0xC0 value is not used.
   - Target selection is by name rectangle, not by district. Region
     names are two-letter grid codes: the first letter is the
     north-south row, the second the east-west column. The flight
     censuses prove the downtown cells are exactly the rectangle rows
     K to M by columns E to I: 15 ground cells whose anchors centre on
     (67, 414). Among the rectangle members with a ground anchor
     (interior markers and the y=1485.5 sentinel anchors over water
     excluded), the row picks the anchor nearest the set centroid,
     unlocks it (status &= 0xFE, as the debug menu's warp handler does)
     and teleports there. If the rectangle set is empty, it falls back
     to the ground anchor nearest the census centroid (100, 415).
   - The teleport itself is entity_teleport_abs_po (0x4F3890), a plain
     caller-cleaned function of three stack arguments: (entity, po, 1).
     Its own wrapper in the game (0x4F9070) builds the po argument by
     copying the entity's current po ([entity + 0x14], 16 dwords) and
     replacing the translation at +0x30..+0x38 with the target; this does
     the same, so the hero keeps his facing. The call goes through
     guest_call from options_menu_update, which is input polling, and
     input polling runs on the render thread (gl.c calls input_poll;
     input.c says so in its own comment), not the game thread. Whether
     a guest call is safe from that context is the open question in
     USM-WARP-CRASH-DESK.md; the execution context is deliberately not
     changed here. */
#define WARP_TELEPORT_FN  0x004F3890u
#define WARP_WORLD_PTR    0x0095C770u
#define WARP_ENTITY_TABLE 0x0095A0D0u
#define WARP_HANDLE_INDEX_MASK 0x3FFFu
#define WARP_REGION_COUNT 0x0095C920u
#define WARP_REGION_ARRAY 0x0095C924u
#define WARP_REGION_SIZE  0x134u
#define WARP_REGION_NAME  0x2Cu
#define WARP_REGION_STATUS 0x50u
#define WARP_REGION_POS   0xA4u
#define WARP_FALLBACK_X   100.0f
#define WARP_FALLBACK_Z   415.0f

static uint32_t s_warp_po = 0;  /* guest address of the 64-byte po scratch */

static int warp_is_ground_anchor(const char* nm, float y) {
    /* Ground anchors sit at y=20 (a few bridge and rooftop anchors read
       up to about 60); interior markers carry "_INT" in the name, and
       the offshore cells carry a sentinel anchor at y=1485.5. */
    if (y < -50.0f || y > 200.0f) return 0;
    for (const char* p = nm; *p; p++)
        if (p[0] == '_' && p[1] == 'I' && p[2] == 'N' && p[3] == 'T') return 0;
    return 1;
}

static int warp_is_downtown_name(const char* nm) {
    /* The downtown cells are the name rectangle rows K to M by columns
       E to I: a two-letter name whose first letter is in {K, L, M} and
       whose second is in {E, F, G, H, I}. The names are static world
       data, so the rule is stable across sessions and saves. */
    if (!nm[0] || !nm[1] || nm[2]) return 0;
    if (nm[0] != 'K' && nm[0] != 'L' && nm[0] != 'M') return 0;
    if (nm[1] < 'E' || nm[1] > 'I') return 0;
    return 1;
}

static void warp_read_region(uint32_t r, char* nm, size_t nmcap,
                             float* x, float* y, float* z) {
    uint32_t np = LD32(r + WARP_REGION_NAME);
    size_t k = 0;
    if (np) {
        for (; k + 1 < nmcap; k++) {
            uint8_t ch = LD8(np + (uint32_t)k);
            if (!ch) break;
            nm[k] = (char)ch;
        }
    }
    nm[k] = 0;
    *x = LDF32(r + WARP_REGION_POS);
    *y = LDF32(r + WARP_REGION_POS + 4);
    *z = LDF32(r + WARP_REGION_POS + 8);
}

static void warp_to_downtown(void) {
    uint32_t world = LD32(WARP_WORLD_PTR);
    if (!world) {
        vlog("warp: world singleton is null, not warping\n");
        set_status("Warp: world not ready yet", 3000);
        return;
    }
    /* [player + 0x1C] is the hero's entity HANDLE, not the entity
       pointer. Resolve it the way the game's own resolver fi_601580
       does, as reads only: the entry at table + index*8 is {entity
       pointer, handle}, and the pointer may be used only when the
       stored handle equals the one presented. Any failure takes the
       no-hero path below. */
    uint32_t player = LD32(world + 0x230u);
    uint32_t handle = player ? LD32(player + 0x1Cu) : 0;
    uint32_t table = LD32(WARP_ENTITY_TABLE);
    uint32_t index = handle & WARP_HANDLE_INDEX_MASK;
    uint32_t stored = 0;
    uint32_t hero = 0;
    if (handle && index < 0x2800u) {
        stored = LD32(table + index * 8u + 4u);
        if (stored == handle) hero = LD32(table + index * 8u);
    }
    if (!hero) {
        vlog("warp: no hero (world+0x230 = %08x, handle %08x)\n",
             player, handle);
        set_status("Warp: no hero in the world yet", 3000);
        return;
    }
    uint32_t count = LD32(WARP_REGION_COUNT);
    uint32_t base = LD32(WARP_REGION_ARRAY);
    if (!base || !count || count > 512) {
        vlog("warp: region list not ready (base %08x, count %u)\n", base, count);
        set_status("Warp: region list not ready", 3000);
        return;
    }
    /* Pass 1: accumulate the downtown rectangle centroid and the
       geometric fallback candidate. */
    uint32_t n_downtown = 0;
    double sum_x = 0, sum_z = 0;
    uint32_t fb_target = 0;
    char fb_name[64] = {0};
    float fb_x = 0, fb_y = 0, fb_z = 0;
    double fb_best = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t r = base + i * WARP_REGION_SIZE;
        char nm[64];
        float x, y, z;
        warp_read_region(r, nm, sizeof nm, &x, &y, &z);
        if (!warp_is_ground_anchor(nm, y)) continue;
        if (warp_is_downtown_name(nm)) {
            n_downtown++;
            sum_x += x;
            sum_z += z;
        }
        {
            double dx = (double)x - WARP_FALLBACK_X;
            double dz = (double)z - WARP_FALLBACK_Z;
            double d2 = dx * dx + dz * dz;
            if (!fb_target || d2 < fb_best) {
                fb_target = r;
                memcpy(fb_name, nm, sizeof fb_name);
                fb_x = x; fb_y = y; fb_z = z;
                fb_best = d2;
            }
        }
    }
    uint32_t target = 0;
    char tname[64] = {0};
    float tx = 0, ty = 0, tz = 0;
    if (n_downtown) {
        /* Pass 2: the rectangle member nearest the set centroid. */
        double cx = sum_x / n_downtown, cz = sum_z / n_downtown;
        double best = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t r = base + i * WARP_REGION_SIZE;
            char nm[64];
            float x, y, z;
            warp_read_region(r, nm, sizeof nm, &x, &y, &z);
            if (!warp_is_downtown_name(nm)) continue;
            if (!warp_is_ground_anchor(nm, y)) continue;
            {
                double dx = (double)x - cx, dz = (double)z - cz;
                double d2 = dx * dx + dz * dz;
                if (!target || d2 < best) {
                    target = r;
                    memcpy(tname, nm, sizeof tname);
                    tx = x; ty = y; tz = z;
                    best = d2;
                }
            }
        }
    } else if (fb_target) {
        target = fb_target;
        memcpy(tname, fb_name, sizeof tname);
        tx = fb_x; ty = fb_y; tz = fb_z;
        vlog("warp: no downtown rectangle ground regions; geometric fallback target '%s' at (%.1f, %.1f, %.1f)\n",
             tname, tx, ty, tz);
    }
    if (!target) {
        vlog("warp: no usable warp target in %u regions\n", count);
        set_status("Warp: no Downtown region in the list (see log)", 4000);
        return;
    }
    uint32_t po = LD32(hero + 0x14u);
    if (!po) {
        vlog("warp: hero %08x has no po object\n", hero);
        set_status("Warp: hero has no position object", 3000);
        return;
    }
    /* Unlock the region first, as the debug menu does (status bit 0). */
    ST8(target + WARP_REGION_STATUS, (uint8_t)(LD8(target + WARP_REGION_STATUS) & 0xFEu));
    if (!s_warp_po) s_warp_po = G(guest_alloc(64));
    for (int i = 0; i < 16; i++) ST32(s_warp_po + 4u * (uint32_t)i, LD32(po + 4u * (uint32_t)i));
    STF32(s_warp_po + 0x30u, tx);
    STF32(s_warp_po + 0x34u, ty);
    STF32(s_warp_po + 0x38u, tz);
    {
        uint32_t args[3] = { hero, s_warp_po, 1 };
        guest_call(WARP_TELEPORT_FN, 3, args);
    }
    vlog("warp: teleported hero %08x to '%s' (%.1f, %.1f, %.1f)\n",
         hero, tname, tx, ty, tz);
    set_status("Warped to Downtown", 3000);
    g_open = 0;  /* land with the menu closed, like the debug menu does */
}

void options_menu_update(uint64_t kDown, uint64_t kHeld, int32_t lx, int32_t ly) {
    (void)lx;
    (void)ly;
    static uint64_t s_vnext = 0, s_hnext = 0;
    static int s_vdir = 0, s_hdir = 0;
    if (!g_open) {
        s_vdir = s_hdir = 0;
        return;
    }

    /* Plus closes too: it is the button a player reaches for to get out of a menu. input.c swallows it until
       released, so the same press does not also pause the game behind the overlay. */
    if (kDown & (back_btn() | HidNpadButton_Plus)) {
        g_open = 0;
        apply_pending_clocks();
        s_armed_row = -1;
        vlog("options_menu: closed by %s\n", kDown & HidNpadButton_Plus ? "Plus" : "back button");
        return;
    }

    /* Repeat state never crosses a tab switch: holding Down while pressing
       R must not keep scrolling the new tab. */
    if (kDown & (HidNpadButton_L | HidNpadButton_ZL)) { change_tab(-1); s_vdir = s_hdir = 0; }
    if (kDown & (HidNpadButton_R | HidNpadButton_ZR)) { change_tab(+1); s_vdir = s_hdir = 0; }

    uint64_t now = now_ns();
    int rep = 0;
    int vstep = repeat_axis(kDown, kHeld, BTN_UP, BTN_DOWN, &s_vdir, &s_vnext, now, &rep);
    if (vstep) { view_move(vstep, !rep); s_armed_row = -1; }

    /* g_row is a view position; midx is the model index it points at.
       All row actions compare the model index, never the view position. */
    int midx = s_tab_views[g_tab][g_row];
    MenuRow* r = &s_tab_rows[g_tab][midx];

    int hstep = repeat_axis(kDown, kHeld, BTN_LEFT, BTN_RIGHT, &s_hdir, &s_hnext, now, &rep);
    if (hstep) change_value(r, midx, hstep);
    if (!(kHeld & (BTN_LEFT | BTN_RIGHT))) apply_pending_clocks();

    /* Actions fire on Confirm only. D-pad Right / stick-right used to fire
       them too, so a tilt (or stick drift) on Quit Game exited at once. */
    if (!(kDown & confirm_btn())) return;
    int row_key = g_tab * 64 + midx;
    if (g_tab == TAB_SYSTEM && midx == 0) {
        /* Only claim it when it happened: with no save partition mounted every write fails (handoff 1.9) */
        if (save_settings()) set_status("Settings saved (settings.ini & resolution.txt)", 4000);
        else set_status("Save failed - settings.ini could not be written", 4000);
    } else if (g_tab == TAB_SYSTEM && (midx == 1 || midx == 2)) {
        if (s_armed_row != row_key || now > s_armed_until) {
            s_armed_row = row_key;
            s_armed_until = now + 2000000000ull;
            snprintf(s_arm_msg, sizeof s_arm_msg, "Press {%c} again to %s",
                     confirm_letter(), midx == 1 ? "reset all settings" : "quit the game");
            set_status(s_arm_msg, 2000);
            return;
        }
        s_armed_row = -1;
        if (midx == 1) {
            remove(USM_DIR "settings.ini");
            remove(USM_DIR "registry.txt");
            remove(USM_DIR "resolution.txt");
            /* The guest boot distance and its crash-recovery copy too, or a
               reset renderer at 120 m would boot against the old distance.
               language.txt is deliberately not removed: resetting settings must not change the
               language of an install that may not even have the English text file. */
            remove(USM_DIR "distance.txt");
            remove(USM_DIR "distance.txt.tmp");
            /* Deletes on a journaled save:/ are only durable once committed. */
            fsdevCommitDevice("save");
            reset_defaults();
            s_pending_gpu = s_pending_cpu = 0;
            options_apply_gpu_profile(s_perf_rows[4].cur);
            options_apply_cpu_clock(s_perf_rows[5].cur);
            set_status("All settings reset - restart the game for guest settings to take effect", 4000);
        } else {
            vlog("options_menu: Quit Game confirmed by user -> exiting to Horizon OS\n");
            usm_exit_cleanly();
        }
    } else if (g_tab == TAB_QOL && midx == 4) {
        /* Confirm writes the language shown instead of stepping: Left/Right already choose and write,
           and this covers the start the row cannot step away from - language.txt absent, or naming a
           missing file, with the row already on the only (or first) installed language. */
        if (s_lang_count) language_write_selected();
    } else if (g_tab == TAB_DEBUG && midx == 5) {
        warp_to_downtown();
    } else if (g_tab == TAB_DEBUG && midx == 2) {
        /* Test prompts: one-shot sample line with live Switch button names. */
        snprintf(s_test_line, sizeof s_test_line,
                 "PRESS {%c} TO JUMP - {Y} TO PUNCH - {X} TO KICK", confirm_letter());
        set_status(s_test_line, 10000);
    } else {
        change_value(r, midx, +1);
        apply_pending_clocks();  /* a Confirm step is a single press: apply now */
    }
}

/* Modern Shader-based 2D GUI Renderer */
typedef struct {
    float x, y;
    float u, v;
    float r, g, b, a;
} MenuVert;

static GLuint s_prog = 0;
static GLuint s_vbo = 0;
static GLuint s_vao = 0;
static GLuint s_font_tex = 0;
static GLint s_u_res = -1;
static GLint s_u_tex = -1;
static GLint s_u_mode = -1;

static MenuVert s_verts[4096];
static int s_vert_count = 0;
static float s_char_u0[95], s_char_v0[95], s_char_u1[95], s_char_v1[95];

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512];
        glGetShaderInfoLog(s, sizeof buf, NULL, buf);
        vlog("options_menu: shader compile failed: %s\n%s\n", buf, src);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static void init_gui_gl(void) {
    if (s_prog) return;

    /* Create 256x256 RGBA atlas for Aileron font */
    static uint32_t atlas[256 * 256];
    memset(atlas, 0, sizeof atlas);
    int cx = 0, cy = 0;
    for (int i = 0; i < 95; i++) {
        int w = menu_font_w[i];
        /* 1 px transparent gutter right of and below every glyph: with
           GL_LINEAR at non-integer scales, edge texels blend with their
           neighbour, and packed edge to edge that neighbour is the next
           glyph (faint slivers beside letters). */
        if (cx + w + 1 > 256) { cx = 0; cy += MENU_FONT_H + 1; }
        s_char_u0[i] = (float)cx / 256.0f;
        s_char_v0[i] = (float)cy / 256.0f;
        s_char_u1[i] = (float)(cx + w) / 256.0f;
        s_char_v1[i] = (float)(cy + MENU_FONT_H) / 256.0f;

        const unsigned char* p = menu_font_px + menu_font_off[i];
        for (int row = 0; row < MENU_FONT_H; row++) {
            for (int col = 0; col < w; col++) {
                uint8_t a = p[row * w + col];
                atlas[(cy + row) * 256 + (cx + col)] = ((uint32_t)a << 24) | 0x00FFFFFFu;
            }
        }
        cx += w + 1;
    }

    glGenTextures(1, &s_font_tex);
    glBindTexture(GL_TEXTURE_2D, s_font_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    static const char* vs =
        "#version 430 core\n"
        "layout(location = 0) in vec2 a_pos;\n"
        "layout(location = 1) in vec2 a_uv;\n"
        "layout(location = 2) in vec4 a_col;\n"
        "uniform vec2 u_res;\n"
        "out vec2 v_uv;\n"
        "out vec4 v_col;\n"
        "void main() {\n"
        "    v_uv = a_uv;\n"
        "    v_col = a_col;\n"
        "    gl_Position = vec4(a_pos.x / u_res.x * 2.0 - 1.0, 1.0 - a_pos.y / u_res.y * 2.0, 0.0, 1.0);\n"
        "}\n";

    static const char* fs =
        "#version 430 core\n"
        "precision mediump float;\n"
        "uniform sampler2D u_tex;\n"
        "uniform int u_mode;\n"
        "in vec2 v_uv;\n"
        "in vec4 v_col;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    if (u_mode == 1) {\n"
        "        fragColor = texture(u_tex, v_uv) * v_col;\n"
        "    } else {\n"
        "        fragColor = v_col;\n"
        "    }\n"
        "}\n";

    GLuint v = compile_shader(GL_VERTEX_SHADER, vs);
    GLuint f = compile_shader(GL_FRAGMENT_SHADER, fs);
    s_prog = glCreateProgram();
    glAttachShader(s_prog, v);
    glAttachShader(s_prog, f);
    glLinkProgram(s_prog);
    glDeleteShader(v);
    glDeleteShader(f);

    s_u_res = glGetUniformLocation(s_prog, "u_res");
    s_u_tex = glGetUniformLocation(s_prog, "u_tex");
    s_u_mode = glGetUniformLocation(s_prog, "u_mode");

    glGenVertexArrays(1, &s_vao);
    glBindVertexArray(s_vao);
    glGenBuffers(1, &s_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof s_verts, NULL, GL_DYNAMIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(MenuVert), (void*)offsetof(MenuVert, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(MenuVert), (void*)offsetof(MenuVert, u));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(MenuVert), (void*)offsetof(MenuVert, r));

    glBindVertexArray(0);
}

static void flush_verts(int mode) {
    if (s_vert_count == 0) return;
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glUniform1i(s_u_mode, mode);
    glBufferSubData(GL_ARRAY_BUFFER, 0, s_vert_count * sizeof(MenuVert), s_verts);
    glDrawArrays(GL_TRIANGLES, 0, s_vert_count);
    s_vert_count = 0;
}

static void add_quad(float x0, float y0, float x1, float y1,
                     float u0, float v0, float u1, float v1,
                     float r, float g, float b, float a) {
    if (s_vert_count + 6 > 4096) return;
    MenuVert* v = &s_verts[s_vert_count];
    v[0] = (MenuVert){x0, y0, u0, v0, r, g, b, a};
    v[1] = (MenuVert){x1, y0, u1, v0, r, g, b, a};
    v[2] = (MenuVert){x0, y1, u0, v1, r, g, b, a};
    v[3] = (MenuVert){x1, y0, u1, v0, r, g, b, a};
    v[4] = (MenuVert){x1, y1, u1, v1, r, g, b, a};
    v[5] = (MenuVert){x0, y1, u0, v1, r, g, b, a};
    s_vert_count += 6;
}

static void draw_rect(float x, float y, float w, float h, float r, float g, float b, float a) {
    add_quad(x, y, x + w, y + h, 0, 0, 1, 1, r, g, b, a);
}

/* Comic look helpers: one solid triangle (flushing when the buffer fills), and a line of width w (a quad along the segment). Solid pass (mode 0) only. */
static void add_tri(float x0, float y0, float x1, float y1, float x2, float y2, float r, float g, float b, float a) {
    if (s_vert_count + 3 > 4096) flush_verts(0);  /* solid pass only, so a mid-pass flush keeps the draw order */
    MenuVert* v = &s_verts[s_vert_count];
    v[0] = (MenuVert){x0, y0, 0, 0, r, g, b, a};
    v[1] = (MenuVert){x1, y1, 0, 0, r, g, b, a};
    v[2] = (MenuVert){x2, y2, 0, 0, r, g, b, a};
    s_vert_count += 3;
}
/* The segment is first clipped to the box (Liang-Barsky), so the web never paints over the game outside the panel. */
static void add_line_clipped(float x0, float y0, float x1, float y1, float w, float bx0, float by0, float bx1, float by1,
                             float r, float g, float b, float a) {
    float t0 = 0.0f, t1 = 1.0f, dx = x1 - x0, dy = y1 - y0;
    const float p[4] = {-dx, dx, -dy, dy}, q[4] = {x0 - bx0, bx1 - x0, y0 - by0, by1 - y0};
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0.0f) { if (q[i] < 0.0f) return; continue; }
        float t = q[i] / p[i];
        if (p[i] < 0.0f) { if (t > t1) return; if (t > t0) t0 = t; }
        else             { if (t < t0) return; if (t < t1) t1 = t; }
    }
    float ax = x0 + t0 * dx, ay = y0 + t0 * dy, ex = x0 + t1 * dx, ey = y0 + t1 * dy;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.001f) return;
    float nx = -dy / len * w * 0.5f, ny = dx / len * w * 0.5f;
    add_tri(ax + nx, ay + ny, ex + nx, ey + ny, ax - nx, ay - ny, r, g, b, a);
    add_tri(ex + nx, ey + ny, ex - nx, ey - ny, ax - nx, ay - ny, r, g, b, a);
}

/* Fake italic: the top verts shift +shear in x, the bottom verts stay, so the
   glyph leans right. Advance widths are unchanged, so text_width() still
   matches. shear 0 is upright text. */
/* Button icons (A1): the game's own prompt atlas (glyphs.h, Kenney Input
   Prompts, CC0), already uploaded by gl.c, so the overlay adds no texture.
   Slots: 0 B, 1 A, 2 Y, 3 X, 4 L, 5 R. Icon quads are queued apart from the
   glyph quads and drawn in one batch at the end of the frame, with the icon
   texture bound. 0 = no texture: tokens fall back to text. */
#define ICON_SLOTS 8
static GLuint s_icon_tex = 0;
static MenuVert s_icon_verts[64 * 6];
static int s_icon_count = 0;

static int icon_slot(char c) {
    switch (c) {
        case 'B': return 0; case 'A': return 1; case 'Y': return 2;
        case 'X': return 3; case 'L': return 4; case 'R': return 5;
        default: return -1;
    }
}

/* Parses an icon token at str ("{B}" or "{(B)}"). Returns its length and the
   slot, and the text to draw instead when there is no icon texture. */
static int parse_token(const char* str, int* slot, char* fallback) {
    if (str[0] != '{') return 0;
    int paren = str[1] == '(';
    const char* p = str + 1 + paren;
    int sl = icon_slot(p[0]);
    if (sl < 0) return 0;
    if (paren && p[1] != ')') return 0;
    const char* end = p + 1 + paren;
    if (*end != '}') return 0;
    *slot = sl;
    if (paren) { fallback[0] = '('; fallback[1] = p[0]; fallback[2] = ')'; fallback[3] = 0; }
    else       { fallback[0] = p[0]; fallback[1] = 0; }
    return (int)(end - str) + 1;
}

static float icon_size(float scale) { return (float)MENU_FONT_H * scale * 0.9f; }

static void queue_icon(float x, float y, float size, int slot, float a) {
    if (s_icon_count + 6 > (int)(sizeof s_icon_verts / sizeof s_icon_verts[0])) return;
    float u0 = (float)slot / ICON_SLOTS, u1 = (float)(slot + 1) / ICON_SLOTS;
    MenuVert* v = &s_icon_verts[s_icon_count];
    v[0] = (MenuVert){x, y, u0, 0, 1, 1, 1, a};
    v[1] = (MenuVert){x + size, y, u1, 0, 1, 1, 1, a};
    v[2] = (MenuVert){x, y + size, u0, 1, 1, 1, 1, a};
    v[3] = (MenuVert){x + size, y, u1, 0, 1, 1, 1, a};
    v[4] = (MenuVert){x + size, y + size, u1, 1, 1, 1, 1, a};
    v[5] = (MenuVert){x, y + size, u0, 1, 1, 1, 1, a};
    s_icon_count += 6;
}

/* Fake italic: the top verts shift +shear in x, the bottom verts stay, so the
   glyph leans right. Advance widths are unchanged, so text_width() still
   matches. shear 0 is upright text. Icon tokens become icons (upright). */
static void draw_text_shear(float x, float y, float scale, const char* str,
                            float r, float g, float b, float a, float shear) {
    if (!str) return;
    float cur_x = x;
    float gh = (float)MENU_FONT_H * scale;
    while (*str) {
        int slot; char fb[4];
        int tl = parse_token(str, &slot, fb);
        if (tl) {
            str += tl;
            if (s_icon_tex) {
                float sz = icon_size(scale);
                if (a > 0.5f && !(r == 0.0f && g == 0.0f && b == 0.0f))  /* not in outline passes */
                    queue_icon(cur_x, y + (gh - sz) * 0.5f, sz, slot, a);
                cur_x += sz + 1.0f * scale;
            } else {
                draw_text_shear(cur_x, y, scale, fb, r, g, b, a, shear);
                for (const char* f = fb; *f; f++) cur_x += (float)menu_font_w[*f - 32] * scale + 1.0f * scale;
            }
            continue;
        }
        unsigned char c = (unsigned char)*str++;
        if (c < 32 || c > 126) c = 32;
        int idx = c - 32;
        float gw = (float)menu_font_w[idx] * scale;
        if (s_vert_count + 6 <= 4096) {
            MenuVert* v = &s_verts[s_vert_count];
            float u0 = s_char_u0[idx], v0 = s_char_v0[idx], u1 = s_char_u1[idx], v1 = s_char_v1[idx];
            float x0 = cur_x, x1 = cur_x + gw, y0 = y, y1 = y + gh;
            v[0] = (MenuVert){x0 + shear, y0, u0, v0, r, g, b, a};
            v[1] = (MenuVert){x1 + shear, y0, u1, v0, r, g, b, a};
            v[2] = (MenuVert){x0, y1, u0, v1, r, g, b, a};
            v[3] = (MenuVert){x1 + shear, y0, u1, v0, r, g, b, a};
            v[4] = (MenuVert){x1, y1, u1, v1, r, g, b, a};
            v[5] = (MenuVert){x0, y1, u0, v1, r, g, b, a};
            s_vert_count += 6;
        }
        cur_x += gw + 1.0f * scale;
    }
}

static void draw_text(float x, float y, float scale, const char* str, float r, float g, float b, float a) {
    draw_text_shear(x, y, scale, str, r, g, b, a, 0.0f);
}

/* Visible width of a string at a scale, matching draw_text's advance (glyph
   width + 1 px per char, no trailing gap). */
static float text_width(const char* str, float scale) {
    if (!str) return 0.0f;
    float w = 0.0f;
    while (*str) {
        int slot; char fb[4];
        int tl = parse_token(str, &slot, fb);
        if (tl) {
            str += tl;
            if (s_icon_tex) w += icon_size(scale) + 1.0f * scale;
            else for (const char* f = fb; *f; f++) w += (float)menu_font_w[*f - 32] * scale + 1.0f * scale;
            continue;
        }
        unsigned char c = (unsigned char)*str++;
        if (c < 32 || c > 126) c = 32;
        w += (float)menu_font_w[c - 32] * scale + 1.0f * scale;
    }
    if (w > 0.0f) w -= 1.0f * scale;
    return w;
}

/* The game's italic: ~6 degrees, i.e. +3 px over a 28 px cell at scale 1.0
   (sampled from the game's menus). */
#define ITALIC_SHEAR 3.0f

/* Headers and tab titles: italic plus a 1 px black outline (four offset
   passes under the colour pass). Rows stay single-pass: a 5-pass outline on
   every visible row would blow the 4096-vert budget. */
static void draw_text_title(float x, float y, float scale, const char* str,
                            float r, float g, float b, float a) {
    float shear = ITALIC_SHEAR * scale;
    draw_text_shear(x - 1.0f, y, scale, str, 0.0f, 0.0f, 0.0f, a, shear);
    draw_text_shear(x + 1.0f, y, scale, str, 0.0f, 0.0f, 0.0f, a, shear);
    draw_text_shear(x, y - 1.0f, scale, str, 0.0f, 0.0f, 0.0f, a, shear);
    draw_text_shear(x, y + 1.0f, scale, str, 0.0f, 0.0f, 0.0f, a, shear);
    draw_text_shear(x, y, scale, str, r, g, b, a, shear);
}

static void cleanup_gui_gl_state(void) {
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glUseProgram(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl_bind_main_vao();
}

/* ---- Overlay look (720p geometry; colours sampled from the game's menus) ---- */
#define COL_MAROON   0.388f, 0.082f, 0.082f  /* #631515: banners, tab bar, highlight, footer bar */
#define COL_YELLOW   0.84f, 0.76f, 0.26f     /* #D6C242: active row, headers, active tab */
#define COL_ORANGE   0.776f, 0.467f, 0.243f  /* #C6773E: active value */
#define COL_ORANGE_D 0.702f, 0.416f, 0.216f  /* #B36A37: inactive value */
#define COL_PANEL    0.06f, 0.09f, 0.06f     /* opaque: the game frame must not bleed through */

/* Row pitch is the one layout constant: everything below derives from it.
   48 px gives the 1.1x italic active row room to breathe; 42 px also works
   (11 rows visible instead of 10). */
#define ROW_PITCH      48.0f
#define ROW_GAP         6.0f                       /* between highlight rects */
#define ROW_RECT_H     (ROW_PITCH - ROW_GAP)
#define ROW_ZONE_TOP  111.0f
#define ROW_ZONE_BOT  591.0f                       /* 9 px above the help box */
#define MAX_VIS       ((int)((ROW_ZONE_BOT - ROW_ZONE_TOP) / ROW_PITCH))
#define ROW_SCALE      0.95f
#define ACTIVE_SCALE   1.1f
#define HEADER_SCALE   1.25f
#define TAB_SCALE      1.25f
#define HELP_Y        600.0f
#define HELP_H         56.0f
#define FOOTER_H       28.0f
#define VALUE_RIGHT    90.0f                       /* value right edge = screen_w - this */

/* y that vertically centres a text cell of scale s in a box at top, height h */
static float centre_y(float top, float h, float s) { return top + (h - (float)MENU_FONT_H * s) * 0.5f; }

static float s_fps = 30.0f;  /* presented frames per second, for the counter and the Debug rows */

/* The text a row shows on the right, for the current tab: System actions and SESSION, the Controller Map and the
   Debug RUNTIME rows are built live, everything else comes from the model. arrows wraps a multi-option value in
   "<  >"; Classic always does, Comic only on the selected row. NULL when the row has no value. */
static const char* row_value(int entry, char* val_buf, size_t n, int arrows) {
    if (g_tab == TAB_SYSTEM && entry <= 2) {
        const char* verb = (entry == 0) ? "Save" : (entry == 1) ? "Reset" : "Exit";
        snprintf(val_buf, n, "[ Press {%c} to %s ]", confirm_letter(), verb);
        return val_buf;
    } else if (g_tab == TAB_SYSTEM && entry == 3) {
#ifdef USM_BUILD_SHA
        snprintf(val_buf, n, "%s (%s)", USM_BUILD_SHA, USM_BUILD_BRANCH);
#else
        snprintf(val_buf, n, "%s %s", __DATE__, __TIME__);
#endif
        return val_buf;
    } else if (g_tab == TAB_SYSTEM && entry == 4) {
        /* Selected profiles (settings, not a hardware readback). */
        int ci = s_perf_rows[5].cur, gi = s_perf_rows[4].cur;
        if (ci < 0 || ci >= s_perf_rows[5].num_opts) ci = 0;
        if (gi < 0 || gi >= s_perf_rows[4].num_opts) gi = 0;
        snprintf(val_buf, n, "%s / %s", s_perf_rows[5].opts[ci], s_perf_rows[4].opts[gi]);
        return val_buf;
    } else if (g_tab == TAB_SYSTEM && entry == 7) {
        mods_status(val_buf, (unsigned)n); /* boot index, read-only */
        return val_buf;
    } else if (g_tab == TAB_DEBUG && entry == 3) {
        snprintf(val_buf, n, "%.1f", s_fps);
        return val_buf;
    } else if (g_tab == TAB_DEBUG && entry == 4) {
        snprintf(val_buf, n, "%.1f ms", s_fps > 0.1f ? 1000.0f / s_fps : 0.0f);
        return val_buf;
    } else if (g_tab == TAB_CONTROLS && entry >= 3 && entry <= 12) {
        map_label(entry - 2, val_buf, n);
        return val_buf;
    } else {
        int cur_val = s_tab_rows[g_tab][entry].cur;
        if (cur_val >= 0 && cur_val < s_tab_rows[g_tab][entry].num_opts) {
            if (arrows && s_tab_rows[g_tab][entry].num_opts > 1) snprintf(val_buf, n, "<  %s  >", s_tab_rows[g_tab][entry].opts[cur_val]);
            else snprintf(val_buf, n, "%s", s_tab_rows[g_tab][entry].opts[cur_val]);
            return val_buf;
        }
    }
    return NULL;
}

/* ---- Comic look (Graphics > Menu look) ----
   The approved proposal (overlay-mockups/usm.png, Dec 15), drawn for real: a comic panel with a thick ink keyline and
   an offset red print shadow, OPTIONS lettering, slanted tab banners, yellow caption boxes for sections, a slanted
   maroon banner for the selected row, a NOW card for the four settings that cost frame rate, help in a speech bubble,
   and button prompts in ink circles. The one change from the proposal, Brandon's: the backdrop's speed lines are a
   spider web. The maroon and yellow are the game's (COL_MAROON, COL_YELLOW above); the rest is shapes and the
   overlay's own Aileron font, the approved spider, city band, bust and pointers load at runtime from the player's own dump (below).
   Geometry is the proposal's 1280x720 layout, scaled to the screen's height and centred. Classic never gets here. */
#define COL_INK   0.0f, 0.0f, 0.0f
#define COL_PAPER 0.980f, 0.973f, 0.941f  /* #FAF8F0 */
static int comic_look(void) { return s_graphics_rows[6].cur == 1; }

static float s_ck = 1.0f, s_cox = 0.0f;           /* this frame's scale and x offset from the 1280x720 layout */
#define CX(x) (s_cox + (x) * s_ck)
#define CY(y) ((y) * s_ck)
#define CS(v) ((v) * s_ck)
#define C255(r, g, b) (r) / 255.0f, (g) / 255.0f, (b) / 255.0f

static void c_rect(float x0, float y0, float x1, float y1, float r, float g, float b, float a) {
    add_tri(CX(x0), CY(y0), CX(x1), CY(y0), CX(x0), CY(y1), r, g, b, a);
    add_tri(CX(x1), CY(y0), CX(x1), CY(y1), CX(x0), CY(y1), r, g, b, a);
}
/* A banner slanted like the game's: the top edge is pushed right by skew. */
static void c_para(float x0, float y0, float x1, float y1, float skew, float r, float g, float b, float a) {
    add_tri(CX(x0 + skew), CY(y0), CX(x1 + skew), CY(y0), CX(x0), CY(y1), r, g, b, a);
    add_tri(CX(x1 + skew), CY(y0), CX(x1), CY(y1), CX(x0), CY(y1), r, g, b, a);
}
static void c_disc(float cx, float cy, float rad, int segs, float r, float g, float b, float a) {
    for (int i = 0; i < segs; i++) {
        float t0 = 6.2832f * i / segs, t1 = 6.2832f * (i + 1) / segs;
        add_tri(CX(cx), CY(cy), CX(cx + cosf(t0) * rad), CY(cy + sinf(t0) * rad), CX(cx + cosf(t1) * rad),
                CY(cy + sinf(t1) * rad), r, g, b, a);
    }
}
static void c_rrect(float x0, float y0, float x1, float y1, float rad, float r, float g, float b, float a) {
    c_rect(x0 + rad, y0, x1 - rad, y1, r, g, b, a);
    c_rect(x0, y0 + rad, x0 + rad, y1 - rad, r, g, b, a);
    c_rect(x1 - rad, y0 + rad, x1, y1 - rad, r, g, b, a);
    const float cx[4] = {x0 + rad, x1 - rad, x1 - rad, x0 + rad}, cy[4] = {y0 + rad, y0 + rad, y1 - rad, y1 - rad};
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 6; i++) {
            float t0 = 3.1416f + 1.5708f * (c + i / 6.0f), t1 = 3.1416f + 1.5708f * (c + (i + 1) / 6.0f);
            add_tri(CX(cx[c]), CY(cy[c]), CX(cx[c] + cosf(t0) * rad), CY(cy[c] + sinf(t0) * rad),
                    CX(cx[c] + cosf(t1) * rad), CY(cy[c] + sinf(t1) * rad), r, g, b, a);
        }
}

/* Text in layout units: size is the proposal's pixel size (its fonts were sized in px; Aileron's 28 px cell at
   scale 1.0 reads like a 20 px face, hence /20). align: 0 left, 1 centre, 2 right of x; y is the text's middle.
   bold draws a second pass a pixel over; outline rings it in ink first. Flushes the text pass when the buffer fills. */
static void c_text(float x, float y, float size, const char* str, int align, int italic, int bold, float outline,
                   float r, float g, float b, float a) {
    if (!str || !*str) return;
    float sc = CS(size / 20.0f), w = text_width(str, sc);
    float tx = CX(x) - (align == 1 ? w * 0.5f : align == 2 ? w : 0.0f);
    float ty = CY(y) - (float)MENU_FONT_H * sc * 0.5f;
    float sh = italic ? ITALIC_SHEAR * sc : 0.0f;
    int need = (int)strlen(str) * 6 * (2 + (outline > 0.0f ? 16 : 0));
    if (s_vert_count + need > 4096) flush_verts(1);
    if (outline > 0.0f) {
        float o = CS(outline);
        for (int i = 0; i < 16; i++) {
            float t = 6.2832f * i / 16.0f;
            draw_text_shear(tx + cosf(t) * o, ty + sinf(t) * o, sc, str, COL_INK, a, sh);
        }
    }
    draw_text_shear(tx, ty, sc, str, r, g, b, a, sh);
    if (bold) draw_text_shear(tx + CS(0.8f), ty, sc, str, r, g, b, a, sh);
}
static float c_text_w(const char* str, float size) { return text_width(str, size / 20.0f); }  /* in layout px */

/* The backdrop: a spider web hung from the panel's top-right corner, spreading down and left over the list where
   the proposal had speed lines. Spokes run out from the anchor; each ring sags toward the anchor between spokes,
   drawn as a short curve, the way silk hangs. Faint, so the rows stay the thing you read. */
static void c_web(void) {
    enum { SPOKES = 14, RINGS = 11, SUB = 4 };
    const float ax = 1212.0f, ay = 52.0f, w = CS(1.6f), al = 0.17f;
    const float bx0 = CX(66.0f), by0 = CY(52.0f), bx1 = CX(1212.0f), by1 = CY(680.0f);
    float ca[SPOKES], sa[SPOKES];
    for (int i = 0; i < SPOKES; i++) {
        float t = 1.5708f + 1.5708f * (float)i / (SPOKES - 1);
        ca[i] = cosf(t); sa[i] = sinf(t);
        add_line_clipped(CX(ax), CY(ay), CX(ax + ca[i] * 1500.0f), CY(ay + sa[i] * 1500.0f), w, bx0, by0, bx1, by1,
                         C255(150, 170, 200), al);
    }
    for (int k = 1; k <= RINGS; k++) {
        float rad = 46.0f * powf((float)k, 1.3f);
        for (int i = 0; i + 1 < SPOKES; i++) {
            float x0 = ax + ca[i] * rad, y0 = ay + sa[i] * rad, x1 = ax + ca[i + 1] * rad, y1 = ay + sa[i + 1] * rad;
            float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f;
            float qx = mx + (ax - mx) * 0.12f, qy = my + (ay - my) * 0.12f;  /* the sag's control point */
            float px = x0, py = y0;
            for (int s = 1; s <= SUB; s++) {
                float t = (float)s / SUB, u = 1.0f - t;
                float nx = u * u * x0 + 2 * u * t * qx + t * t * x1, ny = u * u * y0 + 2 * u * t * qy + t * t * y1;
                add_line_clipped(CX(px), CY(py), CX(nx), CY(ny), w, bx0, by0, bx1, by1, C255(150, 170, 200), al);
                px = nx; py = ny;
            }
        }
    }
}

/* The NOW card's short forms: the first word of an option, or for the resolution the "720p"-style token. */
static void short_value(const char* opt, int res, char* out, size_t n) {
    if (res)
        for (const char* p = opt; *p; p++)
            if (*p >= '0' && *p <= '9' && (p == opt || p[-1] == ' ')) {
                const char* q = p;
                while (*q >= '0' && *q <= '9') q++;
                if (*q == 'p') { snprintf(out, n, "%.*s", (int)(q - p + 1), p); return; }
            }
    size_t k = 0;
    while (opt[k] && opt[k] != ' ' && k + 1 < n) { out[k] = opt[k]; k++; }
    out[k] = 0;
}

/* Approved Comic art, loaded at runtime from the player's own dump only.
   GAME.PCPACK carries the white spider (#0), spider token (#4), Spider-Man
   bust (#6) and city band (#33) as DXT1 DDS textures; data/ump.dat is the
   UMP marker, a renamed 64x64 RGBA PNG. No game art is in this repo or the
   NRO. Every texture is optional: a missing or mismatched file leaves
   Claude's drawn Comic menu usable without that piece. */
enum { ART_SPIDER, ART_TOKEN, ART_BUST, ART_CITY, ART_UMP, ART_COUNT };
static GLuint s_art_tex[ART_COUNT];
static int s_art_tried = 0;

static uint32_t art_le32(const unsigned char* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint32_t art_be32(const unsigned char* p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static unsigned char* art_read(const char* game_path, size_t cap, size_t* out_n) {
    char path[512];
    map_path(game_path, path, sizeof path);
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char* d = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n > 0 && (size_t)n <= cap && fseek(f, 0, SEEK_SET) == 0) {
        d = malloc((size_t)n);
        if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
    }
    fclose(f);
    if (d) *out_n = (size_t)n;
    return d;
}
static GLuint art_upload(const unsigned char* rgba, int w, int h) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, s_font_tex);
    return tex;
}
/* DXT1 with its one-bit alpha, to RGBA8. These are tiny UI textures, so
   decoding once at first Comic open keeps one texture path for all art. */
static unsigned char* art_dxt1(const unsigned char* src, int w, int h) {
    unsigned char* out = calloc((size_t)w * h, 4);
    if (!out) return NULL;
    for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 4, src += 8) {
        unsigned c0 = src[0] | src[1] << 8, c1 = src[2] | src[3] << 8;
        unsigned char pal[4][4];
        const unsigned cs[2] = {c0, c1};
        for (int i = 0; i < 2; i++) {
            pal[i][0] = (unsigned char)(((cs[i] >> 11) & 31) * 255 / 31);
            pal[i][1] = (unsigned char)(((cs[i] >> 5) & 63) * 255 / 63);
            pal[i][2] = (unsigned char)((cs[i] & 31) * 255 / 31);
            pal[i][3] = 255;
        }
        if (c0 > c1) {
            for (int i = 0; i < 3; i++) {
                pal[2][i] = (unsigned char)((2 * pal[0][i] + pal[1][i]) / 3);
                pal[3][i] = (unsigned char)((pal[0][i] + 2 * pal[1][i]) / 3);
            }
            pal[2][3] = pal[3][3] = 255;
        } else {
            for (int i = 0; i < 3; i++) pal[2][i] = (unsigned char)((pal[0][i] + pal[1][i]) / 2);
            pal[2][3] = 255;
            pal[3][0] = pal[3][1] = pal[3][2] = pal[3][3] = 0;
        }
        uint32_t bits = art_le32(src + 4);
        for (int i = 0; i < 16; i++) {
            int x = bx + (i & 3), y = by + (i >> 2);
            if (x < w && y < h) memcpy(out + ((size_t)y * w + x) * 4, pal[(bits >> (2 * i)) & 3], 4);
        }
    }
    return out;
}
/* PCPACK entry names are not parsed: DDS headers are scanned in file order,
   exactly as the extracted-sheet audit counted them, and a wanted texture
   must match index, dimensions, DXT1 FourCC and available bytes. Caps keep
   a wrong or hostile file from turning this into unbounded work. */
static void art_load_pack(void) {
    static const struct { int art, index, w, h; } want[] = {
        {ART_SPIDER, 0, 256, 128}, {ART_TOKEN, 4, 32, 32},
        {ART_BUST, 6, 128, 256}, {ART_CITY, 33, 256, 64},
    };
    size_t n = 0;
    unsigned char* d = art_read("data/packs/pc/GAME.PCPACK", 16u << 20, &n);
    if (!d) return;
    int index = 0;
    for (size_t i = 0; i + 128 <= n && index < 256; i++) {
        if (memcmp(d + i, "DDS ", 4) || art_le32(d + i + 4) != 124 || art_le32(d + i + 76) != 32) continue;
        int h = (int)art_le32(d + i + 12), w = (int)art_le32(d + i + 16);
        if (w <= 0 || h <= 0 || w > 2048 || h > 2048) continue;
        for (size_t k = 0; k < sizeof want / sizeof want[0]; k++) {
            if (index != want[k].index || w != want[k].w || h != want[k].h) continue;
            size_t bytes = (size_t)((w + 3) / 4) * ((h + 3) / 4) * 8;
            if (memcmp(d + i + 84, "DXT1", 4) || i + 128 + bytes > n) continue;
            unsigned char* rgba = art_dxt1(d + i + 128, w, h);
            if (rgba) { s_art_tex[want[k].art] = art_upload(rgba, w, h); free(rgba); }
        }
        index++;
        i += 127;  /* headers never overlap; loop adds the last byte */
    }
    free(d);
}
/* The one loose texture: ump.dat is an 8-bit non-interlaced RGB/RGBA PNG.
   Only that shape is accepted, with size and chunk caps throughout. */
static void art_load_ump(void) {
    size_t n = 0;
    unsigned char* d = art_read("data/ump.dat", 256u << 10, &n);
    static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (!d || n < 8 || memcmp(d, sig, 8)) { free(d); return; }
    int w = 0, h = 0, channels = 0;
    unsigned char* idat = NULL;
    size_t idat_n = 0;
    for (size_t i = 8; i + 12 <= n;) {
        size_t len = art_be32(d + i);
        if (len > n || i + 12 + len > n) break;
        const unsigned char* type = d + i + 4, *body = d + i + 8;
        if (!memcmp(type, "IHDR", 4) && len == 13) {
            w = (int)art_be32(body); h = (int)art_be32(body + 4);
            if (body[8] != 8 || body[10] || body[11] || body[12]) break;
            channels = body[9] == 6 ? 4 : body[9] == 2 ? 3 : 0;
        } else if (!memcmp(type, "IDAT", 4) && len) {
            unsigned char* grown = realloc(idat, idat_n + len);
            if (!grown) break;
            idat = grown; memcpy(idat + idat_n, body, len); idat_n += len;
        } else if (!memcmp(type, "IEND", 4)) break;
        i += 12 + len;
    }
    free(d);
    if (w != 64 || h != 64 || !channels || !idat) { free(idat); return; }
    size_t stride = (size_t)w * channels, raw_n = (stride + 1) * h;
    unsigned char* raw = malloc(raw_n), *rgba = calloc((size_t)w * h, 4);
    uLongf got = (uLongf)raw_n;
    int ok = raw && rgba && uncompress(raw, &got, idat, (uLong)idat_n) == Z_OK && got == raw_n;
    free(idat);
    for (int y = 0; ok && y < h; y++) {
        unsigned char* row = raw + (size_t)y * (stride + 1) + 1;
        const unsigned char* up = y ? row - stride - 1 : NULL;
        int filter = row[-1];
        if (filter > 4) { ok = 0; break; }
        for (size_t x = 0; x < stride; x++) {
            int a = x >= (size_t)channels ? row[x - channels] : 0;
            int b = up ? up[x] : 0;
            int c = up && x >= (size_t)channels ? up[x - channels] : 0;
            int pred = filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : 0;
            if (filter == 4) {
                int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
                pred = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            row[x] = (unsigned char)(row[x] + pred);
        }
        for (int x = 0; x < w; x++) {
            unsigned char* dst = rgba + ((size_t)y * w + x) * 4;
            memcpy(dst, row + (size_t)x * channels, (size_t)channels);
            if (channels == 3) dst[3] = 255;
        }
    }
    if (ok) s_art_tex[ART_UMP] = art_upload(rgba, w, h);
    free(raw); free(rgba);
}
static void comic_art_load(void) {
    if (s_art_tried) return;
    s_art_tried = 1;
    art_load_pack();
    art_load_ump();
    vlog("options: comic art spider=%d token=%d bust=%d city=%d ump=%d\n",
         !!s_art_tex[ART_SPIDER], !!s_art_tex[ART_TOKEN], !!s_art_tex[ART_BUST],
         !!s_art_tex[ART_CITY], !!s_art_tex[ART_UMP]);
}
static void comic_art_cleanup(void) {
    for (int i = 0; i < ART_COUNT; i++)
        if (s_art_tex[i]) { glDeleteTextures(1, &s_art_tex[i]); s_art_tex[i] = 0; }
    s_art_tried = 0;
}
static void c_art(int art, float x, float y, float w, float h,
                  float u0, float v0, float u1, float v1, float shade) {
    if (!s_art_tex[art]) return;
    glBindTexture(GL_TEXTURE_2D, s_art_tex[art]);
    add_quad(CX(x), CY(y), CX(x + w), CY(y + h), u0, v0, u1, v1, shade, shade, shade, 1.0f);
    flush_verts(1);
    glBindTexture(GL_TEXTURE_2D, s_font_tex);
}

#define C_ROW_TOP   142.0f
#define C_ROW_BOT   506.0f   /* the speech bubble's tail starts below this */
#define C_ROW_H      47.0f
#define C_HDR_H      43.0f   /* pitch fits all of Graphics above the bubble; longer tabs still scroll */

static void render_comic(float sw, float sh) {
    s_ck = sh / 720.0f;
    s_cox = (sw - 1280.0f * s_ck) * 0.5f;
    comic_art_load();
    const int8_t* view = s_tab_views[g_tab];
    const int count = s_tab_view_counts[g_tab];

    /* Scroll: the first entry shown is the latest one that still lets the selected row fit above the bubble. */
    int top = 0;
    for (;;) {
        float y = C_ROW_TOP;
        for (int r = top; r < g_row; r++) y += view[r] < 0 ? C_HDR_H : C_ROW_H;
        if (y + 42.0f <= C_ROW_BOT || top >= g_row) break;
        top++;
    }
    int end = top;
    for (float y = C_ROW_TOP; end < count; end++) {
        float h = view[end] < 0 ? 34.0f : 42.0f;
        if (y + h > C_ROW_BOT) break;
        y += view[end] < 0 ? C_HDR_H : C_ROW_H;
    }
    while (end - 1 > g_row && view[end - 1] < 0) end--;              /* no caption box left hanging with no row under it */

    /* ---- Solid shapes (mode 0) ---- */
    c_rect(74, 60, 1232, 700, C255(150, 20, 20), 1.0f);              /* red print shadow */
    c_rect(60, 46, 1218, 686, COL_INK, 1.0f);                        /* ink keyline */
    c_rect(66, 52, 1212, 680, C255(22, 26, 38), 1.0f);               /* the panel */
    for (int yy = 60; yy < 680; yy += 12)                            /* halftone dots fading down the left edge */
        for (int xx = 70; xx < 420; xx += 12) {
            float rad = 2.6f - (xx - 70) / 140.0f;
            rad *= (yy % 24 == 0) ? 1.0f : 0.6f;
            if (rad > 0.3f) c_disc((float)xx, (float)yy, rad, 6, 1, 1, 1, 0.12f);
        }
    c_web();
    flush_verts(0);
    if (s_art_tex[ART_CITY]) {  /* darkened title city band behind OPTIONS and the tabs, mirror-tiled so repeats meet */
        for (int i = 0; i < 4; i++)
            c_art(ART_CITY, 66.0f + i * 286.5f, 52, 286.5f, 72,
                  i & 1 ? 1.0f : 0.0f, 0, i & 1 ? 0.0f : 1.0f, 1, 0.62f);
        c_rect(66, 122, 1212, 125, COL_INK, 1.0f);
        flush_verts(0);
    }

    float tx = 470.0f, tab_x[NUM_TABS], tab_w[NUM_TABS];             /* slanted tab banners, inked */
    for (int t = 0; t < NUM_TABS; t++) {
        float w = c_text_w(kTabNames[t], 17.0f) + 30.0f;
        tab_x[t] = tx; tab_w[t] = w;
        c_para(tx - 3, 67, tx + w + 3, 109, 10, COL_INK, 1.0f);
        if (t == g_tab) c_para(tx, 70, tx + w, 106, 10, COL_MAROON, 1.0f);
        else            c_para(tx, 70, tx + w, 106, 10, C255(54, 60, 74), 1.0f);
        tx += w + 8.0f;
    }

    MenuRow* rows = s_tab_rows[g_tab];
    float y = C_ROW_TOP, sel_y = -1.0f;
    for (int r = top; r < end; r++) {                                /* caption boxes and the selected banner */
        if (view[r] < 0) {
            float w = c_text_w(header_name(view[r]), 17.0f) + 28.0f;
            c_rect(93, y + 1, 96 + w + 3, y + 37, COL_INK, 1.0f);
            c_rect(96, y + 4, 96 + w, y + 34, C255(0xF2, 0xD6, 0x3C), 1.0f);
            y += C_HDR_H;
            continue;
        }
        if (r == g_row) {
            sel_y = y;
            c_para(70, y, 1030, y + 42, 22, COL_INK, 1.0f);           /* its ink shadow */
            c_para(64, y - 4, 1024, y + 38, 22, COL_MAROON, 1.0f);
            add_tri(CX(1046), CY(y - 4), CX(1080), CY(y - 4), CX(1024), CY(y + 38), C255(150, 20, 20), 1.0f);
            add_tri(CX(1080), CY(y - 4), CX(1058), CY(y + 38), CX(1024), CY(y + 38), C255(150, 20, 20), 1.0f);
        }
        y += C_ROW_H;
    }
    if (top > 0 || end < count) {                                    /* scrollbar, in the gap left of the card */
        float th = (C_ROW_BOT - C_ROW_TOP) * (float)(end - top) / count;
        float ty = C_ROW_TOP + (C_ROW_BOT - C_ROW_TOP - th) * (float)top / (float)(count - (end - top));
        c_rect(1036, C_ROW_TOP, 1040, C_ROW_BOT, C255(54, 60, 74), 1.0f);
        c_rect(1036, ty, 1040, ty + th, COL_YELLOW, 1.0f);
    }

    c_rect(1046, 146, 1200, 524, COL_INK, 1.0f);                     /* the NOW card */
    c_rect(1050, 150, 1196, 520, C255(30, 34, 48), 1.0f);

    c_rrect(106, 544, 1004, 632, 30, COL_INK, 1.0f);                 /* help: a speech bubble */
    if (s_art_tex[ART_BUST]) add_tri(CX(985), CY(556), CX(985), CY(614), CX(1096), CY(580), COL_INK, 1.0f);
    else add_tri(CX(214), CY(548), CX(256), CY(548), CX(197), CY(508), COL_INK, 1.0f);
    c_rrect(110, 548, 1000, 628, 26, COL_PAPER, 1.0f);
    if (s_art_tex[ART_BUST]) add_tri(CX(989), CY(562), CX(989), CY(608), CX(1088), CY(580), COL_PAPER, 1.0f);
    else add_tri(CX(220), CY(552), CX(250), CY(552), CX(203), CY(516), COL_PAPER, 1.0f);

    char confirm[2] = {confirm_letter(), 0}, back[2] = {back_letter(), 0};
    const char* fkey[3] = {"L R", confirm, back};
    for (int i = 0; i < 3; i++) {                                    /* button prompts in ink circles */
        c_disc(125.0f + i * 170.0f, 659.0f, 15.0f, 20, COL_INK, 1.0f);
        c_disc(125.0f + i * 170.0f, 659.0f, 12.0f, 20, COL_PAPER, 1.0f);
    }
    flush_verts(0);

    /* Approved A2 art: bigger spider breaking the left frame, selected-row
       pointer, and the bust flipped by UVs to face his bubble. */
    c_art(ART_SPIDER, 54, 56, 148, 74, 0, 0, 1, 1, 1.0f);
    if (sel_y >= 0.0f) {
        if (s_qol_rows[3].cur == 1 && s_art_tex[ART_UMP])
            c_art(ART_UMP, 67, sel_y - 3, 37, 38, 56.0f / 64, 0, 0, 57.0f / 64, 1.0f);
        else
            c_art(ART_TOKEN, 69, sel_y + 3, 38, 27, 1.0f / 32, 5.0f / 32, 31.0f / 32, 26.0f / 32, 1.0f);
    }
    c_art(ART_BUST, 1082, 518, 108, 162, 1, 0, 0, 192.0f / 256, 1.0f);

    /* ---- Text (mode 1) ---- */
    c_text(s_art_tex[ART_SPIDER] ? 214 : 92, 84, 40, "OPTIONS", 0, 1, 1, 3.0f, C255(0xF0, 0x9A, 0x30), 1.0f);
    for (int t = 0; t < NUM_TABS; t++) {
        if (t == g_tab) c_text(tab_x[t] + tab_w[t] * 0.5f + 5, 88, 17, kTabNames[t], 1, 1, 1, 0, COL_YELLOW, 1.0f);
        else            c_text(tab_x[t] + tab_w[t] * 0.5f + 5, 88, 17, kTabNames[t], 1, 1, 1, 0, C255(215, 220, 230), 1.0f);
    }
    y = C_ROW_TOP;
    for (int r = top; r < end; r++) {
        int entry = view[r];
        if (entry < 0) {
            c_text(110, y + 19, 17, header_name(entry), 0, 0, 1, 0, COL_INK, 1.0f);
            y += C_HDR_H;
            continue;
        }
        int act = r == g_row;
        char name_buf[32];
        const char* name = rows[entry].name;
        if (g_tab == TAB_CONTROLS && entry >= 3 && entry <= 12) { map_name(entry - 2, name_buf, sizeof name_buf); name = name_buf; }
        char val_buf[80];
        const char* val = row_value(entry, val_buf, sizeof val_buf, act);
        if (act) {
            c_text(112, y + 16, 23, name, 0, 1, 0, 0, COL_YELLOW, 1.0f);
            if (val) c_text(1000, y + 16, 18, val, 2, 0, 1, 0, C255(0xFF, 0xB0, 0x50), 1.0f);
        } else {
            c_text(112, y + 16, 19, name, 0, 0, 0, 0, C255(215, 222, 234), 1.0f);
            if (val) c_text(1000, y + 16, 17, val, 2, 0, 0, 0, COL_ORANGE_D, 1.0f);
        }
        y += C_ROW_H;
    }

    c_text(1123, 172, 14, "NOW", 1, 0, 1, 0, COL_YELLOW, 1.0f);
    {
        char v[4][16];
        short_value(s_graphics_rows[3].opts[s_graphics_rows[3].cur], 1, v[0], sizeof v[0]);
        short_value(s_perf_rows[0].opts[s_perf_rows[0].cur], 0, v[1], sizeof v[1]);
        short_value(s_graphics_rows[4].opts[s_graphics_rows[4].cur], 0, v[2], sizeof v[2]);
        short_value(s_perf_rows[6].opts[s_perf_rows[6].cur], 0, v[3], sizeof v[3]);
        const char* k[4] = {"RES", "FPS", "AA", "CROWD"};
        for (int i = 0; i < 4; i++) {
            c_text(1123, 214 + i * 72, 12, k[i], 1, 0, 0, 0, C255(170, 176, 190), 1.0f);
            c_text(1123, 238 + i * 72, 24, v[i], 1, 1, 1, 0, C255(0xFF, 0xB0, 0x50), 1.0f);
        }
    }

    /* The bubble speaks for the selected row; a status message (save result, two-press prompt) takes its place
       while it shows. Too long for one line at 16 px, it breaks at the space nearest the middle. */
    {
        const char* msg = NULL;
        int status = s_status_msg && now_ns() < s_status_until;
        if (status) msg = s_status_msg;
        else if (view[g_row] >= 0) msg = rows[view[g_row]].help;
        if (msg) {
            float cr = status ? 0.05f : 20 / 255.0f, cg = status ? 0.40f : 20 / 255.0f, cb = status ? 0.12f : 24 / 255.0f;
            if (c_text_w(msg, 16) <= 840.0f) c_text(135, 588, 16, msg, 0, 0, 1, 0, cr, cg, cb, 1.0f);
            else {
                char l1[160], l2[160];
                int n = (int)strlen(msg), cut = -1;
                for (int d = 0; d < n / 2 && cut < 0; d++) {
                    if (msg[n / 2 + d] == ' ') cut = n / 2 + d;
                    else if (msg[n / 2 - d] == ' ') cut = n / 2 - d;
                }
                if (cut < 0 || cut >= (int)sizeof l1) cut = n < (int)sizeof l1 - 1 ? n : (int)sizeof l1 - 1;
                snprintf(l1, sizeof l1, "%.*s", cut, msg);
                snprintf(l2, sizeof l2, "%s", msg[cut] ? msg + cut + 1 : "");
                float fs = 15.0f, wmax = c_text_w(l1, fs) > c_text_w(l2, fs) ? c_text_w(l1, fs) : c_text_w(l2, fs);
                if (wmax > 840.0f) fs *= 840.0f / wmax;
                c_text(135, 576, fs, l1, 0, 0, 1, 0, cr, cg, cb, 1.0f);
                c_text(135, 600, fs, l2, 0, 0, 1, 0, cr, cg, cb, 1.0f);
            }
        }
    }

    const char* ftxt[3] = {"TABS", "CHANGE", "CLOSE"};
    for (int i = 0; i < 3; i++) {
        c_text(125.0f + i * 170.0f, 659, i == 0 ? 11 : 15, fkey[i], 1, 0, 1, 0, COL_INK, 1.0f);
        c_text(150.0f + i * 170.0f, 659, 15, ftxt[i], 0, 1, 1, 0, C255(235, 235, 240), 1.0f);
    }
    flush_verts(1);
}


void options_menu_render(uint32_t screen_w, uint32_t screen_h) {
    static uint64_t last_time = 0;
    static int frames = 0;
    uint64_t now = now_ns() / 1000ull;
    frames++;
    if (!last_time) last_time = now;
    if (now - last_time >= 500000ull) {
        s_fps = (float)frames * 1000000.0f / (float)(now - last_time);
        frames = 0;
        last_time = now;
    }

    if (!g_open && !options_show_fps()) return;

    init_gui_gl();
    s_icon_tex = gl_icon_texture();
    s_icon_count = 0;

    glBindVertexArray(s_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(MenuVert), (void*)offsetof(MenuVert, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(MenuVert), (void*)offsetof(MenuVert, u));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(MenuVert), (void*)offsetof(MenuVert, r));

    glViewport(0, 0, screen_w, screen_h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);

    glUseProgram(s_prog);
    glUniform2f(s_u_res, (float)screen_w, (float)screen_h);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_font_tex);
    glUniform1i(s_u_tex, 0);

    /* FPS Counter overlay if enabled */
    if (options_show_fps() && !g_open) {
        char fps_str[32];
        snprintf(fps_str, sizeof fps_str, "%.1f FPS", s_fps);
        draw_rect(screen_w - 140.0f, 16.0f, 124.0f, 32.0f, 0.05f, 0.05f, 0.05f, 0.75f);
        flush_verts(0);
        draw_text(screen_w - 132.0f, 20.0f, 0.75f, fps_str, 0.3f, 1.0f, 0.4f, 1.0f);
        flush_verts(1);
        cleanup_gui_gl_state();
        return;
    }

    if (!g_open) {
        cleanup_gui_gl_state();
        return;
    }

    if (comic_look()) {
        render_comic((float)screen_w, (float)screen_h);
        if (s_icon_count && s_icon_tex) {  /* the System rows' button tokens, as below */
            memcpy(s_verts, s_icon_verts, (size_t)s_icon_count * sizeof(MenuVert));
            s_vert_count = s_icon_count;
            glBindTexture(GL_TEXTURE_2D, s_icon_tex);
            flush_verts(1);
            glBindTexture(GL_TEXTURE_2D, s_font_tex);
        }
        s_icon_count = 0;
        cleanup_gui_gl_state();
        return;
    }

    const float sw = (float)screen_w, sh = (float)screen_h;
    const float row_w = sw - 150.0f;
    const float panel_bot = sh - 20.0f;

    /* Scroll window over the view (g_row is a view position). */
    int count = s_tab_view_counts[g_tab];
    int max_vis = MAX_VIS;
    int scroll_top = (g_row >= max_vis) ? (g_row - max_vis + 1) : 0;
    int end_vis = scroll_top + max_vis;
    if (end_vis > count) end_vis = count;
    /* Insurance only (no live case under this scroll rule): never let the
       window end on a section header with its rows cut off below. */
    while (end_vis < count && end_vis > scroll_top + 1 && s_tab_views[g_tab][end_vis - 1] < 0 && scroll_top < g_row) {
        scroll_top++;
        end_vis = scroll_top + max_vis;
        if (end_vis > count) end_vis = count;
    }

    /* Tab layout: each title centred in its slot, shrunk if a slot is tight. */
    float tab_spacing = (sw - 160.0f) / NUM_TABS;
    float tab_scale[NUM_TABS], tab_tx[NUM_TABS];
    for (int t = 0; t < NUM_TABS; t++) {
        float s = TAB_SCALE;
        float w = text_width(kTabNames[t], s);
        if (w > tab_spacing - 12.0f) { s *= (tab_spacing - 12.0f) / w; w = text_width(kTabNames[t], s); }
        tab_scale[t] = s;
        tab_tx[t] = 80.0f + t * tab_spacing + (tab_spacing - w) * 0.5f;
    }

    /* ---- Solid shapes pass (mode 0). Every rect that is not a section
       banner is queued here, before any text: the vertex buffer is shared
       and a mode-0 flush would draw pending glyph quads as solid bars. ---- */
    draw_rect(60.0f, 40.0f, sw - 120.0f, panel_bot - 40.0f, COL_PANEL, 1.0f);
    draw_rect(60.0f, 40.0f, sw - 120.0f, 54.0f, COL_MAROON, 1.0f);                     /* tab bar */
    draw_rect(tab_tx[g_tab], 86.0f, text_width(kTabNames[g_tab], tab_scale[g_tab]), 3.0f, COL_YELLOW, 1.0f);
    float hl_top = ROW_ZONE_TOP + (g_row - scroll_top) * ROW_PITCH;
    draw_rect(75.0f, hl_top, row_w, ROW_RECT_H, COL_MAROON, 1.0f);                     /* active row */
    if (count > max_vis) {                                                             /* scrollbar */
        float track_h = max_vis * ROW_PITCH - ROW_GAP;
        float thumb_h = track_h * max_vis / count;
        float thumb_y = ROW_ZONE_TOP + scroll_top * (track_h - thumb_h) / (count - max_vis);
        draw_rect(1208.0f, ROW_ZONE_TOP, 4.0f, track_h, 0.25f, 0.25f, 0.25f, 1.0f);
        draw_rect(1208.0f, thumb_y, 4.0f, thumb_h, COL_YELLOW, 1.0f);
    }
    draw_rect(75.0f, HELP_Y, row_w, HELP_H, 0.06f, 0.10f, 0.07f, 1.0f);              /* help box */
    draw_rect(60.0f, panel_bot - FOOTER_H, sw - 120.0f, FOOTER_H, COL_MAROON, 1.0f);   /* footer bar */
    flush_verts(0);

    /* ---- Text pass (mode 1) ---- */
    for (int t = 0; t < NUM_TABS; t++) {
        float ty = centre_y(40.0f, 46.0f, tab_scale[t]);
        if (t == g_tab) draw_text_title(tab_tx[t], ty, tab_scale[t], kTabNames[t], COL_YELLOW, 1.0f);
        else            draw_text_title(tab_tx[t], ty, tab_scale[t], kTabNames[t], 1.0f, 1.0f, 1.0f, 0.9f);
    }

    MenuRow* rows = s_tab_rows[g_tab];
    const int8_t* view = s_tab_views[g_tab];
    for (int r = scroll_top; r < end_vis; r++) {
        float top = ROW_ZONE_TOP + (r - scroll_top) * ROW_PITCH;
        int entry = view[r];
        if (entry < 0) {
            /* Section header: maroon banner, yellow italic title. Flush
               pending text (mode 1) BEFORE the banner rect -- see above. */
            flush_verts(1);
            draw_rect(75.0f, top, row_w, ROW_RECT_H, COL_MAROON, 1.0f);
            flush_verts(0);
            draw_text_title(90.0f, centre_y(top, ROW_RECT_H, HEADER_SCALE), HEADER_SCALE,
                            header_name(entry), COL_YELLOW, 1.0f);
            flush_verts(1);
            continue;
        }
        int active = (r == g_row);
        /* The game's selected row is yellow, larger and italic. */
        float scale = active ? ACTIVE_SCALE : ROW_SCALE;
        float shear = active ? ITALIC_SHEAR * scale : 0.0f;
        float ty = centre_y(top, ROW_RECT_H, scale);

        /* Controller Map row names are built live (map_name) so they flip
           under Swap exactly like their values (map_label) do. */
        char name_buf[32];
        const char* name_str = rows[entry].name;
        if (g_tab == TAB_CONTROLS && entry >= 3 && entry <= 12) {
            map_name(entry - 2, name_buf, sizeof name_buf);
            name_str = name_buf;
        }
        if (active) draw_text_shear(90.0f, ty, scale, name_str, COL_YELLOW, 1.0f, shear);
        else        draw_text_shear(90.0f, ty, scale, name_str, 0.82f, 0.85f, 0.90f, 1.0f, 0.0f);

        /* Values built live: System actions and SESSION, the Controller Map,
           the Debug RUNTIME rows; everything else from the model (row_value). */
        char val_buf[80];
        const char* val_str = row_value(entry, val_buf, sizeof val_buf, 1);
        if (val_str) {
            /* Right-aligned at the panel's right inset, like the game. */
            float vx = sw - VALUE_RIGHT - text_width(val_str, scale);
            if (active) draw_text_shear(vx, ty, scale, val_str, COL_ORANGE, 1.0f, shear);
            else        draw_text_shear(vx, ty, scale, val_str, COL_ORANGE_D, 1.0f, 0.0f);
        }
    }

    /* Help line: the status message (save result, two-press prompt, Test
       prompts sample) replaces the help text while it is showing. */
    float help_y = centre_y(HELP_Y, HELP_H, 0.85f);
    if (s_status_msg && now_ns() < s_status_until) {
        draw_text(90.0f, help_y, 0.85f, s_status_msg, 0.3f, 1.0f, 0.4f, 1.0f);
    } else {
        int help_entry = view[g_row];
        if (help_entry >= 0 && rows[help_entry].help)
            draw_text(90.0f, help_y, 0.85f, rows[help_entry].help, 0.85f, 0.90f, 0.95f, 1.0f);
    }

    /* Footer on the maroon bar, built live from the Confirm/Back buttons;
       shrinks rather than run off the panel. */
    {
        char footer_buf[160];
        snprintf(footer_buf, sizeof footer_buf,
                 "{L}/{R}: Switch Tabs  |  D-Pad/Stick: Navigate  |  Left/Right, {%c}: Change Value  |  {%c}: Close Menu",
                 confirm_letter(), back_letter());
        float fs = 0.8f, avail = sw - 180.0f, fw = text_width(footer_buf, fs);
        if (fw > avail) fs *= avail / fw;
        draw_text(90.0f, centre_y(panel_bot - FOOTER_H, FOOTER_H, fs), fs, footer_buf, 1.0f, 1.0f, 1.0f, 1.0f);
    }

    flush_verts(1);

    /* Icons last, in one batch, with the icon atlas bound. */
    if (s_icon_count && s_icon_tex) {
        memcpy(s_verts, s_icon_verts, (size_t)s_icon_count * sizeof(MenuVert));
        s_vert_count = s_icon_count;
        glBindTexture(GL_TEXTURE_2D, s_icon_tex);
        flush_verts(1);
        glBindTexture(GL_TEXTURE_2D, s_font_tex);
    }
    s_icon_count = 0;

    cleanup_gui_gl_state();
}
