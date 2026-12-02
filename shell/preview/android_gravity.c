/* SPDX-License-Identifier: MIT
 * Android NDK gravity provider for a Termux-hosted shell. stdout is a pipe of
 * SI values in the device's natural coordinates (right, up, out of screen).
 */
#define _POSIX_C_SOURCE 200809L
#include <android/looper.h>
#include <android/sensor.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static volatile sig_atomic_t stopping;
static void stop(int unused) { (void)unused; stopping = 1; }

static long long monotonic_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

int main(int argc, char **argv) {
    bool probe = argc == 2 && strcmp(argv[1], "--probe") == 0;
    if (argc != 1 && !probe) return 2;
    struct sigaction action = {.sa_handler = stop};
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    signal(SIGPIPE, SIG_IGN);
    ASensorManager *manager = ASensorManager_getInstanceForPackage("com.termux");
    if (!manager) { fputs("Android SensorManager unavailable\n", stderr); return 1; }
    const ASensor *sensor = ASensorManager_getDefaultSensorEx(manager, ASENSOR_TYPE_GRAVITY, false);
    if (!sensor) { fputs("Non-wakeup Android gravity sensor unavailable\n", stderr); return 1; }
    if (probe) fprintf(stderr, "sensor=%s vendor=%s type=%d min_delay_us=%d\n",
                       ASensor_getName(sensor), ASensor_getVendor(sensor),
                       ASensor_getType(sensor), ASensor_getMinDelay(sensor));
    ALooper *looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    ASensorEventQueue *queue = looper ? ASensorManager_createEventQueue(manager, looper, 1, NULL, NULL) : NULL;
    if (!queue) { fputs("Android gravity event queue unavailable\n", stderr); return 1; }
    int period_us = 50000;
    if (period_us < ASensor_getMinDelay(sensor)) period_us = ASensor_getMinDelay(sensor);
    int status = ASensorEventQueue_registerSensor(queue, sensor, period_us, 0);
    if (status < 0) {
        fprintf(stderr, "Android gravity registration failed: %d\n", status);
        ASensorManager_destroyEventQueue(manager, queue);
        return 1;
    }
    const int timeout_ms = 3500;
    long long deadline = monotonic_ms() + timeout_ms;
    unsigned samples = 0;
    int result = 0;
    while (!stopping) {
        long long remain = deadline - monotonic_ms();
        if (remain <= 0) {
            fprintf(stderr, "No Android gravity event for %d ms after successful registration\n", timeout_ms);
            result = 1;
            break;
        }
        int id = ALooper_pollOnce((int)remain, NULL, NULL, NULL);
        if (id == ALOOPER_POLL_ERROR) { result = 1; break; }
        if (id != 1) continue;
        ASensorEvent events[16];
        ssize_t n = ASensorEventQueue_getEvents(queue, events, 16);
        if (n < 0 && n != -EAGAIN) { result = 1; break; }
        const ASensorEvent *latest = NULL;
        for (ssize_t i = 0; i < n; ++i) {
            if (events[i].type == ASENSOR_TYPE_GRAVITY &&
                isfinite(events[i].data[0]) && isfinite(events[i].data[1]) &&
                isfinite(events[i].data[2])) latest = &events[i];
        }
        if (!latest) continue;
        deadline = monotonic_ms() + timeout_ms;
        if (printf("%.6f %.6f %.6f\n", latest->data[0], latest->data[1], latest->data[2]) < 0 ||
            fflush(stdout) == EOF) break;
        if (probe && ++samples == 5) break;
    }
    ASensorEventQueue_disableSensor(queue, sensor);
    ASensorManager_destroyEventQueue(manager, queue);
    return result;
}
