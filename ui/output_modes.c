// SPDX-License-Identifier: MIT
// Read the first atomic output-management snapshot without creating a configuration.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-client.h>
#include "output-management-client.h"

struct mode {
    int width, height, refresh;
    bool preferred, finished;
    struct mode *next;
};

struct head {
    char *name;
    bool finished;
    struct mode *modes;
    struct head *next;
};

struct snapshot {
    struct zwlr_output_manager_v1 *manager;
    struct head *heads;
    bool done, finished;
};

static void mode_size(void *data, struct zwlr_output_mode_v1 *proxy, int32_t w, int32_t h) {
    (void)proxy;
    struct mode *mode = data;
    mode->width = w;
    mode->height = h;
}

static void mode_refresh(void *data, struct zwlr_output_mode_v1 *proxy, int32_t refresh) {
    (void)proxy;
    ((struct mode *)data)->refresh = refresh;
}

static void mode_preferred(void *data, struct zwlr_output_mode_v1 *proxy) {
    (void)proxy;
    ((struct mode *)data)->preferred = true;
}

static void mode_finished(void *data, struct zwlr_output_mode_v1 *proxy) {
    (void)proxy;
    ((struct mode *)data)->finished = true;
}

static const struct zwlr_output_mode_v1_listener mode_listener = {
    .size = mode_size, .refresh = mode_refresh, .preferred = mode_preferred, .finished = mode_finished
};

// The remaining head properties (position, scale, transform, etc.) do not
// describe modes. The generic dispatcher lets this client ignore those events.
static int head_event(const void *impl, void *target, uint32_t opcode,
                      const struct wl_message *event, union wl_argument *args) {
    (void)impl;
    (void)opcode;
    struct head *head = wl_proxy_get_user_data(target);
    if (!strcmp(event->name, "name")) {
        free(head->name);
        head->name = strdup(args[0].s);
        if (!head->name) exit(EXIT_FAILURE);
    } else if (!strcmp(event->name, "mode")) {
        struct mode *mode = calloc(1, sizeof(*mode));
        if (!mode) exit(EXIT_FAILURE);
        mode->next = head->modes;
        head->modes = mode;
        zwlr_output_mode_v1_add_listener((struct zwlr_output_mode_v1 *)args[0].o, &mode_listener, mode);
    } else if (!strcmp(event->name, "finished")) {
        head->finished = true;
    }
    return 0;
}

static void add_head(void *data, struct zwlr_output_manager_v1 *manager, struct zwlr_output_head_v1 *proxy) {
    (void)manager;
    struct snapshot *snapshot = data;
    struct head *head = calloc(1, sizeof(*head));
    if (!head) exit(EXIT_FAILURE);
    head->next = snapshot->heads;
    snapshot->heads = head;
    wl_proxy_add_dispatcher((struct wl_proxy *)proxy, head_event, NULL, head);
}

static void snapshot_done(void *data, struct zwlr_output_manager_v1 *manager, uint32_t serial) {
    (void)manager;
    (void)serial;
    ((struct snapshot *)data)->done = true;
}

static void manager_finished(void *data, struct zwlr_output_manager_v1 *manager) {
    (void)manager;
    ((struct snapshot *)data)->finished = true;
}

static const struct zwlr_output_manager_v1_listener manager_listener = {
    .head = add_head, .done = snapshot_done, .finished = manager_finished
};

static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    (void)version;
    struct snapshot *snapshot = data;
    if (!snapshot->manager && !strcmp(interface, zwlr_output_manager_v1_interface.name)) {
        snapshot->manager = wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface, 1);
        zwlr_output_manager_v1_add_listener(snapshot->manager, &manager_listener, snapshot);
    }
}

static void global_removed(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

int main(void) {
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) return 1;
    struct snapshot snapshot = {0};
    struct wl_registry *registry = wl_display_get_registry(display);
    const struct wl_registry_listener listener = {.global = global, .global_remove = global_removed};
    wl_registry_add_listener(registry, &listener, &snapshot);
    if (wl_display_roundtrip(display) < 0 || !snapshot.manager) return 1;
    while (!snapshot.done && !snapshot.finished)
        if (wl_display_dispatch(display) < 0) return 1;
    if (snapshot.finished) return 1;
    for (struct head *head = snapshot.heads; head; head = head->next) {
        if (head->finished || !head->name || strpbrk(head->name, "\t\r\n")) continue;
        for (struct mode *mode = head->modes; mode; mode = mode->next) {
            if (mode->preferred && !mode->finished && mode->width > 0 && mode->height > 0) {
                printf("%s\t%d\t%d\t%d\n", head->name, mode->width, mode->height, mode->refresh);
                break;
            }
        }
    }
    wl_display_disconnect(display);
    return 0;
}
