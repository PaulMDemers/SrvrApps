#ifndef FILES_TRANSFER_H
#define FILES_TRANSFER_H
#ifdef _WIN32
#include <wchar.h>
#define TSEP L'\\'
#define TSTRLEN wcslen
#define TCOPY wcscpy
#define TCMP _wcsnicmp
#else
#include <sys/syscall.h>
#define TSEP '/'
#define TSTRLEN strlen
#define TCOPY strcpy
#define TCMP strncmp
#endif

/* Lexically normalize absolute paths without consulting the filesystem. */
static int transfer_normalize(const path_char *in, path_char *out) {
    size_t i = 0, n = 0, start;
#ifdef _WIN32
    if (!in[0] || in[1] != L':' || (in[2] != L'\\' && in[2] != L'/'))
        return 0;
    out[n++] = in[0];
    out[n++] = L':';
    i = 2;
#else
    if (in[0] != '/')
        return 0;
#endif
    out[n++] = TSEP;
    while (in[i]) {
        while (in[i] == TSEP
#ifdef _WIN32
               || in[i] == L'/'
#endif
        )
            i++;
        start = i;
        while (in[i] && in[i] != TSEP
#ifdef _WIN32
               && in[i] != L'/'
#endif
        )
            i++;
        size_t len = i - start;
        if (!len)
            break;
        if (len == 1 && in[start] == '.')
            continue;
        if (len == 2 && in[start] == '.' && in[start + 1] == '.') {
#ifdef _WIN32
            if (n <= 3)
                return 0;
#else
            if (n <= 1)
                return 0;
#endif
            if (out[n - 1] == TSEP)
                n--;
            while (n && out[n - 1] != TSEP)
                n--;
            continue;
        }
        if (n && out[n - 1] != TSEP)
            out[n++] = TSEP;
        if (n + len >= WIN_PATH)
            return 0;
        memcpy(out + n, in + start, len * sizeof(*out));
        n += len;
    }
    if (n > 1 && out[n - 1] == TSEP
#ifdef _WIN32
        && n > 3
#endif
    )
        n--;
    out[n] = 0;
    return 1;
}
static int transfer_target(const path_char *source, const path_char *folder) {
    path_char s[WIN_PATH], d[WIN_PATH];
    size_t n;
    if (!transfer_normalize(source, s) || !transfer_normalize(folder, d))
        return 0;
    n = TSTRLEN(s);
    if (!TCMP(s, d, n) && (!d[n] || d[n] == TSEP || s[n - 1] == TSEP))
        return 0;
    return 1;
}
static int transfer_error(char *error, size_t capacity, const char *message) {
    if (capacity)
        snprintf(error, capacity, "%s", message);
    return 0;
}
static int transfer_join(path_char *out, const path_char *folder, const path_char *name) {
    size_t a = TSTRLEN(folder), b = TSTRLEN(name);
    if (!a || a + b + 2 > WIN_PATH)
        return 0;
    memcpy(out, folder, a * sizeof(*out));
    if (out[a - 1] != TSEP)
        out[a++] = TSEP;
    memcpy(out + a, name, (b + 1) * sizeof(*out));
    return 1;
}
/* Reject links in all existing path components. This is a best-effort path check. */
static int transfer_safe_path(const path_char *path) {
    path_char part[WIN_PATH];
    size_t i, n = TSTRLEN(path);
    if (n >= WIN_PATH)
        return 0;
    memcpy(part, path, (n + 1) * sizeof(*part));
#ifdef _WIN32
    i = 3;
#else
    i = 1;
#endif
    for (; i <= n; i++) {
        if (part[i] != TSEP && part[i] != 0)
            continue;
        path_char saved = part[i];
        part[i] = 0;
#ifdef _WIN32
        DWORD attrs = GetFileAttributesW(part);
        int safe = attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
#else
        struct stat st;
        int safe = !lstat(part, &st) && !S_ISLNK(st.st_mode);
#endif
        part[i] = saved;
        if (!safe)
            return 0;
    }
    return 1;
}
#ifdef _WIN32
static int transfer_copy(const path_char *src, const path_char *dst, SDL_AtomicInt *cancel, int depth) {
    DWORD attrs = GetFileAttributesW(src);
    if (SDL_GetAtomicInt(cancel) || depth > 16 || attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return 0;
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        WIN32_FIND_DATAW fd;
        HANDLE h;
        wchar_t *paths = malloc(3 * WIN_PATH * sizeof(*paths));
        wchar_t *pattern, *a, *b;
        int ok = 1;
        if (!paths)
            return 0;
        pattern = paths;
        a = paths + WIN_PATH;
        b = paths + 2 * WIN_PATH;
        if (!CreateDirectoryW(dst, NULL)) {
            free(paths);
            return 0;
        }
        if (!transfer_join(pattern, src, L"*")) {
            free(paths);
            RemoveDirectoryW(dst);
            return 0;
        }
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
            ok = GetLastError() == ERROR_FILE_NOT_FOUND;
            free(paths);
            if (!ok)
                RemoveDirectoryW(dst);
            return ok;
        }
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            if (!transfer_join(a, src, fd.cFileName) || !transfer_join(b, dst, fd.cFileName) ||
                !transfer_copy(a, b, cancel, depth + 1)) {
                ok = 0;
                break;
            }
        } while (FindNextFileW(h, &fd));
        if (ok && GetLastError() != ERROR_NO_MORE_FILES)
            ok = 0;
        FindClose(h);
        free(paths);
        if (!ok)
            RemoveDirectoryW(dst);
        return ok;
    }
    HANDLE input = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (input == INVALID_HANDLE_VALUE)
        return 0;
    HANDLE output =
        CreateFileW(dst, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (output == INVALID_HANDLE_VALUE) {
        CloseHandle(input);
        return 0;
    }
    char buf[4096];
    DWORD got, wrote;
    int ok = 1;
    while (1) {
        if (SDL_GetAtomicInt(cancel) || !ReadFile(input, buf, sizeof(buf), &got, NULL)) {
            ok = 0;
            break;
        }
        if (!got)
            break;
        if (!WriteFile(output, buf, got, &wrote, NULL) || wrote != got) {
            ok = 0;
            break;
        }
    }
    if (!ok) {
        FILE_DISPOSITION_INFO disposition;
        disposition.DeleteFile = TRUE;
        SetFileInformationByHandle(output, FileDispositionInfo, &disposition, sizeof(disposition));
    }
    if (!CloseHandle(output))
        ok = 0;
    CloseHandle(input);
    return ok;
}
#else
static int transfer_copy(const path_char *src, const path_char *dst, SDL_AtomicInt *cancel, int depth) {
    struct stat st;
    int in, out, ok = 1;
    ssize_t n = 0;
    if (SDL_GetAtomicInt(cancel) || depth > 16 || lstat(src, &st))
        return 0;
    if (S_ISDIR(st.st_mode)) {
        DIR *dir;
        struct dirent *entry;
        char *paths = malloc(2 * WIN_PATH), *a, *b;
        if (!paths)
            return 0;
        a = paths;
        b = paths + WIN_PATH;
        if (mkdir(dst, st.st_mode & 0777)) {
            free(paths);
            return 0;
        }
        dir = opendir(src);
        if (!dir) {
            free(paths);
            rmdir(dst);
            return 0;
        }
        for (;;) {
            errno = 0;
            entry = readdir(dir);
            if (!entry) {
                if (errno)
                    ok = 0;
                break;
            }
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
                continue;
            if (!transfer_join(a, src, entry->d_name) || !transfer_join(b, dst, entry->d_name) ||
                !transfer_copy(a, b, cancel, depth + 1)) {
                ok = 0;
                break;
            }
        }
        if (closedir(dir))
            ok = 0;
        free(paths);
        if (!ok)
            rmdir(dst);
        return ok;
    }
    if (!S_ISREG(st.st_mode))
        return 0;
    in = open(src, O_RDONLY | O_NOFOLLOW);
    if (in < 0)
        return 0;
    if (fstat(in, &st) || !S_ISREG(st.st_mode)) {
        close(in);
        return 0;
    }
    out = open(dst, O_WRONLY | O_CREAT | O_EXCL, st.st_mode & 0777);
    if (out < 0) {
        close(in);
        return 0;
    }
    char buf[4096];
    while (!SDL_GetAtomicInt(cancel) && (n = read(in, buf, sizeof(buf))) > 0) {
        ssize_t offset = 0;
        while (offset < n) {
            ssize_t w = write(out, buf + offset, n - offset);
            if (w <= 0) {
                ok = 0;
                break;
            }
            offset += w;
        }
        if (!ok)
            break;
    }
    if (SDL_GetAtomicInt(cancel) || n < 0)
        ok = 0;
    if (!ok) {
        struct stat created, current;
        if (!fstat(out, &created) && !lstat(dst, &current) && created.st_dev == current.st_dev &&
            created.st_ino == current.st_ino)
            unlink(dst);
    }
    if (close(out))
        ok = 0;
    close(in);
    return ok;
}
#endif
static int transfer_item(const path_char *source, const path_char *destination_folder, int move,
                         SDL_AtomicInt *cancel, char *error, size_t capacity) {
    path_char src[WIN_PATH], folder[WIN_PATH], dst[WIN_PATH];
    const path_char *name;
    if (capacity)
        error[0] = 0;
    if (!transfer_normalize(source, src) || !transfer_normalize(destination_folder, folder) ||
        !transfer_target(src, folder))
        return transfer_error(error, capacity, "Invalid destination or destination inside source.");
    name = src + TSTRLEN(src);
    while (name > src && name[-1] != TSEP)
        name--;
    if (!*name || !transfer_join(dst, folder, name))
        return transfer_error(error, capacity, "Invalid or too long destination path.");
    if (SDL_GetAtomicInt(cancel))
        return transfer_error(error, capacity, "Transfer cancelled.");
    if (!transfer_safe_path(src) || !transfer_safe_path(folder))
        return transfer_error(error, capacity,
                              "Source or destination contains a link or is inaccessible.");
#ifdef _WIN32
    if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES)
        return transfer_error(error, capacity, "Destination already exists.");
    DWORD attrs = GetFileAttributesW(src), destattrs = GetFileAttributesW(folder);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
        destattrs == INVALID_FILE_ATTRIBUTES || !(destattrs & FILE_ATTRIBUTE_DIRECTORY) ||
        (destattrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return transfer_error(error, capacity, "Source or destination is invalid or a reparse point.");
    if (move) {
        if (MoveFileExW(src, dst, 0))
            return 1;
        return transfer_error(error, capacity,
                              "Move failed. Destination may exist or be on another volume.");
    }
#else
    struct stat st, dt;
    if (!lstat(dst, &dt))
        return transfer_error(error, capacity, "Destination already exists.");
    if (lstat(src, &st) || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)) || lstat(folder, &dt) ||
        !S_ISDIR(dt.st_mode))
        return transfer_error(error, capacity, "Source or destination is invalid or a symbolic link.");
    if (move) {
        int unsupported = 1;
#ifdef SYS_renameat2
        if (syscall(SYS_renameat2, AT_FDCWD, src, AT_FDCWD, dst, RENAME_NOREPLACE) == 0)
            return 1;
        int rename_error = errno;
        unsupported = rename_error == EINVAL || rename_error == EOPNOTSUPP || rename_error == ENOSYS;
        if (rename_error == EEXIST)
            return transfer_error(error, capacity, "Destination already exists.");
#endif
        if (unsupported && S_ISDIR(st.st_mode))
            return transfer_error(error, capacity, "This filesystem cannot safely move folders.");
        if (unsupported && S_ISREG(st.st_mode) && st.st_dev == dt.st_dev) {
            struct stat source_now, destination_now;
            if (link(src, dst)) {
                if (errno == EEXIST)
                    return transfer_error(error, capacity, "Destination already exists.");
                return transfer_error(error, capacity,
                                      "Could not create a destination link for the move.");
            }
            if (lstat(src, &source_now) || lstat(dst, &destination_now) ||
                !S_ISREG(source_now.st_mode) || !S_ISREG(destination_now.st_mode) ||
                source_now.st_dev != st.st_dev || source_now.st_ino != st.st_ino ||
                destination_now.st_dev != st.st_dev || destination_now.st_ino != st.st_ino ||
                SDL_GetAtomicInt(cancel))
                return transfer_error(
                    error, capacity,
                    "Move could not be verified. Source and destination may both remain.");
            if (unlink(src))
                return transfer_error(error, capacity,
                                      "Could not remove source. Source and destination both remain.");
            return 1;
        }
        return transfer_error(error, capacity,
                              "Move failed. Destination may exist or be on another filesystem.");
    }
#endif
    if (transfer_copy(src, dst, cancel, 0))
        return 1;
    return transfer_error(error, capacity,
                          SDL_GetAtomicInt(cancel)
                              ? "Transfer cancelled. A partial copy may remain."
                              : "Copy failed. Destination may exist or a partial copy may remain.");
}
#endif
