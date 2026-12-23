// Route through actual controls with a fresh directory. Different file sizes
// make accidental name sorting or stale metadata visible.
static int files_details_test(win_app *a) {
    struct browser *b = a->data;
    state *s = &b->files;
    char path[WIN_PATH], dir[WIN_PATH], date[32], size[32];
    static const struct {
        const char *name;
        int bytes;
    } fixtures[] = {{"Exports", -1},
                    {"Assets", -1},
                    {"Brief.md", 417},
                    {"Cover.png", 24576},
                    {"Design notes.txt", 1890},
                    {"Floor plan.pdf", 10240},
                    {"Icons.zip", 8720},
                    {"Meeting notes.txt", 750},
                    {"Report.docx", 4360},
                    {"Theme.css", 315}};
    static const unsigned char data[24576] = {0};
    if (snprintf(dir, sizeof dir, "%sStudio", a->prefs) >= (int)sizeof dir || !SDL_CreateDirectory(dir))
        return 1;
    for (unsigned i = 0; i < SDL_arraysize(fixtures); i++) {
        if (snprintf(path, sizeof path, "%s/%s", dir, fixtures[i].name) >= (int)sizeof path ||
            !(fixtures[i].bytes < 0 ? SDL_CreateDirectory(path)
                                    : SDL_SaveFile(path, data, fixtures[i].bytes)))
            return 1;
    }
    open_path(a, dir);
    if (s->count != (int)SDL_arraysize(fixtures) || win_click(a, desk_tabs_item_rect(&b->mode, 2)) ||
        !details(b) || strcmp(s->items[3].label, "Cover.png") || strcmp(entry_type(s, 3), "Image"))
        return 1;
    entry_size(s, 3, size, sizeof size);
    entry_modified(s, 3, date, sizeof date);
    if (strcmp(size, "24 KiB") || strlen(date) != 16 || date[10] != ' ')
        return 1;
    if (win_click(a, files_test_frame(b, 3)) || win_key(a, SDL_SCANCODE_DOWN, SDL_KMOD_SHIFT) ||
        selection_count(b) != 2 || win_click(a, b->columns[SORT_SIZE].frame) || !b->descending ||
        b->sort != SORT_SIZE || strcmp(s->items[2].label, "Cover.png") || !b->picked[2] ||
        selection_count(b) != 2 || b->anchor < 0 || strcmp(s->items[b->anchor].label, "Cover.png") ||
        s->list.selected < 0 || strcmp(s->items[s->list.selected].label, "Design notes.txt") ||
        !b->picked[s->list.selected] || win_key(a, SDL_SCANCODE_F5, 0) || !b->picked[2] ||
        selection_count(b) != 2 || win_capture(a, "details-compact"))
        return 1;
    if (win_resize_test(a, 880, 600) || win_capture(a, "details") ||
        win_click(a, b->columns[SORT_SIZE].frame) || b->descending ||
        strcmp(s->items[2].label, "Theme.css") || !b->picked[s->count - 1] ||
        win_click(a, b->columns[SORT_MODIFIED].frame) || !b->descending || b->sort != SORT_MODIFIED ||
        win_click(a, b->columns[SORT_TYPE].frame) || b->sort != SORT_TYPE || b->descending ||
        win_click(a, desk_tabs_item_rect(&b->mode, 0)) || selection_count(b) != 2)
        return 1;
    if (win_click(a, b->more.frame) || win_key(a, SDL_SCANCODE_END, 0) ||
        win_key(a, SDL_SCANCODE_RIGHT, 0) || a->overflow.depth != 2 || win_capture(a, "sort-menu") ||
        win_key(a, SDL_SCANCODE_HOME, 0) || win_key(a, SDL_SCANCODE_RETURN, 0) || b->sort != SORT_NAME ||
        b->descending || !b->picked[3] || !b->picked[4] || desk_ui_flyout_active(&a->ui))
        return 1;
    if (win_click(a, desk_tabs_item_rect(&b->mode, 2)) || win_click(a, files_test_frame(b, 0)) ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || s->count || win_capture(a, "details-empty") ||
        win_click(a, b->back.frame) || s->count != (int)SDL_arraysize(fixtures) ||
        win_click(a, desk_menu_heading(&a->menu, 2)) || a->menu.open != 2 ||
        win_click(a, desk_menu_row(&a->menu, a->menu.headings[2] + 1 + SORT_SIZE)) ||
        b->sort != SORT_SIZE || !b->descending)
        return 1;
    // The displayed order changed. Verify that a drag still copies the
    // intended original path and the destination matches its displayed size.
    struct desk_rect source = files_test_frame(b, 2), target = files_test_frame(b, 0);
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, source);
    files_test_pointer(a, SDL_EVENT_MOUSE_MOTION, target);
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_UP, target);
    SDL_PathInfo info;
    if (!desk_ui_flyout_active(&a->ui) || win_click(a, desk_popup_row(&a->overflow.levels[0], 0)) ||
        files_test_finish_job(a, 1) ||
        snprintf(path, sizeof path, "%s/Assets/Cover.png", dir) >= (int)sizeof path ||
        !SDL_GetPathInfo(path, &info) || info.size != sizeof data)
        return 1;
    return a->failed;
}
