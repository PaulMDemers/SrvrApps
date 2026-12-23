/* New canvas is a modal form. Storage is limited by the shared bitmap contract. */
enum { NEW_WIDTH = 1, NEW_HEIGHT, NEW_SWAP, NEW_CANCEL, NEW_CREATE };
struct sketch_new_form {
    struct desk_ui ui;
    struct desk_text_buffer width_text, height_text;
    struct desk_edit width, height;
    struct desk_button swap, cancel, create;
    char width_buf[16], width_undo[16], height_buf[16], height_undo[16];
    char message[96];
};

static int sketch_new_number(const char *text, uint32_t *value) {
    uint32_t n = 0;
    if (!text[0])
        return 0;
    for (const char *p = text; *p; p++) {
        if (*p < '0' || *p > '9' || n > 4096)
            return 0;
        n = n * 10 + (unsigned)(*p - '0');
    }
    if (!n || n > 4096)
        return 0;
    *value = n;
    return 1;
}

static int sketch_new_dimensions(const char *width, const char *height, uint32_t *w, uint32_t *h) {
    return sketch_new_number(width, w) && sketch_new_number(height, h) &&
           desk_bitmap_storage_bytes(*w, *h, 4) != 0;
}

static void sketch_new_layout(struct sketch_new_form *f, struct desk_canvas *c,
                              const struct desk_theme *theme) {
    int w = SDL_min(c->width - 32, 440), h = 248;
    int x = (c->width - w) / 2, y = (c->height - h) / 2;
    desk_edit_configure(&f->width, (struct desk_rect){x + 24, y + 70, (w - 72) / 2, 32}, theme->body, 1);
    desk_edit_configure(&f->height, (struct desk_rect){x + 48 + (w - 72) / 2, y + 70, (w - 72) / 2, 32},
                        theme->body, 1);
    desk_button_configure(&f->swap, (struct desk_rect){x + 24, y + 116, 100, 32}, 1);
    desk_button_configure(&f->cancel, (struct desk_rect){x + w - 224, y + 192, 96, 32}, 1);
    desk_button_configure(&f->create, (struct desk_rect){x + w - 120, y + 192, 96, 32}, 1);
    desk_ui_layout_changed(&f->ui);
}

static int sketch_new_init(struct sketch_new_form *f) {
    memset(f, 0, sizeof *f);
    desk_ui_init(&f->ui);
    desk_text_buffer_init(&f->width_text, f->width_buf, f->width_undo, sizeof f->width_buf);
    desk_text_buffer_init(&f->height_text, f->height_buf, f->height_undo, sizeof f->height_buf);
    desk_text_buffer_set(&f->width_text, "640", 3);
    desk_text_buffer_set(&f->height_text, "480", 3);
    desk_edit_init(&f->width, &f->width_text, 0);
    desk_edit_init(&f->height, &f->height_text, 0);
    desk_button_centered(&f->swap, 1);
    desk_button_centered(&f->cancel, 1);
    desk_button_centered(&f->create, 1);
    if (desk_ui_add(&f->ui, NEW_WIDTH, DESK_CONTROL_EDIT, &f->width, "Width in pixels") ||
        desk_ui_add(&f->ui, NEW_HEIGHT, DESK_CONTROL_EDIT, &f->height, "Height in pixels") ||
        desk_ui_add(&f->ui, NEW_SWAP, DESK_CONTROL_BUTTON, &f->swap, "Swap") ||
        desk_ui_add(&f->ui, NEW_CANCEL, DESK_CONTROL_BUTTON, &f->cancel, "Cancel") ||
        desk_ui_add(&f->ui, NEW_CREATE, DESK_CONTROL_BUTTON, &f->create, "Create"))
        return 0;
    return 1;
}

static void sketch_new(win_app *a) {
    struct sketch *s = a->data;
    struct sketch_new_form f;
    if (!sketch_new_init(&f)) {
        win_status(a, "Could not open New canvas");
        return;
    }
    struct desk_ui *parent = a->host.ui;
    a->host.ui = &f.ui;
    sketch_new_layout(&f, &a->host.canvas, &a->theme);
    desk_ui_focus(&f.ui, NEW_WIDTH);
    desk_text_buffer_select(&f.width_text, 0, f.width_text.length);
    if (srvrui_sdl3_sync_text_input(&a->host))
        a->failed = 1;
    uint32_t w = 0, h = 0;
    int accepted = 0, captured_default = 0, captured_invalid = 0;
    while (!a->failed) {
        struct desk_canvas *c = &a->host.canvas;
        int pw = SDL_min(c->width - 32, 440), px = (c->width - pw) / 2, py = (c->height - 248) / 2;
        desk_clip(c, (struct desk_rect){0, 0, c->width, c->height});
        desk_fill(c, (struct desk_rect){0, 0, c->width, c->height}, a->theme.surface);
        desk_fill(c, (struct desk_rect){px, py, pw, 248}, a->theme.border);
        desk_fill(c, (struct desk_rect){px + 1, py + 1, pw - 2, 246}, desk_theme_field(&a->theme));
        desk_fill(c, (struct desk_rect){px + 1, py + 1, pw - 2, 3}, a->theme.accent);
        desk_text(c, a->theme.heading, px + 24, py + 14, "New canvas", a->theme.text);
        win_label(a, c, (struct desk_rect){px + 24, py + 44, 120, 24}, "Width (pixels)");
        win_label(a, c, (struct desk_rect){px + 48 + (pw - 72) / 2, py + 44, 130, 24},
                  "Height (pixels)");
        win_label(a, c, (struct desk_rect){px + 24, py + 155, pw - 48, 30},
                  f.message[0] ? f.message : "1–4096 per side, maximum 4,194,304 pixels");
        desk_ui_draw(c, &f.ui, &a->theme);
        srvrui_sdl3_draw_preedit(&a->host, &a->theme);
        if (srvrui_sdl3_present(&a->host)) {
            a->failed = 1;
            break;
        }
        if (a->smoke && ((!f.message[0] && !captured_default) || (f.message[0] && !captured_invalid))) {
            int invalid = f.message[0] != 0;
            if (win_capture_surface(a, invalid ? "new-invalid" : "new-dialog")) {
                a->failed = 1;
                break;
            }
            if (invalid)
                captured_invalid = 1;
            else
                captured_default = 1;
        }
        SDL_Event e;
        if (!SDL_WaitEvent(&e)) {
            a->failed = 1;
            break;
        }
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)
            break;
        if (e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || e.type == SDL_EVENT_QUIT ||
            e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            SDL_PushEvent(&e);
            break;
        }
        struct desk_action x = srvrui_sdl3_event(&a->host, &e);
        if (x.flags & SRVRUI_SDL3_ERROR) {
            a->failed = 1;
            break;
        }
        if (srvrui_sdl3_sync_text_input(&a->host)) {
            a->failed = 1;
            break;
        }
        if ((x.id == NEW_WIDTH || x.id == NEW_HEIGHT) && (x.flags & DESK_WIDGET_CHANGED))
            f.message[0] = 0;
        if (x.id == NEW_CANCEL && (x.flags & DESK_WIDGET_ACTIVATED))
            break;
        if (x.id == NEW_SWAP && (x.flags & DESK_WIDGET_ACTIVATED)) {
            char temp[16];
            f.message[0] = 0;
            SDL_strlcpy(temp, f.width_text.data, sizeof temp);
            desk_text_buffer_set(&f.width_text, f.height_text.data, strlen(f.height_text.data));
            desk_text_buffer_set(&f.height_text, temp, strlen(temp));
        }
        if ((x.id == NEW_CREATE && (x.flags & DESK_WIDGET_ACTIVATED)) ||
            ((x.id == NEW_WIDTH || x.id == NEW_HEIGHT) && (x.flags & DESK_EDIT_SUBMIT))) {
            if (!sketch_new_dimensions(f.width_text.data, f.height_text.data, &w, &h)) {
                unsigned focus = NEW_WIDTH;
                const char *message = "Width must be 1 to 4096 pixels";
                if (sketch_new_number(f.width_text.data, &w)) {
                    if (!sketch_new_number(f.height_text.data, &h)) {
                        focus = NEW_HEIGHT;
                        message = "Height must be 1 to 4096 pixels";
                    } else
                        message = "Maximum area is 4,194,304 pixels";
                }
                SDL_strlcpy(f.message, message, sizeof f.message);
                desk_ui_focus(&f.ui, focus);
                struct desk_text_buffer *text = focus == NEW_WIDTH ? &f.width_text : &f.height_text;
                desk_text_buffer_select(text, 0, text->length);
                if (srvrui_sdl3_sync_text_input(&a->host))
                    a->failed = 1;
            } else {
                accepted = 1;
                break;
            }
        }
    }
    a->host.ui = parent;
    if (srvrui_sdl3_sync_text_input(&a->host))
        a->failed = 1;
    a->dirty = 1;
    if (!accepted || a->failed || !sketch_discard(a))
        return;
    if (!set_image(s, w, h, NULL)) {
        win_status(a, "Not enough memory for the new canvas");
        return;
    }
    s->tool = SK_PEN;
    apply_tool(s);
    desk_image_fit(&s->paint.view);
    win_layout(a);
    win_status(a, "New canvas · %u × %u pixels", w, h);
}
