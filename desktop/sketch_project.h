/* SrSketch v1: magic, version, width, height, count, active (u32 LE), then
 * per layer name length, visible, opacity, pixel byte length (u32 LE), name
 * bytes and row-major straight ARGB pixels (u32 LE). No trailing bytes. */
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#endif

static void project_release(struct layer_stack *stack) {
    for (int i = 0; i < SK_MAX_LAYERS; i++) {
        free(stack->layers[i].pixels);
        stack->layers[i].pixels = NULL;
    }
    memset(stack, 0, sizeof *stack);
}
static void project_put32(unsigned char **p, uint32_t value) {
    for (unsigned i = 0; i < 4; i++)
        *(*p)++ = (unsigned char)(value >> (i * 8));
}
static uint32_t project_get32(const unsigned char **p) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; i++)
        value |= (uint32_t)*(*p)++ << (i * 8);
    return value;
}

/* Exclusive sibling temporary files are renamed only after all bytes are written. */
static int project_replace(const char *path, const unsigned char *data, size_t size) {
    char tmp[WIN_PATH];
    for (unsigned attempt = 0; attempt < 100; attempt++) {
        int n = snprintf(tmp, sizeof tmp, "%s.tmp-%llu-%u", path, (unsigned long long)SDL_GetTicksNS(),
                         attempt);
        if (n < 0 || (size_t)n >= sizeof tmp)
            return 0;
#ifdef _WIN32
        wchar_t target_w[WIN_PATH], temp_w[WIN_PATH];
        if (!win_wide(path, target_w, WIN_PATH) || !win_wide(tmp, temp_w, WIN_PATH))
            return 0;
        HANDLE file =
            CreateFileW(temp_w, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS || GetLastError() == ERROR_ALREADY_EXISTS)
                continue;
            return 0;
        }
        size_t offset = 0;
        int ok = 1;
        while (offset < size) {
            DWORD count = 0, chunk = (DWORD)SDL_min(size - offset, (size_t)1048576);
            if (!WriteFile(file, data + offset, chunk, &count, NULL) || !count) {
                ok = 0;
                break;
            }
            offset += count;
        }
        if (ok && !FlushFileBuffers(file))
            ok = 0;
        if (!CloseHandle(file))
            ok = 0;
        if (ok && !MoveFileExW(temp_w, target_w, MOVEFILE_REPLACE_EXISTING))
            ok = 0;
        if (!ok)
            DeleteFileW(temp_w);
        return ok;
#else
        int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0) {
            if (errno == EEXIST)
                continue;
            return 0;
        }
        size_t offset = 0;
        int ok = 1;
        while (offset < size) {
            ssize_t nwrite = write(fd, data + offset, size - offset);
            if (nwrite < 0 && errno == EINTR)
                continue;
            if (nwrite <= 0) {
                ok = 0;
                break;
            }
            offset += (size_t)nwrite;
        }
        if (ok && fsync(fd))
            ok = 0;
        if (close(fd))
            ok = 0;
        if (ok && rename(tmp, path))
            ok = 0;
        if (!ok)
            unlink(tmp);
        return ok;
#endif
    }
    return 0;
}

static int project_write(const char *path, uint32_t w, uint32_t h, const struct layer_stack *stack) {
    if (!path || !stack || !desk_bitmap_storage_bytes(w, h, 4) || stack->count < 1 ||
        stack->count > SK_MAX_LAYERS || stack->active < 0 || stack->active >= stack->count)
        return 0;
    size_t pixels = (size_t)w * h, size = 24;
    for (int i = 0; i < stack->count; i++) {
        const struct layer *layer = &stack->layers[i];
        size_t n = 0;
        while (n < sizeof layer->name && layer->name[n])
            n++;
        if (!layer_name_bytes_valid(layer->name, n) || !layer->pixels ||
            (layer->visible != 0 && layer->visible != 1) || layer->opacity < 0 || layer->opacity > 100)
            return 0;
        size += 16 + n + pixels * 4;
    }
    unsigned char *data = malloc(size), *p = data;
    if (!data)
        return 0;
    memcpy(p, "SRSK", 4);
    p += 4;
    project_put32(&p, 1);
    project_put32(&p, w);
    project_put32(&p, h);
    project_put32(&p, (uint32_t)stack->count);
    project_put32(&p, (uint32_t)stack->active);
    for (int i = 0; i < stack->count; i++) {
        const struct layer *layer = &stack->layers[i];
        size_t n = strlen(layer->name);
        project_put32(&p, (uint32_t)n);
        project_put32(&p, (uint32_t)layer->visible);
        project_put32(&p, (uint32_t)layer->opacity);
        project_put32(&p, (uint32_t)(pixels * 4));
        memcpy(p, layer->name, n);
        p += n;
        for (size_t j = 0; j < pixels; j++)
            project_put32(&p, layer->pixels[j]);
    }
    int ok = project_replace(path, data, size);
    free(data);
    return ok;
}

static int project_read(const char *path, uint32_t *width, uint32_t *height, struct layer_stack *out) {
    if (!path || !width || !height || !out)
        return 0;
    SDL_IOStream *io = SDL_IOFromFile(path, "rb");
    if (!io)
        return 0;
    Sint64 length = SDL_GetIOSize(io);
    const size_t maximum = 24 + SK_MAX_LAYERS * (16 + 63 + (size_t)DESK_BITMAP_MAX_PIXELS * 4);
    if (length < 24 || (uint64_t)length > maximum) {
        SDL_CloseIO(io);
        return 0;
    }
    size_t size = (size_t)length;
    unsigned char *data = malloc(size);
    if (!data) {
        SDL_CloseIO(io);
        return 0;
    }
    int ok = SDL_ReadIO(io, data, size) == size;
    unsigned char extra;
    if (ok && SDL_ReadIO(io, &extra, 1) != 0)
        ok = 0;
    if (!SDL_CloseIO(io))
        ok = 0;
    struct layer_stack result = {0};
    const unsigned char *p = data, *end = data + size;
    uint32_t w = 0, h = 0;
    if (!ok || memcmp(p, "SRSK", 4))
        goto fail;
    p += 4;
    uint32_t version = project_get32(&p);
    w = project_get32(&p);
    h = project_get32(&p);
    uint32_t count = project_get32(&p), active = project_get32(&p);
    if (version != 1 || !desk_bitmap_storage_bytes(w, h, 4) || !count || count > SK_MAX_LAYERS ||
        active >= count)
        goto fail;
    size_t pixels = (size_t)w * h;
    result.count = (int)count;
    result.active = (int)active;
    for (unsigned i = 0; i < count; i++) {
        if ((size_t)(end - p) < 16)
            goto fail;
        uint32_t n = project_get32(&p), visible = project_get32(&p), opacity = project_get32(&p),
                 pixel_bytes = project_get32(&p);
        if (!n || n >= sizeof result.layers[i].name || visible > 1 || opacity > 100 ||
            pixel_bytes != pixels * 4 || (size_t)(end - p) < (size_t)n + pixel_bytes ||
            !layer_name_bytes_valid((const char *)p, n))
            goto fail;
        struct layer *layer = &result.layers[i];
        memcpy(layer->name, p, n);
        layer->name[n] = 0;
        p += n;
        layer->visible = (int)visible;
        layer->opacity = (int)opacity;
        layer->pixels = malloc(pixels * sizeof *layer->pixels);
        if (!layer->pixels)
            goto fail;
        for (size_t j = 0; j < pixels; j++)
            layer->pixels[j] = project_get32(&p);
    }
    if (p != end)
        goto fail;
    free(data);
    *width = w;
    *height = h;
    *out = result;
    return 1;
fail:
    project_release(&result);
    free(data);
    return 0;
}
