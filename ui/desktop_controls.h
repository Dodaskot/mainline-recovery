/* SPDX-License-Identifier: MIT
 * User-session quick settings. Each packet from the worker is one complete
 * snapshot. Compositor dispatch never waits on a D-Bus service or wpctl.
 */
#ifndef MAINLINE_DESKTOP_CONTROLS_H
#define MAINLINE_DESKTOP_CONTROLS_H

static struct {
    int fd;
    pid_t pid;
    unsigned requests;
    uint64_t read_at;
    bool visible, wifi_hardware, muted;
    char adapter[128], backlight[128];
} controls = {.fd = -1};

static bool desktop_sound_muted(void) { return controls.muted; }

static bool control_object(const Json *j, int index) {
    return index >= 0 && j->tokens[index].type == J_OBJECT;
}

static void controls_accept(App *a, const Json *j) {
    int wifi = json_get(j, 0, "wifi"), bt = json_get(j, 0, "bluetooth");
    int battery = json_get(j, 0, "battery"), sound = json_get(j, 0, "sound");
    int light = json_get(j, 0, "light");
    a->wifi_known = true;
    a->wifi_available = control_object(j, wifi);
    controls.wifi_hardware = json_bool(j, json_get(j, wifi, "hardware"), false);
    a->wifi_on = json_bool(j, json_get(j, wifi, "enabled"), false);
    a->wifi_connected = json_bool(j, json_get(j, wifi, "connected"), false);
    jstring(j, wifi, "ssid", a->wifi_ssid, sizeof(a->wifi_ssid));
    a->bt.known = true;
    a->bt.available = control_object(j, bt);
    a->bt.powered = json_bool(j, json_get(j, bt, "powered"), false);
    jstring(j, bt, "path", controls.adapter, sizeof(controls.adapter));
    a->bt.count = 0;
    int devices = json_get(j, bt, "devices");
    if (devices >= 0 && j->tokens[devices].type == J_ARRAY) {
        for (int i = devices+1; i < j->count && j->tokens[i].start < j->tokens[devices].end &&
             a->bt.count < BT_DEVICES_MAX; i = json_next(j, i)) {
            BtDevice *d = &a->bt.devices[a->bt.count++];
            d->connected = true;
            unsigned percent = json_uint(j, json_get(j, i, "battery"), 101);
            d->battery = percent <= 100 ? (int)percent : -1;
            jstring(j, i, "name", d->name, sizeof(d->name));
        }
    }
    unsigned percent = json_uint(j, json_get(j, battery, "percent"), 101);
    a->battery[0] = 0;
    if (percent <= 100) {
        a->battery_percent = (int)percent;
        snprintf(a->battery, sizeof(a->battery), "%u%%", percent);
    }
    a->battery_charging = json_bool(j, json_get(j, battery, "charging"), false);
    a->sound_available = control_object(j, sound);
    controls.muted = json_bool(j, json_get(j, sound, "muted"), false);
    if (a->qs.slider != QS_SLIDER_VOLUME)
        a->sound_volume = (int)json_uint(j, json_get(j, sound, "percent"), 0);
    copy(a->mu.output_name, sizeof(a->mu.output_name), "Default output");
    a->display_light_known = a->display_brightness_supported = control_object(j, light);
    a->display_percent = json_uint(j, json_get(j, light, "percent"), 0);
    jstring(j, light, "device", controls.backlight, sizeof(controls.backlight));
    char error[256];
    jstring(j, 0, "error", error, sizeof(error));
    if (error[0]) toast(a, error);
    a->dirty = true;
}

static bool controls_send(App *a, const char *request) {
    if (controls.fd < 0 || controls.requests >= 3 ||
        send(controls.fd, request, strlen(request), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {
        if (strcmp(request, "read")) toast(a, "System control is unavailable or busy");
        return false;
    }
    controls.requests++;
    return true;
}

static void controls_stop(void) {
    if (controls.fd >= 0) close(controls.fd);
    controls.fd = -1;
    desktop_stop_child(controls.pid);
    controls.pid = 0;
    controls.requests = 0;
}

static void controls_start(App *a) {
    const char *directory = getenv("MAINLINE_SHELL_LIBDIR");
    char path[PATH_LEN];
    if (!directory) directory = "/usr/lib/mainline-shell";
    if (snprintf(path, sizeof(path), "%s/controls.py", directory) >= (int)sizeof(path)) return;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        if (dup2(pair[1], STDIN_FILENO) < 0) _exit(126);
        (void)close_range(3, ~0u, 0);
        execl(a->python, a->python, "-B", path, "--socket", (char *)NULL);
        _exit(127);
    }
    close(pair[1]);
    if (pid < 0) {close(pair[0]); return;}
    controls.fd = pair[0];
    controls.pid = pid;
}

static void controls_tick(App *a) {
    if (controls.fd < 0) return;
    char data[16384];
    ssize_t count = recv(controls.fd, data, sizeof(data)-1, MSG_DONTWAIT | MSG_TRUNC);
    if (count == 0 || (count < 0 && errno != EAGAIN && errno != EINTR)) {
        controls_stop();
        Json empty; JsonToken tokens[1];
        json_parse(&empty, "{}", tokens, 1);
        controls_accept(a, &empty);
        return;
    }
    if (count > 0) {
        if (controls.requests) controls.requests--;
        if (count < (ssize_t)sizeof(data)) {
            Json j; JsonToken tokens[384]; data[count] = 0;
            if (json_parse(&j, data, tokens, 384) > 0) controls_accept(a, &j);
        }
    }
    if (a->qs.visible && !controls.visible) controls.read_at = 0;
    controls.visible = a->qs.visible;
    if (!controls.requests && (!controls.read_at || a->now - controls.read_at >= (controls.visible ? 5000u : 60000u))) {
        if (controls_send(a, "read")) controls.read_at = a->now;
    }
}

static void desktop_shade_tap(App *a, int id) {
    char request[256];
    switch (id) {
    case A_QS_WIFI:
        if (!controls.wifi_hardware) {toast(a, "Wi-Fi hardware unavailable"); break;}
        controls_send(a, a->wifi_on ? "wifi off" : "wifi on"); break;
    case A_QS_BT:
        if (!controls.adapter[0]) {toast(a, "Bluetooth unavailable"); break;}
        snprintf(request, sizeof(request), "bluetooth %s %s", a->bt.powered ? "off" : "on", controls.adapter);
        controls_send(a, request); break;
    case A_QS_SOUND:
        if (!a->sound_available) {toast(a, "Audio output unavailable"); break;}
        controls_send(a, controls.muted ? "mute off" : "mute on"); break;
    case A_QS_TORCH: toast(a, "Flashlight unavailable"); break;
    case A_QS_OUTPUT: desktop_action(a, D_SOUND); break;
    case A_NAV_BACK: qs_close(a); break;
    default: desktop_action(a, id); break;
    }
    a->dirty = true;
}

static void desktop_shade_slide(App *a, unsigned percent, bool done) {
    char request[256];
    if (a->qs.slider == QS_SLIDER_VOLUME && a->sound_available) {
        a->sound_volume = (int)percent;
        snprintf(request, sizeof(request), "volume %u", percent);
    } else if (a->qs.slider == QS_SLIDER_BRIGHTNESS && controls.backlight[0]) {
        a->display_preview_percent = percent ? percent : 1;
        snprintf(request, sizeof(request), "brightness %u %s", a->display_preview_percent, controls.backlight);
    } else return;
    if (done) controls_send(a, request);
    a->dirty = true;
}
#endif
