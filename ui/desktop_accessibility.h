/* SPDX-License-Identifier: MIT
 * Native ATK widgets for the shell's canvas. The standard AT-SPI bridge owns
 * the D-Bus protocol, cache and registry connection.
 */
#include <atk/atk.h>
#include <atk-bridge.h>

typedef struct {
    AtkObject parent;
    GPtrArray *children;
    int index, action;
    bool enabled, focused, checked;
    gchar *identity;
} MainlineAccessible;
typedef AtkObjectClass MainlineAccessibleClass;
typedef MainlineAccessible MainlineButton;
typedef MainlineAccessibleClass MainlineButtonClass;
typedef MainlineButton MainlineEntry;
typedef MainlineButtonClass MainlineEntryClass;

static App *accessible_app;
static AtkObject *accessible_root, *accessible_page;
static bool accessible_running;
static void component_interface(AtkComponentIface *iface);
static void action_interface(AtkActionIface *iface);
static void text_interface(AtkTextIface *iface);
static void editable_interface(AtkEditableTextIface *iface);

G_DEFINE_TYPE_WITH_CODE(MainlineAccessible, mainline_accessible, ATK_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(ATK_TYPE_COMPONENT, component_interface))
G_DEFINE_TYPE_WITH_CODE(MainlineButton, mainline_button, mainline_accessible_get_type(),
    G_IMPLEMENT_INTERFACE(ATK_TYPE_ACTION, action_interface))
G_DEFINE_TYPE_WITH_CODE(MainlineEntry, mainline_entry, mainline_button_get_type(),
    G_IMPLEMENT_INTERFACE(ATK_TYPE_TEXT, text_interface)
    G_IMPLEMENT_INTERFACE(ATK_TYPE_EDITABLE_TEXT, editable_interface))

static bool accessible_protected(const App *a)
{
    return a->locked || a->screen == LOCKSCREEN || a->bt.pairing_kind ||
        (a->screen == FILE_PROMPT && a->fs_prompt_kind != A_FS_SAVE_AS);
}

static const DesktopNotice *accessible_notice_row(const App *a, int action)
{
    if (a->screen != HOME || desktop_state.view != 4 || action < NOTICE_ROW || action >= NOTICE_ROW + notices.count)
        return NULL;
    return &notices.rows[action - NOTICE_ROW];
}

static void accessible_notice_description(AtkObject *object, const DesktopNotice *row)
{
    char details[sizeof(row->app) + sizeof(row->summary) + sizeof(row->body) + sizeof(row->time)];
    g_snprintf(details, sizeof(details), "%s\n%s\n%s\n%s", row->app, row->time, row->summary, row->body);
    if (g_strcmp0(atk_object_get_description(object), details)) atk_object_set_description(object, details);
}

static const char *accessible_label(App *a, int i)
{
    if (a->accessible_labels[i][0]) return a->accessible_labels[i];
    int id = a->buttons[i].action;
    switch (id) {
    case A_BT_TOGGLE: return tr("Bluetooth");
    case A_WEB_MENU: return tr("Browser menu");
    case A_WEB_HISTORY: return tr("Back");
    case A_WEB_PAGE_BACK: return tr("Back");
    case A_BACK: case A_NAV_BACK: return tr("Back");
    case A_NAV_HOME: return tr("Home");
    case A_NAV_TERMINAL: return tr("Running applications");
    case A_FS_CARET: return tr("Text");
    case A_KB_BACKSPACE: return tr("Backspace");
    case A_KB_SPACE: return tr("Space");
    case A_KB_ENTER: return tr("Enter");
    }
    const DesktopNotice *row = accessible_notice_row(a, id);
    if (row) return row->summary[0] ? row->summary : row->app;
    if (a->screen == WIFI && id >= A_WIFI_NET && id < A_WIFI_NET + (int)a->wifi_count)
        return a->wifi_nets[id - A_WIFI_NET].ssid;
    if (a->screen == BT_PAGE && id >= A_BT_DEVICE && id < A_BT_DEVICE + (int)a->bt.count)
        return a->bt.devices[id - A_BT_DEVICE].name;
    if (a->screen == WEB_BROWSER && id >= A_WEB_FILE && id < A_WEB_FILE + a->web_file_count) return a->web_files[id-A_WEB_FILE].name;
    if (a->screen == FILE_VOLUMES && id >= A_FS_VOLUME_ITEM && id < A_FS_VOLUME_ITEM + a->volume_count) {
        FileVolume *v = &a->volumes[id - A_FS_VOLUME_ITEM];
        return v->label[0] ? v->label : v->id;
    }
    if (id >= A_FS_ENTRY && id < A_FS_ENTRY + a->file_count) return a->files[id-A_FS_ENTRY].name;
    return NULL;
}

static const char *accessible_identity(const App *a, int id, char *key, size_t size)
{
    if (a->screen == HOME && desktop_state.view == 4) {
        const DesktopNotice *row = accessible_notice_row(a, id);
        if (id == NOTICE_REMOVE || (id >= NOTICE_INVOKE && id < NOTICE_INVOKE + NOTICE_ACTION_COUNT)) row = notice_detail();
        if (row) {
            g_snprintf(key, size, "%u/%u", row->id, row->revision);
            return key;
        }
    }
    if (a->screen == WIFI && id >= A_WIFI_NET && id < A_WIFI_NET + (int)a->wifi_count)
        return a->wifi_nets[id - A_WIFI_NET].target;
    if (a->screen == BT_PAGE) {
        int selected = -1;
        if (id >= A_BT_DEVICE && id < A_BT_DEVICE + (int)a->bt.count)
            selected = id - A_BT_DEVICE;
        else if (id >= A_BT_DISCONNECT && id < A_BT_DISCONNECT + (int)a->bt.count)
            selected = id - A_BT_DISCONNECT;
        else if (a->mu.device_sheet && (id == A_BT_CONNECT || id == A_BT_FORGET))
            selected = a->mu.device_index;
        if (selected >= 0 && selected < (int)a->bt.count) {
            g_snprintf(key, size, "%s/%s", desktop_radios.bt_adapter, a->bt.devices[selected].address);
            return key;
        }
    }
    if (id >= D_APP && id < D_APP + desktop_state.count) return desktop_state.apps[id-D_APP].id;
    return "";
}

static gboolean accessible_current(MainlineAccessible *node)
{
    App *a = accessible_app;
    int i = node->index;
    if (!a || accessible_protected(a) || !atk_object_get_parent(ATK_OBJECT(node)) ||
        i < 0 || i >= a->button_count || a->buttons[i].action != node->action) return FALSE;
    char key[160];
    const char *label = accessible_label(a, i);
    return label && !g_strcmp0(label, atk_object_get_name(ATK_OBJECT(node))) &&
           !g_strcmp0(node->identity, accessible_identity(a, node->action, key, sizeof(key)));
}

static int accessible_count(AtkObject *object) { return (int)((MainlineAccessible *)object)->children->len; }

static AtkObject *accessible_child(AtkObject *object, int index)
{
    GPtrArray *children = ((MainlineAccessible *)object)->children;
    return index >= 0 && (unsigned)index < children->len ? g_object_ref(children->pdata[index]) : NULL;
}

static int accessible_index(AtkObject *object)
{
    AtkObject *parent = atk_object_get_parent(object);
    if (!parent || !G_TYPE_CHECK_INSTANCE_TYPE(parent, mainline_accessible_get_type())) return -1;
    GPtrArray *children = ((MainlineAccessible *)parent)->children;
    for (unsigned i = 0; i < children->len; i++) if (children->pdata[i] == object) return (int)i;
    return -1;
}

static AtkStateSet *accessible_states(AtkObject *object)
{
    MainlineAccessible *node = (MainlineAccessible *)object;
    AtkStateSet *states = atk_state_set_new();
    if (object != accessible_root && !atk_object_get_parent(object)) {
        atk_state_set_add_state(states, ATK_STATE_DEFUNCT);
        return states;
    }
    atk_state_set_add_state(states, ATK_STATE_VISIBLE);
    atk_state_set_add_state(states, ATK_STATE_SHOWING);
    AtkRole role = atk_object_get_role(object);
    if (role == ATK_ROLE_RADIO_BUTTON || role == ATK_ROLE_TOGGLE_BUTTON) {
        atk_state_set_add_state(states, ATK_STATE_CHECKABLE);
        if (node->checked) atk_state_set_add_state(states, ATK_STATE_CHECKED);
    }
    if (node->enabled) {
        atk_state_set_add_state(states, ATK_STATE_ENABLED);
        atk_state_set_add_state(states, ATK_STATE_SENSITIVE);
    }
    if (node->index >= 0) atk_state_set_add_state(states, ATK_STATE_FOCUSABLE);
    if (node->focused) atk_state_set_add_state(states, ATK_STATE_FOCUSED);
    if (atk_object_get_role(object) == ATK_ROLE_ENTRY) {
        atk_state_set_add_state(states, ATK_STATE_EDITABLE);
        atk_state_set_add_state(states, ATK_STATE_SINGLE_LINE);
    }
    return states;
}

static void accessible_finalize(GObject *object)
{
    MainlineAccessible *node = (MainlineAccessible *)object;
    g_clear_pointer(&node->children, g_ptr_array_unref);
    g_free(node->identity);
    G_OBJECT_CLASS(mainline_accessible_parent_class)->finalize(object);
}

static void mainline_accessible_init(MainlineAccessible *node)
{
    node->children = g_ptr_array_new_with_free_func(g_object_unref);
    node->index = -1;
    node->enabled = true;
}

static void mainline_accessible_class_init(MainlineAccessibleClass *klass)
{
    G_OBJECT_CLASS(klass)->finalize = accessible_finalize;
    klass->get_n_children = accessible_count;
    klass->ref_child = accessible_child;
    klass->get_index_in_parent = accessible_index;
    klass->ref_state_set = accessible_states;
}

static void mainline_button_init(MainlineButton *node) { (void)node; }
static void mainline_button_class_init(MainlineButtonClass *klass) { (void)klass; }
static void mainline_entry_init(MainlineEntry *node) { (void)node; }
static void mainline_entry_class_init(MainlineEntryClass *klass) { (void)klass; }

static gboolean accessible_focus(AtkComponent *component)
{
    MainlineAccessible *node = (MainlineAccessible *)component;
    if (!accessible_current(node) || !accessible_app->buttons[node->index].enabled) return FALSE;
    accessible_app->focus = node->index;
    accessible_app->dirty = true;
    return TRUE;
}

static void accessible_extents(AtkComponent *component, gint *x, gint *y, gint *width, gint *height, AtkCoordType coord)
{
    MainlineAccessible *node = (MainlineAccessible *)component;
    Rect r = {0, 0, CW, CH};
    if (node->index >= 0 && accessible_current(node)) r = accessible_app->buttons[node->index].r;
    int w = shell_wl.vw, h = shell_wl.vh;
    Rect box = {shell_wl.vx + r.x * w / CW, shell_wl.vy + r.y * h / CH, r.w * w / CW, r.h * h / CH};
    if (shell_wl.layout.count) {
        box = (Rect){0, 0, shell_wl.width, shell_wl.height};
        if (node->index >= 0 && !layout_control(&shell_wl.layout, r, &box)) box = (Rect){0};
    }
    if (x) *x = box.x;
    if (y) *y = box.y;
    if (width) *width = box.w;
    if (height) *height = box.h;
    if (coord == ATK_XY_SCREEN && !shell_wl.layer_surface) {
        /* xdg-shell does not disclose global coordinates. */
        if (x) *x = G_MININT;
        if (y) *y = G_MININT;
    }
}

static void component_interface(AtkComponentIface *iface)
{
    iface->grab_focus = accessible_focus;
    iface->get_extents = accessible_extents;
}

static gint accessible_actions(AtkAction *action)
{
    MainlineAccessible *node = (MainlineAccessible *)action;
    return accessible_current(node) && !accessible_app->buttons[node->index].hold_ms ? 1 : 0;
}

static const gchar *accessible_action_name(AtkAction *action, gint index)
{
    return index == 0 && accessible_actions(action) ? "activate" : NULL;
}

static gboolean accessible_activate(AtkAction *action, gint index)
{
    MainlineAccessible *node = (MainlineAccessible *)action;
    if (index != 0 || !accessible_actions(action) || !accessible_app->buttons[node->index].enabled) return FALSE;
    accessible_app->focus = node->index;
    tap_action(accessible_app, node->action);
    accessible_app->dirty = true;
    return TRUE;
}

static void action_interface(AtkActionIface *iface)
{
    iface->do_action = accessible_activate;
    iface->get_n_actions = accessible_actions;
    iface->get_name = accessible_action_name;
    iface->get_localized_name = accessible_action_name;
}

/* This interface is implemented exclusively by the launcher query. */
static const char *entry_contents(gpointer object)
{
    MainlineAccessible *node = object;
    return node->action == D_SEARCH && desktop_apps_visible(accessible_app) && accessible_current(node) ? desktop_state.query : "";
}

static gchar *entry_range(AtkText *object, gint start, gint end)
{
    const char *s = entry_contents(object);
    gint count = (gint)g_utf8_strlen(s, -1);
    start = CLAMP(start, 0, count);
    end = end < 0 ? count : CLAMP(end, start, count);
    return g_utf8_substring(s, start, end);
}
static gint entry_length(AtkText *object) { return (gint)g_utf8_strlen(entry_contents(object), -1); }
static gunichar entry_character(AtkText *object, gint offset)
{
    return offset >= 0 && offset < entry_length(object) ?
        g_utf8_get_char(g_utf8_offset_to_pointer(entry_contents(object), offset)) : 0;
}
static void text_interface(AtkTextIface *iface)
{
    iface->get_text = entry_range;
    iface->get_character_count = entry_length;
    iface->get_character_at_offset = entry_character;
    iface->get_caret_offset = entry_length;
}
static void entry_replace(AtkEditableText *object, const gchar *value)
{
    MainlineAccessible *node = (MainlineAccessible *)object;
    if (!value || !accessible_current(node) || !desktop_apps_visible(accessible_app)) return;
    size_t len = strnlen(value, sizeof(desktop_state.query));
    if (len >= sizeof(desktop_state.query) || !g_utf8_validate(value, (gssize)len, NULL)) return;
    for (const char *p = value; *p; p = g_utf8_next_char(p)) if (g_unichar_iscntrl(g_utf8_get_char(p))) return;
    if (!strcmp(desktop_state.query, value)) return;
    memcpy(desktop_state.query, value, len + 1);
    desktop_request_catalog(accessible_app, 0, 120);
}
static void editable_interface(AtkEditableTextIface *iface) { iface->set_text_contents = entry_replace; }

static AtkObject *bridge_root(void) { return accessible_root; }
static const gchar *bridge_toolkit(void) { return "Mainline Shell"; }
static const gchar *bridge_version(void) { return "1"; }

static AtkObject *accessible_object(GType type, AtkRole role, const char *label)
{
    AtkObject *object = g_object_new(type, NULL);
    atk_object_initialize(object, NULL);
    atk_object_set_role(object, role);
    atk_object_set_name(object, label);
    return object;
}

static void accessible_add(AtkObject *parent, AtkObject *child)
{
    GPtrArray *children = ((MainlineAccessible *)parent)->children;
    g_ptr_array_add(children, child);
    atk_object_set_parent(child, parent);
    g_signal_emit_by_name(parent, "children-changed::add", (guint)(children->len-1), child);
}

static void accessible_trim(AtkObject *parent, unsigned len)
{
    GPtrArray *children = ((MainlineAccessible *)parent)->children;
    while (children->len > len) {
        unsigned i = children->len-1;
        AtkObject *child = children->pdata[i];
        g_signal_emit_by_name(parent, "children-changed::remove", i, child);
        atk_object_set_parent(child, NULL);
        atk_object_notify_state_change(child, ATK_STATE_DEFUNCT, TRUE);
        g_ptr_array_remove_index(children, i);
    }
}

static void accessible_sync(App *a)
{
    if (!accessible_running) return;
    bool protected = accessible_protected(a);
    const char *page = protected ? "Protected input" : a->qs.visible ? "Quick settings" :
        a->screen == FILE_PROMPT && a->fs_prompt_kind == A_FS_SAVE_AS ? "Save as" :
        a->screen == HOME ? (desktop_state.view == 1 ? "Applications" : desktop_state.view == 2 ? "Running applications" :
                            desktop_state.view == 4 ? (notice_detail() ? "Notification" : "Notifications") : "Home") :
        a->screen == DISPLAY_SETTINGS ? "Display settings" : a->screen == SYSTEM ? "System information" : a->screen == POWER_CONFIRM ? "Power action" :
        a->screen == POWER || a->screen == POWER_MENU ? "Power" : a->screen == TOOLS ? "Settings" : a->screen == GLASS_SETTINGS ? "Glass" :
        a->screen == WIFI ? "Wi-Fi" : a->screen == BT_PAGE ? "Bluetooth" :
        a->screen == FILE_VOLUMES ? "Storage volumes" : a->screen == FILE_BROWSER ? "Files" : a->screen == TERMINAL ? "Terminal" :
        a->screen == PLAYER ? "Media player" : a->screen == WEB_BROWSER ? (a->web_page == 1 ? "Downloads" : "Web browser") : "Mainline Shell";
    if (g_strcmp0(atk_object_get_name(accessible_page), tr(page))) {
        accessible_trim(accessible_page, 0);
        atk_object_set_name(accessible_page, tr(page));
    }
    if (!protected && !a->qs.visible && a->screen == SYSTEM) {
        char details[2048] = "";
        for (unsigned n = 0; n < a->sys_row_count; n++) {
            const SysRow *row = &a->sys_rows[n];
            if (n) append(details, sizeof(details), "\n");
            append(details, sizeof(details), tr(row->label));
            append(details, sizeof(details), "  ");
            append(details, sizeof(details), row->value);
        }
        if (g_strcmp0(atk_object_get_description(accessible_page), details))
            atk_object_set_description(accessible_page, details);
    } else if (!protected && !a->qs.visible && a->screen == HOME && desktop_state.view == 4 && notice_detail()) {
        accessible_notice_description(accessible_page, notice_detail());
    } else if (!protected && !a->qs.visible && a->screen == DISPLAY_SETTINGS) {
        if (g_strcmp0(atk_object_get_description(accessible_page), desktop_display.description))
            atk_object_set_description(accessible_page, desktop_display.description);
    } else if (atk_object_get_description(accessible_page) && *atk_object_get_description(accessible_page)) {
        atk_object_set_description(accessible_page, "");
    }
    unsigned seen = 0;
    GPtrArray *children = ((MainlineAccessible *)accessible_page)->children;
    for (int i = 0; !protected && i < a->button_count; i++) {
        const char *label = accessible_label(a, i);
        if (!label || !*label) continue;
        Button *button = &a->buttons[i];
        bool effect = button->action >= A_EFFECTS && button->action < A_EFFECTS + FX_COUNT;
        bool mirror = button->action == A_GLASS_MIRROR;
        bool motion_toggle = button->action == A_GLASS_MOTION;
        bool entry = button->action == D_SEARCH && desktop_apps_visible(a);
        MainlineAccessible *node = seen < children->len ? children->pdata[seen] : NULL;
        char key[160];
        const char *identity = accessible_identity(a, button->action, key, sizeof(key));
        if (!node || node->action != button->action || g_strcmp0(node->identity, identity) ||
            g_strcmp0(atk_object_get_name(ATK_OBJECT(node)), label)) {
            accessible_trim(accessible_page, seen);
            AtkRole role = entry ? ATK_ROLE_ENTRY : effect ? ATK_ROLE_RADIO_BUTTON :
                (mirror || motion_toggle) ? ATK_ROLE_TOGGLE_BUTTON : ATK_ROLE_PUSH_BUTTON;
            node = (MainlineAccessible *)accessible_object(entry ? mainline_entry_get_type() : mainline_button_get_type(),
                role, label);
            node->index = i;
            node->action = button->action;
            node->identity = g_strdup(identity);
            node->enabled = button->enabled;
            const DesktopNotice *row = accessible_notice_row(a, button->action);
            if (row) accessible_notice_description(ATK_OBJECT(node), row);
            accessible_add(accessible_page, ATK_OBJECT(node));
        }
        seen++;
        node->index = i;
        bool checked = (effect && button->action == A_EFFECTS + (int)ui_effects) ||
            (mirror && glass_mirror_wanted) || (motion_toggle && button->enabled && a->glass_motion);
        if (node->checked != checked) {
            node->checked = checked;
            atk_object_notify_state_change(ATK_OBJECT(node), ATK_STATE_CHECKED, checked);
        }
        if (node->enabled != button->enabled) {
            node->enabled = button->enabled;
            atk_object_notify_state_change(ATK_OBJECT(node), ATK_STATE_ENABLED, node->enabled);
            atk_object_notify_state_change(ATK_OBJECT(node), ATK_STATE_SENSITIVE, node->enabled);
        }
        bool focused = a->focus == i;
        if (focused != node->focused) {
            node->focused = focused;
            atk_object_notify_state_change(ATK_OBJECT(node), ATK_STATE_FOCUSED, focused);
        }
        if (entry && g_strcmp0(atk_object_get_description(ATK_OBJECT(node)), desktop_state.query)) {
            const char *old = atk_object_get_description(ATK_OBJECT(node));
            int removed = old ? (int)g_utf8_strlen(old, -1) : 0;
            if (removed) g_signal_emit_by_name(node, "text-changed::delete", 0, removed);
            atk_object_set_description(ATK_OBJECT(node), desktop_state.query);
            int added = entry_length(ATK_TEXT(node));
            if (added) g_signal_emit_by_name(node, "text-changed::insert", 0, added);
            g_signal_emit_by_name(node, "text-caret-moved", added);
        }
    }
    accessible_trim(accessible_page, seen);
}

static void accessible_start(App *a)
{
    if (!getenv("DBUS_SESSION_BUS_ADDRESS") || !g_strcmp0(getenv("NO_AT_BRIDGE"), "1")) return;
    accessible_app = a;
    accessible_root = accessible_object(mainline_accessible_get_type(), ATK_ROLE_APPLICATION, "Mainline Shell");
    accessible_page = accessible_object(mainline_accessible_get_type(), ATK_ROLE_FRAME, "Home");
    accessible_add(accessible_root, accessible_page);
    AtkUtilClass *util = g_type_class_ref(ATK_TYPE_UTIL);
    util->get_root = bridge_root;
    util->get_toolkit_name = bridge_toolkit;
    util->get_toolkit_version = bridge_version;
    g_type_class_unref(util);
    accessible_running = atk_bridge_adaptor_init(NULL, NULL) == 0;
}

static void accessible_stop(void)
{
    if (accessible_running) atk_bridge_adaptor_cleanup();
    accessible_running = false;
    accessible_app = NULL;
    accessible_page = NULL;
    g_clear_object(&accessible_root);
}
