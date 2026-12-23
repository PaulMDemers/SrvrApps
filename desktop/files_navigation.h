/* Files navigation is rendered in the path row and shares the existing history. */
static int navigation_separator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}
static void navigation_add_crumb(struct browser *b, const char *path, size_t start, size_t end) {
    if (b->crumb_count == 64) {
        memmove(b->crumbs, b->crumbs + 1, 63 * sizeof b->crumbs[0]);
        b->crumb_count--;
    }
    int n = b->crumb_count++;
    memcpy(b->crumbs[n].path, path, end);
    b->crumbs[n].path[end] = 0;
    size_t len = end - start;
    if (len >= sizeof b->crumbs[n].label) {
        len = sizeof b->crumbs[n].label - 1;
        while (len && (((unsigned char)path[start + len] & 0xc0) == 0x80))
            len--;
    }
    memcpy(b->crumbs[n].label, path + start, len);
    b->crumbs[n].label[len] = 0;
}
static void navigation_layout(win_app *a, struct desk_rect row) {
    struct browser *b = a->data;
    char path[WIN_PATH];
#ifdef _WIN32
    if (!win_utf8(b->files.directory, path, sizeof path))
        path[0] = 0;
#else
    SDL_strlcpy(path, b->files.directory, sizeof path);
#endif
    b->location_frame = row;
    b->location_button =
        (struct desk_rect){row.x + SDL_max(0, row.w - 38), row.y, SDL_min(row.w, 38), row.h};
    desk_edit_configure(&b->location_edit,
                        b->editing_location
                            ? (struct desk_rect){row.x, row.y, SDL_max(0, row.w - 40), row.h}
                            : (struct desk_rect){0},
                        a->theme.body, b->editing_location);
    b->crumb_count = 0;
    size_t len = strlen(path), root = 1;
#ifdef _WIN32
    if (len >= 3 && path[1] == ':')
        root = 3;
    else if (len >= 2 && navigation_separator(path[0]) && navigation_separator(path[1])) {
        root = 2;
        while (root < len && !navigation_separator(path[root]))
            root++;
        if (root < len)
            root++;
        while (root < len && !navigation_separator(path[root]))
            root++;
    }
#endif
    if (!len || root > len)
        return;
    while (len > root && navigation_separator(path[len - 1]))
        len--;
    navigation_add_crumb(b, path, 0, root);
    for (size_t pos = root; pos < len;) {
        while (pos < len && navigation_separator(path[pos]))
            pos++;
        size_t start = pos;
        while (pos < len && !navigation_separator(path[pos]))
            pos++;
        if (pos > start)
            navigation_add_crumb(b, path, start, pos);
    }
    int widths[64] = {0};
    int x = row.x, available = SDL_max(0, row.w - 42);
    int last = b->crumb_count - 1;
    if (last >= 0) {
        int wanted = SDL_min(150, desk_text_width(a->theme.body, b->crumbs[last].label) + 22);
        int reserve = last > 0 && available >= 100 ? 56 : 0;
        widths[last] = SDL_min(wanted, available - reserve);
        available -= widths[last];
        if (last > 0 && reserve) {
            int parent = last - 1;
            wanted = SDL_min(150, desk_text_width(a->theme.body, b->crumbs[parent].label) + 22);
            widths[parent] = SDL_min(wanted, available);
            available -= widths[parent];
        }
        for (int i = last - (reserve ? 2 : 1); i >= 0; i--) {
            wanted = SDL_min(150, desk_text_width(a->theme.body, b->crumbs[i].label) + 22);
            if (wanted > available)
                break;
            widths[i] = wanted;
            available -= wanted;
        }
    }
    for (int i = 0; i < b->crumb_count; i++) {
        b->crumbs[i].frame = (struct desk_rect){0};
        if (!widths[i])
            continue;
        b->crumbs[i].frame = (struct desk_rect){x, row.y, widths[i], row.h};
        x += widths[i];
    }
}
static void navigation_draw(win_app *a, struct desk_canvas *c) {
    struct browser *b = a->data;
    if (!b->editing_location)
        for (int i = 0; i < b->crumb_count; i++) {
            struct desk_rect r = b->crumbs[i].frame;
            if (!r.w)
                continue;
            int current = i == b->crumb_count - 1;
            if (i == b->crumb_target || i == b->crumb_hover || current)
                desk_fill(c, r, a->theme.track);
            desk_label_ellipsis(c, (struct desk_rect){r.x + 4, r.y + 5, SDL_max(0, r.w - 18), r.h - 5},
                                a->theme.body, b->crumbs[i].label,
                                (i == b->crumb_target || i == b->crumb_hover || current)
                                    ? a->theme.accent
                                    : a->theme.text);
            if (!current)
                desk_text(c, a->theme.body, r.x + r.w - 12, r.y + 5, ">", a->theme.muted);
            if (i == b->crumb_target)
                desk_rectangle(c, desk_widget_inset(r, 1),
                               (struct desk_paint_style){0, a->theme.accent, 2, 0});
        }
    struct desk_rect button = b->location_button;
    button.y += 5;
    button.h -= 5;
    desk_label_ellipsis(c, button, a->theme.body, b->editing_location ? "Go" : "Edit", a->theme.accent);
}
static void navigation_edit(win_app *a) {
    struct browser *b = a->data;
    char path[WIN_PATH];
#ifdef _WIN32
    if (!win_utf8(b->files.directory, path, sizeof path))
        return;
#else
    SDL_strlcpy(path, b->files.directory, sizeof path);
#endif
    if (desk_text_buffer_set(&b->location_text, path, strlen(path)) < 0)
        return;
    b->editing_location = 1;
    navigation_layout(a, b->location_frame);
    desk_ui_focus(&a->ui, LOCATION);
    b->location_text.anchor = 0;
    b->location_text.caret = b->location_text.length;
    desk_edit_reveal(&b->location_edit);
    a->dirty = 1;
}
static void navigation_close(win_app *a) {
    struct browser *b = a->data;
    b->editing_location = 0;
    navigation_layout(a, b->location_frame);
    desk_ui_focus(&a->ui, GRID);
    a->dirty = 1;
}
static void navigation_submit(win_app *a) {
    struct browser *b = a->data;
    char candidate[WIN_PATH], current[WIN_PATH];
    const char *input = b->location_text.data;
    if (!*input) {
        win_status(a, "Enter a folder path");
        return;
    }
#ifdef _WIN32
    if (!win_utf8(b->files.directory, current, sizeof current))
        return;
    int absolute = (strlen(input) >= 3 && input[1] == ':' && (input[2] == '\\' || input[2] == '/')) ||
                   (input[0] == '\\' && input[1] == '\\');
#else
    SDL_strlcpy(current, b->files.directory, sizeof current);
    int absolute = input[0] == '/';
#endif
    int n = absolute ? snprintf(candidate, sizeof candidate, "%s", input)
                     : snprintf(candidate, sizeof candidate, "%s/%s", current, input);
    SDL_PathInfo info;
    if (n < 0 || n >= (int)sizeof candidate || !SDL_GetPathInfo(candidate, &info) ||
        info.type != SDL_PATHTYPE_DIRECTORY) {
        win_status(a, "Choose an existing folder");
        return;
    }
    navigation_close(a);
    open_path(a, candidate);
}
static int navigation_click(win_app *a, int x, int y) {
    struct browser *b = a->data;
    if (desk_widget_contains(b->location_button, x, y)) {
        if (b->editing_location)
            navigation_submit(a);
        else
            navigation_edit(a);
        return 1;
    }
    if (!b->editing_location)
        for (int i = 0; i < b->crumb_count; i++)
            if (b->crumbs[i].frame.w && desk_widget_contains(b->crumbs[i].frame, x, y)) {
                open_path(a, b->crumbs[i].path);
                return 1;
            }
    return 0;
}
static void navigation_drag(win_app *a, int x, int y) {
    struct browser *b = a->data;
    b->crumb_target = -1;
    if (!b->band && !b->editing_location)
        for (int i = 0; i < b->crumb_count; i++) {
            if (!b->crumbs[i].frame.w || !desk_widget_contains(b->crumbs[i].frame, x, y))
                continue;
            path_char path[WIN_PATH];
#ifdef _WIN32
            if (!win_wide(b->crumbs[i].path, path, WIN_PATH))
                break;
#else
            SDL_strlcpy(path, b->crumbs[i].path, WIN_PATH);
#endif
            int ok = !same_path(path, b->files.directory);
            for (int j = 0; j < b->drag.count; j++)
                if (!transfer_target(b->drag.entries[j].path, path)) {
                    ok = 0;
                    break;
                }
            if (ok) {
                b->crumb_target = i;
                b->target = -1;
            }
            break;
        }
}
static void navigation_drop_path(struct browser *b, int index) {
#ifdef _WIN32
    win_wide(b->crumbs[index].path, b->drop_folder, WIN_PATH);
#else
    SDL_strlcpy(b->drop_folder, b->crumbs[index].path, WIN_PATH);
#endif
}
