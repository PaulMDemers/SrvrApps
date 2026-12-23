#include "host.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/sysinfo.h>
#include <net/if.h>

enum { PROCESSES = 1, NETWORK, DEVICES, POWER };
enum { PAGES = 1, REFRESH, PAUSE, SETTINGS, ROWS };
#define MAX_ROWS 2048
typedef struct {
    struct desk_tabs tabs;
    struct desk_list list;
    struct desk_button refresh, pause, settings;
    struct desk_list_item rows[MAX_ROWS];
    char labels[MAX_ROWS][512], values[MAX_ROWS][64], summary[160];
    unsigned count;
    uint64_t due;
    int paused;
} monitor;

static void add(monitor *m, uint64_t id, const char *label, const char *detail) {
    unsigned i = m->count;
    if (i >= MAX_ROWS)
        return;
    SDL_strlcpy(m->labels[i], label, sizeof m->labels[i]);
    SDL_strlcpy(m->values[i], detail, sizeof m->values[i]);
    m->rows[i] = (struct desk_list_item){m->labels[i], m->values[i], id, 0};
    m->count++;
}

static void processes(monitor *m) {
    DIR *dir = opendir("/proc");
    struct dirent *entry;
    if (!dir)
        return;
    while ((entry = readdir(dir)) && m->count < MAX_ROWS) {
        char *end;
        long pid = strtol(entry->d_name, &end, 10);
        if (*end || pid <= 0)
            continue;
        char path[256], name[256], label[512];
        snprintf(path, sizeof path, "/proc/%ld/comm", pid);
        FILE *f = fopen(path, "r");
        if (!f)
            continue;
        if (!fgets(name, sizeof name, f)) {
            fclose(f);
            continue;
        }
        fclose(f);
        name[strcspn(name, "\n")] = 0;
        snprintf(label, sizeof label, "%s   /   PID %ld", name, pid);
        add(m, (uint64_t)pid, label, "Process");
    }
    closedir(dir);
}
static void adapters(monitor *m) {
    struct if_nameindex *list = if_nameindex();
    if (!list)
        return;
    for (struct if_nameindex *p = list; p->if_index; p++)
        add(m, p->if_index, p->if_name, "Interface");
    if_freenameindex(list);
}
static void devices(monitor *m) {
    DIR *dir = opendir("/sys/class/block");
    struct dirent *e;
    if (!dir)
        return;
    while ((e = readdir(dir)) && m->count < MAX_ROWS)
        if (e->d_name[0] != '.')
            add(m, m->count + 1, e->d_name, "Block device");
    closedir(dir);
}
static void power(monitor *m) {
    DIR *dir = opendir("/sys/class/power_supply");
    struct dirent *e;
    if (dir) {
        while ((e = readdir(dir)) && m->count < MAX_ROWS) {
            if (e->d_name[0] == '.')
                continue;
            char path[512], value[64] = "Present";
            snprintf(path, sizeof path, "/sys/class/power_supply/%s/status", e->d_name);
            FILE *f = fopen(path, "r");
            if (f) {
                if (fgets(value, sizeof value, f))
                    value[strcspn(value, "\n")] = 0;
                fclose(f);
            }
            add(m, m->count + 1, e->d_name, value);
        }
        closedir(dir);
    }
    if (!m->count)
        add(m, 1, "Power supply", "Unavailable");
    struct sysinfo info;
    char text[64];
    if (!sysinfo(&info)) {
        snprintf(text, sizeof text, "%ld min", info.uptime / 60);
        add(m, 100000, "Uptime", text);
    }
}

static void refresh(win_app *a) {
    monitor *m = a->data;
    int offset = m->list.scroll.offset, selected = m->list.selected;
    uint64_t id = selected >= 0 ? m->rows[selected].id : 0;
    m->count = 0;
    switch (desk_tabs_selected(&m->tabs)) {
    case PROCESSES:
        processes(m);
        break;
    case NETWORK:
        adapters(m);
        break;
    case DEVICES:
        devices(m);
        break;
    case POWER:
        power(m);
        break;
    }
    unsigned long long available_kib = 0;
    FILE *mem = fopen("/proc/meminfo", "r");
    if (mem) {
        char line[256];
        while (fgets(line, sizeof line, mem))
            if (sscanf(line, "MemAvailable: %llu kB", &available_kib) == 1)
                break;
        fclose(mem);
    }
    if (available_kib)
        snprintf(m->summary, sizeof m->summary, "%ld processors     %llu MiB available",
                 sysconf(_SC_NPROCESSORS_ONLN), available_kib / 1024);
    else
        snprintf(m->summary, sizeof m->summary, "%ld processors     Memory unavailable",
                 sysconf(_SC_NPROCESSORS_ONLN));
    desk_list_set_items(&m->list, m->rows, (int)m->count);
    if (selected >= 0)
        for (unsigned i = 0; i < m->count; i++)
            if (m->rows[i].id == id) {
                desk_list_select(&m->list, (int)i);
                break;
            }
    desk_list_scroll(&m->list, offset - m->list.scroll.offset);
    m->due = SDL_GetTicks() + (desk_tabs_selected(&m->tabs) == DEVICES ? 10000 : 1500);
    win_status(a, "%u items%s   /   %s   /   F5 refreshes", m->count,
               m->count == MAX_ROWS ? " (limit reached)" : "", m->paused ? "Paused" : "Live");
}

static int init(win_app *a) {
    monitor *m = a->data;
    const struct desk_tab pages[] = {{PROCESSES, "Processes", 0},
                                     {NETWORK, "Network", 0},
                                     {DEVICES, "Devices", 0},
                                     {POWER, "Power", 0}};
    desk_list_init(&m->list);
    desk_tabs_init(&m->tabs);
    return desk_tabs_items(&m->tabs, pages, 4) ||
           desk_ui_add(&a->ui, PAGES, DESK_CONTROL_TABS, &m->tabs, "View") ||
           win_button(a, REFRESH, &m->refresh, "Refresh") || win_button(a, PAUSE, &m->pause, "Pause") ||
           win_button(a, SETTINGS, &m->settings, "App settings") ||
           desk_ui_add(&a->ui, ROWS, DESK_CONTROL_LIST, &m->list, "System details");
}

static void layout(win_app *a) {
    monitor *m = a->data;
    struct desk_rect r = desk_widget_inset(a->body, 6);
    desk_tabs_configure(&m->tabs, (struct desk_rect){r.x, r.y, r.w, 34}, 1);
    desk_button_configure(&m->refresh, (struct desk_rect){r.x, r.y + 44, 96, 32}, 1);
    desk_button_configure(&m->pause, (struct desk_rect){r.x + 104, r.y + 44, 96, 32}, 1);
    desk_button_configure(&m->settings, (struct desk_rect){r.x + r.w - 180, r.y + 44, 180, 32}, 1);
    desk_list_configure(&m->list, (struct desk_rect){r.x, r.y + 114, r.w, r.h - 114}, 1);
}

static void draw(win_app *a, struct desk_canvas *c) {
    monitor *m = a->data;
    win_label(a, c, (struct desk_rect){m->tabs.frame.x, m->tabs.frame.y + 80, m->tabs.frame.w, 30},
              m->summary);
}

static void action(win_app *a, struct desk_action x) {
    monitor *m = a->data;
    if (x.id == PAGES && (x.flags & DESK_WIDGET_CHANGED)) {
        desk_list_set_items(&m->list, NULL, 0);
        refresh(a);
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    if (x.id == PAUSE) {
        m->paused = !m->paused;
        a->ui.controls[2].label = m->paused ? "Resume" : "Pause";
    }
    if (x.id == REFRESH || x.id == PAUSE)
        refresh(a);
    if (x.id == SETTINGS && !a->smoke)
        if (!win_launch(a, "Settings.exe", NULL))
            win_status(a, "Could not open app settings");
}

static void tick(win_app *a, uint64_t now) {
    monitor *m = a->data;
    if (!m->paused && now >= m->due && !desk_ui_captured(&a->ui))
        refresh(a);
}

static int event(win_app *a, const SDL_Event *e) {
    if (e->type != SDL_EVENT_KEY_DOWN || e->key.scancode != SDL_SCANCODE_F5)
        return 0;
    refresh(a);
    return 1;
}

static int test(win_app *a) {
    monitor *m = a->data;
    if (!m->count || win_click(a, m->pause.frame) || !m->paused)
        return 1;
    for (unsigned i = 1; i < 4; i++)
        if (win_click(a, desk_tabs_item_rect(&m->tabs, i)) || desk_tabs_selected(&m->tabs) != i + 1 ||
            !m->count)
            return 2;
    return win_key(a, SDL_SCANCODE_F5, 0);
}
const win_spec app_spec = {.title = "System",
                           .size = sizeof(monitor),
                           .init = init,
                           .layout = layout,
                           .draw = draw,
                           .action = action,
                           .event = event,
                           .tick = tick,
                           .test = test};
