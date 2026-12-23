#ifndef SRVRAPPS_HOST_H
#define SRVRAPPS_HOST_H
#include <srvrui_sdl3.h>
#include <srvrui_sdl3_access.h>
#include <srvros/desk_layout.h>
#include <srvros/desk_toolbar.h>
#include <srvros/desk_form.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define WIN_PATH 4096
typedef struct win_app {
    struct srvrui_sdl3 host;
    struct srvrui_sdl3_access access;
    struct desk_ui ui;
    struct desk_theme theme;
    struct desk_menu menu;
    struct desk_toolbar tools;
    struct desk_menu_item tool_items[DESK_TOOLBAR_ITEMS];
    /* Optional commands that also belong in their own menustrip group. */
    const char *group_title;
    unsigned group_first, group_last;
    struct desk_flyout overflow;
    int swallow_release;
    int pointer_capture; /* App gesture owns presses until release or cancellation. */
    void (*overlay)(struct win_app *, struct desk_canvas *);
    /* Full-window clients place and draw their own controls below the transient menu. */
    int full_window, show_menu;
    struct desk_rect body; /* available logical content, at least 480 x 320 */
    void *data;            /* zeroed app_spec.size bytes */
    int dirty, quit, smoke, failed;
    const char *capture_dir;
    int style, accent, glass; /* 0..2 */
    char status[512];
    char prefs[WIN_PATH]; /* UTF-8 directory, trailing slash */
} win_app;
typedef struct win_spec {
    const char *title;
    size_t size;
    int (*init)(win_app *);                        /* register controls, 0 success */
    void (*layout)(win_app *);                     /* host runs desk_ui_layout_changed */
    void (*draw)(win_app *, struct desk_canvas *); /* body only; host draws desk_ui afterwards */
    void (*action)(win_app *, struct desk_action);
    int (*event)(win_app *, const SDL_Event *); /* optional, before UI. 1 consumes */
    void (*tick)(win_app *, uint64_t ms);       /* optional, SDL_GetTicks, mark dirty */
    void (*open)(win_app *, const char *path);  /* optional, UTF-8 command line and file drop */
    int (*close)(win_app *);                    /* optional, 1 permits close */
    void (*destroy)(win_app *);
    int (*test)(win_app *); /* required --smoke on normal layout; 0 success, no dialogs */
} win_spec;
extern const win_spec app_spec;
void win_layout(win_app *);
int win_tools(win_app *, const char *const *labels, unsigned count);
void win_strip_layout(win_app *);
void win_strip_draw(win_app *, struct desk_canvas *);
int win_strip_event(win_app *, const SDL_Event *);
void win_action(win_app *, struct desk_action);
#ifdef __linux__
int linux_picker_test(win_app *);
#endif
void win_status(win_app *, const char *format, ...);
void win_label(win_app *, struct desk_canvas *, struct desk_rect, const char *);
int win_button(win_app *, unsigned id, struct desk_button *,
               const char *label);          /* centered, 0 success */
int win_click(win_app *, struct desk_rect); /* smoke synthetic mouse, 0 success */
void win_motion(win_app *, int x, int y);
void win_dispatch(win_app *, const SDL_Event *);
int win_key(win_app *, SDL_Scancode, SDL_Keymod); /* smoke key down/up, 0 success */
int win_text(win_app *, const char *utf8);        /* smoke committed text, 0 success */
void win_pump(win_app *);                         /* smoke: one poll/tick/render */
int win_capture(win_app *, const char *name);
int win_capture_surface(win_app *, const char *name); /* smoke: preserve modal drawing */
int win_resize_test(win_app *, int width, int height);
int win_confirm(win_app *, const char *message, const char *action, int allow_save);
int win_choose(win_app *, int save, const wchar_t *filter, const wchar_t *default_extension,
               char path[WIN_PATH]);            /* native, 1 chosen, 0 cancel/error; output only */
int win_folder(win_app *, char path[WIN_PATH]); /* 1 chosen */
int win_wide(const char *, wchar_t *, size_t capacity);           /* 1 success */
int win_utf8(const wchar_t *, char *, size_t capacity);           /* 1 success */
int win_write(const char *path, const void *data, size_t length); /* atomic replacement, 1 success */
int win_launch(win_app *, const char *exe,
               const char *path); /* sibling basename including .exe, optional UTF-8 path; 1 success */
int win_appearance(win_app *, int style, int accent, int glass, int persist); /* 1 success */
#endif
