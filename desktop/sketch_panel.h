// The stack is stored bottom first, with the topmost layer in the first row.
static int layer_row(void *ctx, int32_t row, int32_t col, struct desk_collection_item *item) {
    struct sketch *s = ((win_app *)ctx)->data;
    int n = s->doc.width ? layer_current(&s->doc)->count : 1;
    if (col || row >= n)
        return 0;
    *item = (struct desk_collection_item){(uint64_t)(n - row), 0};
    return 1;
}
static void layer_row_draw(void *ctx, struct desk_canvas *c, const struct desk_collection_slot *slot,
                           int selected, int focused) {
    win_app *a = ctx;
    struct sketch *s = a->data;
    int index = (int)slot->item.id - 1;
    struct layer background = {"Background", 1, 100, s->bitmap.pixels};
    struct layer *layer = s->doc.width ? &layer_current(&s->doc)->layers[index] : &background;
    struct desk_rect r = slot->frame;
    if (selected)
        desk_theme_selection(c, r, &a->theme);
    if (focused)
        desk_rectangle(c, r, (struct desk_paint_style){0, a->theme.accent, 1, 0});
    int w = s->bitmap.width, h = s->bitmap.height;
    int tw = SDL_max(1, SDL_min(40, 32 * w / h)), th = SDL_max(1, SDL_min(32, 40 * h / w));
    int x = r.x + 6 + (40 - tw) / 2, y = r.y + (r.h - th) / 2;
    desk_fill(c, (struct desk_rect){x - 1, y - 1, tw + 2, th + 2}, a->theme.border);
    const uint32_t *pixels = selected ? s->bitmap.pixels : layer->pixels;
    for (int j = 0; j < th; j++)
        for (int i = 0; i < tw; i++) {
            uint32_t p = pixels[(j * h / th) * w + i * w / tw];
            uint32_t bg = ((i / 4 + j / 4) & 1) ? 0xffffff : 0xced5dd;
            if ((p >> 24) != 255) {
                unsigned alpha = p >> 24;
                uint32_t mixed = 0;
                for (int k = 0; k < 24; k += 8)
                    mixed |= ((((p >> k) & 255) * alpha + ((bg >> k) & 255) * (255 - alpha) + 127) / 255)
                             << k;
                p = mixed;
            }
            desk_fill(c, (struct desk_rect){x + i, y + j, 1, 1}, p & 0xffffff);
        }
    char info[32];
    snprintf(info, sizeof info, layer->visible ? "%d%%" : "Hidden", layer->opacity);
    desk_label_ellipsis(c, (struct desk_rect){r.x + 54, r.y + (r.h - 39) / 2, r.w - 59, 19},
                        a->theme.body, layer->name, a->theme.text);
    desk_label_ellipsis(c, (struct desk_rect){r.x + 54, r.y + (r.h - 39) / 2 + 19, r.w - 59, 19},
                        a->theme.body, info, a->theme.muted);
}
static int panel_init(win_app *a) {
    struct sketch *s = a->data;
    desk_slider_init(&s->opacity);
    desk_text_buffer_init(&s->name_text, s->name_buf, s->name_undo, sizeof s->name_buf);
    desk_edit_init(&s->name, &s->name_text, 0);
    desk_collection_init(&s->rows.collection, s->slots, SDL_arraysize(s->slots), &s->selected, 1,
                         layer_row, NULL, a);
    s->rows.draw = layer_row_draw;
    return win_button(a, SK_ADD, &s->add_layer, "Add") ||
           win_button(a, SK_VISIBILITY, &s->visibility, s->visibility_label) ||
           win_button(a, SK_MANAGE, &s->manage, "Manage") ||
           desk_ui_add(&a->ui, SK_ROWS, DESK_CONTROL_COLLECTION, &s->rows, "Layers") ||
           desk_ui_add(&a->ui, SK_OPACITY, DESK_CONTROL_SLIDER, &s->opacity, "Opacity") ||
           desk_ui_add(&a->ui, SK_NAME, DESK_CONTROL_EDIT, &s->name, "Layer name");
}
static void panel_layout(win_app *a, struct desk_rect *canvas) {
    struct sketch *s = a->data;
    a->tool_items[SK_LAYERS - 1].flags = s->panel ? DESK_MENU_CHECKED : 0;
    struct desk_rect zero = {0};
    if (!s->panel) {
        desk_button_configure(&s->add_layer, zero, 0);
        desk_button_configure(&s->visibility, zero, 0);
        desk_button_configure(&s->manage, zero, 0);
        desk_slider_configure(&s->opacity, zero, 0);
        desk_edit_configure(&s->name, zero, a->theme.body, 0);
        s->rows = (struct desk_collection_view){0};
        return;
    }
    struct layer_stack *stack = layer_current(&s->doc);
    struct layer *layer = active_layer(s);
    int count = stack ? stack->count : 1, active = stack ? stack->active : 0;
    int width = SDL_clamp(canvas->w / 3, 210, 248);
    int x = canvas->x + canvas->w - width, y = canvas->y, h = canvas->h;
    canvas->w -= width + 8;
    s->panel_frame = (struct desk_rect){x, y, width, h};
    SDL_strlcpy(s->visibility_label, !layer || layer->visible ? "Hide" : "Show",
                sizeof s->visibility_label);
    desk_button_configure(&s->add_layer, (struct desk_rect){x, y + 29, 54, 30}, count < SK_MAX_LAYERS);
    desk_button_configure(&s->visibility, (struct desk_rect){x + 58, y + 29, width - 144, 30}, 1);
    desk_button_configure(&s->manage, (struct desk_rect){x + width - 82, y + 29, 82, 30}, 1);
    if (!s->rows.draw) {
        desk_collection_init(&s->rows.collection, s->slots, SDL_arraysize(s->slots), &s->selected, 1,
                             layer_row, NULL, a);
        s->rows.draw = layer_row_draw;
    }
    struct desk_rect items = {x, y + 64, width, h - 120};
    int row_height = SDL_clamp((items.h - 2) / 3, 39, 50);
    if (desk_collection_view_configure(&s->rows, items, count, 1, row_height, 1))
        a->failed = 1;
    desk_collection_select(&s->rows.collection, active + 1, 0);
    desk_collection_focus(&s->rows.collection, active + 1);
    desk_slider_set(&s->opacity, layer ? layer->opacity : 100);
    desk_slider_configure(&s->opacity, s->renaming ? zero : (struct desk_rect){x, y + h - 25, width, 24},
                          !s->renaming);
    desk_edit_configure(&s->name, s->renaming ? (struct desk_rect){x, y + h - 30, width, 30} : zero,
                        a->theme.body, s->renaming);
}
static void panel_draw(win_app *a, struct desk_canvas *c) {
    struct sketch *s = a->data;
    if (!s->panel)
        return;
    struct desk_rect r = s->panel_frame;
    char label[64];
    int n = s->doc.width ? layer_current(&s->doc)->count : 1;
    snprintf(label, sizeof label, "Layers   %d / %d", n, SK_MAX_LAYERS);
    desk_text(c, a->theme.heading, r.x + 1, r.y, label, a->theme.text);
    snprintf(label, sizeof label, "Opacity   %d%%", s->opacity.value);
    desk_text(c, a->theme.body, r.x + 2, r.y + r.h - 52, s->renaming ? "Name · Enter to apply" : label,
              a->theme.text);
}
static void panel_menu(win_app *a) {
    struct sketch *s = a->data;
    struct layer_stack *stack = layer_current(&s->doc);
    int n = stack ? stack->count : 1, i = stack ? stack->active : 0;
    struct desk_menu_item items[] = {
        {SK_RENAME, 0, "Rename", "F2"},
        {SK_DUPLICATE, n >= SK_MAX_LAYERS ? DESK_MENU_DISABLED : 0, "Duplicate", ""},
        {SK_UP, i + 1 == n ? DESK_MENU_DISABLED : 0, "Move up", ""},
        {SK_DOWN, !i ? DESK_MENU_DISABLED : 0, "Move down", ""},
        {0, DESK_MENU_SEPARATOR, "", ""},
        {SK_DELETE, n <= 1 ? DESK_MENU_DISABLED : 0, "Delete layer", ""}};
    struct desk_rect r = s->manage.frame;
    desk_flyout_open(&a->overflow, items, SDL_arraysize(items), NULL, 0, r.x, r.y + r.h, a->menu.bounds,
                     a->theme.body, 1);
    a->dirty = 1;
}
static void panel_edit_name(win_app *a) {
    struct sketch *s = a->data;
    const char *name = s->doc.width ? active_layer(s)->name : "Background";
    desk_text_buffer_set(&s->name_text, name, strlen(name));
    s->renaming = 1;
    win_layout(a);
    desk_ui_focus(&a->ui, SK_NAME);
    desk_text_buffer_select(&s->name_text, 0, s->name_text.length);
}
static void panel_change(win_app *a, int command, int value, const char *name) {
    struct sketch *s = a->data;
    if (!start_project(s) || !layer_change(&s->doc, command, value, name)) {
        win_status(a, "Could not change layer");
        win_layout(a);
        return;
    }
    s->renaming = 0;
    load_active(s);
    win_layout(a);
    win_status(a, "%s · Save keeps layers, Export PNG flattens", active_layer(s)->name);
}
static void panel_action(win_app *a, struct desk_action x) {
    struct sketch *s = a->data;
    if (x.id == SK_ROWS) {
        struct desk_collection *c = &s->rows.collection;
        if (s->doc.width && c->has_focus &&
            c->focus_id != (uint64_t)layer_current(&s->doc)->active + 1 &&
            layer_select(&s->doc, (int)c->focus_id - 1)) {
            s->renaming = 0;
            load_active(s);
            win_layout(a);
            win_status(a, "Active layer · %s", active_layer(s)->name);
        }
        return;
    }
    if (x.id == SK_OPACITY) {
        if (!s->opacity.dragging && (x.flags & (DESK_WIDGET_CHANGED | DESK_WIDGET_ACTIVATED)) &&
            s->opacity.value != (s->doc.width ? active_layer(s)->opacity : 100))
            panel_change(a, L_OPACITY, s->opacity.value, NULL);
        return;
    }
    if (x.id == SK_NAME) {
        if (x.flags & DESK_EDIT_SUBMIT) {
            if (!layer_name_valid(s->name_text.data))
                win_status(a, "Enter a valid layer name");
            else
                panel_change(a, L_RENAME, 0, s->name_text.data);
        }
        return;
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    switch (x.id) {
    case SK_ADD:
        panel_change(a, L_ADD, 0, NULL);
        break;
    case SK_VISIBILITY:
        panel_change(a, L_VISIBLE, s->doc.width ? !active_layer(s)->visible : 0, NULL);
        break;
    case SK_MANAGE:
        panel_menu(a);
        break;
    case SK_UP:
        panel_change(a, L_UP, 0, NULL);
        break;
    case SK_DOWN:
        panel_change(a, L_DOWN, 0, NULL);
        break;
    case SK_DUPLICATE:
        panel_change(a, L_DUPLICATE, 0, NULL);
        break;
    case SK_DELETE:
        panel_change(a, L_DELETE, 0, NULL);
        break;
    case SK_RENAME:
        panel_edit_name(a);
        break;
    }
}
