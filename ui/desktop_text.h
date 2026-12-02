/* SPDX-License-Identifier: MIT
 * Shape whole runs with the session's Fontconfig fonts when the atlas lacks
 * a character. Pango handles script shaping, bidi and grapheme boundaries.
 */
#include <pango/pangocairo.h>

static bool desktop_system_text(const char *s)
{
    while (*s) {
        uint32_t cp = utf8_next(&s);
        if (cp < 127) continue;
        if (g_unichar_combining_class(cp)) return true;
        int lo = 0, hi = EXTRA_GLYPHS;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (extra_codepoints[mid] < cp) lo = mid + 1;
            else hi = mid;
        }
        if (lo == EXTRA_GLYPHS || extra_codepoints[lo] != cp) return true;
    }
    return false;
}

typedef struct {
    char *text;
    int font, width, max_lines, spacing;
    bool center;
    PangoLayout *layout;
    int measured, lines;
    cairo_surface_t *mask;
} DesktopText;

static DesktopText *desktop_layout(const char *s, int font, int width, int max_lines, int spacing, bool center)
{
    static DesktopText cache[16];
    static unsigned cursor;
    static PangoContext *context;
    for (size_t i = 0; i < G_N_ELEMENTS(cache); i++) {
        DesktopText *item = &cache[i];
        if (item->text && item->font == font && item->width == width && item->max_lines == max_lines &&
            item->spacing == spacing && item->center == center && strcmp(item->text, s) == 0) return item;
    }
    DesktopText *item = &cache[cursor++ % G_N_ELEMENTS(cache)];
    if (item->layout) g_object_unref(item->layout);
    g_free(item->text);
    if (item->mask) cairo_surface_destroy(item->mask);
    *item = (DesktopText){ .font = font, .width = width, .max_lines = max_lines, .spacing = spacing, .center = center };
    size_t bytes = strnlen(s, 8192);
    /* A line cannot occupy more than this on our canvas. Bound shaping work
       for long file previews and clipboard content. */
    if (bytes == 8192)
        while (bytes && ((unsigned char)s[bytes] & 0xc0) == 0x80) bytes--;
    item->text = g_utf8_make_valid(s, (gssize)bytes);
    if (!context) context = pango_font_map_create_context(pango_cairo_font_map_get_default());
    item->layout = pango_layout_new(context);
    PangoFontDescription *desc = pango_font_description_new();
    static const int size[] = {30, 39, 51, 75, 32, 32}, weight[] = {400, 500, 600, 700, 400, 700};
    pango_font_description_set_family(desc, font >= 4 ? "monospace" : "sans-serif");
    pango_font_description_set_weight(desc, (PangoWeight)weight[font]);
    pango_font_description_set_absolute_size(desc, size[font] * PANGO_SCALE);
    pango_layout_set_font_description(item->layout, desc);
    pango_font_description_free(desc);
    pango_layout_set_text(item->layout, item->text, -1);
    if (width >= 0) {
        pango_layout_set_width(item->layout, nx(width) * PANGO_SCALE);
        pango_layout_set_wrap(item->layout, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_ellipsize(item->layout, PANGO_ELLIPSIZE_END);
        pango_layout_set_height(item->layout, -max_lines);
    }
    pango_layout_set_single_paragraph_mode(item->layout, max_lines == 1);
    pango_layout_set_alignment(item->layout, center ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT);
    pango_layout_get_pixel_size(item->layout, &item->measured, NULL);
    item->lines = MIN(pango_layout_get_line_count(item->layout), max_lines);
    return item;
}

static void desktop_paint_layout(App *a, int px, int py, uint32_t color, DesktopText *item)
{
    /* The raster uses the same native-pixel baselines and line spacing as the
       surrounding atlas. Its A8 rows feed the existing glass ink compositor. */
    static const int baseline[] = {29, 38, 48, 71, 29, 29};
    if (!item->mask) {
        int width = MIN(item->width >= 0 ? nx(item->width) : item->measured + 4, NW);
        int height = MIN(item->lines * item->spacing, NH);
        if (width < 1 || height < 1) return;
        item->mask = cairo_image_surface_create(CAIRO_FORMAT_A8, width, height);
        cairo_t *cr = cairo_create(item->mask);
        cairo_set_source_rgba(cr, 1, 1, 1, 1);
        PangoLayoutIter *iter = pango_layout_get_iter(item->layout);
        for (int line = 0; line < item->lines; line++) {
            PangoRectangle logical;
            pango_layout_iter_get_line_extents(iter, NULL, &logical);
            cairo_move_to(cr, (double)logical.x / PANGO_SCALE, baseline[item->font] + line * item->spacing);
            pango_cairo_show_layout_line(cr, pango_layout_iter_get_line_readonly(iter));
            if (!pango_layout_iter_next_line(iter)) break;
        }
        pango_layout_iter_free(iter);
        cairo_destroy(cr);
        cairo_surface_flush(item->mask);
    }
    if (cairo_surface_status(item->mask) != CAIRO_STATUS_SUCCESS) return;
    canvas_text_mask(a->pixels, canvas_bounds(a), px, py, cairo_image_surface_get_stride(item->mask),
                     cairo_image_surface_get_height(item->mask), cairo_image_surface_get_data(item->mask), color);
}

static DesktopText *desktop_single_line(const char *s, int font, int width)
{
    return desktop_layout(s, font, width, 1, nx((int[]){28, 36, 46, 64, 28, 28}[font]), false);
}

typedef struct {
    PangoLayoutLine *line;
    int x;
} DesktopEditorLine;

typedef struct DesktopEditor {
    PangoLayout *layout;
    GArray *lines;
} DesktopEditor;

/* Preserve original UTF-8 byte offsets for clipboard, cursor and hit testing.
 * A single layout shapes the editable document when the text or width changes.
 */
static bool desktop_editor_prepare(App *a, const char *s, int width)
{
    if (a->desktop_editor) {
        g_array_unref(a->desktop_editor->lines);
        g_object_unref(a->desktop_editor->layout);
        g_clear_pointer(&a->desktop_editor, g_free);
    }
    if (!desktop_system_text(s) || !g_utf8_validate(s, -1, NULL)) return false;
    DesktopEditor *editor = g_new0(DesktopEditor, 1);
    a->desktop_editor = editor;
    editor->layout = pango_layout_copy(desktop_single_line("", 0, -1)->layout);
    pango_layout_set_single_paragraph_mode(editor->layout, FALSE);
    pango_layout_set_ellipsize(editor->layout, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_wrap(editor->layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_width(editor->layout, nx(width) * PANGO_SCALE);
    pango_layout_set_text(editor->layout, s, -1);
    editor->lines = g_array_new(FALSE, FALSE, sizeof(DesktopEditorLine));
    PangoLayoutIter *iter = pango_layout_get_iter(editor->layout);
    do {
        PangoRectangle logical;
        pango_layout_iter_get_line_extents(iter, NULL, &logical);
        DesktopEditorLine row = {pango_layout_iter_get_line_readonly(iter), logical.x};
        g_array_append_val(editor->lines, row);
        a->text_rows[a->text_row_count++] = (uint32_t)row.line->start_index;
    } while (pango_layout_iter_next_line(iter));
    pango_layout_iter_free(iter);
    return true;
}

static int desktop_editor_x(App *a, int index)
{
    PangoRectangle strong;
    pango_layout_get_cursor_pos(a->desktop_editor->layout, index, &strong, NULL);
    return (PANGO_PIXELS(strong.x) * 2 + 1) / 3;
}

static size_t desktop_editor_position(App *a, const char *s, int row, int x)
{
    DesktopEditorLine *line = &g_array_index(a->desktop_editor->lines, DesktopEditorLine, row);
    int index, trailing;
    pango_layout_line_x_to_index(line->line, nx(x) * PANGO_SCALE - line->x, &index, &trailing);
    return (size_t)(g_utf8_offset_to_pointer(s + index, trailing) - s);
}

static void desktop_editor_paint(App *a, Rect box, unsigned first, size_t scroll)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, nx(box.w), nx(box.h));
    cairo_t *cr = cairo_create(surface);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    for (unsigned index = first; index < a->text_row_count; index++) {
        int y = (int)((int64_t)index * TEXT_ROW_HEIGHT - (int64_t)scroll);
        if (y >= box.h) break;
        DesktopEditorLine *row = &g_array_index(a->desktop_editor->lines, DesktopEditorLine, index);
        cairo_move_to(cr, (double)row->x / PANGO_SCALE, nx(y) + 29);
        pango_cairo_show_layout_line(cr, row->line);
    }
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    if (cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS)
        canvas_text_mask(a->pixels, canvas_bounds(a), nx(box.x), nx(box.y), cairo_image_surface_get_stride(surface),
                         cairo_image_surface_get_height(surface), cairo_image_surface_get_data(surface), TEXT);
    cairo_surface_destroy(surface);
}
