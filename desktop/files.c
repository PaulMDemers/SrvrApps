#include "host.h"
#include <stdlib.h>
#include <string.h>

// Both platform enumerators call these hooks only for Files. Find keeps its
// worker-owned result list and its own activation semantics.
static void listing_begin(win_app *a);
static void listing_end(win_app *a, int limited, int incomplete);
static void listing_failed(win_app *a);
#ifdef _WIN32
#include "files_common.h"
typedef wchar_t path_char;
#define same_path(a, b) (!_wcsicmp((a), (b)))
#else
#include "linux/files_common.h"
typedef char path_char;
#define same_path(a, b) (!strcmp((a), (b)))
#endif
#include "../desktools/files_tiles.h"
#include "files_job.h"
#include "files_metadata.h"
#include <srvros/desk_shapes.h>
enum {
    FM_MORE = 30,
    FM_OPEN,
    FM_COPY,
    FM_CUT,
    FM_PASTE,
    FM_ALL,
    FM_RENAME,
    FM_DROP_COPY,
    FM_DROP_MOVE,
    FM_CANCEL,
    FM_SORT,
    FM_COLUMN,
    FM_ASC = FM_COLUMN + 4,
    FM_DESC
};
static void end_gesture(win_app *a);

enum { LIST = 4, BACK = 9, FORWARD, MODE, GRID, LOCATION = 15, TILE_HEIGHT = 94, HISTORY = 24 };
struct location {
    path_char path[WIN_PATH];
    char selected[WIN_PATH], filter[256];
    int offset, mode, sort, descending;
};
struct browser {
    state files; // First member, shared with the platform folder actions.
    struct desk_button back, forward, more, columns[4];
    struct desk_edit location_edit;
    struct desk_text_buffer location_text;
    char location_buf[WIN_PATH], location_undo[WIN_PATH];
    struct desk_rect location_frame, location_button;
    struct {
        struct desk_rect frame;
        char path[WIN_PATH];
        char label[256];
    } crumbs[64];
    int crumb_count, crumb_target, crumb_hover, editing_location;
    int sort, descending;
    struct desk_menu_item sort_menu[7];
    struct desk_flyout_submenu sort_submenu;
    unsigned char picked[MAX_ROWS], before[MAX_ROWS];
    int anchor, target, dragging, band, start_x, start_y, x, y, pressed, collapse;
    SDL_Keymod mods;
    uint64_t scroll_at;
    struct file_batch drag, clipboard;
    struct file_job job;
    path_char drop_folder[WIN_PATH];
    struct desk_tabs mode;
    struct desk_collection_view grid;
    struct desk_collection_slot *slots;
    int capacity;
    uint64_t selected[MAX_ROWS];
    char *restore[MAX_ROWS];
    int saved;
    struct location history[HISTORY];
    int position, length, pending;
    int hovered, last_click;
    uint64_t clicked_at;
};
static int icons(struct browser *b) { return desk_tabs_selected(&b->mode) == 1; }

#include "files_details.h"
#include "files_navigation.h"

static int tile_at(void *ctx, int32_t row, int32_t col, struct desk_collection_item *item) {
    win_app *a = ctx;
    struct browser *b = a->data;
    int index = row * b->grid.collection.columns + col;
    if (!b->files.count && !index) {
        *item = (struct desk_collection_item){0, 1};
        return 1;
    }
    if (index >= b->files.count)
        return 0;
    // IDs are scoped to one sorted listing. Rebind by filename on refresh.
    *item = (struct desk_collection_item){(uint64_t)index + 1, 0};
    return 1;
}

static void draw_tile(void *ctx, struct desk_canvas *canvas, const struct desk_collection_slot *slot,
                      int selected, int focused) {
    win_app *a = ctx;
    struct browser *b = a->data;
    if (slot->item.header) {
        const char *message = b->files.query_text.length ? "No matching items" : "No items";
        desk_label_ellipsis(canvas, desk_widget_inset(slot->frame, icons(b) ? 12 : 4), a->theme.body,
                            message, a->theme.muted);
        return;
    }
    if (!slot->item.id || slot->item.id > (uint64_t)b->files.count)
        return;
    int index = (int)slot->item.id - 1;
    const struct desk_list_item *item = &b->files.items[index];

    struct desk_rect r = slot->frame;
    if (icons(b))
        files_tile(canvas, &a->theme, r, item->label, item->folder, selected, focused,
                   b->hovered == index);
    else {
        if (selected)
            desk_theme_selection(canvas, r, &a->theme);
        else if (b->hovered == index)
            desk_fill(canvas, r, a->theme.track);
        if (focused)
            desk_rectangle(canvas, r, (struct desk_paint_style){0, a->theme.accent, 1, 0});
        if (item->folder) {
            desk_fill(canvas, (struct desk_rect){r.x + 8, r.y + 6, 9, 5}, 0xb47b29);
            desk_fill(canvas, (struct desk_rect){r.x + 8, r.y + 9, 20, 13}, 0xeebd60);
        } else {
            desk_fill(canvas, (struct desk_rect){r.x + 11, r.y + 5, 14, 18}, a->theme.muted);
            desk_fill(canvas, (struct desk_rect){r.x + 12, r.y + 6, 12, 16}, 0xe7f0f8);
        }
        if (details(b))
            draw_details(a, canvas, index, r, selected);
        else
            desk_label_ellipsis(canvas, (struct desk_rect){r.x + 36, r.y + 3, r.w - 44, 24},
                                a->theme.body, item->label, a->theme.text);
    }
    if (b->target == index)
        desk_rectangle(canvas, desk_widget_inset(r, 2),
                       (struct desk_paint_style){0, a->theme.accent, 3, 0});
}

// Publish the selection mask in the collection's caller-owned ID array.
// The focused cell can be outside that set after Ctrl+Arrow or Ctrl+click.
static void sync_selection(struct browser *b) {
    struct desk_collection_view *v = &b->grid;
    struct desk_collection *c = &v->collection;
    c->selection_count = 0;
    for (int i = 0; i < b->files.count; i++)
        if (b->picked[i])
            b->selected[c->selection_count++] = i + 1;
    desk_scrollbar_set(&v->bar, c->offset);
}
static void configure_grid(win_app *a, struct desk_rect frame) {
    struct browser *b = a->data;
    struct desk_collection_view *v = &b->grid;
    int cols = icons(b) ? SDL_max(1, (frame.w - 18) / 104) : 1;
    int height = icons(b) ? TILE_HEIGHT : details(b) ? 27 : 28;
    int rows = SDL_max(1, (b->files.count + cols - 1) / cols);
    int needed = ((frame.h - 2) / height + 2) * cols;
    if (needed > b->capacity) {
        struct desk_collection_slot *space = realloc(b->slots, (size_t)needed * sizeof(*space));
        if (!space) {
            win_status(a, "Not enough memory for the icon grid");
            a->failed = 1;
            return;
        }
        b->slots = space;
        b->capacity = needed;
    }
    int offset = v->collection.offset;
    desk_collection_init(&v->collection, b->slots, b->capacity, b->selected, MAX_ROWS, tile_at, NULL, a);
    v->draw = draw_tile;
    if (desk_collection_view_configure(v, frame, rows, cols, height, 1)) {
        a->failed = 1;
        return;
    }
    desk_collection_view_scroll(v, offset);
    if (b->files.list.selected >= 0) {
        uint64_t id = (uint64_t)b->files.list.selected + 1;
        desk_collection_focus(&v->collection, id);
    } else if (b->files.count && v->collection.used)
        desk_collection_focus(&v->collection, v->collection.slots[0].item.id);
    sync_selection(b);
}

static void layout(win_app *a) {
    struct browser *b = a->data;
    state *s = &b->files;
    struct desk_rect area = desk_widget_inset(a->body, 8);
    int x = area.x, y = area.y, w = area.w;
    end_gesture(a);
    b->last_click = b->hovered = -1;
    int compact = w < 526;
    int back = compact ? 52 : 64, forward = compact ? 78 : 88, up = compact ? 36 : 50,
        folder = compact ? 62 : 78;
    int gap = compact ? 4 : 6, pos = x;
    desk_button_configure(&b->back, (struct desk_rect){pos, y, back, 32}, b->position > 0);
    pos += back + gap;
    desk_button_configure(&b->forward, (struct desk_rect){pos, y, forward, 32},
                          b->position + 1 < b->length);
    pos += forward + gap;
    desk_button_configure(&s->up, (struct desk_rect){pos, y, up, 32}, 1);
    pos += up + gap;
    desk_button_configure(&s->folder, (struct desk_rect){pos, y, folder, 32}, 1);
    desk_tabs_configure(&b->mode, (struct desk_rect){x + w - 216, y, 216, 32}, 1);
    int field = SDL_clamp(w / 4, 94, 240);
    desk_edit_configure(&s->query, (struct desk_rect){x + w - field - 94, y + 38, field, 30},
                        a->theme.body, 1);
    desk_button_configure(&s->go, (struct desk_rect){x + w - 88, y + 38, 88, 30}, 1);
    navigation_layout(a, (struct desk_rect){x, y + 38, SDL_max(0, s->query.frame.x - x - 50), 30});
    int bottom = y + area.h - 32;
    desk_edit_configure(&s->name, (struct desk_rect){x + 56, bottom, w - 350, 32}, a->theme.body, 1);
    desk_button_configure(&s->create, (struct desk_rect){x + w - 288, bottom, 110, 32}, 1);
    desk_button_configure(&s->rename, (struct desk_rect){x + w - 172, bottom, 94, 32}, 1);
    struct desk_rect content = {x, y + 74, w, area.h - 112};
    desk_button_configure(&b->more, (struct desk_rect){x + w - 72, bottom, 72, 32}, 1);
    desk_list_configure(&s->list, (struct desk_rect){0}, 0);
    configure_columns(b, &content);
    configure_grid(a, content);
    if (a->ui.focus < 0)
        desk_ui_focus(&a->ui, GRID);
}

static void draw(win_app *a, struct desk_canvas *c) {
    struct browser *b = a->data;
    state *s = &b->files;
    navigation_draw(a, c);
    win_label(a, c, (struct desk_rect){s->query.frame.x - 44, s->query.frame.y + 5, 44, 24}, "Find");
    win_label(a, c, (struct desk_rect){s->name.frame.x - 56, s->name.frame.y + 5, 54, 24}, "Name");
}

static void listing_failed(win_app *a) {
    struct browser *b = a->data;
    if (b->length)
        memcpy(b->files.directory, b->history[b->position].path, sizeof b->files.directory);
    b->pending = -1;
    win_status(a, "Could not read the folder");
}
static void listing_begin(win_app *a) {
    struct browser *b = a->data;
    if (b->editing_location)
        navigation_close(a);
    state *s = &b->files;
    struct location *here = &b->history[b->position];
    if (b->length) {
        if (b->pending < 0 && same_path(here->path, s->directory)) {
            for (int i = 0; i < s->count; i++)
                if (b->picked[i]) {
                    char *name = SDL_strdup(s->items[i].label);
                    if (name)
                        b->restore[b->saved++] = name;
                }
        }
        SDL_strlcpy(
            here->selected,
            s->list.selected >= 0 && b->picked[s->list.selected] ? s->items[s->list.selected].label : "",
            sizeof here->selected);
        SDL_strlcpy(here->filter, s->query_text.data, sizeof here->filter);
        here->mode = (int)desk_tabs_selected(&b->mode);
        here->sort = b->sort;
        here->descending = b->descending;
        here->offset = b->grid.collection.offset;
    }
    if (b->pending >= 0 || !b->length || !same_path(here->path, s->directory)) {
        if (b->pending >= 0)
            b->position = b->pending;
        else {
            if (b->length && ++b->position == HISTORY) {
                memmove(b->history, b->history + 1, (HISTORY - 1) * sizeof *here);
                b->position--;
            }
            b->length = b->position + 1;
            struct location *next = &b->history[b->position];
            memset(next, 0, sizeof *next);
            memcpy(next->path, s->directory, sizeof next->path);
        }
        const char *filter = b->history[b->position].filter;
        desk_text_buffer_set(&s->query_text, filter, strlen(filter));
        desk_text_buffer_set(&s->name_text, "", 0);
    }
    b->pending = -1;
    s->count = 0;
}
static void listing_end(win_app *a, int limited, int incomplete) {
    struct browser *b = a->data;
    state *s = &b->files;
    struct location *here = &b->history[b->position];
    sort_entries(s, b->sort, b->descending);
    desk_list_set_items(&s->list, s->items, s->count);
    for (int i = 0; i < s->count; i++)
        if (!strcmp(s->items[i].label, here->selected)) {
            desk_list_select(&s->list, i);
            break;
        }
    memset(b->picked, 0, sizeof b->picked);
    if (s->list.selected >= 0)
        b->picked[s->list.selected] = 1;
    while (b->saved) {
        char *name = b->restore[--b->saved];
        for (int i = 0; i < s->count; i++)
            if (!strcmp(s->items[i].label, name)) {
                b->picked[i] = 1;
                if (s->list.selected < 0)
                    desk_list_select(&s->list, i);
                break;
            }
        SDL_free(name);
    }
    b->anchor = s->list.selected;
    if (a->body.w) {
        win_layout(a);
        if (here->mode == (int)desk_tabs_selected(&b->mode) && here->sort == b->sort &&
            here->descending == b->descending) {
            desk_collection_view_scroll(&b->grid, here->offset - b->grid.collection.offset);
        }
    }
    win_status(a, "%d item%s%s", s->count, s->count == 1 ? "" : "s",
               incomplete ? " (some entries could not be read)"
               : limited  ? " (limit reached)"
                          : "");
}

#include "files_selection.h"
static int browser_init(win_app *a) {
    static const struct desk_tab modes[] = {{1, "Icons", 0}, {2, "List", 0}, {3, "Details", 0}};
    struct browser *b = a->data;
    a->overlay = files_overlay;
    a->group_title = "Sort";
    a->group_first = FM_COLUMN;
    a->group_last = FM_COLUMN + 3;
    b->target = b->anchor = -1;
    b->pending = b->last_click = b->hovered = -1;
    desk_tabs_init(&b->mode);
    desk_text_buffer_init(&b->location_text, b->location_buf, b->location_undo, sizeof b->location_buf);
    desk_edit_init(&b->location_edit, &b->location_text, 0);
    b->crumb_target = b->crumb_hover = -1;
    if (desk_tabs_items(&b->mode, modes, SDL_arraysize(modes)) ||
        win_button(a, BACK, &b->back, "Back") || win_button(a, FORWARD, &b->forward, "Forward") ||
        init(a) || win_button(a, FM_MORE, &b->more, "More") ||
        desk_ui_add(&a->ui, MODE, DESK_CONTROL_TABS, &b->mode, "View") ||
        desk_ui_add(&a->ui, GRID, DESK_CONTROL_COLLECTION, &b->grid, "Files") ||
        desk_ui_add(&a->ui, LOCATION, DESK_CONTROL_EDIT, &b->location_edit, "Location"))
        return -1;
    for (int i = 0; i < 4; i++)
        if (desk_ui_add(&a->ui, FM_COLUMN + i, DESK_CONTROL_BUTTON, &b->columns[i], column_names[i]))
            return -1;
    return 0;
}
static void browser_destroy(win_app *a) {
    struct browser *b = a->data;
    end_gesture(a);
    SDL_SetAtomicInt(&b->job.cancel, 1);
    join_job(&b->job);
    clear_batch(&b->clipboard);
    clear_batch(&b->drag);
    while (b->saved)
        SDL_free(b->restore[--b->saved]);
    free(b->slots);
}

static void history_move(win_app *a, int step) {
    struct browser *b = a->data;
    int pos = b->position + step;
    if (pos < 0 || pos >= b->length)
        return;
    b->pending = pos;
    memcpy(b->files.directory, b->history[pos].path, sizeof b->files.directory);
    refresh(a);
}

static void browser_action(win_app *a, struct desk_action x) {
    struct browser *b = a->data;
    if (x.id == MODE && (x.flags & DESK_WIDGET_CHANGED)) {
        win_layout(a);
        return;
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    if (b->job.thread) {
        win_status(a, "Transfer in progress · Esc cancels");
        return;
    }
    if (x.id >= FM_COLUMN && x.id <= FM_DESC)
        change_sort(a, x.id);
    else if (x.id >= FM_MORE && x.id <= FM_CANCEL)
        run_command(a, x.id);
    else if (x.id == BACK || x.id == FORWARD)
        history_move(a, x.id == BACK ? -1 : 1);
    else if (x.id == 7) {
        if (selection_count(b) != 1) {
            win_status(a, "Select one item to rename");
            return;
        }
        for (int i = 0; i < b->files.count; i++)
            if (b->picked[i]) {
                desk_list_select(&b->files.list, i);
                break;
            }
        action(a, x);
    } else
        action(a, x);
}

static int browser_key(win_app *a, const SDL_Event *e) {
    struct browser *b = a->data;
    struct desk_collection *c = &b->grid.collection;
    SDL_Scancode k = e->key.scancode;
    SDL_Keymod mods = e->key.mod;
    int ctrl = !!(mods & SDL_KMOD_CTRL);
    b->last_click = -1;
    if (ctrl && k == SDL_SCANCODE_L) {
        navigation_edit(a);
        return 1;
    }
    if (b->editing_location && a->ui.focus >= 0 && a->ui.controls[a->ui.focus].id == LOCATION) {
        if (k == SDL_SCANCODE_ESCAPE) {
            navigation_close(a);
            return 1;
        }
        if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) {
            navigation_submit(a);
            return 1;
        }
    }
    if ((mods & SDL_KMOD_ALT) && (k == SDL_SCANCODE_LEFT || k == SDL_SCANCODE_RIGHT)) {
        history_move(a, k == SDL_SCANCODE_LEFT ? -1 : 1);
        return 1;
    }
    if (k == SDL_SCANCODE_F5) {
        refresh(a);
        return 1;
    }
    if (a->ui.focus >= 0 && a->ui.controls[a->ui.focus].kind == DESK_CONTROL_EDIT) {
        return event(a, e);
    }
    unsigned cmd = 0;
    if (ctrl) {
        if (k == SDL_SCANCODE_A)
            cmd = FM_ALL;
        if (k == SDL_SCANCODE_C)
            cmd = FM_COPY;
        if (k == SDL_SCANCODE_X)
            cmd = FM_CUT;
        if (k == SDL_SCANCODE_V)
            cmd = FM_PASTE;
    }
    if (k == SDL_SCANCODE_F2)
        cmd = FM_RENAME;
    if (k == SDL_SCANCODE_APPLICATION)
        cmd = FM_MORE;
    if (cmd) {
        if (!e->key.repeat)
            run_command(a, cmd);
        return 1;
    }
    if (a->ui.focus < 0 || a->ui.controls[a->ui.focus].id != GRID)
        return 0;
    if (k == SDL_SCANCODE_ESCAPE) {
        choose_index(a, -1, 0, 0);
        return 1;
    }
    if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) {
        if (c->has_focus && !selection_count(b))
            choose_index(a, (int)c->focus_id - 1, 0, 0);
        if (!e->key.repeat)
            run_command(a, FM_OPEN);
        return 1;
    }
    int space = k == SDL_SCANCODE_SPACE;
    if (space || k == SDL_SCANCODE_HOME || k == SDL_SCANCODE_END || k == SDL_SCANCODE_PAGEUP ||
        k == SDL_SCANCODE_PAGEDOWN || (k >= SDL_SCANCODE_RIGHT && k <= SDL_SCANCODE_UP)) {
        if (!space) {
            struct srv_key_event key = {.usage = k, .flags = SRV_KEY_DOWN_EVENT};
            desk_collection_key(c, &key);
            b->files.list.typeahead_length = 0;
        }
        if (c->has_focus && (!space || !e->key.repeat))
            choose_index(a, (int)c->focus_id - 1, mods, ctrl && !space && !(mods & SDL_KMOD_SHIFT));
        return 1;
    }
    if (!(mods & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) && e->key.key >= 33 &&
        e->key.key <= 126) {
        // Reuse the platform list's incremental name search in both views.
        struct desk_list *l = &b->files.list;
        struct srv_key_event key = {
            .codepoint = e->key.key, .flags = SRV_KEY_DOWN_EVENT, .time_us = SDL_GetTicksNS() / 1000};
        l->enabled = l->focused = 1;
        unsigned change = desk_list_key(l, &key);
        l->enabled = l->focused = 0;
        if (change & DESK_WIDGET_CHANGED)
            choose_index(a, l->selected, 0, 0);
        return 1;
    }
    return 0;
}

static void begin_pointer(win_app *a, int x, int y, int i, int right) {
    struct browser *b = a->data;
    desk_ui_focus(&a->ui, GRID);
    b->files.list.typeahead_length = 0;
    if (right) {
        if (i < 0 || !b->picked[i])
            choose_index(a, i, 0, 0);
        file_commands(a, x, y, 0, 0);
        b->last_click = -1;
        return;
    }
    b->pressed = i;
    b->mods = SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    b->collapse = i >= 0 && b->picked[i] && !b->mods;
    b->band = i < 0;
    if (!b->collapse && !(b->band && b->mods))
        choose_index(a, i, b->mods, 0);
    memcpy(b->before, b->picked, sizeof b->before);
    b->start_x = x;
    b->start_y = y + b->grid.collection.offset;
    b->scroll_at = SDL_GetTicks();
    a->pointer_capture = 1;
    if (!a->smoke)
        SDL_CaptureMouse(true);
}
static void continue_pointer(win_app *a, int x, int y, int up) {
    struct browser *b = a->data;
    b->x = x;
    b->y = y;
    if (!b->dragging &&
        (SDL_abs(x - b->start_x) > 5 || SDL_abs(y + b->grid.collection.offset - b->start_y) > 5)) {
        b->last_click = -1;
        if (!b->band && (!b->picked[b->pressed] || !snapshot(a, &b->drag, 0))) {
            end_gesture(a);
            return;
        }
        b->dragging = 1;
    }
    if (b->dragging) {
        track_drag(a);
        navigation_drag(a, x, y);
    }
    if (!up)
        return;
    int i = b->pressed;
    if (b->dragging) {
        int target = b->target, crumb = b->crumb_target;
        if (b->band) {
            for (int n = 0; n < b->files.count; n++)
                if (b->picked[n]) {
                    b->anchor = n;
                    desk_list_select(&b->files.list, n);
                    b->grid.collection.has_focus = 1;
                    b->grid.collection.focus_id = n + 1;
                    break;
                }
        }
        end_gesture(a);
        if (crumb >= 0 || target >= 0) {
            if (crumb >= 0)
                navigation_drop_path(b, crumb);
            else
                memcpy(b->drop_folder, entry_path(b, target), sizeof b->drop_folder);
            file_commands(a, x, y, 0, 1);
        } else
            clear_batch(&b->drag);
        return;
    }
    end_gesture(a);
    if (i < 0 || b->mods || i != hit_item(b, x, y)) {
        b->last_click = -1;
        return;
    }
    if (b->collapse)
        choose_index(a, i, 0, 0);
    uint64_t now = SDL_GetTicks();
    int open = b->last_click == i && now - b->clicked_at <= 400;
    b->clicked_at = now;
    b->last_click = open ? -1 : i;
    if (open)
        run_command(a, FM_OPEN);
}
static int browser_event(win_app *a, const SDL_Event *e) {
    struct browser *b = a->data;
    struct desk_collection *grid = &b->grid.collection;
    int key = e->type == SDL_EVENT_KEY_DOWN;
    int move = e->type == SDL_EVENT_MOUSE_MOTION;
    int down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    int up = e->type == SDL_EVENT_MOUSE_BUTTON_UP;
    int escape = key && e->key.scancode == SDL_SCANCODE_ESCAPE;
    if (b->job.thread) {
        if (escape) {
            SDL_SetAtomicInt(&b->job.cancel, 1);
            win_status(a, "Cancelling transfer…");
        }
        return key || down || up || e->type == SDL_EVENT_TEXT_INPUT;
    }
    if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_MOUSE_LEAVE ||
        e->type == SDL_EVENT_MOUSE_WHEEL) {
        b->last_click = b->hovered = -1;
        a->dirty = 1;
    }
    if (a->pointer_capture) {
        if (escape || e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_RESIZED) {
            if (b->band)
                memcpy(b->picked, b->before, sizeof b->picked);
            end_gesture(a);
            clear_batch(&b->drag);
            selection_status(a);
            return escape;
        }
        if (key || e->type == SDL_EVENT_MOUSE_WHEEL || down)
            return 1;
    }
    if (key && !desk_ui_captured(&a->ui))
        return browser_key(a, e);
    if (move || down || up) {
        int x = (int)((move ? e->motion.x : e->button.x) / a->host.coordinate_scale);
        int y = (int)((move ? e->motion.y : e->button.y) / a->host.coordinate_scale);
        if (a->pointer_capture) {
            if (move || (up && e->button.button == SDL_BUTTON_LEFT))
                continue_pointer(a, x, y, up);
            return 1;
        }
        if (desk_ui_captured(&a->ui))
            return 0;
        if (move && !b->editing_location) {
            int hover = -1;
            for (int k = 0; k < b->crumb_count; k++)
                if (b->crumbs[k].frame.w && desk_widget_contains(b->crumbs[k].frame, x, y)) {
                    hover = k;
                    break;
                }
            if (hover != b->crumb_hover) {
                b->crumb_hover = hover;
                a->dirty = 1;
            }
        }
        if (down && e->button.button == SDL_BUTTON_LEFT) {
            if (navigation_click(a, x, y))
                return 1;
            if (b->editing_location && !desk_widget_contains(b->location_edit.frame, x, y))
                navigation_close(a);
        }
        int i = hit_item(b, x, y);
        if (i != b->hovered) {
            b->hovered = i;
            a->dirty = 1;
        }
        if (i != b->last_click)
            b->last_click = -1;
        if (down && desk_widget_contains(grid->frame, x, y) &&
            (e->button.button == SDL_BUTTON_LEFT || e->button.button == SDL_BUTTON_RIGHT)) {
            // Leave cell gutters free for a marquee even in a full grid.
            int hit = desk_collection_hit(grid, x, y);
            if (i >= 0 && icons(b) &&
                !desk_widget_contains(desk_widget_inset(grid->slots[hit].frame, 4), x, y))
                i = -1;
            begin_pointer(a, x, y, i, e->button.button == SDL_BUTTON_RIGHT);
            return 1;
        }
    }
    return 0;
}

static void browser_tick(win_app *a, uint64_t ms) {
    struct browser *b = a->data;
    struct file_job *job = &b->job;
    if (job->thread && !SDL_GetAtomicInt(&job->finished)) {
        int done = SDL_GetAtomicInt(&job->completed);
        if (job->reported != done && !SDL_GetAtomicInt(&job->cancel)) {
            job->reported = done;
            win_status(a, "%s · %d of %d complete · Esc cancels", job->batch.move ? "Moving" : "Copying",
                       done, job->batch.count);
        }
    } else if (job->thread) {
        int total = job->batch.count, move = job->batch.move;
        int done = SDL_GetAtomicInt(&job->completed);
        char name[WIN_PATH] = "";
        if (done < total) {
            const path_char *base = job->batch.entries[done].path;
            for (const path_char *p = base; *p; p++)
                if (*p == TSEP)
                    base = p + 1;
#ifdef _WIN32
            win_utf8(base, name, sizeof name);
#else
            SDL_strlcpy(name, base, sizeof name);
#endif
        }
        join_job(job);
        refresh(a);
        if (done == total)
            win_status(a, "%s %d item%s", move ? "Moved" : "Copied", done, done == 1 ? "" : "s");
        else
            win_status(a, "%d/%d done · %s %s", done, total, job->error[0] ? job->error : "Cancelled.",
                       name);
    }
    if (b->drag.count && !a->pointer_capture && !desk_ui_flyout_active(&a->ui))
        clear_batch(&b->drag);
    if (b->dragging && ms >= b->scroll_at) {
        b->scroll_at = ms + 50;
        struct desk_rect r = b->grid.collection.frame;
        int delta = b->y < r.y + 16 ? -16 : b->y >= r.y + r.h - 16 ? 16 : 0;
        if (delta) {
            desk_collection_view_scroll(&b->grid, delta);
            track_drag(a);
        }
    }
}
#include "files_transfer_test.h"
#include "files_interaction_test.h"
#include "files_metadata_test.h"
#include "files_details_test.h"
#include "files_navigation_test.h"

static int browser_test(win_app *a) {
    struct browser *b = a->data;
    state *s = &b->files;
    if (test(a) || transfer_test(a) || files_metadata_test(a))
        return 1; // Platform-specific create, rename and collision checks.
    char dir[WIN_PATH], path[WIN_PATH];
    if (snprintf(dir, sizeof dir, "%sSamples", a->prefs) >= WIN_PATH || !SDL_CreateDirectory(dir))
        return 1;
    const char *const samples[] = {
        "Photos",          "Projects",
        "Archive",         "Beach.png",
        "Café notes.txt",  "Design.md",
        "Family trip.jpg", "Long filename to test wrapping and truncation.txt",
        "Notes.txt",       "Poster.bmp",
        "Schedule.pdf",    "Sketch.app",
        "Summer.jpeg",     "Winter.png",
        "Work.txt"};
    for (unsigned i = 0; i < SDL_arraysize(samples); i++) {
        if (snprintf(path, sizeof path, "%s/%s", dir, samples[i]) >= WIN_PATH ||
            !(i < 3 ? SDL_CreateDirectory(path) : SDL_SaveFile(path, "sample", 6)))
            return 1;
    }
    open_path(a, dir);
    struct desk_collection *grid = &b->grid.collection;
    if (!icons(b) || s->count != (int)SDL_arraysize(samples) || grid->used < 4 ||
        strcmp(s->items[0].label, "Archive") || !s->items[2].folder || s->items[3].folder ||
        win_click(a, grid->slots[1].frame) || s->list.selected != 1 || win_capture(a, "icons") ||
        win_click(a, desk_tabs_item_rect(&b->mode, 1)) || icons(b) || s->list.selected != 1 ||
        win_capture(a, "list") || win_click(a, desk_tabs_item_rect(&b->mode, 0)) || !icons(b) ||
        !desk_collection_selected(grid, 2))
        return 1;
    if (win_click(a, grid->slots[0].frame) || win_click(a, grid->slots[0].frame) || s->count != 0 ||
        win_capture(a, "empty") || win_click(a, b->back.frame) || s->list.selected != 0 ||
        win_click(a, b->forward.frame) || s->count != 0 || win_key(a, SDL_SCANCODE_LEFT, SDL_KMOD_ALT) ||
        s->list.selected != 0)
        return 1;
    if (win_resize_test(a, 504, 416) || !grid->used || win_click(a, grid->slots[0].frame) ||
        win_key(a, SDL_SCANCODE_RIGHT, 0) || s->list.selected != 1 ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || s->count != 0 || win_click(a, b->back.frame) ||
        s->list.selected != 1)
        return 1;
    desk_ui_focus(&a->ui, GRID);
    if (win_key(a, SDL_SCANCODE_END, 0) || s->list.selected != s->count - 1 || grid->offset <= 0 ||
        win_key(a, SDL_SCANCODE_F5, 0) || s->list.selected != s->count - 1 || grid->offset <= 0 ||
        win_key(a, SDL_SCANCODE_HOME, 0) || s->list.selected != 0 || grid->offset != 0 ||
        win_capture(a, "small-icons"))
        return 1;
    // The selected path survives filtering even when its sorted index changes.
    if (win_click(a, grid->slots[2].frame) || win_click(a, s->query.frame) || win_text(a, "Projects") ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || s->count != 1 || s->list.selected != 0 ||
        strcmp(s->items[0].label, "Projects"))
        return 1;
    desk_text_buffer_set(&s->query_text, "", 0);
    if (win_click(a, s->go.frame) || s->list.selected != 2 || !desk_collection_selected(grid, 3))
        return 1;
    return files_interaction_test(a) || files_details_test(a) || files_navigation_test(a);
}
const win_spec app_spec = {"Files",
                           sizeof(struct browser),
                           browser_init,
                           layout,
                           draw,
                           browser_action,
                           browser_event,
                           browser_tick,
                           open_path,
                           NULL,
                           browser_destroy,
                           browser_test};
