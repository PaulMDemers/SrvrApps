#ifndef SRVRAPPS_SKETCH_LAYERS_H
#define SRVRAPPS_SKETCH_LAYERS_H
#include <stdint.h>
#include <srvros/desk_text.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define SK_MAX_LAYERS 8
#define SK_LAYER_HISTORY 4
#define SK_LAYER_MAX_PIXELS (4u * 1024u * 1024u)
struct layer {
    char name[64];
    int visible, opacity;
    uint32_t *pixels;
};
struct layer_stack {
    int count, active;
    struct layer layers[SK_MAX_LAYERS];
};
enum { L_ADD, L_DUPLICATE, L_DELETE, L_UP, L_DOWN, L_VISIBLE, L_OPACITY, L_RENAME };
enum { LT_LEFT, LT_RIGHT, LT_FLIP_H, LT_FLIP_V };
struct layer_buffer {
    unsigned refs;
    uint32_t pixels[];
};
struct layer_state {
    struct layer_stack stack;
    struct layer_buffer *buffers[SK_MAX_LAYERS];
    uint64_t revision;
    uint32_t width, height;
};
struct layer_doc {
    uint32_t width, height;
    unsigned count, index;
    uint64_t next_revision, saved_revision;
    struct layer_state states[SK_LAYER_HISTORY];
};
static struct layer_stack *layer_current(struct layer_doc *d) {
    return d && d->count ? &d->states[d->index].stack : NULL;
}
static void layer_state_release(struct layer_state *state) {
    for (int i = 0; i < state->stack.count; i++) {
        struct layer_buffer *b = state->buffers[i];
        if (b && --b->refs == 0)
            free(b);
    }
    memset(state, 0, sizeof(*state));
}
static void layer_destroy(struct layer_doc *d) {
    if (!d)
        return;
    for (unsigned i = 0; i < d->count; i++)
        layer_state_release(&d->states[i]);
    memset(d, 0, sizeof(*d));
}
static struct layer_buffer *layer_buffer_new(size_t pixels, const uint32_t *source, int white) {
    if (pixels > (SIZE_MAX - sizeof(struct layer_buffer)) / sizeof(uint32_t))
        return NULL;
    struct layer_buffer *b = malloc(sizeof(*b) + pixels * sizeof(uint32_t));
    if (!b)
        return NULL;
    b->refs = 1;
    if (source)
        memcpy(b->pixels, source, pixels * sizeof(uint32_t));
    else if (white)
        for (size_t i = 0; i < pixels; i++)
            b->pixels[i] = 0xffffffffu;
    else
        memset(b->pixels, 0, pixels * sizeof(uint32_t));
    return b;
}
/* Validate bounded UTF-8 names without accepting control characters. */
static int layer_name_bytes_valid(const char *name, size_t n) {
    if (!name || !n || n >= sizeof(((struct layer *)0)->name) || !desk_text_utf8_valid(name, n))
        return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 32 || c == 127 || (c == 0xc2 && i + 1 < n && (unsigned char)name[i + 1] < 0xa0))
            return 0;
    }
    return 1;
}
static int layer_name_valid(const char *name) {
    return name && layer_name_bytes_valid(name, strlen(name));
}
static int layer_init(struct layer_doc *d, uint32_t w, uint32_t h, const struct layer_stack *input) {
    if (!d || d->count || !w || !h || (uint64_t)w * h > SK_LAYER_MAX_PIXELS)
        return 0;
    struct layer_doc next = {0};
    struct layer_state *st = &next.states[0];
    int count = input ? input->count : 1;
    if (count < 1 || count > SK_MAX_LAYERS || (input && (input->active < 0 || input->active >= count)))
        return 0;
    next.width = w;
    next.height = h;
    st->width = w;
    st->height = h;
    st->stack.active = input ? input->active : 0;
    for (int i = 0; i < count; i++) {
        if (input && (!memchr(input->layers[i].name, 0, sizeof(input->layers[i].name)) ||
                      !layer_name_valid(input->layers[i].name) || !input->layers[i].pixels ||
                      input->layers[i].opacity < 0 || input->layers[i].opacity > 100 ||
                      (input->layers[i].visible != 0 && input->layers[i].visible != 1))) {
            layer_state_release(st);
            return 0;
        }
        struct layer_buffer *b =
            layer_buffer_new((size_t)w * h, input ? input->layers[i].pixels : NULL, !input);
        if (!b) {
            layer_state_release(st);
            return 0;
        }
        st->buffers[i] = b;
        if (input)
            st->stack.layers[i] = input->layers[i];
        else {
            memcpy(st->stack.layers[i].name, "Background", 11);
            st->stack.layers[i].visible = 1;
            st->stack.layers[i].opacity = 100;
        }
        st->stack.layers[i].pixels = b->pixels;
        st->stack.count++;
    }
    next.count = 1;
    next.next_revision = 1;
    next.saved_revision = 1;
    st->revision = 1;
    *d = next;
    return 1;
}
static void layer_state_clone(struct layer_state *to, const struct layer_state *from) {
    *to = *from;
    for (int i = 0; i < to->stack.count; i++)
        to->buffers[i]->refs++;
}
static int layer_finish(struct layer_doc *d, struct layer_state *next) {
    if (d->next_revision == UINT64_MAX) {
        layer_state_release(next);
        return 0;
    }
    while (d->count > d->index + 1)
        layer_state_release(&d->states[--d->count]);
    if (d->count == SK_LAYER_HISTORY) {
        layer_state_release(&d->states[0]);
        memmove(d->states, d->states + 1, (SK_LAYER_HISTORY - 1) * sizeof(d->states[0]));
        d->count--;
        d->index--;
    }
    next->revision = ++d->next_revision;
    d->states[d->count] = *next;
    d->index = d->count++;
    return 1;
}
static int layer_select(struct layer_doc *d, int index) {
    struct layer_stack *st = layer_current(d);
    if (!st || index < 0 || index >= st->count)
        return 0;
    st->active = index;
    return 1;
}
static int layer_commit_pixels(struct layer_doc *d, const uint32_t *pixels) {
    struct layer_stack *st = layer_current(d);
    if (!st || !pixels)
        return 0;
    size_t count = (size_t)d->width * d->height;
    int active = st->active;
    if (!memcmp(st->layers[active].pixels, pixels, count * sizeof(uint32_t)))
        return 1;
    if (d->next_revision == UINT64_MAX)
        return 0;
    struct layer_buffer *b = layer_buffer_new(count, pixels, 0);
    if (!b)
        return 0;
    struct layer_state next;
    layer_state_clone(&next, &d->states[d->index]);
    if (--next.buffers[active]->refs == 0)
        free(next.buffers[active]);
    next.buffers[active] = b;
    next.stack.layers[active].pixels = b->pixels;
    return layer_finish(d, &next);
}
static int layer_change(struct layer_doc *d, int command, int value, const char *name) {
    struct layer_stack *cur = layer_current(d);
    if (!cur || d->next_revision == UINT64_MAX)
        return 0;
    int a = cur->active, n = cur->count;
    if ((command == L_ADD || command == L_DUPLICATE) && n >= SK_MAX_LAYERS)
        return 0;
    if (command == L_DELETE && n <= 1)
        return 0;
    if (command == L_UP && a == n - 1)
        return 0;
    if (command == L_DOWN && a == 0)
        return 0;
    if (command == L_VISIBLE && value != 0 && value != 1)
        return 0;
    if (command == L_OPACITY && (value < 0 || value > 100))
        return 0;
    if (command == L_RENAME && !layer_name_valid(name))
        return 0;
    if (command < L_ADD || command > L_RENAME)
        return 0;
    if ((command == L_VISIBLE && cur->layers[a].visible == value) ||
        (command == L_OPACITY && cur->layers[a].opacity == value) ||
        (command == L_RENAME && !strcmp(cur->layers[a].name, name)))
        return 1;
    struct layer_buffer *added = NULL;
    if (command == L_ADD) {
        added = layer_buffer_new((size_t)d->width * d->height, NULL, 0);
        if (!added)
            return 0;
    }
    struct layer_state next;
    layer_state_clone(&next, &d->states[d->index]);
    if (command == L_ADD || command == L_DUPLICATE) {
        int at = a + 1;
        for (int i = n; i > at; i--) {
            next.stack.layers[i] = next.stack.layers[i - 1];
            next.buffers[i] = next.buffers[i - 1];
        }
        if (command == L_ADD) {
            memset(&next.stack.layers[at], 0, sizeof(next.stack.layers[at]));
            snprintf(next.stack.layers[at].name, sizeof(next.stack.layers[at].name), "Layer %d", n + 1);
            next.stack.layers[at].visible = 1;
            next.stack.layers[at].opacity = 100;
            next.buffers[at] = added;
            next.stack.layers[at].pixels = added->pixels;
        } else {
            next.stack.layers[at] = next.stack.layers[a];
            next.buffers[at] = next.buffers[a];
            next.buffers[at]->refs++;
            snprintf(next.stack.layers[at].name, sizeof(next.stack.layers[at].name), "Layer %d", n + 1);
        }
        next.stack.count++;
        next.stack.active = at;
    } else if (command == L_DELETE) {
        if (--next.buffers[a]->refs == 0)
            free(next.buffers[a]);
        for (int i = a; i < n - 1; i++) {
            next.stack.layers[i] = next.stack.layers[i + 1];
            next.buffers[i] = next.buffers[i + 1];
        }
        next.stack.count--;
        if (next.stack.active >= next.stack.count)
            next.stack.active = next.stack.count - 1;
    } else if (command == L_UP || command == L_DOWN) {
        int other = a + (command == L_UP ? 1 : -1);
        struct layer tmp = next.stack.layers[a];
        struct layer_buffer *buf = next.buffers[a];
        next.stack.layers[a] = next.stack.layers[other];
        next.buffers[a] = next.buffers[other];
        next.stack.layers[other] = tmp;
        next.buffers[other] = buf;
        next.stack.active = other;
    } else if (command == L_VISIBLE)
        next.stack.layers[a].visible = value;
    else if (command == L_OPACITY)
        next.stack.layers[a].opacity = value;
    else
        memcpy(next.stack.layers[a].name, name, strlen(name) + 1);
    return layer_finish(d, &next);
}
static void layer_render(struct layer_doc *d, const uint32_t *active_override, uint32_t *out) {
    struct layer_stack *st = layer_current(d);
    if (!st || !out)
        return;
    size_t count = (size_t)d->width * d->height;
    for (size_t p = 0; p < count; p++) {
        unsigned r = 255, g = 255, b = 255;
        for (int i = 0; i < st->count; i++) {
            struct layer *l = &st->layers[i];
            if (!l->visible || !l->opacity)
                continue;
            uint32_t px = (active_override && i == st->active ? active_override : l->pixels)[p];
            unsigned alpha = ((px >> 24) * (unsigned)l->opacity + 50) / 100, inv = 255 - alpha;
            r = (((px >> 16) & 255) * alpha + r * inv + 127) / 255;
            g = (((px >> 8) & 255) * alpha + g * inv + 127) / 255;
            b = ((px & 255) * alpha + b * inv + 127) / 255;
        }
        out[p] = 0xff000000u | (r << 16) | (g << 8) | b;
    }
}
static int layer_transform(struct layer_doc *d, int kind) {
    struct layer_stack *cur = layer_current(d);
    if (!cur || kind < LT_LEFT || kind > LT_FLIP_V || d->next_revision == UINT64_MAX)
        return 0;
    uint32_t w = d->width, h = d->height, nw = (kind == LT_LEFT || kind == LT_RIGHT) ? h : w;
    uint32_t nh = (kind == LT_LEFT || kind == LT_RIGHT) ? w : h;
    struct layer_state next;
    layer_state_clone(&next, &d->states[d->index]);
    for (int i = 0; i < cur->count; i++) {
        struct layer_buffer *b = layer_buffer_new((size_t)w * h, NULL, 0);
        if (!b) {
            layer_state_release(&next);
            return 0;
        }
        const uint32_t *src = cur->layers[i].pixels;
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) {
                uint32_t dx = x, dy = y;
                if (kind == LT_LEFT) {
                    dx = y;
                    dy = w - 1 - x;
                } else if (kind == LT_RIGHT) {
                    dx = h - 1 - y;
                    dy = x;
                } else if (kind == LT_FLIP_H)
                    dx = w - 1 - x;
                else
                    dy = h - 1 - y;
                b->pixels[(size_t)dy * nw + dx] = src[(size_t)y * w + x];
            }
        if (--next.buffers[i]->refs == 0)
            free(next.buffers[i]);
        next.buffers[i] = b;
        next.stack.layers[i].pixels = b->pixels;
    }
    next.width = nw;
    next.height = nh;
    if (!layer_finish(d, &next))
        return 0;
    d->width = nw;
    d->height = nh;
    return 1;
}
static void layer_unsaved(struct layer_doc *d) {
    if (d && d->count)
        d->saved_revision = 0;
}
static int layer_can_undo(struct layer_doc *d) { return d && d->count && d->index > 0; }
static int layer_can_redo(struct layer_doc *d) { return d && d->count && d->index + 1 < d->count; }
static int layer_undo(struct layer_doc *d) {
    if (!layer_can_undo(d))
        return 0;
    d->index--;
    d->width = d->states[d->index].width;
    d->height = d->states[d->index].height;
    return 1;
}
static int layer_redo(struct layer_doc *d) {
    if (!layer_can_redo(d))
        return 0;
    d->index++;
    d->width = d->states[d->index].width;
    d->height = d->states[d->index].height;
    return 1;
}
static int layer_dirty(struct layer_doc *d) {
    return d && d->count && d->states[d->index].revision != d->saved_revision;
}
static void layer_saved(struct layer_doc *d) {
    if (d && d->count)
        d->saved_revision = d->states[d->index].revision;
}
#endif
