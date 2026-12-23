#include "host.h"
#include "pixels.h"
#include <srvros/image_limits.h>
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS SRV_IMAGE_MAX_DIMENSION
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

/* srvrui pixels are straight-alpha ARGB, independent of machine byte order. */
int win_pixels_load(const char *path, uint32_t **pixels, uint32_t *width, uint32_t *height) {
    int w, h, channels;
    FILE *file = fopen(path, "rb");
    if (!file)
        return 0;
    int valid = stbi_info_from_file(file, &w, &h, &channels) && w > 0 && h > 0 &&
                (unsigned)w <= SRV_IMAGE_MAX_DIMENSION && (unsigned)h <= SRV_IMAGE_MAX_DIMENSION &&
                (unsigned)w * (unsigned)h <= SRV_IMAGE_MAX_PIXELS;
    unsigned char *rgba = valid ? stbi_load_from_file(file, &w, &h, &channels, 4) : NULL;
    fclose(file);
    if (!rgba)
        return 0;
    size_t count = (size_t)w * h;
    uint32_t *out = count <= SRV_IMAGE_MAX_PIXELS ? malloc(count * sizeof(*out)) : NULL;
    if (out)
        for (size_t i = 0; i < count; i++) {
            unsigned char *p = rgba + 4 * i;
            out[i] = ((uint32_t)p[3] << 24) | (p[0] << 16) | (p[1] << 8) | p[2];
        }
    stbi_image_free(rgba);
    if (!out)
        return 0;
    *pixels = out;
    *width = w;
    *height = h;
    return 1;
}

int win_pixels_save_png(const char *path, const uint32_t *pixels, uint32_t w, uint32_t h) {
    if (!w || !h || w > SRV_IMAGE_MAX_DIMENSION || h > SRV_IMAGE_MAX_DIMENSION ||
        w * h > SRV_IMAGE_MAX_PIXELS)
        return 0;
    unsigned char *rgba = malloc((size_t)w * h * 4);
    if (!rgba)
        return 0;
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint32_t p = pixels[i];
        rgba[i * 4] = (unsigned char)(p >> 16);
        rgba[i * 4 + 1] = (unsigned char)(p >> 8);
        rgba[i * 4 + 2] = (unsigned char)p;
        rgba[i * 4 + 3] = (unsigned char)(p >> 24);
    }
    int size = 0;
    unsigned char *png = stbi_write_png_to_mem(rgba, w * 4, w, h, 4, &size);
    free(rgba);
    int ok = png && size > 0 && win_write(path, png, (size_t)size);
    free(png);
    return ok;
}
