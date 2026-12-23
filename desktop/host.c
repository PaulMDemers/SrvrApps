#include "host.h"
#include <srvros/desk_dialog.h>
#include <SDL3/SDL_main.h>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void win_status(win_app *a, const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(a->status, sizeof a->status, format, args);
    va_end(args);
    a->dirty = 1;
}

void win_label(win_app *a, struct desk_canvas *c, struct desk_rect frame, const char *text) {
    desk_label_ellipsis(c, frame, a->theme.body, text, a->theme.text);
}

int win_button(win_app *a, unsigned id, struct desk_button *b, const char *label) {
    desk_button_centered(b, 1);
    return desk_ui_add(&a->ui, id, DESK_CONTROL_BUTTON, b, label);
}

int win_appearance(win_app *a, int style, int accent, int glass, int persist) {
    struct desk_theme theme;
    if (desk_theme_configure_style(&theme, style, accent, glass, 16))
        return 0;
    if (persist) {
        unsigned char values[] = {1, (unsigned char)style, (unsigned char)accent, (unsigned char)glass};
        char path[WIN_PATH];
        if (snprintf(path, sizeof path, "%sappearance.dat", a->prefs) >= WIN_PATH ||
            !win_write(path, values, sizeof values))
            return 0;
    }
    a->theme = theme;
    a->style = style;
    a->accent = accent;
    a->glass = glass;
    a->dirty = 1;
    return 1;
}

static void load_appearance(win_app *a) {
    char path[WIN_PATH];
    unsigned char data[4];
    if (snprintf(path, sizeof path, "%sappearance.dat", a->prefs) >= WIN_PATH)
        return;
    SDL_IOStream *in = SDL_IOFromFile(path, "rb");
    if (!in)
        return;
    if (SDL_ReadIO(in, data, sizeof data) == sizeof data && data[0] == 1)
        win_appearance(a, data[1], data[2], data[3], 0);
    SDL_CloseIO(in);
}

static void announce(win_app *a) {
    if (!srvrui_sdl3_access_available(&a->access))
        return;
    struct desk_semantics semantics;
    if (a->ui.active && a->ui.focus >= 0 && !desk_ui_flyout_active(&a->ui) &&
        desk_semantics_query(&a->ui.controls[a->ui.focus], &semantics))
        srvrui_sdl3_access_focus(&a->access, &semantics);
    else
        srvrui_sdl3_access_clear(&a->access);
}

void win_layout(win_app *a) {
    struct desk_canvas *c = &a->host.canvas;
    a->body = a->full_window ? (struct desk_rect){0, 0, c->width, c->height}
                             : (struct desk_rect){12, 54, c->width - 24, c->height - 96};
    app_spec.layout(a);
    win_strip_layout(a);
    desk_ui_layout_changed(&a->ui);
    if (srvrui_sdl3_sync_text_input(&a->host))
        a->failed = 1;
    a->dirty = 1;
}

static void paint(win_app *a) {
    struct desk_canvas *c = &a->host.canvas;
    struct desk_rect full = {0, 0, c->width, c->height};
    desk_clip(c, full);
    desk_fill(c, full, a->theme.surface);
    if (!a->full_window) {
        win_strip_draw(a, c);
        desk_fill(c, (struct desk_rect){0, c->height - 32, c->width, 1}, a->theme.border);
        desk_label_ellipsis(
            c,
            (struct desk_rect){14, c->height - 16 - a->theme.body->line_height / 2, c->width - 28, 24},
            a->theme.body, a->status[0] ? a->status : "Tab moves between controls", a->theme.muted);
    }
    desk_clip(c, a->body);
    if (app_spec.draw)
        app_spec.draw(a, c);
    desk_clip(c, full);
    if (!a->full_window)
        desk_ui_draw(c, &a->ui, &a->theme);
    else if (a->show_menu || a->menu.open >= 0)
        win_strip_draw(a, c);
    if (a->overlay && !desk_ui_flyout_active(&a->ui))
        a->overlay(a, c);
    srvrui_sdl3_draw_preedit(&a->host, &a->theme);
    desk_menu_popup_draw(c, &a->menu, &a->theme);
    if (srvrui_sdl3_present(&a->host))
        a->failed = 1;
    a->dirty = 0;
}

// Modal prompts use the same surface even on a desktop without a native dialog service.
// The parent can itself be a file picker. Its UI must remain intact on cancellation.
int win_confirm(win_app *a, const char *message, const char *action, int allow_save) {
    struct desk_dialog box;
    struct desk_dialog_choice choices[] = {{1, "Cancel", 1}, {2, "", 1}, {3, "Save", 1}};
    SDL_strlcpy(choices[1].label, action, sizeof choices[1].label);
    desk_dialog_init(&box);
    if (desk_dialog_open(&box, app_spec.title, message, choices, allow_save ? 3 : 2, 1, 1))
        return 0;
    struct desk_ui *parent = a->host.ui;
    struct desk_canvas *c = &a->host.canvas;
    int result = 0;
    a->host.ui = &box.ui;
    desk_dialog_configure(&box, (struct desk_rect){0, 0, c->width, c->height});
    if (srvrui_sdl3_sync_text_input(&a->host))
        a->failed = 1;
    while (!a->failed) {
        desk_dialog_draw(c, &box, &a->theme);
        SDL_Event e;
        if (srvrui_sdl3_present(&a->host) || !SDL_WaitEvent(&e)) {
            a->failed = 1;
            break;
        }
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)
            break;
        if (e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
            SDL_PushEvent(&e);
            break;
        }
        struct desk_action x = srvrui_sdl3_event(&a->host, &e);
        if (x.flags & SRVRUI_SDL3_ERROR) {
            a->failed = 1;
            break;
        }
        if (x.flags & SRVRUI_SDL3_QUIT)
            break;
        if ((x.flags & DESK_WIDGET_ACTIVATED) && x.id) {
            result = (int)x.id - 1;
            break;
        }
    }
    a->host.ui = parent;
    if (srvrui_sdl3_sync_text_input(&a->host))
        a->failed = 1;
    a->dirty = 1;
    return result;
}

void win_dispatch(win_app *a, const SDL_Event *e) {
    int focus = a->ui.focus;
    if (e->type == SDL_EVENT_WINDOW_FOCUS_GAINED)
        load_appearance(a);
    if (!a->pointer_capture && win_strip_event(a, e))
        return;
    if (e->type == SDL_EVENT_DROP_FILE && app_spec.open && e->drop.data) {
        app_spec.open(a, e->drop.data);
        a->dirty = 1;
        if (srvrui_sdl3_sync_text_input(&a->host))
            a->failed = 1;
        return;
    }
    if (!desk_ui_flyout_active(&a->ui) && app_spec.event && app_spec.event(a, e)) {
        if (focus != a->ui.focus) {
            if (srvrui_sdl3_sync_text_input(&a->host))
                a->failed = 1;
            announce(a);
        }
        return;
    }
    struct desk_action x = srvrui_sdl3_event(&a->host, e);
    if (x.flags & SRVRUI_SDL3_ERROR) {
        a->failed = 1;
        return;
    }
    if (x.flags & SRVRUI_SDL3_QUIT) {
        if (!app_spec.close || app_spec.close(a))
            a->quit = 1;
        return;
    }
    if (x.flags & SRVRUI_SDL3_LAYOUT) {
        float s = a->host.coordinate_scale;
        SDL_SetWindowMinimumSize(a->host.window, (int)SDL_ceilf(504 * s), (int)SDL_ceilf(416 * s));
        win_layout(a);
    }
    if (x.flags)
        a->dirty = 1;
    if (x.id) {
        win_action(a, x);
        if (srvrui_sdl3_sync_text_input(&a->host))
            a->failed = 1;
    }
    if (focus != a->ui.focus || e->type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
        e->type == SDL_EVENT_WINDOW_FOCUS_LOST ||
        ((x.flags & DESK_WIDGET_CHANGED) && focus >= 0 &&
         a->ui.controls[focus].kind != DESK_CONTROL_EDIT))
        announce(a);
}

void win_pump(win_app *a) {
    SDL_Event e;
    while (!a->failed && !a->quit && SDL_PollEvent(&e))
        win_dispatch(a, &e);
    if (a->failed || a->quit)
        return;
    if (app_spec.tick)
        app_spec.tick(a, SDL_GetTicks());
    if (a->dirty)
        paint(a);
}

void win_motion(win_app *a, int x, int y) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = SDL_GetWindowID(a->host.window);
    e.motion.x = x * a->host.coordinate_scale;
    e.motion.y = y * a->host.coordinate_scale;
    win_dispatch(a, &e);
}

int win_click(win_app *a, struct desk_rect frame) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = SDL_GetWindowID(a->host.window);
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    e.button.x = (frame.x + frame.w / 2) * a->host.coordinate_scale;
    e.button.y = (frame.y + frame.h / 2) * a->host.coordinate_scale;
    e.button.timestamp = SDL_GetTicksNS();
    win_dispatch(a, &e);
    e.button.down = false;
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    win_dispatch(a, &e);
    return a->failed;
}

int win_key(win_app *a, SDL_Scancode scan, SDL_Keymod mod) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID(a->host.window);
    e.key.scancode = scan;
    e.key.key = SDL_GetKeyFromScancode(scan, mod, true);
    e.key.mod = mod;
    e.key.down = true;
    win_dispatch(a, &e);
    e.key.down = false;
    e.type = SDL_EVENT_KEY_UP;
    win_dispatch(a, &e);
    return a->failed;
}

int win_text(win_app *a, const char *text) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(a->host.window);
    e.text.text = text;
    win_dispatch(a, &e);
    return a->failed;
}

// Exercise the actual frames used to route input, including disabled controls.
static int check_layout(win_app *a) {
    struct desk_rect frames[DESK_UI_MAX_CONTROLS] = {0};
    for (unsigned i = 0; i < a->ui.count; i++) {
        const struct desk_control *item = &a->ui.controls[i];
        struct desk_rect r;
        switch (item->kind) {
        case DESK_CONTROL_BUTTON:
            r = ((struct desk_button *)item->state)->frame;
            break;
        case DESK_CONTROL_EDIT:
            r = ((struct desk_edit *)item->state)->frame;
            break;
        case DESK_CONTROL_LIST:
            r = ((struct desk_list *)item->state)->frame;
            break;
        case DESK_CONTROL_COLLECTION:
            r = ((struct desk_collection_view *)item->state)->frame;
            break;
        case DESK_CONTROL_TABS:
            r = ((struct desk_tabs *)item->state)->frame;
            break;
        case DESK_CONTROL_IMAGE:
            r = ((struct desk_image *)item->state)->frame;
            break;
        case DESK_CONTROL_PAINT:
            r = ((struct desk_paint *)item->state)->view.frame;
            break;
        case DESK_CONTROL_DOCUMENT:
            r = ((struct desk_document *)item->state)->frame;
            break;
        default:
            continue;
        }
        if (!r.w && !r.h)
            continue;
        struct desk_rect fit = desk_intersect(a->body, r);
        if (r.w <= 0 || r.h <= 0 || fit.w != r.w || fit.h != r.h ||
            (item->kind == DESK_CONTROL_BUTTON && item->label &&
             desk_text_width(a->theme.body, item->label) > r.w - 8)) {
            fprintf(stderr, "%s: clipped control %u (%s) at %d,%d %dx%d\n", app_spec.title, item->id,
                    item->label ? item->label : "", r.x, r.y, r.w, r.h);
            return 1;
        }
        for (unsigned j = 0; j < i; j++) {
            // The floating toolbar intentionally covers the full-window image.
            if (a->full_window && a->ui.controls[j].kind == DESK_CONTROL_IMAGE &&
                item->kind == DESK_CONTROL_BUTTON)
                continue;
            struct desk_rect overlap = desk_intersect(frames[j], r);
            if (overlap.w && overlap.h) {
                fprintf(stderr, "%s: controls %u and %u overlap\n", app_spec.title, item->id,
                        a->ui.controls[j].id);
                return 1;
            }
        }
        frames[i] = r;
    }
    return 0;
}

static int capture(win_app *a, const char *folder, const char *name) {
    if (check_layout(a))
        return 1;
    char path[WIN_PATH];
    if (snprintf(path, sizeof path, "%s/%s.bmp", folder, name) >= WIN_PATH)
        return 1;
    struct desk_canvas *c = &a->host.canvas;
    SDL_Surface *s = SDL_CreateSurfaceFrom(desk_canvas_pixel_width(c), desk_canvas_pixel_height(c),
                                           SDL_PIXELFORMAT_XRGB8888, c->pixels, c->stride * 4);
    if (!s)
        return 1;
    int ok = SDL_SaveBMP(s, path);
    SDL_DestroySurface(s);
    return !ok;
}

int win_capture_surface(win_app *a, const char *name) {
    return !a->capture_dir || a->failed || capture(a, a->capture_dir, name);
}

int win_capture(win_app *a, const char *name) {
    if (!a->capture_dir)
        return 1;
    paint(a);
    return win_capture_surface(a, name);
}

int win_resize_test(win_app *a, int width, int height) {
    float scale = a->host.coordinate_scale;
    if (!SDL_SetWindowSize(a->host.window, (int)SDL_ceilf(width * scale),
                           (int)SDL_ceilf(height * scale)))
        return 1;
    SDL_SyncWindow(a->host.window);
    SDL_Event resized;
    SDL_zero(resized);
    resized.type = SDL_EVENT_WINDOW_RESIZED;
    resized.window.windowID = SDL_GetWindowID(a->host.window);
    win_dispatch(a, &resized);
    win_pump(a);
    return a->failed || a->quit || check_layout(a);
}

static int smoke(win_app *a, const char *folder) {
    a->capture_dir = folder;
    if (capture(a, folder, "initial"))
        return 1;
    struct desk_rect normal = a->body;
    static const int widths[] = {480, 576, 680, 960};
    for (unsigned i = 0; i < SDL_arraysize(widths); i++) {
        a->body.w = widths[i];
        a->body.h = 320;
        app_spec.layout(a);
        win_strip_layout(a);
        if (check_layout(a))
            return 1;
    }
    a->body = normal;
    win_layout(a);
    if (win_key(a, SDL_SCANCODE_F10, 0) || a->menu.open != 0 || win_key(a, SDL_SCANCODE_RIGHT, 0) ||
        a->menu.open != 1)
        return 1;
    paint(a);
    if (capture(a, folder, "menu") || win_key(a, SDL_SCANCODE_ESCAPE, 0) || a->menu.open >= 0)
        return 1;
    if (win_click(a, desk_menu_heading(&a->menu, 0)) || a->menu.open != 0 ||
        win_click(a, (struct desk_rect){0, 48, 4, 4}) || a->menu.open >= 0)
        return 1;
#ifdef __linux__
    if (!strcmp(app_spec.title, "Help") && linux_picker_test(a))
        return 1;
#endif
    // A pointer activation and a keyboard activation should share command routing.
    unsigned view = a->menu.groups - 2;
    if (win_click(a, desk_menu_heading(&a->menu, view)) || a->menu.open != (int)view ||
        win_click(a, desk_menu_row(&a->menu, a->menu.headings[view] + 1)) || a->style != 0 ||
        win_key(a, SDL_SCANCODE_F10, 0) || win_key(a, SDL_SCANCODE_LEFT, 0) ||
        win_key(a, SDL_SCANCODE_LEFT, 0) || win_key(a, SDL_SCANCODE_DOWN, 0) ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || a->style != 1 || a->menu.open >= 0)
        return 1;
    if (app_spec.close) {
        SDL_Event cancel;
        SDL_zero(cancel);
        cancel.type = SDL_EVENT_KEY_DOWN;
        cancel.key.windowID = SDL_GetWindowID(a->host.window);
        cancel.key.down = 1;
        cancel.key.scancode = SDL_SCANCODE_ESCAPE;
        if (!SDL_PushEvent(&cancel) || win_confirm(a, "Confirm action?", "Discard", 1) ||
            a->host.ui != &a->ui)
            return 1;
    }
    int result = app_spec.test(a);
    win_pump(a);
    if (result || a->failed || a->quit) {
        fprintf(stderr, "%s interaction check failed (%d), status %s\n", app_spec.title, result,
                a->status);
        capture(a, folder, "failure");
        return 1;
    }
    if (win_resize_test(a, 504, 416))
        return 1;
    int w = a->full_window ? 504 : 480, h = a->full_window ? 416 : 320;
    if (a->failed || a->body.w < w || a->body.h < h || a->body.w > w + 2 || a->body.h > h + 2 ||
        capture(a, folder, "compact"))
        return 1;
    if (a->tools.overflow_count) {
        if (win_click(a, a->tools.more.frame) || !desk_ui_flyout_active(&a->ui) ||
            win_capture(a, "overflow") || win_key(a, SDL_SCANCODE_ESCAPE, 0) ||
            desk_ui_flyout_active(&a->ui))
            return 1;
    }
    return 0;
}

static int preferences(win_app *a, const char *folder) {
    if (folder) {
        if (!SDL_CreateDirectory(folder))
            return 0;
#ifdef _WIN32
        wchar_t dir[WIN_PATH];
        if (snprintf(a->prefs, sizeof a->prefs, "%s/run-%lu-%llu/", folder, GetCurrentProcessId(),
                     GetTickCount64()) >= WIN_PATH ||
            !win_wide(a->prefs, dir, WIN_PATH))
            return 0;
        return CreateDirectoryW(dir, NULL) != 0;
#else
        if (snprintf(a->prefs, sizeof a->prefs, "%s/run-XXXXXX", folder) >= WIN_PATH - 1 ||
            !mkdtemp(a->prefs))
            return 0;
        strcat(a->prefs, "/");
        return 1;
#endif
    }
    char *prefs = SDL_GetPrefPath("SrvrUI", "SrvrApps");
    if (!prefs)
        return 0;
    int ok = SDL_strlcpy(a->prefs, prefs, sizeof a->prefs) < sizeof a->prefs;
    SDL_free(prefs);
    return ok;
}

int main(int argc, char **argv) {
    win_app a = {0};
    const char *folder = NULL, *file = NULL;
    unsigned density = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--smoke") && i + 1 < argc)
            folder = argv[++i];
        else if (!strcmp(argv[i], "--density") && i + 1 < argc) {
            const char *arg = argv[++i];
            if (strcmp(arg, "1") && strcmp(arg, "2"))
                return 2;
            density = (unsigned)(arg[0] - '0');
        } else if (!file && argv[i][0] != '-')
            file = argv[i];
        else
            return 2;
    }
    if (folder && file)
        return 2;
    a.smoke = folder != NULL;
#ifdef _WIN32
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
#endif
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    // The close request already runs the document's save/discard guard.
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    int result = 1, started = 0;
    SDL_Window *window = NULL;
    if (!SDL_Init(SDL_INIT_VIDEO) || !preferences(&a, folder))
        goto cleanup;
    win_appearance(&a, DESK_THEME_AERO, 0, 1, 0);
    load_appearance(&a);
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0)
        scale = 1;
    window = SDL_CreateWindow(app_spec.title, (int)SDL_ceilf(840 * scale), (int)SDL_ceilf(596 * scale),
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    desk_ui_init(&a.ui);
    desk_menu_init(&a.menu);
    desk_flyout_init(&a.overflow);
    desk_ui_set_flyout(&a.ui, &a.overflow);
    if (!window || srvrui_sdl3_init(&a.host, window, &a.ui))
        goto cleanup;
    scale = a.host.coordinate_scale;
    SDL_SetWindowMinimumSize(window, (int)SDL_ceilf(504 * scale), (int)SDL_ceilf(416 * scale));
    if (!density)
        density = scale > 1 ? 2 : 1;
    if (srvrui_sdl3_set_density(&a.host, density))
        goto cleanup;
    if (!folder)
        srvrui_sdl3_access_window(&a.access, window);
    a.data = calloc(1, app_spec.size);
    if (!a.data)
        goto cleanup;
    started = 1;
    if (app_spec.init(&a))
        goto cleanup;
    win_layout(&a);
    if (file && app_spec.open)
        app_spec.open(&a, file);
    if (!folder && !SDL_ShowWindow(window))
        goto cleanup;
    win_pump(&a);
    if (a.failed)
        goto cleanup;
    if (folder)
        result = smoke(&a, folder);
    else {
        while (!a.quit && !a.failed) {
            SDL_Event e;
            if (SDL_WaitEventTimeout(&e, app_spec.tick ? 25 : 250))
                win_dispatch(&a, &e);
            win_pump(&a);
        }
        result = a.failed;
    }
cleanup:
    if (result) {
        const char *error = a.status[0] ? a.status : SDL_GetError();
        fprintf(stderr, "%s failed: %s\n", app_spec.title, error);
        if (!folder)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, app_spec.title, error, window);
    }
    if (started && app_spec.destroy)
        app_spec.destroy(&a);
    srvrui_sdl3_access_destroy(&a.access);
    srvrui_sdl3_destroy(&a.host);
    free(a.data);
    SDL_DestroyWindow(window);
    SDL_Quit();
#ifdef _WIN32
    if (SUCCEEDED(com))
        CoUninitialize();
#endif
    return result;
}
