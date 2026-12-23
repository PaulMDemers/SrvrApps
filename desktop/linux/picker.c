#include "../host.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PICKER_ROWS 512
struct picker {
    struct desk_ui ui;
    struct desk_edit path_edit;
    struct desk_text_buffer path_text;
    char path[WIN_PATH], undo[WIN_PATH], directory[WIN_PATH], message[256];
    struct desk_list list;
    struct desk_list_item items[PICKER_ROWS];
    char names[PICKER_ROWS][256];
    struct desk_button up, go, accept, cancel;
    int count, save, folder;
    char extension[64];
};
static int is_directory(const char *path) {
    struct stat st;
    return !stat(path, &st) && S_ISDIR(st.st_mode);
}
static int picker_scan(struct picker *p, const char *path) {
    DIR *dir;
    struct dirent *entry;
    char resolved[WIN_PATH];
    if (!realpath(path, resolved) || !(dir = opendir(resolved))) {
        snprintf(p->message, sizeof p->message, "Cannot open directory: %s", strerror(errno));
        return 0;
    }
    snprintf(p->directory, sizeof p->directory, "%s", resolved);
    p->count = 0;
    while ((entry = readdir(dir)) && p->count < PICKER_ROWS) {
        char full[WIN_PATH];
        struct stat st;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") ||
            strlen(entry->d_name) >= sizeof p->names[0] ||
            snprintf(full, sizeof full, "%s/%s", resolved, entry->d_name) >= WIN_PATH || stat(full, &st))
            continue;
        int i = p->count++;
        strcpy(p->names[i], entry->d_name);
        p->items[i] = (struct desk_list_item){p->names[i], S_ISDIR(st.st_mode) ? "Folder" : "File",
                                              (uint64_t)i, S_ISDIR(st.st_mode)};
    }
    closedir(dir);
    desk_list_set_items(&p->list, p->items, p->count);
    desk_text_buffer_set(&p->path_text, p->directory, strlen(p->directory));
    p->message[0] = 0;
    return 1;
}
static int candidate(struct picker *p, char out[WIN_PATH]) {
    struct stat st;
    if (p->path_text.data[0] != '/') {
        snprintf(p->message, sizeof p->message, "Enter an absolute path");
        return 0;
    }
    if (snprintf(out, WIN_PATH, "%s", p->path_text.data) >= WIN_PATH)
        return 0;
    if (p->save && p->extension[0] && !strrchr(strrchr(out, '/') + 1, '.')) {
        size_t len = strlen(out);
        if (snprintf(out + len, WIN_PATH - len, ".%s", p->extension) >= (int)(WIN_PATH - len))
            return 0;
    }
    if (!stat(out, &st)) {
        if (p->folder)
            return S_ISDIR(st.st_mode);
        if (S_ISDIR(st.st_mode))
            return 0;
        return S_ISREG(st.st_mode);
    }
    if (!p->save || errno != ENOENT)
        return 0;
    char parent[WIN_PATH];
    strcpy(parent, out);
    char *slash = strrchr(parent, '/');
    if (!slash || !slash[1])
        return 0;
    if (slash == parent)
        slash[1] = 0;
    else
        *slash = 0;
    return is_directory(parent);
}
static void picker_layout(struct picker *p, struct desk_canvas *c, const struct desk_theme *theme) {
    int w = c->width, h = c->height;
    desk_edit_configure(&p->path_edit, (struct desk_rect){16, 42, w - 176, 32}, theme->body, 1);
    desk_button_configure(&p->go, (struct desk_rect){w - 152, 42, 64, 32}, 1);
    desk_button_configure(&p->up, (struct desk_rect){w - 80, 42, 64, 32}, 1);
    desk_list_configure(&p->list, (struct desk_rect){16, 82, w - 32, h - 156}, 1);
    desk_button_configure(&p->accept, (struct desk_rect){w - 232, h - 58, 104, 34}, 1);
    desk_button_configure(&p->cancel, (struct desk_rect){w - 120, h - 58, 104, 34}, 1);
    desk_ui_layout_changed(&p->ui);
}
static int add_button(struct picker *p, unsigned id, struct desk_button *b, const char *label) {
    desk_button_centered(b, 1);
    return desk_ui_add(&p->ui, id, DESK_CONTROL_BUTTON, b, label);
}
static int picker_init(struct picker *p, int save, int folder, const wchar_t *extension,
                       const char *initial) {
    p->save = save;
    p->folder = folder;
    if (extension) {
        if (*extension == L'.')
            extension++;
        size_t i = 0;
        while (*extension && i + 1 < sizeof p->extension) {
            if (*extension > 127 || *extension == L'/' || *extension == L'\\')
                return 0;
            p->extension[i++] = (char)*extension++;
        }
        if (*extension)
            return 0;
    }
    desk_ui_init(&p->ui);
    desk_text_buffer_init(&p->path_text, p->path, p->undo, sizeof p->path);
    desk_edit_init(&p->path_edit, &p->path_text, 0);
    desk_list_init(&p->list);
    if (desk_ui_add(&p->ui, 1, DESK_CONTROL_EDIT, &p->path_edit, "Absolute path") ||
        desk_ui_add(&p->ui, 2, DESK_CONTROL_LIST, &p->list, "Files and folders") ||
        add_button(p, 3, &p->go, "Go") || add_button(p, 4, &p->up, "Up") ||
        add_button(p, 5, &p->accept,
                   folder ? "Choose"
                   : save ? "Save"
                          : "Open") ||
        add_button(p, 6, &p->cancel, "Cancel"))
        return 0;
    const char *home = initial ? initial : getenv("HOME");
    return picker_scan(p, home && home[0] == '/' ? home : "/");
}
static int picker_dialog(win_app *a, int save, int folder, const wchar_t *extension,
                         char out[WIN_PATH]) {
    struct picker *p = calloc(1, sizeof *p);
    int result = 0, done = 0, quit_requested = 0;
    if (!p || !picker_init(p, save, folder, extension, a->smoke ? a->prefs : NULL)) {
        free(p);
        return 0;
    }
    a->host.ui = &p->ui;
    picker_layout(p, &a->host.canvas, &a->theme);
    srvrui_sdl3_sync_text_input(&a->host);
    while (!done) {
        struct desk_canvas *c = &a->host.canvas;
        struct desk_rect full = {0, 0, c->width, c->height};
        desk_clip(c, full);
        desk_fill(c, full, a->theme.surface);
        win_label(a, c, (struct desk_rect){16, 12, c->width - 32, 24},
                  folder ? "Choose a folder"
                  : save ? "Save file"
                         : "Open file");
        win_label(a, c, (struct desk_rect){16, c->height - 52, c->width - 260, 30}, p->message);
        desk_ui_draw(c, &p->ui, &a->theme);
        srvrui_sdl3_draw_preedit(&a->host, &a->theme);
        if (srvrui_sdl3_present(&a->host))
            break;
        SDL_Event e;
        if (!SDL_WaitEvent(&e))
            break;
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)
            break;
        struct desk_action x = srvrui_sdl3_event(&a->host, &e);
        if (x.flags & SRVRUI_SDL3_QUIT) {
            quit_requested = 1;
            break;
        }
        if (x.flags & SRVRUI_SDL3_ERROR)
            break;
        if (x.flags & SRVRUI_SDL3_LAYOUT)
            picker_layout(p, &a->host.canvas, &a->theme);
        if (x.id == 2 && (x.flags & (DESK_WIDGET_CHANGED | DESK_WIDGET_ACTIVATED)) &&
            p->list.selected >= 0) {
            int i = p->list.selected;
            char selected[WIN_PATH];
            if (snprintf(selected, sizeof selected, "%s/%s", p->directory, p->names[i]) < WIN_PATH) {
                if ((x.flags & DESK_WIDGET_ACTIVATED) && p->items[i].folder)
                    picker_scan(p, selected);
                else {
                    desk_text_buffer_set(&p->path_text, selected, strlen(selected));
                    if (x.flags & DESK_WIDGET_ACTIVATED)
                        x = (struct desk_action){5, DESK_WIDGET_ACTIVATED};
                }
            }
        }
        if (x.id == 1 && (x.flags & DESK_EDIT_SUBMIT)) {
            if (is_directory(p->path_text.data) && !folder)
                x = (struct desk_action){3, DESK_WIDGET_ACTIVATED};
            else
                x = (struct desk_action){5, DESK_WIDGET_ACTIVATED};
        }
        if (x.id == 3 && (x.flags & DESK_WIDGET_ACTIVATED)) {
            char path[WIN_PATH];
            snprintf(path, sizeof path, "%s", p->path_text.data);
            picker_scan(p, path);
        } else if (x.id == 4 && (x.flags & DESK_WIDGET_ACTIVATED)) {
            char path[WIN_PATH];
            size_t len = strlen(p->directory);
            if (len + 3 < sizeof path) {
                memcpy(path, p->directory, len);
                memcpy(path + len, "/..", 4);
                picker_scan(p, path);
            }
        } else if (x.id == 6 && (x.flags & DESK_WIDGET_ACTIVATED))
            done = 1;
        else if (x.id == 5 && (x.flags & DESK_WIDGET_ACTIVATED)) {
            char path[WIN_PATH];
            if (!folder && is_directory(p->path_text.data)) {
                char dir[WIN_PATH];
                strcpy(dir, p->path_text.data);
                picker_scan(p, dir);
            } else if (!candidate(p, path))
                snprintf(p->message, sizeof p->message, "Choose a valid %s", folder ? "folder" : "file");
            else {
                struct stat st;
                if (save && !stat(path, &st)) {
                    if (win_confirm(a, "The file already exists. Replace it?", "Replace", 0) != 1)
                        continue;
                }
                strcpy(out, path);
                result = 1;
                done = 1;
            }
        }
    }
    a->host.ui = &a->ui;
    win_layout(a);
    srvrui_sdl3_sync_text_input(&a->host);
    free(p);
    if (quit_requested) {
        SDL_Event quit = {0};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    }
    return result;
}
int win_choose(win_app *a, int save, const wchar_t *filter, const wchar_t *extension,
               char out[WIN_PATH]) {
    (void)filter;
    return picker_dialog(a, save, 0, extension, out);
}
int win_folder(win_app *a, char out[WIN_PATH]) { return picker_dialog(a, 0, 1, NULL, out); }
int linux_picker_test(win_app *a) {
    struct picker *p = calloc(1, sizeof *p);
    char out[WIN_PATH];
    if (!p || !picker_init(p, 1, 0, L"txt", a->prefs) || !picker_scan(p, a->prefs)) {
        free(p);
        return 1;
    }
    desk_text_buffer_set(&p->path_text, "relative", 8);
    if (candidate(p, out)) {
        free(p);
        return 1;
    }
    char test_path[WIN_PATH];
    size_t len = strlen(a->prefs);
    if (len + sizeof "new-picker-test" > sizeof test_path) {
        free(p);
        return 1;
    }
    memcpy(test_path, a->prefs, len);
    memcpy(test_path + len, "new-picker-test", sizeof "new-picker-test");
    desk_text_buffer_set(&p->path_text, test_path, strlen(test_path));
    int ok = candidate(p, out) && strstr(out, "new-picker-test.txt") != NULL;
    free(p);
    if (!ok)
        return 1;
    SDL_Event e = {0};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = SDL_GetWindowID(a->host.window);
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    e.button.x = 30 * a->host.coordinate_scale;
    e.button.y = 55 * a->host.coordinate_scale;
    if (!SDL_PushEvent(&e))
        return 1;
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.down = false;
    if (!SDL_PushEvent(&e))
        return 1;
    e = (SDL_Event){0};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID(a->host.window);
    e.key.scancode = SDL_SCANCODE_A;
    e.key.key = SDLK_A;
    e.key.mod = SDL_KMOD_CTRL;
    e.key.down = true;
    if (!SDL_PushEvent(&e))
        return 1;
    e = (SDL_Event){0};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(a->host.window);
    e.text.text = a->prefs;
    if (!SDL_PushEvent(&e))
        return 1;
    e = (SDL_Event){0};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID(a->host.window);
    e.key.scancode = SDL_SCANCODE_RETURN;
    e.key.key = SDLK_RETURN;
    e.key.down = true;
    if (!SDL_PushEvent(&e))
        return 1;
    e.key.scancode = SDL_SCANCODE_ESCAPE;
    e.key.key = SDLK_ESCAPE;
    if (!SDL_PushEvent(&e))
        return 1;
    int chosen = win_folder(a, out);
    SDL_FlushEvent(SDL_EVENT_KEY_DOWN);
    return !chosen || strcmp(out, a->prefs) || a->host.ui != &a->ui;
}
