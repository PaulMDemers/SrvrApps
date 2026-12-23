static int sketch_transform_test(win_app *a) {
    struct sketch *s = a->data;
    const uint32_t input[] = {0xff010203, 0xff112233, 0xff445566, 0xff778899, 0xffaabbcc, 0xffddeeff};
    const uint32_t right[] = {0xffaabbcc, 0xff445566, 0xff010203, 0xffddeeff, 0xff778899, 0xff112233};
    if (!set_image(s, 2, 3, input))
        return 1;
    sketch_transform(a, SK_ROTATE_RIGHT);
    if (s->bitmap.width != 3 || s->bitmap.height != 2 || memcmp(s->bitmap.pixels, right, sizeof(right)))
        return 1;
    sketch_history_sync(s);
    if (!desk_bitmap_undo(&s->bitmap))
        return 1;
    sketch_history_restore(s);
    if (s->bitmap.width != 2 || s->bitmap.height != 3 || memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    if (!desk_bitmap_redo(&s->bitmap))
        return 1;
    sketch_history_restore(s);
    if (s->bitmap.width != 3 || s->bitmap.height != 2 || memcmp(s->bitmap.pixels, right, sizeof(right)))
        return 1;
    sketch_transform(a, SK_ROTATE_LEFT);
    if (s->bitmap.width != 2 || s->bitmap.height != 3 || memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    sketch_transform(a, SK_FLIP_H);
    sketch_transform(a, SK_FLIP_H);
    if (memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    sketch_transform(a, SK_FLIP_V);
    sketch_transform(a, SK_FLIP_V);
    if (memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    sketch_history_sync(s);
    if (!desk_bitmap_undo(&s->bitmap))
        return 1;
    sketch_history_restore(s);
    if (!desk_bitmap_redo(&s->bitmap))
        return 1;
    sketch_history_restore(s);
    if (s->bitmap.width != 2 || s->bitmap.height != 3 || memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    uint64_t rev = desk_bitmap_revision(&s->bitmap);
    if (desk_bitmap_begin(&s->bitmap))
        return 1;
    sketch_brightness_preview(s, 255);
    if (s->bitmap.pixels[0] != 0xffffffffu)
        return 1;
    sketch_brightness_preview(s, -255);
    if (s->bitmap.pixels[0] != 0xff000000u)
        return 1;
    desk_bitmap_cancel(&s->bitmap);
    if (desk_bitmap_revision(&s->bitmap) != rev || memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    if (!SDL_SyncWindow(a->host.window))
        return 1;
    win_pump(a);
    if (!sketch_new_test_key(a, SDL_SCANCODE_RIGHT, SDL_KMOD_NONE) ||
        !sketch_new_test_key(a, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE))
        return 1;
    sketch_brightness_dialog(a);
    if (desk_bitmap_revision(&s->bitmap) != rev || memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    if (!sketch_new_test_key(a, SDL_SCANCODE_RIGHT, SDL_KMOD_NONE) ||
        !sketch_new_test_key(a, SDL_SCANCODE_TAB, SDL_KMOD_NONE) ||
        !sketch_new_test_key(a, SDL_SCANCODE_RETURN, SDL_KMOD_NONE))
        return 1;
    sketch_brightness_dialog(a);
    if (s->bitmap.pixels[0] != 0xff020304u || desk_bitmap_revision(&s->bitmap) == rev)
        return 1;
    sketch_history_sync(s);
    if (!desk_bitmap_undo(&s->bitmap))
        return 1;
    sketch_history_restore(s);
    if (memcmp(s->bitmap.pixels, input, sizeof(input)))
        return 1;
    if (!set_image(s, 2, 3, NULL))
        return 1;
    sketch_transform(a, SK_ROTATE_RIGHT);
    if (s->bitmap.width != 3 || s->bitmap.height != 2 || s->bitmap.count != 2)
        return 1;
    for (int i = 0; i < 6; i++)
        sketch_transform(a, SK_ROTATE_RIGHT);
    for (int i = 0; i < 3; i++) {
        sketch_history_sync(s);
        if (!desk_bitmap_undo(&s->bitmap))
            return 1;
        sketch_history_restore(s);
        if (s->bitmap.width != (i % 2 ? 3u : 2u) || s->bitmap.height != (i % 2 ? 2u : 3u))
            return 1;
    }
    for (int i = 0; i < 3; i++) {
        sketch_history_sync(s);
        if (!desk_bitmap_redo(&s->bitmap))
            return 1;
        sketch_history_restore(s);
        if (s->bitmap.width != (i % 2 ? 2u : 3u) || s->bitmap.height != (i % 2 ? 3u : 2u))
            return 1;
    }
    /* Use a full drawing for action-path checks and captures. */
    if (win_resize_test(a, 800, 600) || !set_image(s, 800, 600, NULL))
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_FIT, .flags = DESK_WIDGET_ACTIVATED});
    struct desk_rect r = s->paint.view.frame;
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
    int32_t px, py;
    if (!desk_image_point(&s->paint.view, cx, cy, 0, &px, &py))
        return 1;
    uint32_t sample = s->bitmap.pixels[(size_t)py * 800 + px];
    if (sample != 0xffe25148u)
        return 1;
    if (a->menu.groups < 3 || win_click(a, desk_menu_heading(&a->menu, 2)) || a->menu.open != 2 ||
        win_capture(a, "image-menu"))
        return 1;
    unsigned row = 0;
    for (unsigned i = 0; i < a->menu.count; i++)
        if (a->menu.items[i].id == SK_ROTATE_RIGHT) {
            row = i;
            break;
        }
    if (!row || win_click(a, desk_menu_row(&a->menu, row)))
        return 1;
    if (s->bitmap.width != 600 || s->bitmap.height != 800 ||
        s->bitmap.pixels[(size_t)px * 600 + (599 - py)] != sample || win_capture(a, "rotated"))
        return 1;
    if (win_key(a, SDL_SCANCODE_Z, SDL_KMOD_CTRL))
        return 1;
    if (s->bitmap.width != 800 || s->bitmap.height != 600 ||
        s->bitmap.pixels[(size_t)py * 800 + px] != sample)
        return 1;
    if (win_key(a, SDL_SCANCODE_Y, SDL_KMOD_CTRL))
        return 1;
    if (s->bitmap.width != 600 || s->bitmap.height != 800 ||
        s->bitmap.pixels[(size_t)px * 600 + (599 - py)] != sample)
        return 1;
    if (win_key(a, SDL_SCANCODE_Z, SDL_KMOD_CTRL) || s->bitmap.width != 800 ||
        win_key(a, SDL_SCANCODE_Z, SDL_KMOD_CTRL | SDL_KMOD_SHIFT) || s->bitmap.width != 600)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.width != 800 || s->bitmap.height != 600)
        return 1;
    sketch_action(a, (struct desk_action){.id = SK_REDO, .flags = DESK_WIDGET_ACTIVATED});
    if (s->bitmap.width != 600 || s->bitmap.height != 800)
        return 1;
    if (!SDL_SyncWindow(a->host.window))
        return 1;
    win_pump(a);
    int sw = a->host.canvas.width - 220, sh = a->host.canvas.height;
    s->capture_brightness = 1;
    if (!sketch_new_test_click(a, (struct desk_rect){20 + sw * 2 / 3, sh - 72, 1, 28}) ||
        !sketch_new_test_key(a, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE))
        return 1;
    sketch_brightness_dialog(a);
    s->capture_brightness = 0;
    if (s->bitmap.pixels[(size_t)px * 600 + (599 - py)] != sample || a->failed)
        return 1;
    if (win_resize_test(a, 504, 416) || !SDL_SyncWindow(a->host.window))
        return 1;
    win_pump(a);
    if (!sketch_new_test_key(a, SDL_SCANCODE_PAGEUP, SDL_KMOD_NONE) ||
        !sketch_new_test_key(a, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE))
        return 1;
    sketch_brightness_dialog(a);
    if (s->bitmap.pixels[(size_t)px * 600 + (599 - py)] != sample || a->failed)
        return 1;
    win_layout(a);
    return 0;
}
