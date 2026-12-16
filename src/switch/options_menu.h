#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void gl_bind_main_vao(void);
unsigned int gl_icon_texture(void);  /* gl.c: the button-icon atlas (glyphs.h), 0 before gl init */

void options_menu_init(void);
void options_menu_cleanup(void);
__attribute__((noreturn)) void usm_exit_cleanly(void);
int options_menu_is_open(void);
void options_menu_toggle(void);
void options_menu_update(uint64_t kDown, uint64_t kHeld, int32_t lx, int32_t ly);
void options_menu_render(uint32_t screen_w, uint32_t screen_h);
void input_poll(void);

/* Settings queries */
float options_get_density(void);
float options_get_view_distance(void);
int options_get_fps_cap(void);
int options_get_vsync(void);
int options_show_fps(void);
int options_get_wireframe(void);
int options_get_log(void);  /* Debug "Write session log.txt" row; log_on() also honours sdmc:/switch/usm/debug.txt */
int options_get_swap_ab(void);
float options_get_sensitivity(void);
int options_get_skip_startup_logos(void);  /* QoL row, latched when settings load: next boot, safe before GL init */

/* Graphics post-processing and frame generation */
int options_get_frame_gen(void);
int options_get_fxaa(void);
int options_get_sharpen(void);

#ifdef __cplusplus
}
#endif
