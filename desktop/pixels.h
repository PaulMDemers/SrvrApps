#ifndef SRVRAPPS_PIXELS_H
#define SRVRAPPS_PIXELS_H
#include <stdint.h>
/* Caller owns *pixels and releases it with free. Paths are UTF-8. */
int win_pixels_load(const char *path, uint32_t **pixels, uint32_t *width, uint32_t *height);
/* Save opaque/straight-alpha 0xAARRGGBB pixels to PNG. */
int win_pixels_save_png(const char *path, const uint32_t *pixels, uint32_t width, uint32_t height);
#endif
