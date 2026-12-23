#include "host.h"
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <netdb.h>
#include <arpa/inet.h>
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
    pid_t process;
    int output;
    uint64_t deadline;
    char title[320], raw[4096], text[4096];
    size_t used;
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
    kill(d->process, SIGKILL);
    while (waitpid(d->process, NULL, 0) < 0 && errno == EINTR) {
    }
    close(d->output);
    d->process = 0;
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
    int pipes[2];
    if (pipe(pipes)) {
        win_status(a, "Could not create output pipe");
        return;
    }
    int flags = fcntl(pipes[0], F_GETFL);
    if (flags < 0 || fcntl(pipes[0], F_SETFL, flags | O_NONBLOCK) < 0) {
        close(pipes[0]);
        close(pipes[1]);
        win_status(a, "Could not configure output pipe");
        return;
    }
    pid_t child = fork();
    if (child < 0) {
        close(pipes[0]);
        close(pipes[1]);
        win_status(a, "Could not start check");
        return;
    }
    if (!child) {
        close(pipes[0]);
        dup2(pipes[1], STDOUT_FILENO);
        dup2(pipes[1], STDERR_FILENO);
        close(pipes[1]);
        if (ping) {
            execlp("ping", "ping", "-c", "2", "-W", "2", name, (char *)NULL);
            _exit(127);
        }
        struct addrinfo hints = {0}, *result = NULL;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        int rc = getaddrinfo(name, NULL, &hints, &result);
        if (rc) {
            dprintf(STDERR_FILENO, "%s\n", gai_strerror(rc));
            _exit(1);
        }
        char seen[64][NI_MAXHOST];
        unsigned count = 0;
        for (struct addrinfo *p = result; p; p = p->ai_next) {
            char host[NI_MAXHOST];
            if (getnameinfo(p->ai_addr, p->ai_addrlen, host, sizeof host, NULL, 0, NI_NUMERICHOST))
                continue;
            unsigned i;
            for (i = 0; i < count; i++)
                if (!strcmp(seen[i], host))
                    break;
            if (i != count)
                continue;
            if (count == SDL_arraysize(seen) || strlen(host) >= sizeof seen[0])
                break;
            strcpy(seen[count++], host);
            dprintf(STDOUT_FILENO, "%s\n", host);
        }
        freeaddrinfo(result);
        _exit(0);
    }
    close(pipes[1]);
    d->process = child;
    d->output = pipes[0];
    d->deadline = SDL_GetTicks() + 15000;
    d->success = 0;
    d->used = 0;
    d->text[0] = 0;
    snprintf(d->title, sizeof d->title, "%s   /   %s", ping ? "Ping" : "DNS lookup", name);
    show(d);
    win_status(a, "Running");
    win_layout(a);
}
static void drain(win_app *a) {
    diagnostics *d = a->data;
    ssize_t n;
    char buf[512];
    while ((n = read(d->output, buf, sizeof buf)) > 0) {
        for (ssize_t i = 0; i < n && d->used < sizeof d->text - 1; i++)
            if (buf[i] != '\r')
                d->text[d->used++] = buf[i];
        d->text[d->used] = 0;
        show(d);
        a->dirty = 1;
    }
}
static void tick(win_app *a, uint64_t now) {
    diagnostics *d = a->data;
    if (!d->process)
        return;
    drain(a);
    int status;
    pid_t done = waitpid(d->process, &status, WNOHANG);
    if (done == d->process) {
        drain(a);
        d->success = WIFEXITED(status) && WEXITSTATUS(status) == 0;
        close(d->output);
        d->process = 0;
        win_status(a, d->success ? "Finished" : "Check failed");
        win_layout(a);
    } else if (now >= d->deadline) {
        finish(d);
        win_status(a, "Timed out");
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
    if (!d->success || !strstr(d->text, "127.0.0.1"))
        return 3;
    if (win_click(a, desk_tabs_item_rect(&d->mode, 1)) || desk_tabs_selected(&d->mode) != LOOKUP)
        return 4;
    desk_text_buffer_set(&d->target, "localhost", 9);
    if (win_click(a, d->run.frame) || !d->process)
        return 5;
    while (d->process && SDL_GetTicks() < d->deadline) {
        win_pump(a);
        SDL_Delay(20);
    }
    if (!d->success || (!strstr(d->text, "127.0.0.1") && !strstr(d->text, "::1")))
        return 6;
    const char *ipv4 = strstr(d->text, "127.0.0.1\n");
    const char *ipv6 = strstr(d->text, "::1\n");
    if ((ipv4 && strstr(ipv4 + strlen("127.0.0.1\n"), "127.0.0.1\n")) ||
        (ipv6 && strstr(ipv6 + strlen("::1\n"), "::1\n")))
        return 7;
    return 0;
}
const win_spec app_spec = {.title = "Network Utility",
                           .size = sizeof(diagnostics),
                           .init = init,
                           .layout = layout,
                           .action = action,
                           .tick = tick,
                           .destroy = destroy,
                           .test = test};
