#include "host.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { MODE = 1, TARGET, RUN, STOP, COPY, REPORT };
enum { PING = 1, LOOKUP };
typedef struct {
    struct desk_tabs mode;
    struct desk_button run, stop, copy;
    struct desk_edit field;
    struct desk_text_buffer target;
    char edit[256], undo[256];
    struct desk_document report;
    HANDLE process, output;
    uint64_t deadline;
    char title[320], raw[4096], text[4096];
    DWORD used;
    int success;
} diagnostics;

static void show(diagnostics *d) {
    struct desk_document_block blocks[] = {{1, DESK_DOCUMENT_HEADING, d->title},
                                           {2, DESK_DOCUMENT_CODE, d->text}};
    desk_document_set(&d->report, blocks, 2);
}

static int init(win_app *a) {
    diagnostics *d = a->data;
    const struct desk_tab tabs[] = {{PING, "Ping", 0}, {LOOKUP, "DNS lookup", 0}};
    desk_tabs_init(&d->mode);
    desk_document_init(&d->report);
    strcpy(d->title, "Check a connection");
    strcpy(d->text, "Enter one host name or IPv4 address.\n127.0.0.1 tests this computer.");
    show(d);
    desk_text_buffer_init(&d->target, d->edit, d->undo, sizeof d->edit);
    desk_text_buffer_set(&d->target, "127.0.0.1", 9);
    desk_text_buffer_select(&d->target, 0, 9);
    desk_edit_init(&d->field, &d->target, 0);
    return desk_tabs_items(&d->mode, tabs, 2) ||
           desk_ui_add(&a->ui, MODE, DESK_CONTROL_TABS, &d->mode, "Operation") ||
           desk_ui_add(&a->ui, TARGET, DESK_CONTROL_EDIT, &d->field, "Host") ||
           win_button(a, RUN, &d->run, "Run") || win_button(a, STOP, &d->stop, "Stop") ||
           win_button(a, COPY, &d->copy, "Copy") ||
           desk_ui_add(&a->ui, REPORT, DESK_CONTROL_DOCUMENT, &d->report, "Result");
}

static void layout(win_app *a) {
    diagnostics *d = a->data;
    struct desk_rect r = desk_widget_inset(a->body, 6);
    int x = r.x + r.w;
    desk_tabs_configure(&d->mode, (struct desk_rect){r.x, r.y, r.w, 34}, !d->process);
    desk_edit_configure(&d->field, (struct desk_rect){r.x, r.y + 46, r.w - 240, 34}, a->theme.body,
                        !d->process);
    desk_button_configure(&d->run, (struct desk_rect){x - 232, r.y + 46, 72, 34}, !d->process);
    desk_button_configure(&d->stop, (struct desk_rect){x - 152, r.y + 46, 72, 34}, !!d->process);
    desk_button_configure(&d->copy, (struct desk_rect){x - 72, r.y + 46, 72, 34}, 1);
    desk_document_configure(&d->report, (struct desk_rect){r.x, r.y + 92, r.w, r.h - 92}, a->theme.body,
                            1);
}

static void finish(diagnostics *d) {
    if (!d->process)
        return;
    if (WaitForSingleObject(d->process, 0) == WAIT_TIMEOUT) {
        TerminateProcess(d->process, 1);
        WaitForSingleObject(d->process, 1500);
    }
    CloseHandle(d->process);
    CloseHandle(d->output);
    d->process = d->output = NULL;
}

static void destroy(win_app *a) { finish(a->data); }

// Accept the same single DNS name or IPv4 address as the SrvrOS client.
static int valid(const char *s) {
    size_t n = strlen(s), label = 0;
    if (!n || n > 253)
        return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '.') {
            if (!label || s[i - 1] == '-')
                return 0;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '-'))
                return 0;
            if ((!label && c == '-') || ++label > 63)
                return 0;
        }
    }
    return s[n - 1] != '-';
}

static void run(win_app *a) {
    diagnostics *d = a->data;
    if (d->process)
        return;
    const char *name = d->target.data;
    if (!valid(name)) {
        win_status(a, "Enter a host name or IPv4 address without spaces or options");
        return;
    }
    int ping = desk_tabs_selected(&d->mode) == PING;
    wchar_t system[MAX_PATH], exe[MAX_PATH + 32], arg[256], cmd[640];
    UINT len = GetSystemDirectoryW(system, MAX_PATH);
    if (!len || len >= MAX_PATH || !win_wide(name, arg, 256))
        return;
    swprintf(exe, SDL_arraysize(exe), L"%ls\\%ls", system, ping ? L"PING.EXE" : L"nslookup.exe");
    swprintf(cmd, SDL_arraysize(cmd), L"\"%ls\" %ls %ls", exe,
             ping ? L"-n 2 -w 1500" : L"-timeout=3 -retry=1", arg);
    SECURITY_ATTRIBUTES attr = {sizeof attr, NULL, TRUE};
    HANDLE read_end = NULL, write_end = NULL;
    STARTUPINFOW si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES};
    PROCESS_INFORMATION pi;
    if (!CreatePipe(&read_end, &write_end, &attr, 0))
        goto error;
    if (!SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0))
        goto error;
    si.hStdOutput = si.hStdError = write_end;
    si.hStdInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &attr,
                               OPEN_EXISTING, 0, NULL);
    if (si.hStdInput == INVALID_HANDLE_VALUE ||
        !CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, system, &si, &pi))
        goto error;
    CloseHandle(si.hStdInput);
    CloseHandle(write_end);
    CloseHandle(pi.hThread);
    d->process = pi.hProcess;
    d->output = read_end;
    d->deadline = SDL_GetTicks() + 15000;
    d->success = 0;
    d->used = 0;
    d->text[0] = 0;
    snprintf(d->title, sizeof d->title, "%s   /   %s", ping ? "Ping" : "DNS lookup", name);
    show(d);
    win_status(a, "Running");
    win_layout(a);
    return;
error:
    if (si.hStdInput && si.hStdInput != INVALID_HANDLE_VALUE)
        CloseHandle(si.hStdInput);
    if (read_end)
        CloseHandle(read_end);
    if (write_end)
        CloseHandle(write_end);
    win_status(a, "Could not start the Windows network utility");
}

static void tick(win_app *a, uint64_t now) {
    diagnostics *d = a->data;
    if (!d->process)
        return;
    int done = WaitForSingleObject(d->process, 0) == WAIT_OBJECT_0;
    DWORD available, n, previous = d->used;
    char buf[512];
    while (PeekNamedPipe(d->output, NULL, 0, NULL, &available, NULL) && available) {
        if (!ReadFile(d->output, buf, available > sizeof buf ? sizeof buf : available, &n, NULL) || !n)
            break;
        for (DWORD i = 0; i < n && d->used < sizeof d->raw - 1; i++)
            if (buf[i] != '\r')
                d->raw[d->used++] = buf[i];
    }
    if (previous != d->used) {
        wchar_t wide[4096];
        d->raw[d->used] = 0;
        if (!MultiByteToWideChar(CP_OEMCP, 0, d->raw, -1, wide, 4096) ||
            !win_utf8(wide, d->text, sizeof d->text))
            strcpy(d->text, "The Windows report is too long or could not be decoded.");
        show(d);
        a->dirty = 1;
    }
    if (done || now >= d->deadline) {
        DWORD code = 1;
        if (done)
            GetExitCodeProcess(d->process, &code);
        d->success = done && code == 0;
        finish(d);
        win_status(a, !done ? "Timed out" : d->success ? "Finished" : "Check failed");
        win_layout(a);
    }
}

static void action(win_app *a, struct desk_action x) {
    diagnostics *d = a->data;
    if (x.id == TARGET && (x.flags & DESK_EDIT_SUBMIT)) {
        run(a);
        return;
    }
    if (!(x.flags & DESK_WIDGET_ACTIVATED))
        return;
    if (x.id == RUN || x.id == TARGET)
        run(a);
    if (x.id == STOP) {
        finish(d);
        win_status(a, "Stopped");
        win_layout(a);
    }
    if (x.id == COPY) {
        char report[4608];
        if (desk_document_text(&d->report, report, sizeof report) >= 0 && SDL_SetClipboardText(report))
            win_status(a, "Copied report");
        else
            win_status(a, "Could not copy report");
    }
}

static int test(win_app *a) {
    diagnostics *d = a->data;
    if (valid("-option") || valid("one two") || !valid("localhost"))
        return 1;
    if (win_click(a, d->run.frame) || !d->process)
        return 2;
    while (d->process && SDL_GetTicks() < d->deadline) {
        win_pump(a);
        SDL_Delay(20);
    }
    return !d->success || !strstr(d->text, "127.0.0.1");
}
const win_spec app_spec = {.title = "Network Utility",
                           .size = sizeof(diagnostics),
                           .init = init,
                           .layout = layout,
                           .action = action,
                           .tick = tick,
                           .destroy = destroy,
                           .test = test};
