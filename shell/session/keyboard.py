# SPDX-License-Identifier: MIT
"""Control the on-screen keyboard belonging to this Sway session."""
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys

from gi.repository import Gio, GLib

SERVICE = 'sm.puri.OSK0'
PATH = '/sm/puri/OSK0'


def focused(node):
    if node.get('focused') and node.get('type') in ('con', 'floating_con'):
        return node
    for child in node.get('nodes', []) + node.get('floating_nodes', []):
        result = focused(child)
        if result:
            return result
    return None


class Keyboard:
    def __init__(self):
        self.process = None
        self.proxy = None
        self.owner = None
        self.fullscreen = None
        self.shown = False
        libdir = Path(os.environ.get('MAINLINE_SHELL_LIBDIR') or Path(__file__).parent)
        built_in = libdir / 'mainline-shell-keyboard'
        force_builtin = os.environ.get('MAINLINE_SHELL_OSK') == 'builtin'
        self.fallback = None if force_builtin else shutil.which('wvkbd-mobintl')
        if not self.fallback and os.access(built_in, os.X_OK):
            self.fallback = str(built_in)
        if os.environ.get('MAINLINE_SHELL_SESSION') != '1':
            self.fallback = None
            return
        binary = None if force_builtin else shutil.which('squeekboard')
        if binary:
            self.proxy = Gio.DBusProxy.new_for_bus_sync(Gio.BusType.SESSION,
                Gio.DBusProxyFlags.DO_NOT_AUTO_START, None, SERVICE, PATH, SERVICE, None)
            # A user bus can be shared across logins. Only control our own input
            # method process on the compositor that started this navigation bar.
            if not self.proxy.get_name_owner():
                self.process = subprocess.Popen([binary])
                self.proxy.connect('notify::g-name-owner', self.owner_changed)
                self.proxy.connect('g-properties-changed', self.properties_changed)
                self.owner_changed(self.proxy)
            else:
                self.proxy = None

    def owner_changed(self, proxy, *_):
        self.owner = None
        owner = proxy.get_name_owner()
        if owner and self.process and self.process.poll() is None:
            try:
                reply = proxy.get_connection().call_sync(
                    'org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                    'GetConnectionUnixProcessID', GLib.Variant('(s)', (owner,)), None,
                    Gio.DBusCallFlags.NO_AUTO_START, 800, None)
                if reply.unpack()[0] == self.process.pid:
                    self.owner = owner
                    return
            except GLib.Error:
                pass
        self.reserve(False)

    def properties_changed(self, proxy, changed, _invalidated):
        if self.owner:
            visible = changed.lookup_value('Visible', GLib.VariantType('b'))
            if visible is not None:
                self.reserve(visible.get_boolean())

    def reserve(self, visible):
        self.shown = visible
        # The input method uses the compositor top layer. Make room for it on
        # a fullscreen app and restore that exact window when it goes away.
        if visible and not self.fullscreen:
            tree = subprocess.run(['swaymsg', '-r', '-t', 'get_tree'], capture_output=True)
            if tree.returncode:
                return
            window = focused(json.loads(tree.stdout))
            if window and window.get('fullscreen_mode'):
                ident, mode = window['id'], window['fullscreen_mode']
                if subprocess.run(['swaymsg', '-q', f'[con_id={ident}] fullscreen disable']).returncode == 0:
                    self.fullscreen = ident, mode
        elif not visible and self.fullscreen:
            ident, mode = self.fullscreen
            self.fullscreen = None
            suffix = ' global' if mode == 2 else ''
            subprocess.run(['swaymsg', '-q', f'[con_id={ident}] fullscreen enable{suffix}'])

    def set_visible(self, visible):
        if self.proxy and self.process.poll() is not None:
            self.proxy = self.owner = None
        if self.owner:
            try:
                self.proxy.get_connection().call_sync(self.owner, PATH, SERVICE, 'SetVisible',
                    GLib.Variant('(b)', (visible,)), None, Gio.DBusCallFlags.NO_AUTO_START, 800, None)
            except GLib.Error as error:
                print('Mainline Shell keyboard:', error, file=sys.stderr)
                return
        elif self.fallback and not self.proxy:
            if visible:
                if self.process is None or self.process.poll() is not None:
                    self.process = subprocess.Popen([self.fallback])
                    GLib.timeout_add(250, self.check_fallback, self.process)
                elif os.path.basename(self.fallback) == 'wvkbd-mobintl':
                    self.process.send_signal(signal.SIGUSR2)
            elif self.process and self.process.poll() is None:
                self.process.terminate()
                self.process.wait()
        else:
            return
        self.reserve(visible)

    def check_fallback(self, child):
        if child is not self.process:
            return False
        if child.poll() is None:
            return True
        self.reserve(False)
        return False

    def close(self):
        self.reserve(False)
        if self.process and self.process.poll() is None:
            self.process.terminate()
            self.process.wait()
