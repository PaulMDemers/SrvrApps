/* Navigation coverage uses disposable folders beneath the smoke preferences. */
static int files_navigation_test(win_app *a) {
    struct browser *b = a->data;
    char root[WIN_PATH], child[WIN_PATH], source[WIN_PATH], copied[WIN_PATH];
    if (snprintf(root, sizeof root, "%sNavigation", a->prefs) >= (int)sizeof root ||
        snprintf(child, sizeof child, "%s/Child", root) >= (int)sizeof child ||
        snprintf(source, sizeof source, "%s/Crumb test.txt", child) >= (int)sizeof source ||
        snprintf(copied, sizeof copied, "%s/Crumb test.txt", root) >= (int)sizeof copied ||
        !SDL_CreateDirectory(root) || !SDL_CreateDirectory(child) || !SDL_SaveFile(source, "nav", 3))
        return 1;
    open_path(a, root);
    if (win_resize_test(a, 504, 416) || win_capture(a, "navigation") ||
        win_key(a, SDL_SCANCODE_L, SDL_KMOD_CTRL) || !b->editing_location ||
        win_capture(a, "location") || win_text(a, "Child") || win_key(a, SDL_SCANCODE_RETURN, 0) ||
        b->editing_location || b->files.count != 1)
        return 1;
    if (win_key(a, SDL_SCANCODE_L, SDL_KMOD_CTRL) || win_text(a, "missing-child") ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || !b->editing_location || b->files.count != 1 ||
        win_key(a, SDL_SCANCODE_ESCAPE, 0) || b->editing_location || win_click(a, b->back.frame) ||
        win_click(a, b->forward.frame))
        return 1;
    if (win_resize_test(a, 880, 600) || win_capture(a, "navigation-normal") ||
        win_resize_test(a, 504, 416) || win_key(a, SDL_SCANCODE_L, SDL_KMOD_CTRL) ||
        win_text(a, source) || win_key(a, SDL_SCANCODE_RETURN, 0) || !b->editing_location ||
        b->files.count != 1 || win_key(a, SDL_SCANCODE_ESCAPE, 0) ||
        win_key(a, SDL_SCANCODE_L, SDL_KMOD_CTRL) || win_text(a, root) ||
        win_click(a, b->location_button) || b->editing_location ||
        win_key(a, SDL_SCANCODE_L, SDL_KMOD_CTRL) || win_text(a, "Child") ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || b->files.count != 1)
        return 1;
    int ancestor = -1;
    for (int i = 0; i < b->crumb_count; i++)
        if (!strcmp(b->crumbs[i].label, "Navigation") && b->crumbs[i].frame.w)
            ancestor = i;
    if (ancestor < 0 || files_test_select_name(a, "Crumb test.txt"))
        return 1;
    struct desk_rect item = files_test_frame(b, b->files.list.selected),
                     target = b->crumbs[ancestor].frame;
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, item);
    files_test_pointer(a, SDL_EVENT_MOUSE_MOTION, b->crumbs[b->crumb_count - 1].frame);
    if (b->crumb_target >= 0)
        return 1;
    files_test_pointer(a, SDL_EVENT_MOUSE_MOTION, target);
    if (b->crumb_target != ancestor || win_capture(a, "ancestor-drop"))
        return 1;
    files_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_UP, target);
    if (!desk_ui_flyout_active(&a->ui) || win_click(a, desk_popup_row(&a->overflow.levels[0], 0)) ||
        files_test_finish_job(a, 1) || !transfer_test_content(copied, "nav"))
        return 1;
    if (win_click(a, b->crumbs[ancestor].frame) || b->files.count != 2)
        return 1;
    return a->failed;
}
