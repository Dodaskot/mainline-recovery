/* SPDX-License-Identifier: MIT
 * Read the IIO sysfs ABI as an ordinary session user. The kernel buffer and
 * its acquisition settings belong to other clients and are never changed.
 */
#ifndef MAINLINE_DESKTOP_IIO_H
#define MAINLINE_DESKTOP_IIO_H
#include <ctype.h>
#include <limits.h>
#include <dlfcn.h>

typedef struct {
    char path[PATH_LEN], mount_override[256], location_override[32];
    bool processed;
    double scale[3], offset[3];
    float mount[9];
} DesktopIio;

static const char *desktop_iio_root(void) {
    const char *root = getenv("MAINLINE_SHELL_IIO_ROOT");
    return root && root[0] == '/' ? root : "/sys/bus/iio/devices";
}

/* Open nonblocking and accept regular files only, including sysfs attributes.
 * Preserve ENOENT so an absent optional calibration can use its ABI fallback. */
static bool desktop_iio_text(const char *dir, const char *name, char *out, size_t size) {
    char path[PATH_LEN + 80];
    if (snprintf(path, sizeof(path), "%s/%s", dir, name) >= (int)sizeof(path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st;
    ssize_t got = -1;
    if (fstat(fd, &st) == 0) {
        if (S_ISREG(st.st_mode)) got = read(fd, out, size - 1);
        else errno = EINVAL;
    }
    int error = errno;
    close(fd);
    if (got < 0) { errno = error; return false; }
    if (!got || (size_t)got == size - 1) { errno = EINVAL; return false; }
    while (got && isspace((unsigned char)out[got - 1])) --got;
    out[got] = 0;
    return true;
}

static bool desktop_iio_number(const char *dir, const char *name, double *value) {
    char text[96], *end;
    if (!desktop_iio_text(dir, name, text, sizeof(text))) return false;
    errno = 0;
    double v = strtod(text, &end);
    if (errno || end == text || *end || !isfinite(v)) { errno = EINVAL; return false; }
    *value = v;
    return true;
}

static bool desktop_iio_calibration(const char *dir, char axis, const char *key, double *v) {
    char name[48];
    snprintf(name, sizeof(name), "in_accel_%c_%s", axis, key);
    if (desktop_iio_number(dir, name, v)) return true;
    if (errno != ENOENT) return false;
    snprintf(name, sizeof(name), "in_accel_%s", key);
    return desktop_iio_number(dir, name, v);
}

/* hwdb corrections use the same ACCEL_LOCATION and ACCEL_MOUNT_MATRIX
 * properties read by iio-sensor-proxy. libudev is optional at runtime. */
static void desktop_iio_hwdb(DesktopIio *sensor) {
    if (getenv("MAINLINE_SHELL_IIO_ROOT")) return;
    void *lib = dlopen("libudev.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) return;
    struct udev;
    struct udev_device;
    struct udev *(*create)(void) = dlsym(lib, "udev_new");
    struct udev *(*release)(struct udev *) = dlsym(lib, "udev_unref");
    struct udev_device *(*device)(struct udev *, const char *) = dlsym(lib, "udev_device_new_from_syspath");
    struct udev_device *(*unref)(struct udev_device *) = dlsym(lib, "udev_device_unref");
    const char *(*property)(struct udev_device *, const char *) = dlsym(lib, "udev_device_get_property_value");
    if (create && release && device && unref && property) {
        char *path = realpath(sensor->path, NULL);
        struct udev *udev = create();
        struct udev_device *dev = udev && path ? device(udev, path) : NULL;
        if (dev) {
            const char *location = property(dev, "ACCEL_LOCATION");
            const char *matrix = property(dev, "ACCEL_MOUNT_MATRIX");
            if (location) copy(sensor->location_override, sizeof(sensor->location_override), location);
            if (matrix) copy(sensor->mount_override, sizeof(sensor->mount_override), matrix);
            unref(dev);
        }
        if (udev) release(udev);
        free(path);
    }
    dlclose(lib);
}

static bool desktop_iio_matrix(const char *p, float matrix[9]) {
    for (int i = 0; i < 9; i++) {
        char *end;
        matrix[i] = strtof(p, &end);
        if (end == p || !isfinite(matrix[i])) return false;
        p = end;
        while (isspace((unsigned char)*p)) p++;
        if (i != 8 && *p++ != (i % 3 == 2 ? ';' : ',')) return false;
    }
    if (*p) return false;
    /* Tolerate rounded matrix coefficients, reject degenerate frames. */
    for (int i = 0; i < 3; i++)
        for (int j = i; j < 3; j++) {
            float dot = 0;
            for (int k = 0; k < 3; k++) dot += matrix[3*i+k] * matrix[3*j+k];
            if (fabsf(dot - (i == j)) > .025f) return false;
        }
    return true;
}

static bool desktop_iio_mount(DesktopIio *sensor) {
    if (*sensor->mount_override) return desktop_iio_matrix(sensor->mount_override, sensor->mount);
    const char *keys[] = {"in_accel_mount_matrix", "in_mount_matrix", "mount_matrix"};
    for (size_t n = 0; n < sizeof(keys) / sizeof(*keys); n++) {
        char text[256];
        if (desktop_iio_text(sensor->path, keys[n], text, sizeof(text))) return desktop_iio_matrix(text, sensor->mount);
        if (errno != ENOENT) return false;
    }
    for (int i = 0; i < 9; i++) sensor->mount[i] = (i % 4 == 0);
    return true;
}

static bool desktop_iio_channels(const char *path, bool processed) {
    for (int i = 0; i < 3; i++) {
        char key[64];
        snprintf(key, sizeof(key), "in_accel_%c_%s", 'x' + i, processed ? "input" : "raw");
        if (!motion_has(path, key)) return false;
    }
    return true;
}

static int desktop_iio_rank(DesktopIio *sensor) {
    sensor->processed = desktop_iio_channels(sensor->path, true);
    if (!sensor->processed && !desktop_iio_channels(sensor->path, false)) return 0;
    desktop_iio_hwdb(sensor);
    if (!strcmp(sensor->location_override, "base") || !strcmp(sensor->location_override, "camera")) return 0;
    if (!strcmp(sensor->location_override, "display")) return 2;
    char label[80] = "", location[80] = "";
    desktop_iio_text(sensor->path, "label", label, sizeof(label));
    desktop_iio_text(sensor->path, "location", location, sizeof(location));
    if (!strcmp(label, "accel-base") || !strcmp(label, "accel-camera") || !strcmp(location, "base"))
        return 0;
    return !strcmp(label, "accel-display") || !strcmp(location, "lid") ? 2 : 1;
}

static bool desktop_iio_prepare(DesktopIio *sensor) {
    if (!desktop_iio_mount(sensor)) return false;
    for (int i = 0; i < 3; i++) {
        sensor->scale[i] = 1;
        sensor->offset[i] = 0;
        if (sensor->processed) continue;
        if (!desktop_iio_calibration(sensor->path, 'x' + i, "scale", &sensor->scale[i]) || sensor->scale[i] <= 0)
            return false;
        if (!desktop_iio_calibration(sensor->path, 'x' + i, "offset", &sensor->offset[i]) && errno != ENOENT)
            return false;
    }
    return true;
}

static bool desktop_iio_find(DesktopIio *sensor) {
    const char *root = desktop_iio_root();
    DIR *dir = opendir(root);
    if (!dir) return false;
    int best = 0, count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *name = entry->d_name;
        if (strncmp(name, "iio:device", 10) || !name[10] || name[10 + strspn(name + 10, "0123456789")]) continue;
        DesktopIio candidate = {0};
        if (snprintf(candidate.path, sizeof(candidate.path), "%s/%s", root, name) >= (int)sizeof(candidate.path)) continue;
        int rank = desktop_iio_rank(&candidate);
        if (rank > best) { *sensor = candidate; best = rank; count = 1; }
        else if (rank == best) count++;
    }
    closedir(dir);
    return best > 0 && count == 1;
}

static bool desktop_iio_sample(const DesktopIio *s, float xyz[3], int32_t raw[3]) {
    double value[3];
    for (int i = 0; i < 3; i++) {
        char key[64];
        snprintf(key, sizeof(key), "in_accel_%c_%s", 'x' + i, s->processed ? "input" : "raw");
        double v;
        if (!desktop_iio_number(s->path, key, &v)) return false;
        if (!s->processed) {
            if (v < INT32_MIN || v > INT32_MAX || trunc(v) != v) return false;
            raw[i] = (int32_t)v;
        }
        value[i] = (v + s->offset[i]) * s->scale[i];
    }
    for (int i = 0; i < 3; i++)
        xyz[i] = (float)(s->mount[3*i] * value[0] + s->mount[3*i+1] * value[1] + s->mount[3*i+2] * value[2]);
    return true;
}

#endif
