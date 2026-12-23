#include "host.h"
#include "pixels.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/desk_color_panel.h>
#include <srvros/desk_text.h>
#include <srvros/desk_shapes.h>
#include "sketch_layers.h"
#include "sketch_project.h"

enum {
    SK_OPEN = 1,
    SK_NEW,
    SK_SAVE,
    SK_LAYERS,
    SK_PEN,
    SK_LINE,
    SK_BOX,
    SK_PAN,
    SK_EYEDROPPER,
    SK_ERASER,
    SK_FILL,
    SK_RECT_FILL,
    SK_ELLIPSE,
    SK_ELLIPSE_FILL,
    SK_SELECT,
    SK_CROP,
    SK_ROTATE_LEFT,
    SK_ROTATE_RIGHT,
    SK_FLIP_H,
    SK_FLIP_V,
    SK_BRIGHTNESS,
    SK_UNDO,
    SK_REDO,
    SK_COLOR,
    SK_SMALLER,
    SK_LARGER,
    SK_CLEAR,
    SK_FIT,
    SK_ACTUAL,
    SK_OUT,
    SK_IN,
    SK_EXPORT,
    SK_CANVAS,
    SK_ROWS,
    SK_OPACITY,
    SK_NAME,
    SK_ADD,
    SK_VISIBILITY,
    SK_MANAGE,
    SK_RENAME,
    SK_UP,
    SK_DOWN,
    SK_DUPLICATE,
    SK_DELETE
};
struct sketch {
    struct layer_doc doc;
    uint32_t *composite;
    uint64_t synced;
    int panel, renaming, render_needed;
    struct desk_rect panel_frame;
    struct desk_button add_layer, visibility, manage;
    char visibility_label[16];
    struct desk_slider opacity;
    struct desk_edit name;
    struct desk_text_buffer name_text;
    char name_buf[64], name_undo[64];
    struct desk_collection_view rows;
    struct desk_collection_slot slots[330]; // 50px rows up to the widget height limit
    uint64_t selected;
    struct desk_bitmap bitmap;
    struct desk_paint paint;
    void *arena;
    unsigned tool;
    uint32_t color;
    int special_press, capture_brightness;
    int gesture, x0, y0, x1, y1;
    int selection, sx0, sy0, sx1, sy1;
    int moving, move_x, move_y, move_w, move_h;
    uint32_t *clipboard;
    unsigned clip_w, clip_h;
    struct {
        uint64_t revision;
        uint32_t width, height;
    } dimensions[DESK_BITMAP_HISTORY];
};
static const char *labels[] = {"Open",
                               "New",
                               "Save",
                               "Layers",
                               "Pen",
                               "Line",
                               "Box",
                               "Pan",
                               "Pick",
                               "Eraser",
                               "Fill",
                               "Filled box",
                               "Ellipse",
                               "Filled ellipse",
                               "Select",
                               "Crop",
                               "Rotate left",
                               "Rotate right",
                               "Flip horizontal",
                               "Flip vertical",
                               "Brightness",
                               "Undo",
                               "Redo",
                               "Color",
                               "Size -",
                               "Size +",
                               "Clear",
                               "Fit",
                               "100%",
                               "-",
                               "+",
                               "Export PNG"};
static void apply_tool(struct sketch *s) {
    enum desk_paint_tool tool =
        s->tool <= SK_PAN ? (enum desk_paint_tool)(s->tool - SK_PEN) : DESK_PAINT_PEN;
    desk_paint_tool(&s->paint, tool, s->tool == SK_ERASER ? 0xffffff : s->color, s->paint.size);
}
/* Workspace contains one entry per pixel; painting a pixel marks it visited. */
static int sketch_fill(struct desk_bitmap *b, int x, int y, uint32_t rgb, uint32_t *queue,
                       size_t capacity) {
    size_t count = (size_t)b->width * b->height, head = 0, tail = 0;
    uint32_t start = (uint32_t)((size_t)y * b->width + (unsigned)x);
    uint32_t original = b->pixels[start], replacement = rgb | 0xff000000u;
    if (original == replacement)
        return 0;
    if (!queue || capacity < count || desk_bitmap_begin(b))
        return -1;
    queue[tail++] = start;
    desk_bitmap_line(b, x, y, x, y, rgb, 1);
    while (head < tail) {
        uint32_t pos = queue[head++], px = pos % b->width, py = pos / b->width;
        uint32_t neighbors[4];
        unsigned n = 0;
        if (px)
            neighbors[n++] = pos - 1;
        if (px + 1 < b->width)
            neighbors[n++] = pos + 1;
        if (py)
            neighbors[n++] = pos - b->width;
        if (py + 1 < b->height)
            neighbors[n++] = pos + b->width;
        for (unsigned i = 0; i < n; i++) {
            uint32_t next = neighbors[i];
            if (b->pixels[next] == original) {
                queue[tail++] = next;
                int nx = (int)(next % b->width), ny = (int)(next / b->width);
                desk_bitmap_line(b, nx, ny, nx, ny, rgb, 1);
            }
        }
    }
    return desk_bitmap_commit(b);
}
static void release_project(struct sketch *s);
static int set_image(struct sketch *s, uint32_t w, uint32_t h, const uint32_t *pixels) {
    size_t bytes = desk_bitmap_storage_bytes(w, h, 4);
    void *arena;
    struct desk_bitmap bitmap;
    if (!bytes || !(arena = malloc(bytes)))
        return 0;
    if (desk_bitmap_init(&bitmap, arena, bytes, w, h, 4, pixels) != 0) {
        free(arena);
        return 0;
    }
    desk_paint_event(&s->paint, (struct desk_widget_event){.type = DESK_WIDGET_CANCEL});
    release_project(s);
    free(s->arena);
    s->selection = 0;
    s->arena = arena;
    s->bitmap = bitmap;
    memset(s->dimensions, 0, sizeof(s->dimensions));
    return desk_paint_bind(&s->paint, &s->bitmap) == 0;
}
#include "sketch_document.h"
#include "sketch_panel.h"
static int sketch_discard(win_app *a) {
    struct sketch *s = a->data;
    if (!drawing_dirty(s))
        return 1;
    return win_confirm(a, "Discard unsaved changes to this drawing?", "Discard", 0) == 1;
}
static void sketch_cancel_gesture(win_app *a) {
    struct sketch *s = a->data;
    if (!s->gesture)
        return;
    if (s->moving) {
        desk_bitmap_cancel(&s->bitmap);
        s->sx0 = s->move_x;
        s->sy0 = s->move_y;
        s->sx1 = s->move_x + s->move_w - 1;
        s->sy1 = s->move_y + s->move_h - 1;
        s->moving = 0;
    } else if (s->tool == SK_SELECT)
        s->selection = 0;
    else
        desk_bitmap_cancel(&s->bitmap);
    s->gesture = 0;
    a->pointer_capture = 0;
    SDL_CaptureMouse(false);
    a->dirty = 1;
}
#include "sketch_new.h"
#include "sketch_transform.h"
static void sketch_open(win_app *a, const char *path) {
    struct sketch *s = a->data;
    uint32_t *pixels, w, h;
    sketch_cancel_gesture(a);
    if (!sketch_discard(a))
        return;
    const char *ext = strrchr(path, '.');
    if (ext && !SDL_strcasecmp(ext, ".srsketch")) {
        if (open_project(s, path)) {
            win_layout(a);
            win_status(a, "Opened project · %d layers", layer_current(&s->doc)->count);
        } else
            win_status(a, "Could not read Sketch project. Drawing unchanged.");
        return;
    }
    if (!win_pixels_load(path, &pixels, &w, &h)) {
        win_status(a, "Could not open image");
        return;
    }
    if (!set_image(s, w, h, pixels))
        win_status(a, "Image is too large");
    else {
        win_status(a, "Opened image");
        win_layout(a);
    }
    free(pixels);
    a->dirty = 1;
}
static void sketch_overlay(win_app *a, struct desk_canvas *c);
static int sketch_init(win_app *a) {
    a->overlay = sketch_overlay;
    a->group_title = "Image";
    a->group_first = SK_CROP;
    a->group_last = SK_BRIGHTNESS;
    struct sketch *s = a->data;
    desk_paint_init(&s->paint);
    if (!set_image(s, 640, 480, NULL))
        return -1;
    s->tool = SK_PEN;
    s->color = 0;
    desk_paint_tool(&s->paint, DESK_PAINT_PEN, s->color, 2);
    win_status(a, "Choose a tool and drag on the canvas. Save exports a PNG.");
    if (win_tools(a, labels, SDL_arraysize(labels)))
        return -1;
    SDL_strlcpy(a->tool_items[SK_NEW - 1].shortcut, "Ctrl+N", sizeof a->tool_items[0].shortcut);
    SDL_strlcpy(a->tool_items[SK_UNDO - 1].shortcut, "Ctrl+Z", sizeof a->tool_items[0].shortcut);
    SDL_strlcpy(a->tool_items[SK_REDO - 1].shortcut, "Ctrl+Y", sizeof a->tool_items[0].shortcut);
    SDL_strlcpy(a->tool_items[SK_LAYERS - 1].shortcut, "F7", sizeof a->tool_items[0].shortcut);
    SDL_strlcpy(a->tool_items[SK_SAVE - 1].shortcut, "Ctrl+S", sizeof a->tool_items[0].shortcut);
    if (desk_ui_add(&a->ui, SK_CANVAS, DESK_CONTROL_PAINT, &s->paint, "Canvas") || panel_init(a))
        return -1;
    return 0;
}
static void sketch_layout(win_app *a) {
    struct sketch *s = a->data;
    struct desk_rect b = a->body;
    publish_edit(a);
    a->tool_items[SK_UNDO - 1].flags =
        (s->doc.width ? layer_can_undo(&s->doc) : s->bitmap.index != 0) ? 0 : DESK_MENU_DISABLED;
    a->tool_items[SK_CROP - 1].flags = s->selection ? 0 : DESK_MENU_DISABLED;
    a->tool_items[SK_REDO - 1].flags =
        (s->doc.width ? layer_can_redo(&s->doc) : s->bitmap.index + 1 < s->bitmap.count)
            ? 0
            : DESK_MENU_DISABLED;
    for (unsigned i = SK_PEN; i <= SK_SELECT; i++) {
        int active = i == s->tool;
        a->tool_items[i - 1].flags = active ? DESK_MENU_CHECKED : 0;
        snprintf(a->tool_items[i - 1].label, 40, "%s%s", labels[i - 1], active ? " *" : "");
    }
    struct desk_rect r = {b.x + 6, b.y + 74, b.w - 12, b.h - 80};
    panel_layout(a, &r);
    desk_paint_configure(&s->paint, r, 1);
}
static void sketch_draw(win_app *a, struct desk_canvas *canvas) {
    struct sketch *s = a->data;
    render_project(s);
    panel_draw(a, canvas);
    char hint[160];
    desk_fill(canvas, (struct desk_rect){a->body.x + 7, a->body.y + 45, 20, 20}, a->theme.border);
    desk_fill(canvas, (struct desk_rect){a->body.x + 8, a->body.y + 46, 18, 18}, s->color);
    if (s->tool == SK_SELECT && s->selection)
        snprintf(hint, sizeof(hint), "%d × %d · Move · Ctrl+C/X/V · Esc", abs(s->sx1 - s->sx0) + 1,
                 abs(s->sy1 - s->sy0) + 1);
    else if (s->tool == SK_SELECT)
        snprintf(hint, sizeof(hint), "Drag to select · Ctrl+V paste");
    else if (s->tool == SK_EYEDROPPER)
        snprintf(hint, sizeof(hint), "Eyedropper · click a pixel to sample its color");
    else if (s->tool == SK_FILL)
        snprintf(hint, sizeof(hint), "Fill · click a region to fill it");
    else if (s->tool == SK_PAN)
        snprintf(hint, sizeof(hint), "Pan · drag to move the canvas");
    else if (s->tool == SK_ERASER)
        snprintf(hint, sizeof(hint), "Eraser · size %u · drag to erase", s->paint.size);
    else
        snprintf(hint, sizeof(hint), "%s · size %u · drag to draw", labels[s->tool - 1], s->paint.size);
    win_label(a, canvas, (struct desk_rect){a->body.x + 36, a->body.y + 45, a->body.w - 42, 24}, hint);
}
static void choose_color(win_app *a, struct sketch *s) {
    struct desk_color_panel panel;
    desk_color_panel_init(&panel);
    struct desk_canvas *c = &a->host.canvas;
    desk_color_panel_configure(&panel, (struct desk_rect){0, 0, c->width, c->height});
    desk_color_panel_open(&panel, s->color);
    for (;;) {
        desk_color_panel_draw(c, &panel, &a->theme);
        if (srvrui_sdl3_present(&a->host)) {
            a->failed = 1;
            break;
        }
        SDL_Event e;
        if (!SDL_WaitEvent(&e))
            break;
        struct desk_action x = {0};
        if (e.type == SDL_EVENT_KEY_DOWN) {
            struct srv_key_event k = {.usage = e.key.scancode,
                                      .flags = SRV_KEY_DOWN_EVENT,
                                      .modifiers = (e.key.mod & SDL_KMOD_SHIFT) ? SRV_KEY_SHIFT : 0};
            x = desk_color_panel_key(&panel, &k);
        } else if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                   e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            int move = e.type == SDL_EVENT_MOUSE_MOTION;
            if (!move && e.button.button != SDL_BUTTON_LEFT)
                continue;
            struct desk_widget_event p = {
                DESK_WIDGET_POINTER, (int)((move ? e.motion.x : e.button.x) / a->host.coordinate_scale),
                (int)((move ? e.motion.y : e.button.y) / a->host.coordinate_scale),
                move ? !!(e.motion.state & SDL_BUTTON_LMASK) : e.button.down,
                e.type == SDL_EVENT_MOUSE_BUTTON_DOWN};
            x = desk_color_panel_pointer(&panel, p, e.common.timestamp / 1000);
        } else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
            desk_color_panel_focus(&panel, e.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
        } else if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
                   e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                   e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
            SDL_PushEvent(&e);
            break;
        }
        if (!(x.flags & DESK_WIDGET_ACTIVATED))
            continue;
        if (x.id == DESK_COLOR_CANCEL)
            break;
        if (x.id == DESK_COLOR_COPY)
            SDL_SetClipboardText(panel.hex);
        if (x.id == DESK_COLOR_ACCEPT) {
            s->color = panel.color;
            apply_tool(s);
            break;
        }
    }
}
static void sketch_action(win_app *a, struct desk_action action) {
    struct sketch *s = a->data;
    char path[WIN_PATH];
    if (action.id >= SK_ROWS) {
        panel_action(a, action);
        return;
    }
    if (action.id == SK_CANVAS) {
        if ((action.flags & (DESK_WIDGET_CHANGED | DESK_WIDGET_ACTIVATED)) && !s->bitmap.active)
            win_layout(a);
        return;
    }
    if (!(action.flags & DESK_WIDGET_ACTIVATED))
        return;
    switch (action.id) {
    case SK_NEW:
        sketch_new(a);
        break;
    case SK_OPEN:
        if (win_choose(a, 0, L"Sketch projects and images\0*.srsketch;*.png;*.jpg;*.jpeg;*.bmp\0\0",
                       NULL, path))
            sketch_open(a, path);
        break;
    case SK_LAYERS:
        s->panel = !s->panel;
        s->renaming = 0;
        win_status(a, s->panel ? "Add a layer or choose Manage" : "Layers panel closed · F7 to reopen");
        break;
    case SK_SAVE:
    case SK_EXPORT: {
        int project = s->doc.width && action.id == SK_SAVE;
        if (win_choose(a, 1, project ? L"Sketch project\0*.srsketch\0\0" : L"PNG image\0*.png\0\0",
                       project ? L"srsketch" : L"png", path)) {
            const char *ext = strrchr(path, '.');
            if (!ext || SDL_strcasecmp(ext, project ? ".srsketch" : ".png"))
                win_status(a, project ? "Use a .srsketch filename" : "Use a .png filename");
            else if (project)
                win_status(a,
                           save_project(s, path) ? "Saved editable project" : "Could not save project");
            else
                win_status(a, export_image(s, path) ? "Exported PNG" : "Could not export PNG");
        }
        break;
    }
    case SK_PEN:
    case SK_LINE:
    case SK_BOX:
    case SK_PAN:
    case SK_EYEDROPPER:
    case SK_ERASER:
    case SK_FILL:
    case SK_RECT_FILL:
    case SK_ELLIPSE:
    case SK_ELLIPSE_FILL:
    case SK_SELECT:
        s->tool = action.id;
        if (s->tool != SK_SELECT && s->tool != SK_PAN && s->tool != SK_EYEDROPPER)
            s->selection = 0;
        apply_tool(s);
        win_status(a, "Selected color #%06X", (unsigned)s->color);
        break;
    case SK_CROP: {
        if (!s->selection ||
            win_confirm(a, "Crop to selection? This clears undo and redo history.", "Crop", 0) != 1)
            break;
        int x0 = s->sx0 < s->sx1 ? s->sx0 : s->sx1;
        int y0 = s->sy0 < s->sy1 ? s->sy0 : s->sy1;
        unsigned w = (unsigned)abs(s->sx1 - s->sx0) + 1, h = (unsigned)abs(s->sy1 - s->sy0) + 1;
        if (s->doc.width) {
            win_status(a, crop_layers(s, x0, y0, w, h) ? "Cropped all layers · undo history cleared"
                                                       : "Could not crop project");
            break;
        }
        uint32_t *copy = malloc((size_t)w * h * sizeof(*copy));
        if (!copy) {
            win_status(a, "Not enough memory to crop");
            break;
        }
        for (unsigned y = 0; y < h; y++)
            memcpy(copy + (size_t)y * w, s->bitmap.pixels + (size_t)(y0 + y) * s->bitmap.width + x0,
                   w * sizeof(*copy));
        if (set_image(s, w, h, copy)) {
            s->bitmap.saved_revision = 0;
            win_status(a, "Cropped image · undo history cleared");
        } else
            win_status(a, "Not enough memory to crop");
        free(copy);
        break;
    }
    case SK_UNDO:
        if (s->doc.width) {
            if (layer_undo(&s->doc)) {
                load_active(s);
                win_status(a, "Undo · Active layer · %s", active_layer(s)->name);
            }
            break;
        }
        sketch_history_sync(s);
        if (desk_bitmap_undo(&s->bitmap))
            sketch_history_restore(s);
        break;
    case SK_REDO:
        if (s->doc.width) {
            if (layer_redo(&s->doc)) {
                load_active(s);
                win_status(a, "Redo · Active layer · %s", active_layer(s)->name);
            }
            break;
        }
        sketch_history_sync(s);
        if (desk_bitmap_redo(&s->bitmap))
            sketch_history_restore(s);
        break;
    case SK_ROTATE_LEFT:
    case SK_ROTATE_RIGHT:
    case SK_FLIP_H:
    case SK_FLIP_V:
        if (s->doc.width) {
            if (layer_transform(&s->doc, LT_LEFT + action.id - SK_ROTATE_LEFT)) {
                load_active(s);
                win_status(a, "Transformed all layers");
            } else
                win_status(a, "Could not transform project");
        } else
            sketch_transform(a, action.id);
        break;
    case SK_BRIGHTNESS:
        if (writable_layer(a))
            sketch_brightness_dialog(a);
        break;
    case SK_COLOR:
        choose_color(a, s);
        break;
    case SK_SMALLER:
        if (s->paint.size > 1)
            desk_paint_tool(&s->paint, s->paint.tool, s->paint.color, s->paint.size - 1);
        win_status(a, "Brush size %u", s->paint.size);
        break;
    case SK_LARGER:
        if (s->paint.size < 32)
            desk_paint_tool(&s->paint, s->paint.tool, s->paint.color, s->paint.size + 1);
        win_status(a, "Brush size %u", s->paint.size);
        break;
    case SK_CLEAR:
        if (!s->doc.width)
            desk_bitmap_clear(&s->bitmap, 0xffffff);
        else if (writable_layer(a) && !desk_bitmap_begin(&s->bitmap)) {
            clear_region(s, 0, 0, s->bitmap.width, s->bitmap.height);
            desk_bitmap_commit(&s->bitmap);
        }
        break;
    case SK_FIT:
        desk_image_fit(&s->paint.view);
        break;
    case SK_ACTUAL:
        desk_image_actual(&s->paint.view);
        break;
    case SK_OUT:
        desk_image_zoom(&s->paint.view, -1);
        break;
    case SK_IN:
        desk_image_zoom(&s->paint.view, 1);
        break;
    default:
        return;
    }
    win_layout(a);
    a->dirty = 1;
}
static void sketch_shape(struct sketch *s) {
    int x0 = s->x0 < s->x1 ? s->x0 : s->x1, x1 = s->x0 > s->x1 ? s->x0 : s->x1;
    int y0 = s->y0 < s->y1 ? s->y0 : s->y1, y1 = s->y0 > s->y1 ? s->y0 : s->y1;
    if (s->tool == SK_RECT_FILL) {
        for (int y = y0; y <= y1; y++)
            desk_bitmap_line(&s->bitmap, x0, y, x1, y, s->color, 1);
        return;
    }
    /* Sample the ellipse at pixel centers; horizontal spans avoid gaps. */
    double rx = (x1 - x0 + 1) / 2.0, ry = (y1 - y0 + 1) / 2.0;
    double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0;
    int inset = (int)s->paint.size;
    double irx = rx - inset, iry = ry - inset;
    for (int y = y0; y <= y1; y++) {
        double dy = (y - cy) / ry;
        double extent = rx * SDL_sqrt(1.0 - dy * dy);
        int first = (int)SDL_ceil(cx - extent), last = (int)SDL_floor(cx + extent);
        int inner_first = -1, inner_last = -1;
        if (irx > 0 && iry > 0) {
            double iy = (y - cy) / iry;
            if (iy * iy < 1.0) {
                double inner = irx * SDL_sqrt(1.0 - iy * iy);
                inner_first = (int)SDL_floor(cx - inner) + 1;
                inner_last = (int)SDL_ceil(cx + inner) - 1;
                if (inner_first > inner_last)
                    inner_first = -1;
            }
        }
        if (first > last)
            continue;
        if (s->tool == SK_ELLIPSE_FILL || inner_first < 0)
            desk_bitmap_line(&s->bitmap, first, y, last, y, s->color, 1);
        else {
            if (inner_first > first)
                desk_bitmap_line(&s->bitmap, first, y, inner_first - 1, y, s->color, 1);
            if (inner_last < last)
                desk_bitmap_line(&s->bitmap, inner_last + 1, y, last, y, s->color, 1);
        }
    }
}
static void sketch_overlay(win_app *a, struct desk_canvas *c) {
    struct sketch *s = a->data;
    if (!s->selection)
        return;
    struct desk_image *v = &s->paint.view;
    int w = (int)(((uint64_t)v->width * v->scale + 65535) / 65536);
    int h = (int)(((uint64_t)v->height * v->scale + 65535) / 65536);
    struct desk_rect frame = desk_widget_inset(v->frame, 1);
    int ox = frame.x + (w < frame.w ? (frame.w - w) / 2 : -v->offset_x);
    int oy = frame.y + (h < frame.h ? (frame.h - h) / 2 : -v->offset_y);
    int x0 = s->sx0 < s->sx1 ? s->sx0 : s->sx1, x1 = s->sx0 > s->sx1 ? s->sx0 : s->sx1;
    int y0 = s->sy0 < s->sy1 ? s->sy0 : s->sy1, y1 = s->sy0 > s->sy1 ? s->sy0 : s->sy1;
    int l = ox + (int)((int64_t)x0 * v->scale / 65536),
        r = ox + (int)(((int64_t)(x1 + 1) * v->scale + 65535) / 65536) - 1;
    int t = oy + (int)((int64_t)y0 * v->scale / 65536),
        b = oy + (int)(((int64_t)(y1 + 1) * v->scale + 65535) / 65536) - 1;
    for (int x = l; x <= r; x++)
        if (x >= frame.x && x < frame.x + frame.w) {
            uint32_t color = ((x / 4) & 1) ? 0xffffff : 0;
            if (t >= frame.y && t < frame.y + frame.h)
                desk_fill(c, (struct desk_rect){x, t, 1, 1}, color);
            if (b >= frame.y && b < frame.y + frame.h)
                desk_fill(c, (struct desk_rect){x, b, 1, 1}, color);
        }
    for (int y = t; y <= b; y++)
        if (y >= frame.y && y < frame.y + frame.h) {
            uint32_t color = ((y / 4) & 1) ? 0xffffff : 0;
            if (l >= frame.x && l < frame.x + frame.w)
                desk_fill(c, (struct desk_rect){l, y, 1, 1}, color);
            if (r >= frame.x && r < frame.x + frame.w)
                desk_fill(c, (struct desk_rect){r, y, 1, 1}, color);
        }
}
static int sketch_clipboard(win_app *a, SDL_Scancode key) {
    struct sketch *s = a->data;
    int x = s->sx0 < s->sx1 ? s->sx0 : s->sx1;
    int y = s->sy0 < s->sy1 ? s->sy0 : s->sy1;
    unsigned w = (unsigned)abs(s->sx1 - s->sx0) + 1, h = (unsigned)abs(s->sy1 - s->sy0) + 1;
    if (key != SDL_SCANCODE_C && !writable_layer(a))
        return 1;
    if (key == SDL_SCANCODE_C || key == SDL_SCANCODE_X) {
        if (!s->selection) {
            win_status(a, "Select an area first");
            return 1;
        }
        uint32_t *copy = malloc((size_t)w * h * sizeof(*copy));
        if (!copy) {
            win_status(a, "Not enough memory to copy selection");
            return 1;
        }
        for (unsigned row = 0; row < h; row++)
            memcpy(copy + (size_t)row * w, s->bitmap.pixels + (size_t)(y + row) * s->bitmap.width + x,
                   w * sizeof(*copy));
        if (key == SDL_SCANCODE_X && desk_bitmap_begin(&s->bitmap)) {
            free(copy);
            win_status(a, "Could not cut selection");
            return 1;
        }
        free(s->clipboard);
        s->clipboard = copy;
        s->clip_w = w;
        s->clip_h = h;
        if (key == SDL_SCANCODE_X) {
            clear_region(s, x, y, w, h);
            desk_bitmap_commit(&s->bitmap);
        }
        win_status(a, key == SDL_SCANCODE_X ? "Cut selection" : "Copied selection");
    } else {
        if (!s->clipboard) {
            win_status(a, "Clipboard is empty");
            return 1;
        }
        x = s->selection ? x : 0;
        y = s->selection ? y : 0;
        w = s->clip_w < s->bitmap.width - (unsigned)x ? s->clip_w : s->bitmap.width - (unsigned)x;
        h = s->clip_h < s->bitmap.height - (unsigned)y ? s->clip_h : s->bitmap.height - (unsigned)y;
        if (desk_bitmap_begin(&s->bitmap)) {
            win_status(a, "Could not paste");
            return 1;
        }
        for (unsigned row = 0; row < h; row++)
            memcpy(s->bitmap.pixels + (size_t)(y + row) * s->bitmap.width + x,
                   s->clipboard + (size_t)row * s->clip_w, w * sizeof(*s->clipboard));
        s->bitmap.changed = 1;
        desk_bitmap_commit(&s->bitmap);
        s->selection = 1;
        s->sx0 = x;
        s->sy0 = y;
        s->sx1 = x + w - 1;
        s->sy1 = y + h - 1;
        s->tool = SK_SELECT;
        apply_tool(s);
        win_status(a, "Pasted selection");
    }
    win_layout(a);
    a->dirty = 1;
    return 1;
}
static int sketch_event(win_app *a, const SDL_Event *e) {
    struct sketch *s = a->data;
    if (s->gesture && (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_RESIZED ||
                       e->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                       e->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
                       (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_ESCAPE))) {
        int escape = e->type == SDL_EVENT_KEY_DOWN;
        sketch_cancel_gesture(a);
        win_layout(a);
        return escape;
    }
    if (s->gesture && (e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_KEY_UP ||
                       e->type == SDL_EVENT_TEXT_INPUT))
        return 1;
    if (s->renaming && e->type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        !desk_widget_contains(s->name.frame, (int)(e->button.x / a->host.coordinate_scale),
                              (int)(e->button.y / a->host.coordinate_scale))) {
        s->renaming = 0;
        win_layout(a);
    }
    if (!s->gesture && e->type == SDL_EVENT_KEY_DOWN) {
        SDL_Scancode key = e->key.scancode;
        if (s->renaming && a->ui.focus >= 0 && a->ui.controls[a->ui.focus].id == SK_NAME) {
            if (key != SDL_SCANCODE_ESCAPE)
                return 0;
            s->renaming = 0;
            win_layout(a);
            return 1;
        }
        if (!desk_ui_captured(&a->ui)) {
            if (key == SDL_SCANCODE_F2 && s->panel) {
                panel_edit_name(a);
                return 1;
            }
            if (key == SDL_SCANCODE_F7 || (key == SDL_SCANCODE_S && (e->key.mod & SDL_KMOD_CTRL))) {
                if (!e->key.repeat)
                    sketch_action(a, (struct desk_action){key == SDL_SCANCODE_F7 ? SK_LAYERS : SK_SAVE,
                                                          DESK_WIDGET_ACTIVATED});
                return 1;
            }
        }
    }
    if (!s->gesture && e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT &&
        s->tool != SK_EYEDROPPER && s->tool != SK_PAN &&
        desk_widget_contains(s->paint.view.frame, (int)(e->button.x / a->host.coordinate_scale),
                             (int)(e->button.y / a->host.coordinate_scale)) &&
        !writable_layer(a))
        return 1;
    if (!s->gesture && e->type == SDL_EVENT_KEY_DOWN && (e->key.mod & SDL_KMOD_CTRL) &&
        (e->key.scancode == SDL_SCANCODE_Z || e->key.scancode == SDL_SCANCODE_Y)) {
        if (!e->key.repeat && !desk_ui_captured(&a->ui)) {
            unsigned id =
                e->key.scancode == SDL_SCANCODE_Y || (e->key.mod & SDL_KMOD_SHIFT) ? SK_REDO : SK_UNDO;
            sketch_action(a, (struct desk_action){.id = id, .flags = DESK_WIDGET_ACTIVATED});
        }
        return 1;
    }
    if (!s->gesture && e->type == SDL_EVENT_KEY_DOWN && (e->key.mod & SDL_KMOD_CTRL) &&
        e->key.scancode == SDL_SCANCODE_N) {
        if (!e->key.repeat && !desk_ui_captured(&a->ui))
            sketch_new(a);
        return 1;
    }
    if (!s->gesture && e->type == SDL_EVENT_KEY_DOWN && (e->key.mod & SDL_KMOD_CTRL) &&
        (e->key.scancode == SDL_SCANCODE_C || e->key.scancode == SDL_SCANCODE_X ||
         e->key.scancode == SDL_SCANCODE_V))
        return e->key.repeat || desk_ui_captured(&a->ui) ? 1 : sketch_clipboard(a, e->key.scancode);
    if (!s->gesture && s->selection && e->type == SDL_EVENT_KEY_DOWN &&
        e->key.scancode == SDL_SCANCODE_ESCAPE) {
        s->selection = 0;
        win_layout(a);
        a->dirty = 1;
        return 1;
    }
    if ((s->tool >= SK_RECT_FILL && s->tool <= SK_SELECT) || (s->doc.width && s->tool == SK_ERASER)) {
        int down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT;
        int up = e->type == SDL_EVENT_MOUSE_BUTTON_UP && e->button.button == SDL_BUTTON_LEFT;
        int motion = e->type == SDL_EVENT_MOUSE_MOTION;
        if (down || (s->gesture && (up || motion))) {
            int x = (int)((motion ? e->motion.x : e->button.x) / a->host.coordinate_scale);
            int y = (int)((motion ? e->motion.y : e->button.y) / a->host.coordinate_scale);
            int32_t px, py;
            if (!desk_image_point(&s->paint.view, x, y, !down, &px, &py))
                return s->gesture;
            if (down) {
                s->moving = 0;
                if (s->tool == SK_SELECT && s->selection) {
                    int left = s->sx0 < s->sx1 ? s->sx0 : s->sx1,
                        top = s->sy0 < s->sy1 ? s->sy0 : s->sy1;
                    int right = s->sx0 > s->sx1 ? s->sx0 : s->sx1,
                        bottom = s->sy0 > s->sy1 ? s->sy0 : s->sy1;
                    if (px >= left && px <= right && py >= top && py <= bottom) {
                        s->moving = 1;
                        s->move_x = left;
                        s->move_y = top;
                        s->move_w = right - left + 1;
                        s->move_h = bottom - top + 1;
                    }
                }
                if ((s->tool != SK_SELECT || s->moving) && desk_bitmap_begin(&s->bitmap)) {
                    s->moving = 0;
                    return 1;
                }
                s->gesture = 1;
                a->pointer_capture = 1;
                SDL_CaptureMouse(true);
                s->x0 = px;
                s->y0 = py;
            }
            s->x1 = px;
            s->y1 = py;
            if (s->tool == SK_ERASER)
                erase_line(s, px, py);
            else if (s->moving) {
                int nx = s->move_x + px - s->x0, ny = s->move_y + py - s->y0;
                if (nx < 0)
                    nx = 0;
                if (ny < 0)
                    ny = 0;
                if (nx > (int)s->bitmap.width - s->move_w)
                    nx = (int)s->bitmap.width - s->move_w;
                if (ny > (int)s->bitmap.height - s->move_h)
                    ny = (int)s->bitmap.height - s->move_h;
                desk_bitmap_restore(&s->bitmap);
                if (nx != s->move_x || ny != s->move_y) {
                    const uint32_t *source = s->bitmap.frames[s->bitmap.index];
                    clear_region(s, s->move_x, s->move_y, s->move_w, s->move_h);
                    for (int row = 0; row < s->move_h; row++)
                        memcpy(s->bitmap.pixels + (size_t)(ny + row) * s->bitmap.width + nx,
                               source + (size_t)(s->move_y + row) * s->bitmap.width + s->move_x,
                               (size_t)s->move_w * sizeof(uint32_t));
                    s->bitmap.changed = 1;
                }
                s->sx0 = nx;
                s->sy0 = ny;
                s->sx1 = nx + s->move_w - 1;
                s->sy1 = ny + s->move_h - 1;
            } else if (s->tool == SK_SELECT) {
                s->selection = 1;
                s->sx0 = s->x0;
                s->sy0 = s->y0;
                s->sx1 = px;
                s->sy1 = py;
            } else {
                desk_bitmap_restore(&s->bitmap);
                sketch_shape(s);
            }
            if (up) {
                if (s->tool != SK_SELECT || s->moving)
                    desk_bitmap_commit(&s->bitmap);
                s->moving = 0;
                s->gesture = 0;
                a->pointer_capture = 0;
                SDL_CaptureMouse(false);
                if (s->tool == SK_SELECT)
                    win_status(a, "Selected %d × %d pixels", abs(s->sx1 - s->sx0) + 1,
                               abs(s->sy1 - s->sy0) + 1);
                win_layout(a);
            }
            a->dirty = 1;
            return 1;
        }
    }
    if (s->special_press) {
        if (e->type == SDL_EVENT_MOUSE_BUTTON_UP && e->button.button == SDL_BUTTON_LEFT) {
            s->special_press = 0;
            return 1;
        }
        if (e->type == SDL_EVENT_MOUSE_MOTION)
            return 1;
        if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST)
            s->special_press = 0;
    }
    if ((s->tool != SK_EYEDROPPER && s->tool != SK_FILL) || e->type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
        e->button.button != SDL_BUTTON_LEFT)
        return 0;
    int x = (int)(e->button.x / a->host.coordinate_scale);
    int y = (int)(e->button.y / a->host.coordinate_scale);
    struct desk_rect r = s->paint.view.frame;
    if (x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h)
        return 0;
    s->special_press = 1;
    int32_t px, py;
    if (!desk_image_point(&s->paint.view, x, y, 0, &px, &py))
        return 1;
    if (s->tool == SK_EYEDROPPER) {
        s->color = render_project(s)[(size_t)py * s->bitmap.width + px] & 0xffffffu;
        apply_tool(s);
        win_status(a, "Color sampled");
    } else {
        size_t count = (size_t)s->bitmap.width * s->bitmap.height;
        uint32_t *queue = malloc(count * sizeof(*queue));
        int result = sketch_fill(&s->bitmap, px, py, s->color, queue, queue ? count : 0);
        free(queue);
        win_status(a, result < 0 ? "Not enough workspace to fill"
                      : result   ? "Filled region"
                                 : "Color unchanged");
        win_layout(a);
    }
    a->dirty = 1;
    return 1;
}
static void sketch_destroy(win_app *a) {
    struct sketch *s = a->data;
    release_project(s);
    free(s->arena);
    free(s->clipboard);
}
static int click_tool(win_app *a, unsigned id) {
    if (id - 1 < a->tools.visible)
        return win_click(a, a->tools.buttons[id - 1].frame);
    if (win_click(a, a->tools.more.frame) || !desk_ui_flyout_active(&a->ui))
        return 1;
    struct desk_popup *popup = &a->overflow.levels[0];
    for (unsigned i = 0; i < popup->count; i++)
        if (popup->items[i].id == id)
            return win_click(a, desk_popup_row(popup, i));
    return 1;
}
#include "sketch_geometry_test.h"
#include "sketch_new_test.h"
#include "sketch_transform_test.h"
#include "sketch_layers_test.h"
#include "sketch_project_test.h"
#include "sketch_layer_ui_test.h"
static int sketch_test(win_app *a) {
    struct sketch *s = a->data;
    struct desk_rect r = s->paint.view.frame;
    int32_t px, py;
    char path[WIN_PATH];
    uint32_t *loaded = NULL, w = 0, h = 0;
    int ok;
    int n = snprintf(path, sizeof(path), "%ssketch-smoke.png", a->prefs);
    if (n <= 0 || (size_t)n >= sizeof(path) ||
        !desk_image_point(&s->paint.view, r.x + r.w / 2, r.y + r.h / 2, 0, &px, &py))
        return 1;
    ok = !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) &&
         s->bitmap.pixels[(size_t)py * s->bitmap.width + px] != 0xffffffffu;
    if (ok)
        ok = !click_tool(a, SK_UNDO) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xffffffffu;
    if (ok)
        ok = !click_tool(a, SK_REDO) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] != 0xffffffffu;
    if (ok)
        ok = win_pixels_save_png(path, s->bitmap.pixels, s->bitmap.width, s->bitmap.height) &&
             win_pixels_load(path, &loaded, &w, &h) && w == s->bitmap.width && h == s->bitmap.height &&
             loaded[(size_t)py * w + px] == s->bitmap.pixels[(size_t)py * s->bitmap.width + px];
    if (ok) {
        uint64_t revision = desk_bitmap_revision(&s->bitmap);
        sketch_action(a, (struct desk_action){.id = SK_EYEDROPPER, .flags = DESK_WIDGET_ACTIVATED});
        ok = !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) && s->color == 0 &&
             desk_bitmap_revision(&s->bitmap) == revision;
        sketch_action(a, (struct desk_action){.id = SK_ERASER, .flags = DESK_WIDGET_ACTIVATED});
        ok = ok && !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xffffffffu && s->color == 0;
        ok = ok && desk_bitmap_undo(&s->bitmap) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] != 0xffffffffu &&
             desk_bitmap_redo(&s->bitmap) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xffffffffu;
        revision = desk_bitmap_revision(&s->bitmap);
        ok = ok && sketch_fill(&s->bitmap, px, py, 0, NULL, 0) < 0 &&
             desk_bitmap_revision(&s->bitmap) == revision && !s->bitmap.active;
        sketch_action(a, (struct desk_action){.id = SK_FILL, .flags = DESK_WIDGET_ACTIVATED});
        ok = ok && !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xff000000u;
        revision = desk_bitmap_revision(&s->bitmap);
        ok = ok && !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) &&
             desk_bitmap_revision(&s->bitmap) == revision && desk_bitmap_undo(&s->bitmap) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xffffffffu;
        desk_bitmap_begin(&s->bitmap);
        desk_bitmap_line(&s->bitmap, px, py, px, py, 0, 1);
        desk_bitmap_cancel(&s->bitmap);
        ok = ok && s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xffffffffu &&
             !s->bitmap.active;
    }
    if (ok) {
        /* Build a closed boundary, fill it through the real pointer path, then
         * sample its non-black interior after zooming around the view center. */
        ok = desk_bitmap_begin(&s->bitmap) == 0;
        if (ok) {
            desk_bitmap_box(&s->bitmap, px - 25, py - 25, px + 25, py + 25, 0, 1);
            ok = desk_bitmap_commit(&s->bitmap) == 1;
        }
        s->color = 0x2673bc;
        apply_tool(s);
        sketch_action(a, (struct desk_action){.id = SK_FILL, .flags = DESK_WIDGET_ACTIVATED});
        ok = ok && !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px] == 0xff2673bcu &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px - 25] == 0xff000000u &&
             s->bitmap.pixels[(size_t)py * s->bitmap.width + px - 26] == 0xffffffffu;
        desk_image_actual(&s->paint.view);
        desk_image_zoom(&s->paint.view, 1);
        int32_t zx, zy;
        ok = ok && desk_image_point(&s->paint.view, r.x + r.w / 2, r.y + r.h / 2, 0, &zx, &zy) &&
             s->bitmap.pixels[(size_t)zy * s->bitmap.width + zx] == 0xff2673bcu;
        s->color = 0;
        sketch_action(a, (struct desk_action){.id = SK_EYEDROPPER, .flags = DESK_WIDGET_ACTIVATED});
        uint64_t revision = desk_bitmap_revision(&s->bitmap);
        ok = ok && !win_click(a, (struct desk_rect){r.x + r.w / 2, r.y + r.h / 2, 1, 1}) &&
             s->color == 0x2673bc && desk_bitmap_revision(&s->bitmap) == revision;
        win_layout(a);
        ok = ok && !win_capture(a, "filled-drawing");
    }
    desk_image_fit(&s->paint.view);
    win_layout(a);
    if (ok)
        ok = !win_resize_test(a, 504, 416) && SK_FILL - 1 >= a->tools.visible &&
             !click_tool(a, SK_FILL) && s->tool == SK_FILL;
    win_layout(a);
    free(loaded);
    SDL_RemovePath(path);
    return !ok || sketch_geometry_test(a) || sketch_new_test(a) || sketch_transform_test(a) ||
           layer_model_test() || sketch_project_test(a) || sketch_layer_ui_test(a);
}
static int sketch_close(win_app *a) {
    sketch_cancel_gesture(a);
    return sketch_discard(a);
}
const win_spec app_spec = {"Sketch",    sizeof(struct sketch), sketch_init,    sketch_layout,
                           sketch_draw, sketch_action,         sketch_event,   NULL,
                           sketch_open, sketch_close,          sketch_destroy, sketch_test};
