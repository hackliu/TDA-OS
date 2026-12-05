#ifndef TDA_IMAGE_H
#define TDA_IMAGE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    uint8_t *rgba;
} Image;

int image_load(const char *path, Image *img, int max_dim, size_t max_bytes);
void image_free(Image *img);

#endif
