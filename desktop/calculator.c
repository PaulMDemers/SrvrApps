#include "../desktools/calculator.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct state {
    struct desk_button buttons[37];
    struct desk_tabs tabs;
    struct desk_edit edit;
    struct desk_text_buffer text;
    char input[256], history[256], result[256];
    int mode, degrees, initial_focus;
    struct calc_program_options options;
    struct calc_conversion conversion;
};
static const char *labels[] = {
    "Mode", "=",    "Clear", "Delete", "7", "8", "9", "/", "4",     "5",      "6",     "*",    "1",
    "2",    "3",    "-",     "0",      ".", "(", ")", "+", "sin(",  "cos(",   "sqrt(", "Type", "From",
    "To",   "Base", "A",     "B",      "C", "D", "E", "F", "Width", "Signed", "Angle"};
static void insert(struct state *s, const char *t) {
    desk_text_buffer_insert(&s->text, t, strlen(t));
    desk_edit_reveal(&s->edit);
}
static int init(win_app *a) {
    struct state *s = a->data;
    static const struct desk_tab modes[] = {
        {1, "Basic", 0}, {2, "Scientific", 0}, {3, "Programmer", 0}, {4, "Convert", 0}};
    desk_tabs_init(&s->tabs);
    if (desk_tabs_items(&s->tabs, modes, 4) ||
        desk_ui_add(&a->ui, 101, DESK_CONTROL_TABS, &s->tabs, "Calculator mode"))
        return -1;
    desk_text_buffer_init(&s->text, s->input, s->history, sizeof s->input);
    desk_edit_init(&s->edit, &s->text, 0);
    s->degrees = 1;
    s->options = (struct calc_program_options){10, 64, 0};
    if (desk_ui_add(&a->ui, 100, DESK_CONTROL_EDIT, &s->edit, "Expression"))
        return -1;
    for (unsigned i = 1; i < 37; i++)
        if (win_button(a, i + 1, &s->buttons[i], labels[i]))
            return -1;
    return 0;
}
static void layout(win_app *a) {
    struct state *s = a->data;
    static const int cols[21] = {0, 2, 0, 1, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 3};
    static const int rows[21] = {0, 4, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 0, 0, 4};
    int x = a->body.x + 12, y = a->body.y;
    int width = a->body.w - 24, grid_y = y + 105, grid_h = a->body.h - 113;
    const char *programmer_label =
        desk_text_width(a->theme.body, "Programmer") <= width / 4 - 16 ? "Programmer" : "Integer";
    if (strcmp(s->tabs.items[2].label, programmer_label)) {
        struct desk_tab modes[4];
        memcpy(modes, s->tabs.items, sizeof modes);
        snprintf(modes[2].label, sizeof modes[2].label, "%s", programmer_label);
        desk_tabs_items(&s->tabs, modes, 4);
    }
    int grid_w = s->mode == 0 ? width : width * 65 / 100;
    int panel_x = x + grid_w + 8, panel_w = width - grid_w - 8;
    desk_tabs_configure(&s->tabs, (struct desk_rect){x, y, width, 30}, 1);
    desk_edit_configure(&s->edit, (struct desk_rect){x, y + 35, width, 30}, a->theme.body, 1);
    if (!s->initial_focus) {
        desk_ui_focus(&a->ui, 100);
        s->initial_focus = 1;
    }
    for (int i = 0; i < 37; ++i) {
        struct desk_rect r = {0, 0, 0, 0};
        if (i > 0 && i <= 20) {
            int l = cols[i] * grid_w / 4, t = rows[i] * grid_h / 5;
            int right = (cols[i] + 1) * grid_w / 4, bottom = (rows[i] + 1) * grid_h / 5;
            r = (struct desk_rect){x + l, grid_y + t, right - l - (cols[i] == 3 ? 0 : 4),
                                   bottom - t - 4};
        } else {
            int index = -1, columns = 1, rows_count = 1;
            if (s->mode == CALC_SCIENTIFIC && (i == 36 || (i >= 21 && i <= 23))) {
                index = i == 36 ? 3 : i - 21;
                columns = 2;
                rows_count = 2;
            } else if (s->mode == CALC_PROGRAMMER && i >= 27 && i <= 35) {
                index = i - 27;
                columns = 3;
                rows_count = 5;
            } else if (s->mode == CALC_CONVERT && i >= 24 && i <= 26) {
                index = i - 24;
                rows_count = 3;
            }
            if (index >= 0) {
                int panel_y = grid_y + 60, panel_h = grid_h - 60;
                int col = index % columns, row = index / columns;
                if (s->mode == CALC_PROGRAMMER) {
                    if (i >= 28 && i <= 33) {
                        col = (i - 28) % 3;
                        row = (i - 28) / 3;
                    } else {
                        col = 0;
                        row = i == 27 ? 2 : i == 34 ? 3 : 4;
                        columns = 1;
                    }
                }
                int l = col * panel_w / columns, t = row * panel_h / rows_count;
                r = (struct desk_rect){panel_x + l, panel_y + t, (col + 1) * panel_w / columns - l - 4,
                                       (row + 1) * panel_h / rows_count - t - 4};
            }
        }
        desk_button_configure(&s->buttons[i], r, r.w > 0 && r.h > 0);
    }
}
static void draw(win_app *a, struct desk_canvas *c) {
    struct state *s = a->data;
    int x = a->body.x + 12, width = a->body.w - 24;
    win_label(a, c, (struct desk_rect){x, a->body.y + 71, 70, 25}, "Result");
    desk_label_ellipsis(c, (struct desk_rect){x + 70, a->body.y + 68, width - 70, 30}, a->theme.heading,
                        s->result[0] ? s->result : "0", a->theme.text);
    if (s->mode) {
        char first[128], second[128], third[128] = "";
        if (s->mode == CALC_SCIENTIFIC) {
            snprintf(first, sizeof first, "Angle");
            snprintf(second, sizeof second, "%s", s->degrees ? "Degrees" : "Radians");
        } else if (s->mode == CALC_PROGRAMMER) {
            snprintf(first, sizeof first, "Base %u", s->options.base);
            snprintf(second, sizeof second, "%u-bit %s", s->options.width,
                     s->options.signed_values ? "signed" : "unsigned");
        } else {
            snprintf(first, sizeof first, "%s", desk_conversion_category(s->conversion.category));
            snprintf(second, sizeof second, "From: %s",
                     desk_conversion_unit(s->conversion.category, s->conversion.from));
            snprintf(third, sizeof third, "To: %s",
                     desk_conversion_unit(s->conversion.category, s->conversion.to));
        }
        int panel_x = x + width * 65 / 100 + 8;
        int panel_w = x + width - panel_x;
        win_label(a, c, (struct desk_rect){panel_x, a->body.y + 105, panel_w, 20}, first);
        win_label(a, c, (struct desk_rect){panel_x, a->body.y + 125, panel_w, 20}, second);
        if (third[0])
            win_label(a, c, (struct desk_rect){panel_x, a->body.y + 145, panel_w, 20}, third);
    }
}
static void calculate(struct state *s) {
    const char *err = NULL;
    double d = 0;
    uint64_t n = 0;
    if (s->mode == CALC_PROGRAMMER) {
        err = desk_calculate_program(s->text.data, s->options, &n);
        if (!err)
            desk_calculate_format_integer(s->result, n, s->options);
    } else if (s->mode == CALC_CONVERT) {
        char *end;
        double input = strtod(s->text.data, &end);
        if (end == s->text.data || *end)
            err = "Enter a number";
        else
            err = desk_calculate_convert(input, s->conversion, &d);
        if (!err)
            snprintf(s->result, sizeof s->result, "%.12g", d);
    } else {
        err = desk_calculate_angle(s->text.data, s->degrees, &d);
        if (!err)
            snprintf(s->result, sizeof s->result, "%.12g", d);
    }
    if (err)
        snprintf(s->result, sizeof s->result, "%s", err);
}
static void action(win_app *a, struct desk_action x) {
    struct state *s = a->data;
    if (x.id == 101 && (x.flags & DESK_WIDGET_CHANGED)) {
        s->mode = (int)desk_tabs_selected(&s->tabs) - 1;
        s->result[0] = 0;
        win_layout(a);
        return;
    }
    if (x.id == 100 && (x.flags & DESK_WIDGET_CHANGED))
        s->result[0] = 0;
    if (x.id == 100 && (x.flags & DESK_EDIT_SUBMIT)) {
        calculate(s);
        a->dirty = 1;
        return;
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED) || x.id < 1 || x.id > 37)
        return;
    unsigned i = x.id - 1;
    if (i != 1)
        s->result[0] = 0;
    if (i == 1)
        calculate(s);
    else if (i == 2) {
        desk_text_buffer_set(&s->text, "", 0);
        s->result[0] = 0;
    } else if (i == 3)
        desk_text_buffer_erase(&s->text, 1);
    else if (i < 24)
        insert(s, labels[i]);
    else if (i == 24) {
        s->conversion.category = (s->conversion.category + 1) % desk_conversion_categories();
        s->conversion.from = s->conversion.to = 0;
    } else if (i == 25)
        s->conversion.from = (s->conversion.from + 1) % desk_conversion_units(s->conversion.category);
    else if (i == 26)
        s->conversion.to = (s->conversion.to + 1) % desk_conversion_units(s->conversion.category);
    else if (i == 27)
        s->options.base = s->options.base == 10   ? 16
                          : s->options.base == 16 ? 2
                          : s->options.base == 2  ? 8
                                                  : 10;
    else if (i < 34)
        insert(s, labels[i]);
    else if (i == 34)
        s->options.width = s->options.width == 64 ? 8 : s->options.width * 2;
    else if (i == 35)
        s->options.signed_values = !s->options.signed_values;
    else
        s->degrees = !s->degrees;
    a->dirty = 1;
}
static int test(win_app *a) {
    struct state *s = a->data;
    const int widths[] = {480, 816}, heights[] = {320, 500};
    for (int size = 0; size < 2; ++size) {
        if (win_resize_test(a, widths[size] + 24, heights[size] + 96))
            return 1;
        for (int mode = 0; mode < CALC_MODE_COUNT; ++mode) {
            s->mode = mode;
            desk_tabs_select(&s->tabs, (unsigned)mode + 1);
            layout(a);
            for (int i = 0; i < 37; ++i) {
                struct desk_rect r = s->buttons[i].frame;
                if (!r.w || !r.h)
                    continue;
                if (r.x < a->body.x || r.y < a->body.y || r.x + r.w > a->body.x + a->body.w ||
                    r.y + r.h > a->body.y + a->body.h)
                    return 1;
                for (int j = 0; j < i; ++j) {
                    struct desk_rect q = s->buttons[j].frame;
                    if (q.w && q.h && r.x < q.x + q.w && q.x < r.x + r.w && r.y < q.y + q.h &&
                        q.y < r.y + r.h)
                        return 1;
                }
            }
            if (size == 0 && mode > 0) {
                static const char *names[] = {"", "small-scientific", "small-programmer",
                                              "small-convert"};
                if (win_capture(a, names[mode]))
                    return 1;
            }
        }
    }
    s->mode = 0;
    desk_tabs_select(&s->tabs, 1);
    win_layout(a);
    if (win_click(a, s->edit.frame) || win_text(a, "2+3*4") || win_click(a, s->buttons[1].frame))
        return 1;
    if (strcmp(s->result, "14"))
        return 1;
    if (win_click(a, desk_tabs_item_rect(&s->tabs, (unsigned)((s->mode + 1) % CALC_MODE_COUNT))) ||
        win_click(a, s->buttons[1].frame) || strcmp(s->result, "14") || win_capture(a, "scientific"))
        return 1;
    if (win_click(a, desk_tabs_item_rect(&s->tabs, (unsigned)((s->mode + 1) % CALC_MODE_COUNT))) ||
        win_click(a, s->buttons[1].frame) || strcmp(s->result, "14") || win_capture(a, "programmer"))
        return 1;
    if (win_click(a, desk_tabs_item_rect(&s->tabs, (unsigned)((s->mode + 1) % CALC_MODE_COUNT))) ||
        win_click(a, s->buttons[2].frame) || win_click(a, s->edit.frame) || win_text(a, "1") ||
        win_click(a, s->buttons[26].frame) || win_click(a, s->buttons[1].frame))
        return 1;
    if (win_capture(a, "convert") || strcmp(s->result, "1000"))
        return 1;
    /* Exercise keypad entry, deletion, and keyboard submission after cycling modes. */
    if (win_click(a, desk_tabs_item_rect(&s->tabs, (unsigned)((s->mode + 1) % CALC_MODE_COUNT))) ||
        win_click(a, s->buttons[2].frame) || win_click(a, s->buttons[4].frame) ||
        win_click(a, s->buttons[20].frame) || win_click(a, s->buttons[5].frame) ||
        win_click(a, s->buttons[3].frame) || win_click(a, s->buttons[6].frame) ||
        win_click(a, s->buttons[1].frame) || strcmp(s->result, "16"))
        return 1;
    if (win_click(a, s->buttons[2].frame) || win_click(a, s->edit.frame) || win_text(a, "6*7") ||
        win_key(a, SDL_SCANCODE_RETURN, SDL_KMOD_NONE) || strcmp(s->result, "42"))
        return 1;
    return 0;
}
const win_spec app_spec = {.title = "Calculator",
                           .size = sizeof(struct state),
                           .init = init,
                           .layout = layout,
                           .draw = draw,
                           .action = action,
                           .test = test};
