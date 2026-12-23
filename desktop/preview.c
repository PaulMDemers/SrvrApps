#include "host.h"
#include "pixels.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OPEN_IMAGE = 1, FIT_IMAGE, ACTUAL_IMAGE, ZOOM_OUT, ZOOM_IN, EDIT_IMAGE, IMAGE_VIEW };
enum { IDLE_MS = 2000, ONE = 65536 };
struct preview {
    struct desk_image image;
    uint32_t *pixels;
    char path[WIN_PATH];
    struct desk_rect panel;
    uint64_t last_input;
    int visible, hover, keyboard;
};
static const char *labels[] = {"Open", "Fit", "100%", "-", "+", "Sketch"};

// Fit may enlarge small images up to the viewer's maximum zoom. Keep the
// widget in fit mode so a resize recalculates from the original pixels.
static uint32_t view_scale(const struct desk_image *v) {
    if (!v->fit || !v->pixels || v->scale < ONE)
        return v->scale;
    uint32_t sx = (uint32_t)(v->frame.w - 2) * ONE / v->width;
    uint32_t sy = (uint32_t)(v->frame.h - 2) * ONE / v->height;
    return SDL_min(4u * ONE, SDL_min(sx, sy));
}

static void place_tools(win_app *a) {
    struct preview *p = a->data;
    struct desk_rect b = a->body;
    int width = 0;
    for (unsigned i = 0; i < a->tools.count; i++) {
        a->tool_items[i].flags = i && !p->pixels ? DESK_MENU_DISABLED : 0;
        width += desk_text_width(a->theme.body, labels[i]) + 24 + (i ? 5 : 0);
        desk_button_configure(&a->tools.buttons[i], (struct desk_rect){0}, 0);
    }
    if (!p->pixels) {
        desk_button_configure(&a->tools.buttons[0],
                              (struct desk_rect){(b.w - 120) / 2, b.h / 2 + 35, 120, 36}, 1);
        return;
    }
    p->panel = (struct desk_rect){(b.w - width - 84) / 2, b.h - 64, width + 84, 48};
    if (p->visible &&
        desk_toolbar_layout(&a->tools, (struct desk_rect){p->panel.x + 8, p->panel.y + 8, width, 32},
                            a->theme.body, 5))
        a->failed = 1;
}

static void reveal(win_app *a) {
    struct preview *p = a->data;
    p->last_input = SDL_GetTicks();
    if (!p->visible) {
        p->visible = 1;
        place_tools(a);
        a->dirty = 1;
    }
}

static void preview_open(win_app *a, const char *path) {
    struct preview *p = a->data;
    reveal(a);
    uint32_t *pixels, w, h;
    if (strlen(path) >= sizeof p->path) {
        win_status(a, "Path is too long");
        return;
    }
    if (!win_pixels_load(path, &pixels, &w, &h)) {
        win_status(a, "Could not open image");
        return;
    }
    if (desk_image_set(&p->image, pixels, w, h) != 0) {
        free(pixels);
        win_status(a, "Image is too large");
        return;
    }
    free(p->pixels);
    p->pixels = pixels;
    SDL_strlcpy(p->path, path, sizeof p->path);
    a->status[0] = 0;
    a->show_menu = p->hover = p->keyboard = 0;
    win_layout(a);
    desk_ui_focus(&a->ui, IMAGE_VIEW);
}

static int preview_init(win_app *a) {
    struct preview *p = a->data;
    a->full_window = a->show_menu = p->visible = 1;
    desk_image_init(&p->image);
    // Last registered controls receive pointer input first, above the image.
    if (desk_ui_add(&a->ui, IMAGE_VIEW, DESK_CONTROL_IMAGE, &p->image, "Image"))
        return -1;
    return win_tools(a, labels, SDL_arraysize(labels));
}
static void preview_layout(win_app *a) {
    struct preview *p = a->data;
    desk_image_configure(&p->image, a->body, p->pixels != NULL);
    p->hover = 0;
    place_tools(a);
}
static void centered(struct desk_canvas *c, const struct desk_font *font, int y, const char *text,
                     uint32_t color) {
    desk_text(c, font, (c->width - desk_text_width(font, text)) / 2, y, text, color);
}
static void preview_draw(win_app *a, struct desk_canvas *c) {
    struct preview *p = a->data;
    if (!p->pixels) {
        centered(c, a->theme.heading, c->height / 2 - 42, "Drop an image here", a->theme.text);
        centered(c, a->theme.body, c->height / 2 - 8, a->status[0] ? a->status : "PNG, JPEG or BMP",
                 a->theme.muted);
    } else {
        struct desk_image view = p->image;
        view.scale = view_scale(&p->image);
        struct desk_theme background = a->theme;
        background.accent = background.border = background.track = 0x19212a;
        desk_image_draw(c, &view, &background);
        if (!p->visible)
            return;
        struct desk_rect r = p->panel;
        desk_theme_glass(c, r, 0x222c37, 0x111924, 240, 12);
        char scale[16];
        snprintf(scale, sizeof scale, "%u%%", (view.scale * 100u + ONE / 2) / ONE);
        desk_text(c, a->theme.body, r.x + r.w - 35 - desk_text_width(a->theme.body, scale) / 2,
                  r.y + (r.h - a->theme.body->line_height) / 2, scale, 0xffffff);
        if (a->status[0]) {
            r.y -= 38;
            r.h = 34;
            desk_theme_glass(c, r, 0x222c37, 0x111924, 240, 9);
            centered(c, a->theme.body, r.y + 7, a->status, 0xffffff);
        }
    }
    for (unsigned i = 0; i < a->tools.count; i++)
        desk_button_draw(c, &a->tools.buttons[i], labels[i], &a->theme);
}

static void preview_action(win_app *a, struct desk_action action) {
    struct preview *p = a->data;
    char path[WIN_PATH];
    if (!(action.flags & DESK_WIDGET_ACTIVATED))
        return;
    reveal(a);
    a->status[0] = 0;
    switch (action.id) {
    case OPEN_IMAGE:
        if (win_choose(a, 0, L"Images\0*.png;*.jpg;*.jpeg;*.bmp\0All files\0*.*\0\0", NULL, path))
            preview_open(a, path);
        break;
    case FIT_IMAGE:
        desk_image_fit(&p->image);
        break;
    case ACTUAL_IMAGE:
        desk_image_actual(&p->image);
        break;
    case ZOOM_IN:
    case ZOOM_OUT: {
        uint32_t scale = view_scale(&p->image);
        if (action.id == ZOOM_IN && scale < 4 * ONE) {
            while (p->image.scale <= scale && desk_image_zoom(&p->image, 1)) {
            }
        } else if (action.id == ZOOM_OUT) {
            while (p->image.scale < scale && desk_image_zoom(&p->image, 1)) {
            }
            desk_image_zoom(&p->image, -1);
        }
        break;
    }
    case EDIT_IMAGE:
        if (p->path[0] && !win_launch(a, "Sketch.exe", p->path))
            win_status(a, "Could not open Sketch");
        break;
    default:
        return;
    }
    a->dirty = 1;
}

static int preview_event(win_app *a, const SDL_Event *e) {
    struct preview *p = a->data;
    if (e->type == SDL_EVENT_WINDOW_MOUSE_LEAVE || e->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        p->hover = p->keyboard = 0;
        if (p->pixels && a->show_menu) {
            a->show_menu = 0;
            a->dirty = 1;
        }
    }
    if (e->type == SDL_EVENT_KEY_DOWN && !(e->key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI))) {
        if (e->key.scancode == SDL_SCANCODE_O && (e->key.mod & SDL_KMOD_CTRL)) {
            if (!e->key.repeat)
                preview_action(a, (struct desk_action){OPEN_IMAGE, DESK_WIDGET_ACTIVATED});
            return 1;
        }
        if (!p->pixels || (e->key.mod & SDL_KMOD_CTRL))
            return 0;
        reveal(a);
        if (e->key.scancode == SDL_SCANCODE_TAB)
            p->keyboard = 1;
        unsigned id = 0;
        switch (e->key.scancode) {
        case SDL_SCANCODE_0:
            id = FIT_IMAGE;
            break;
        case SDL_SCANCODE_1:
            id = ACTUAL_IMAGE;
            break;
        case SDL_SCANCODE_EQUALS:
        case SDL_SCANCODE_KP_PLUS:
            id = ZOOM_IN;
            break;
        case SDL_SCANCODE_MINUS:
        case SDL_SCANCODE_KP_MINUS:
            id = ZOOM_OUT;
            break;
        default:
            break;
        }
        if (id) {
            preview_action(a, (struct desk_action){id, DESK_WIDGET_ACTIVATED});
            return 1;
        }
    }
    if (p->pixels && (e->type == SDL_EVENT_MOUSE_MOTION || e->type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
        int motion = e->type == SDL_EVENT_MOUSE_MOTION;
        int x = (int)((motion ? e->motion.x : e->button.x) / a->host.coordinate_scale);
        int y = (int)((motion ? e->motion.y : e->button.y) / a->host.coordinate_scale);
        p->keyboard = 0;
        p->hover = desk_widget_contains(p->panel, x, y);
        int menu = (motion || p->visible) && y >= 0 && y < 43 && !desk_ui_captured(&a->ui);
        if (menu != a->show_menu) {
            a->show_menu = menu;
            a->dirty = 1;
        }
        // A first press on the unoccluded image must never activate a hidden tool.
        if (motion || p->visible)
            reveal(a);
    }
    return 0;
}
static void preview_tick(win_app *a, uint64_t ms) {
    struct preview *p = a->data;
    if (!p->pixels || !p->visible || ms - p->last_input < IDLE_MS || p->hover || a->menu.open >= 0 ||
        desk_ui_captured(&a->ui) || (p->keyboard && a->ui.focus > 0))
        return;
    p->visible = a->show_menu = 0;
    a->status[0] = 0;
    place_tools(a);
    desk_ui_focus(&a->ui, IMAGE_VIEW);
    a->dirty = 1;
}
static void preview_destroy(win_app *a) {
    struct preview *p = a->data;
    free(p->pixels);
}
static int preview_test(win_app *a) {
    struct preview *p = a->data;
    enum { W = 1008, H = 832 };
    uint32_t *pixels = malloc(W * H * sizeof(*pixels));
    if (!pixels)
        return 1;
    char path[WIN_PATH];
    int n = snprintf(path, sizeof(path), "%s%s", a->prefs, "preview-\xc3\xa9.png");
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            pixels[y * W + x] =
                0xff000000u | ((x * 180u / W + 23) << 16) | ((y * 125u / H + 83) << 8) | 170u;
    int ok = n > 0 && (size_t)n < sizeof path && win_pixels_save_png(path, pixels, W, H);
    free(pixels);
    if (!ok)
        return 1;
    preview_open(a, path);
    SDL_RemovePath(path);
    if (!p->pixels || p->image.width != W || p->image.height != H || p->pixels[0] != 0xff1753aa ||
        p->image.frame.w != a->host.canvas.width || p->image.frame.h != a->host.canvas.height ||
        win_capture(a, "controls"))
        return 1;
    uint32_t before = p->image.scale;
    if (win_click(a, a->tools.buttons[ZOOM_IN - 1].frame) || p->image.scale <= before ||
        win_click(a, a->tools.buttons[FIT_IMAGE - 1].frame) || p->image.scale != before)
        return 1;
    struct desk_rect zoom = a->tools.buttons[ZOOM_IN - 1].frame;
    win_motion(a, 100, 100);
    preview_tick(a, p->last_input + IDLE_MS - 1);
    if (!p->visible)
        return 1;
    preview_tick(a, p->last_input + IDLE_MS);
    if (p->visible || a->tools.buttons[0].enabled || win_capture(a, "idle") || win_click(a, zoom) ||
        p->image.scale != before)
        return 1;
    win_motion(a, p->panel.x + 12, p->panel.y + 12);
    preview_tick(a, p->last_input + IDLE_MS);
    if (!p->visible || !a->tools.buttons[0].enabled)
        return 1;
    win_motion(a, 20, 10);
    if (!a->show_menu || win_key(a, SDL_SCANCODE_F10, 0) || a->menu.open != 0 ||
        win_key(a, SDL_SCANCODE_ESCAPE, 0))
        return 1;
    win_motion(a, 100, 100);
    preview_tick(a, p->last_input + IDLE_MS);
    if (a->show_menu || p->visible || win_key(a, SDL_SCANCODE_TAB, 0) || !p->visible ||
        win_key(a, SDL_SCANCODE_1, 0) || p->image.scale != ONE || win_key(a, SDL_SCANCODE_0, 0) ||
        !p->image.fit || win_resize_test(a, 504, 416))
        return 1;
    win_motion(a, 100, 100);
    preview_tick(a, p->last_input + IDLE_MS);
    if (p->visible || p->image.scale >= before || win_capture(a, "small-idle"))
        return 1;
    win_motion(a, 100, 100);
    return !p->visible;
}
const win_spec app_spec = {
    "Preview",     sizeof(struct preview), preview_init, preview_layout, preview_draw,    preview_action,
    preview_event, preview_tick,           preview_open, NULL,           preview_destroy, preview_test};
