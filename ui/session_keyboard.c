/* SPDX-License-Identifier: MIT
 * Touch keyboard for a focused application in the dedicated Wayland session.
 */
#define _GNU_SOURCE
#include <gdk/gdkwayland.h>
#include <gtk/gtk.h>
#include <gtk-layer-shell.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "keyboard_rows.h"
#include "virtual-keyboard-client.h"

typedef struct {
    struct wl_display *display;
    struct zwp_virtual_keyboard_manager_v1 *manager;
    struct zwp_virtual_keyboard_v1 *input;
    struct xkb_keymap *keymap;
    GtkWidget *rows;
    gboolean shift, symbols, ukrainian;
} Keyboard;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
    (void)version;
    Keyboard *keyboard = data;
    if (!strcmp(interface, zwp_virtual_keyboard_manager_v1_interface.name))
        keyboard->manager = wl_registry_bind(registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
}
static void removed(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data; (void)registry; (void)name;
}
static const struct wl_registry_listener registry_listener = {.global = global, .global_remove = removed};

static gboolean configure_input(Keyboard *keyboard, GdkDisplay *display) {
    keyboard->display = gdk_wayland_display_get_wl_display(display);
    struct wl_registry *registry = wl_display_get_registry(keyboard->display);
    wl_registry_add_listener(registry, &registry_listener, keyboard);
    int status = wl_display_roundtrip(keyboard->display);
    wl_registry_destroy(registry);
    GdkSeat *seat = gdk_display_get_default_seat(display);
    if (status < 0 || !keyboard->manager || !seat) return FALSE;
    keyboard->input = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(
        keyboard->manager, gdk_wayland_seat_get_wl_seat(seat));
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context) return FALSE;
    const struct xkb_rule_names rules = {.rules="evdev", .model="pc105", .layout="us,ua", .options=""};
    keyboard->keymap = xkb_keymap_new_from_names(context, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!keyboard->keymap) return FALSE;
    char *text = xkb_keymap_get_as_string(keyboard->keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    if (!text) return FALSE;
    size_t size = strlen(text) + 1;
    int fd = memfd_create("mainline-keymap", MFD_CLOEXEC);
    gboolean ready = fd >= 0 && write(fd, text, size) == (ssize_t)size;
    free(text);
    if (ready) {
        zwp_virtual_keyboard_v1_keymap(keyboard->input, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, size);
        ready = wl_display_roundtrip(keyboard->display) >= 0;
    }
    if (fd >= 0) close(fd);
    return ready;
}

static void send_symbol(Keyboard *keyboard, xkb_keysym_t target) {
    struct xkb_keymap *map = keyboard->keymap;
    for (xkb_keycode_t code=xkb_keymap_min_keycode(map); code<=xkb_keymap_max_keycode(map); code++) {
        for (xkb_layout_index_t group=0; group<xkb_keymap_num_layouts_for_key(map,code); group++) {
            for (xkb_level_index_t level=0; level<xkb_keymap_num_levels_for_key(map,code,group); level++) {
                const xkb_keysym_t *syms;
                if (xkb_keymap_key_get_syms_by_level(map,code,group,level,&syms)!=1 || syms[0]!=target) continue;
                xkb_mod_mask_t modifiers = 0;
                if (level && !xkb_keymap_key_get_mods_for_level(map,code,group,level,&modifiers,1)) continue;
                uint32_t now = (uint32_t)(g_get_monotonic_time()/1000);
                zwp_virtual_keyboard_v1_modifiers(keyboard->input,modifiers,0,0,group);
                zwp_virtual_keyboard_v1_key(keyboard->input,now,code-8,WL_KEYBOARD_KEY_STATE_PRESSED);
                zwp_virtual_keyboard_v1_key(keyboard->input,now,code-8,WL_KEYBOARD_KEY_STATE_RELEASED);
                zwp_virtual_keyboard_v1_modifiers(keyboard->input,0,0,0,0);
                wl_display_flush(keyboard->display);
                return;
            }
        }
    }
}

static void build_rows(Keyboard *keyboard);
static void press(GtkButton *button, gpointer data) {
    Keyboard *keyboard = data;
    const char *label = gtk_button_get_label(button);
    if (!strcmp(label,"Shift") || !strcmp(label,"⇧")) keyboard->shift = !keyboard->shift;
    else if (!strcmp(label,"#+=") || !strcmp(label,"abc")) keyboard->symbols = !keyboard->symbols;
    else if (!strcmp(label,"EN") || !strcmp(label,"UK")) {
        keyboard->ukrainian = !keyboard->ukrainian;
        keyboard->symbols = FALSE;
    } else {
        xkb_keysym_t sym = !strcmp(label,"Space") ? XKB_KEY_space :
                           !strcmp(label,"Enter") ? XKB_KEY_Return :
                           !strcmp(label,"⌫") ? XKB_KEY_BackSpace : xkb_utf32_to_keysym(g_utf8_get_char(label));
        send_symbol(keyboard,sym);
        return;
    }
    build_rows(keyboard);
}
static GtkWidget *add_row(GtkWidget *rows) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);
    gtk_box_set_homogeneous(GTK_BOX(row),TRUE);
    gtk_box_pack_start(GTK_BOX(rows),row,TRUE,TRUE,0);
    return row;
}
static void add_key(GtkWidget *row, const char *label, Keyboard *keyboard) {
    GtkWidget *button = gtk_button_new_with_label(label);
    gtk_widget_set_can_focus(button,FALSE);
    gtk_box_pack_start(GTK_BOX(row),button,TRUE,TRUE,0);
    g_signal_connect(button,"clicked",G_CALLBACK(press),keyboard);
}
static void build_rows(Keyboard *keyboard) {
    GList *children = gtk_container_get_children(GTK_CONTAINER(keyboard->rows));
    for (GList *item=children; item; item=item->next) gtk_widget_destroy(item->data);
    g_list_free(children);
    const char *rows[4];
    keyboard_layout_rows(rows,keyboard->symbols,keyboard->ukrainian,true);
    for (unsigned int i=0; i<G_N_ELEMENTS(rows); i++) {
        GtkWidget *row = add_row(keyboard->rows);
        for (const char *cp=rows[i]; *cp; cp=g_utf8_next_char(cp)) {
            gunichar symbol = g_utf8_get_char(cp);
            char label[8] = {0};
            g_unichar_to_utf8(keyboard->shift ? g_unichar_toupper(symbol) : symbol,label);
            add_key(row,label,keyboard);
        }
    }
    GtkWidget *bottom = add_row(keyboard->rows);
    add_key(bottom,keyboard->shift ? "⇧" : "Shift",keyboard);
    add_key(bottom,keyboard->ukrainian ? "UK" : "EN",keyboard);
    add_key(bottom,keyboard->symbols ? "abc" : "#+=",keyboard);
    add_key(bottom,"Space",keyboard);
    add_key(bottom,"⌫",keyboard);
    add_key(bottom,"Enter",keyboard);
    gtk_widget_show_all(keyboard->rows);
}

int main(int argc, char **argv) {
    gdk_set_allowed_backends("wayland");
    if (!gtk_init_check(&argc,&argv) || !gtk_layer_is_supported()) return 1;
    GdkDisplay *display = gdk_display_get_default();
    Keyboard keyboard = {0};
    if (!configure_input(&keyboard,display)) {
        fputs("Mainline Shell keyboard requires the Wayland virtual-keyboard protocol and an XKB keymap.\n",stderr);
        return 1;
    }
    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(window,"mainline-keyboard");
    gtk_layer_init_for_window(GTK_WINDOW(window));
    gtk_layer_set_namespace(GTK_WINDOW(window),"mainline-keyboard");
    gtk_layer_set_layer(GTK_WINDOW(window),GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(window),GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    gtk_layer_set_anchor(GTK_WINDOW(window),GTK_LAYER_SHELL_EDGE_BOTTOM,TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(window),GTK_LAYER_SHELL_EDGE_LEFT,TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(window),GTK_LAYER_SHELL_EDGE_RIGHT,TRUE);
    gtk_layer_set_margin(GTK_WINDOW(window),GTK_LAYER_SHELL_EDGE_BOTTOM,24);
    gtk_layer_auto_exclusive_zone_enable(GTK_WINDOW(window));
    keyboard.rows = gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
    gtk_container_set_border_width(GTK_CONTAINER(keyboard.rows),3);
    GdkMonitor *monitor = gdk_display_get_primary_monitor(display);
    if (!monitor) monitor = gdk_display_get_monitor(display,0);
    GdkRectangle geometry = {0,0,360,720};
    if (monitor) gdk_monitor_get_geometry(monitor,&geometry);
    gtk_widget_set_size_request(keyboard.rows,-1,CLAMP(geometry.height/4,120,240));
    gtk_container_add(GTK_CONTAINER(window),keyboard.rows);
    GtkCssProvider *style = gtk_css_provider_new();
    gtk_css_provider_load_from_data(style,
        "#mainline-keyboard { background: @theme_bg_color; } "
        "#mainline-keyboard button { padding: 1px; min-width: 0; min-height: 0; border-radius: 6px; }",-1,NULL);
    gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(window), GTK_STYLE_PROVIDER(style),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(style);
    build_rows(&keyboard);
    g_signal_connect(window,"destroy",G_CALLBACK(gtk_main_quit),NULL);
    gtk_widget_show_all(window);
    gtk_main();
    zwp_virtual_keyboard_v1_destroy(keyboard.input);
    zwp_virtual_keyboard_manager_v1_destroy(keyboard.manager);
    xkb_keymap_unref(keyboard.keymap);
    return 0;
}
