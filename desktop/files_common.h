#include "host.h"
// clang-format off
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
// clang-format on
#include <stdio.h>
#include <string.h>
#include <wctype.h>
#define MAX_ROWS 512
#ifndef FIND_APP
#include "files_metadata_types.h"
#endif
typedef struct {
    struct desk_button folder, up, go;
    struct desk_edit query;
    struct desk_text_buffer query_text;
    char query_buf[256], query_undo[256];
    struct desk_list list;
    struct desk_list_item items[MAX_ROWS];
    char names[MAX_ROWS][WIN_PATH];
    wchar_t paths[MAX_ROWS][WIN_PATH];
    wchar_t directory[WIN_PATH];
    int count;
#ifndef FIND_APP
    struct file_metadata metadata[MAX_ROWS];
    struct desk_button create, rename;
    struct desk_edit name;
    struct desk_text_buffer name_text;
    char name_buf[256], name_undo[256];
#endif
#ifdef FIND_APP
    HANDLE worker;
    volatile LONG cancel, done;
    wchar_t worker_root[WIN_PATH], filter[256];
    int scanned, truncated;
#endif
} state;
static int contains(const wchar_t *s, const wchar_t *q) {
    const wchar_t *a, *b;
    if (!*q)
        return 1;
    for (; *s; s++) {
        a = s;
        b = q;
        while (*a && *b && towlower(*a) == towlower(*b)) {
            a++;
            b++;
        }
        if (!*b)
            return 1;
    }
    return 0;
}
#ifndef FIND_APP
static void refresh(win_app *a) {
    state *s = a->data;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t pattern[WIN_PATH], filter[256];
    int n, visited = 0;
    if (swprintf(pattern, WIN_PATH, L"%ls\\*", s->directory) < 0) {
        listing_failed(a);
        return;
    }
    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_NOT_FOUND) {
        listing_failed(a);
        return;
    }
    listing_begin(a);
    filter[0] = 0;
    win_wide(s->query_text.data, filter, 256);
    int incomplete = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (++visited > 4096)
                break;
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            if (filter[0] && !contains(fd.cFileName, filter))
                continue;
            n = s->count;
            if (n >= MAX_ROWS)
                break;
            if (swprintf(s->paths[n], WIN_PATH, L"%ls\\%ls", s->directory, fd.cFileName) < 0 ||
                !win_utf8(fd.cFileName, s->names[n], WIN_PATH))
                continue;
            s->items[n].label = s->names[n];
            s->items[n].detail = NULL;
            s->items[n].id = (uint64_t)n;
            s->items[n].folder = !!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
            s->metadata[n].kind = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ? FILE_KIND_LINK :
                                  s->items[n].folder ? FILE_KIND_FOLDER : FILE_KIND_REGULAR;
            s->metadata[n].size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            uint64_t ticks = ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) |
                             fd.ftLastWriteTime.dwLowDateTime;
            s->metadata[n].modified_valid = ticks != 0;
            s->metadata[n].modified = (int64_t)(ticks / 10000000ULL) - 11644473600LL;
            s->count++;
        } while (FindNextFileW(h, &fd));
        incomplete = visited <= 4096 && s->count < MAX_ROWS && GetLastError() != ERROR_NO_MORE_FILES;
        FindClose(h);
    }
    listing_end(a, s->count == MAX_ROWS || visited > 4096, incomplete);
}
#else
static void search_dir(state *s, const wchar_t *dir, int depth) {
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t pattern[WIN_PATH], path[WIN_PATH];
    if (depth > 32 || InterlockedCompareExchange(&s->cancel, 0, 0))
        return;
    if (swprintf(pattern, WIN_PATH, L"%ls\\*", dir) < 0)
        return;
    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        int n;
        if (InterlockedCompareExchange(&s->cancel, 0, 0))
            break;
        if (++s->scanned > 50000 || s->count >= MAX_ROWS) {
            s->truncated = 1;
            break;
        }
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        if (swprintf(path, WIN_PATH, L"%ls\\%ls", dir, fd.cFileName) < 0)
            continue;
        if (contains(fd.cFileName, s->filter)) {
            n = s->count;
            if (win_utf8(path, s->names[n], WIN_PATH)) {
                wcscpy(s->paths[n], path);
                s->items[n].label = s->names[n];
                s->items[n].detail = NULL;
                s->items[n].id = n;
                s->items[n].folder = !!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
                s->count++;
            }
        }
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !s->truncated)
            search_dir(s, path, depth + 1);
    } while (!s->truncated && FindNextFileW(h, &fd));
    FindClose(h);
}
static DWORD WINAPI search_worker(void *arg) {
    state *s = arg;
    search_dir(s, s->worker_root, 0);
    InterlockedExchange(&s->done, 1);
    return 0;
}
static void refresh(win_app *a) {
    state *s = a->data;
    if (s->worker) {
        InterlockedExchange(&s->cancel, 1);
        win_status(a, "Cancelling search; wait for it to finish");
        return;
    }
    if (!s->query_text.length) {
        win_status(a, "Enter a name to search");
        return;
    }
    desk_list_set_items(&s->list, NULL, 0);
    s->count = s->scanned = s->truncated = 0;
    InterlockedExchange(&s->cancel, 0);
    InterlockedExchange(&s->done, 0);
    wcscpy(s->worker_root, s->directory);
    s->filter[0] = 0;
    win_wide(s->query_text.data, s->filter, 256);
    s->worker = CreateThread(NULL, 0, search_worker, s, 0, NULL);
    win_status(a, s->worker ? "Searching; press Search to cancel" : "Could not start search");
    a->dirty = 1;
}
static void tick(win_app *a, uint64_t ms) {
    state *s = a->data;
    (void)ms;
    if (s->worker && InterlockedCompareExchange(&s->done, 0, 0)) {
        WaitForSingleObject(s->worker, INFINITE);
        CloseHandle(s->worker);
        s->worker = NULL;
        desk_list_set_items(&s->list, s->items, s->count);
        win_status(a, "%d results%s%s", s->count, s->truncated ? " (limit reached)" : "",
                   s->cancel ? " (cancelled)" : "");
        a->dirty = 1;
    }
}
static void destroy(win_app *a) {
    state *s = a->data;
    if (s->worker) {
        InterlockedExchange(&s->cancel, 1);
        WaitForSingleObject(s->worker, INFINITE);
        CloseHandle(s->worker);
        s->worker = NULL;
    }
}
#endif
static void choose(win_app *a) {
    state *s = a->data;
    char p[WIN_PATH];
    if (win_folder(a, p) && win_wide(p, s->directory, WIN_PATH)) {
#ifndef FIND_APP
        refresh(a);
#else
        desk_list_set_items(&s->list, NULL, 0);
        win_status(a, "Enter a name and press Search");
        a->dirty = 1;
#endif
    }
}
static int init(win_app *a) {
    state *s = a->data;
    if (a->smoke) {
        if (!win_wide(a->prefs, s->directory, WIN_PATH))
            return -1;
    } else if (FAILED(SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT, s->directory))) {
        DWORD n = GetCurrentDirectoryW(WIN_PATH, s->directory);
        if (!n || n >= WIN_PATH)
            wcscpy(s->directory, L"C:\\");
    }
    desk_list_init(&s->list);
    desk_text_buffer_init(&s->query_text, s->query_buf, s->query_undo, sizeof(s->query_buf));
    desk_edit_init(&s->query, &s->query_text, 0);
    win_button(a, 1, &s->folder, "Folder");
    win_button(a, 2, &s->up, "Up");
#ifdef FIND_APP
    win_button(a, 3, &s->go, "Search");
#else
    win_button(a, 3, &s->go, "Refresh");
    win_button(a, 6, &s->create, "New folder");
    win_button(a, 7, &s->rename, "Rename");
    desk_text_buffer_init(&s->name_text, s->name_buf, s->name_undo, sizeof(s->name_buf));
    desk_edit_init(&s->name, &s->name_text, 0);
    desk_ui_add(&a->ui, 8, DESK_CONTROL_EDIT, &s->name, "New name");
#endif
    desk_ui_add(&a->ui, 4, DESK_CONTROL_LIST, &s->list, "Files");
    desk_ui_add(&a->ui, 5, DESK_CONTROL_EDIT, &s->query, "Search names");
#ifndef FIND_APP
    refresh(a);
#else
    win_status(a, "Choose a folder and enter a name, then press Search");
#endif
    return 0;
}
#ifdef FIND_APP
#include "files_layout.h"
static void draw(win_app *a, struct desk_canvas *c) {
    state *s = a->data;
    win_label(a, c, (struct desk_rect){a->body.x + 184, a->body.y + 12, 48, 24}, "Find");
    char path[WIN_PATH];
    if (win_utf8(s->directory, path, sizeof(path)))
        win_label(a, c, (struct desk_rect){a->body.x + 8, a->body.y + 46, a->body.w - 16, 24}, path);
}
#endif
static void action(win_app *a, struct desk_action x) {
    state *s = a->data;
    int i = s->list.selected;
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
#ifdef FIND_APP
    if (s->worker && x.id != 3) {
        win_status(a, "Cancel the search before changing folders");
        return;
    }
#endif
    if (x.id == 1)
        choose(a);
    else if (x.id == 2) {
        wchar_t relative[WIN_PATH], parent[WIN_PATH];
        DWORD n;
        if (swprintf(relative, WIN_PATH, L"%ls\\..", s->directory) >= 0 &&
            (n = GetFullPathNameW(relative, WIN_PATH, parent, NULL)) > 0 && n < WIN_PATH &&
            _wcsicmp(parent, s->directory)) {
            wcscpy(s->directory, parent);
#ifndef FIND_APP
            refresh(a);
#else
            desk_list_set_items(&s->list, NULL, 0);
            win_status(a, "Enter a name and press Search");
            a->dirty = 1;
#endif
        }
    } else if (x.id == 3)
        refresh(a);
#ifndef FIND_APP
    else if (x.id == 6 || x.id == 7) {
        wchar_t name[256], target[WIN_PATH];
        int n;
        if (!win_wide(s->name_text.data, name, 256) || !name[0] || !wcscmp(name, L".") ||
            !wcscmp(name, L"..") || wcspbrk(name, L"\\/:*?\"<>|")) {
            win_status(a, "Enter a valid single file or folder name");
            return;
        }
        n = swprintf(target, WIN_PATH, L"%ls\\%ls", s->directory, name);
        if (n < 0 || n >= WIN_PATH) {
            win_status(a, "Name or path is too long");
            return;
        }
        if (x.id == 7 && (i < 0 || i >= s->count)) {
            win_status(a, "Select an item to rename");
            return;
        }
        if (!(x.id == 6 ? CreateDirectoryW(target, NULL)
                        : MoveFileW(s->paths[s->items[i].id], target))) {
            win_status(a, "Operation failed (Windows error %lu)", (unsigned long)GetLastError());
            return;
        }
        refresh(a);
        win_status(a, x.id == 6 ? "Folder created" : "Item renamed");
    }
#endif
    else if (x.id == 4 && i >= 0 && i < s->count) {
        if (s->items[i].folder) {
            wcscpy(s->directory, s->paths[s->items[i].id]);
#ifndef FIND_APP
            refresh(a);
#else
            desk_list_set_items(&s->list, NULL, 0);
            win_status(a, "Enter a name and press Search");
            a->dirty = 1;
#endif
        } else {
            const wchar_t *ext = wcsrchr(s->paths[s->items[i].id], L'.');
            const char *exe = NULL;
            char path[WIN_PATH];
#ifndef FIND_APP
            if (ext && !_wcsicmp(ext, L".srsketch"))
                exe = "Sketch.exe";
            else
#endif
            if (ext && (!_wcsicmp(ext, L".txt") || !_wcsicmp(ext, L".md")))
                exe = "Text.exe";
            else if (ext && (!_wcsicmp(ext, L".png") || !_wcsicmp(ext, L".bmp") ||
                             !_wcsicmp(ext, L".jpg") || !_wcsicmp(ext, L".jpeg")))
                exe = "Preview.exe";
            if (exe && win_utf8(s->paths[s->items[i].id], path, sizeof(path))) {
                if (!win_launch(a, exe, path))
                    win_status(a, "Could not open file");
            } else if ((INT_PTR)ShellExecuteW(NULL, L"open", s->paths[s->items[i].id], NULL, NULL,
                                              SW_SHOWNORMAL) <= 32)
                win_status(a, "Could not open file");
        }
    }
}
static void open_path(win_app *a, const char *path) {
    state *s = a->data;
    wchar_t w[WIN_PATH];
    DWORD attributes;
#ifdef FIND_APP
    if (s->worker) {
        win_status(a, "Cancel the search before changing folders");
        return;
    }
#endif
    if (!win_wide(path, w, WIN_PATH) ||
        (attributes = GetFileAttributesW(w)) == INVALID_FILE_ATTRIBUTES ||
        !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        win_status(a, "Choose a valid folder");
        return;
    }
    wcscpy(s->directory, w);
#ifndef FIND_APP
    refresh(a);
#else
    desk_list_set_items(&s->list, NULL, 0);
    win_status(a, "Enter a name and press Search");
    a->dirty = 1;
#endif
}
static int event(win_app *a, const SDL_Event *e) {
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_RETURN && a->ui.focus >= 0 &&
        a->ui.controls[a->ui.focus].id == 5) {
        refresh(a);
        return 1;
    }
    return 0;
}
static int test(win_app *a) {
    state *s = a->data;
    wchar_t dir[WIN_PATH], file[WIN_PATH], nested[WIN_PATH], normalized[WIN_PATH];
    HANDLE h;
    int n, found = 0, i;
    if (!win_wide(a->prefs, dir, WIN_PATH))
        return 1;
    n = swprintf(nested, WIN_PATH, L"%ls\\srvr-search-smoke", dir);
    if (n < 0 || n >= WIN_PATH || !CreateDirectoryW(nested, NULL))
        return 1;
    n = swprintf(file, WIN_PATH, L"%ls\\srvr-smoke-\x00e9.txt", nested);
    if (n < 0 || n >= WIN_PATH)
        return 1;
    h = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 1;
    CloseHandle(h);
    wcscpy(s->directory, dir);
#ifdef FIND_APP
    desk_text_buffer_set(&s->query_text, "srvr", 4);
#endif
    refresh(a);
#ifdef FIND_APP
    if (!s->worker || WaitForSingleObject(s->worker, 10000) != WAIT_OBJECT_0)
        return 1;
    tick(a, 0);
#endif
    for (i = 0; i < s->count; i++)
        if (!wcscmp(s->paths[s->items[i].id], file))
            found = 1;
#ifndef FIND_APP
    /* In Files the nested file is not listed until the folder is opened. */
    found = 1;
#endif
    for (i = 0; i < s->count; i++)
        if (!wcscmp(s->paths[s->items[i].id], nested))
            break;
    if (i == s->count)
        found = 0;
    else {
        desk_list_select(&s->list, i);
        action(a, (struct desk_action){4, DESK_WIDGET_ACTIVATED});
        if (_wcsicmp(s->directory, nested))
            found = 0;
#ifndef FIND_APP
        desk_text_buffer_set(&s->name_text, "new-folder", 10);
        action(a, (struct desk_action){6, DESK_WIDGET_ACTIVATED});
        wchar_t created[WIN_PATH], renamed[WIN_PATH];
        swprintf(created, WIN_PATH, L"%ls\\new-folder", nested);
        swprintf(renamed, WIN_PATH, L"%ls\\renamed", nested);
        for (i = 0; i < s->count; i++)
            if (!wcscmp(s->paths[s->items[i].id], created))
                break;
        if (i == s->count)
            found = 0;
        else {
            desk_list_select(&s->list, i);
            desk_text_buffer_set(&s->name_text, "renamed", 7);
            action(a, (struct desk_action){7, DESK_WIDGET_ACTIVATED});
            if (GetFileAttributesW(renamed) == INVALID_FILE_ATTRIBUTES)
                found = 0;
            RemoveDirectoryW(renamed);
        }
#endif
        action(a, (struct desk_action){2, DESK_WIDGET_ACTIVATED});
        if (!GetFullPathNameW(dir, WIN_PATH, normalized, NULL))
            found = 0;
        else {
            size_t len = wcslen(normalized);
            while (len > 3 && (normalized[len - 1] == L'\\' || normalized[len - 1] == L'/'))
                normalized[--len] = 0;
            if (_wcsicmp(s->directory, normalized))
                found = 0;
        }
    }
    DeleteFileW(file);
    RemoveDirectoryW(nested);
    return !found;
}
