// The four headers share their bounds with the cells below them. Leave the
// scrollbar out of the text area, even at the minimum window width.
static const char *const column_names[] = {"Name", "Type", "Size", "Modified"};

static int details(struct browser *b) { return desk_tabs_selected(&b->mode) == 3; }

static void configure_columns(struct browser *b, struct desk_rect *content) {
    int w = content->w - 18;
    int compact = w < 620;
    int type = compact ? 84 : SDL_min(164, w / 5);
    int size = compact ? 82 : 108;
    int modified = compact ? 112 : 182;
    int widths[] = {w - type - size - modified, type, size, modified + 18};
    int x = content->x;
    for (int i = 0; i < 4; i++) {
        struct desk_rect r = {x, content->y, widths[i], 28};
        desk_button_configure(&b->columns[i], details(b) ? r : (struct desk_rect){0}, details(b));
        x += widths[i];
    }
    if (details(b)) {
        content->y += 28;
        content->h -= 28;
    }
}

static void draw_details(win_app *a, struct desk_canvas *c, int index, struct desk_rect row,
                         int selected) {
    struct browser *b = a->data;
    state *s = &b->files;
    char size[32], date[32];
    entry_size(s, index, size, sizeof size);
    entry_modified(s, index, date, sizeof date);
    if (row.w < 620 && strlen(date) > 10)
        date[10] = 0;
    const char *values[] = {s->items[index].label, entry_type(s, index), size, date};
    for (int col = 0; col < 4; col++) {
        struct desk_rect r = b->columns[col].frame;
        r.y = row.y + ((row.h - a->theme.body->line_height) / 2);
        r.h = a->theme.body->line_height;
        int right = SDL_min(row.x + row.w, r.x + r.w) - 6;
        r.x += col == SORT_NAME ? 36 : 5;
        if (col == SORT_SIZE)
            r.x = SDL_max(r.x, right - desk_text_width(a->theme.body, size));
        r.w = right - r.x;
        desk_label_ellipsis(c, r, a->theme.body, values[col],
                            selected || col == SORT_NAME ? a->theme.text : a->theme.muted);
    }
}

static void sort_indicator(win_app *a, struct desk_canvas *c) {
    struct browser *b = a->data;
    if (!details(b))
        return;
    struct desk_rect r = b->columns[b->sort].frame;
    for (int i = 0; i < 5; i++)
        desk_fill(c,
                  (struct desk_rect){r.x + r.w - 13 - i, r.y + r.h / 2 + (b->descending ? 2 - i : i - 2),
                                     2 * i + 1, 1},
                  a->theme.accent);
}

static void sort_choices(struct browser *b) {
    for (int i = 0; i < 4; i++) {
        struct desk_menu_item *item = &b->sort_menu[i];
        item->id = FM_COLUMN + i;
        item->flags = i == b->sort ? DESK_MENU_CHECKED : 0;
        SDL_strlcpy(item->label, column_names[i], sizeof item->label);
    }
    b->sort_menu[4] = (struct desk_menu_item){0, DESK_MENU_SEPARATOR, "", ""};
    b->sort_menu[5] =
        (struct desk_menu_item){FM_ASC, b->descending ? 0 : DESK_MENU_CHECKED, "Ascending", ""};
    b->sort_menu[6] =
        (struct desk_menu_item){FM_DESC, b->descending ? DESK_MENU_CHECKED : 0, "Descending", ""};
    b->sort_submenu = (struct desk_flyout_submenu){FM_SORT, b->sort_menu, SDL_arraysize(b->sort_menu)};
}

// Project the focus, range anchor and selection into the new display order
// using the enumeration IDs. Sorting never reopens the directory.
static void change_sort(win_app *a, unsigned id) {
    struct browser *b = a->data;
    state *s = &b->files;
    int focused = s->list.selected >= 0 ? (int)s->items[s->list.selected].id : -1;
    int anchor = b->anchor >= 0 ? (int)s->items[b->anchor].id : -1;
    unsigned char selected[MAX_ROWS] = {0};
    for (int i = 0; i < s->count; i++)
        selected[s->items[i].id] = b->picked[i];
    if (id == FM_ASC || id == FM_DESC)
        b->descending = id == FM_DESC;
    else {
        int key = (int)id - FM_COLUMN;
        b->descending = key == b->sort ? !b->descending : key == SORT_SIZE || key == SORT_MODIFIED;
        b->sort = key;
    }
    sort_entries(s, b->sort, b->descending);
    desk_list_set_items(&s->list, s->items, s->count);
    for (int i = 0; i < s->count; i++) {
        int row = (int)s->items[i].id;
        b->picked[i] = selected[row];
        if (row == focused)
            desk_list_select(&s->list, i);
        if (row == anchor)
            b->anchor = i;
    }
    b->grid.collection.offset = 0;
    win_layout(a);
    win_status(a, "Sorted by %s · %s", column_names[b->sort],
               b->descending ? "descending" : "ascending");
}
