/* Image dimensions belong to revisions, not the shared fixed-size pixel arena. */
static void sketch_history_sync(struct sketch *s) {
    struct desk_bitmap *b = &s->bitmap;
    for (unsigned i = 0; i < DESK_BITMAP_HISTORY; i++) {
        int live = 0;
        for (unsigned j = 0; j < b->count; j++)
            if (s->dimensions[i].revision == b->revisions[j])
                live = 1;
        if (!live)
            s->dimensions[i].revision = 0;
    }
    for (unsigned j = 0; j < b->count; j++) {
        int found = 0;
        for (unsigned i = 0; i < DESK_BITMAP_HISTORY; i++)
            if (s->dimensions[i].revision == b->revisions[j])
                found = 1;
        if (!found)
            for (unsigned i = 0; i < DESK_BITMAP_HISTORY; i++)
                if (!s->dimensions[i].revision) {
                    s->dimensions[i].revision = b->revisions[j];
                    s->dimensions[i].width = b->width;
                    s->dimensions[i].height = b->height;
                    break;
                }
    }
}
static void sketch_history_restore(struct sketch *s) {
    uint64_t rev = desk_bitmap_revision(&s->bitmap);
    for (unsigned i = 0; i < DESK_BITMAP_HISTORY; i++)
        if (s->dimensions[i].revision == rev) {
            if (s->bitmap.width != s->dimensions[i].width ||
                s->bitmap.height != s->dimensions[i].height) {
                s->bitmap.width = s->dimensions[i].width;
                s->bitmap.height = s->dimensions[i].height;
                desk_paint_bind(&s->paint, &s->bitmap);
                s->selection = 0;
            }
            break;
        }
}
static void sketch_history_dimensions(struct sketch *s, uint32_t w, uint32_t h) {
    sketch_history_sync(s);
    uint64_t rev = desk_bitmap_revision(&s->bitmap);
    for (unsigned i = 0; i < DESK_BITMAP_HISTORY; i++)
        if (s->dimensions[i].revision == rev) {
            s->dimensions[i].width = w;
            s->dimensions[i].height = h;
            break;
        }
}
static void sketch_transform(win_app *a, unsigned kind) {
    struct sketch *s = a->data;
    struct desk_bitmap *b = &s->bitmap;
    uint32_t w = b->width, h = b->height,
             nw = (kind == SK_ROTATE_LEFT || kind == SK_ROTATE_RIGHT) ? h : w;
    uint32_t nh = (kind == SK_ROTATE_LEFT || kind == SK_ROTATE_RIGHT) ? w : h;
    if (b->next_revision == UINT64_MAX || desk_bitmap_begin(b)) {
        win_status(a, "Could not transform image");
        return;
    }
    sketch_history_sync(s);
    const uint32_t *src = b->frames[b->index];
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint32_t dx = x, dy = y;
            if (kind == SK_ROTATE_LEFT) {
                dx = y;
                dy = w - 1 - x;
            } else if (kind == SK_ROTATE_RIGHT) {
                dx = h - 1 - y;
                dy = x;
            } else if (kind == SK_FLIP_H)
                dx = w - 1 - x;
            else
                dy = h - 1 - y;
            b->pixels[(size_t)dy * nw + dx] = src[(size_t)y * w + x];
        }
    /* A dimension change is meaningful even if all pixel bytes match. */
    if (nw != w && !memcmp(b->pixels, src, (size_t)w * h * sizeof(uint32_t))) {
        b->active = b->changed = 0;
        if (b->index + 1 == b->capacity) {
            uint32_t *old = b->frames[0];
            memmove(b->frames, b->frames + 1, (b->capacity - 1) * sizeof(b->frames[0]));
            b->frames[b->capacity - 1] = old;
            memmove(b->revisions, b->revisions + 1, (b->capacity - 1) * sizeof(b->revisions[0]));
            b->index--;
        }
        b->index++;
        b->count = b->index + 1;
        memcpy(b->frames[b->index], b->pixels, (size_t)w * h * sizeof(uint32_t));
        b->revisions[b->index] = ++b->next_revision;
    } else
        desk_bitmap_commit(b);
    b->width = nw;
    b->height = nh;
    sketch_history_dimensions(s, nw, nh);
    if (nw != w || nh != h) {
        desk_paint_bind(&s->paint, b);
        s->selection = 0;
    }
    win_status(a, "Transformed image");
}
static unsigned sketch_brightness_pixel(unsigned c, int delta) {
    int n = (int)c + delta;
    return (unsigned)(n < 0 ? 0 : n > 255 ? 255 : n);
}
static void sketch_brightness_preview(struct sketch *s, int delta) {
    struct desk_bitmap *b = &s->bitmap;
    const uint32_t *src = b->frames[b->index];
    size_t count = (size_t)b->width * b->height;
    for (size_t i = 0; i < count; i++) {
        uint32_t p = src[i];
        if (!(p >> 24))
            continue;
        b->pixels[i] = (p & 0xff000000u) | (sketch_brightness_pixel((p >> 16) & 255, delta) << 16) |
                       (sketch_brightness_pixel((p >> 8) & 255, delta) << 8) |
                       sketch_brightness_pixel(p & 255, delta);
    }
    b->changed = delta != 0;
}
static void sketch_brightness_dialog(win_app *a) {
    struct sketch *s = a->data;
    struct desk_ui ui;
    struct desk_slider slider;
    struct desk_button apply = {0}, cancel = {0};
    struct desk_ui *parent = a->host.ui;
    if (desk_bitmap_begin(&s->bitmap)) {
        win_status(a, "Could not adjust brightness");
        return;
    }
    sketch_history_sync(s);
    desk_ui_init(&ui);
    desk_slider_init(&slider);
    desk_slider_range(&slider, -255, 255, 1);
    desk_slider_set(&slider, 0);
    desk_button_centered(&apply, 1);
    desk_button_centered(&cancel, 1);
    desk_ui_add(&ui, 1, DESK_CONTROL_SLIDER, &slider, "Brightness");
    desk_ui_add(&ui, 2, DESK_CONTROL_BUTTON, &apply, "Apply");
    desk_ui_add(&ui, 3, DESK_CONTROL_BUTTON, &cancel, "Cancel");
    struct desk_canvas *c = &a->host.canvas;
    int width = c->width, height = c->height;
    desk_slider_configure(&slider, (struct desk_rect){20, height - 72, width - 220, 28}, 1);
    desk_button_configure(&apply, (struct desk_rect){width - 190, height - 72, 80, 28}, 1);
    desk_button_configure(&cancel, (struct desk_rect){width - 100, height - 72, 80, 28}, 1);
    desk_ui_focus(&ui, 1);
    a->host.ui = &ui;
    int accept = 0, captured = 0;
    struct desk_image preview;
    desk_image_init(&preview);
    desk_image_set(&preview, render_project(s), s->bitmap.width, s->bitmap.height);
    desk_image_configure(&preview, (struct desk_rect){12, 12, width - 24, height - 124}, 1);
    desk_image_fit(&preview);
    for (;;) {
        desk_fill(c, (struct desk_rect){0, 0, width, height}, a->theme.surface);
        if (s->doc.width)
            render_project(s);
        desk_image_draw(c, &preview, &a->theme);
        desk_theme_panel(c, (struct desk_rect){8, height - 104, width - 16, 96}, &a->theme, 0, 0);
        char label[64];
        snprintf(label, sizeof(label), s->doc.width ? "Layer brightness   %+d" : "Brightness   %+d",
                 slider.value);
        desk_label_draw(c, (struct desk_rect){20, height - 98, width - 40, 24}, a->theme.body, label,
                        a->theme.text);
        desk_ui_draw(c, &ui, &a->theme);
        if (a->smoke && s->capture_brightness && slider.value && !captured) {
            if (win_capture_surface(a, "brightness"))
                a->failed = 1;
            captured = 1;
        }
        SDL_Event e;
        if (srvrui_sdl3_present(&a->host) || !SDL_WaitEvent(&e)) {
            a->failed = 1;
            break;
        }
        if ((e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) ||
            e.type == SDL_EVENT_WINDOW_FOCUS_LOST)
            break;
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
            e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
            SDL_PushEvent(&e);
            break;
        }
        int old = slider.value;
        struct desk_action x = srvrui_sdl3_event(&a->host, &e);
        if (x.flags & SRVRUI_SDL3_ERROR) {
            a->failed = 1;
            break;
        }
        if (slider.value != old)
            sketch_brightness_preview(s, slider.value);
        if (x.flags & DESK_WIDGET_ACTIVATED) {
            if (x.id == 2) {
                accept = 1;
                break;
            }
            if (x.id == 3)
                break;
        }
    }
    a->host.ui = parent;
    if (accept)
        desk_bitmap_commit(&s->bitmap);
    else
        desk_bitmap_cancel(&s->bitmap);
    win_status(a, accept ? "Brightness applied" : "Brightness canceled");
    a->dirty = 1;
}
