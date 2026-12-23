#include "host.h"
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Write the entire new file before replacing the name in its directory.
 * Refuse special files and symlinks instead of replacing them with regular files. */
int win_write(const char *path, const void *data, size_t length) {
    char tmp[WIN_PATH + 16];
    struct stat st;
    int existing = lstat(path, &st) == 0;
    if (existing ? !S_ISREG(st.st_mode) : errno != ENOENT)
        return 0;
    if (snprintf(tmp, sizeof tmp, "%s.XXXXXX", path) >= (int)sizeof tmp)
        return 0;
    int fd = mkstemp(tmp);
    if (fd < 0)
        return 0;
    int ok = !existing || fchmod(fd, st.st_mode & 0777) == 0;
    size_t pos = 0;
    while (ok && pos < length) {
        ssize_t n = write(fd, (const char *)data + pos, length - pos);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            ok = 0;
        else
            pos += (size_t)n;
    }
    if (ok && fsync(fd))
        ok = 0;
    if (close(fd))
        ok = 0;
    if (ok && !rename(tmp, path))
        return 1;
    unlink(tmp);
    return 0;
}

int win_launch(win_app *a, const char *exe, const char *path) {
    char full[WIN_PATH];
    const char *dir = SDL_GetBasePath();
    if (a->smoke || !dir || strpbrk(exe, "/\\") || !*exe)
        return 0;
    size_t n = strlen(exe);
    if (n >= 4 && !strcmp(exe + n - 4, ".exe"))
        n -= 4;
    if (n >= sizeof full || snprintf(full, sizeof full, "%s%.*s", dir, (int)n, exe) >= WIN_PATH ||
        access(full, X_OK))
        return 0;
    const char *args[] = {full, path, NULL};
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_Process *proc = NULL;
    if (props && SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args) &&
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true))
        proc = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!proc)
        return 0;
    SDL_DestroyProcess(proc);
    return 1;
}
