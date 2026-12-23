static int layer_model_test(void) {
    struct layer_doc d = {0};
    uint32_t bottom[] = {0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffffffu, 0xff222222u, 0xff777777u};
    uint32_t top[] = {0x800000ffu, 0, 0, 0, 0, 0};
    uint32_t out[6], preview[] = {0xff000000u, 0, 0, 0, 0, 0};
    struct layer_stack input = {.count = 2, .active = 1};
    memcpy(input.layers[0].name, "Bottom", 7);
    input.layers[0].visible = 1;
    input.layers[0].opacity = 100;
    input.layers[0].pixels = bottom;
    memcpy(input.layers[1].name, "Top", 4);
    input.layers[1].visible = 1;
    input.layers[1].opacity = 100;
    input.layers[1].pixels = top;
#define LAYER_CHECK(x)                                                                                  \
    do {                                                                                                \
        if (!(x))                                                                                       \
            goto fail;                                                                                  \
    } while (0)
    LAYER_CHECK(layer_init(&d, 2, 3, &input));
    bottom[0] = 0;
    top[0] = 0;
    layer_render(&d, NULL, out);
    LAYER_CHECK(out[0] == 0xff7f0080u && out[1] == 0xff00ff00u);
    layer_render(&d, preview, out);
    LAYER_CHECK(out[0] == 0xff000000u);
    LAYER_CHECK(!layer_dirty(&d));
    LAYER_CHECK(layer_change(&d, L_OPACITY, 50, NULL));
    layer_render(&d, NULL, out);
    LAYER_CHECK(out[0] == 0xffbf0040u);
    LAYER_CHECK(layer_dirty(&d) && layer_undo(&d) && !layer_dirty(&d));
    LAYER_CHECK(layer_redo(&d) && layer_dirty(&d));
    layer_saved(&d);
    LAYER_CHECK(!layer_dirty(&d));
    LAYER_CHECK(layer_change(&d, L_VISIBLE, 0, NULL));
    layer_render(&d, NULL, out);
    LAYER_CHECK(out[0] == 0xffff0000u);
    LAYER_CHECK(layer_transform(&d, LT_RIGHT));
    LAYER_CHECK(d.width == 3 && d.height == 2 && !layer_current(&d)->layers[1].visible);
    LAYER_CHECK(layer_current(&d)->layers[1].pixels[2] == 0x800000ffu);
    LAYER_CHECK(layer_undo(&d) && d.width == 2 && d.height == 3);
    LAYER_CHECK(layer_redo(&d) && d.width == 3 && d.height == 2);
    LAYER_CHECK(layer_transform(&d, LT_LEFT) && d.width == 2 && d.height == 3);
    LAYER_CHECK(layer_current(&d)->layers[1].pixels[0] == 0x800000ffu);
    LAYER_CHECK(layer_change(&d, L_VISIBLE, 1, NULL));
    LAYER_CHECK(layer_change(&d, L_DUPLICATE, 0, NULL));
    LAYER_CHECK(layer_current(&d)->count == 3 && layer_current(&d)->active == 2);
    LAYER_CHECK(layer_current(&d)->layers[1].pixels == layer_current(&d)->layers[2].pixels);
    LAYER_CHECK(layer_commit_pixels(&d, preview));
    LAYER_CHECK(layer_current(&d)->layers[1].pixels[0] == 0x800000ffu &&
                layer_current(&d)->layers[2].pixels[0] == 0xff000000u);
    LAYER_CHECK(layer_change(&d, L_RENAME, 0, "Accent \xc3\xa9"));
    LAYER_CHECK(!layer_change(&d, L_RENAME, 0, "\xc3") && !layer_change(&d, L_OPACITY, 101, NULL));
    LAYER_CHECK(!layer_change(&d, L_RENAME, 0, "Bad \xc2\x85") &&
                !layer_name_bytes_valid("\xc2\x85", 2));
    LAYER_CHECK(layer_change(&d, L_DOWN, 0, NULL) && layer_current(&d)->active == 1);
    LAYER_CHECK(layer_change(&d, L_UP, 0, NULL) && layer_current(&d)->active == 2);
    LAYER_CHECK(layer_change(&d, L_DELETE, 0, NULL) && layer_current(&d)->count == 2);
    LAYER_CHECK(layer_change(&d, L_ADD, 0, NULL) && layer_current(&d)->layers[2].pixels[0] == 0);
    LAYER_CHECK(layer_undo(&d) && layer_can_redo(&d));
    LAYER_CHECK(!layer_change(&d, L_RENAME, 0, "") && layer_can_redo(&d));
    LAYER_CHECK(layer_change(&d, L_OPACITY, 37, NULL) && !layer_can_redo(&d));
    layer_saved(&d);
    layer_unsaved(&d);
    LAYER_CHECK(layer_dirty(&d));
    while (layer_current(&d)->count < SK_MAX_LAYERS)
        LAYER_CHECK(layer_change(&d, L_ADD, 0, NULL));
    LAYER_CHECK(!layer_change(&d, L_ADD, 0, NULL) && d.count == SK_LAYER_HISTORY);
    layer_destroy(&d);
    LAYER_CHECK(layer_init(&d, 2, 3, NULL));
    layer_render(&d, NULL, out);
    LAYER_CHECK(out[0] == 0xffffffffu);
    layer_destroy(&d);
#undef LAYER_CHECK
    return 0;
fail:
    layer_destroy(&d);
    return 1;
}
