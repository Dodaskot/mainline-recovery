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
    bool visible, wifi_hardware, muted, rotation_available, rotation_enabled, suspend_available;
    bool logout_available, restart_available, poweroff_available, switch_user_available;
    char adapter[128], backlight[128], drag_backlight[128], light_model[128];
    MediaCard remote;
    char media_token[65];
    bool media_previous, media_next, media_play, media_pause, media_seek, media_raise;
} controls = {.fd = -1};

static bool desktop_sound_muted(void) { return controls.muted; }

static const char *desktop_light_model(void){return controls.light_model;}
static void desktop_light_grab(void){
    copy(controls.drag_backlight,sizeof(controls.drag_backlight),controls.backlight);
}

static bool control_object(const Json *j, int index) {
    return index >= 0 && j->tokens[index].type == J_OBJECT;
}

static void desktop_media_choose(App *a) {
    const MediaCard *local = &a->mu.local;
    a->media = local->source && (local->playing || !controls.remote.playing) ? *local : controls.remote;
}

static bool desktop_media_allowed(const App *a,int action) {
    if (a->media.source == MEDIA_LOCAL) {
        if (action == A_QS_MEDIA_SEEK) return a->media.duration_ms > 0;
        if (action == A_QS_MEDIA_NEXT) return a->mu.at + 1 < a->mu.count;
        return a->mu.count > 0;
    }
    switch (action) {
    case A_QS_MEDIA_PREV: return controls.media_previous;
    case A_QS_MEDIA_NEXT: return controls.media_next;
    case A_QS_MEDIA_PLAY: return controls.media_play || controls.media_pause;
    case A_QS_MEDIA_SEEK: return controls.media_seek;
    case A_QS_MEDIA_OPEN: return controls.media_raise;
    default: return false;
    }
}

static void desktop_media_accept(App *a, const Json *j) {
    /* The gesture belongs to the card drawn at pointer-down. The worker
       checks its token again before sending anything to a player. */
    if (a->pointer_down && a->qs.visible && a->qs.press >= A_QS_MEDIA_PREV &&
        a->qs.press <= A_QS_MEDIA_SEEK) return;
    int media = json_get(j, 0, "media");
    controls.remote = (MediaCard){0};
    jstring(j, media, "token", controls.media_token, sizeof(controls.media_token));
    controls.media_previous = json_bool(j, json_get(j, media, "previous"), false);
    controls.media_next = json_bool(j, json_get(j, media, "next"), false);
    controls.media_play = json_bool(j, json_get(j, media, "play"), false);
    controls.media_pause = json_bool(j, json_get(j, media, "pause"), false);
    controls.media_seek = json_bool(j, json_get(j, media, "seek"), false);
    controls.media_raise = json_bool(j, json_get(j, media, "raise_player"), false);
    if (!control_object(j, media) || !controls.media_token[0]) {desktop_media_choose(a);return;}
    controls.remote.source = MEDIA_MPRIS;
    controls.remote.playing = json_bool(j, json_get(j, media, "playing"), false);
    controls.remote.position_ms = json_uint(j, json_get(j, media, "position"), 0);
    controls.remote.duration_ms = json_uint(j, json_get(j, media, "duration"), 0);
    controls.remote.position_at = json_bool(j, json_get(j, media, "unit_rate"), false) ? a->now : 0;
    jstring(j, media, "title", controls.remote.title, sizeof(controls.remote.title));
    jstring(j, media, "subtitle", controls.remote.subtitle, sizeof(controls.remote.subtitle));
    desktop_media_choose(a);
}

static void desktop_radio_accept(App*,const Json*);
static void desktop_radio_tick(App*);
static bool desktop_radio_visible(const App*);

static void controls_accept(App *a, const Json *j) {
    int wifi = json_get(j, 0, "wifi"), bt = json_get(j, 0, "bluetooth");
    int battery = json_get(j, 0, "battery"), sound = json_get(j, 0, "sound");
    int light = json_get(j, 0, "light");
    int rotation=json_get(j,0,"rotation");
    int power=json_get(j,0,"power");
    controls.switch_user_available=json_bool(j,json_get(j,power,"switch"),false);
    controls.logout_available=json_bool(j,json_get(j,power,"logout"),false);
    controls.restart_available=json_bool(j,json_get(j,power,"restart"),false);
    controls.poweroff_available=json_bool(j,json_get(j,power,"off"),false);
    controls.suspend_available=control_object(j,json_get(j,0,"sleep"));
    controls.rotation_available=control_object(j,rotation);
    controls.rotation_enabled=json_bool(j,json_get(j,rotation,"enabled"),false);
    desktop_media_accept(a, j);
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
    bool keep_details=a->screen==BT_PAGE;
    if(!keep_details)a->bt.count=0;
    int devices = json_get(j, bt, "devices");
    if (!keep_details && devices >= 0 && j->tokens[devices].type == J_ARRAY) {
        for (int i = devices+1; i < j->count && j->tokens[i].start < j->tokens[devices].end &&
             a->bt.count < BT_DEVICES_MAX; i = json_next(j, i)) {
            BtDevice *d = &a->bt.devices[a->bt.count++];
            d->connected = true;
            unsigned percent = json_uint(j, json_get(j, i, "battery"), 101);
            d->battery = percent <= 100 ? (int)percent : -1;
            jstring(j, i, "name", d->name, sizeof(d->name));
        }
    }
    desktop_radio_accept(a,j);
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
    jstring(j, light, "model", controls.light_model, sizeof(controls.light_model));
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

static void desktop_media_control(App *a, int action) {
    if (!desktop_media_allowed(a,action)) return;
    if (a->media.source == MEDIA_LOCAL) {
        if (action == A_QS_MEDIA_OPEN) {qs_close(a);tap_action(a,A_PLAYER);}
        else media_card_control(a,action);
        return;
    }
    if (!controls.media_token[0]) return;
    const char *verb;
    char request[128];
    switch (action) {
    case A_QS_MEDIA_PLAY: verb = a->media.playing ? "pause" : "play"; break;
    case A_QS_MEDIA_NEXT: verb = "next"; break;
    case A_QS_MEDIA_PREV: verb = "previous"; break;
    case A_QS_MEDIA_OPEN: verb = "raise_player"; break;
    case A_QS_MEDIA_SEEK:
        snprintf(request, sizeof(request), "media seek %s %u", controls.media_token, a->media_seek_ms);
        controls_send(a, request);
        return;
    default: return;
    }
    snprintf(request, sizeof(request), "media %s %s", verb, controls.media_token);
    if (controls_send(a, request) && action == A_QS_MEDIA_OPEN) qs_close(a);
}

static void desktop_rotation_button(App*a){
    button(a,(Rect){28,1332,320,72},"Auto-rotate",
           D_ROTATION,controls.rotation_available,controls.rotation_enabled,0);
    button(a,(Rect){372,1332,320,72},"Suspend",D_SUSPEND,controls.suspend_available,false,0);
}
static void desktop_suspend(App*a){
    if(controls.suspend_available)controls_send(a,"sleep suspend");
}
static void desktop_rotation_switch(App*a){
    if(controls.rotation_available)controls_send(a,controls.rotation_enabled?"rotation off":"rotation on");
}

static bool desktop_power_available(int id){
    if(id==D_LOGOUT)return controls.logout_available;
    if(id==A_REBOOT)return controls.restart_available;
    return id==A_SHUTDOWN&&controls.poweroff_available;
}

static void desktop_power_render(App *a){
    if(a->screen==POWER_CONFIRM){
        const char *question=a->power_intent==D_LOGOUT?"Log out of this session?":
                             a->power_intent==A_REBOOT?"Restart this computer?":"Power off this computer?";
        heading(a,"Power action",NULL,true);
        wrapped(a,40,354,640,2,TEXT,question,3);
        wrapped(a,40,584,640,1,MUTED,"Save your work in open applications before continuing.",4);
        button(a,(Rect){28,1100,664,96},"Cancel",A_BACK,true,false,0);
        button(a,(Rect){28,1240,664,104},"Confirm",A_POWER_CONFIRM,
               desktop_power_available(a->power_intent),true,0);
        return;
    }
    heading(a,"Power",NULL,true);
    button(a,(Rect){28,290,664,102},"Lock session",D_LOCK,desktop_state.locker,false,0);
    button(a,(Rect){28,416,664,102},"Suspend",D_SUSPEND,controls.suspend_available,false,0);
    button(a,(Rect){28,542,664,102},"Log out",D_LOGOUT,controls.logout_available,false,0);
    button(a,(Rect){28,668,664,102},"Restart",A_REBOOT,controls.restart_available,false,0);
    button(a,(Rect){28,794,664,102},"Power off",A_SHUTDOWN,controls.poweroff_available,false,0);
    button(a,(Rect){28,930,664,102},"System information",A_SYSTEM,true,false,0);
    if(controls.switch_user_available)button(a,(Rect){28,1056,664,102},"Switch user",D_SWITCH_USER,true,false,0);
}

static bool desktop_power_action(App *a,int id){
    if(id==A_POWER){
        a->qs.visible=false;
        screen(a,POWER);
        return true;
    }
    if(a->screen!=POWER&&a->screen!=POWER_MENU&&a->screen!=POWER_CONFIRM)return false;
    if(a->screen==POWER&&id==D_SWITCH_USER&&controls.switch_user_available){
        controls_send(a,"power switch");
        return true;
    }
    if(id==A_BACK||id==A_MENU_CLOSE){
        screen(a,a->screen==POWER_CONFIRM?POWER:TOOLS);
        return true;
    }
    if(a->screen!=POWER_CONFIRM&&desktop_power_available(id)){
        a->power_intent=id;
        screen(a,POWER_CONFIRM);
        return true;
    }
    if(a->screen==POWER_CONFIRM&&id==A_POWER_CONFIRM){
        if(desktop_power_available(a->power_intent)){
            const char *request=a->power_intent==D_LOGOUT?"power logout":
                                a->power_intent==A_REBOOT?"power restart":"power off";
            if(controls_send(a,request)){a->power_intent=0;screen(a,POWER);}
        }
        return true;
    }
    return false;
}

static void controls_stop(void) {
    if (controls.fd >= 0) close(controls.fd);
    controls.fd = -1;
    desktop_stop_child(controls.pid);
    controls.pid = 0;
    controls.requests = 0;
}

static void controls_start(App *a,bool session_surface) {
    const char *directory = getenv("MAINLINE_SHELL_LIBDIR");
    char path[PATH_LEN];
    if (!directory) directory = "/usr/lib/mainline-shell";
    if (snprintf(path, sizeof(path), "%s/controls.py", directory) >= (int)sizeof(path)) return;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        if(!session_surface)unsetenv("MAINLINE_SHELL_SESSION");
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
    if (a->media.source == MEDIA_MPRIS) media_tick(a);
    char data[65536];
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
            Json j; JsonToken tokens[2048]; data[count] = 0;
            if (json_parse(&j, data, tokens, 2048) > 0) controls_accept(a, &j);
        }
    }
    desktop_radio_tick(a);
    if (a->qs.visible && !controls.visible) controls.read_at = 0;
    controls.visible = a->qs.visible;
    if (!controls.requests && (!controls.read_at || a->now - controls.read_at >= (desktop_radio_visible(a) ? 2500u : controls.visible ? 5000u : 60000u))) {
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
    case A_QS_MEDIA_OPEN: case A_QS_MEDIA_NEXT: case A_QS_MEDIA_PREV: case A_QS_MEDIA_PLAY:
        desktop_media_control(a, id); break;
    case A_QS_OUTPUT: desktop_action(a, D_SOUND); break;
    case A_NAV_BACK: qs_close(a); break;
    default: desktop_action(a, id); break;
    }
    a->dirty = true;
}

static void desktop_shade_slide(App *a, unsigned percent, bool done) {
    char request[256];
    if (a->qs.slider == QS_SLIDER_SEEK && desktop_media_allowed(a,A_QS_MEDIA_SEEK)) {
        if (done) {
            a->media_seek_ms = (uint32_t)((uint64_t)a->media.duration_ms * percent / 100u);
            desktop_media_control(a, A_QS_MEDIA_SEEK);
        }
        return;
    }
    if (a->qs.slider == QS_SLIDER_VOLUME && a->sound_available) {
        a->sound_volume = (int)percent;
        snprintf(request, sizeof(request), "volume %u", percent);
    } else if (a->qs.slider == QS_SLIDER_BRIGHTNESS && controls.drag_backlight[0]) {
        a->display_preview_percent = percent ? percent : 1;
        snprintf(request, sizeof(request), "brightness %u %s", a->display_preview_percent, controls.drag_backlight);
    } else return;
    if (done) controls_send(a, request);
    a->dirty = true;
}
#include "desktop_radios.h"
#endif
