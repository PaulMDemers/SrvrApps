#include "host.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
static FILE *open_read(const char *path) {
#ifdef _WIN32
    wchar_t w[WIN_PATH];
    return win_wide(path, w, WIN_PATH) ? _wfopen(w, L"rb") : NULL;
#else
    return fopen(path, "rb");
#endif
}
static void remove_file(const char *path) {
#ifdef _WIN32
    wchar_t w[WIN_PATH];
    if (win_wide(path, w, WIN_PATH))
        DeleteFileW(w);
#else
    remove(path);
#endif
}
#define CAP (1024 * 1024)
typedef struct {
    struct desk_button next;
    struct desk_edit edit, search;
    struct desk_text_buffer text, query;
    char buf[CAP], undo[CAP], readbuf[CAP], output[CAP * 2 + 3], path[WIN_PATH], querybuf[256],
        queryundo[256];
    uint64_t saved;
    int focused, crlf, bom;
} state;
static int save(win_app *a, int as) {
    state *s = a->data;
    char p[WIN_PATH];
    const char *target = s->path;
    if (as || !s->path[0]) {
        if (!win_choose(a, 1, L"Text files\0*.txt\0All files\0*.*\0\0", L"txt", p))
            return 0;
        target = p;
    }
    size_t i, n = 0;
    if (s->bom) {
        s->output[n++] = (char)0xef;
        s->output[n++] = (char)0xbb;
        s->output[n++] = (char)0xbf;
    }
    for (i = 0; i < s->text.length; i++) {
        if (s->crlf && s->text.data[i] == '\n')
            s->output[n++] = '\r';
        s->output[n++] = s->text.data[i];
    }
    if (!win_write(target, s->output, n)) {
        win_status(a, "Could not save document");
        return 0;
    }
    if (target == p)
        strcpy(s->path, p);
    s->saved = s->text.revision;
    win_status(a, "Saved %s", s->path);
    return 1;
}
static int guard(win_app *a) {
    state *s = a->data;
    int r;
    if (s->saved == s->text.revision)
        return 1;
    r = win_confirm(a, "Save changes to this document?", "Discard", 1);
    return r == 1 || (r == 2 && save(a, 0));
}
static void load(win_app *a, const char *path) {
    state *s = a->data;
    FILE *f;
    size_t n, i, used, start;
    int crlf = 0, bom;
    if (strlen(path) >= sizeof(s->path)) {
        win_status(a, "Path is too long");
        return;
    }
    if (!guard(a))
        return;
    if (!(f = open_read(path))) {
        win_status(a, "Could not open document");
        return;
    }
    n = fread(s->readbuf, 1, CAP, f);
    if (ferror(f) || n >= CAP) {
        fclose(f);
        win_status(a, "Document is too large or could not be read");
        return;
    }
    fclose(f);
    bom = n >= 3 && (unsigned char)s->readbuf[0] == 0xef && (unsigned char)s->readbuf[1] == 0xbb &&
          (unsigned char)s->readbuf[2] == 0xbf;
    start = bom ? 3 : 0;
    used = 0;
    for (i = start; i < n; i++) {
        if (s->readbuf[i] == '\r' && i + 1 < n && s->readbuf[i + 1] == '\n') {
            crlf = 1;
            i++;
            s->output[used++] = '\n';
        } else
            s->output[used++] = s->readbuf[i];
    }
    if (desk_text_buffer_set(&s->text, s->output, used) < 0) {
        win_status(a, "Document must be UTF-8 text");
        return;
    }
    strcpy(s->path, path);
    s->crlf = crlf;
    s->bom = bom;
    s->saved = s->text.revision;
    desk_edit_reveal(&s->edit);
    win_status(a, "Opened %s", s->path);
    a->dirty = 1;
}
static int init(win_app *a) {
    state *s = a->data;
    desk_text_buffer_init(&s->text, s->buf, s->undo, CAP);
    desk_edit_init(&s->edit, &s->text, 1);
    s->crlf = 1;
    desk_edit_scrollbars(&s->edit, 1);
    desk_text_buffer_init(&s->query, s->querybuf, s->queryundo, sizeof(s->querybuf));
    desk_edit_init(&s->search, &s->query, 0);
    static const char *const labels[] = {"Open", "Save", "Save As"};
    if (win_tools(a, labels, 3))
        return -1;
    desk_ui_add(&a->ui, 4, DESK_CONTROL_EDIT, &s->edit, "Document");
    desk_ui_add(&a->ui, 5, DESK_CONTROL_EDIT, &s->search, "Find text");
    win_button(a, 6, &s->next, "Find next");
    s->saved = s->text.revision;
    return 0;
}
static void layout(win_app *a) {
    state *s = a->data;
    struct desk_rect b = a->body;
    desk_edit_configure(&s->search, (struct desk_rect){b.x + 56, b.y + 76, b.w - 170, 32}, a->theme.body,
                        1);
    desk_button_configure(&s->next, (struct desk_rect){b.x + b.w - 106, b.y + 76, 98, 32}, 1);
    desk_edit_configure(&s->edit, (struct desk_rect){b.x + 8, b.y + 116, b.w - 16, b.h - 124},
                        a->theme.body, 1);
    if (!s->focused) {
        desk_ui_focus(&a->ui, 4);
        s->focused = 1;
    }
}
static void draw(win_app *a, struct desk_canvas *c) {
    state *s = a->data;
    char line[WIN_PATH + 32];
    win_label(a, c, (struct desk_rect){a->body.x + 8, a->body.y + 80, 48, 24}, "Find");
    const char *name = strrchr(s->path, '\\');
    const char *forward = strrchr(s->path, '/');
    if (forward && (!name || forward > name))
        name = forward;
    name = name ? name + 1 : s->path;
    snprintf(line, sizeof(line), "%s%s", *name ? name : "Untitled",
             s->saved != s->text.revision ? "  • Unsaved" : "  • Saved");
    win_label(a, c, (struct desk_rect){a->body.x + 8, a->body.y + 46, a->body.w - 16, 24}, line);
}
static void action(win_app *a, struct desk_action x) {
    char p[WIN_PATH];
    state *s = a->data;
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    if (x.id == 1) {
        if (win_choose(a, 0, L"Text files\0*.txt\0All files\0*.*\0\0", NULL, p))
            load(a, p);
    } else if (x.id == 2)
        save(a, 0);
    else if (x.id == 3)
        save(a, 1);
    else if (x.id == 6) {
        struct desk_text_match m;
        if (desk_text_find(&s->text, s->query.data, s->query.length, s->text.caret, 0, 0, &m) == 1) {
            desk_text_buffer_select(&s->text, m.start, m.end);
            desk_edit_reveal(&s->edit);
            win_status(a, m.wrapped ? "Found (wrapped)" : "Found");
        } else
            win_status(a, "No match");
        a->dirty = 1;
    }
}
static int close_app(win_app *a) { return guard(a); }
static int event(win_app *a, const SDL_Event *e) {
    if (e->type == SDL_EVENT_KEY_DOWN && (e->key.mod & SDL_KMOD_CTRL)) {
        if (e->key.scancode == SDL_SCANCODE_S) {
            save(a, (e->key.mod & SDL_KMOD_SHIFT) != 0);
            return 1;
        }
        if (e->key.scancode == SDL_SCANCODE_O) {
            action(a, (struct desk_action){1, DESK_WIDGET_ACTIVATED});
            return 1;
        }
        if (e->key.scancode == SDL_SCANCODE_F) {
            desk_ui_focus(&a->ui, 5);
            a->dirty = 1;
            return 1;
        }
    }
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_RETURN && a->ui.focus >= 0 &&
        a->ui.controls[a->ui.focus].id == 5) {
        action(a, (struct desk_action){6, DESK_WIDGET_ACTIVATED});
        return 1;
    }
    return 0;
}
static int test(win_app *a) {
    state *s = a->data;
    char path[WIN_PATH];
    char raw[32];
    FILE *f;
    size_t n;
    if (snprintf(path, sizeof(path), "%stext-smoke.txt", a->prefs) < 0 ||
        strlen(path) >= sizeof(path) - 1)
        return 1;
    if (!win_write(path, "\xef\xbb\xbfhello\r\nworld", 15))
        return 1;
    load(a, path);
    if (s->text.length != 11 || memcmp(s->text.data, "hello\nworld", 11))
        return 1;
    if (!save(a, 0))
        return 1;
    if (!(f = open_read(path)))
        return 1;
    n = fread(raw, 1, sizeof(raw), f);
    fclose(f);
    if (n != 15 || memcmp(raw, "\xef\xbb\xbfhello\r\nworld", 15) != 0)
        return 1;
    if (win_click(a, s->edit.frame) || win_key(a, SDL_SCANCODE_A, SDL_KMOD_CTRL) ||
        win_text(a, "alpha beta alpha") || s->text.length != 16 ||
        memcmp(s->text.data, "alpha beta alpha", 16) || win_key(a, SDL_SCANCODE_S, SDL_KMOD_CTRL) ||
        s->saved != s->text.revision)
        return 1;
    f = open_read(path);
    if (!f)
        return 1;
    n = fread(raw, 1, sizeof(raw), f);
    fclose(f);
    if (n != 19 || memcmp(raw,
                          "\xef\xbb\xbf"
                          "alpha beta alpha",
                          19))
        return 1;
    if (win_click(a, a->tools.buttons[1].frame) || win_key(a, SDL_SCANCODE_F, SDL_KMOD_CTRL) ||
        a->ui.focus < 0 || a->ui.controls[a->ui.focus].id != 5 || win_text(a, "alpha") ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || s->text.anchor != 0 || s->text.caret != 5 ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || s->text.anchor != 11 || s->text.caret != 16)
        return 1;
    remove_file(path);
    return 0;
}
const win_spec app_spec = {"Text", sizeof(state), init, layout,    draw, action,
                           event,  NULL,          load, close_app, NULL, test};
