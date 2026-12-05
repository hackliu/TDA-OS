#ifndef TDA_GFX_H
#define TDA_GFX_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int fd;
    int w, h;
    int bpp;
    uint32_t *back;
    uint8_t *fbmem;
    size_t fbsize;
    int stride;
    uint32_t r_off, r_len, g_off, g_len, b_off, b_len;
    int offscreen;
} Gfx;

#define TDA_ARGB(a, r, g, b) \
    (((uint32_t)(a) << 24) | ((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#define TDA_RGB(r, g, b) TDA_ARGB(255, r, g, b)

int gfx_open(Gfx *g, const char *fbdev);
int gfx_offscreen(Gfx *g, int w, int h);
void gfx_close(Gfx *g);
void gfx_present(Gfx *g);
void gfx_clear(Gfx *g, uint32_t color);
void gfx_blend_pixel(Gfx *g, int x, int y, uint32_t color);
void gfx_fill(Gfx *g, int x, int y, int w, int h, uint32_t color);
void gfx_fill_round(Gfx *g, int x, int y, int w, int h, int radius, uint32_t color);
void gfx_outline_round(Gfx *g, int x, int y, int w, int h, int radius,
                       int thickness, uint32_t color);
void gfx_hline(Gfx *g, int x, int y, int w, uint32_t color);
void gfx_vline(Gfx *g, int x, int y, int h, uint32_t color);
void gfx_gradient(Gfx *g, int x, int y, int w, int h, uint32_t top, uint32_t bottom);
void gfx_blit_mask(Gfx *g, int x, int y, int w, int h,
                   const uint8_t *mask, int stride, uint32_t color);
void gfx_image_rgba(Gfx *g, int dx, int dy, int dw, int dh,
                    const uint8_t *rgba, int sw, int sh);
int gfx_save_ppm(Gfx *g, const char *path);

#endif
