#include "render.h"
#include <stddef.h>
#include <stdio.h>
#include <jpeglib.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspkernel.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STRIDE 512
#define FRAME (512 * 272)
static uint32_t *buffers[2], *screen;
static int current;
static unsigned char *font_data;
static uint32_t font_count;
#define FONT_REC 77
void render_init(void) {
  unsigned char *vram = (unsigned char *)sceGeEdramGetAddr();
  buffers[0] = (uint32_t *)((uintptr_t)vram | 0x40000000u);
  buffers[1] = buffers[0] + FRAME;
  memset(buffers[0], 0, FRAME * 8);
  current = 1;
  screen = buffers[current];
  sceDisplaySetMode(0, 480, 272);
  sceDisplaySetFrameBuf((void *)vram, STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  FILE *f = fopen("assets/font.bin", "rb");
  if (f) {
    unsigned char header[8];
    if (fread(header, 1, 8, f) == 8 && memcmp(header, "AFN1", 4) == 0) {
      memcpy(&font_count, header + 4, 4);
      if (font_count <= 16000) {
        font_data = malloc(font_count * FONT_REC);
        if (font_data && fread(font_data, FONT_REC, font_count, f) != font_count) {
          free(font_data);
          font_data = NULL;
        }
      }
    }
    fclose(f);
  }
}
void render_begin(uint32_t color) {
  screen = buffers[current];
  for (int y = 0; y < 272; y++)
    for (int x = 0; x < 480; x++)
      screen[y * STRIDE + x] = color;
}
void render_end(void) {
  sceDisplayWaitVblankStart();
  sceDisplaySetFrameBuf((void *)((uintptr_t)buffers[current] & ~0x40000000u), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_IMMEDIATE);
  current ^= 1;
}
void render_rect(int x, int y, int w, int h, uint32_t color) {
  int x1 = x + w, y1 = y + h;
  if (x < 0)
    x = 0;
  if (y < 0)
    y = 0;
  if (x1 > 480)
    x1 = 480;
  if (y1 > 272)
    y1 = 272;
  for (int j = y; j < y1; j++)
    for (int i = x; i < x1; i++)
      screen[j * STRIDE + i] = color;
}
static unsigned next_cp(const unsigned char **s) {
  const unsigned char *p = *s;
  unsigned c = *p++;
  if (c >= 0xc0 && c < 0xe0) {
    if ((*p & 0xc0) != 0x80) {
      *s = p;
      return '?';
    }
    c = ((c & 31) << 6) | (*p++ & 63);
  } else if (c >= 0xe0 && c < 0xf0) {
    if (!p[0] || !p[1] || (p[0] & 0xc0) != 0x80 || (p[1] & 0xc0) != 0x80) {
      *s = p;
      return '?';
    }
    c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63);
    p += 2;
  } else if (c >= 0xf0) {
    while ((*p & 0xc0) == 0x80)
      p++;
    c = '?';
  }
  *s = p;
  return c;
}
static const unsigned char *glyph(unsigned cp) {
  int lo = 0, hi = (int)font_count - 1;
  if (!font_data)
    return NULL;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    unsigned c;
    memcpy(&c, font_data + m * FONT_REC, 4);
    if (c == cp)
      return font_data + m * FONT_REC;
    if (c < cp)
      lo = m + 1;
    else
      hi = m - 1;
  }
  return NULL;
}
void render_text(int x, int y, const char *text, uint32_t color, int max_width) {
  if (!text)
    return;
  const unsigned char *s = (const unsigned char *)text;
  int start = x;
  while (*s) {
    unsigned cp = next_cp(&s);
    if (cp == '\n') {
      x = start;
      y += 19;
      continue;
    }
    const unsigned char *g = glyph(cp);
    if (!g)
      g = glyph('?');
    int adv = g ? g[4] : 8;
    if (x + adv > start + max_width)
      break;
    if (g) {
      for (int j = 0; j < 18; j++)
        for (int i = 0; i < 16; i++) {
          int k = j * 16 + i, a = (g[5 + k / 4] >> ((k % 4) * 2)) & 3;
          if (a && x + i >= 0 && x + i < 480 && y + j >= 0 && y + j < 272) {
            uint32_t *dst = &screen[(y + j) * STRIDE + x + i];
            unsigned r = ((*dst & 255) * (3 - a) + (color & 255) * a) / 3;
            unsigned gr = (((*dst >> 8) & 255) * (3 - a) + ((color >> 8) & 255) * a) / 3;
            unsigned b = (((*dst >> 16) & 255) * (3 - a) + ((color >> 16) & 255) * a) / 3;
            *dst = RGB(r, gr, b);
          }
        }
    }
    x += adv;
  }
}
void render_rgba(int x, int y, int w, int h, const uint32_t *p) {
  if (!p || w <= 0 || h <= 0)
    return;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++)
      if (x + i >= 0 && x + i < 480 && y + j >= 0 && y + j < 272)
        screen[(y + j) * STRIDE + x + i] = p[j * w + i];
}
struct jpeg_error {
  struct jpeg_error_mgr pub;
  jmp_buf jump;
};
static void jpeg_fail(j_common_ptr p) {
  struct jpeg_error *e = (struct jpeg_error *)p->err;
  longjmp(e->jump, 1);
}
#define CACHE 4
static struct {
  char path[160];
  uint32_t pixels[96 * 128];
  unsigned stamp;
  int valid;
} thumbs[CACHE];
static unsigned stamp;
int render_jpeg(const char *path, int x, int y, int w, int h) {
  volatile int c = -1;
  unsigned oldest = ~0u;
  for (int i = 0; i < CACHE; i++) {
    if (thumbs[i].valid && !strcmp(path, thumbs[i].path)) {
      c = i;
      break;
    }
    if (thumbs[i].stamp < oldest) {
      oldest = thumbs[i].stamp;
      c = i;
    }
  }
  if (c < 0)
    return -1;
  if (!thumbs[c].valid || strcmp(path, thumbs[c].path)) {
    FILE *f = fopen(path, "rb");
    if (!f)
      return -1;
    struct jpeg_decompress_struct d;
    struct jpeg_error e;
    memset(&d, 0, sizeof d);
    d.err = jpeg_std_error(&e.pub);
    e.pub.error_exit = jpeg_fail;
    if (setjmp(e.jump)) {
      jpeg_destroy_decompress(&d);
      fclose(f);
      thumbs[c].valid = 0;
      return -1;
    }
    jpeg_create_decompress(&d);
    jpeg_stdio_src(&d, f);
    jpeg_read_header(&d, TRUE);
    if (d.image_width != 96 || d.image_height != 128) {
      jpeg_destroy_decompress(&d);
      fclose(f);
      return -1;
    }
    d.out_color_space = JCS_RGB;
    jpeg_start_decompress(&d);
    unsigned char line[96 * 3];
    while (d.output_scanline < 128) {
      int row = d.output_scanline;
      JSAMPROW p = line;
      jpeg_read_scanlines(&d, &p, 1);
      for (int i = 0; i < 96; i++)
        thumbs[c].pixels[row * 96 + i] = RGB(line[i * 3], line[i * 3 + 1], line[i * 3 + 2]);
    }
    jpeg_finish_decompress(&d);
    jpeg_destroy_decompress(&d);
    fclose(f);
    snprintf(thumbs[c].path, sizeof thumbs[c].path, "%s", path);
    thumbs[c].valid = 1;
  }
  thumbs[c].stamp = ++stamp;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++)
      if (x + i >= 0 && x + i < 480 && y + j >= 0 && y + j < 272)
        screen[(y + j) * STRIDE + x + i] = thumbs[c].pixels[(j * 128 / h) * 96 + i * 96 / w];
  return 0;
}
void render_shutdown(void) {
  free(font_data);
  font_data = NULL;
}
