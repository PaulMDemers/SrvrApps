#include "host.h"
#include <stdio.h>

struct state {
    struct desk_tabs groups[3];
};

static const char *const labels[] = {"Style", "Accent", "Glass"};
static const struct desk_tab options[][3] = {{{1, "Silver", 0}, {2, "Aero", 0}, {3, "Aqua", 0}},
                                             {{1, "Blue", 0}, {2, "Graphite", 0}, {3, "Teal", 0}},
                                             {{1, "Solid", 0}, {2, "Subtle", 0}, {3, "Clear", 0}}};

static void sync_choices(win_app *a) {
    struct state *s = a->data;
    desk_tabs_select(&s->groups[0], a->style + 1);
    desk_tabs_select(&s->groups[1], a->accent + 1);
    desk_tabs_select(&s->groups[2], a->glass + 1);
}

static int init(win_app *a) {
    struct state *s = a->data;
    for (unsigned i = 0; i < 3; i++) {
        desk_tabs_init(&s->groups[i]);
        if (desk_tabs_items(&s->groups[i], options[i], 3) ||
            desk_ui_add(&a->ui, i + 1, DESK_CONTROL_TABS, &s->groups[i], labels[i]))
            return -1;
    }
    sync_choices(a);
    win_status(a, "Other apps update when they regain focus.");
    return 0;
}
static void layout(win_app *a) {
    struct state *s = a->data;
    struct desk_rect r = desk_widget_inset(a->body, 10);
    int step = r.h > 365 ? 56 : 44;
    for (int i = 0; i < 3; i++)
        desk_tabs_configure(&s->groups[i],
                            (struct desk_rect){r.x + 86, r.y + 42 + i * step, r.w - 86, step - 10}, 1);
}
static void draw(win_app *a, struct desk_canvas *c) {
    struct state *s = a->data;
    sync_choices(a);
    struct desk_rect r = desk_widget_inset(a->body, 10);
    desk_text(c, a->theme.heading, r.x, r.y, "Appearance", a->theme.text);
    for (int i = 0; i < 3; i++) {
        struct desk_rect tab = s->groups[i].frame;
        desk_text(c, a->theme.body, r.x, tab.y + (tab.h - a->theme.body->line_height) / 2, labels[i],
                  a->theme.text);
    }
    int top = s->groups[2].frame.y + s->groups[2].frame.h + 20;
    struct desk_rect panel = {r.x, top, r.w, r.y + r.h - top};
    if (panel.h > 160)
        panel.h = 160;
    desk_theme_field_draw(c, panel, &a->theme, 0);
    struct desk_rect bar = {r.x + 1, top + 1, r.w - 2, 36};
    desk_theme_gradient(c, bar, a->theme.chrome_top, a->theme.chrome_bottom);
    desk_text(c, a->theme.body, r.x + 14, top + 9, "Window preview", a->theme.text);
    struct desk_rect selection = {r.x + 12, top + 38 + (panel.h - 38 - 34) / 2, r.w - 24, 34};
    desk_theme_selection(c, selection, &a->theme);
    desk_fill(c, (struct desk_rect){selection.x + 9, selection.y + 9, 16, 16}, a->theme.accent);
    char caption[128];
    snprintf(caption, sizeof caption, "%s   /   %s   /   %s", options[0][a->style].label,
             options[1][a->accent].label, options[2][a->glass].label);
    desk_text(c, a->theme.body, selection.x + 35, selection.y + 7, caption, a->theme.text);
}
static void action(win_app *a, struct desk_action x) {
    struct state *s = a->data;
    if (!(x.flags & DESK_WIDGET_CHANGED) || x.id < 1 || x.id > 3)
        return;
    if (!win_appearance(a, s->groups[0].selected, s->groups[1].selected, s->groups[2].selected, 1)) {
        sync_choices(a);
        win_status(a, "Could not save appearance settings");
    }
}
static int test(win_app *a) {
    struct state *s = a->data;
    if (win_click(a, desk_tabs_item_rect(&s->groups[1], 2)) || a->accent != 2)
        return 1;
    if (!win_appearance(a, 1, 1, 2, 1) || !win_appearance(a, 0, 0, 0, 0))
        return 1;
    SDL_Event e = {0};
    e.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    e.window.windowID = SDL_GetWindowID(a->host.window);
    if (!SDL_PushEvent(&e))
        return 1;
    win_pump(a);
    return a->failed || a->style != 1 || a->accent != 1 || a->glass != 2 || s->groups[0].selected != 1 ||
           s->groups[1].selected != 1 || s->groups[2].selected != 2;
}
const win_spec app_spec = {.title = "Settings",
                           .size = sizeof(struct state),
                           .init = init,
                           .layout = layout,
                           .draw = draw,
                           .action = action,
                           .test = test};
