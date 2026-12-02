/* SPDX-License-Identifier: MIT
 * Drive inputs through a virtual Wayland pointer on the test compositor.
 */
#define _POSIX_C_SOURCE 200809L
#include <linux/input-event-codes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <wayland-client.h>
#include "virtual-pointer-client.h"

static struct zwlr_virtual_pointer_manager_v1 *manager;

static void global(void *unused, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
    (void)unused;
    (void)version;
    if (strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0) {
        manager = wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
    }
}

static void removed(void *unused, struct wl_registry *registry, uint32_t name) {
    (void)unused;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener listener = {.global = global, .global_remove = removed};

int main(void) {
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) return 1;
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, NULL);
    if (wl_display_roundtrip(display) < 0 || !manager) return 1;
    struct zwlr_virtual_pointer_v1 *pointer =
        zwlr_virtual_pointer_manager_v1_create_virtual_pointer(manager, NULL);
    if (!pointer || wl_display_roundtrip(display) < 0) return 1;
    setvbuf(stdout, NULL, _IOLBF, 0);
    puts("ready");
    char line[128];
    while (fgets(line, sizeof(line), stdin)) {
        struct timespec time;
        clock_gettime(CLOCK_MONOTONIC, &time);
        uint32_t ms = (uint32_t)(time.tv_sec * 1000ULL + time.tv_nsec / 1000000);
        unsigned x, y, width, height;
        if (sscanf(line, "move %u %u %u %u", &x, &y, &width, &height) == 4 &&
            x < width && y < height) {
            zwlr_virtual_pointer_v1_motion_absolute(pointer, ms, x, y, width, height);
        } else if (strcmp(line, "press\n") == 0 || strcmp(line, "release\n") == 0) {
            uint32_t state = line[0] == 'p' ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED;
            zwlr_virtual_pointer_v1_button(pointer, ms, BTN_LEFT, state);
        } else {
            return 2;
        }
        zwlr_virtual_pointer_v1_frame(pointer);
        if (wl_display_roundtrip(display) < 0) return 1;
        puts("ok");
    }
    zwlr_virtual_pointer_v1_destroy(pointer);
    zwlr_virtual_pointer_manager_v1_destroy(manager);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}
