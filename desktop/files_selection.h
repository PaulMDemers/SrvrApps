// Selection lives in display order. The current index in the platform list
// remains the single target for Open and Rename.
static int selection_count(const struct browser *b) {
    int n = 0;
    for (int i = 0; i < b->files.count; i++)
        n += b->picked[i];
    return n;
}
static void selection_status(win_app *a) {
    struct browser *b = a->data;
    sync_selection(b);
    int count = selection_count(b);
    if (!count)
        win_status(a, "%d item%s", b->files.count, b->files.count == 1 ? "" : "s");
    else if (count == 1) {
        for (int i = 0; i < b->files.count; i++)
            if (b->picked[i]) {
                win_status(a, "%s", b->files.items[i].label);
                break;
            }
    } else
        win_status(a, "%d selected · drag to a folder or use More", count);
}

static void choose_index(win_app *a, int index, SDL_Keymod mods, int focus_only) {
    struct browser *b = a->data;
    struct desk_collection *c = &b->grid.collection;
    if (index >= b->files.count)
        return;
    if (index < 0) {
        memset(b->picked, 0, sizeof b->picked);
        b->anchor = -1;
    } else {
        if (!focus_only) {
            if (mods & SDL_KMOD_SHIFT) {
                if (b->anchor < 0)
                    b->anchor = b->files.list.selected >= 0 ? b->files.list.selected : 0;
                if (!(mods & SDL_KMOD_CTRL))
                    memset(b->picked, 0, sizeof b->picked);
                for (int i = SDL_min(index, b->anchor); i <= SDL_max(index, b->anchor); i++)
                    b->picked[i] = 1;
            } else {
                if (!(mods & SDL_KMOD_CTRL))
                    memset(b->picked, 0, sizeof b->picked);
                b->picked[index] ^= 1;
                b->anchor = index;
            }
        }
        desk_collection_focus(c, index + 1);
    }
    desk_list_select(&b->files.list, index);
    selection_status(a);
}

static const path_char *entry_path(struct browser *b, int i) {
    return b->files.paths[b->files.items[i].id];
}
static int snapshot(win_app *a, struct file_batch *target, int move) {
    struct browser *b = a->data;
    int n = selection_count(b);
    if (!n) {
        win_status(a, "Select items first");
        return 0;
    }
    struct file_batch next = {calloc(n, sizeof(struct source_entry)), 0, move};
    if (!next.entries) {
        win_status(a, "Not enough memory for selection");
        return 0;
    }
    for (int i = 0; i < b->files.count; i++)
        if (b->picked[i]) {
            struct source_entry *e = &next.entries[next.count++];
            memcpy(e->path, entry_path(b, i), sizeof e->path);
            if (!source_identity(e->path, &e->device, &e->object)) {
                clear_batch(&next);
                win_status(a, "Cannot transfer a link, special file or missing item");
                return 0;
            }
        }
    clear_batch(target);
    *target = next;
    return 1;
}

static void file_commands(win_app *a, int x, int y, int keyboard, int drop) {
    struct browser *b = a->data;
    int n = selection_count(b);
    unsigned no_items = n ? 0 : DESK_MENU_DISABLED;
    struct desk_menu_item normal[] = {
        {FM_OPEN, n == 1 ? 0 : DESK_MENU_DISABLED, "Open", "Enter"},
        {FM_COPY, no_items, "Copy", "Ctrl+C"},
        {FM_CUT, no_items, "Cut", "Ctrl+X"},
        {FM_PASTE, b->clipboard.count ? 0 : DESK_MENU_DISABLED, "Paste here", "Ctrl+V"},
        {FM_ALL, b->files.count ? 0 : DESK_MENU_DISABLED, "Select all", "Ctrl+A"},
        {FM_RENAME, n == 1 ? 0 : DESK_MENU_DISABLED, "Rename", "F2"},
        {0, DESK_MENU_SEPARATOR, "", ""},
        {FM_SORT, 0, "Sort by", ""}};
    sort_choices(b);
    struct desk_menu_item choices[] = {{FM_DROP_COPY, 0, "Copy here", ""},
                                       {FM_DROP_MOVE, 0, "Move here", ""},
                                       {FM_CANCEL, 0, "Cancel", "Esc"}};
    if (desk_flyout_open(
            &a->overflow, drop ? choices : normal, drop ? SDL_arraysize(choices) : SDL_arraysize(normal),
            drop ? NULL : &b->sort_submenu, drop ? 0 : 1, x, y, a->menu.bounds, a->theme.body, keyboard))
        win_status(a, "Could not open file actions");
    a->dirty = 1;
}

static void run_command(win_app *a, unsigned command) {
    struct browser *b = a->data;
    state *s = &b->files;
    int n = selection_count(b);
    switch (command) {
    case FM_MORE:
        file_commands(a, b->more.frame.x, b->more.frame.y + b->more.frame.h, 1, 0);
        break;
    case FM_ALL:
        if (s->count && s->list.selected < 0)
            choose_index(a, 0, 0, 0);
        memset(b->picked, 1, s->count);
        selection_status(a);
        break;
    case FM_COPY:
    case FM_CUT:
        if (snapshot(a, &b->clipboard, command == FM_CUT))
            win_status(a, "%d selected · paste in a folder to %s", n,
                       command == FM_CUT ? "move" : "copy");
        break;
    case FM_PASTE:
        if (!b->clipboard.count)
            win_status(a, "Copy or cut items in this window first");
        else if (start_job(a, &b->job, &b->clipboard, s->directory, b->clipboard.move) &&
                 b->clipboard.move)
            clear_batch(&b->clipboard);
        break;
    case FM_DROP_COPY:
    case FM_DROP_MOVE:
        start_job(a, &b->job, &b->drag, b->drop_folder, command == FM_DROP_MOVE);
        clear_batch(&b->drag);
        break;
    case FM_CANCEL:
        clear_batch(&b->drag);
        break;
    case FM_OPEN:
    case FM_RENAME:
        if (n != 1) {
            win_status(a, "Select one item");
            return;
        }
        for (int i = 0; i < s->count; i++)
            if (b->picked[i]) {
                desk_list_select(&s->list, i);
                if (command == FM_OPEN)
                    action(a, (struct desk_action){LIST, DESK_WIDGET_ACTIVATED});
                else {
                    const char *name = s->items[i].label;
                    if (desk_text_buffer_set(&s->name_text, name, strlen(name)) < 0) {
                        win_status(a, "Name is too long for the editor");
                        return;
                    }
                    desk_ui_focus(&a->ui, 8);
                    s->name_text.anchor = 0;
                    s->name_text.caret = s->name_text.length;
                    desk_edit_reveal(&s->name);
                    win_status(a, "Enter a new name, then choose Rename");
                }
                break;
            }
        break;
    }
}

static int hit_item(struct browser *b, int x, int y) {
    struct desk_collection *c = &b->grid.collection;
    int hit = desk_collection_hit(c, x, y);
    return hit < 0 ? -1 : (int)c->slots[hit].item.id - 1;
}

static void end_gesture(win_app *a) {
    struct browser *b = a->data;
    if (a->pointer_capture) {
        if (!a->smoke)
            SDL_CaptureMouse(false);
        a->pointer_capture = 0;
    }
    b->dragging = b->band = 0;
    b->target = -1;
    b->crumb_target = -1;
    a->dirty = 1;
}

static struct desk_rect band_rect(struct browser *b) {
    int y = b->start_y - b->grid.collection.offset;
    return (struct desk_rect){SDL_min(b->start_x, b->x), SDL_min(y, b->y),
                              SDL_abs(b->x - b->start_x) + 1, SDL_abs(b->y - y) + 1};
}
static void track_drag(win_app *a) {
    struct browser *b = a->data;
    struct desk_collection *c = &b->grid.collection;
    b->target = -1;
    if (b->band) {
        struct desk_rect r = band_rect(b);
        for (int i = 0; i < b->files.count; i++) {
            int k = i % c->columns;
            int left = c->frame.w * k / c->columns;
            struct desk_rect cell = {c->frame.x + left,
                                     c->frame.y + i / c->columns * c->row_height - c->offset,
                                     c->frame.w * (k + 1) / c->columns - left, c->row_height};
            struct desk_rect intersection = desk_intersect(r, desk_widget_inset(cell, 4));
            b->picked[i] = b->before[i] || (intersection.w > 0 && intersection.h > 0);
        }
        selection_status(a);
    } else {
        int i = hit_item(b, b->x, b->y);
        if (i >= 0 && !b->picked[i] && b->files.items[i].folder) {
            int ok = 1;
            for (int k = 0; k < b->drag.count; k++)
                if (!transfer_target(b->drag.entries[k].path, entry_path(b, i))) {
                    ok = 0;
                    break;
                }
            if (ok)
                b->target = i;
        }
    }
    a->dirty = 1;
}
static void files_overlay(win_app *a, struct desk_canvas *c) {
    struct browser *b = a->data;
    sort_indicator(a, c);
    if (!b->dragging)
        return;
    struct desk_rect old = c->clip;
    desk_clip(c, desk_intersect(old, b->grid.collection.frame));
    if (b->band) {
        struct desk_rect r = desk_intersect(band_rect(b), c->clip);
        desk_theme_glass(c, r, a->theme.accent, a->theme.accent, 40, 0);
        desk_rectangle(c, r, (struct desk_paint_style){0, a->theme.accent, 1, 0});
    } else {
        char label[52];
        snprintf(label, sizeof label, "%d item%s", b->drag.count, b->drag.count == 1 ? "" : "s");
        int w = desk_text_width(a->theme.body, label) + 24;
        struct desk_rect r = {SDL_clamp(b->x + 12, c->clip.x, c->clip.x + c->clip.w - w),
                              SDL_clamp(b->y + 16, c->clip.y, c->clip.y + c->clip.h - 32), w, 32};
        desk_theme_glass(c, r, 0x192d49, 0x132237, 239, 8);
        desk_text(c, a->theme.body, r.x + 12, r.y + 6, label, 0xffffff);
    }
    desk_clip(c, old);
}
