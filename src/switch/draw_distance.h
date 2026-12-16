/* Draw distance: one source for the overlay row metres, the saved-index
   migration, file-value sanitation and the guest Settings\Distance value,
   so the overlay (options_menu.c), the boot registry shim (shims_misc.c)
   and the host tests cannot drift apart.

   The renderer reads the overlay row live (fog and culling move at once).
   distance.txt is the boot copy for the guest, written when settings are
   saved: whether the guest rereads its registry Distance live or copies it
   at boot is unverified, so a longer guest city is only promised after a
   saved restart. Cutscene clip behaviour is separate and not touched here. */
#pragma once
#include <math.h>

#define DRAW_DISTANCE_COUNT 6
#define DRAW_DISTANCE_DEFAULT_INDEX 2
#define DRAW_DISTANCE_DEFAULT_METRES 120.0f

/* Renderer metres for a row index. Saved indices keep their slots: index 5
   used to back "Max (Far City)" with an unreachable 1000 (the guest clip
   ended near 119 m unless distance.txt was edited by hand), and is now the
   240 m ceiling candidate. Any invalid in-memory index falls back to the
   default. */
static inline float draw_distance_metres(int idx) {
    static const float v[DRAW_DISTANCE_COUNT] = {80.0f, 100.0f, 120.0f, 150.0f, 200.0f, 240.0f};
    if (idx < 0 || idx >= DRAW_DISTANCE_COUNT) idx = DRAW_DISTANCE_DEFAULT_INDEX;
    return v[idx];
}

/* Explicit saved-index migration: indices 0..5 keep their slot (index 5 is
   repurposed from the old 1000 backing value to 240 m, see above); no index
   is inserted, removed or reordered. An out-of-range saved index is ignored,
   leaving the current row value, which is the default index 2 at load. */
static inline int draw_distance_migrate_saved_index(int saved, int current) {
    return saved >= 0 && saved < DRAW_DISTANCE_COUNT ? saved : current;
}

/* A NaN file or environment value falls back to the default before clip and
   D are derived, rather than accidentally turning the clip off. */
static inline float draw_distance_sanitize(float view) {
    return isnan(view) ? DRAW_DISTANCE_DEFAULT_METRES : view;
}

/* Clip on/off is separate from D: only a positive value enables the guest
   DistanceClipping, so 0 keeps the manual/debug clip-off behaviour. Every
   overlay row is positive, so an overlay save always turns the clip on. */
static inline int draw_distance_clip_on(float view) {
    return draw_distance_sanitize(view) > 0;
}

/* Guest Settings\Distance D; the guest fog/clip ends at 100 + 19 D metres.
   The existing formula is preserved for finite values above 120, and 120 or
   less (including 0) gives D 1, so the proven default stays renderer 120 m
   against a guest clip ending at 119 m rather than silently raising every
   default boot. The floating-point D is clamped to 1..255 before any
   integer or byte conversion, so a huge manual distance.txt, infinity or a
   VPC_FAR override cannot wrap the byte or invoke an out-of-range
   float-to-int conversion. */
static inline int draw_distance_guest_d(float view) {
    view = draw_distance_sanitize(view);
    if (!(view > 120.0f)) return 1;
    float d = (view * 1.25f - 100.0f) / 19.0f + 1.0f;
    if (d < 1.0f) d = 1.0f;
    if (d > 255.0f) d = 255.0f;
    return (int)d;
}

/* Guest fog/clip end in metres for a D, clamped to the byte the guest holds. */
static inline int draw_distance_guest_clip_end(int d) {
    if (d < 1) d = 1;
    if (d > 255) d = 255;
    return 100 + 19 * d;
}
