#ifndef FILES_METADATA_H
#define FILES_METADATA_H
#include <time.h>

enum { SORT_NAME, SORT_TYPE, SORT_SIZE, SORT_MODIFIED };

static const char *metadata_type(state *s, const struct desk_list_item *item) {
    const struct file_metadata *m = &s->metadata[item->id];
    const char *ext;
    if (m->kind == FILE_KIND_FOLDER)
        return "Folder";
    if (m->kind == FILE_KIND_LINK)
        return "Link";
    if (m->kind == FILE_KIND_OTHER)
        return "Other";
    ext = strrchr(item->label, '.');
    if (!ext || ext == item->label || !ext[1])
        return "File";
    if (!SDL_strcasecmp(ext, ".txt") || !SDL_strcasecmp(ext, ".md"))
        return "Text";
    if (!SDL_strcasecmp(ext, ".png") || !SDL_strcasecmp(ext, ".jpg") || !SDL_strcasecmp(ext, ".jpeg") ||
        !SDL_strcasecmp(ext, ".bmp") || !SDL_strcasecmp(ext, ".gif") || !SDL_strcasecmp(ext, ".webp"))
        return "Image";
    if (!SDL_strcasecmp(ext, ".pdf"))
        return "PDF";
    static const struct {
        const char *ext, *type;
    } types[] = {{".doc", "Document"},     {".docx", "Document"},
                 {".odt", "Document"},     {".xls", "Spreadsheet"},
                 {".xlsx", "Spreadsheet"}, {".ods", "Spreadsheet"},
                 {".ppt", "Presentation"}, {".pptx", "Presentation"},
                 {".odp", "Presentation"}, {".mp3", "Audio"},
                 {".wav", "Audio"},        {".flac", "Audio"},
                 {".ogg", "Audio"},        {".mp4", "Video"},
                 {".mkv", "Video"},        {".mov", "Video"},
                 {".webm", "Video"},       {".zip", "Archive"},
                 {".7z", "Archive"},       {".tar", "Archive"},
                 {".gz", "Archive"},       {".c", "Code"},
                 {".h", "Code"},           {".cpp", "Code"},
                 {".py", "Code"},          {".js", "Code"},
                 {".rs", "Code"},          {".html", "Code"},
                 {".css", "Code"},         {".exe", "Application"},
                 {".app", "Application"},  {".desktop", "Application"}};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++)
        if (!SDL_strcasecmp(ext, types[i].ext))
            return types[i].type;
    return "File";
}
static const char *entry_type(state *s, int index) {
    if (index < 0 || index >= s->count)
        return "";
    return metadata_type(s, &s->items[index]);
}
static void entry_size(state *s, int index, char *out, size_t cap) {
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    double size;
    int unit = 0;
    if (!cap)
        return;
    out[0] = 0;
    if (index < 0 || index >= s->count)
        return;
    const struct file_metadata *m = &s->metadata[s->items[index].id];
    if (m->kind != FILE_KIND_REGULAR) {
        snprintf(out, cap, "-");
        return;
    }
    if (m->size < 1024) {
        snprintf(out, cap, "%llu B", (unsigned long long)m->size);
        return;
    }
    size = (double)m->size;
    while (size >= 1024 && unit < 6) {
        size /= 1024;
        unit++;
    }
    if (size >= 1023.5 && unit < 6) {
        size /= 1024;
        unit++;
    }
    snprintf(out, cap, size < 10 ? "%.1f %s" : "%.0f %s", size, units[unit]);
}
static void entry_modified(state *s, int index, char *out, size_t cap) {
    struct tm local;
    time_t t;
    if (!cap)
        return;
    out[0] = 0;
    if (index < 0 || index >= s->count)
        return;
    const struct file_metadata *m = &s->metadata[s->items[index].id];
    t = (time_t)m->modified;
    if (!m->modified_valid || (int64_t)t != m->modified) {
        snprintf(out, cap, "-");
        return;
    }
#ifdef _WIN32
    if (localtime_s(&local, &t)) {
        snprintf(out, cap, "-");
        return;
    }
#else
    if (!localtime_r(&t, &local)) {
        snprintf(out, cap, "-");
        return;
    }
#endif
    if (!strftime(out, cap, "%Y-%m-%d %H:%M", &local))
        out[0] = 0;
}
static int metadata_compare(state *s, const struct desk_list_item *a, const struct desk_list_item *b,
                            int key, int descending) {
    const struct file_metadata *ma = &s->metadata[a->id], *mb = &s->metadata[b->id];
    int cmp = 0;
    if (!!a->folder != !!b->folder)
        return a->folder ? -1 : 1;
    if (key == SORT_TYPE)
        cmp = SDL_strcasecmp(metadata_type(s, a), metadata_type(s, b));
    else if (key == SORT_SIZE) {
        int a_has_size = ma->kind == FILE_KIND_REGULAR, b_has_size = mb->kind == FILE_KIND_REGULAR;
        if (a_has_size != b_has_size)
            return a_has_size ? -1 : 1;
        if (a_has_size)
            cmp = (ma->size > mb->size) - (ma->size < mb->size);
    } else if (key == SORT_MODIFIED) {
        cmp = (ma->modified_valid > mb->modified_valid) - (ma->modified_valid < mb->modified_valid);
        if (!cmp && ma->modified_valid)
            cmp = (ma->modified > mb->modified) - (ma->modified < mb->modified);
    } else
        cmp = SDL_strcasecmp(a->label, b->label);
    if (cmp)
        return descending ? -cmp : cmp;
    cmp = SDL_strcasecmp(a->label, b->label);
    if (!cmp)
        cmp = strcmp(a->label, b->label);
    return cmp;
}
static void sort_entries(state *s, int key, int descending) {
    struct desk_list_item buffer[MAX_ROWS];
    for (int width = 1; width < s->count; width *= 2) {
        for (int start = 0; start < s->count; start += 2 * width) {
            int middle = start + width < s->count ? start + width : s->count;
            int end = start + 2 * width < s->count ? start + 2 * width : s->count;
            int left = start, right = middle;
            for (int i = start; i < end; i++) {
                if (left < middle &&
                    (right >= end ||
                     metadata_compare(s, &s->items[left], &s->items[right], key, descending) <= 0))
                    buffer[i] = s->items[left++];
                else
                    buffer[i] = s->items[right++];
            }
        }
        memcpy(s->items, buffer, (size_t)s->count * sizeof(buffer[0]));
    }
}
#endif
