#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the gtklock module against a masked GTK entry on a test display."""
import ctypes
import os
from pathlib import Path
import sys

import gi
gi.require_version("Gtk", "3.0")
from gi.repository import Gtk


def run(module, index, captions):
    if index is None:
        os.environ.pop("MAINLINE_SHELL_LOCK_LANGUAGE", None)
    else:
        os.environ["MAINLINE_SHELL_LOCK_LANGUAGE"] = str(index)
    builder = Gtk.Builder.new_from_file(str(Path(__file__).resolve().parents[1] / "session/lock.ui"))
    window = Gtk.Window()
    window.set_default_size(540, 960)
    window.add(builder.get_object("window-box"))
    entry = builder.get_object("input-field")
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

    password, unlock, keyboard, space = captions
    assert builder.get_object("input-label").get_text() == password
    assert builder.get_object("unlock-button").get_label() == unlock
    error = builder.get_object("error-label")
    assert not error.get_visible()
    error.set_text("Test message")
    assert error.get_visible()
    error.set_text("")
    assert not error.get_visible()
    press(keyboard)
    press("4")
    press("2")
    press("⇧")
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
    press(space)
    assert entry.get_text() == "42 ~" and not entry.get_visibility()
    window.destroy()
    print("GTK lock keypad passed masked input, UTF-8 shift, symbols, selection replacement and deletion")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("Pass at least one gtklock keyboard module")
    for module in sys.argv[1:]:
        uk = ("Пароль", "Розблокувати", "Клавіатура", "Пробіл")
        os.environ["LANGUAGE"] = "uk_UA:en"
        run(Path(module).resolve(), None, uk)
        run(Path(module).resolve(), 0, ("Password", "Unlock", "Keyboard", "Space"))
        run(Path(module).resolve(), 1, uk)
