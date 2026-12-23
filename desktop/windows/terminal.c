#include "host.h"
#include <srvros/desk_terminal_view.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

struct terminal_app {
    struct desk_terminal model;
    struct desk_terminal_view view;
    struct desk_term_line lines[512], alternate[DESK_TERM_ROWS];
    HANDLE input, output, process;
    HANDLE writer, wake;
    CRITICAL_SECTION lock;
    char queue[4096];
    size_t queued;
    char line[4096];
    size_t line_size;
    int stopping;
    int mouse_down, exited;
};
static DWORD WINAPI write_worker(void *context) {
    struct terminal_app *t = context;
    char bytes[4096];
    for (;;) {
        size_t n;
        DWORD written;
        WaitForSingleObject(t->wake, INFINITE);
        EnterCriticalSection(&t->lock);
        if (t->stopping) {
            LeaveCriticalSection(&t->lock);
            break;
        }
        n = t->queued;
        memcpy(bytes, t->queue, n);
        t->queued = 0;
        LeaveCriticalSection(&t->lock);
        if (n && (!WriteFile(t->input, bytes, (DWORD)n, &written, NULL) || written != n))
            break;
    }
    return 0;
}
static int start_shell(struct terminal_app *t) {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE child_in = NULL, child_out = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t executable[MAX_PATH], command[MAX_PATH + 32];
    int ok = 0;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    if (!GetSystemDirectoryW(executable, MAX_PATH))
        goto done;
    if (wcslen(executable) + 9 >= MAX_PATH)
        goto done;
    wcscat(executable, L"\\cmd.exe");
    if (swprintf(command, MAX_PATH + 32, L"\"%ls\" /D /Q", executable) < 0)
        goto done;
    if (!CreatePipe(&child_in, &t->input, &sa, 0) ||
        !SetHandleInformation(t->input, HANDLE_FLAG_INHERIT, 0))
        goto done;
    if (!CreatePipe(&t->output, &child_out, &sa, 0) ||
        !SetHandleInformation(t->output, HANDLE_FLAG_INHERIT, 0))
        goto done;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = child_in;
    si.hStdOutput = child_out;
    si.hStdError = child_out;
    if (!CreateProcessW(executable, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        goto done;
    t->process = pi.hProcess;
    CloseHandle(pi.hThread);
    ok = 1;
done:
    if (child_in)
        CloseHandle(child_in);
    if (child_out)
        CloseHandle(child_out);
    if (!ok) {
        if (t->input)
            CloseHandle(t->input);
        if (t->output)
            CloseHandle(t->output);
        t->input = t->output = NULL;
    }
    return ok;
}
static int send_bytes(struct terminal_app *t, const void *bytes, size_t n) {
    int ok = 0;
    EnterCriticalSection(&t->lock);
    if (!t->stopping && n <= sizeof(t->queue) - t->queued) {
        memcpy(t->queue + t->queued, bytes, n);
        t->queued += n;
        ok = 1;
    }
    LeaveCriticalSection(&t->lock);
    if (ok)
        SetEvent(t->wake);
    return ok;
}
static int term_init(win_app *a) {
    struct terminal_app *t = a->data;
    if (desk_terminal_init(&t->model, t->lines, 512, t->alternate, 80, 24) != 0)
        return -1;
    desk_terminal_view_init(&t->view, &t->model);
    if (!start_shell(t)) {
        win_status(a, "Could not start the Windows command shell");
        return -1;
    }
    InitializeCriticalSection(&t->lock);
    t->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (t->wake)
        t->writer = CreateThread(NULL, 0, write_worker, t, 0, NULL);
    if (!t->writer) {
        if (t->wake)
            CloseHandle(t->wake);
        DeleteCriticalSection(&t->lock);
        CloseHandle(t->input);
        CloseHandle(t->output);
        TerminateProcess(t->process, 1);
        CloseHandle(t->process);
        t->input = t->output = t->process = NULL;
        return -1;
    }
    {
        const char greeting[] = "Windows command shell\r\nType a command and press Enter.\r\n> ";
        desk_terminal_feed(&t->model, greeting, sizeof(greeting) - 1);
    }
    win_status(a, "Type a command and press Enter. The shell uses line input.");
    SDL_StartTextInput(a->host.window);
    return 0;
}
static void term_layout(win_app *a) {
    struct terminal_app *t = a->data;
    struct desk_rect b = a->body;
    desk_terminal_view_configure(&t->view, (struct desk_rect){b.x + 8, b.y + 8, b.w - 16, b.h - 16}, 1);
    desk_terminal_view_event(&t->view, (struct desk_widget_event){.type = DESK_WIDGET_FOCUS_IN});
}
static void term_draw(win_app *a, struct desk_canvas *canvas) {
    struct terminal_app *t = a->data;
    desk_terminal_view_draw(canvas, &t->view, &a->theme, 1);
}
static void term_tick(win_app *a, uint64_t ms) {
    struct terminal_app *t = a->data;
    DWORD available = 0, got;
    char bytes[4096];
    (void)ms;
    for (unsigned i = 0;
         i < 16 && t->output && PeekNamedPipe(t->output, NULL, 0, NULL, &available, NULL) && available;
         i++) {
        if (available > sizeof(bytes))
            available = sizeof(bytes);
        if (!ReadFile(t->output, bytes, available, &got, NULL) || !got)
            break;
        desk_terminal_feed(&t->model, bytes, got);
        desk_terminal_view_sync(&t->view);
        a->dirty = 1;
    }
    if (t->process && !t->exited && WaitForSingleObject(t->process, 0) == WAIT_OBJECT_0) {
        t->exited = 1;
        win_status(a, "Shell exited");
        a->dirty = 1;
    }
}
static int term_event(win_app *a, const SDL_Event *event) {
    struct terminal_app *t = a->data;
    if (event->type == SDL_EVENT_TEXT_INPUT) {
        size_t n = strlen(event->text.text);
        if (n <= sizeof(t->line) - 3 - t->line_size) {
            memcpy(t->line + t->line_size, event->text.text, n);
            t->line_size += n;
            desk_terminal_feed(&t->model, event->text.text, n);
            desk_terminal_view_sync(&t->view);
            a->dirty = 1;
        }
        desk_terminal_view_follow(&t->view);
        return 1;
    }
    if (event->type == SDL_EVENT_KEY_DOWN) {
        struct srv_key_event key = {0};
        char bytes[64];
        size_t n;
        key.usage = (uint32_t)event->key.scancode;
        key.flags = SRV_KEY_DOWN_EVENT;
        if (event->key.mod & SDL_KMOD_CTRL)
            key.modifiers |= SRV_KEY_CTRL;
        if (event->key.mod & SDL_KMOD_SHIFT)
            key.modifiers |= SRV_KEY_SHIFT;
        if (event->key.mod & SDL_KMOD_ALT)
            key.modifiers |= SRV_KEY_ALT;
        if (!(key.modifiers & (SRV_KEY_CTRL | SRV_KEY_ALT)) && key.usage >= 4 && key.usage <= 39)
            return 1;
        if (key.usage == SRV_KEY_ENTER) {
            t->line[t->line_size] = '\r';
            t->line[t->line_size + 1] = '\n';
            if (send_bytes(t, t->line, t->line_size + 2)) {
                t->line_size = 0;
                desk_terminal_feed(&t->model, "\r\n", 2);
                desk_terminal_view_sync(&t->view);
                desk_terminal_view_follow(&t->view);
                a->dirty = 1;
            } else
                win_status(a, "Shell input queue is full");
            return 1;
        }
        if (key.usage == SRV_KEY_BACKSPACE) {
            if (t->line_size) {
                do {
                    --t->line_size;
                } while (t->line_size && ((unsigned char)t->line[t->line_size] & 0xc0) == 0x80);
                desk_terminal_feed(&t->model, "\b \b", 3);
                desk_terminal_view_sync(&t->view);
                a->dirty = 1;
            }
            return 1;
        }
        n = desk_terminal_key(&t->model, &key, bytes, sizeof(bytes));
        if (n) {
            send_bytes(t, bytes, n);
            desk_terminal_view_sync(&t->view);
            a->dirty = 1;
            desk_terminal_view_follow(&t->view);
        }
        return 1;
    }
    if (event->type == SDL_EVENT_MOUSE_WHEEL) {
        desk_terminal_view_scroll(&t->view, (int64_t)(-event->wheel.y * 40));
        a->dirty = 1;
        return 1;
    }
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        if (event->button.button != SDL_BUTTON_LEFT)
            return 0;
        t->mouse_down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        desk_terminal_view_event(
            &t->view, (struct desk_widget_event){DESK_WIDGET_POINTER,
                                                 (int32_t)(event->button.x / a->host.coordinate_scale),
                                                 (int32_t)(event->button.y / a->host.coordinate_scale),
                                                 t->mouse_down, t->mouse_down});
        a->dirty = 1;
        return 1;
    }
    if (event->type == SDL_EVENT_MOUSE_MOTION && t->mouse_down) {
        desk_terminal_view_event(
            &t->view, (struct desk_widget_event){
                          DESK_WIDGET_POINTER, (int32_t)(event->motion.x / a->host.coordinate_scale),
                          (int32_t)(event->motion.y / a->host.coordinate_scale), 1, 0});
        a->dirty = 1;
        return 1;
    }
    return 0;
}
static void term_destroy(win_app *a) {
    struct terminal_app *t = a->data;
    SDL_StopTextInput(a->host.window);
    if (t->writer) {
        EnterCriticalSection(&t->lock);
        t->stopping = 1;
        LeaveCriticalSection(&t->lock);
        SetEvent(t->wake);
        while (WaitForSingleObject(t->writer, 10) == WAIT_TIMEOUT)
            CancelSynchronousIo(t->writer);
        CloseHandle(t->writer);
        CloseHandle(t->wake);
        DeleteCriticalSection(&t->lock);
    }
    if (t->input)
        CloseHandle(t->input);
    if (t->process) {
        if (WaitForSingleObject(t->process, 500) == WAIT_TIMEOUT) {
            TerminateProcess(t->process, 1);
            WaitForSingleObject(t->process, 1000);
        }
        CloseHandle(t->process);
    }
    if (t->output)
        CloseHandle(t->output);
}
static int term_test(win_app *a) {
    struct terminal_app *t = a->data;
    SDL_Event input = {0}, enter = {0};
    input.type = SDL_EVENT_TEXT_INPUT;
    input.text.text = "echo SRVRUI_TERMINAL_SMOKE";
    enter.type = SDL_EVENT_KEY_DOWN;
    enter.key.scancode = SDL_SCANCODE_RETURN;
    term_event(a, &input);
    term_event(a, &enter);
    for (unsigned attempt = 0; attempt < 200; attempt++) {
        unsigned matches = 0;
        term_tick(a, 0);
        for (unsigned row = 0; row < t->model.history + t->model.rows; row++) {
            const struct desk_term_line *line = desk_terminal_line(&t->model, row);
            const char *needle = "SRVRUI_TERMINAL_SMOKE";
            if (!line)
                continue;
            for (unsigned x = 0; x + strlen(needle) <= t->model.columns; x++) {
                unsigned j = 0;
                while (needle[j] && line->cells[x + j].codepoint == (unsigned char)needle[j])
                    j++;
                if (!needle[j])
                    matches++;
            }
        }
        if (matches >= 2)
            return 0;
        SDL_Delay(10);
    }
    return 1;
}
const win_spec app_spec = {"Terminal",   sizeof(struct terminal_app),
                           term_init,    term_layout,
                           term_draw,    NULL,
                           term_event,   term_tick,
                           NULL,         NULL,
                           term_destroy, term_test};
