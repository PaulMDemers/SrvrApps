#ifndef FILES_TILES_H
#define FILES_TILES_H

/* Tile artwork uses logical coordinates and leaves the caller's clip intact. */
static int files_tile_ext(const char *name, const char *ext) {
    const char *dot = 0;
    while (*name) {
        if (*name == '.')
            dot = name;
        name++;
    }
    if (!dot)
        return 0;
    while (*dot && *ext) {
        char a = *dot++, b = *ext++;
        if (a >= 'A' && a <= 'Z')
            a += 'a' - 'A';
        if (a != b)
            return 0;
    }
    return !*dot && !*ext;
}

static void files_tile(struct desk_canvas *c, const struct desk_theme *theme, struct desk_rect frame,
                       const char *name, int folder, int selected, int focused, int hovered) {
    struct desk_rect saved = c->clip;
    int x = frame.x + (frame.w - 46) / 2, y = frame.y + 8;
    int image = files_tile_ext(name, ".png") || files_tile_ext(name, ".jpg") ||
                files_tile_ext(name, ".jpeg") || files_tile_ext(name, ".bmp") ||
                files_tile_ext(name, ".gif");
    int app = files_tile_ext(name, ".app") || files_tile_ext(name, ".exe");
    int text =
        files_tile_ext(name, ".txt") || files_tile_ext(name, ".md") || files_tile_ext(name, ".pdf");
    uint32_t ink = theme->text;
    char lines[2][256] = {{0}, {0}};
    const char *p = name;
    desk_clip(c, desk_intersect(saved, frame));
    if (selected)
        desk_theme_selection(c, (struct desk_rect){frame.x + 2, frame.y + 2, frame.w - 4, frame.h - 4},
                             theme);
    else if (hovered)
        desk_fill(c, (struct desk_rect){frame.x + 3, frame.y + 3, frame.w - 6, frame.h - 6},
                  theme->track);
    if (focused) {
        desk_fill(c, (struct desk_rect){frame.x + 2, frame.y + 2, frame.w - 4, 1}, theme->accent);
        desk_fill(c, (struct desk_rect){frame.x + 2, frame.y + frame.h - 3, frame.w - 4, 1},
                  theme->accent);
        desk_fill(c, (struct desk_rect){frame.x + 2, frame.y + 2, 1, frame.h - 4}, theme->accent);
        desk_fill(c, (struct desk_rect){frame.x + frame.w - 3, frame.y + 2, 1, frame.h - 4},
                  theme->accent);
    }
    if (folder && !files_tile_ext(name, ".app")) {
        desk_fill(c, (struct desk_rect){x + 2, y + 5, 20, 8}, 0xb47b29);
        desk_fill(c, (struct desk_rect){x + 2, y + 10, 42, 31}, 0xc78d33);
        desk_fill(c, (struct desk_rect){x + 4, y + 15, 38, 24}, 0xeebd60);
        desk_fill(c, (struct desk_rect){x + 5, y + 16, 36, 2}, 0xf9d888);
    } else if (app) {
        desk_fill(c, (struct desk_rect){x + 3, y + 3, 40, 40}, theme->border);
        desk_fill(c, (struct desk_rect){x + 5, y + 5, 36, 36}, theme->accent);
        desk_fill(c, (struct desk_rect){x + 12, y + 13, 22, 3}, 0xffffff);
        desk_fill(c, (struct desk_rect){x + 12, y + 20, 22, 3}, 0xffffff);
        desk_fill(c, (struct desk_rect){x + 12, y + 27, 14, 3}, 0xffffff);
    } else {
        desk_fill(c, (struct desk_rect){x + 7, y + 2, 32, 42}, theme->border);
        desk_fill(c, (struct desk_rect){x + 9, y + 4, 28, 38}, 0xf8f8f8);
        desk_fill(c, (struct desk_rect){x + 29, y + 4, 8, 8}, 0xcbd2da);
        if (image) {
            desk_fill(c, (struct desk_rect){x + 12, y + 16, 22, 20}, 0x8dc6df);
            desk_fill(c, (struct desk_rect){x + 15, y + 19, 4, 4}, 0xffe39a);
            desk_fill(c, (struct desk_rect){x + 13, y + 30, 20, 5}, 0x60a778);
            desk_fill(c, (struct desk_rect){x + 19, y + 26, 10, 5}, 0x60a778);
        } else {
            for (int i = 0; i < (text ? 4 : 2); i++)
                desk_fill(c, (struct desk_rect){x + 13, y + 16 + i * 5, i == 3 ? 12 : 20, 2}, 0x9daab6);
        }
    }
    for (int row = 0; row < 2 && *p; row++) {
        size_t n = 0, break_n = 0;
        const char *break_next = 0;
        while (*p) {
            if (row == 0 && n && (*p == ' ' || *p == '\t' || *p == '.')) {
                break_n = n;
                break_next = (*p == '.') ? p : p + 1;
            }
            const char *next = p;
            desk_utf8_next(&next);
            size_t bytes = (size_t)(next - p);
            if (n + bytes >= sizeof(lines[row]))
                break;
            for (size_t i = 0; i < bytes; i++)
                lines[row][n + i] = p[i];
            lines[row][n + bytes] = 0;
            if (desk_text_width(theme->body, lines[row]) > frame.w - 12) {
                lines[row][n] = 0;
                break;
            }
            n += bytes;
            if (row == 0 && (*p == '-' || *p == '_')) {
                break_n = n;
                break_next = next;
            }
            p = next;
        }
        if (row == 0 && *p && break_next && break_n) {
            n = break_n;
            lines[row][n] = 0;
            p = break_next;
            while (*p == ' ' || *p == '\t')
                p++;
        }
        if (row == 1 && *p) {
            while (n && desk_text_width(theme->body, lines[row]) + desk_text_width(theme->body, "…") >
                            frame.w - 12) {
                do {
                    n--;
                } while (n && ((unsigned char)lines[row][n] & 0xc0) == 0x80);
                lines[row][n] = 0;
            }
            if (n + 3 < sizeof(lines[row])) {
                lines[row][n++] = (char)0xe2;
                lines[row][n++] = (char)0x80;
                lines[row][n++] = (char)0xa6;
                lines[row][n] = 0;
            }
        }
        int w = desk_text_width(theme->body, lines[row]);
        desk_text(c, theme->body, frame.x + (frame.w - w) / 2,
                  frame.y + 55 + row * theme->body->line_height, lines[row], ink);
    }
    desk_clip(c, saved);
}
#endif
