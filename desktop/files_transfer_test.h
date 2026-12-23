/* Disposable filesystem smoke checks for transfer_item. */
#ifndef _WIN32
#include <unistd.h>
#endif
static int transfer_test_call(const char *src, const char *dst, int move, SDL_AtomicInt *cancel,
                              char *error, size_t cap) {
#ifdef _WIN32
    path_char s[WIN_PATH], d[WIN_PATH];
    if (!win_wide(src, s, WIN_PATH) || !win_wide(dst, d, WIN_PATH))
        return 0;
    return transfer_item(s, d, move, cancel, error, cap);
#else
    return transfer_item(src, dst, move, cancel, error, cap);
#endif
}

static int transfer_test_content(const char *path, const char *expected) {
    size_t size = 0;
    void *data = SDL_LoadFile(path, &size);
    int ok = data && size == strlen(expected) && !memcmp(data, expected, size);
    SDL_free(data);
    return ok;
}

static int transfer_test(win_app *a) {
    char root[WIN_PATH], src[WIN_PATH], nested[WIN_PATH], file[WIN_PATH], dest[WIN_PATH];
    char copied[WIN_PATH], copied_nested[WIN_PATH], copied_file[WIN_PATH], moved[WIN_PATH];
    char missing[WIN_PATH], error[256] = "";
    const char *stage = "paths";
#ifndef _WIN32
    char linkpath[WIN_PATH], linkdest[WIN_PATH];
#endif
    SDL_AtomicInt cancel;
    SDL_PathInfo info;
    int ok = 0;
#define TEST_PATH(out, ...)                                                                             \
    do {                                                                                                \
        if (snprintf(out, sizeof(out), __VA_ARGS__) >= (int)sizeof(out)) {                              \
            fprintf(stderr, "transfer test: path too long (%s)\n", #out);                               \
            return 1;                                                                                   \
        }                                                                                               \
    } while (0)
    TEST_PATH(root, "%stransfer-smoke", a->prefs);
    TEST_PATH(src, "%s/source", root);
    TEST_PATH(nested, "%s/nested", src);
    TEST_PATH(file, "%s/\xC3\xA9.txt", nested);
    TEST_PATH(dest, "%s/dest", root);
    TEST_PATH(copied, "%s/source", dest);
    TEST_PATH(copied_nested, "%s/nested", copied);
    TEST_PATH(copied_file, "%s/\xC3\xA9.txt", copied_nested);
    TEST_PATH(moved, "%s/\xC3\xA9.txt", dest);
    TEST_PATH(missing, "%s/missing", root);
#ifndef _WIN32
    TEST_PATH(linkpath, "%s/link", root);
    TEST_PATH(linkdest, "%s/link", dest);
#endif
#undef TEST_PATH
    if (SDL_GetPathInfo(root, &info) || !SDL_CreateDirectory(root)) {
        fprintf(stderr, "transfer test: fixture root: %s\n", SDL_GetError());
        return 1;
    }
    stage = "fixture creation";
    SDL_SetAtomicInt(&cancel, 0);
    if (!SDL_CreateDirectory(src) || !SDL_CreateDirectory(nested) || !SDL_CreateDirectory(dest) ||
        !SDL_SaveFile(file, "transfer data", 13))
        goto done;
    stage = "nested copy";
    error[0] = 0;
    if (!transfer_test_call(src, dest, 0, &cancel, error, sizeof error) ||
        !transfer_test_content(file, "transfer data") ||
        !transfer_test_content(copied_file, "transfer data"))
        goto done;
    stage = "directory collision";
    error[0] = 0;
    if (transfer_test_call(src, dest, 0, &cancel, error, sizeof error) || !error[0] ||
        !transfer_test_content(copied_file, "transfer data"))
        goto done;
    stage = "descendant rejection";
    error[0] = 0;
    if (transfer_test_call(src, nested, 0, &cancel, error, sizeof error) || !error[0])
        goto done;
    stage = "self rejection";
    error[0] = 0;
    if (transfer_test_call(src, src, 1, &cancel, error, sizeof error) || !error[0])
        goto done;
    stage = "missing destination";
    error[0] = 0;
    if (transfer_test_call(file, missing, 0, &cancel, error, sizeof error) || !error[0])
        goto done;
    stage = "file collision";
    if (!SDL_SaveFile(moved, "different", 9))
        goto done;
    error[0] = 0;
    if (transfer_test_call(file, dest, 1, &cancel, error, sizeof error) || !error[0] ||
        !transfer_test_content(file, "transfer data") || !transfer_test_content(moved, "different"))
        goto done;
    if (!SDL_RemovePath(moved))
        goto done;
#ifndef _WIN32
    stage = "symlink rejection";
    if (symlink(file, linkpath) == 0) {
        error[0] = 0;
        if (transfer_test_call(linkpath, dest, 0, &cancel, error, sizeof error) || !error[0] ||
            SDL_GetPathInfo(linkdest, &info))
            goto done;
    }
#endif
    stage = "cancellation";
    SDL_SetAtomicInt(&cancel, 1);
    error[0] = 0;
    if (transfer_test_call(file, dest, 0, &cancel, error, sizeof error) || !error[0])
        goto done;
    stage = "file move";
    SDL_SetAtomicInt(&cancel, 0);
    error[0] = 0;
    if (!transfer_test_call(file, dest, 1, &cancel, error, sizeof error) ||
        !transfer_test_content(moved, "transfer data") || SDL_GetPathInfo(file, &info))
        goto done;
    ok = 1;
done:
    if (!ok)
        fprintf(stderr, "transfer test failed at %s: %s (SDL: %s)\n", stage, error, SDL_GetError());
#ifndef _WIN32
    SDL_RemovePath(linkdest);
    SDL_RemovePath(linkpath);
#endif
    SDL_RemovePath(moved);
    SDL_RemovePath(copied_file);
    SDL_RemovePath(copied_nested);
    SDL_RemovePath(copied);
    SDL_RemovePath(file);
    SDL_RemovePath(nested);
    SDL_RemovePath(src);
    SDL_RemovePath(dest);
    SDL_RemovePath(root);
    return !ok;
}
