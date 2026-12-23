/* Isolated metadata formatting and ordering checks. */
static int files_metadata_test(win_app *a) {
    state *s = calloc(1, sizeof(*s));
    char text[80];
    int failed = 1;
    (void)a;
    if (!s)
        return 1;
    static const char *names[] = {"Z folder", "A folder", "Beta.txt", "Alpha.txt", "Link", "Large.txt"};
    s->count = 6;
    for (int i = 0; i < s->count; i++) {
        s->items[i].id = (uint64_t)i;
        s->items[i].label = names[i];
        s->metadata[i].kind = FILE_KIND_REGULAR;
        s->metadata[i].modified_valid = 1;
    }
    s->items[0].folder = s->items[1].folder = 1;
    s->metadata[0].kind = s->metadata[1].kind = FILE_KIND_FOLDER;
    s->metadata[0].size = 9999;
    s->metadata[1].size = 1;
    s->metadata[2].size = s->metadata[3].size = 1024;
    s->metadata[4].kind = FILE_KIND_LINK;
    s->metadata[4].size = 999999;
    s->metadata[5].size = 1024ULL * 1024 * 1024;
    s->metadata[2].modified = 10;
    s->metadata[3].modified = 10;
    s->metadata[4].modified = 30;
    s->metadata[5].modified = 20;
    s->metadata[0].modified_valid = 0;
    entry_modified(s, 0, text, sizeof text);
    if (strcmp(text, "-"))
        goto done;
    entry_size(s, 0, text, sizeof text);
    if (strcmp(text, "-"))
        goto done;
    entry_size(s, 2, text, sizeof text);
    if (strcmp(text, "1.0 KiB"))
        goto done;
    entry_size(s, 5, text, sizeof text);
    if (strcmp(text, "1.0 GiB"))
        goto done;
    s->metadata[5].size = 0;
    entry_size(s, 5, text, sizeof text);
    if (strcmp(text, "0 B"))
        goto done;
    s->metadata[5].size = UINT64_MAX;
    entry_size(s, 5, text, sizeof text);
    if (!strstr(text, "EiB"))
        goto done;
    s->metadata[5].size = 1024ULL * 1024 - 1;
    entry_size(s, 5, text, sizeof text);
    if (strcmp(text, "1.0 MiB"))
        goto done;
    s->metadata[5].size = 1024ULL * 1024 * 1024;
    sort_entries(s, SORT_SIZE, 1);
    if (s->items[0].id != 1 || s->items[1].id != 0 || s->items[2].id != 5 || s->items[3].id != 3 ||
        s->items[4].id != 2 || s->items[5].id != 4)
        goto done;
    sort_entries(s, SORT_MODIFIED, 1);
    if (!s->items[0].folder || !s->items[1].folder || s->items[2].id != 4 || s->items[3].id != 5 ||
        s->items[4].id != 3 || s->items[5].id != 2)
        goto done;
    sort_entries(s, SORT_SIZE, 0);
    if (s->items[0].id != 1 || s->items[1].id != 0 || s->items[2].id != 3 || s->items[3].id != 2 ||
        s->items[4].id != 5 || s->items[5].id != 4)
        goto done;
    failed = 0;
done:
    free(s);
    return failed;
}
