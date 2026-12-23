#include "../deskhelp/content.h"
#include "host.h"
#include <ctype.h>
#include <srvros/desktop_protocol.h>
#include <string.h>
#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
static const struct desk_document_block desktop_intro[] = {
    {1, DESK_DOCUMENT_TITLE, "SrvrApps on Windows and Linux"},
    {2, DESK_DOCUMENT_PARAGRAPH,
     "Choose Apps to open another tool. Press F10 to navigate menus with the arrow keys, Enter to "
     "choose a command or Esc to dismiss. On smaller windows, More shows the remaining tools."},
    {3, DESK_DOCUMENT_HEADING, "Files and documents"},
    {4, DESK_DOCUMENT_PARAGRAPH,
     "Files browses folders and opens supported files. Find searches names in the selected folder. Text "
     "opens and saves UTF-8 documents. In Preview, move the pointer to reveal zoom controls. "
     "Press 0 to fit or 1 for actual size. Sketch creates drawings."},
    {5, DESK_DOCUMENT_HEADING, "Tools"},
    {6, DESK_DOCUMENT_PARAGRAPH,
     "Calculator evaluates expressions and converts units. Set alarms on the Clock tab. "
     "The stopwatch and timer keep running when you switch tabs. "
     "Settings changes the shared appearance. Profiles imports and exports appearance profiles. System "
     "and Network show host information and network tools. Terminal starts the host shell."},
    {7, DESK_DOCUMENT_NOTE,
     "The other topics are documentation for SrvrOS. Paths, shortcuts, desktop features and device "
     "trial instructions in those topics may not apply to your host."}};
static const struct desk_document_block profiles_doc[] = {
    {1, DESK_DOCUMENT_TITLE, "Appearance profiles"},
    {2, DESK_DOCUMENT_PARAGRAPH,
     "Profiles stores shared appearance settings in a portable profile file. Use Style, Accent and "
     "Glass to change the current settings."},
    {3, DESK_DOCUMENT_PARAGRAPH,
     "Choose Export to save a .srvrprofile file. Choose Import to load a saved profile and apply its "
     "appearance."}};
struct extra_topic {
    const char *title, *detail, *exe;
    const struct desk_document_block *blocks;
    unsigned count;
};
static const struct extra_topic extras[] = {
    {"Desktop guide", "Desktop apps and navigation", NULL, desktop_intro, ARRAY_LEN(desktop_intro)},
    {"Appearance profiles", "Appearance profiles: import and export", "Profiles.exe", profiles_doc,
     ARRAY_LEN(profiles_doc)}};
struct state {
    struct desk_button open;
    struct desk_edit filter;
    struct desk_text_buffer text;
    char input[128], history[128];
    struct desk_list list;
    struct desk_list_item items[64];
    struct desk_document doc;
    unsigned selected;
};
static int contains(const char *text, const char *query) {
    for (; *text; text++) {
        const char *a = text, *b = query;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (!*b)
            return 1;
    }
    return !*query;
}
static const char *executable(unsigned id);
static const char *selected_executable(const struct state *s) {
    if (!s->list.count)
        return NULL;
    return s->selected < ARRAY_LEN(extras)
               ? extras[s->selected].exe
               : executable(help_topics[s->selected - ARRAY_LEN(extras)].application);
}
static void update_open(win_app *a) {
    struct state *s = a->data;
    desk_button_configure(&s->open, s->open.frame, selected_executable(s) != NULL);
    desk_ui_layout_changed(&a->ui);
}
static void select_topic(struct state *s, unsigned id) {
    s->selected = id;
    if (id < ARRAY_LEN(extras))
        desk_document_set(&s->doc, extras[id].blocks, extras[id].count);
    else {
        id -= ARRAY_LEN(extras);
        desk_document_set(&s->doc, help_topics[id].blocks, help_topics[id].count);
    }
}
static void refresh(win_app *a) {
    struct state *s = a->data;
    int count = 0;
    for (unsigned i = 0; i < ARRAY_LEN(extras); i++)
        if (contains(extras[i].title, s->text.data) || contains(extras[i].detail, s->text.data))
            s->items[count++] = (struct desk_list_item){extras[i].title, extras[i].detail, i, 0};
    for (unsigned i = 0; i < help_topic_count && count < 64; i++)
        if (contains(help_topics[i].title, s->text.data) ||
            contains(help_topics[i].detail, s->text.data))
            s->items[count++] = (struct desk_list_item){help_topics[i].title, "SrvrOS reference",
                                                        i + ARRAY_LEN(extras), 0};
    desk_list_set_items(&s->list, s->items, count);
    if (count) {
        desk_list_select(&s->list, 0);
        select_topic(s, (unsigned)s->items[0].id);
    } else
        desk_document_set(&s->doc, NULL, 0);
    update_open(a);
    a->dirty = 1;
}
static int init(win_app *a) {
    struct state *s = a->data;
    desk_text_buffer_init(&s->text, s->input, s->history, sizeof s->input);
    desk_edit_init(&s->filter, &s->text, 0);
    desk_list_init(&s->list);
    desk_document_init(&s->doc);
    if (desk_ui_add(&a->ui, 1, DESK_CONTROL_EDIT, &s->filter, "Filter topics") ||
        desk_ui_add(&a->ui, 2, DESK_CONTROL_LIST, &s->list, "Topics") ||
        desk_ui_add(&a->ui, 3, DESK_CONTROL_DOCUMENT, &s->doc, "Article") ||
        win_button(a, 4, &s->open, "Open app"))
        return -1;
    refresh(a);
    win_status(a, "Filter topics or open the linked app.");
    return 0;
}
static void layout(win_app *a) {
    struct state *s = a->data;
    int left = a->body.w / 3;
    if (left < 195)
        left = 195;
    desk_edit_configure(&s->filter, (struct desk_rect){a->body.x + 62, a->body.y + 8, left - 70, 32},
                        a->theme.body, 1);
    desk_list_configure(&s->list,
                        (struct desk_rect){a->body.x + 8, a->body.y + 48, left - 16, a->body.h - 56}, 1);
    desk_button_configure(&s->open, (struct desk_rect){a->body.x + left + 8, a->body.y + 8, 140, 32},
                          selected_executable(s) != NULL);
    desk_document_configure(
        &s->doc,
        (struct desk_rect){a->body.x + left + 8, a->body.y + 48, a->body.w - left - 16, a->body.h - 56},
        a->theme.body, 1);
}
static void draw(win_app *a, struct desk_canvas *c) {
    desk_text(c, a->theme.body, a->body.x + 8, a->body.y + 14, "Filter", a->theme.text);
}
static const char *executable(unsigned id) {
    static const char *names[] = {NULL,         "Files.exe",    "Text.exe",     "Calculator.exe",
                                  "System.exe", "Settings.exe", "Terminal.exe", "Preview.exe",
                                  "Help.exe",   "Clock.exe",    "Sketch.exe",   "Network.exe",
                                  "Find.exe"};
    return id <= DESK_APP_COUNT ? names[id] : NULL;
}
static void action(win_app *a, struct desk_action x) {
    struct state *s = a->data;
    if (x.id == 1 && (x.flags & DESK_WIDGET_CHANGED))
        refresh(a);
    else if (x.id == 2 && s->list.selected >= 0) {
        select_topic(s, (unsigned)s->items[s->list.selected].id);
        update_open(a);
        a->dirty = 1;
    } else if (x.id == 4 && (x.flags & DESK_WIDGET_ACTIVATED) && s->list.count) {
        const char *exe = selected_executable(s);

        if (exe && !win_launch(a, exe, NULL))
            win_status(a, "Could not open application");
    }
}
static int test(win_app *a) {
    struct state *s = a->data;
    if (s->open.enabled || win_click(a, s->filter.frame) || win_text(a, "profiles") || !s->open.enabled)
        return 1;
    for (int i = 0; i < s->list.count; i++)
        if (s->items[i].id == 1)
            return 0;
    return 1;
}
const win_spec app_spec = {.title = "Help",
                           .size = sizeof(struct state),
                           .init = init,
                           .layout = layout,
                           .draw = draw,
                           .action = action,
                           .test = test};
