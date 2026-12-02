#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Global Home affordance for a dedicated Sway session, including fullscreen."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GtkLayerShell", "0.1")
from gi.repository import Gdk, Gio, GLib, Gtk, GtkLayerShell


from keyboard import Keyboard


class HandleTouch:
    """Complete a single touch on release and discard interrupted gestures."""

    def __init__(self, navigation):
        self.navigation = navigation
        self.contacts = set()
        self.origin = None
        self.moved = False

    def reset(self, *_):
        self.contacts.clear()
        self.origin = None
        self.moved = False

    def event(self, _widget, event):
        kind = event.type
        sequence = event.get_event_sequence()
        if kind == Gdk.EventType.TOUCH_BEGIN:
            self.contacts.add(sequence)
            self.origin = (event.x, event.y) if len(self.contacts) == 1 else None
            self.moved = False
        elif kind == Gdk.EventType.TOUCH_CANCEL:
            self.contacts.discard(sequence)
            self.origin = None
        elif sequence in self.contacts:
            if self.origin is not None:
                x, y = event.x - self.origin[0], event.y - self.origin[1]
                self.moved |= max(abs(x), abs(y)) >= 8
                if kind == Gdk.EventType.TOUCH_END:
                    if self.moved:
                        self.navigation.swipe(x, y)
                    else:
                        self.navigation.go_home()
            if kind == Gdk.EventType.TOUCH_END:
                self.contacts.discard(sequence)
                self.origin = None
        return True


class Navigation:
    def __init__(self, shell_pid):
        self.keyboard = Keyboard()
        self.shell_pid = shell_pid
        self.shell_fd = os.pidfd_open(shell_pid)
        self.ready_file = Path(os.environ["XDG_RUNTIME_DIR"]) / "mainline-shell/shell.pid"
        self.display = Gdk.Display.get_default()
        self.windows = {}
        self.subscription = Gio.Subprocess.new(
            ["swaymsg", "-m", "-r", "-t", "subscribe", '["workspace","output","tick"]'],
            Gio.SubprocessFlags.STDOUT_PIPE,
        )
        self.events = Gio.DataInputStream.new(self.subscription.get_stdout_pipe())
        self.display.connect("monitor-added", lambda *_: self.refresh())
        self.display.connect("monitor-removed", lambda *_: self.refresh())
        self.events.read_line_async(GLib.PRIORITY_DEFAULT, None, self.event)
        self.refresh()

    def select_page(self, signum=signal.SIGUSR2):
        # The renderer publishes its pid after installing SIGUSR2. The pidfd
        # refers only to the child created by this session's supervisor.
        try:
            if self.ready_file.read_text().strip() == str(self.shell_pid):
                signal.pidfd_send_signal(self.shell_fd, signum)
        except (OSError, ValueError):
            pass

    def go_home(self, *_):
        if self.keyboard.shown:
            self.keyboard.set_visible(False)
        result = subprocess.run(["swaymsg", "-q", 'workspace "1: Home"'], check=False)
        if result.returncode == 0:
            self.select_page()

    def create_handle(self, monitor):
        window = Gtk.Window()
        screen = window.get_screen()
        visual = screen.get_rgba_visual()
        if visual:
            window.set_visual(visual)
        window.set_name("mainline-edge")
        window.set_title("Mainline Shell navigation")
        GtkLayerShell.init_for_window(window)
        GtkLayerShell.set_namespace(window, "mainline-navigation")
        GtkLayerShell.set_layer(window, GtkLayerShell.Layer.OVERLAY)
        GtkLayerShell.set_monitor(window, monitor)
        for edge in (GtkLayerShell.Edge.BOTTOM, GtkLayerShell.Edge.LEFT, GtkLayerShell.Edge.RIGHT):
            GtkLayerShell.set_anchor(window, edge, True)
        GtkLayerShell.set_exclusive_zone(window, -1)
        GtkLayerShell.set_keyboard_mode(window, GtkLayerShell.KeyboardMode.NONE)

        button = Gtk.Button()
        button.set_relief(Gtk.ReliefStyle.NONE)
        button.set_can_focus(False)
        button.set_size_request(96, 24)
        button.get_accessible().set_name("Home")
        button.get_accessible().set_description("Swipe up for applications, right for keyboard, left to hide")
        button.connect("clicked", self.go_home)
        pill = Gtk.Box()
        pill.set_size_request(64, 5)
        pill.set_halign(Gtk.Align.CENTER)
        pill.set_valign(Gtk.Align.CENTER)
        button.add(pill)
        window.add(button)
        css = Gtk.CssProvider()
        css.load_from_data(b"""
            #mainline-edge, #mainline-edge button {
                background: transparent; border: 0; box-shadow: none; padding: 0;
                min-width: 0; min-height: 0;
            }
            #mainline-edge button box {
                background-color: #e9edf6; border-radius: 6px;
                box-shadow: 0 0 2px 1px rgba(0,0,0,0.65);
            }
        """)
        for widget in (window, button, pill):
            widget.get_style_context().add_provider(css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        touch = HandleTouch(self)
        button.add_events(Gdk.EventMask.TOUCH_MASK)
        button.connect("touch-event", touch.event)
        window.connect("unmap", touch.reset)
        drag = Gtk.GestureDrag.new(button)
        drag.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
        drag.connect("begin", self.pointer_begin)
        drag.connect("drag-end", self.drag_end)
        window.home_gesture = drag
        return window

    def pointer_begin(self, gesture, sequence):
        # GTK identifies mouse events with a null sequence. Touch can end
        # GestureDrag halfway through a stroke when a second finger arrives.
        if sequence is not None:
            gesture.set_sequence_state(sequence, Gtk.EventSequenceState.DENIED)

    def drag_end(self, gesture, x, y):
        if gesture.get_last_updated_sequence() is not None:
            return
        if self.swipe(x, y):
            gesture.set_state(Gtk.EventSequenceState.CLAIMED)

    def swipe(self, x, y):
        if abs(x) >= 24 and abs(x) > abs(y):
            self.keyboard.set_visible(x > 0)
            return True
        if y <= -16 and -y > abs(x):
            if self.keyboard.shown:
                self.keyboard.set_visible(False)
            # Workspace focus is delivered before the tick on the same IPC stream.
            subprocess.run(["swaymsg", "-q", 'workspace "1: Home"'], check=True)
            subprocess.run(["swaymsg", "-q", "-t", "send_tick", "mainline-launcher"], check=True)
            return True
        return False

    def refresh(self):
        info = subprocess.run(["swaymsg", "-r", "-t", "get_outputs"],
                              capture_output=True, check=False)
        if info.returncode:
            return
        outputs = {(out["rect"]["x"], out["rect"]["y"]): out.get("current_workspace")
                   for out in json.loads(info.stdout) if out["active"]}
        monitors = {self.display.get_monitor(i) for i in range(self.display.get_n_monitors())}
        for removed in self.windows.keys() - monitors:
            self.windows.pop(removed).destroy()
        for monitor in monitors:
            if monitor not in self.windows:
                self.windows[monitor] = self.create_handle(monitor)
            rect = monitor.get_geometry()
            if outputs.get((rect.x, rect.y)) == "1: Home":
                self.windows[monitor].hide()
            else:
                self.windows[monitor].show_all()

    def event(self, stream, result):
        try:
            line, size = stream.read_line_finish_utf8(result)
            if not size:
                Gtk.main_quit()
                return
            event = json.loads(line)
            if event.get("payload") == "mainline-keyboard":
                self.keyboard.set_visible(not self.keyboard.shown)
            elif event.get("payload") == "mainline-launcher":
                self.select_page(signal.SIGRTMIN)
            elif event.get("payload") == "mainline-home":
                self.select_page()
            elif event.get("change") == "focus" and (event.get("current") or {}).get("name") == "1: Home":
                if self.keyboard.shown:
                    self.keyboard.set_visible(False)
                self.select_page()
            self.refresh()
        except (GLib.Error, ValueError):
            Gtk.main_quit()
            return
        stream.read_line_async(GLib.PRIORITY_DEFAULT, None, self.event)

    def close(self):
        self.keyboard.close()
        self.subscription.force_exit()
        self.subscription.wait(None)
        os.close(self.shell_fd)


if __name__ == "__main__":
    if not GtkLayerShell.is_supported():
        sys.exit("Mainline Shell navigation requires the compositor layer-shell protocol.")
    navigation = Navigation(int(sys.argv[1]))
    GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, Gtk.main_quit)
    try:
        Gtk.main()
    finally:
        navigation.close()
