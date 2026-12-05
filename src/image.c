#define _GNU_SOURCE
#include "image.h"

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

int image_load(const char *path, Image *img, int max_dim, size_t max_bytes)
{
    memset(img, 0, sizeof(*img));
    struct stat st;
    if (stat(path, &st) < 0 || st.st_size <= 0 || (size_t)st.st_size > max_bytes) {
        return -1;
    }
    int w = 0, h = 0, comp = 0;
    unsigned char *data = stbi_load(path, &w, &h, &comp, 4);
    if (!data) {
        return -1;
    }
    if (w <= 0 || h <= 0 || w > max_dim || h > max_dim) {
        stbi_image_free(data);
        return -1;
    }
    img->w = w;
    img->h = h;
    img->rgba = data;
    return 0;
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
