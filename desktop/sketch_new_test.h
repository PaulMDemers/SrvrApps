static int sketch_new_test_key(win_app *a, SDL_Scancode key, SDL_Keymod mod) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID(a->host.window);
    e.key.scancode = key;
    e.key.key = SDL_GetKeyFromScancode(key, mod, true);
    e.key.mod = mod;
    e.key.down = true;
    return SDL_PushEvent(&e);
}
static int sketch_new_test_click(win_app *a, struct desk_rect r) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = SDL_GetWindowID(a->host.window);
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    e.button.x = (r.x + r.w / 2) * a->host.coordinate_scale;
    e.button.y = (r.y + r.h / 2) * a->host.coordinate_scale;
    if (!SDL_PushEvent(&e))
        return 0;
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.down = false;
    return SDL_PushEvent(&e);
}
static int sketch_new_test_text(win_app *a, const char *text) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(a->host.window);
    e.text.text = text;
    return SDL_PushEvent(&e);
}
static int sketch_new_test_queue(win_app *a, const char *width, const char *height, int discard) {
    struct sketch_new_form f;
    if (!SDL_SyncWindow(a->host.window))
        return 0;
    win_pump(a);
    if (a->failed || a->quit || !sketch_new_init(&f))
        return 0;
    sketch_new_layout(&f, &a->host.canvas, &a->theme);
    if (!sketch_new_test_click(a, f.width.frame) ||
        !sketch_new_test_key(a, SDL_SCANCODE_A, SDL_KMOD_CTRL) || !sketch_new_test_text(a, width) ||
        !sketch_new_test_click(a, f.height.frame) ||
        !sketch_new_test_key(a, SDL_SCANCODE_A, SDL_KMOD_CTRL) || !sketch_new_test_text(a, height) ||
        !sketch_new_test_click(a, f.create.frame))
        return 0;
    if (discard == 0)
        return sketch_new_test_key(a, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE);
    if (discard == 1)
        return sketch_new_test_key(a, SDL_SCANCODE_TAB, SDL_KMOD_NONE) &&
               sketch_new_test_key(a, SDL_SCANCODE_RETURN, SDL_KMOD_NONE);
    return 1;
}
static int sketch_new_test(win_app *a) {
    struct sketch *s = a->data;
    uint32_t w, h;
    if (sketch_new_dimensions("0", "20", &w, &h) || sketch_new_dimensions("4097", "1", &w, &h) ||
        sketch_new_dimensions("4096", "4096", &w, &h) || sketch_new_dimensions("12x", "20", &w, &h) ||
        !sketch_new_dimensions("640", "480", &w, &h) || w != 640 || h != 480)
        return 1;
    if (!set_image(s, 80, 60, NULL) || desk_bitmap_begin(&s->bitmap))
        return 1;
    desk_bitmap_line(&s->bitmap, 2, 2, 2, 2, 0x234567, 1);
    if (!desk_bitmap_commit(&s->bitmap))
        return 1;
    uint64_t revision = desk_bitmap_revision(&s->bitmap);
    if (!SDL_SyncWindow(a->host.window))
        return 1;
    win_pump(a);
    if (!sketch_new_test_key(a, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE) ||
        win_key(a, SDL_SCANCODE_N, SDL_KMOD_CTRL) || desk_bitmap_revision(&s->bitmap) != revision)
        return 1;
    if (!sketch_new_test_queue(a, "0", "20", 0))
        return 1;
    sketch_new(a);
    if (s->bitmap.width != 80 || s->bitmap.height != 60 || desk_bitmap_revision(&s->bitmap) != revision)
        return 1;
    if (!sketch_new_test_queue(a, "120", "90", 0))
        return 1;
    sketch_new(a);
    if (s->bitmap.width != 80 || s->bitmap.pixels[2 * 80 + 2] != 0xff234567u ||
        desk_bitmap_revision(&s->bitmap) != revision)
        return 1;
    if (!sketch_new_test_queue(a, "120", "90", 1))
        return 1;
    sketch_new(a);
    if (s->bitmap.width != 120 || s->bitmap.height != 90 || s->bitmap.pixels[0] != 0xffffffffu ||
        desk_bitmap_dirty(&s->bitmap) || s->bitmap.count != 1 || win_capture(a, "new-canvas"))
        return 1;
    struct sketch_new_form f;
    if (!SDL_SyncWindow(a->host.window))
        return 1;
    win_pump(a);
    if (!sketch_new_init(&f))
        return 1;
    sketch_new_layout(&f, &a->host.canvas, &a->theme);
    if (!sketch_new_test_click(a, f.swap.frame) || !sketch_new_test_click(a, f.create.frame))
        return 1;
    sketch_new(a);
    if (s->bitmap.width != 480 || s->bitmap.height != 640 || desk_bitmap_dirty(&s->bitmap))
        return 1;
    return a->failed;
}
