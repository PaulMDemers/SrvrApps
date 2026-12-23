#include "host.h"
#include <srvros/desk_time_model.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
static void clock_alert(void) {
#ifdef _WIN32
    MessageBeep(MB_ICONASTERISK);
#else
    fputc('\a', stderr);
    fflush(stderr);
#endif
}
struct state {
    struct desk_button buttons[7];
    struct desk_tabs tabs;
    char timer_label[16], watch_label[16], alarm_label[20];
    struct desk_edit edit, alarm_edit;
    struct desk_text_buffer text, alarm_text;
    char input[64], history[64], alarm_input[16], alarm_history[16];
    struct desk_countdown timer;
    struct desk_stopwatch watch;
    uint64_t laps[5], last_draw;
    unsigned count;
    int alarm, timer_alert, alarm_hour, alarm_minute, alarm_armed;
};
static uint64_t now_us(void) { return SDL_GetTicks() * 1000; }
static void update_labels(struct state *s) {
    snprintf(s->alarm_label, sizeof s->alarm_label, "%s",
             s->alarm         ? "Dismiss"
             : s->alarm_armed ? "Cancel alarm"
                              : "Clear alarm");
    snprintf(s->timer_label, sizeof s->timer_label, "%s",
             s->timer.running     ? "Pause"
             : s->timer.remaining ? "Resume"
                                  : "Start");
    snprintf(s->watch_label, sizeof s->watch_label, "%s",
             s->watch.running   ? "Pause"
             : s->watch.elapsed ? "Resume"
                                : "Start");
}
static int init(win_app *a) {
    struct state *s = a->data;
    const char *names[] = {s->timer_label, "Reset timer",  s->watch_label, "Lap",
                           "Reset watch",  s->alarm_label, "Set alarm"};
    static const struct desk_tab pages[] = {{1, "Clock", 0}, {2, "Stopwatch", 0}, {3, "Timer", 0}};
    desk_tabs_init(&s->tabs);
    if (desk_tabs_items(&s->tabs, pages, 3) ||
        desk_ui_add(&a->ui, 12, DESK_CONTROL_TABS, &s->tabs, "Clock view"))
        return -1;
    update_labels(s);
    win_status(a, "Set an alarm using 24-hour time.");
    desk_text_buffer_init(&s->text, s->input, s->history, sizeof s->input);
    desk_text_buffer_set(&s->text, "1:00", 4);
    desk_edit_init(&s->edit, &s->text, 0);
    desk_text_buffer_init(&s->alarm_text, s->alarm_input, s->alarm_history, sizeof s->alarm_input);
    desk_text_buffer_set(&s->alarm_text, "07:00", 5);
    desk_edit_init(&s->alarm_edit, &s->alarm_text, 0);
    if (desk_ui_add(&a->ui, 11, DESK_CONTROL_EDIT, &s->alarm_edit, "Alarm time HH:MM"))
        return -1;
    if (desk_ui_add(&a->ui, 10, DESK_CONTROL_EDIT, &s->edit, "Timer duration"))
        return -1;
    for (unsigned i = 0; i < 7; i++)
        if (win_button(a, i + 1, &s->buttons[i], names[i]))
            return -1;
    return 0;
}
static struct desk_rect control_rect(win_app *a, int col, int columns) {
    int w = a->body.w - 16;
    return (struct desk_rect){a->body.x + 8 + col * w / columns,
                              a->body.y + (a->body.h < 300 ? 190 : a->body.h / 2 + 55),
                              (col + 1) * w / columns - col * w / columns - 6, 34};
}
static void layout(win_app *a) {
    struct state *s = a->data;
    uint64_t page = desk_tabs_selected(&s->tabs);
    struct desk_rect hidden = {0, 0, 0, 0};
    desk_tabs_configure(&s->tabs, (struct desk_rect){a->body.x + 8, a->body.y + 8, a->body.w - 16, 34},
                        1);
    desk_edit_configure(&s->edit, page == 3 ? control_rect(a, 0, 3) : hidden, a->theme.body, page == 3);
    desk_edit_configure(&s->alarm_edit, page == 1 ? control_rect(a, 0, 3) : hidden, a->theme.body,
                        page == 1);
    const unsigned pages[] = {3, 3, 2, 2, 2, 1, 1};
    const int cols[] = {1, 2, 0, 1, 2, 2, 1};
    for (int i = 0; i < 7; i++)
        desk_button_configure(&s->buttons[i], page == pages[i] ? control_rect(a, cols[i], 3) : hidden,
                              page == pages[i]);
}
static void digital(win_app *a, struct desk_canvas *c, const char *text, int y, int slots, int unit) {
    static const unsigned segments[] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
    int count = (int)strlen(text);
    if (!count || !slots)
        return;
    int x = a->body.x + (a->body.w - slots * unit) / 2;
    int stroke = unit / 2;
    if (stroke < 1)
        stroke = 1;
    for (int i = 0; i < count; i++) {
        if (text[i] == ':' || text[i] == '.') {
            desk_fill(c, (struct desk_rect){x, y + 6 * unit, stroke, stroke}, a->theme.accent);
            if (text[i] == ':')
                desk_fill(c, (struct desk_rect){x, y + 2 * unit, stroke, stroke}, a->theme.accent);
            x += 2 * unit;
            continue;
        }
        if (text[i] >= '0' && text[i] <= '9') {
            unsigned bits = segments[text[i] - '0'];
            const int xx[] = {0, 3, 3, 0, 0, 0, 0};
            const int yy[] = {0, 0, 4 * unit, 8 * unit - stroke, 4 * unit, 0, 4 * unit - stroke / 2};
            for (int j = 0; j < 7; j++)
                if (bits & (1u << j)) {
                    int horizontal = j == 0 || j == 3 || j == 6;
                    struct desk_rect r = {x + xx[j] * unit, y + yy[j],
                                          horizontal ? 3 * unit + stroke : stroke,
                                          horizontal ? stroke : 4 * unit};
                    desk_fill(c, r, a->theme.accent);
                }
        }
        x += 5 * unit;
    }
}
static void draw(win_app *a, struct desk_canvas *c) {
    struct state *s = a->data;
    struct desk_rect b = desk_widget_inset(a->body, 8);
    char value[64] = "", detail[96] = "";
    uint64_t page = desk_tabs_selected(&s->tabs);
    update_labels(s);
    if (page == 1) {
        time_t now = time(NULL);
        struct tm *local = localtime(&now);
        if (local) {
            strftime(value, sizeof value, "%H:%M:%S", local);
            strftime(detail, sizeof detail, "%A, %B %d, %Y", local);
        }
    } else if (page == 2) {
        desk_duration_format(value, sizeof value, desk_stopwatch_value(&s->watch, now_us()), 1);
        strcpy(detail, "Stopwatch");
    } else {
        uint64_t duration = desk_countdown_value(&s->timer, now_us());
        if (!s->timer.running && !s->timer.remaining && !s->timer_alert && !s->timer.finished)
            desk_duration_parse(s->text.data, &duration);
        desk_duration_format(value, sizeof value, duration, 0);
        snprintf(detail, sizeof detail, "%s", s->timer_alert ? "Timer finished" : "Duration");
    }
    int slots = 0;
    for (const char *p = value; *p; p++)
        slots += (*p == ':' || *p == '.') ? 2 : 5;
    int unit = slots ? (a->body.w - 32) / slots : 1;
    if (unit > 9)
        unit = 9;
    if (unit < 1)
        unit = 1;
    int area_top = s->tabs.frame.y + s->tabs.frame.h + 8;
    int area_bottom = control_rect(a, 0, 3).y - (page == 1 ? 24 : 8);
    int content_y = area_top + (area_bottom - area_top - 30 - 8 * unit) / 2;
    if (content_y < area_top)
        content_y = area_top;
    desk_text(c, a->theme.body, b.x + (b.w - desk_text_width(a->theme.body, detail)) / 2, content_y,
              detail, a->theme.text);
    digital(a, c, value, content_y + 30, slots, unit);
    if (page == 1) {
        if (s->alarm_armed)
            snprintf(detail, sizeof detail, "Alarm set for %02d:%02d", s->alarm_hour, s->alarm_minute);
        else
            snprintf(detail, sizeof detail, "Alarm: %s", s->alarm ? "Alert" : "Off");
        desk_text(c, a->theme.body, b.x, control_rect(a, 0, 3).y - 22, detail, a->theme.text);
    } else if (page == 2) {
        int top = control_rect(a, 0, 3).y + 38;
        int row_height = a->theme.body->line_height + 2;
        for (unsigned n = 0; n < s->count; n++) {
            int i = (int)s->count - 1 - (int)n;
            int x = b.x + (int)(n % 2) * b.w / 2;
            int y = top + (int)(n / 2) * row_height;
            desk_duration_format(value, sizeof value, s->laps[i], 1);
            snprintf(detail, sizeof detail, "Lap %d  %s", i + 1, value);
            win_label(a, c, (struct desk_rect){x, y, b.w / 2, row_height}, detail);
        }
    }
}
static void action(win_app *a, struct desk_action x) {
    struct state *s = a->data;
    uint64_t now = now_us(), duration;
    if (x.id == 12 && (x.flags & DESK_WIDGET_CHANGED)) {
        uint64_t page = desk_tabs_selected(&s->tabs);
        win_status(a, "%s",
                   page == 1   ? "Set an alarm using 24-hour time."
                   : page == 2 ? "Start the stopwatch and record up to five laps."
                               : "Enter seconds, m:ss or h:mm:ss.");
        layout(a);
        desk_ui_layout_changed(&a->ui);
        a->dirty = 1;
        return;
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    if (x.id == 1) {
        if (s->timer.running) {
            if (desk_countdown_pause(&s->timer, now) == 2)
                s->timer_alert = 1;
        } else {
            if (!s->timer.remaining) {
                if (desk_duration_parse(s->text.data, &duration)) {
                    win_status(a, "Enter seconds, m:ss or h:mm:ss (up to 24 hours)");
                    return;
                }
                desk_countdown_set(&s->timer, duration);
            }
            s->timer_alert = 0;
            desk_countdown_start(&s->timer, now);
        }
    } else if (x.id == 2) {
        memset(&s->timer, 0, sizeof s->timer);
        s->timer_alert = 0;
    } else if (x.id == 3)
        desk_stopwatch_toggle(&s->watch, now);
    else if (x.id == 4) {
        if (s->count == SDL_arraysize(s->laps)) {
            win_status(a, "Five laps recorded. Reset the watch to start again.");
        } else {
            s->laps[s->count++] = desk_stopwatch_value(&s->watch, now);
            char duration[48];
            desk_duration_format(duration, sizeof duration, s->laps[s->count - 1], 1);
            win_status(a, "Lap %u    %s", s->count, duration);
        }
    } else if (x.id == 5) {
        desk_stopwatch_reset(&s->watch);
        s->count = 0;
        win_status(a, "Stopwatch reset");
    } else if (x.id == 6) {
        s->alarm = s->alarm_armed = 0;
        win_status(a, "Alarm cleared");
    } else if (x.id == 7) {
        int h, m;
        char tail;
        if (sscanf(s->alarm_text.data, "%d:%d%c", &h, &m, &tail) != 2 || h < 0 || h > 23 || m < 0 ||
            m > 59) {
            win_status(a, "Enter alarm time as HH:MM");
            return;
        }
        s->alarm_hour = h;
        s->alarm_minute = m;
        s->alarm_armed = 1;
        win_status(a, "Alarm set for %02d:%02d", h, m);
    }
    a->dirty = 1;
}
static void tick(win_app *a, uint64_t ms) {
    struct state *s = a->data;
    if (desk_countdown_update(&s->timer, ms * 1000)) {
        s->timer_alert = 1;
        clock_alert();
        win_status(a, "Timer finished");
    }
    time_t t = time(NULL);
    struct tm *local = localtime(&t);
    if (s->alarm_armed && local && local->tm_hour == s->alarm_hour && local->tm_min == s->alarm_minute) {
        s->alarm_armed = 0;
        s->alarm = 1;
        clock_alert();
        win_status(a, "Alarm time reached");
    }
    desk_stopwatch_update(&s->watch, ms * 1000);
    uint64_t interval = s->watch.running ? 50 : 1000;
    if (ms - s->last_draw >= interval) {
        s->last_draw = ms;
        a->dirty = 1;
    }
}
static int test(win_app *a) {
    struct state *s = a->data;
    const int widths[] = {504, 840}, heights[] = {416, 596};
    const char *names[][3] = {{"small-clock", "small-stopwatch", "small-timer"},
                              {"clock", "stopwatch", "timer"}};
    for (int size = 0; size < 2; size++) {
        if (win_resize_test(a, widths[size], heights[size]))
            return 1;
        for (int page = 0; page < 3; page++) {
            if (win_click(a, desk_tabs_item_rect(&s->tabs, page)) ||
                desk_tabs_selected(&s->tabs) != (unsigned)page + 1 || win_capture(a, names[size][page]))
                return 1;
        }
    }
    if (win_click(a, desk_tabs_item_rect(&s->tabs, 1)) || win_click(a, s->buttons[2].frame) ||
        !s->watch.running || win_click(a, s->buttons[3].frame) || s->count != 1 ||
        win_click(a, desk_tabs_item_rect(&s->tabs, 2)) || !s->watch.running ||
        win_click(a, s->buttons[0].frame) || !s->timer.running ||
        win_click(a, desk_tabs_item_rect(&s->tabs, 0)) || !s->watch.running || !s->timer.running ||
        win_key(a, SDL_SCANCODE_RIGHT, SDL_KMOD_NONE) || desk_tabs_selected(&s->tabs) != 2 ||
        !s->watch.running || !s->timer.running)
        return 1;
    return 0;
}
const win_spec app_spec = {.title = "Clock",
                           .size = sizeof(struct state),
                           .init = init,
                           .layout = layout,
                           .draw = draw,
                           .action = action,
                           .tick = tick,
                           .test = test};
