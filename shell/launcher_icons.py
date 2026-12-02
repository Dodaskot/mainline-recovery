# SPDX-License-Identifier: MIT
"""Resolve the current page's desktop-entry icons with the user's GTK theme."""
import base64
from pathlib import Path
import stat

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import GdkPixbuf, Gio, GLib, Gtk

SIZE = 72


def icon_theme():
    if Gtk.init_check(None)[0]:
        return Gtk.IconTheme.get_default()
    theme = Gtk.IconTheme.new()
    theme.set_custom_theme("hicolor")
    return theme


def raster(theme, icon):
    if isinstance(icon, Gio.FileIcon):
        filename = icon.get_file().get_path()
    elif isinstance(icon, Gio.ThemedIcon):
        info = theme.lookup_by_gicon(icon, SIZE, Gtk.IconLookupFlags.FORCE_SIZE)
        filename = info.get_filename() if info else None
    else:
        return None
    if not filename:
        return None
    try:
        source = Path(filename).stat()
        if not stat.S_ISREG(source.st_mode) or not 0 < source.st_size <= 8 * 1024 * 1024:
            return None
        image = GdkPixbuf.Pixbuf.new_from_file_at_scale(filename, SIZE, SIZE, True)
        if not image.get_has_alpha():
            image = image.add_alpha(False, 0, 0, 0)
        width, height = image.get_width(), image.get_height()
        if not (0 < width <= SIZE and 0 < height <= SIZE):
            return None
        tile = GdkPixbuf.Pixbuf.new(GdkPixbuf.Colorspace.RGB, True, 8, SIZE, SIZE)
        tile.fill(0)
        image.copy_area(0, 0, width, height, tile, (SIZE - width) // 2, (SIZE - height) // 2)
        return base64.b64encode(tile.get_pixels()).decode("ascii")
    except (OSError, GLib.Error):
        return None
