/* 2D/camera draw census: the pure half, so host tests cover it.
   gl.c runs this only inside a dump.txt frame report (no dump.txt, no census,
   no per-draw work beyond one predictable branch). Classes are what the host
   can observe, never a guess at what the guest meant: "rhw_bb" is a
   pre-transformed draw to the backbuffer, not "the HUD". Naming the HUD,
   radar, markers, menus, comic panels and the movie quad is what a censused
   flight is for, scene by scene.

   Caps exist because dump.txt repeats forever: census lines stop after
   CENSUS_MAX_FRAMES frames a boot and CENSUS_MAX_DETAIL detailed draws a
   frame, and the summary line says when either bit. The ordinary dump report
   is unchanged. */
#pragma once
#include <math.h>
#include <stdint.h>

#define CENSUS_MAX_FRAMES 24
#define CENSUS_MAX_DETAIL 8000
#define CENSUS_MAX_SCAN 16384   /* vertices bounds-scanned per draw */
#define CENSUS_MAX_VS_SAMPLES 64

enum {
    CENSUS_RHW_BB,   /* pre-transformed (POSITIONT/XYZRHW) to the backbuffer */
    CENSUS_RHW_RT,   /* pre-transformed into a texture target */
    CENSUS_FFP,      /* no vertex shader, not pre-transformed: host matrices */
    CENSUS_MASKED,   /* shader 3D under stencil or a restrictive scissor (panels, minimap) */
    CENSUS_SMALL,    /* shader 3D, not the main view (small viewport or small target) */
    CENSUS_SCENE_RT, /* main-view shader 3D into a backbuffer-sized target */
    CENSUS_MAIN,     /* main-view shader 3D to the backbuffer */
    CENSUS_N
};

static inline const char* census_name(int c) {
    static const char* n[CENSUS_N] = {"rhw_bb", "rhw_rt", "ffp", "masked", "small", "scene_rt", "main"};
    return c >= 0 && c < CENSUS_N ? n[c] : "?";
}

/* sc: RECT {l,t,r,b}; vp: {x,y,w,h}. Restrictive = the scissor cuts some of
   the viewport away. (gl_draw's world test compares against the viewport size
   alone, which is the same thing only for a viewport at 0,0.) */
static inline int census_scissor_restrictive(int on, const int32_t sc[4], const int32_t vp[4]) {
    if (!on) return 0;
    return !(sc[0] <= vp[0] && sc[1] <= vp[1] && sc[2] >= vp[0] + vp[2] && sc[3] >= vp[1] + vp[3]);
}

static inline int census_classify(int rhw, int to_bb, int has_vs, int main_view, int stencil, int scissor_restrictive) {
    if (rhw) return to_bb ? CENSUS_RHW_BB : CENSUS_RHW_RT;
    if (!has_vs) return CENSUS_FFP;
    if (stencil || scissor_restrictive) return CENSUS_MASKED;
    if (!main_view) return CENSUS_SMALL;
    return to_bb ? CENSUS_MAIN : CENSUS_SCENE_RT;
}

/* Detailed lines for everything that could be 2D, a panel, a map or a target.
   The city (main / scene_rt) is counted, plus one sample per distinct vertex
   shader so its clip-constant rows are on record without 9,000 lines. */
static inline int census_detailed(int c) { return c != CENSUS_MAIN && c != CENSUS_SCENE_RT; }

typedef struct {
    float lo[4], hi[4];
    uint32_t n;      /* vertices folded in */
    uint32_t bad;    /* vertices with a non-finite component, left out */
    int comp;        /* components per vertex (0: nothing scanned) */
} CensusBounds;

static inline void census_bounds_add(CensusBounds* b, const float* v, int comp) {
    if (comp < 1 || comp > 4) return;
    for (int i = 0; i < comp; i++)
        if (!isfinite(v[i])) { b->bad++; return; }
    if (!b->n) {
        b->comp = comp;
        for (int i = 0; i < 4; i++) b->lo[i] = b->hi[i] = i < comp ? v[i] : 0.0f;
    } else if (comp != b->comp) {
        b->bad++;
        return;
    }
    for (int i = 0; i < comp; i++) {
        if (v[i] < b->lo[i]) b->lo[i] = v[i];
        if (v[i] > b->hi[i]) b->hi[i] = v[i];
    }
    b->n++;
}
