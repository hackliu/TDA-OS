#define _GNU_SOURCE
#include "image.h"

#include <limits.h>
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "util.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 4096
#include "stb_image.h"

#define MAX_ENCODED_PNG (64u * 1024u * 1024u)

int image_sniff(const void *data, size_t len)
{
    const unsigned char *p = data;
    if (!p || len < 2) {
        return IMG_FMT_UNKNOWN;
    }
    if (len >= 8 && p[0] == 0x89 && p[1] == 'P' && p[2] == 'N' &&
        p[3] == 'G' && p[4] == 0x0D && p[5] == 0x0A && p[6] == 0x1A &&
        p[7] == 0x0A) {
        return IMG_FMT_PNG;
    }
    if (len >= 3 && p[0] == 0xFF && p[1] == 0xD8 && p[2] == 0xFF) {
        return IMG_FMT_JPEG;
    }
    if (len >= 6 && p[0] == 0 && p[1] == 0 && p[2] == 1 && p[3] == 0) {
        return IMG_FMT_ICO;
    }
    if (len >= 2 && p[0] == 'B' && p[1] == 'M') {
        return IMG_FMT_BMP;
    }
    return IMG_FMT_UNKNOWN;
}

const char *image_format_name(int fmt)
{
    switch (fmt) {
    case IMG_FMT_PNG: return "PNG";
    case IMG_FMT_JPEG: return "JPEG";
    case IMG_FMT_ICO: return "ICO";
    case IMG_FMT_BMP: return "BMP";
    default: return "unknown";
    }
}

const char *image_format_ext(int fmt)
{
    switch (fmt) {
    case IMG_FMT_PNG: return "png";
    case IMG_FMT_JPEG: return "jpg";
    case IMG_FMT_ICO: return "ico";
    case IMG_FMT_BMP: return "bmp";
    default: return "";
    }
}

static uint16_t rd16(const unsigned char *p, int le)
{
    return le ? (uint16_t)(p[0] | ((uint16_t)p[1] << 8))
              : (uint16_t)(p[1] | ((uint16_t)p[0] << 8));
}

static uint32_t rd32(const unsigned char *p, int le)
{
    if (le) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
               ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    }
    return (uint32_t)p[3] | ((uint32_t)p[2] << 8) |
           ((uint32_t)p[1] << 16) | ((uint32_t)p[0] << 24);
}

static int jpeg_exif_orientation(const unsigned char *d, size_t n)
{
    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) {
        return 1;
    }
    size_t p = 2;
    while (p + 4 <= n) {
        if (d[p] != 0xFF) {
            p++;
            continue;
        }
        unsigned char marker = d[p + 1];
        p += 2;
        if (marker == 0xD8 || marker == 0x01 ||
            (marker >= 0xD0 && marker <= 0xD7)) {
            continue;
        }
        if (marker == 0xDA || marker == 0xD9) {
            break;
        }
        if (p + 2 > n) {
            break;
        }
        size_t seglen = ((size_t)d[p] << 8) | d[p + 1];
        if (seglen < 2 || p + seglen > n) {
            break;
        }
        if (marker == 0xE1 && seglen >= 8 &&
            memcmp(d + p + 2, "Exif\0\0", 6) == 0) {
            const unsigned char *t = d + p + 8;
            size_t tn = seglen - 8;
            if (tn < 8) {
                return 1;
            }
            int le;
            if (t[0] == 'I' && t[1] == 'I') {
                le = 1;
            } else if (t[0] == 'M' && t[1] == 'M') {
                le = 0;
            } else {
                return 1;
            }
            if (rd16(t + 2, le) != 42) {
                return 1;
            }
            uint32_t off = rd32(t + 4, le);
            if ((size_t)off + 2 > tn) {
                return 1;
            }
            uint16_t count = rd16(t + off, le);
            size_t ent = (size_t)off + 2;
            for (uint16_t i = 0; i < count; i++) {
                if (ent + 12 > tn) {
                    break;
                }
                uint16_t tag = rd16(t + ent, le);
                uint16_t type = rd16(t + ent + 2, le);
                uint32_t cnt = rd32(t + ent + 4, le);
                if (tag == 0x0112 && type == 3 && cnt >= 1) {
                    int o = rd16(t + ent + 8, le);
                    if (o >= 1 && o <= 8) {
                        return o;
                    }
                }
                ent += 12;
            }
            return 1;
        }
        p += seglen;
    }
    return 1;
}

static void orient_rgba(Image *img, int orientation)
{
    if (!img || !img->rgba || orientation <= 1 || orientation > 8) {
        return;
    }
    int sw = img->w, sh = img->h;
    int dw = (orientation >= 5) ? sh : sw;
    int dh = (orientation >= 5) ? sw : sh;
    uint8_t *out = malloc((size_t)dw * dh * 4);
    if (!out) {
        return;
    }
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int dx, dy;
            switch (orientation) {
            case 2: dx = sw - 1 - x; dy = y; break;
            case 3: dx = sw - 1 - x; dy = sh - 1 - y; break;
            case 4: dx = x; dy = sh - 1 - y; break;
            case 5: dx = y; dy = x; break;
            case 6: dx = sh - 1 - y; dy = x; break;
            case 7: dx = sh - 1 - y; dy = sw - 1 - x; break;
            case 8: dx = y; dy = sw - 1 - x; break;
            default: dx = x; dy = y; break;
            }
            memcpy(out + ((size_t)dy * dw + dx) * 4,
                   img->rgba + ((size_t)y * sw + x) * 4, 4);
        }
    }
    stbi_image_free(img->rgba);
    img->rgba = out;
    img->w = dw;
    img->h = dh;
}

static int ico_best_entry(const unsigned char *d, size_t n,
                          int *off_out, int *size_out)
{
    int count = (int)rd16(d + 4, 1);
    if (count <= 0 || count > 256) {
        return -1;
    }
    int best = -1, best_dim = -1;
    for (int i = 0; i < count; i++) {
        size_t e = 6 + (size_t)i * 16;
        if (e + 16 > n) {
            break;
        }
        int w = d[e] ? d[e] : 256;
        int h = d[e + 1] ? d[e + 1] : 256;
        int dim = w > h ? w : h;
        uint32_t bytes = rd32(d + e + 8, 1);
        uint32_t off = rd32(d + e + 12, 1);
        if (dim <= 0 || dim > 4096 || bytes < 8 ||
            (size_t)off + bytes > n) {
            continue;
        }
        int better = 0;
        if (best < 0) {
            better = 1;
        } else if (best_dim <= 512 && dim <= 512) {
            better = dim > best_dim;
        } else if (best_dim > 512 && dim > 512) {
            better = dim < best_dim;
        } else {
            better = best_dim > 512 && dim <= 512;
        }
        if (better) {
            best = (int)e;
            best_dim = dim;
            if (off_out) *off_out = (int)off;
            if (size_out) *size_out = (int)bytes;
        }
    }
    return best;
}

static int ico_decode_dib(const unsigned char *p, size_t n, Image *img,
                          int max_dim, size_t max_pixels)
{
    if (n < 40) {
        return -1;
    }
    uint32_t hdr = rd32(p, 1);
    if (hdr < 40 || hdr > n) {
        return -1;
    }
    int32_t bw = (int32_t)rd32(p + 4, 1);
    int32_t bh = (int32_t)rd32(p + 8, 1);
    uint16_t planes = rd16(p + 12, 1);
    uint16_t bpp = rd16(p + 14, 1);
    uint32_t compression = rd32(p + 16, 1);
    uint32_t clr_used = rd32(p + 32, 1);
    if (bw <= 0 || bw > max_dim || bh == 0 || bh == INT32_MIN) {
        return -1;
    }
    int top_down = bh < 0;
    int64_t total_h = (bh < 0 ? -(int64_t)bh : (int64_t)bh);
    int h = (int)(total_h / 2);
    if (h <= 0) {
        h = (int)total_h;
    }
    int w = bw;
    if (h <= 0 || h > max_dim || (size_t)w * (size_t)h > max_pixels) {
        return -1;
    }
    if (planes != 1 || (bpp != 1 && bpp != 4 && bpp != 8 &&
                        bpp != 24 && bpp != 32)) {
        return -1;
    }
    if (compression != 0) {
        return -1;
    }
    size_t pal_count = 0;
    if (bpp <= 8) {
        pal_count = clr_used ? clr_used : (1u << bpp);
        if (pal_count > 256) {
            return -1;
        }
    }
    size_t pal_off = hdr;
    size_t xor_off = pal_off + pal_count * 4;
    size_t xor_stride = (((size_t)w * bpp + 31) / 32) * 4;
    size_t and_stride = (((size_t)w + 31) / 32) * 4;
    if (xor_stride > n || xor_off > n ||
        xor_stride > (n - xor_off) / (size_t)h) {
        return -1;
    }
    size_t xor_size = xor_stride * (size_t)h;
    size_t and_off = xor_off + xor_size;
    int have_mask = (and_off <= n && and_stride <= (n - and_off) / (size_t)h);
    uint8_t *rgba = malloc((size_t)w * (size_t)h * 4);
    if (!rgba) {
        return -1;
    }
    int any_alpha = 0;
    for (int y = 0; y < h; y++) {
        int sy = top_down ? y : (h - 1 - y);
        const unsigned char *row = p + xor_off + (size_t)sy * xor_stride;
        const unsigned char *mask = have_mask
            ? p + and_off + (size_t)sy * and_stride : NULL;
        for (int x = 0; x < w; x++) {
            uint8_t r, g, b, a = 255;
            if (bpp == 32) {
                const unsigned char *q = row + (size_t)x * 4;
                b = q[0]; g = q[1]; r = q[2]; a = q[3];
                if (a) any_alpha = 1;
            } else if (bpp == 24) {
                const unsigned char *q = row + (size_t)x * 3;
                b = q[0]; g = q[1]; r = q[2];
            } else {
                unsigned idx;
                if (bpp == 8) {
                    idx = row[x];
                } else if (bpp == 4) {
                    unsigned char v = row[x / 2];
                    idx = (x & 1) ? (v & 0x0F) : (v >> 4);
                } else {
                    unsigned char v = row[x / 8];
                    idx = (v >> (7 - (x & 7))) & 1;
                }
                if ((size_t)idx >= pal_count ||
                    pal_off + (size_t)idx * 4 + 4 > n) {
                    r = g = b = 0;
                } else {
                    const unsigned char *q = p + pal_off + (size_t)idx * 4;
                    b = q[0]; g = q[1]; r = q[2];
                }
            }
            if (bpp != 32 && mask) {
                unsigned bit = (mask[x / 8] >> (7 - (x & 7))) & 1;
                if (bit) {
                    a = 0;
                }
            }
            uint8_t *o = rgba + ((size_t)y * w + x) * 4;
            o[0] = r; o[1] = g; o[2] = b; o[3] = a;
        }
    }
    /* Some 32-bit icons leave the alpha channel at zero.  In that case the
       AND mask carries transparency; redo the alpha channel from it. */
    if (bpp == 32 && !any_alpha) {
        for (int y = 0; y < h; y++) {
            int sy = top_down ? y : (h - 1 - y);
            const unsigned char *mask = have_mask
                ? p + and_off + (size_t)sy * and_stride : NULL;
            for (int x = 0; x < w; x++) {
                uint8_t a = 255;
                if (mask) {
                    unsigned bit = (mask[x / 8] >> (7 - (x & 7))) & 1;
                    if (bit) {
                        a = 0;
                    }
                }
                rgba[((size_t)y * w + x) * 4 + 3] = a;
            }
        }
    }
    img->w = w;
    img->h = h;
    img->rgba = rgba;
    return 0;
}

static int ico_load(const unsigned char *d, size_t n, Image *img,
                    int max_dim, size_t max_pixels)
{
    if (n < 6 || d[0] != 0 || d[1] != 0 || d[2] != 1 || d[3] != 0) {
        return -1;
    }
    int off = 0, size = 0;
    if (ico_best_entry(d, n, &off, &size) < 0 || size <= 0 ||
        (size_t)off + (size_t)size > n) {
        return -1;
    }
    const unsigned char *p = d + off;
    if (size >= 8 && p[0] == 0x89 && p[1] == 'P' && p[2] == 'N' &&
        p[3] == 'G') {
        int w = 0, h = 0, comp = 0;
        unsigned char *px = stbi_load_from_memory(p, size, &w, &h, &comp, 4);
        if (!px) {
            return -1;
        }
        if (w <= 0 || h <= 0 || w > max_dim || h > max_dim ||
            (size_t)w * (size_t)h > max_pixels) {
            stbi_image_free(px);
            return -1;
        }
        img->w = w;
        img->h = h;
        img->rgba = px;
        return 0;
    }
    return ico_decode_dib(p, (size_t)size, img, max_dim, max_pixels);
}

int image_load_mem(const void *data, size_t len, Image *img,
                   int max_dim, size_t max_pixels)
{
    memset(img, 0, sizeof(*img));
    if (!data || len < 8 || max_dim <= 0 || max_pixels == 0) {
        return -1;
    }
    int fmt = image_sniff(data, len);
    if (fmt == IMG_FMT_UNKNOWN) {
        return -1;
    }
    if (fmt == IMG_FMT_ICO) {
        return ico_load(data, len, img, max_dim, max_pixels);
    }
    int w = 0, h = 0, comp = 0;
    unsigned char *px = stbi_load_from_memory(data, (int)len, &w, &h, &comp, 4);
    if (!px) {
        return -1;
    }
    if (w <= 0 || h <= 0 || w > max_dim || h > max_dim ||
        (size_t)w * (size_t)h > max_pixels) {
        stbi_image_free(px);
        return -1;
    }
    img->w = w;
    img->h = h;
    img->rgba = px;
    if (fmt == IMG_FMT_JPEG) {
        orient_rgba(img, jpeg_exif_orientation(data, len));
    }
    return 0;
}

int image_load(const char *path, Image *img, int max_dim, size_t max_bytes)
{
    memset(img, 0, sizeof(*img));
    struct stat st;
    if (stat(path, &st) < 0 || st.st_size <= 0 ||
        (size_t)st.st_size > max_bytes) {
        return -1;
    }
    size_t len = 0;
    unsigned char *data = read_file(path, &len, max_bytes);
    if (!data) {
        return -1;
    }
    int rc = image_load_mem(data, len, img, max_dim, 16u * 1024u * 1024u);
    free(data);
    return rc;
}

void image_free(Image *img)
{
    if (img && img->rgba) {
        stbi_image_free(img->rgba);
    }
    if (img) {
        memset(img, 0, sizeof(*img));
    }
}

struct png_mem {
    unsigned char *data;
    size_t len;
    size_t cap;
    int failed;
};

static void png_mem_write(png_structp png, png_bytep data, png_size_t len)
{
    struct png_mem *m = png_get_io_ptr(png);
    if (m->failed) {
        return;
    }
    if (len > MAX_ENCODED_PNG || m->len > MAX_ENCODED_PNG - len) {
        m->failed = 1;
        png_error(png, "PNG too large");
        return;
    }
    size_t need = m->len + len;
    if (need > m->cap) {
        size_t cap = m->cap ? m->cap : 65536;
        while (cap < need) {
            if (cap > MAX_ENCODED_PNG / 2) {
                cap = MAX_ENCODED_PNG;
                break;
            }
            cap *= 2;
        }
        unsigned char *q = realloc(m->data, cap);
        if (!q) {
            m->failed = 1;
            png_error(png, "out of memory");
            return;
        }
        m->data = q;
        m->cap = cap;
    }
    memcpy(m->data + m->len, data, len);
    m->len += len;
}

static void png_mem_flush(png_structp png)
{
    (void)png;
}

int image_encode_png(const Image *img, unsigned char **out, size_t *outlen)
{
    if (out) *out = NULL;
    if (outlen) *outlen = 0;
    if (!img || !img->rgba || img->w <= 0 || img->h <= 0) {
        return -1;
    }
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING,
                                              NULL, NULL, NULL);
    if (!png) {
        return -1;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, NULL);
        return -1;
    }
    struct png_mem mem = {0};
    png_bytep *rows = NULL;
    if (setjmp(png_jmpbuf(png))) {
        free(rows);
        free(mem.data);
        png_destroy_write_struct(&png, &info);
        return -1;
    }
    rows = malloc((size_t)img->h * sizeof(png_bytep));
    if (!rows) {
        png_destroy_write_struct(&png, &info);
        return -1;
    }
    for (int y = 0; y < img->h; y++) {
        rows[y] = img->rgba + (size_t)y * (size_t)img->w * 4;
    }
    png_set_write_fn(png, &mem, png_mem_write, png_mem_flush);
    png_set_IHDR(png, info, (png_uint_32)img->w, (png_uint_32)img->h, 8,
                 PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_set_compression_level(png, 6);
    png_write_info(png, info);
    png_write_image(png, rows);
    png_write_end(png, NULL);
    free(rows);
    png_destroy_write_struct(&png, &info);
    if (mem.failed || mem.len == 0) {
        free(mem.data);
        return -1;
    }
    *out = mem.data;
    *outlen = mem.len;
    return 0;
}
