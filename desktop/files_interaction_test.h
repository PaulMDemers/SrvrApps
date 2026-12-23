/* Real pointer, keyboard, flyout and worker integration checks. */
static struct desk_rect files_test_frame(struct browser *b, int index) {
    struct desk_collection *c = &b->grid.collection;
    for (int i = 0; i < c->used; i++)
        if (c->slots[i].item.id == (uint64_t)index + 1)
            return c->slots[i].frame;
    return (struct desk_rect){0};
}

static void files_test_pointer(win_app *a, Uint32 type, struct desk_rect frame) {
    SDL_Event e;
    SDL_zero(e);
    e.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) {
        e.motion.windowID = SDL_GetWindowID(a->host.window);
        e.motion.x = (frame.x + frame.w / 2) * a->host.coordinate_scale;
        e.motion.y = (frame.y + frame.h / 2) * a->host.coordinate_scale;
        e.motion.state = SDL_BUTTON_LMASK;
    } else {
        e.button.windowID = SDL_GetWindowID(a->host.window);
        e.button.button = SDL_BUTTON_LEFT;
        e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        e.button.x = (frame.x + frame.w / 2) * a->host.coordinate_scale;
        e.button.y = (frame.y + frame.h / 2) * a->host.coordinate_scale;
    }
    win_dispatch(a, &e);
}

static int files_test_select_name(win_app *a, const char *name) {
    struct browser *b = a->data;
    int index = -1;
    for (int i = 0; i < b->files.count; i++)
        if (!strcmp(b->files.items[i].label, name)) {
            index = i;
            break;
        }
    if (index < 0)
        return 1;
    desk_ui_focus(&a->ui, GRID);
    if (win_key(a, SDL_SCANCODE_HOME, 0))
        return 1;
    for (int i = 0; i < index; i++)
        if (win_key(a, SDL_SCANCODE_DOWN, 0))
            return 1;
    struct desk_rect frame = files_test_frame(b, index);
    if (!frame.w || !frame.h || win_click(a, frame))
        return 1;
    return selection_count(b) != 1 || !b->picked[index];
}

static int files_test_finish_job(win_app *a, int expected) {
    struct browser *b = a->data;
    if (!b->job.thread)
        return 1;
    Uint64 deadline = SDL_GetTicks() + 5000;
    while (!SDL_GetAtomicInt(&b->job.finished) && SDL_GetTicks() < deadline)
        SDL_Delay(10);
    if (!SDL_GetAtomicInt(&b->job.finished) || SDL_GetAtomicInt(&b->job.completed) != expected)
        return 1;
    browser_tick(a, SDL_GetTicks());
    return b->job.thread != NULL;
}

static int files_test_clipboard(win_app *a) {
    struct browser *b = a->data;
    char moved_src[WIN_PATH], moved_dst[WIN_PATH], collision_src[WIN_PATH], collision_dst[WIN_PATH];
    SDL_PathInfo info;
    if (snprintf(moved_src, sizeof moved_src, "%sSamples/Clipboard move fixture.txt", a->prefs) >=
            (int)sizeof moved_src ||
        snprintf(moved_dst, sizeof moved_dst, "%sSamples/Photos/Clipboard move fixture.txt", a->prefs) >=
            (int)sizeof moved_dst ||
        snprintf(collision_src, sizeof collision_src, "%sSamples/Clipboard collision fixture.txt",
                 a->prefs) >= (int)sizeof collision_src ||
        snprintf(collision_dst, sizeof collision_dst, "%sSamples/Photos/Clipboard collision fixture.txt",
                 a->prefs) >= (int)sizeof collision_dst ||
        !SDL_SaveFile(moved_src, "move fixture", 12) ||
        !SDL_SaveFile(collision_src, "source fixture", 14) ||
        !SDL_SaveFile(collision_dst, "existing fixture", 16))
        return 1;
    if (win_key(a, SDL_SCANCODE_F5, 0) || win_click(a, desk_tabs_item_rect(&b->mode, 1)) || icons(b) ||
        files_test_select_name(a, "Clipboard move fixture.txt") ||
        win_key(a, SDL_SCANCODE_X, SDL_KMOD_CTRL) || b->clipboard.count != 1 || !b->clipboard.move ||
        files_test_select_name(a, "Photos") || win_key(a, SDL_SCANCODE_RETURN, 0) ||
        win_key(a, SDL_SCANCODE_V, SDL_KMOD_CTRL) || files_test_finish_job(a, 1) ||
        SDL_GetPathInfo(moved_src, &info) || !transfer_test_content(moved_dst, "move fixture"))
        return 1;
    if (win_click(a, b->back.frame) || files_test_select_name(a, "Clipboard collision fixture.txt") ||
        win_key(a, SDL_SCANCODE_C, SDL_KMOD_CTRL) || b->clipboard.count != 1 || b->clipboard.move ||
        files_test_select_name(a, "Photos") || win_key(a, SDL_SCANCODE_RETURN, 0) ||
        win_key(a, SDL_SCANCODE_V, SDL_KMOD_CTRL) || files_test_finish_job(a, 0) ||
        !transfer_test_content(collision_src, "source fixture") ||
        !transfer_test_content(collision_dst, "existing fixture"))
        return 1;
    path_char saved[WIN_PATH];
    memcpy(saved, b->clipboard.entries[0].path, sizeof saved);
    if (win_click(a, b->files.query.frame) || win_key(a, SDL_SCANCODE_C, SDL_KMOD_CTRL) ||
        b->clipboard.count != 1 || !same_path(saved, b->clipboard.entries[0].path) ||
        win_click(a, b->back.frame) || win_click(a, desk_tabs_item_rect(&b->mode, 0)) || !icons(b) ||
        win_click(a, b->more.frame) || !desk_ui_flyout_active(&a->ui) ||
        win_capture(a, "file-actions") || win_key(a, SDL_SCANCODE_ESCAPE, 0) ||
        desk_ui_flyout_active(&a->ui))
        return 1;
    return 0;
}

static int files_interaction_test(win_app *a) {
    struct browser *b = a->data;
    struct desk_rect folder = files_test_frame(b, 0), first = files_test_frame(b, 3);
    struct desk_rect second = files_test_frame(b, 4);
    char one[WIN_PATH], two[WIN_PATH];
    if (!folder.w || !first.w || !second.w || !b->files.items[0].folder || b->files.items[3].folder ||
        b->files.items[4].folder ||
        snprintf(one, sizeof one, "%sSamples/Archive/%s", a->prefs, b->files.items[3].label) >=
            (int)sizeof one ||
        snprintf(two, sizeof two, "%sSamples/Archive/%s", a->prefs, b->files.items[4].label) >=
            (int)sizeof two)
        return 1;
    SDL_Keymod old_mod = SDL_GetModState();
    SDL_SetModState(SDL_KMOD_NONE);
    struct desk_rect tile0 = files_test_frame(b, 0), tile1 = files_test_frame(b, 1);
    struct desk_rect gutter = {tile0.x + 1, tile0.y + 1, 0, 0};
    int original_count = b->files.count;
    if (!tile0.w || !tile1.w || win_key(a, SDL_SCANCODE_ESCAPE, 0))
        goto fail;
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, gutter);
    files_test_pointer(a, SDL_EVENT_MOUSE_MOTION, tile1);
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_UP, tile1);
    if (b->files.count != original_count || selection_count(b) != 2 || !b->picked[0] || !b->picked[1] ||
        win_key(a, SDL_SCANCODE_F5, 0) || selection_count(b) != 2 || !b->picked[0] || !b->picked[1] ||
        win_key(a, SDL_SCANCODE_ESCAPE, 0) || selection_count(b) != 0)
        goto fail;
    if (win_click(a, first))
        goto fail;
    SDL_SetModState(SDL_KMOD_CTRL);
    if (win_click(a, second))
        goto fail;
    SDL_SetModState(SDL_KMOD_NONE);
    if (selection_count(b) != 2 || !b->picked[3] || !b->picked[4] ||
        win_key(a, SDL_SCANCODE_RIGHT, SDL_KMOD_SHIFT) || selection_count(b) != 2 || !b->picked[4] ||
        !b->picked[5] || win_key(a, SDL_SCANCODE_A, SDL_KMOD_CTRL) ||
        selection_count(b) != b->files.count || win_capture(a, "multiple-selection"))
        goto fail;
    if (win_click(a, first))
        goto fail;
    SDL_SetModState(SDL_KMOD_CTRL);
    if (win_click(a, second))
        goto fail;
    SDL_SetModState(SDL_KMOD_NONE);
    if (selection_count(b) != 2 || !b->picked[3] || !b->picked[4])
        goto fail;
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, first);
    files_test_pointer(a, SDL_EVENT_MOUSE_MOTION, folder);
    if (!b->dragging || win_capture(a, "drag-selection") || win_key(a, SDL_SCANCODE_ESCAPE, 0) ||
        b->dragging || a->pointer_capture)
        goto fail;
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_UP, folder);
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, first);
    files_test_pointer(a, SDL_EVENT_MOUSE_MOTION, folder);
    if (!b->dragging || b->target != 0)
        goto fail;
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_UP, folder);
    if (!desk_ui_flyout_active(&a->ui) || win_capture(a, "drop-choice") ||
        win_click(a, desk_popup_row(&a->overflow.levels[0], 0)) || !b->job.thread)
        goto fail;
    Uint64 deadline = SDL_GetTicks() + 5000;
    while (!SDL_GetAtomicInt(&b->job.finished) && SDL_GetTicks() < deadline)
        SDL_Delay(10);
    if (!SDL_GetAtomicInt(&b->job.finished) || SDL_GetAtomicInt(&b->job.completed) != 2)
        goto fail;
    browser_tick(a, SDL_GetTicks());
    if (b->job.thread || !transfer_test_content(one, "sample") || !transfer_test_content(two, "sample"))
        goto fail;
    if (files_test_clipboard(a))
        goto fail;
    SDL_SetModState(old_mod);
    return a->failed;
fail:
    SDL_SetModState(old_mod);
    return 1;
}
