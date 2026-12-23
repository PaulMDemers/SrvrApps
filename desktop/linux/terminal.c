#include "host.h"
#include <srvros/desk_terminal_view.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <pty.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/ioctl.h>

struct terminal_app {
    struct desk_terminal model;
    struct desk_terminal_view view;
    struct desk_term_line lines[512], alternate[DESK_TERM_ROWS];
    int fd;
    pid_t process;
    char queue[4096];
    size_t queued;
    int mouse_down, exited;
};
static int start_shell(struct terminal_app *t, int smoke) {
    struct winsize size = {24, 80, 0, 0};
    t->fd = -1;
    pid_t pid = forkpty(&t->fd, NULL, NULL, &size);
    if (pid < 0)
        return 0;
    if (!pid) {
        if (smoke) {
            unsetenv("ENV");
            execl("/bin/sh", "sh", (char *)NULL);
            _exit(127);
        }
        const char *shell = getenv("SHELL");
        if (!shell || shell[0] != '/')
            shell = "/bin/sh";
        execl(shell, shell, "-i", (char *)NULL);
        _exit(127);
    }
    t->process = pid;
    fcntl(t->fd, F_SETFL, fcntl(t->fd, F_GETFL) | O_NONBLOCK);
    return 1;
}
static int send_bytes(struct terminal_app *t, const void *bytes, size_t n) {
    if (t->fd < 0 || !t->process || n > sizeof(t->queue) - t->queued)
        return 0;
    memcpy(t->queue + t->queued, bytes, n);
    t->queued += n;
    return 1;
}
static void flush_input(struct terminal_app *t) {
    if (!t->queued || t->fd < 0)
        return;
    ssize_t n = write(t->fd, t->queue, t->queued);
    if (n > 0) {
        t->queued -= (size_t)n;
        memmove(t->queue, t->queue + n, t->queued);
    } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        t->queued = 0;
}
static int term_init(win_app *a) {
    struct terminal_app *t = a->data;
    if (desk_terminal_init(&t->model, t->lines, 512, t->alternate, 80, 24) != 0)
        return -1;
    desk_terminal_view_init(&t->view, &t->model);
    if (!start_shell(t, a->smoke)) {
        win_status(a, "Could not start the shell");
        return -1;
    }
    desk_terminal_feed(&t->model, "Starting shell...\r\n", 19);
    win_status(a, "Terminal session");
    SDL_StartTextInput(a->host.window);
    return 0;
}
static void term_layout(win_app *a) {
    struct terminal_app *t = a->data;
    struct desk_rect b = a->body;
    desk_terminal_view_configure(&t->view, (struct desk_rect){b.x + 8, b.y + 8, b.w - 16, b.h - 16}, 1);
    if (t->fd >= 0) {
        struct winsize size = {(unsigned short)t->view.rows, (unsigned short)t->view.columns, 0, 0};
        ioctl(t->fd, TIOCSWINSZ, &size);
    }
    desk_terminal_view_event(&t->view, (struct desk_widget_event){.type = DESK_WIDGET_FOCUS_IN});
}
static void term_draw(win_app *a, struct desk_canvas *canvas) {
    struct terminal_app *t = a->data;
    desk_terminal_view_draw(canvas, &t->view, &a->theme, 1);
}
static void term_tick(win_app *a, uint64_t ms) {
    struct terminal_app *t = a->data;
    char bytes[4096];
    (void)ms;
    flush_input(t);
    for (unsigned i = 0; i < 16; i++) {
        ssize_t n = read(t->fd, bytes, sizeof bytes);
        if (n <= 0)
            break;
        desk_terminal_feed(&t->model, bytes, (size_t)n);
        desk_terminal_view_sync(&t->view);
        a->dirty = 1;
    }
    if (t->process && !t->exited && waitpid(t->process, NULL, WNOHANG) == t->process) {
        t->exited = 1;
        t->process = 0;
        win_status(a, "Shell exited");
        a->dirty = 1;
    }
}
static int term_event(win_app *a, const SDL_Event *event) {
    struct terminal_app *t = a->data;
    if (event->type == SDL_EVENT_TEXT_INPUT) {
        size_t n = strlen(event->text.text);
        if (!send_bytes(t, event->text.text, n))
            win_status(a, "Shell input unavailable");
        desk_terminal_view_follow(&t->view);
        return 1;
    }
    if (event->type == SDL_EVENT_KEY_DOWN) {
        if ((event->key.mod & SDL_KMOD_CTRL) && (event->key.mod & SDL_KMOD_SHIFT)) {
            if (event->key.scancode == SDL_SCANCODE_C) {
                char selection[32768];
                int64_t n = desk_terminal_view_copy(&t->view, selection, sizeof selection);
                if (n < 0 || !SDL_SetClipboardText(selection))
                    win_status(a, "Could not copy selection");
                else
                    win_status(a, "Copied selection");
                return 1;
            }
            if (event->key.scancode == SDL_SCANCODE_V) {
                char *text = SDL_GetClipboardText();
                if (!text || !send_bytes(t, text, strlen(text)))
                    win_status(a, "Could not paste clipboard");
                SDL_free(text);
                return 1;
            }
        }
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
            if (!send_bytes(t, "\r", 1))
                win_status(a, "Shell input queue is full");
            return 1;
        }
        if (key.usage == SRV_KEY_BACKSPACE) {
            if (!send_bytes(t, "\x7f", 1))
                win_status(a, "Shell input queue is full");
            return 1;
        }
        n = desk_terminal_key(&t->model, &key, bytes, sizeof(bytes));
        if (n) {
            if (!send_bytes(t, bytes, n))
                win_status(a, "Shell input queue is full");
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
    if (t->fd >= 0)
        close(t->fd);
    if (t->process) {
        kill(t->process, SIGKILL);
        /* Reap for at most 100 ms; process exit will adopt any still-pending child. */
        for (int i = 0; i < 10; i++) {
            pid_t result = waitpid(t->process, NULL, WNOHANG);
            if (result == t->process || (result < 0 && errno == ECHILD))
                break;
            SDL_Delay(10);
        }
    }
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
