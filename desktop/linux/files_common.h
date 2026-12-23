#include "../host.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_ROWS 512
#ifndef FIND_APP
#include "../files_metadata_types.h"
#endif
typedef struct {
    struct desk_button folder, up, go;
    struct desk_edit query;
    struct desk_text_buffer query_text;
    char query_buf[256], query_undo[256];
    struct desk_list list;
    struct desk_list_item items[MAX_ROWS];
    char names[MAX_ROWS][WIN_PATH], paths[MAX_ROWS][WIN_PATH], directory[WIN_PATH];
    int count;
#ifndef FIND_APP
    struct file_metadata metadata[MAX_ROWS];
    struct desk_button create, rename;
    struct desk_edit name;
    struct desk_text_buffer name_text;
    char name_buf[256], name_undo[256];
#else
    SDL_Thread *worker;
    SDL_AtomicInt cancel, done;
    char worker_root[WIN_PATH], filter[256];
    int scanned, truncated;
#endif
} state;

static int matches(const char *name, const char *query) {
    size_t n = strlen(query);
    if (!n)
        return 1;
    for (; *name; name++)
        if (!strncasecmp(name, query, n))
            return 1;
    return 0;
}
static int scan(state *s, const char *dir, const char *query, int depth, win_app *a) {
    DIR *d;
    struct dirent *entry;
    if (depth > 32 || !(d = opendir(dir)))
        return -1;
#ifndef FIND_APP
    listing_begin(a);
#endif
    int incomplete = 0;
    for (;;) {
        errno = 0;
        entry = readdir(d);
        if (!entry) {
            incomplete |= errno != 0;
            break;
        }
        char path[WIN_PATH];
        struct stat st;
        int n;
#ifdef FIND_APP
        if (SDL_GetAtomicInt(&s->cancel))
            break;
        if (++s->scanned > 50000 || s->count >= MAX_ROWS) {
            s->truncated = 1;
            break;
        }
#endif
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        n = snprintf(path, sizeof(path), "%s%s%s", dir, dir[strlen(dir) - 1] == '/' ? "" : "/",
                     entry->d_name);
        if (n < 0 || n >= (int)sizeof(path) || lstat(path, &st)) {
            incomplete = 1;
            continue;
        }
        if (matches(entry->d_name, query) && s->count < MAX_ROWS) {
            int i = s->count;
            const char *label =
#ifdef FIND_APP
                path;
#else
                entry->d_name;
#endif
            if (strlen(label) < sizeof(s->names[i])) {
                strcpy(s->names[i], label);
                strcpy(s->paths[i], path);
                s->items[i].label = s->names[i];
                s->items[i].detail = NULL;
                s->items[i].id = (uint64_t)i;
                s->items[i].folder = S_ISDIR(st.st_mode);
#ifndef FIND_APP
                s->metadata[i].kind = S_ISLNK(st.st_mode) ? FILE_KIND_LINK : S_ISDIR(st.st_mode) ? FILE_KIND_FOLDER :
                                      S_ISREG(st.st_mode) ? FILE_KIND_REGULAR : FILE_KIND_OTHER;
                s->metadata[i].size = st.st_size >= 0 ? (uint64_t)st.st_size : 0;
                s->metadata[i].modified = (int64_t)st.st_mtime;
                s->metadata[i].modified_valid = 1;
#endif
                s->count++;
            }
        }
#ifdef FIND_APP
        if (S_ISDIR(st.st_mode) && !s->truncated)
            scan(s, path, query, depth + 1, a);
#else
        if (s->count >= MAX_ROWS)
            break;
#endif
    }
    closedir(d);
    return incomplete;
}
#ifdef FIND_APP
static int worker(void *arg) {
    state *s = arg;
    scan(s, s->worker_root, s->filter, 0, NULL);
    SDL_SetAtomicInt(&s->done, 1);
    return 0;
}
static void tick(win_app *a, uint64_t ms) {
    state *s = a->data;
    (void)ms;
    if (s->worker && SDL_GetAtomicInt(&s->done)) {
        SDL_WaitThread(s->worker, NULL);
        s->worker = NULL;
        desk_list_set_items(&s->list, s->items, s->count);
        win_status(a, "%d results%s%s", s->count, s->truncated ? " (limit reached)" : "",
                   SDL_GetAtomicInt(&s->cancel) ? " (cancelled)" : "");
        a->dirty = 1;
    }
}
static void destroy(win_app *a) {
    state *s = a->data;
    if (s->worker) {
        SDL_SetAtomicInt(&s->cancel, 1);
        SDL_WaitThread(s->worker, NULL);
        s->worker = NULL;
    }
}
#endif
static void refresh(win_app *a) {
    state *s = a->data;
#ifdef FIND_APP
    if (s->worker) {
        SDL_SetAtomicInt(&s->cancel, 1);
        win_status(a, "Cancelling search; wait for it to finish");
        return;
    }
    if (!s->query_text.length) {
        win_status(a, "Enter a name to search");
        return;
    }
    desk_list_set_items(&s->list, NULL, 0);
    s->count = s->scanned = s->truncated = 0;
    SDL_SetAtomicInt(&s->cancel, 0);
    SDL_SetAtomicInt(&s->done, 0);
    strcpy(s->worker_root, s->directory);
    snprintf(s->filter, sizeof(s->filter), "%s", s->query_text.data);
    s->worker = SDL_CreateThread(worker, "file-search", s);
    win_status(a, s->worker ? "Searching; press Search to cancel" : "Could not start search");
#else
    int result = scan(s, s->directory, s->query_text.data, 0, a);
    if (result < 0)
        listing_failed(a);
    else
        listing_end(a, s->count == MAX_ROWS, result);
#endif
    a->dirty = 1;
}
static void changed_directory(win_app *a) {
#ifdef FIND_APP
    state *s = a->data;
    desk_list_set_items(&s->list, NULL, 0);
    win_status(a, "Enter a name and press Search");
    a->dirty = 1;
#else
    refresh(a);
#endif
}
static void open_path(win_app *a, const char *path) {
    state *s = a->data;
    char resolved[WIN_PATH];
    struct stat st;
#ifdef FIND_APP
    if (s->worker) {
        win_status(a, "Cancel the search before changing folders");
        return;
    }
#endif
    if (!realpath(path, resolved) || stat(resolved, &st) || !S_ISDIR(st.st_mode)) {
        win_status(a, "Choose a valid folder");
        return;
    }
    strcpy(s->directory, resolved);
    changed_directory(a);
}
static int init(win_app *a) {
    state *s = a->data;
    const char *root = a->smoke ? a->prefs : getenv("HOME");
    if (!root || !realpath(root, s->directory)) {
        if (!getcwd(s->directory, sizeof(s->directory)))
            return -1;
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
    changed_directory(a);
    return 0;
}
#ifdef FIND_APP
#include "../files_layout.h"
static void draw(win_app *a, struct desk_canvas *c) {
    state *s = a->data;
    win_label(a, c, (struct desk_rect){a->body.x + 184, a->body.y + 12, 48, 24}, "Find");
    win_label(a, c, (struct desk_rect){a->body.x + 8, a->body.y + 46, a->body.w - 16, 24}, s->directory);
}
#endif
static int open_external(const char *path) {
    static const char hex[] = "0123456789ABCDEF";
    char uri[WIN_PATH * 3 + 8];
    size_t pos = 7;
    memcpy(uri, "file://", pos);
    for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
        unsigned char ch = *p;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '/' || ch == '-' || ch == '_' || ch == '.' || ch == '~')
            uri[pos++] = (char)ch;
        else {
            uri[pos++] = '%';
            uri[pos++] = hex[ch >> 4];
            uri[pos++] = hex[ch & 15];
        }
    }
    uri[pos] = 0;
    return SDL_OpenURL(uri);
}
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
    if (x.id == 1) {
        char path[WIN_PATH];
        if (win_folder(a, path))
            open_path(a, path);
    } else if (x.id == 2) {
        char path[WIN_PATH];
        int n = snprintf(path, sizeof(path), "%s/..", s->directory);
        if (n > 0 && n < (int)sizeof(path))
            open_path(a, path);
    } else if (x.id == 3)
        refresh(a);
#ifndef FIND_APP
    else if (x.id == 6 || x.id == 7) {
        char path[WIN_PATH];
        const char *name = s->name_text.data;
        int n;
        if (!*name || !strcmp(name, ".") || !strcmp(name, "..") || strchr(name, '/')) {
            win_status(a, "Enter a valid single file or folder name");
            return;
        }
        n = snprintf(path, sizeof(path), "%s/%s", s->directory, name);
        if (n < 0 || n >= (int)sizeof(path)) {
            win_status(a, "Name or path is too long");
            return;
        }
        if (x.id == 7 && (i < 0 || i >= s->count)) {
            win_status(a, "Select an item to rename");
            return;
        }
        if ((x.id == 6 ? mkdir(path, 0777)
                       : renameat2(AT_FDCWD, s->paths[s->items[i].id], AT_FDCWD, path,
                                   RENAME_NOREPLACE)) != 0) {
            win_status(a, "Operation failed: %s", strerror(errno));
            return;
        }
        refresh(a);
        win_status(a, x.id == 6 ? "Folder created" : "Item renamed");
    }
#endif
    else if (x.id == 4 && i >= 0 && i < s->count) {
        if (s->items[i].folder)
            open_path(a, s->paths[s->items[i].id]);
        else {
            const char *ext = strrchr(s->paths[s->items[i].id], '.');
            const char *exe = NULL;
#ifndef FIND_APP
            if (ext && !strcasecmp(ext, ".srsketch"))
                exe = "Sketch.exe";
            else
#endif
            if (ext && (!strcasecmp(ext, ".txt") || !strcasecmp(ext, ".md")))
                exe = "Text.exe";
            else if (ext && (!strcasecmp(ext, ".png") || !strcasecmp(ext, ".bmp") ||
                             !strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")))
                exe = "Preview.exe";
            if (exe ? !win_launch(a, exe, s->paths[s->items[i].id])
                    : !open_external(s->paths[s->items[i].id]))
                win_status(a, "Could not open file");
        }
    }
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
    char dir[WIN_PATH], file[WIN_PATH];
    FILE *f;
    int i, found = 0, result = 1;
    if (snprintf(dir, sizeof(dir), "%ssrvr-search-smoke", a->prefs) >= (int)sizeof(dir) ||
        mkdir(dir, 0700))
        return 1;
    if (snprintf(file, sizeof(file), "%s/srvr-smoke-\303\251.txt", dir) >= (int)sizeof(file))
        goto cleanup_dir;
    f = fopen(file, "wb");
    if (!f)
        goto cleanup_dir;
    fclose(f);
#ifdef FIND_APP
    desk_text_buffer_set(&s->query_text, "srvr", 4);
#endif
    refresh(a);
#ifdef FIND_APP
    if (!s->worker)
        goto cleanup_file;
    SDL_WaitThread(s->worker, NULL);
    s->worker = NULL;
#endif
    for (i = 0; i < s->count; i++)
        if (!strcmp(s->paths[s->items[i].id], dir))
            found = 1;
    if (!found)
        goto cleanup_file;
    open_path(a, dir);
#ifndef FIND_APP
    desk_text_buffer_set(&s->name_text, "new-folder", 10);
    action(a, (struct desk_action){6, DESK_WIDGET_ACTIVATED});
    {
        char created[WIN_PATH];
        struct stat st;
        if (snprintf(created, sizeof(created), "%s/new-folder", dir) >= (int)sizeof(created))
            goto cleanup_file;
        for (i = 0; i < s->count; i++)
            if (!strcmp(s->paths[s->items[i].id], created))
                break;
        if (i == s->count) {
            rmdir(created);
            goto cleanup_file;
        }
        desk_list_select(&s->list, i);
        desk_text_buffer_set(&s->name_text, "srvr-smoke-\303\251.txt", 17);
        action(a, (struct desk_action){7, DESK_WIDGET_ACTIVATED});
        if (stat(created, &st) || !S_ISDIR(st.st_mode) || stat(file, &st) || !S_ISREG(st.st_mode)) {
            rmdir(created);
            goto cleanup_file;
        }
        if (rmdir(created))
            goto cleanup_file;
    }
#endif
    result = 0;
cleanup_file:
    remove(file);
cleanup_dir:
    rmdir(dir);
    return result;
}
