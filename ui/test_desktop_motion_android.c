/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <assert.h>
#include <poll.h>
#include <stdio.h>
#include "desktop_motion_android.h"

static void test_framing(void) {
    int fd[2];
    assert(pipe2(fd, O_NONBLOCK | O_CLOEXEC) == 0);
    DesktopGravityHelper h = {.pid = getpid(), .fd = fd[0],
                              .numbers = newlocale(LC_NUMERIC_MASK, "C", NULL)};
    float xyz[3] = {0};
    assert(h.numbers);
    assert(write(fd[1], "1.25 -2", 7) == 7);
    assert(desktop_gravity_helper_read(&h, xyz) == 0);
    const char rest[] = ".5 3.75\n4 5 6\ninvalid\n7 8 9Z\n1 2 nan\n1-2+3\n";
    assert(write(fd[1], rest, sizeof(rest)-1) == (ssize_t)sizeof(rest)-1);
    assert(desktop_gravity_helper_read(&h, xyz) == 1 && xyz[0] == 4 && xyz[1] == 5 && xyz[2] == 6);
    char overflow[200];
    memset(overflow, ' ', sizeof(overflow));
    assert(write(fd[1], overflow, sizeof(overflow)) == sizeof(overflow));
    const char corrupt[] = "1 2 3\n1 2 3\0ignored\n";
    assert(write(fd[1], corrupt, sizeof(corrupt)-1) == (ssize_t)sizeof(corrupt)-1);
    assert(desktop_gravity_helper_read(&h, xyz) == 0);
    close(fd[1]);
    assert(desktop_gravity_helper_read(&h, xyz) == -1);
    close(fd[0]);
    freelocale(h.numbers);
}

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

int main(int argc, char **argv) {
    if (getenv("MAINLINE_TEST_GRAVITY_CHILD")) {
        puts("1 2 3");
        fflush(stdout);
        for (;;) pause();
    }
    bool live = argc == 2 && !strcmp(argv[1], "--live");
    if (!live) {
        test_framing();
        unsetenv("MAINLINE_SHELL_GRAVITY_HELPER");
        DesktopGravityHelper empty = {0};
        assert(!desktop_gravity_helper_configured() && desktop_gravity_helper_fd(&empty) == -1);
        assert(!desktop_gravity_helper_start(&empty));
        setenv("MAINLINE_SHELL_GRAVITY_HELPER", "/nonexistent/mainline-gravity", 1);
        assert(!desktop_gravity_helper_start(&empty));
        setenv("MAINLINE_SHELL_GRAVITY_HELPER", "/proc/self/exe", 1);
        setenv("MAINLINE_TEST_GRAVITY_CHILD", "1", 1);
    }
    for (int cycle = 0; cycle < 2; ++cycle) {
        DesktopGravityHelper h = {0};
        assert(desktop_gravity_helper_start(&h));
        pid_t pid = h.pid;
        assert(desktop_gravity_helper_start(&h) && h.pid == pid);
        struct pollfd pollfd = {.fd = desktop_gravity_helper_fd(&h), .events = POLLIN};
        for (int sample = 0; sample < (live ? 6 : 1); ++sample) {
            assert(poll(&pollfd, 1, 6000) == 1);
            float xyz[3];
            assert(desktop_gravity_helper_read(&h, xyz) == 1);
            if (live) {
                float norm = sqrtf(xyz[0]*xyz[0]+xyz[1]*xyz[1]+xyz[2]*xyz[2]);
                assert(norm > 8 && norm < 12);
            } else assert(xyz[0] == 1 && xyz[1] == 2 && xyz[2] == 3);
            printf("cycle=%d sample=%d xyz=%.6f %.6f %.6f t_ms=%lld\n",
                   cycle, sample, xyz[0], xyz[1], xyz[2], now_ms());
        }
        long long start = now_ms();
        desktop_gravity_helper_stop(&h);
        assert(desktop_gravity_helper_fd(&h) == -1);
        assert(waitpid(pid, NULL, WNOHANG) == -1 && errno == ECHILD);
        printf("cycle=%d child_reaped=1 stop_ms=%lld\n", cycle, now_ms()-start);
        desktop_gravity_helper_stop(&h);
    }
    return 0;
}
