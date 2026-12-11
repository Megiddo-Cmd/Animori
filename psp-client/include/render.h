#ifndef ANIMORI_RENDER_H
#define ANIMORI_RENDER_H
#include <stdint.h>
#define RGB(r, g, b) (0xff000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (r))
#define COL_BG RGB(11, 16, 32)
#define COL_PANEL RGB(23, 29, 49)
#define COL_TEXT RGB(237, 239, 249)
#define COL_MUTED RGB(143, 153, 180)
#define COL_PURPLE RGB(157, 123, 255)
void render_init(void);
void render_begin(uint32_t color);
void render_end(void);
void render_rect(int x, int y, int w, int h, uint32_t color);
void render_text(int x, int y, const char *utf8, uint32_t color, int max_width);
void render_rgba(int x, int y, int w, int h, const uint32_t *pixels);
int render_jpeg(const char *path, int x, int y, int w, int h);
void render_shutdown(void);
#endif
