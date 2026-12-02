#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""WebKitGTK page engine for the Mainline Shell browser's frame/control socket."""
import mmap
import os
from pathlib import Path
import socket
import sys
from urllib.parse import urlsplit

from browser_downloads import Downloads
from browser_policy import address, sandbox_permission_denied

import cairo
import gi
gi.require_version('Gtk', '3.0')
gi.require_version('Gdk', '3.0')
gi.require_version('WebKit2', '4.1')
from gi.repository import Gdk, GLib, Gtk, WebKit2 as Web
from common import private_directory

WIDTH, HEIGHT = 1080, 2058
SCALE = 3
MAX_TABS = 12


class Browser:
    def __init__(self):
        self.socket = socket.socket(fileno=0)
        self.frames = mmap.mmap(5, 0)
        slot_size = len(self.frames) // 2
        if slot_size < WIDTH * HEIGHT * 4:
            raise ValueError('Page frame buffer is too small')
        self.surfaces = [cairo.ImageSurface.create_for_data(memoryview(self.frames)[offset:offset+WIDTH*HEIGHT*4],
                         cairo.FORMAT_ARGB32, WIDTH, HEIGHT) for offset in (0, slot_size)]
        self.free = {0, 1}
        self.visible = True
        self.damaged = False
        self.timer = 0
        self.snapshot_pending = False
        self.tabs = {}
        self.current = None
        self.revision = None
        self.pending_window = None
        self.next_tab_view = None
        self.touch = None
        self.desktop = False
        self.keep = True
        self.cache = private_directory(Path(GLib.get_user_cache_dir())/'mainline-shell/browser')
        self.profile = private_directory(Path(GLib.get_user_data_dir())/'mainline-shell/browser')
        self.data = Web.WebsiteDataManager(base_data_directory=str(self.profile), base_cache_directory=str(self.cache))
        self.context = Web.WebContext.new_with_website_data_manager(self.data)
        self.context.set_sandbox_enabled(True)
        self.context.get_cookie_manager().set_persistent_storage(str(self.profile/'cookies.sqlite'), Web.CookiePersistentStorage.SQLITE)
        self.downloads = Downloads(self.send)
        self.context.connect('download-started', self.downloads.start)
        self.window = Gtk.OffscreenWindow()
        self.window.set_default_size(WIDTH, HEIGHT)
        self.stack = Gtk.Stack()
        self.stack.set_transition_type(Gtk.StackTransitionType.NONE)
        self.window.add(self.stack)
        self.window.connect('damage-event', lambda *_: self.damage() or False)
        self.window.show_all()
        GLib.io_add_watch(self.socket.fileno(), GLib.PRIORITY_DEFAULT, GLib.IO_IN | GLib.IO_HUP, self.read)

    def send(self, message):
        try:
            self.socket.send(message.encode()[:2080])
        except OSError:
            Gtk.main_quit()

    def damage(self):
        self.damaged = True
        self.schedule()

    def schedule(self):
        if self.visible and self.current and self.free and self.damaged and not self.timer and not self.snapshot_pending:
            self.timer = GLib.timeout_add(32, self.capture)

    def capture(self):
        self.timer = 0
        view = self.current
        if not view or not self.visible or not self.free:
            return False
        self.damaged = False
        self.snapshot_pending = True
        view.get_snapshot(Web.SnapshotRegion.VISIBLE, Web.SnapshotOptions.NONE, None, self.captured)
        return False

    def captured(self, view, result):
        self.snapshot_pending = False
        try:
            image = view.get_snapshot_finish(result)
            if view == self.current and self.visible and image.get_width() > 0 and image.get_height() > 0:
                slot = self.free.pop()
                target = self.surfaces[slot]
                paint = cairo.Context(target)
                paint.scale(WIDTH / image.get_width(), HEIGHT / image.get_height())
                paint.set_source_surface(image)
                paint.paint()
                target.flush()
                self.send(f'F{slot}:{WIDTH}x{HEIGHT}')
        except GLib.Error as error:
            self.send('S' + error.message)
        self.schedule()

    def state(self, view, *_):
        if view == self.current:
            self.send('U' + (view.get_uri() or 'about:blank'))
            self.send('W' + (view.get_title() or ''))
            self.send('H%d%d' % (view.can_go_back(), view.can_go_forward()))
            self.send('L%d' % view.is_loading())
            self.damage()

    def configure(self, view):
        view.get_settings().set_hardware_acceleration_policy(Web.HardwareAccelerationPolicy.NEVER)
        view.set_zoom_level(WIDTH/980 if self.desktop else SCALE)
        view.connect('notify::title', self.state)
        view.connect('load-changed', self.state)
        view.connect('notify::uri', self.state)
        view.connect('decide-policy', self.policy)
        view.connect('permission-request', lambda _v, req: (req.deny(), True)[1])
        view.connect('web-process-terminated', lambda *_: self.send('SPage process stopped. Reload the page.'))
        view.connect('create', self.create_window)

    def create_window(self, opener, action):
        if opener != self.current or not self.visible or not action.is_user_gesture():
            return None
        if len(self.tabs) >= MAX_TABS:
            self.send('SClose a tab first: 12 is the most.')
            return None
        if self.pending_window is not None or self.next_tab_view is not None:
            return None
        # Keep WebKit's original navigation, including the request method and
        # opener relationship. The C tab switcher assigns every tab its ID.
        child = Web.WebView.new_with_related_view(opener)
        self.configure(child)
        self.pending_window = child
        child.connect('ready-to-show', lambda _view, revision: self.send('Q' + revision), self.revision)
        return child

    def select(self, text):
        revision, ident, fallback = text.split(' ', 2)
        if not (revision.isdecimal() and ident.isdecimal()):
            raise ValueError('Invalid tab')
        if ident not in self.tabs:
            if len(self.tabs) >= MAX_TABS:
                raise ValueError('Close a tab first')
            view = self.next_tab_view
            self.next_tab_view = None
            if view is None:
                view = Web.WebView.new_with_context(self.context)
                self.configure(view)
            self.stack.add_named(view, ident)
            self.tabs[ident] = view
            view.show()
            if fallback:
                view.load_uri(address(fallback))
        self.revision = revision
        self.current = self.tabs[ident]
        self.stack.set_visible_child(self.current)
        self.current.grab_focus()
        self.touch = None
        self.send('I' + revision)
        self.state(self.current)

    def policy(self, view, decision, kind):
        if kind in (Web.PolicyDecisionType.NAVIGATION_ACTION, Web.PolicyDecisionType.NEW_WINDOW_ACTION):
            uri = decision.get_navigation_action().get_request().get_uri()
            if uri != 'about:blank' and urlsplit(uri).scheme not in ('http', 'https'):
                decision.ignore()
                self.send('SThis address cannot be opened here')
                return True
        if kind == Web.PolicyDecisionType.RESPONSE and not decision.is_mime_type_supported():
            decision.download()
            return True
        return False

    def pointer(self, event_type, x, y, delta=0):
        v = self.current
        event = Gdk.Event.new(event_type)
        scrolling = event_type == Gdk.EventType.SCROLL
        fields = event.scroll if scrolling else event.button
        fields.window = v.get_window()
        fields.device = v.get_display().get_default_seat().get_pointer()
        fields.time = Gdk.CURRENT_TIME
        fields.x, fields.y = x*SCALE, y*SCALE
        if scrolling:
            fields.direction = Gdk.ScrollDirection.SMOOTH
            fields.delta_x, fields.delta_y = 0., delta/35.
        else:
            fields.button = 1
            fields.state = 0 if event_type == Gdk.EventType.BUTTON_PRESS else Gdk.ModifierType.BUTTON1_MASK
        v.event(event)
        self.damage()

    def command(self, packet):
        op, text = packet[:1], packet[1:]
        v = self.current
        if op == 'A' and text in ('0','1'):
            self.free.add(int(text))
            self.schedule()
        elif op == 'V':
            self.visible = text == '1'
            if self.visible:
                self.damage()
        elif op == 'q' and self.pending_window is not None:
            if text == '1':
                # The next packet selects the new native card.
                self.next_tab_view = self.pending_window
            else:
                self.pending_window.destroy()
            self.pending_window = None
        elif op == 'I':
            self.select(text)
        elif op == 'L':
            Gtk.Settings.get_default().set_property('gtk-application-prefer-dark-theme', text == '1')
            self.damage()
        elif op == 'Y':
            self.desktop = text == '1'
            for view in self.tabs.values():
                view.set_zoom_level(WIDTH/980 if self.desktop else SCALE)
            self.damage()
        elif op == 'C':
            self.data.clear(Web.WebsiteDataTypes.ALL, 0, None, lambda d, r: (d.clear_finish(r), self.send('SBrowsing data cleared')))
        elif not v:
            return
        elif op == 'N':
            v.load_uri(address(text))
        elif op == 'Z':
            v.load_uri('about:blank')
        elif op == 'B' and v.can_go_back():
            v.go_back()
        elif op == 'G' and not text and v.can_go_forward():
            v.go_forward()
        elif op == 'R':
            v.reload()
        elif op == 'O':
            closed = [text] if text else [k for k, view in self.tabs.items() if view != v]
            for ident in closed:
                if ident in self.tabs and self.tabs[ident] != v:
                    self.tabs.pop(ident).destroy()
        elif op == 'T':
            v.execute_editing_command_with_argument('InsertText', text)
        elif op == 'K' and text in ('Enter','Backspace'):
            for kind in (Gdk.EventType.KEY_PRESS, Gdk.EventType.KEY_RELEASE):
                e = Gdk.Event.new(kind)
                e.key.window = v.get_window()
                e.key.device = v.get_display().get_default_seat().get_keyboard()
                e.key.keyval = Gdk.KEY_Return if text == 'Enter' else Gdk.KEY_BackSpace
                e.key.time = Gdk.CURRENT_TIME
                v.event(e)
        elif op == 'W':
            x,y,dy = map(int,text.split())
            self.pointer(Gdk.EventType.SCROLL,x,y,dy)
        elif op == 'D':
            x,y = map(int,text.split())
            self.touch = (x,y,y,False)
        elif op == 'M' and self.touch:
            x,y = map(int,text.split())
            x0,y0,old_y,moved = self.touch
            moved |= abs(y-y0)>5 or abs(x-x0)>5
            if moved:
                self.pointer(Gdk.EventType.SCROLL,x,y,old_y-y)
            self.touch = (x0,y0,y,moved)
        elif op == 'E' and self.touch:
            x,y,_,moved = self.touch
            if not moved:
                self.pointer(Gdk.EventType.BUTTON_PRESS,x,y)
                self.pointer(Gdk.EventType.BUTTON_RELEASE,x,y)
            self.touch = None
        elif op == 'X':
            self.touch = None

    def read(self, _fd, _flags):
        try:
            packet = self.socket.recv(4096)
            if not packet:
                Gtk.main_quit()
                return False
            self.command(packet.decode())
        except (ValueError, GLib.Error) as error:
            self.send('S' + str(error))
        return True


if __name__ == '__main__':
    os.umask(0o077)
    if os.geteuid() == 0:
        sys.exit('Run the browser in a user session')
    if sandbox_permission_denied():
        # The renderer uses this exit status even when WebKit cannot start a child.
        sys.exit(78)
    browser = Browser()
    try:
        Gtk.main()
    finally:
        browser.downloads.close()
