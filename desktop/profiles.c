#include "host.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
typedef struct {
    struct desk_button style, accent, glass, import_btn, export_btn, local_save, local_load;
    struct desk_edit name;
    struct desk_text_buffer name_text;
    char namebuf[64], nameundo[64];
    char style_label[32], accent_label[32], glass_label[32];
} state;
static int init(win_app *a) {
    state *s = a->data;
    win_button(a, 1, &s->style, "Style");
    win_button(a, 2, &s->accent, "Accent");
    win_button(a, 3, &s->glass, "Glass");
    win_button(a, 4, &s->import_btn, "Import");
    win_button(a, 5, &s->export_btn, "Export");
    win_button(a, 6, &s->local_save, "Save named");
    win_button(a, 7, &s->local_load, "Load named");
    desk_text_buffer_init(&s->name_text, s->namebuf, s->nameundo, sizeof(s->namebuf));
    desk_text_buffer_set(&s->name_text, "Default", 7);
    desk_edit_init(&s->name, &s->name_text, 0);
    desk_ui_add(&a->ui, 8, DESK_CONTROL_EDIT, &s->name, "Profile name");
    return 0;
}
static void layout(win_app *a) {
    state *s = a->data;
    struct desk_rect b = a->body;
    int width = b.w - 24;
    int col = (width - 16) / 3;
    int x1 = b.x + 12, x2 = x1 + col + 8, x3 = x2 + col + 8;
    int last = b.x + b.w - 12 - x3;
    desk_button_configure(&s->style, (struct desk_rect){x1, b.y + 38, col, 32}, 1);
    desk_button_configure(&s->accent, (struct desk_rect){x2, b.y + 38, col, 32}, 1);
    desk_button_configure(&s->glass, (struct desk_rect){x3, b.y + 38, last, 32}, 1);
    desk_button_configure(&s->import_btn, (struct desk_rect){x1, b.y + 112, col, 32}, 1);
    desk_button_configure(&s->export_btn, (struct desk_rect){x2, b.y + 112, col, 32}, 1);
    if (b.w >= 680) {
        desk_edit_configure(&s->name, (struct desk_rect){x1 + 56, b.y + 186, col - 56, 32},
                            a->theme.body, 1);
        desk_button_configure(&s->local_save, (struct desk_rect){x2, b.y + 186, col, 32}, 1);
        desk_button_configure(&s->local_load, (struct desk_rect){x3, b.y + 186, last, 32}, 1);
    } else {
        desk_edit_configure(&s->name, (struct desk_rect){x1 + 56, b.y + 186, width - 56, 32},
                            a->theme.body, 1);
        desk_button_configure(&s->local_save, (struct desk_rect){x1, b.y + 226, col, 32}, 1);
        desk_button_configure(&s->local_load, (struct desk_rect){x2, b.y + 226, col, 32}, 1);
    }
}
static void heading(win_app *a, struct desk_canvas *c, int y, const char *text) {
    struct desk_rect b = a->body;
    desk_label_ellipsis(c, (struct desk_rect){b.x + 12, b.y + y, b.w - 24, 24}, a->theme.heading, text,
                        a->theme.text);
}
static void draw(win_app *a, struct desk_canvas *c) {
    state *s = a->data;
    struct desk_rect b = a->body;
    const char *styles[] = {"Silver", "Aero", "Aqua"};
    const char *accents[] = {"Blue", "Graphite", "Teal"};
    const char *glass[] = {"Solid", "Subtle", "Clear"};
    snprintf(s->style_label, sizeof(s->style_label), "Style: %s", styles[a->style]);
    snprintf(s->accent_label, sizeof(s->accent_label), "Accent: %s", accents[a->accent]);
    snprintf(s->glass_label, sizeof(s->glass_label), "Glass: %s", glass[a->glass]);
    a->ui.controls[0].label = s->style_label;
    a->ui.controls[1].label = s->accent_label;
    a->ui.controls[2].label = s->glass_label;
    heading(a, c, 8, "Appearance");
    heading(a, c, 82, "Profile file");
    heading(a, c, 156, "Named profiles");
    win_label(a, c, (struct desk_rect){b.x + 12, b.y + 190, 56, 24}, "Name");
}
static int write_profile(win_app *a, const char *path) {
    char data[80];
    int n =
        snprintf(data, sizeof(data), "SrvrApps profile 1\n%d %d %d\n", a->style, a->accent, a->glass);
    return n > 0 && (size_t)n < sizeof(data) && win_write(path, data, (size_t)n);
}
static int read_profile(win_app *a, const char *path) {
    FILE *f;
#ifdef _WIN32
    wchar_t w[WIN_PATH];
#endif
    char line[80];
    int st, ac, gl;
#ifdef _WIN32
    f = win_wide(path, w, WIN_PATH) ? _wfopen(w, L"rb") : NULL;
#else
    f = fopen(path, "rb");
#endif
    if (!f)
        return 0;
    if (!fgets(line, sizeof(line), f) || strcmp(line, "SrvrApps profile 1\n") ||
        fscanf(f, "%d %d %d", &st, &ac, &gl) != 3 || st < 0 || st > 2 || ac < 0 || ac > 2 || gl < 0 ||
        gl > 2) {
        fclose(f);
        return 0;
    }
    fclose(f);
    return win_appearance(a, st, ac, gl, 1);
}
static int local_path(win_app *a, char path[WIN_PATH]) {
    state *s = a->data;
    const char *p = s->name_text.data;
    int n;
    if (!*p)
        return 0;
    for (; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
              *p == '-' || *p == '_'))
            return 0;
    n = snprintf(path, WIN_PATH, "%sprofile-%s.srvrprofile", a->prefs, s->name_text.data);
    return n > 0 && n < WIN_PATH;
}
static void action(win_app *a, struct desk_action x) {
    char p[WIN_PATH];
    int ok;
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    if (x.id <= 3) {
        int st = a->style, ac = a->accent, gl = a->glass;
        if (x.id == 1)
            st = (st + 1) % 3;
        if (x.id == 2)
            ac = (ac + 1) % 3;
        if (x.id == 3)
            gl = (gl + 1) % 3;
        if (!win_appearance(a, st, ac, gl, 1))
            win_status(a, "Could not save appearance settings");
        a->dirty = 1;
    } else if (x.id == 4 || x.id == 5 || x.id == 6 || x.id == 7) {
        if (x.id <= 5) {
            if (!win_choose(a, x.id == 5, L"SrvrApps profiles\0*.srvrprofile\0All files\0*.*\0\0",
                            L"srvrprofile", p))
                return;
        } else if (!local_path(a, p)) {
            win_status(a, "Use letters, digits, hyphen or underscore in the profile name");
            return;
        }
        ok = (x.id == 4 || x.id == 7) ? read_profile(a, p) : write_profile(a, p);
        win_status(a, ok ? ((x.id == 4 || x.id == 7) ? "Profile loaded" : "Profile saved")
                         : "Profile operation failed");
        a->dirty = 1;
    }
}
static int test(win_app *a) {
    char p[WIN_PATH];
    int n, ok;
#ifdef _WIN32
    wchar_t w[WIN_PATH];
#endif
    n = snprintf(p, sizeof(p), "%sprofile-smoke.srvrprofile", a->prefs);
    if (n < 0 || (size_t)n >= sizeof(p))
        return 1;
    ok = write_profile(a, p) && read_profile(a, p);
#ifdef _WIN32
    if (win_wide(p, w, WIN_PATH))
        DeleteFileW(w);
#else
    remove(p);
#endif
    return !ok;
}
const win_spec app_spec = {"Profiles", sizeof(state), init, layout, draw, action,
                           NULL,       NULL,          NULL, NULL,   NULL, test};
