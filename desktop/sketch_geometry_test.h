/* Exercise geometry through the same pointer and action routing as the window. */
static void sketch_test_pointer(win_app *a, Uint32 type, int x, int y) {
    SDL_Event e;
    SDL_zero(e);
    e.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) {
        e.motion.windowID = SDL_GetWindowID(a->host.window);
        e.motion.x = x * a->host.coordinate_scale;
        e.motion.y = y * a->host.coordinate_scale;
        e.motion.state = SDL_BUTTON_LMASK;
    } else {
        e.button.windowID = SDL_GetWindowID(a->host.window);
        e.button.button = SDL_BUTTON_LEFT;
        e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        e.button.x = x * a->host.coordinate_scale;
        e.button.y = y * a->host.coordinate_scale;
    }
    win_dispatch(a, &e);
}

static void sketch_test_drag(win_app *a, int x, int y, int dx, int dy) {
    sketch_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y);
    sketch_test_pointer(a, SDL_EVENT_MOUSE_MOTION, x + dx, y + dy);
    sketch_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_UP, x + dx, y + dy);
}

static int sketch_test_crop_key(win_app *a, SDL_Scancode key) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID(a->host.window);
    e.key.scancode = key;
    e.key.key = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, true);
    e.key.down = true;
    return SDL_PushEvent(&e);
}

static int sketch_test_crop_event(win_app *a, int accept) {
    /* Complete window resize delivery before entering the modal loop. A resize
     * legitimately cancels the dialog, so it must precede the test input. */
    if (!SDL_SyncWindow(a->host.window))
        return 0;
    win_pump(a);
    if (a->failed || a->quit)
        return 0;
    if (!accept)
        return sketch_test_crop_key(a, SDL_SCANCODE_ESCAPE);
    /* The dialog starts on Cancel; Tab selects Crop and Return activates it. */
    return sketch_test_crop_key(a, SDL_SCANCODE_TAB) && sketch_test_crop_key(a, SDL_SCANCODE_RETURN);
}

static int sketch_geometry_test(win_app *a) {
    struct sketch *s = a->data;
    if (!set_image(s, 640, 480, NULL))
        return 1;
    s->color = 0x1856a4;
    sketch_action(a, (struct desk_action){.id = SK_ACTUAL, .flags = DESK_WIDGET_ACTIVATED});
    struct desk_rect r = s->paint.view.frame;
    int x = r.x + r.w / 2 - 30, y = r.y + r.h / 2 - 25;
    int32_t px, py;
    if (!desk_image_point(&s->paint.view, x + 15, y + 15, 0, &px, &py))
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_RECT_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x, y, 30, 30);
    size_t pos = (size_t)py * s->bitmap.width + px;
    if (s->bitmap.pixels[pos] != 0xff1856a4u || !desk_bitmap_dirty(&s->bitmap))
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.pixels[pos] != 0xffffffffu)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_REDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.pixels[pos] != 0xff1856a4u)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_ELLIPSE_FILL, .flags = DESK_WIDGET_ACTIVATED});
    s->color = 0x9b3210;
    sketch_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y);
    sketch_test_pointer(a, SDL_EVENT_MOUSE_MOTION, x + 30, y + 30);
    if (win_key(a, SDL_SCANCODE_ESCAPE, 0) || s->gesture || s->bitmap.pixels[pos] != 0xff1856a4u)
        return 1;
    sketch_test_drag(a, x, y, 30, 30);
    if (s->bitmap.pixels[pos] != 0xff9b3210u)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_ELLIPSE, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x + 40, y, 20, 30);
    sketch_action(a, (struct desk_action){.id = SK_SELECT, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x, y, 30, 30);
    if (!s->selection || s->sx1 - s->sx0 != 30 || s->sy1 - s->sy0 != 30 ||
        win_capture(a, "geometry-selection-compact"))
        return 1;
    if (!sketch_test_crop_event(a, 0))
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_CROP, .flags = DESK_WIDGET_ACTIVATED});
    if (!s->selection || s->bitmap.width != 640 || s->bitmap.height != 480)
        return 1;
    /* Moving an overlapping selection previews against the original snapshot.
     * Escape must restore both its pixels and its bounds. */
    int left = s->sx0, top = s->sy0;
    size_t edge = (size_t)(top + 15) * s->bitmap.width + left;
    uint32_t original_edge = s->bitmap.pixels[edge], original_center = s->bitmap.pixels[pos];
    uint64_t before_move = desk_bitmap_revision(&s->bitmap);
    sketch_test_pointer(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x + 15, y + 15);
    sketch_test_pointer(a, SDL_EVENT_MOUSE_MOTION, x + 25, y + 15);
    if (!s->moving || s->bitmap.pixels[edge] != 0xffffffffu || win_key(a, SDL_SCANCODE_ESCAPE, 0) ||
        s->gesture || s->sx0 != left || s->sy0 != top || s->bitmap.pixels[edge] != original_edge ||
        s->bitmap.pixels[pos] != original_center || desk_bitmap_revision(&s->bitmap) != before_move)
        return 1;
    sketch_test_drag(a, x + 15, y + 15, 10, 0);
    if (s->sx0 != left + 10 || s->sy0 != top || s->bitmap.pixels[edge] != 0xffffffffu ||
        s->bitmap.pixels[pos + 10] != original_center)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.pixels[edge] != original_edge || s->bitmap.pixels[pos] != original_center)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_REDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.pixels[edge] != 0xffffffffu || s->bitmap.pixels[pos + 10] != original_center)
        return 1;
    /* A repeated keydown must not replace the cut clipboard with empty pixels. */
    if (win_key(a, SDL_SCANCODE_X, SDL_KMOD_CTRL) || s->bitmap.pixels[pos + 10] != 0xffffffffu)
        return 1;
    SDL_Event repeated;
    SDL_zero(repeated);
    repeated.type = SDL_EVENT_KEY_DOWN;
    repeated.key.windowID = SDL_GetWindowID(a->host.window);
    repeated.key.scancode = SDL_SCANCODE_X;
    repeated.key.key = SDL_GetKeyFromScancode(SDL_SCANCODE_X, SDL_KMOD_CTRL, true);
    repeated.key.mod = SDL_KMOD_CTRL;
    repeated.key.down = true;
    repeated.key.repeat = true;
    win_dispatch(a, &repeated);
    if (win_key(a, SDL_SCANCODE_V, SDL_KMOD_CTRL) || s->bitmap.pixels[pos + 10] != original_center)
        return 1;
    uint32_t copied = s->bitmap.pixels[(size_t)s->sy0 * s->bitmap.width + s->sx0];
    if (win_key(a, SDL_SCANCODE_C, SDL_KMOD_CTRL) || !s->clipboard ||
        win_key(a, SDL_SCANCODE_ESCAPE, 0) || s->selection ||
        win_key(a, SDL_SCANCODE_V, SDL_KMOD_CTRL) || !s->selection || s->sx0 != 0 || s->sy0 != 0 ||
        s->bitmap.pixels[0] != copied)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.pixels[0] != 0xffffffffu)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_REDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.pixels[0] != copied || win_key(a, SDL_SCANCODE_ESCAPE, 0) || s->selection)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_IN, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x, y, 30, 30);
    if (!s->selection || s->sx1 <= s->sx0 || s->sy1 <= s->sy0 || s->sx1 - s->sx0 >= 30)
        return 1;
    if (win_resize_test(a, 800, 600))
        return 1;
    win_layout(a);
    if (win_capture(a, "geometry-selection-normal"))
        return 1;
    unsigned w = (unsigned)abs(s->sx1 - s->sx0) + 1, h = (unsigned)abs(s->sy1 - s->sy0) + 1;
    uint32_t sample = s->bitmap.pixels[(size_t)s->sy0 * s->bitmap.width + s->sx0];
    if (!sketch_test_crop_event(a, 1))
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_CROP, .flags = DESK_WIDGET_ACTIVATED});
    if (s->selection || s->bitmap.width != w || s->bitmap.height != h || s->bitmap.pixels[0] != sample ||
        !desk_bitmap_dirty(&s->bitmap) || s->bitmap.index != 0 || s->bitmap.count != 1)
        return 1;
    /* Present a clean, larger drawing with three distinct tools and a selection. */
    if (!set_image(s, 800, 600, NULL))
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_FIT, .flags = DESK_WIDGET_ACTIVATED});
    r = s->paint.view.frame;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    s->color = 0x326ec4;
    sketch_action(a, (struct desk_action){.id = SK_RECT_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, cx - 210, cy - 105, 120, 150);
    s->color = 0xe25148;
    sketch_action(a, (struct desk_action){.id = SK_ELLIPSE_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, cx - 65, cy - 90, 130, 130);
    s->color = 0xe8b630;
    sketch_action(a, (struct desk_action){.id = SK_RECT_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, cx + 95, cy - 65, 110, 105);
    sketch_action(a, (struct desk_action){.id = SK_SELECT, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, cx - 75, cy - 100, 150, 150);
    if (!s->selection || win_capture(a, "shapes"))
        return 1;
    return a->failed;
}
