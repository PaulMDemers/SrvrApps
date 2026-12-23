static void layout(win_app *a) {
    state *s = a->data;
    struct desk_rect b = a->body;
    desk_button_configure(&s->folder, (struct desk_rect){b.x + 8, b.y + 8, 90, 32}, 1);
    desk_button_configure(&s->up, (struct desk_rect){b.x + 106, b.y + 8, 70, 32}, 1);
    desk_button_configure(&s->go, (struct desk_rect){b.x + b.w - 98, b.y + 8, 90, 32}, 1);
    desk_edit_configure(&s->query, (struct desk_rect){b.x + 232, b.y + 8, b.w - 338, 32}, a->theme.body,
                        1);
    desk_list_configure(&s->list, (struct desk_rect){b.x + 8, b.y + 76, b.w - 16, b.h - 84}, 1);
}
