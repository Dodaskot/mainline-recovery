#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the gtklock module against a masked GTK entry on a test display."""
import ctypes
from pathlib import Path
import sys

import gi
gi.require_version("Gtk", "3.0")
from gi.repository import Gtk


def run(module):
    window = Gtk.Window()
    grid = Gtk.Grid()
    window.add(grid)
    entry = Gtk.Entry()
    entry.set_name("input-field")
    entry.set_visibility(False)
    grid.attach(entry, 0, 0, 1, 1)
    plugin = ctypes.CDLL(str(module))
    major = 4 if module.name.endswith("-4.so") else 5
    assert ctypes.c_uint.in_dll(plugin, "module_major_version").value == major
    assert ctypes.c_uint.in_dll(plugin, "module_minor_version").value == 0
    plugin.on_window_create(None, None)
    window.show_all()

    def buttons(widget):
        if isinstance(widget, Gtk.Button):
            yield widget
        elif isinstance(widget, Gtk.Container):
            for child in widget.get_children():
                yield from buttons(child)

    def press(label):
        next(key for key in buttons(window) if key.get_label() == label).clicked()

    press("Keyboard")
    press("4")
    press("2")
    press("Shift")
    press("A")
    press("EN")
    press("Ї")
    press("#+=")
    press("~")
    assert entry.get_text() == "42AЇ~" and not entry.get_visibility()
    entry.select_region(2, 4)
    press("#")
    assert entry.get_text() == "42#~"
    press("⌫")
    assert entry.get_text() == "42~"
    window.destroy()
    print("GTK lock keypad passed masked input, UTF-8 shift, symbols, selection replacement and deletion")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("Pass at least one gtklock keyboard module")
    for module in sys.argv[1:]:
        run(Path(module).resolve())
