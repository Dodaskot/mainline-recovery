/* SPDX-License-Identifier: MIT
 * Pipe transport for the optional Android NDK provider. Owned by the desktop
 * motion worker. A zero-initialized object has no child and no open pipe.
 */
#ifndef MAINLINE_DESKTOP_MOTION_ANDROID_H
#define MAINLINE_DESKTOP_MOTION_ANDROID_H
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

typedef struct {
    pid_t pid;
    int fd;
    locale_t numbers;
    char line[128];
    size_t used;
    bool discard;
} DesktopGravityHelper;

static bool desktop_gravity_helper_configured(void) {
    const char *path = getenv("MAINLINE_SHELL_GRAVITY_HELPER");
    return path && path[0] == '/';
}

static int desktop_gravity_helper_fd(const DesktopGravityHelper *h) {
    return h->pid > 0 ? h->fd : -1;
}

static bool desktop_gravity_helper_start(DesktopGravityHelper *h) {
    if (h->pid > 0) return true;
    if (!desktop_gravity_helper_configured()) return false;
    char *args[] = {getenv("MAINLINE_SHELL_GRAVITY_HELPER"), NULL};
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC) < 0) return false;
    locale_t numbers = newlocale(LC_NUMERIC_MASK, "C", NULL);
    posix_spawn_file_actions_t actions;
    bool ready = numbers && posix_spawn_file_actions_init(&actions) == 0;
    pid_t pid = 0;
    bool started = ready && fcntl(pipefd[0], F_SETFL, O_NONBLOCK) == 0 &&
                   posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO) == 0 &&
                   posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0 &&
                   posix_spawn_file_actions_addclosefrom_np(&actions, 3) == 0 &&
                   posix_spawn(&pid, args[0], &actions, NULL, args, environ) == 0;
    if (ready) posix_spawn_file_actions_destroy(&actions);
    close(pipefd[1]);
    if (!started) {
        close(pipefd[0]);
        if (numbers) freelocale(numbers);
        return false;
    }
    *h = (DesktopGravityHelper){.pid = pid, .fd = pipefd[0], .numbers = numbers};
    return true;
}

static bool desktop_gravity_parse(const DesktopGravityHelper *h, float xyz[3]) {
    const char *p = h->line;
    float sample[3];
    for (int axis = 0; axis < 3; ++axis) {
        if (axis && *p != ' ' && *p != '\t') return false;
        while (*p == ' ' || *p == '\t') ++p;
        char *end;
        sample[axis] = strtof_l(p, &end, h->numbers);
        if (end == p || !isfinite(sample[axis])) return false;
        p = end;
    }
    while (*p == ' ' || *p == '\t' || *p == '\r') ++p;
    if (*p) return false;
    memcpy(xyz, sample, sizeof(sample));
    return true;
}

/* Return the newest complete sample. Leave partial lines for the next poll. */
static int desktop_gravity_helper_read(DesktopGravityHelper *h, float xyz[3]) {
    if (h->pid <= 0) return -1;
    int found = 0;
    char chunk[1024];
    for (int batch = 0; batch < 8; ++batch) {
        ssize_t count = read(h->fd, chunk, sizeof(chunk));
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
        if (count <= 0) return found ? found : -1;
        for (ssize_t i = 0; i < count; ++i) {
            char c = chunk[i];
            if (c == '\n') {
                h->line[h->used] = 0;
                if (!h->discard && desktop_gravity_parse(h, xyz)) found = 1;
                h->used = 0;
                h->discard = false;
            } else if (c && h->used < sizeof(h->line) - 1) {
                h->line[h->used++] = c;
            } else {
                h->discard = true;
            }
        }
    }
    return found;
}

static void desktop_gravity_helper_stop(DesktopGravityHelper *h) {
    if (h->pid <= 0) return;
    close(h->fd);
    kill(h->pid, SIGTERM);
    const struct timespec delay = {.tv_nsec = 10000000};
    for (int attempt = 0; attempt < 30; ++attempt) {
        pid_t status = waitpid(h->pid, NULL, WNOHANG);
        if (status == h->pid || (status < 0 && errno == ECHILD)) goto done;
        nanosleep(&delay, NULL);
    }
    kill(h->pid, SIGKILL);
    while (waitpid(h->pid, NULL, 0) < 0 && errno == EINTR) {}
done:
    freelocale(h->numbers);
    *h = (DesktopGravityHelper){0};
}
#endif
