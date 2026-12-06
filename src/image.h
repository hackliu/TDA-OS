#ifndef TDA_IMAGE_H
#define TDA_IMAGE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    uint8_t *rgba;
} Image;

enum {
    IMG_FMT_UNKNOWN = 0,
    IMG_FMT_PNG,
    IMG_FMT_JPEG,
    IMG_FMT_ICO,
    IMG_FMT_BMP
};

/* Load an image from disk.  max_bytes caps the file size; max_dim caps the
 * decoded width and height. */
int image_load(const char *path, Image *img, int max_dim, size_t max_bytes);

/* Decode an image held in memory.  The decoder accepts PNG, JPEG and ICO
 * (including multi-size icons) and BMP.  It enforces max_dim and max_pixels,
 * applies EXIF orientation to JPEG images and returns RGBA pixels. */
int image_load_mem(const void *data, size_t len, Image *img,
                   int max_dim, size_t max_pixels);

/* Identify the container from its signature, independent of the extension. */
int image_sniff(const void *data, size_t len);
const char *image_format_name(int fmt);
const char *image_format_ext(int fmt);

/* Encode an RGBA image as PNG in memory.  The caller frees *out. */
int image_encode_png(const Image *img, unsigned char **out, size_t *outlen);

void image_free(Image *img);

#endif
