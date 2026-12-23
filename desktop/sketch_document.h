// The paint widget works on one mutable bitmap. In a project the layer
// snapshots are authoritative, and the image view displays a separate composite.
static struct layer *active_layer(struct sketch *s) {
    if (!s->doc.width)
        return NULL;
    struct layer_stack *stack = layer_current(&s->doc);
    return &stack->layers[stack->active];
}
static int drawing_dirty(struct sketch *s) {
    return s->doc.width ? layer_dirty(&s->doc) || s->bitmap.active : desk_bitmap_dirty(&s->bitmap);
}
static void release_project(struct sketch *s) {
    layer_destroy(&s->doc);
    free(s->composite);
    s->composite = NULL;
    s->panel = s->renaming = 0;
}
static void load_active(struct sketch *s) {
    struct desk_bitmap *b = &s->bitmap;
    size_t bytes = (size_t)s->doc.width * s->doc.height * sizeof(uint32_t);
    int resized = b->width != s->doc.width || b->height != s->doc.height;
    b->width = s->doc.width;
    b->height = s->doc.height;
    b->active = b->changed = 0;
    b->index = 0;
    b->count = 1;
    b->saved_revision = b->next_revision = b->revisions[0] = 1;
    memcpy(b->pixels, active_layer(s)->pixels, bytes);
    memcpy(b->frames[0], b->pixels, bytes);
    if (resized)
        desk_paint_bind(&s->paint, b);
    s->paint.view.pixels = s->composite;
    s->synced = desk_bitmap_revision(b);
    s->render_needed = 1;
    s->selection = 0;
}
static void publish_edit(win_app *a) {
    struct sketch *s = a->data;
    if (!s->doc.width || s->bitmap.active || s->synced == desk_bitmap_revision(&s->bitmap))
        return;
    if (!layer_commit_pixels(&s->doc, s->bitmap.pixels)) {
        load_active(s);
        win_status(a, "Could not keep the edit. Previous pixels restored.");
        return;
    }
    s->synced = desk_bitmap_revision(&s->bitmap);
    s->render_needed = 1;
}
static const uint32_t *render_project(struct sketch *s) {
    if (!s->doc.width)
        return s->bitmap.pixels;
    struct layer *layer = active_layer(s);
    int opacity = layer->opacity;
    if (s->opacity.dragging)
        layer->opacity = s->opacity.value;
    if (s->render_needed || s->bitmap.active || s->opacity.dragging) {
        layer_render(&s->doc, s->bitmap.pixels, s->composite);
        s->render_needed = s->bitmap.active || s->opacity.dragging;
    }
    layer->opacity = opacity;
    return s->composite;
}
static int install_project(struct sketch *s, uint32_t w, uint32_t h, const struct layer_stack *stack,
                           int modified) {
    struct layer_doc doc = {0};
    if (!desk_bitmap_storage_bytes(w, h, 4) || !layer_init(&doc, w, h, stack))
        return 0;
    uint32_t *preview = malloc((size_t)w * h * sizeof(uint32_t));
    if (!preview || !set_image(s, w, h, NULL)) {
        layer_destroy(&doc);
        free(preview);
        return 0;
    }
    s->doc = doc;
    s->composite = preview;
    s->panel = 1;
    if (modified)
        layer_unsaved(&s->doc);
    load_active(s);
    return 1;
}
// Promote only when the first layer operation is requested. Simply opening
// the panel leaves the normal PNG save behavior and original undo stack alone.
static void sketch_history_sync(struct sketch *s);
static int start_project(struct sketch *s) {
    if (s->doc.width)
        return 1;
    struct desk_bitmap *b = &s->bitmap;
    sketch_history_sync(s);
    // Retain recent flat edits back to the last canvas dimension change.
    unsigned first_frame = b->index;
    while (first_frame) {
        int same_size = 0;
        for (unsigned i = 0; i < DESK_BITMAP_HISTORY; i++)
            if (s->dimensions[i].revision == b->revisions[first_frame - 1])
                same_size = s->dimensions[i].width == b->width && s->dimensions[i].height == b->height;
        if (!same_size)
            break;
        first_frame--;
    }
    struct layer_stack first = {.count = 1, .layers = {{"Background", 1, 100, b->frames[first_frame]}}};
    uint32_t *preview = malloc((size_t)b->width * b->height * sizeof(uint32_t));
    if (!preview || !layer_init(&s->doc, b->width, b->height, &first)) {
        free(preview);
        return 0;
    }
    layer_unsaved(&s->doc);
    for (unsigned i = first_frame; i <= b->index; i++) {
        if (i != first_frame && !layer_commit_pixels(&s->doc, b->frames[i])) {
            layer_destroy(&s->doc);
            free(preview);
            return 0;
        }
        if (b->revisions[i] == b->saved_revision)
            layer_saved(&s->doc);
    }
    s->composite = preview;
    load_active(s);
    return 1;
}
static int open_project(struct sketch *s, const char *path) {
    struct layer_stack input = {0};
    uint32_t w, h;
    if (!project_read(path, &w, &h, &input))
        return 0;
    int ok = install_project(s, w, h, &input, 0);
    project_release(&input);
    return ok;
}
static int save_project(struct sketch *s, const char *path) {
    if (!project_write(path, s->doc.width, s->doc.height, layer_current(&s->doc)))
        return 0;
    layer_saved(&s->doc);
    return 1;
}
static int export_image(struct sketch *s, const char *path) {
    if (!win_pixels_save_png(path, render_project(s), s->bitmap.width, s->bitmap.height))
        return 0;
    if (!s->doc.width)
        s->bitmap.saved_revision = desk_bitmap_revision(&s->bitmap);
    return 1;
}

static int crop_layers(struct sketch *s, int x0, int y0, unsigned w, unsigned h) {
    struct layer_stack crop = *layer_current(&s->doc);
    int n = 0;
    for (; n < crop.count; n++) {
        const uint32_t *source = crop.layers[n].pixels;
        uint32_t *out = malloc((size_t)w * h * sizeof(uint32_t));
        if (!out)
            break;
        for (unsigned y = 0; y < h; y++)
            memcpy(out + (size_t)y * w, source + (size_t)(y0 + y) * s->doc.width + x0,
                   w * sizeof(uint32_t));
        crop.layers[n].pixels = out;
    }
    int ok = n == crop.count && install_project(s, w, h, &crop, 1);
    while (n)
        free(crop.layers[--n].pixels);
    return ok;
}

static int writable_layer(win_app *a) {
    struct layer *layer = active_layer(a->data);
    if (!layer || (layer->visible && layer->opacity))
        return 1;
    win_status(a, "Show the layer and raise its opacity before drawing");
    return 0;
}

static void clear_region(struct sketch *s, int x, int y, unsigned w, unsigned h) {
    for (unsigned row = 0; row < h; row++) {
        uint32_t *p = s->bitmap.pixels + (size_t)(y + row) * s->bitmap.width + x;
        memset(p, s->doc.width ? 0 : 255, w * sizeof(*p));
    }
    s->bitmap.changed = 1;
}

// The widget's eraser draws white on a flat canvas. An editable layer
// needs a transparent stroke instead, including when the source is white.
static void erase_line(struct sketch *s, int x, int y) {
    int dx = abs(x - s->x0), dy = -abs(y - s->y0), sx = x > s->x0 ? 1 : -1, sy = y > s->y0 ? 1 : -1,
        err = dx + dy;
    int size = (int)s->paint.size;
    for (;;) {
        for (int j = -size / 2; j <= (size - 1) / 2; j++)
            for (int i = -size / 2; i <= (size - 1) / 2; i++) {
                int px = s->x0 + i, py = s->y0 + j;
                int ix = i * 2 + 1 - size % 2, iy = j * 2 + 1 - size % 2;
                if ((unsigned)px < s->bitmap.width && (unsigned)py < s->bitmap.height &&
                    ix * ix + iy * iy <= size * size)
                    s->bitmap.pixels[(size_t)py * s->bitmap.width + px] = 0;
            }
        if (s->x0 == x && s->y0 == y)
            break;
        int twice = 2 * err;
        if (twice >= dy) {
            err += dy;
            s->x0 += sx;
        }
        if (twice <= dx) {
            err += dx;
            s->y0 += sy;
        }
    }
    s->bitmap.changed = 1;
}
