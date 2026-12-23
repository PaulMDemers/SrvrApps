#include "host.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <tlhelp32.h>
#include <setupapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>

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
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    PROCESSENTRY32W p = {.dwSize = sizeof p};
    if (Process32FirstW(snap, &p))
        do {
            char name[1024], label[1152], detail[48];
            if (!win_utf8(p.szExeFile, name, sizeof name))
                continue;
            snprintf(label, sizeof label, "%s   /   PID %lu", name, p.th32ProcessID);
            snprintf(detail, sizeof detail, "%lu threads", p.cntThreads);
            add(m, p.th32ProcessID, label, detail);
        } while (m->count < MAX_ROWS && Process32NextW(snap, &p));
    CloseHandle(snap);
}

static void adapters(monitor *m) {
    MIB_IF_TABLE2 *table = NULL;
    if (GetIfTable2(&table) != NO_ERROR)
        return;
    for (ULONG i = 0; i < table->NumEntries; i++) {
        MIB_IF_ROW2 *r = &table->Table[i];
        char name[1024], label[1152];
        if (!win_utf8(r->Alias, name, sizeof name))
            continue;
        snprintf(label, sizeof label, "%s   /   %llu MiB in, %llu MiB out", name, r->InOctets >> 20,
                 r->OutOctets >> 20);
        add(m, r->InterfaceIndex, label, r->OperStatus == IfOperStatusUp ? "Connected" : "Offline");
    }
    FreeMibTable(table);
}

static void devices(monitor *m) {
    HDEVINFO set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return;
    SP_DEVINFO_DATA info = {.cbSize = sizeof info};
    for (DWORD i = 0; m->count < MAX_ROWS && SetupDiEnumDeviceInfo(set, i, &info); i++) {
        wchar_t name[512] = {0};
        char label[2048];
        if (!SetupDiGetDeviceRegistryPropertyW(set, &info, SPDRP_FRIENDLYNAME, NULL, (BYTE *)name,
                                               sizeof name, NULL) &&
            !SetupDiGetDeviceRegistryPropertyW(set, &info, SPDRP_DEVICEDESC, NULL, (BYTE *)name,
                                               sizeof name, NULL))
            continue;
        if (win_utf8(name, label, sizeof label))
            add(m, info.DevInst, label, "Present");
    }
    SetupDiDestroyDeviceInfoList(set);
}

static void power(monitor *m) {
    SYSTEM_POWER_STATUS p;
    if (!GetSystemPowerStatus(&p))
        return;
    add(m, 1, "Power source",
        p.ACLineStatus == 1   ? "AC power"
        : p.ACLineStatus == 0 ? "Battery"
                              : "Unknown");
    char text[64];
    if (p.BatteryLifePercent <= 100)
        snprintf(text, sizeof text, "%u%%", p.BatteryLifePercent);
    else
        strcpy(text, p.BatteryFlag == 128 ? "No battery" : "Unknown");
    add(m, 2, "Battery level", text);
    if (p.BatteryLifeTime != MAXDWORD) {
        snprintf(text, sizeof text, "%lu minutes", p.BatteryLifeTime / 60);
        add(m, 3, "Time remaining", text);
    }
    add(m, 4, "Battery saver", p.SystemStatusFlag ? "On" : "Off");
    snprintf(text, sizeof text, "%llu min", GetTickCount64() / 60000);
    add(m, 5, "Uptime", text);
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
    MEMORYSTATUSEX mem = {.dwLength = sizeof mem};
    SYSTEM_INFO info;
    GetNativeSystemInfo(&info);
    GlobalMemoryStatusEx(&mem);
    snprintf(m->summary, sizeof m->summary, "%lu processors     %lu%% RAM used     %llu MiB available",
             info.dwNumberOfProcessors, mem.dwMemoryLoad, mem.ullAvailPhys >> 20);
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
           win_button(a, SETTINGS, &m->settings, "Windows settings") ||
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
    if (x.id == SETTINGS && !a->smoke) {
        const wchar_t *uris[] = {L"ms-settings:about", L"ms-settings:network-status",
                                 L"ms-settings:connecteddevices", L"ms-settings:powersleep"};
        if ((INT_PTR)ShellExecuteW(NULL, L"open", uris[desk_tabs_selected(&m->tabs) - 1], NULL, NULL,
                                   SW_SHOWNORMAL) <= 32)
            win_status(a, "Could not open Windows settings");
    }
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
