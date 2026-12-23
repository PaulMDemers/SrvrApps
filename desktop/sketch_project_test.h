static int sketch_project_test(win_app *a) {
    char dir[WIN_PATH], path[WIN_PATH];
    SDL_PathInfo info;
    if (snprintf(dir, sizeof dir, "%sproject-smoke", a->prefs) >= (int)sizeof dir ||
        snprintf(path, sizeof path, "%s/test.srsketch", dir) >= (int)sizeof path ||
        SDL_GetPathInfo(dir, &info) || !SDL_CreateDirectory(dir))
        return 1;
    uint32_t first[] = {0xff112233, 0x00123456, 0x80010203, 0xffffffff};
    uint32_t second[] = {0xff987654, 0x10203040, 0x00000000, 0xfeabcdef};
    struct layer_stack original = {0}, loaded = {0};
    original.count = 2;
    original.active = 1;
    SDL_strlcpy(original.layers[0].name, "Background", sizeof original.layers[0].name);
    original.layers[0].visible = 1;
    original.layers[0].opacity = 100;
    original.layers[0].pixels = first;
    SDL_strlcpy(original.layers[1].name, "Caf\xC3\xA9", sizeof original.layers[1].name);
    original.layers[1].visible = 0;
    original.layers[1].opacity = 37;
    original.layers[1].pixels = second;
    uint32_t w = 0, h = 0;
    int ok = project_write(path, 2, 2, &original) && project_read(path, &w, &h, &loaded) && w == 2 &&
             h == 2 && loaded.count == 2 && loaded.active == 1 && loaded.layers[0].visible == 1 &&
             loaded.layers[1].visible == 0 && loaded.layers[1].opacity == 37 &&
             !strcmp(loaded.layers[1].name, original.layers[1].name) &&
             !memcmp(loaded.layers[0].pixels, first, sizeof first) &&
             !memcmp(loaded.layers[1].pixels, second, sizeof second);
    project_release(&loaded);
    size_t size = 0;
    unsigned char *bytes = ok ? SDL_LoadFile(path, &size) : NULL;
    if (!bytes || size < 45)
        ok = 0;
    if (ok) {
        /* Every truncation must fail without producing a stack. */
        for (size_t n = 0; n < size && ok; n++) {
            if (!SDL_SaveFile(path, bytes, n) || project_read(path, &w, &h, &loaded)) {
                project_release(&loaded);
                ok = 0;
            }
        }
    }
    if (ok) {
        unsigned char saved = bytes[4];
        bytes[4] = 2;
        ok = SDL_SaveFile(path, bytes, size) && !project_read(path, &w, &h, &loaded);
        bytes[4] = saved;
    }
    if (ok) {
        unsigned char saved = bytes[40];
        bytes[40] = 1; /* Control character in first layer name. */
        ok = SDL_SaveFile(path, bytes, size) && !project_read(path, &w, &h, &loaded);
        bytes[40] = saved;
    }
    if (ok) {
        unsigned char saved = bytes[36];
        bytes[36] ^= 1; /* Pixel byte length must match dimensions exactly. */
        ok = SDL_SaveFile(path, bytes, size) && !project_read(path, &w, &h, &loaded);
        bytes[36] = saved;
    }
    if (ok) {
        unsigned char *extended = malloc(size + 1);
        if (!extended)
            ok = 0;
        else {
            memcpy(extended, bytes, size);
            extended[size] = 0;
            ok = SDL_SaveFile(path, extended, size + 1) && !project_read(path, &w, &h, &loaded);
            free(extended);
        }
    }
    if (ok)
        ok = project_write(path, 2, 2, &original) && project_read(path, &w, &h, &loaded) &&
             !memcmp(loaded.layers[1].pixels, second, sizeof second);
    project_release(&loaded);
    SDL_free(bytes);
    SDL_RemovePath(path);
    SDL_RemovePath(dir);
    return !ok;
}
