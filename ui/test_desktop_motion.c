/* SPDX-License-Identifier: MIT — an ordinary user and a disposable sysfs tree. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <unistd.h>

/* Model a driver refusing direct reads while SensorProxy owns the kernel
 * buffer. Count actual reads so the pause assertion covers acquisition. */
static ino_t axis_inode;
static atomic_int axis_reads;
static atomic_bool axis_busy;
static ssize_t test_sensor_read(int fd, void *out, size_t size) {
    struct stat st;
    if (axis_inode && !fstat(fd, &st) && st.st_ino == axis_inode) {
        atomic_fetch_add(&axis_reads, 1);
        if (atomic_load(&axis_busy)) { errno = EBUSY; return -1; }
    }
    return read(fd, out, size);
}

#define read test_sensor_read
#define MAINLINE_SHELL
#include "test_motion_model.h"
#undef read

static void attribute(const char *dir, const char *name, const char *value) {
    char path[PATH_LEN + 80];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    put(path, value);
}

static void pump_desktop(App *a, bool want, int transform, unsigned ms) {
    uint64_t deadline = motion_ns() + (uint64_t)ms * 1000000;
    do {
        a->now = motion_ns() / 1000000;
        desktop_motion_tick(a, want, transform);
        struct pollfd notify = {desktop_motion_fd(), POLLIN, 0};
        poll(&notify, 1, 5);
    } while (motion_ns() < deadline);
    desktop_motion_tick(a, want, transform);
}

static void check_idle_noise(void) {
    DesktopMotionFilter filter = {0};
    motion_filter_reset(&filter.pose);
    uint32_t random = 0x7d17e427u;
    unsigned reads = 0, updates = 0;
    for (uint64_t ms = 1000; ms < 41000; ms += desktop_motion_interval(&filter, ms)) {
        /* Independent jitter on each axis, with less than half a degree of tilt. */
        float gravity[3] = {0.f, 0.f, 9.81f};
        for (int i = 0; i < 2; ++i) {
            random = random * 1664525u + 1013904223u;
            gravity[i] = ((int)(random >> 24) - 128) * .00043f;
        }
        MotionSampleStamp sample = {
            .source = MOTION_SOURCE_SYSFS, .seq = ++reads, .observed_ns = ms * 1000000u
        };
        if (desktop_motion_accept(&filter, gravity, 0, &sample) && ms > 3000) ++updates;
    }
    assert(updates < 15 && reads < 1150);
}

static void check_held_turn(float degrees, uint64_t turn_limit_ms, uint64_t return_limit_ms) {
    const uint64_t turn_ms = 4000, return_ms = 12000;
    DesktopMotionFilter filter = {0};
    motion_filter_reset(&filter.pose);
    uint64_t first_update[2] = {UINT64_MAX, UINT64_MAX};
    float error[2] = {0.f, 0.f};
    for (uint64_t ms = 1000; ms < 20500; ms += desktop_motion_interval(&filter, ms)) {
        unsigned leg = ms >= return_ms;
        float radians = ms >= turn_ms && !leg ? degrees * .01745329f : 0.f;
        float target[3] = {sinf(radians), 0.f, cosf(radians)};
        float gravity[3] = {9.81f * target[0], 0.f, 9.81f * target[2]};
        MotionSampleStamp sample = {
            .source = MOTION_SOURCE_SYSFS, .seq = ms, .observed_ns = ms * 1000000u
        };
        bool updated = desktop_motion_accept(&filter, gravity, 0, &sample);
        error[leg] = motion_angle(filter.pose.told_up, target);
        if (ms >= turn_ms && updated && first_update[leg] == UINT64_MAX &&
                error[leg] < degrees * .8f)
            first_update[leg] = ms - (leg ? return_ms : turn_ms);
    }
    assert(first_update[0] <= turn_limit_ms && first_update[1] <= return_limit_ms);
    assert(error[0] < .065f && error[1] < .065f);
}

int main(void) {
    check_idle_noise();
    check_held_turn(.14f, 1600, 2500);
    check_held_turn(.35f, 375, 2400);
    check_held_turn(12.f, 125, 125);

    char root[] = "/tmp/mainline-motion-XXXXXX";
    assert(mkdtemp(root));
    assert(!setenv("MAINLINE_SHELL_IIO_ROOT", root, 1));
    unsetenv("MAINLINE_SHELL_GRAVITY_HELPER");
    char device[PATH_LEN], second[PATH_LEN], axis[PATH_LEN + 80];
    snprintf(device, sizeof(device), "%s/iio:device37", root);
    snprintf(second, sizeof(second), "%s/iio:device0", root);
    assert(!mkdir(device, 0700));
    attribute(device, "in_accel_x_raw", "20");
    attribute(device, "in_accel_y_raw", "30");
    attribute(device, "in_accel_z_raw", "8");
    attribute(device, "in_accel_scale", "1.0");
    attribute(device, "in_accel_x_scale", "0.5");
    attribute(device, "in_accel_y_scale", "0.25");
    attribute(device, "in_accel_x_offset", "-12");
    attribute(device, "in_accel_y_offset", "-30");
    attribute(device, "in_accel_mount_matrix", "0,-1,0; 1,0,0; 0,0,1");
    attribute(device, "sampling_frequency", "100");
    char buffer[PATH_LEN + 80];
    snprintf(buffer, sizeof(buffer), "%s/buffer", device);
    assert(!mkdir(buffer, 0700));
    attribute(buffer, "enable", "1");

    assert(!mkdir(second, 0700));
    attribute(second, "in_accel_x_input", "0");
    attribute(second, "in_accel_y_input", "0");
    attribute(second, "in_accel_z_input", "9.81");
    DesktopIio sensor = {0};
    assert(!desktop_iio_find(&sensor)); /* two unlabelled accelerometers */
    attribute(second, "label", "accel-base");
    assert(desktop_iio_find(&sensor) && !strcmp(sensor.path, device) && desktop_iio_prepare(&sensor));
    int32_t raw[3] = {0};
    float xyz[3];
    assert(desktop_iio_sample(&sensor, xyz, raw));
    assert(xyz[0] == 0 && xyz[1] == 4 && xyz[2] == 8);
    assert(raw[0] == 20 && raw[1] == 30 && raw[2] == 8);
    copy(sensor.mount_override, sizeof(sensor.mount_override), "-1,0,0; 0,-1,0; 0,0,1");
    assert(desktop_iio_prepare(&sensor) && desktop_iio_sample(&sensor, xyz, raw));
    assert(xyz[0] == -4 && xyz[1] == 0 && xyz[2] == 8);
    attribute(device, "in_accel_scale", "not a scale");
    assert(!desktop_iio_prepare(&sensor));
    attribute(device, "in_accel_scale", "1.0");
    attribute(second, "label", "accel-display");
    assert(desktop_iio_find(&sensor) && sensor.processed && desktop_iio_prepare(&sensor));
    assert(desktop_iio_sample(&sensor, xyz, raw) && fabsf(xyz[2] - 9.81f) < .001f);
    attribute(second, "label", "accel-camera");
    attribute(device, "in_accel_mount_matrix", "0,0,0; 0,0,0; 0,0,0");
    assert(desktop_iio_find(&sensor) && !desktop_iio_prepare(&sensor));
    attribute(device, "in_accel_mount_matrix", "0,-1,0; 1,0,0; 0,0,1");

    static const int xy[8][2] = {{1,2},{2,-1},{-1,-2},{-2,1},{-1,2},{-2,-1},{1,-2},{2,1}};
    for (int i = 0; i < 8; i++) {
        float v[] = {1,2,3};
        desktop_motion_transform(v, i);
        assert(v[0] == xy[i][0] && v[1] == xy[i][1] && v[2] == 3);
    }
    snprintf(axis, sizeof(axis), "%s/in_accel_x_raw", device);
    struct stat st;
    assert(!stat(axis, &st));
    axis_inode = st.st_ino;
    App a = {.glass_motion = true};
    desktop_motion_start();
    assert(desktop_motion_fd() >= 0);
    pump_desktop(&a, false, 0, 100);
    assert(desktop_motion_present() && desktop_motion_state() != DESKTOP_SENSOR_LIVE && !atomic_load(&axis_reads));
    pump_desktop(&a, true, 0, 140);
    assert(desktop_motion_state() == DESKTOP_SENSOR_LIVE && motion_applied.source == MOTION_SOURCE_SYSFS);
    assert(fabsf(motion_applied.up[1] - .447214f) < .001f);
    pump_desktop(&a, true, 1, 140);
    assert(fabsf(motion_applied.up[0] - .447214f) < .001f && motion_applied.up[1] == 0);
    unsigned stamp = glass_live.stamp;
    pump_desktop(&a, true, 1, 300);
    assert(glass_live.stamp == stamp);
    pump_desktop(&a, false, 0, 100);
    int reads = atomic_load(&axis_reads);
    pump_desktop(&a, false, 0, 150);
    assert(atomic_load(&axis_reads) == reads && motion_applied.source == MOTION_SOURCE_NONE);
    atomic_store(&axis_busy, true);
    pump_desktop(&a, true, 0, 200);
    assert(desktop_motion_present() && desktop_motion_state() != DESKTOP_SENSOR_LIVE);
    assert(desktop_motion_state() == DESKTOP_SENSOR_BUSY && desktop_panel_light);
    for (int t = 0; t < 8; ++t) {
        pump_desktop(&a, true, t, 65);
        float angle = fmodf((t & 4 ? -1.f : 1.f) * (glass_light.azimuth + 90.f * (t & 3)) + 720.f, 360.f);
        assert(fabsf(glass_live.azimuth - angle) < .001f);
        assert(glass_live.height_exact == glass_light.height && glass_live.power_exact == glass_light.power);
        assert(motion_applied.source == MOTION_SOURCE_NONE && desktop_panel_light);
    }
    pump_desktop(&a, false, 0, 65);
    assert(!desktop_panel_light && glass_live.azimuth == glass_light.azimuth);
    atomic_store(&axis_busy, false);
    pump_desktop(&a, true, 0, 2150);
    assert(desktop_motion_state() == DESKTOP_SENSOR_LIVE);
    char preserved[8];
    assert(desktop_iio_text(buffer, "enable", preserved, sizeof(preserved)) && !strcmp(preserved, "1"));
    assert(desktop_iio_text(device, "sampling_frequency", preserved, sizeof(preserved)) && !strcmp(preserved, "100"));

    /* A new unambiguous panel can be discovered on hotplug while paused. */
    pump_desktop(&a, false, 0, 70);
    char removed[PATH_LEN];
    snprintf(removed, sizeof(removed), "%s/disconnected", root);
    assert(!rename(device, removed));
    pump_desktop(&a, false, 0, 100);
    assert(!desktop_motion_present() && desktop_motion_state() != DESKTOP_SENSOR_LIVE);
    assert(!rename(removed, device));
    pump_desktop(&a, false, 0, 100);
    assert(desktop_motion_present() && desktop_motion_state() != DESKTOP_SENSOR_LIVE);
    desktop_motion_stop();
    assert(desktop_motion_fd() == -1);
    printf("{\"idle_jitter\":true,\"held_turns\":3,\"raw_calibration_mount\":true,\"processed_si\":true,\"transforms\":8,"
           "\"busy_retry\":true,\"paused_reads\":0,\"hotplug\":true,\"fixture\":\"%s\"}\n", root);
    return 0;
}
