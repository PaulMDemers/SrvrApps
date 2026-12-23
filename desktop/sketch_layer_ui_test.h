/* Activate an item through the real Manage flyout. */
static int sketch_layer_test_menu(win_app *a, int row) {
    struct sketch *s = a->data;
    if (win_click(a, s->manage.frame) || !desk_ui_flyout_active(&a->ui))
        return 1;
    return win_click(a, desk_popup_row(&a->overflow.levels[0], row));
}

static int sketch_layer_test_row(win_app *a, int index) {
    struct sketch *s = a->data;
    struct desk_collection *c = &s->rows.collection;
    for (int i = 0; i < c->used; i++)
        if (c->slots[i].item.id == (uint64_t)index + 1)
            return win_click(a, c->slots[i].frame);
    return 1;
}

/* Layer panel, drawing, history and project/export integration smoke. */
static int sketch_layer_ui_test(win_app *a) {
    struct sketch *s = a->data;
    char dir[WIN_PATH], project[WIN_PATH], png[WIN_PATH];
    SDL_PathInfo info;
    uint32_t *loaded = NULL, w = 0, h = 0;
    const char *stage = "fixture";
    int ok = 0;
    if (snprintf(dir, sizeof dir, "%slayer-ui-smoke", a->prefs) >= (int)sizeof dir ||
        snprintf(project, sizeof project, "%s/layers.srsketch", dir) >= (int)sizeof project ||
        snprintf(png, sizeof png, "%s/layers.png", dir) >= (int)sizeof png ||
        SDL_GetPathInfo(dir, &info) || !SDL_CreateDirectory(dir))
        return 1;
    if (!set_image(s, 640, 480, NULL) || win_resize_test(a, 920, 640))
        goto done;
    win_layout(a);
    stage = "flat history promotion";
    sketch_action(a, (struct desk_action){.id = SK_FIT, .flags = DESK_WIDGET_ACTIVATED});
    struct desk_rect frame = s->paint.view.frame;
    int x = frame.x + frame.w / 2, y = frame.y + frame.h / 2;
    int32_t px, py;
    if (!desk_image_point(&s->paint.view, x, y, 0, &px, &py))
        goto done;
    size_t pos = (size_t)py * s->bitmap.width + px;
    s->color = 0x765432;
    sketch_action(a, (struct desk_action){.id = SK_RECT_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x - 20, y - 20, 40, 40);
    if (s->bitmap.pixels[pos] != 0xff765432u || click_tool(a, SK_LAYERS) || !s->panel ||
        win_click(a, s->add_layer.frame) || !s->doc.width || layer_current(&s->doc)->count != 2)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (layer_current(&s->doc)->count != 1 || render_project(s)[pos] != 0xff765432u)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (layer_current(&s->doc)->count != 1 || render_project(s)[pos] != 0xffffffffu)
        goto done;
    stage = "add first layer";
    if (win_click(a, s->add_layer.frame) || layer_current(&s->doc)->count != 2)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_FIT, .flags = DESK_WIDGET_ACTIVATED});
    frame = s->paint.view.frame;
    x = frame.x + frame.w / 2;
    y = frame.y + frame.h / 2;
    if (!desk_image_point(&s->paint.view, x, y, 0, &px, &py))
        goto done;
    pos = (size_t)py * s->doc.width + px;
    stage = "draw two layers";
    s->color = 0x2769c4;
    sketch_action(a, (struct desk_action){.id = SK_RECT_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x - 110, y - 80, 165, 150);
    uint32_t blue = render_project(s)[pos];
    if (blue != 0xff2769c4u || win_click(a, s->add_layer.frame) || layer_current(&s->doc)->count != 3)
        goto done;
    s->color = 0xe74b45;
    sketch_action(a, (struct desk_action){.id = SK_ELLIPSE_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x - 65, y - 75, 150, 150);
    uint32_t red = render_project(s)[pos];
    if (red != 0xffe74b45u)
        goto done;
    stage = "row selection and rename";
    if (sketch_layer_test_row(a, 1) || layer_current(&s->doc)->active != 1 ||
        sketch_layer_test_row(a, 2) || layer_current(&s->doc)->active != 2 ||
        sketch_layer_test_menu(a, 0) || !s->renaming || win_text(a, "Caf\xC3\xA9") ||
        win_key(a, SDL_SCANCODE_RETURN, 0) || s->renaming ||
        strcmp(active_layer(s)->name, "Caf\xC3\xA9"))
        goto done;
    stage = "duplicate reorder delete and history";
    if (sketch_layer_test_menu(a, 1) || layer_current(&s->doc)->count != 4 ||
        layer_current(&s->doc)->active != 3 || sketch_layer_test_menu(a, 3) ||
        layer_current(&s->doc)->active != 2 || sketch_layer_test_menu(a, 2) ||
        layer_current(&s->doc)->active != 3 || sketch_layer_test_menu(a, 5) ||
        layer_current(&s->doc)->count != 3)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (layer_current(&s->doc)->count != 4)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_REDO, .flags = DESK_WIDGET_ACTIVATED});
    if (layer_current(&s->doc)->count != 3 || strcmp(active_layer(s)->name, "Caf\xC3\xA9"))
        goto done;
    stage = "eraser alpha";
    sketch_action(a, (struct desk_action){.id = SK_ERASER, .flags = DESK_WIDGET_ACTIVATED});
    if (win_click(a, (struct desk_rect){x, y, 1, 1}) || (active_layer(s)->pixels[pos] >> 24) != 0 ||
        render_project(s)[pos] != blue)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (render_project(s)[pos] != red)
        goto done;
    stage = "opacity";
    desk_ui_focus(&a->ui, SK_OPACITY);
    for (int i = 0; i < 3; i++)
        if (win_key(a, SDL_SCANCODE_PAGEDOWN, 0))
            goto done;
    uint32_t mixed = render_project(s)[pos];
    if (mixed == red || mixed == blue || active_layer(s)->opacity >= 100 ||
        active_layer(s)->opacity <= 0)
        goto done;
    stage = "visibility and history";
    if (win_click(a, s->visibility.frame) || render_project(s)[pos] != blue)
        goto done;
    uint64_t hidden_revision = s->doc.states[s->doc.index].revision;
    uint32_t hidden_pixel = active_layer(s)->pixels[pos];
    sketch_action(a, (struct desk_action){.id = SK_RECT_FILL, .flags = DESK_WIDGET_ACTIVATED});
    sketch_test_drag(a, x - 20, y - 20, 40, 40);
    if (s->doc.states[s->doc.index].revision != hidden_revision ||
        active_layer(s)->pixels[pos] != hidden_pixel || render_project(s)[pos] != blue)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (render_project(s)[pos] != mixed)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_REDO, .flags = DESK_WIDGET_ACTIVATED});
    if (render_project(s)[pos] != blue)
        goto done;
    sketch_action(a, (struct desk_action){.id = SK_UNDO, .flags = DESK_WIDGET_ACTIVATED});
    if (render_project(s)[pos] != mixed)
        goto done;
    stage = "project round trip and PNG export";
    if (!save_project(s, project) || !open_project(s, project) || s->doc.width != 640 ||
        s->doc.height != 480 || layer_current(&s->doc)->count != 3 || render_project(s)[pos] != mixed ||
        !export_image(s, png) || !win_pixels_load(png, &loaded, &w, &h) || w != 640 || h != 480 ||
        loaded[pos] != mixed)
        goto done;
    stage = "dirty project PNG export";
    if (drawing_dirty(s))
        goto done;
    desk_ui_focus(&a->ui, SK_OPACITY);
    if (win_key(a, SDL_SCANCODE_PAGEDOWN, 0) || !drawing_dirty(s))
        goto done;
    uint32_t changed = render_project(s)[pos];
    if (changed == mixed || !export_image(s, png) || !drawing_dirty(s))
        goto done;
    free(loaded);
    loaded = NULL;
    if (!win_pixels_load(png, &loaded, &w, &h) || w != 640 || h != 480 || loaded[pos] != changed)
        goto done;
    stage = "captures";
    win_layout(a);
    if (!s->panel || win_capture(a, "layers") || win_resize_test(a, 504, 416))
        goto done;
    win_layout(a);
    if (!s->panel || win_capture(a, "layers-compact"))
        goto done;
    ok = 1;
done:
    if (!ok)
        fprintf(stderr, "layer UI test failed: %s (%s)\n", stage, a->status);
    free(loaded);
    SDL_RemovePath(png);
    SDL_RemovePath(project);
    SDL_RemovePath(dir);
    return !ok;
}
