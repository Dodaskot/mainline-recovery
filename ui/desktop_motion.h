/* SPDX-License-Identifier: MIT
 * Desktop sensor acquisition is separate from Recovery's exclusive IIO buffer.
 * One worker owns the source. The UI applies only its current request's sample.
 */
#ifndef MAINLINE_DESKTOP_MOTION_H
#define MAINLINE_DESKTOP_MOTION_H
#include <sys/inotify.h>
#include <sys/socket.h>
#include <linux/netlink.h>
#include "desktop_iio.h"
#include "desktop_motion_android.h"

typedef enum {
    DESKTOP_SENSOR_KEEP = -1, DESKTOP_SENSOR_WAITING, DESKTOP_SENSOR_LIVE, DESKTOP_SENSOR_BUSY
} DesktopSensorState;

/* UI thread only. An output transform is a compositor event, not an accelerometer sample. */
static bool desktop_panel_light;
static struct {
    pthread_mutex_t lock;
    pthread_t thread;
    int control, notify;
    bool started, wanted, quit, present, changed;
    DesktopSensorState state;
    int transform;
    uint64_t generation;
    MotionSampleStamp latest;
} desktop_motion = {.lock = PTHREAD_MUTEX_INITIALIZER, .control = -1, .notify = -1};

static void desktop_motion_signal(int fd) {
    uint64_t one = 1;
    while (write(fd, &one, sizeof(one)) < 0 && errno == EINTR) {}
}

static void desktop_motion_drain(int fd) {
    uint64_t count;
    while (read(fd, &count, sizeof(count)) < 0 && errno == EINTR) {}
}

static int desktop_motion_fd(void) { return desktop_motion.notify; }

static DesktopSensorState desktop_motion_state(void) {
    pthread_mutex_lock(&desktop_motion.lock);
    DesktopSensorState state = desktop_motion.state;
    pthread_mutex_unlock(&desktop_motion.lock);
    return state;
}

static bool desktop_motion_present(void) {
    pthread_mutex_lock(&desktop_motion.lock);
    bool present = desktop_motion.present;
    pthread_mutex_unlock(&desktop_motion.lock);
    return present;
}

/* Linux physical-device uevents also work if the IIO subsystem is loaded
 * after login. A supplied filesystem fixture uses directory notifications. */
static int desktop_motion_watch(bool fixture) {
    if (fixture) {
        int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (fd >= 0 && inotify_add_watch(fd, desktop_iio_root(),
                IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO) >= 0) return fd;
        if (fd >= 0) close(fd);
        return -1;
    }
    int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    struct sockaddr_nl address = {.nl_family = AF_NETLINK, .nl_groups = 1};
    if (fd >= 0 && bind(fd, (struct sockaddr *)&address, sizeof(address)) == 0) return fd;
    if (fd >= 0) close(fd);
    return -1;
}

static bool desktop_motion_hotplug(int fd, bool fixture) {
    char events[8192];
    bool changed = false;
    ssize_t n;
    while ((n = read(fd, events, sizeof(events))) > 0) {
        if (fixture || memmem(events, (size_t)n, "SUBSYSTEM=iio", sizeof("SUBSYSTEM=iio"))) changed = true;
    }
    return changed;
}

/* Long waits are interruptible on pause, transform change, stop and hotplug. */
enum { DESKTOP_MOTION_RESET, DESKTOP_MOTION_READY, DESKTOP_MOTION_TIMEOUT };
static int desktop_motion_wait(int watch, bool fixture, int source, int timeout) {
    uint64_t until = timeout < 0 ? 0 : motion_ns() + (uint64_t)timeout * 1000000;
    for (;;) {
        struct pollfd fds[] = {{desktop_motion.control,POLLIN,0}, {watch,POLLIN,0}, {source,POLLIN,0}};
        int rc = poll(fds, 3, timeout);
        if (rc < 0 && errno != EINTR) return DESKTOP_MOTION_RESET;
        if (rc == 0) return DESKTOP_MOTION_TIMEOUT;
        if (fds[0].revents) { desktop_motion_drain(desktop_motion.control); return DESKTOP_MOTION_RESET; }
        if (fds[1].revents && desktop_motion_hotplug(watch, fixture)) return DESKTOP_MOTION_RESET;
        if (fds[2].revents) return DESKTOP_MOTION_READY;
        if (until) {
            uint64_t now = motion_ns();
            timeout = now >= until ? 0 : (int)((until - now + 999999) / 1000000);
        }
    }
}

/* A pause or rotation may arrive during a sysfs read. Never publish old axes
 * after the consumer has selected a different output transform or session. */
static void desktop_motion_publish(uint64_t generation, bool present, DesktopSensorState state, const MotionSampleStamp *sample) {
    pthread_mutex_lock(&desktop_motion.lock);
    if (generation == desktop_motion.generation) {
        bool changed = present != desktop_motion.present;
        desktop_motion.present = present;
        if (state != DESKTOP_SENSOR_KEEP) {
            changed |= desktop_motion.state != state;
            desktop_motion.state = state;
        }
        desktop_motion.changed |= changed;
        if (desktop_motion.state != DESKTOP_SENSOR_LIVE) desktop_motion.latest = (MotionSampleStamp){0};
        if (sample) desktop_motion.latest = *sample;
        if (changed || sample) desktop_motion_signal(desktop_motion.notify);
    }
    pthread_mutex_unlock(&desktop_motion.lock);
}

static void desktop_motion_transform(float xyz[3], int transform) {
    /* wl_output maps logical axes to the physical panel. A sensor supplies
     * panel axes (+Y up), so undo the rotation, then undo the reflection. */
    float x = xyz[0], y = xyz[1];
    switch (transform & 3) {
        case 1: xyz[0] = y;  xyz[1] = -x; break;
        case 2: xyz[0] = -x; xyz[1] = -y; break;
        case 3: xyz[0] = -y; xyz[1] = x;  break;
    }
    if (transform & 4) xyz[0] = -xyz[0];
}

typedef struct {
    MotionFilter pose;
    float previous[3];
    uint64_t active_until_ms, settling_until_ms;
} DesktopMotionFilter;

/* Sparse direct IIO readings need more averaging in a held pose. Keep the
 * fast turn path and use the higher cadence while the estimates diverge. */
#define DESKTOP_IIO_CALM_S 2.5f
#define DESKTOP_IIO_SETTLE_MS 1500u

static bool desktop_motion_accept(DesktopMotionFilter *filter, float xyz[3], int transform,
                                  const MotionSampleStamp *stamp) {
    /* Both source contracts provide m/s². Free fall and strong translation do
     * not give a usable gravity direction. Retain the last credible sample. */
    float length = hypotf(hypotf(xyz[0], xyz[1]), xyz[2]);
    if (!isfinite(length) || length < 4.9f || length > 14.8f) return false;
    desktop_motion_transform(xyz, transform);
    motion_unit(xyz);
    MotionFilter *pose = &filter->pose;
    uint64_t now_ms = stamp->observed_ns / 1000000u;
    float dt = pose->first ? 0.f : (float)(stamp->observed_ns - pose->last.observed_ns) * 1e-9f;
    bool direct = stamp->source != MOTION_SOURCE_ANDROID_GRAVITY;
    if (direct) {
        /* Blend adjacent samples to reduce jitter. A stale or opposing
         * observation cannot represent the current turn. */
        float previous[3];
        memcpy(previous, filter->previous, sizeof(previous));
        memcpy(filter->previous, xyz, sizeof(filter->previous));
        float alignment = 0.f;
        for (int i = 0; i < 3; ++i) alignment += xyz[i] * previous[i];
        if (dt <= .25f && alignment > 0.f) {
            for (int i = 0; i < 3; ++i) xyz[i] += previous[i];
            motion_unit(xyz);
        }
    }

    float calm = direct && now_ms >= filter->settling_until_ms ? DESKTOP_IIO_CALM_S : MOTION_CALM_S;
    motion_filter_vector(pose, xyz, -expm1f(-dt / MOTION_SETTLE_S), -expm1f(-dt / calm), stamp);
    bool news = motion_filter_news(pose, MOTION_NEWS_FINE_DEG, now_ms, NULL);
    if (direct) {
        float separation = motion_angle(pose->up, pose->calm);
        if (separation > MOTION_STILL_DEG)
            filter->active_until_ms = now_ms + MOTION_REST_MS;
        /* Warm-start the held-pose average and settle at the quicker rate
         * after a confirmed turn. */
        if (news && separation > MOTION_NEWS_FINE_DEG) {
            memcpy(pose->calm, pose->up, sizeof(pose->calm));
            filter->settling_until_ms = now_ms + DESKTOP_IIO_SETTLE_MS;
        }
    }
    return news;
}

static int desktop_motion_interval(const DesktopMotionFilter *filter, uint64_t now_ms) {
    return now_ms - filter->pose.told_at > 750 && now_ms >= filter->active_until_ms ? 100 : 25;
}

static void *desktop_motion_worker(void *unused) {
    (void)unused;
    bool android = desktop_gravity_helper_configured();
    bool fixture = getenv("MAINLINE_SHELL_IIO_ROOT") != NULL;
    int watch = android ? -1 : desktop_motion_watch(fixture);
    uint64_t seq = 0;
    /* sysfs numbers and the mount matrix use a decimal point in every locale. */
    locale_t numbers = newlocale(LC_NUMERIC_MASK, "C", NULL);
    locale_t previous = numbers ? uselocale(numbers) : (locale_t)0;
    for (;;) {
        pthread_mutex_lock(&desktop_motion.lock);
        bool quit = desktop_motion.quit, want = desktop_motion.wanted;
        int transform = desktop_motion.transform;
        uint64_t generation = desktop_motion.generation;
        pthread_mutex_unlock(&desktop_motion.lock);
        if (quit) break;

        DesktopIio iio = {0};
        bool present = android ? access(getenv("MAINLINE_SHELL_GRAVITY_HELPER"), X_OK) == 0 : desktop_iio_find(&iio);
        desktop_motion_publish(generation, present, present ? DESKTOP_SENSOR_KEEP : DESKTOP_SENSOR_WAITING, NULL);
        if (!present || !want) {
            desktop_motion_wait(watch, fixture, -1, want && (watch < 0 || fixture) ? 2000 : -1);
            continue;
        }

        DesktopMotionFilter filter = {0};
        motion_filter_reset(&filter.pose);
        DesktopGravityHelper helper = {0};
        bool failed = android ? !desktop_gravity_helper_start(&helper) : !desktop_iio_prepare(&iio);
        DesktopSensorState failure = DESKTOP_SENSOR_WAITING;
        uint64_t last_valid = motion_ns();
        while (!failed) {
            int32_t raw[3] = {0};
            float xyz[3];
            if (android) {
                int event = desktop_motion_wait(watch, fixture, desktop_gravity_helper_fd(&helper), 2000);
                if (event == DESKTOP_MOTION_RESET) break;
                int got = event == DESKTOP_MOTION_READY ? desktop_gravity_helper_read(&helper, xyz) : -1;
                if (got < 0 || (got == 0 && motion_ns() - last_valid >= 2000000000u)) { failed = true; break; }
                if (!got) continue;
            } else if (!desktop_iio_sample(&iio, xyz, raw)) {
                /* A driver can deny direct reads while another client owns the buffer. */
                if (errno == EBUSY) failure = DESKTOP_SENSOR_BUSY;
                failed = true;
                break;
            }
            uint64_t now = motion_ns();
            MotionSampleStamp stamp = {.source = android ? MOTION_SOURCE_ANDROID_GRAVITY :
                        iio.processed ? MOTION_SOURCE_SYSFS_PROCESSED : MOTION_SOURCE_SYSFS,
                .seq = ++seq, .generation = generation, .observed_ns = now, .lux_raw = -1.f,
                .accel_scale = !android && !iio.processed && iio.scale[0] == iio.scale[1] &&
                               iio.scale[0] == iio.scale[2] ? (float)iio.scale[0] : 0.f};
            memcpy(stamp.raw, raw, sizeof(raw));
            bool news = desktop_motion_accept(&filter, xyz, transform, &stamp);
            if (filter.pose.last.seq == stamp.seq) last_valid = now;
            if (news) desktop_motion_publish(generation, true, DESKTOP_SENSOR_LIVE, &filter.pose.told_sample);
            if (now - last_valid >= 2000000000u) { failed = true; break; }
            if (!android) {
                int delay = desktop_motion_interval(&filter, now / 1000000u);
                if (desktop_motion_wait(watch, fixture, -1, delay) == DESKTOP_MOTION_RESET) break;
            }
        }
        desktop_gravity_helper_stop(&helper);
        if (failed) {
            desktop_motion_publish(generation, present, failure, NULL);
            desktop_motion_wait(watch, fixture, -1, 2000);
        }
    }
    if (watch >= 0) close(watch);
    if (numbers) { uselocale(previous); freelocale(numbers); }
    return NULL;
}

static void desktop_motion_start(void) {
    if (desktop_motion.started) return;
    desktop_motion.control = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    desktop_motion.notify = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    desktop_motion.quit = desktop_motion.wanted = desktop_motion.present = false;
    desktop_motion.state = DESKTOP_SENSOR_WAITING;
    desktop_panel_light = false;
    desktop_motion.changed = false;
    desktop_motion.latest = (MotionSampleStamp){0};
    desktop_motion.generation++;
    if (desktop_motion.control >= 0 && desktop_motion.notify >= 0 &&
            pthread_create(&desktop_motion.thread, NULL, desktop_motion_worker, NULL) == 0) {
        desktop_motion.started = true;
        return;
    }
    if (desktop_motion.control >= 0) close(desktop_motion.control);
    if (desktop_motion.notify >= 0) close(desktop_motion.notify);
    desktop_motion.control = desktop_motion.notify = -1;
}

static void desktop_motion_fixed(App *a, bool panel, int transform) {
    if (!panel && !desktop_panel_light && motion_applied.source == MOTION_SOURCE_NONE) return;
    desktop_panel_light = panel;
    /* Keep the configured lamp on the same side of the panel. Its azimuth is
     * clockwise from +Y, so undoing wl_output's rotation adds a quarter turn.
     * Reflection then reverses azimuth. No tilt or elevation is inferred. */
    float azimuth = glass_light.azimuth;
    if (panel) {
        azimuth += 90.f * (transform & 3);
        if (transform & 4) azimuth = -azimuth;
    }
    unsigned before = glass_live.stamp;
    glass_live_set(azimuth, glass_light.height, glass_light.power);
    motion_applied = (MotionSampleStamp){0};
    motion_applied_light_stamp = glass_live.stamp;
    if (before == glass_live.stamp) return;
    if (gg.ready && gg_mode && gg_synced) gg_light_dirty = true;
    else a->dirty = true;
}

static void desktop_motion_tick(App *a, bool want, int transform) {
    if (!desktop_motion.started) return;
    if (transform < 0 || transform > 7) want = false;
    desktop_motion_drain(desktop_motion.notify);
    pthread_mutex_lock(&desktop_motion.lock);
    bool reset = desktop_motion.wanted != want || (want && desktop_motion.transform != transform);
    if (reset) {
        desktop_motion.wanted = want;
        desktop_motion.transform = transform;
        desktop_motion.generation++;
        desktop_motion.latest = (MotionSampleStamp){0};
        desktop_motion_signal(desktop_motion.control);
    }
    MotionSampleStamp sample = desktop_motion.latest;
    desktop_motion.latest = (MotionSampleStamp){0};
    DesktopSensorState state = desktop_motion.state;
    bool changed = desktop_motion.changed;
    desktop_motion.changed = false;
    pthread_mutex_unlock(&desktop_motion.lock);
    if (changed) a->dirty = true;
    if (want && state == DESKTOP_SENSOR_BUSY)
        desktop_motion_fixed(a, true, transform);
    else if (reset || state != DESKTOP_SENSOR_LIVE || desktop_panel_light)
        desktop_motion_fixed(a, false, 0);
    if (want && sample.source != MOTION_SOURCE_NONE) {
        pthread_mutex_lock(&motion.lock);
        memcpy(motion.up, sample.up, sizeof(motion.up));
        motion.lux = -1.f;
        motion.sample = sample;
        pthread_mutex_unlock(&motion.lock);
        motion_take(a);
    }
}

static void desktop_motion_stop(void) {
    if (!desktop_motion.started) return;
    pthread_mutex_lock(&desktop_motion.lock);
    desktop_motion.quit = true;
    desktop_motion.generation++;
    desktop_motion_signal(desktop_motion.control);
    pthread_mutex_unlock(&desktop_motion.lock);
    pthread_join(desktop_motion.thread, NULL);
    close(desktop_motion.control);
    close(desktop_motion.notify);
    desktop_motion.control = desktop_motion.notify = -1;
    desktop_motion.started = desktop_motion.present = false;
    desktop_motion.state = DESKTOP_SENSOR_WAITING;
    desktop_panel_light = false;
}
#endif
