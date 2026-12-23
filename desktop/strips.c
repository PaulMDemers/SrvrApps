#include "host.h"
#include <stdio.h>
#include <string.h>

/* The strip uses the same command IDs as the app controls. Keep host commands
 * outside that namespace, including the synthetic More button. */
enum { MORE = 0x10000, CLOSE, STYLE, LAUNCH = STYLE + 3 };
static const char *const apps[] = {"Calculator", "Clock",    "Files",    "Find",     "Help",
                                   "Network",    "Preview",  "Profiles", "Settings", "Sketch",
                                   "System",     "Terminal", "Text"};

int win_tools(win_app *a, const char *const *labels, unsigned count) {
    if (count > DESK_TOOLBAR_ITEMS)
        return -1;
    for (unsigned i = 0; i < count; i++) {
        a->tool_items[i].id = i + 1;
        SDL_strlcpy(a->tool_items[i].label, labels[i], sizeof a->tool_items[i].label);
    }
    return desk_toolbar_init(&a->tools, &a->ui, a->tool_items, count, MORE);
}

static void add(struct desk_menu_item *items, unsigned *n, unsigned command, unsigned flags,
                const char *label) {
    struct desk_menu_item *p = &items[(*n)++];
    p->id = command;
    p->flags = flags;
    SDL_strlcpy(p->label, label, sizeof p->label);
}

static int file_command(const char *s) {
    return !strcmp(s, "Open") || !strcmp(s, "Save") || !strcmp(s, "Save As") || !strcmp(s, "Import") ||
           !strcmp(s, "Export") || !strcmp(s, "Export PNG") || !strcmp(s, "Folder") || !strcmp(s, "New");
}

static void menu_model(win_app *a) {
    struct desk_menu_item items[DESK_MENU_ITEMS] = {0};
    unsigned n = 0;
    const char *const headings[] = {"File", "Actions", a->group_title};
    for (int pass = 0; pass < (a->group_title ? 3 : 2); pass++) {
        unsigned heading = n;
        add(items, &n, 0, DESK_MENU_HEADING, headings[pass]);
        for (unsigned i = 0; i < a->ui.count; i++) {
            const struct desk_control *c = &a->ui.controls[i];
            if (c->kind != DESK_CONTROL_BUTTON || c->id >= MORE || !c->label || !*c->label)
                continue;
            int grouped = a->group_title && c->id >= a->group_first && c->id <= a->group_last;
            if (pass != (grouped ? 2 : file_command(c->label) ? 0 : 1))
                continue;
            const struct desk_button *button = c->state;
            unsigned flags;
            if (c->id <= a->tools.count)
                flags = a->tool_items[c->id - 1].flags;
            else {
                if (!button->frame.w || !button->frame.h)
                    continue;
                // Numeric and operator keys are already on the calculator keypad.
                if (!strcmp(app_spec.title, "Calculator") && !c->label[1])
                    continue;
                flags = button->enabled ? 0 : DESK_MENU_DISABLED;
            }
            add(items, &n, c->id, flags, c->label);
            if (c->id <= a->tools.count)
                SDL_strlcpy(items[n - 1].shortcut, a->tool_items[c->id - 1].shortcut,
                            sizeof items[n - 1].shortcut);
        }
        if (!pass) {
            if (n > heading + 1)
                add(items, &n, 0, DESK_MENU_SEPARATOR, "");
            add(items, &n, CLOSE, 0, "Close");
        } else if (n == heading + 1)
            n = heading;
    }
    static const char *const styles[] = {"Silver", "Aero", "Aqua"};
    add(items, &n, 0, DESK_MENU_HEADING, "View");
    for (unsigned i = 0; i < 3; i++)
        add(items, &n, STYLE + i, (int)i == a->style ? DESK_MENU_CHECKED : 0, styles[i]);
    add(items, &n, 0, DESK_MENU_HEADING, "Apps");
    for (unsigned i = 0; i < SDL_arraysize(apps); i++)
        add(items, &n, LAUNCH + i, 0, apps[i]);
    if (desk_menu_replace(&a->menu, items, n))
        a->failed = 1;
}

void win_strip_layout(win_app *a) {
    struct desk_canvas *c = &a->host.canvas;
    desk_flyout_cancel(&a->overflow);
    if (a->tools.count && !a->full_window &&
        desk_toolbar_layout(&a->tools,
                            (struct desk_rect){a->body.x + 6, a->body.y + 4, a->body.w - 12, 32},
                            a->theme.body, 5))
        a->failed = 1;
    desk_menu_configure(&a->menu, NULL, 0, (struct desk_rect){4, 4, c->width - 8, 34},
                        (struct desk_rect){0, 0, c->width, c->height}, a->theme.body);
    menu_model(a);
}

void win_strip_draw(win_app *a, struct desk_canvas *c) {
    desk_theme_gradient(c, (struct desk_rect){0, 0, c->width, 42}, a->theme.chrome_top,
                        a->theme.chrome_bottom);
    desk_fill(c, (struct desk_rect){0, 42, c->width, 1}, a->theme.chrome_border);
    if (a->menu.open >= 0)
        menu_model(a);
    desk_menu_bar_draw(c, &a->menu, &a->theme);
    struct desk_rect last = desk_menu_heading(&a->menu, a->menu.groups - 1);
    int x = c->width - 16 - desk_text_width(a->theme.heading, app_spec.title);
    if (x < last.x + last.w + 8)
        x = last.x + last.w + 8;
    desk_label_ellipsis(
        c, (struct desk_rect){x, (42 - a->theme.heading->line_height) / 2, c->width - x - 12, 30},
        a->theme.heading, app_spec.title, a->theme.text);
}

void win_action(win_app *a, struct desk_action x) {
    if (x.id < MORE) {
        if (app_spec.action)
            app_spec.action(a, x);
        return;
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    a->dirty = 1;
    if (x.id == MORE) {
        struct desk_rect r = a->tools.more.frame;
        desk_flyout_open(&a->overflow, a->tools.overflow, a->tools.overflow_count, NULL, 0, r.x,
                         r.y + r.h, a->menu.bounds, a->theme.body, 1);
    } else if (x.id == CLOSE) {
        if (!app_spec.close || app_spec.close(a))
            a->quit = 1;
    } else if (x.id >= STYLE && x.id < LAUNCH) {
        if (!win_appearance(a, (int)(x.id - STYLE), a->accent, a->glass, 1))
            win_status(a, "Could not save appearance");
    } else if (x.id >= LAUNCH && x.id - LAUNCH < SDL_arraysize(apps)) {
        char exe[64];
        snprintf(exe, sizeof exe, "%s.exe", apps[x.id - LAUNCH]);
        if (!win_launch(a, exe, NULL))
            win_status(a, "Could not start %s", apps[x.id - LAUNCH]);
    }
}

int win_strip_event(win_app *a, const SDL_Event *e) {
    struct desk_menu *m = &a->menu;
    int opened = m->open >= 0;
    if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_RESIZED ||
        e->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
        desk_menu_cancel(m);
        a->swallow_release = 0;
        return 0;
    }
    if (desk_ui_captured(&a->ui) || desk_ui_flyout_active(&a->ui))
        return 0;
    struct desk_menu_result r = {0};
    if (e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_KEY_UP) {
        if (!opened && e->key.scancode != SDL_SCANCODE_F10)
            return 0;
        if (!opened)
            menu_model(a);
        struct srv_key_event k = {.usage = e->key.scancode,
                                  .flags = e->key.down ? SRV_KEY_DOWN_EVENT : 0,
                                  .codepoint = e->key.key < 128 ? e->key.key : 0};
        r = desk_menu_key(m, &k);
    } else if (e->type == SDL_EVENT_MOUSE_MOTION || e->type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
               e->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        int motion = e->type == SDL_EVENT_MOUSE_MOTION;
        if (!motion && e->button.button != SDL_BUTTON_LEFT)
            return opened;
        if (a->swallow_release) {
            if (e->type == SDL_EVENT_MOUSE_BUTTON_UP)
                a->swallow_release = 0;
            return 1;
        }
        struct desk_widget_event p = {
            DESK_WIDGET_POINTER, (int)((motion ? e->motion.x : e->button.x) / a->host.coordinate_scale),
            (int)((motion ? e->motion.y : e->button.y) / a->host.coordinate_scale),
            motion ? !!(e->motion.state & SDL_BUTTON_LMASK) : e->button.down,
            e->type == SDL_EVENT_MOUSE_BUTTON_DOWN};
        if (!opened &&
            ((a->full_window && !a->show_menu) || !p.pressed || !desk_widget_contains(m->bar, p.x, p.y)))
            return 0;
        if (!opened)
            menu_model(a);
        r = desk_menu_pointer(m, p);
        if (r.consumed && p.pressed && m->open < 0)
            a->swallow_release = 1;
    } else if (opened && e->type == SDL_EVENT_MOUSE_WHEEL) {
        r = desk_menu_scroll(m, (int)(-e->wheel.y * 32));
    } else {
        return opened && (e->type == SDL_EVENT_TEXT_INPUT || e->type == SDL_EVENT_TEXT_EDITING ||
                          e->type == SDL_EVENT_DROP_FILE);
    }
    if (r.redraw)
        a->dirty = 1;
    if (r.action) {
        win_action(a, (struct desk_action){r.action, DESK_WIDGET_ACTIVATED});
        if (srvrui_sdl3_sync_text_input(&a->host))
            a->failed = 1;
        a->dirty = 1;
    }
    return r.consumed;
}
