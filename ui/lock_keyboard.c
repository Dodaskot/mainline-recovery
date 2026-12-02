/* SPDX-License-Identifier: MIT
 * Gtklock v4/v5 module. Keys edit the authenticated locker's own GtkEntry.
 */
#include <gtk/gtk.h>
#include "keyboard_rows.h"

G_MODULE_EXPORT guint module_major_version = GTKLOCK_ABI_MAJOR;
G_MODULE_EXPORT guint module_minor_version = 0;

typedef struct {
    GtkEditable *entry;
    GtkWidget *rows;
    gboolean shift, symbols, ukrainian;
} LockKeyboard;

static GtkWidget *named_child(GtkWidget *widget, const char *name) {
    if (g_strcmp0(gtk_widget_get_name(widget), name) == 0) return widget;
    if (!GTK_IS_CONTAINER(widget)) return NULL;
    GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
    GtkWidget *found = NULL;
    for (GList *item = children; item && !found; item = item->next)
        found = named_child(GTK_WIDGET(item->data), name);
    g_list_free(children);
    return found;
}

static void build_rows(LockKeyboard *keyboard);

static void press_key(GtkButton *button, gpointer data) {
    LockKeyboard *keyboard = data;
    const char *key = gtk_button_get_label(button);
    if (!gtk_editable_get_editable(keyboard->entry)) return;
    if (!strcmp(key, "Shift") || !strcmp(key, "⇧")) keyboard->shift = !keyboard->shift;
    else if (!strcmp(key, "#+=") || !strcmp(key, "abc")) keyboard->symbols = !keyboard->symbols;
    else if (!strcmp(key, "UK") || !strcmp(key, "EN")) {
        keyboard->ukrainian = !keyboard->ukrainian;
        keyboard->symbols = FALSE;
    } else {
        gint start, end;
        gboolean selected = gtk_editable_get_selection_bounds(keyboard->entry, &start, &end);
        if (selected) gtk_editable_delete_text(keyboard->entry, start, end);
        gint pos = gtk_editable_get_position(keyboard->entry);
        if (!strcmp(key, "⌫")) {
            if (!selected && pos > 0) gtk_editable_delete_text(keyboard->entry, pos - 1, pos);
        } else {
            gtk_editable_insert_text(keyboard->entry, !strcmp(key, "Space") ? " " : key, -1, &pos);
            gtk_editable_set_position(keyboard->entry, pos);
        }
        gtk_entry_grab_focus_without_selecting(GTK_ENTRY(keyboard->entry));
        return;
    }
    build_rows(keyboard);
}

static GtkWidget *add_row(GtkWidget *rows) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
    gtk_box_pack_start(GTK_BOX(rows), row, FALSE, FALSE, 0);
    return row;
}

static void add_key(GtkWidget *row, const char *key, LockKeyboard *keyboard) {
    GtkWidget *button = gtk_button_new_with_label(key);
    gtk_widget_set_can_focus(button, FALSE);
    gtk_box_pack_start(GTK_BOX(row), button, TRUE, TRUE, 0);
    g_signal_connect(button, "clicked", G_CALLBACK(press_key), keyboard);
}

static void build_rows(LockKeyboard *keyboard) {
    GList *children = gtk_container_get_children(GTK_CONTAINER(keyboard->rows));
    for (GList *item = children; item; item = item->next) gtk_widget_destroy(item->data);
    g_list_free(children);
    const char *rows[4];
    keyboard_layout_rows(rows, keyboard->symbols, keyboard->ukrainian, true);
    for (size_t i = 0; i < G_N_ELEMENTS(rows); i++) {
        GtkWidget *row = add_row(keyboard->rows);
        for (const char *cp = rows[i]; *cp; cp = g_utf8_next_char(cp)) {
            gunichar value = g_utf8_get_char(cp);
            if (keyboard->shift) value = g_unichar_toupper(value);
            char label[8] = {0};
            g_unichar_to_utf8(value, label);
            add_key(row, label, keyboard);
        }
    }
    GtkWidget *actions = add_row(keyboard->rows);
    add_key(actions, keyboard->shift ? "⇧" : "Shift", keyboard);
    add_key(actions, keyboard->ukrainian ? "UK" : "EN", keyboard);
    add_key(actions, keyboard->symbols ? "abc" : "#+=", keyboard);
    add_key(actions, "Space", keyboard);
    add_key(actions, "⌫", keyboard);
    gtk_widget_show_all(keyboard->rows);
}

static void toggle_keys(GtkToggleButton *toggle, gpointer data) {
    gtk_revealer_set_reveal_child(GTK_REVEALER(data), gtk_toggle_button_get_active(toggle));
}

/* The module interface passes two opaque handles. Use public GTK widgets
 * from our supplied layout to avoid coupling to gtklock's private structs. */
G_MODULE_EXPORT void on_window_create(gpointer locker, gpointer window_context) {
    (void)locker;
    (void)window_context;
    GList *windows = gtk_window_list_toplevels();
    for (GList *item = windows; item; item = item->next) {
        GtkWidget *entry = named_child(item->data, "input-field");
        if (!GTK_IS_ENTRY(entry) || g_object_get_data(G_OBJECT(entry), "mainline-keys")) continue;
        GtkWidget *grid = gtk_widget_get_parent(entry);
        if (!GTK_IS_GRID(grid)) continue;
        LockKeyboard *keyboard = g_new0(LockKeyboard, 1);
        keyboard->entry = GTK_EDITABLE(entry);
        g_object_set_data_full(G_OBJECT(entry), "mainline-keys", keyboard, g_free);
        GtkWidget *toggle = gtk_toggle_button_new_with_label("Keyboard");
        gtk_widget_set_name(toggle, "keyboard-toggle");
        gtk_widget_set_can_focus(toggle, FALSE);
        gtk_grid_attach(GTK_GRID(grid), toggle, 0, 6, 1, 1);
        GtkWidget *revealer = gtk_revealer_new();
        gtk_revealer_set_transition_type(GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_NONE);
        gtk_grid_attach(GTK_GRID(grid), revealer, 0, 7, 1, 1);
        keyboard->rows = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_name(keyboard->rows, "lock-keys");
        gtk_container_add(GTK_CONTAINER(revealer), keyboard->rows);
        build_rows(keyboard);
        g_signal_connect(toggle, "toggled", G_CALLBACK(toggle_keys), revealer);
    }
    g_list_free(windows);
}
