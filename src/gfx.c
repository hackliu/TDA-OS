#define _GNU_SOURCE
#include "gfx.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <linux/fb.h>

#include "util.h"

int gfx_offscreen(Gfx *g, int w, int h)
{
    memset(g, 0, sizeof(*g));
    g->fd = -1;
    g->w = w;
    g->h = h;
    g->bpp = 32;
    g->back = xcalloc((size_t)w * (size_t)h, sizeof(uint32_t));
    g->offscreen = 1;
    return 0;
}

int gfx_open(Gfx *g, const char *fbdev)
{
    memset(g, 0, sizeof(*g));
    g->fd = -1;
    int fd = open(fbdev, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 ||
        ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) {
        close(fd);
        return -1;
    }
    if (var.bits_per_pixel != 16 && var.bits_per_pixel != 24 &&
        var.bits_per_pixel != 32) {
        close(fd);
        errno = ENOTSUP;
        return -1;
    }
    g->fd = fd;
    g->w = (int)var.xres;
    g->h = (int)var.yres;
    g->bpp = (int)var.bits_per_pixel;
    g->stride = (int)fix.line_length;
    g->fbsize = (size_t)fix.smem_len;
    if (g->fbsize < (size_t)fix.line_length * (size_t)var.yres) {
        g->fbsize = (size_t)fix.line_length * (size_t)var.yres;
    }
    g->r_off = var.red.offset;
    g->r_len = var.red.length;
    g->g_off = var.green.offset;
    g->g_len = var.green.length;
    g->b_off = var.blue.offset;
    g->b_len = var.blue.length;
    g->fbmem = mmap(NULL, g->fbsize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (g->fbmem == MAP_FAILED) {
        close(fd);
        g->fbmem = NULL;
        return -1;
    }
    g->back = xcalloc((size_t)g->w * (size_t)g->h, sizeof(uint32_t));
    g->offscreen = 0;
    ioctl(fd, FBIOBLANK, FB_BLANK_UNBLANK);
    {
        int bfd = open("/sys/class/graphics/fb0/blank", O_WRONLY | O_CLOEXEC);
        if (bfd >= 0) { write(bfd, "0", 1); close(bfd); }
    }
#if TDA_DEV
    {
        struct stat st;
        char name[64] = "";
        fstat(fd, &st);
        int nfd = open("/sys/class/graphics/fb0/name", O_RDONLY | O_CLOEXEC);
        if (nfd >= 0) {
            ssize_t nr = read(nfd, name, sizeof(name) - 1);
            if (nr > 0) name[nr] = '\0';
            close(nfd);
        }
        int tfd = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_CLOEXEC);
        if (tfd >= 0) {
            char b[256];
            int m = snprintf(b, sizeof(b), "gfx: rdev=%u:%u name=%s smem_start=%lx smem_len=%u bpp=%d stride=%d\r\n",
                             major(st.st_rdev), minor(st.st_rdev), name,
                             (unsigned long)fix.smem_start, fix.smem_len, g->bpp, g->stride);
            write(tfd, b, (size_t)m);
            close(tfd);
        }
    }
#endif
    return 0;
}

void gfx_close(Gfx *g)
{
    if (g->fbmem && g->fbmem != MAP_FAILED) {
        munmap(g->fbmem, g->fbsize);
    }
    if (g->fd >= 0) {
        close(g->fd);
    }
    free(g->back);
    memset(g, 0, sizeof(*g));
    g->fd = -1;
}

static uint32_t pack_pixel(const Gfx *g, uint32_t c)
{
    uint32_t r = (c >> 16) & 0xFF;
    uint32_t gg = (c >> 8) & 0xFF;
    uint32_t b = c & 0xFF;
    if (g->r_len < 8) {
        r >>= (8 - g->r_len);
    }
    if (g->g_len < 8) {
        gg >>= (8 - g->g_len);
    }
    if (g->b_len < 8) {
        b >>= (8 - g->b_len);
    }
    return (r << g->r_off) | (gg << g->g_off) | (b << g->b_off);
}

void gfx_present(Gfx *g)
{
    if (g->offscreen || !g->fbmem) {
        return;
    }
    if (g->bpp == 32 && g->r_off == 16 && g->g_off == 8 && g->b_off == 0) {
        for (int y = 0; y < g->h; y++) {
            uint32_t *dst = (uint32_t *)(g->fbmem + (size_t)y * g->stride);
            const uint32_t *src = g->back + (size_t)y * g->w;
            memcpy(dst, src, (size_t)g->w * 4);
        }
    } else if (g->bpp == 32) {
        for (int y = 0; y < g->h; y++) {
            uint32_t *dst = (uint32_t *)(g->fbmem + (size_t)y * g->stride);
            const uint32_t *src = g->back + (size_t)y * g->w;
            for (int x = 0; x < g->w; x++) {
                dst[x] = pack_pixel(g, src[x]);
            }
        }
    } else {
        int bytes = g->bpp / 8;
        for (int y = 0; y < g->h; y++) {
            uint8_t *dst = g->fbmem + (size_t)y * g->stride;
            const uint32_t *src = g->back + (size_t)y * g->w;
            for (int x = 0; x < g->w; x++) {
                uint32_t v = pack_pixel(g, src[x]);
                memcpy(dst + (size_t)x * bytes, &v, (size_t)bytes);
            }
        }
    }
    /* fbdev fallback: force any deferred-IO shadow out. */
    msync(g->fbmem, g->fbsize, MS_SYNC);
}

void gfx_clear(Gfx *g, uint32_t color)
{
    size_t n = (size_t)g->w * (size_t)g->h;
    for (size_t i = 0; i < n; i++) {
        g->back[i] = color;
    }
}

void gfx_blend_pixel(Gfx *g, int x, int y, uint32_t color)
{
    if (x < 0 || y < 0 || x >= g->w || y >= g->h) {
        return;
    }
    uint32_t a = color >> 24;
    uint32_t *p = &g->back[(size_t)y * g->w + x];
    if (a == 255) {
        *p = color;
        return;
    }
    if (a == 0) {
        return;
    }
    uint32_t dst = *p;
    uint32_t ia = 255 - a;
    uint32_t r = ((((color >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * ia) + 127) / 255;
    uint32_t gg = ((((color >> 8) & 0xFF) * a + ((dst >> 8) & 0xFF) * ia) + 127) / 255;
    uint32_t b = (((color & 0xFF) * a + (dst & 0xFF) * ia) + 127) / 255;
    *p = 0xFF000000u | (r << 16) | (gg << 8) | b;
}

void gfx_fill(Gfx *g, int x, int y, int w, int h, uint32_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > g->w ? g->w : x + w;
    int y1 = y + h > g->h ? g->h : y + h;
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    uint32_t a = color >> 24;
    if (a == 255) {
        for (int yy = y0; yy < y1; yy++) {
            uint32_t *p = g->back + (size_t)yy * g->w + x0;
            for (int xx = x0; xx < x1; xx++) {
                *p++ = color;
            }
        }
        return;
    }
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            gfx_blend_pixel(g, xx, yy, color);
        }
    }
}

void gfx_hline(Gfx *g, int x, int y, int w, uint32_t color)
{
    gfx_fill(g, x, y, w, 1, color);
}

void gfx_vline(Gfx *g, int x, int y, int h, uint32_t color)
{
    gfx_fill(g, x, y, 1, h, color);
}

void gfx_fill_round(Gfx *g, int x, int y, int w, int h, int radius, uint32_t color)
{
    if (radius <= 0) {
        gfx_fill(g, x, y, w, h, color);
        return;
    }
    if (radius * 2 > w) radius = w / 2;
    if (radius * 2 > h) radius = h / 2;
    gfx_fill(g, x + radius, y, w - 2 * radius, h, color);
    gfx_fill(g, x, y + radius, radius, h - 2 * radius, color);
    gfx_fill(g, x + w - radius, y + radius, radius, h - 2 * radius, color);
    for (int dy = 0; dy < radius; dy++) {
        int span = (int)sqrt((double)(radius * radius - (radius - dy - 1) * (radius - dy - 1)));
        gfx_fill(g, x + radius - span, y + dy, span, 1, color);
        gfx_fill(g, x + w - radius, y + dy, span, 1, color);
        gfx_fill(g, x + radius - span, y + h - 1 - dy, span, 1, color);
        gfx_fill(g, x + w - radius, y + h - 1 - dy, span, 1, color);
    }
}

static double rr_dist(double px, double py, double cx, double cy,
                      double hw, double hh, double r)
{
    double qx = fabs(px - cx) - (hw - r);
    double qy = fabs(py - cy) - (hh - r);
    double ax = qx > 0 ? qx : 0;
    double ay = qy > 0 ? qy : 0;
    double outside = sqrt(ax * ax + ay * ay);
    double inside = fmin(fmax(qx, qy), 0);
    return inside + outside - r;
}

void gfx_outline_round(Gfx *g, int x, int y, int w, int h, int radius,
                       int thickness, uint32_t color)
{
    if (w <= 0 || h <= 0 || thickness <= 0) {
        return;
    }
    double cx = x + w / 2.0, cy = y + h / 2.0;
    double hw = w / 2.0, hh = h / 2.0;
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            double d = rr_dist(xx + 0.5, yy + 0.5, cx, cy, hw, hh, radius);
            if (d <= 0.0 && d >= -thickness) {
                gfx_blend_pixel(g, xx, yy, color);
            }
        }
    }
}

void gfx_gradient(Gfx *g, int x, int y, int w, int h, uint32_t top, uint32_t bottom)
{
    if (h <= 0 || w <= 0) {
        return;
    }
    for (int i = 0; i < h; i++) {
        double t = h > 1 ? (double)i / (h - 1) : 0.0;
        uint32_t r = (uint32_t)(((top >> 16) & 0xFF) * (1 - t) + ((bottom >> 16) & 0xFF) * t);
        uint32_t gg = (uint32_t)(((top >> 8) & 0xFF) * (1 - t) + ((bottom >> 8) & 0xFF) * t);
        uint32_t b = (uint32_t)((top & 0xFF) * (1 - t) + (bottom & 0xFF) * t);
        gfx_fill(g, x, y + i, w, 1, TDA_RGB(r, gg, b));
    }
}

void gfx_blit_mask(Gfx *g, int x, int y, int w, int h,
                   const uint8_t *mask, int stride, uint32_t color)
{
    uint32_t cr = (color >> 16) & 0xFF;
    uint32_t cg = (color >> 8) & 0xFF;
    uint32_t cb = color & 0xFF;
    uint32_t ca = color >> 24;
    for (int yy = 0; yy < h; yy++) {
        int dy = y + yy;
        if (dy < 0 || dy >= g->h) {
            continue;
        }
        const uint8_t *mrow = mask + (size_t)yy * stride;
        for (int xx = 0; xx < w; xx++) {
            int dx = x + xx;
            if (dx < 0 || dx >= g->w) {
                continue;
            }
            uint32_t cover = mrow[xx];
            if (!cover) {
                continue;
            }
            uint32_t a = cover * ca / 255;
            uint32_t *p = &g->back[(size_t)dy * g->w + dx];
            uint32_t dst = *p;
            uint32_t ia = 255 - a;
            uint32_t r = (cr * a + ((dst >> 16) & 0xFF) * ia + 127) / 255;
            uint32_t gg = (cg * a + ((dst >> 8) & 0xFF) * ia + 127) / 255;
            uint32_t b = (cb * a + (dst & 0xFF) * ia + 127) / 255;
            *p = 0xFF000000u | (r << 16) | (gg << 8) | b;
        }
    }
}

void gfx_image_rgba(Gfx *g, int dx, int dy, int dw, int dh,
                    const uint8_t *rgba, int sw, int sh)
{
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) {
        return;
    }
    for (int y = 0; y < dh; y++) {
        int py = dy + y;
        if (py < 0 || py >= g->h) {
            continue;
        }
        double sy = ((double)y + 0.5) * sh / dh - 0.5;
        int y0 = (int)floor(sy);
        double fy = sy - y0;
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0;
        if (y1 < 0) y1 = 0;
        if (y0 >= sh) y0 = sh - 1;
        if (y1 >= sh) y1 = sh - 1;
        for (int x = 0; x < dw; x++) {
            int px = dx + x;
            if (px < 0 || px >= g->w) {
                continue;
            }
            double sx = ((double)x + 0.5) * sw / dw - 0.5;
            int x0 = (int)floor(sx);
            double fx = sx - x0;
            int x1 = x0 + 1;
            if (x0 < 0) x0 = 0;
            if (x1 < 0) x1 = 0;
            if (x0 >= sw) x0 = sw - 1;
            if (x1 >= sw) x1 = sw - 1;
            const uint8_t *p00 = rgba + ((size_t)y0 * sw + x0) * 4;
            const uint8_t *p10 = rgba + ((size_t)y0 * sw + x1) * 4;
            const uint8_t *p01 = rgba + ((size_t)y1 * sw + x0) * 4;
            const uint8_t *p11 = rgba + ((size_t)y1 * sw + x1) * 4;
            double w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy);
            double w01 = (1 - fx) * fy, w11 = fx * fy;
            double a = p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11;
            if (a < 1) {
                continue;
            }
            /* Interpolate premultiplied colour, then un-premultiply.  Averaging
               straight RGB lets fully transparent edge pixels (often white)
               bleed a halo around logos. */
            double r = (p00[0] * p00[3] * w00 + p10[0] * p10[3] * w10 +
                        p01[0] * p01[3] * w01 + p11[0] * p11[3] * w11) / a;
            double gg = (p00[1] * p00[3] * w00 + p10[1] * p10[3] * w10 +
                         p01[1] * p01[3] * w01 + p11[1] * p11[3] * w11) / a;
            double b = (p00[2] * p00[3] * w00 + p10[2] * p10[3] * w10 +
                        p01[2] * p01[3] * w01 + p11[2] * p11[3] * w11) / a;
            uint32_t col = TDA_ARGB((uint32_t)a,
                                     (uint32_t)(r > 255 ? 255 : r),
                                     (uint32_t)(gg > 255 ? 255 : gg),
                                     (uint32_t)(b > 255 ? 255 : b));
            gfx_blend_pixel(g, px, py, col);
        }
    }
}

int gfx_save_ppm(Gfx *g, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", g->w, g->h);
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            uint32_t c = g->back[(size_t)y * g->w + x];
            uint8_t px[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
            fwrite(px, 1, 3, f);
        }
    }
    fclose(f);
    return 0;
}
