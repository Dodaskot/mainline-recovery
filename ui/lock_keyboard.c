/* SPDX-License-Identifier: MIT
 * Gtklock v4/v5 module. Keys edit the authenticated locker's own GtkEntry.
 */
#include <gtk/gtk.h>
#include "keyboard_rows.h"
#include "lock_labels.h"

G_MODULE_EXPORT guint module_major_version = GTKLOCK_ABI_MAJOR;
G_MODULE_EXPORT guint module_minor_version = 0;

typedef struct {
    GtkEditable *entry;
    GtkWidget *rows;
    const struct LockLabels *labels;
    gboolean shift, symbols, ukrainian;
} LockKeyboard;

static const struct LockLabels *current_labels(void) {
    guint64 index;
    const char *selected = g_getenv("MAINLINE_SHELL_LOCK_LANGUAGE");
    if (selected && g_ascii_string_to_unsigned(selected, 10, 0, G_N_ELEMENTS(lock_labels)-1, &index, NULL))
        return &lock_labels[index];
    for (const gchar *const *name = g_get_language_names(); *name; name++) {
        if (!strcmp(*name, "C") || !strcmp(*name, "POSIX")) break;
        for (size_t i = 0; i < G_N_ELEMENTS(lock_labels); i++)
            if (!strcmp(*name, lock_labels[i].code)) return &lock_labels[i];
    }
    return &lock_labels[0];
}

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
    if (!strcmp(key, "⇧") || !strcmp(key, "⇪")) keyboard->shift = !keyboard->shift;
    else if (!strcmp(key, "#+=") || !strcmp(key, "abc")) keyboard->symbols = !keyboard->symbols;
    else if (!strcmp(key, "УКР") || !strcmp(key, "EN")) {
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
            gtk_editable_insert_text(keyboard->entry, !strcmp(key, keyboard->labels->space) ? " " : key, -1, &pos);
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
    if (!strcmp(key, "⇧") || !strcmp(key, "⇪"))
        atk_object_set_name(gtk_widget_get_accessible(button), keyboard->labels->shift);
    else if (!strcmp(key, "⌫"))
        atk_object_set_name(gtk_widget_get_accessible(button), keyboard->labels->backspace);
    else if (!strcmp(key, "УКР") || !strcmp(key, "EN"))
        atk_object_set_name(gtk_widget_get_accessible(button), keyboard->ukrainian ? "English" : "Українська");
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
    add_key(actions, keyboard->shift ? "⇪" : "⇧", keyboard);
    add_key(actions, keyboard->ukrainian ? "УКР" : "EN", keyboard);
    add_key(actions, keyboard->symbols ? "abc" : "#+=", keyboard);
    add_key(actions, keyboard->labels->space, keyboard);
    add_key(actions, "⌫", keyboard);
    gtk_widget_show_all(keyboard->rows);
}

static void toggle_keys(GtkToggleButton *toggle, gpointer data) {
    gtk_revealer_set_reveal_child(GTK_REVEALER(data), gtk_toggle_button_get_active(toggle));
}

/* Each output has its own GtkWindow. Respond to configure/rotation without
 * forcing a minimum size on the session-lock surface. */
static gboolean apply_layout(gpointer data) {
    GtkWidget *box = data;
    GtkWidget *window = gtk_widget_get_toplevel(box);
    int width = gtk_widget_get_allocated_width(window), height = gtk_widget_get_allocated_height(window);
    gboolean compact = height <= 600 && width > height;
    int margin = MAX(12, (width - 820) / 2);
    g_object_set_data(G_OBJECT(box), "layout-pending", NULL);
    if (gtk_widget_get_margin_start(box) != margin) {
        gtk_widget_set_margin_start(box, margin);
        gtk_widget_set_margin_end(box, margin);
    }
    GtkStyleContext *style = gtk_widget_get_style_context(box);
    if (gtk_style_context_has_class(style, "compact-lock") == compact) return G_SOURCE_REMOVE;
    if (compact) gtk_style_context_add_class(style, "compact-lock");
    else gtk_style_context_remove_class(style, "compact-lock");
    gtk_orientable_set_orientation(GTK_ORIENTABLE(box), compact ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_margin_top(box, compact ? 4 : 12);
    gtk_widget_set_margin_bottom(box, compact ? 4 : 12);
    GtkWidget *date = named_child(box, "date-label");
    if (GTK_IS_LABEL(date)) {
        gtk_label_set_max_width_chars(GTK_LABEL(date), compact ? 17 : -1);
        gtk_label_set_line_wrap(GTK_LABEL(date), compact);
        gtk_label_set_lines(GTK_LABEL(date), compact ? 2 : -1);
        gtk_label_set_justify(GTK_LABEL(date), GTK_JUSTIFY_CENTER);
        gtk_label_set_ellipsize(GTK_LABEL(date), compact ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE);
    }
    return G_SOURCE_REMOVE;
}

static void adjust_layout(GtkWidget *window, GtkAllocation *size, gpointer data) {
    (void)window;
    (void)size;
    GtkWidget *box = data;
    if (!g_object_get_data(G_OBJECT(box), "layout-pending")) {
        g_object_set_data(G_OBJECT(box), "layout-pending", GINT_TO_POINTER(1));
        g_idle_add_full(G_PRIORITY_HIGH_IDLE, apply_layout, g_object_ref(box), g_object_unref);
    }
}

static void show_message(GtkLabel *label, GParamSpec *property, gpointer unused) {
    (void)property;
    (void)unused;
    gtk_widget_set_visible(GTK_WIDGET(label), *gtk_label_get_text(label) != '\0');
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
        keyboard->labels = current_labels();
        GtkWidget *label = named_child(grid, "input-label");
        GtkWidget *unlock = named_child(grid, "unlock-button");
        if (GTK_IS_LABEL(label)) gtk_label_set_text(GTK_LABEL(label), keyboard->labels->password);
        if (GTK_IS_BUTTON(unlock)) gtk_button_set_label(GTK_BUTTON(unlock), keyboard->labels->unlock);
        /* gtklock updates these labels in place for errors and Caps Lock. */
        for (int row = 3; row <= 4; row++) {
            GtkWidget *message = gtk_grid_get_child_at(GTK_GRID(grid), 0, row);
            if (!GTK_IS_LABEL(message)) continue;
            gtk_widget_set_no_show_all(message, TRUE);
            show_message(GTK_LABEL(message), NULL, NULL);
            g_signal_connect(message, "notify::label", G_CALLBACK(show_message), NULL);
        }
        GtkWidget *box = named_child(item->data, "lock-content");
        if (GTK_IS_BOX(box)) g_signal_connect_object(item->data, "size-allocate", G_CALLBACK(adjust_layout), box, 0);
        g_object_set_data_full(G_OBJECT(entry), "mainline-keys", keyboard, g_free);
        GtkWidget *toggle = gtk_toggle_button_new_with_label(keyboard->labels->keyboard);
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
