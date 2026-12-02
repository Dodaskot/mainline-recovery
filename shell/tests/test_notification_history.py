#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the C notification history with a real D-Bus sender, AT-SPI and Wayland pointer."""
import argparse
from contextlib import closing, ExitStack
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

import gi
gi.require_version('Atspi', '2.0')
from gi.repository import Atspi, Gio, GLib

from private_bus import start_private_test
from test_glass_effects import child
from test_motion_wayland import process
from test_sway_session import ROOT, VirtualPointer, wait_for


SERVICE = 'org.freedesktop.Notifications'
PATH = '/org/freedesktop/Notifications'


def exercise(binary, out):
    runtime = Path(os.environ['XDG_RUNTIME_DIR'])
    endpoint = runtime / 'mainline-shell/notices.sock'
    conf = runtime / 'sway.conf'
    conf.write_text('xwayland disable\noutput * mode 540x960\nseat seat0 fallback true\n')
    env = dict(os.environ, LANGUAGE='en', WLR_BACKENDS='headless', WLR_RENDERER='pixman',
               WLR_LIBINPUT_NO_DEVICES='1', MAINLINE_SHELL_LIBDIR=str(ROOT / 'shell'),
               DBUS_SYSTEM_BUS_ADDRESS=f'unix:path={runtime}/absent-system',
               MAINLINE_SHELL_NOTIFICATIONS_SOCKET=str(endpoint), MAINLINE_SHELL_SESSION='1',
               MAINLINE_SHELL_NESTED='1')
    config = Path(env['XDG_CONFIG_HOME'])
    config.mkdir(mode=0o700)
    prefs = config / 'mainline-shell/settings.json'
    prefs.parent.mkdir(mode=0o700)
    prefs.write_text(json.dumps({'theme': 'daylight', 'effects': 1, 'animation': 5}))
    sender = Gio.bus_get_sync(Gio.BusType.SESSION)
    received = []
    sender.signal_subscribe(None, SERVICE, 'ActionInvoked', PATH, None, Gio.DBusSignalFlags.NONE,
                            lambda *args: received.append(args[5].unpack()))
    body = 'The weekly workspace backup has finished. The archive is ready to verify.'

    def notify(summary, replace=0):
        actions = ['show', 'Show files', 'details', 'Details', 'log', 'Read log',
                   'copy', 'Copy path', 'verify', 'Verify backup', 'inspect', 'View archive']
        params = ('Backup', replace, '', summary, body, actions,
                  {'resident': GLib.Variant('b', True)}, 0)
        return sender.call_sync(SERVICE, PATH, SERVICE, 'Notify', GLib.Variant('(susssasa{sv}i)', params),
                                None, Gio.DBusCallFlags.NO_AUTO_START, 3000, None).unpack()[0]

    with ExitStack() as stack:
        stack.enter_context(process(['sway', '-c', conf], env, out / 'sway.log'))
        daemon = stack.enter_context(process([sys.executable, '-B', ROOT / 'shell/notifications.py'], env, out / 'service.log'))
        wait_for(endpoint.exists, 'notification service', daemon)
        with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
            client.settimeout(4)
            client.connect(str(endpoint))
            client.recv(65536)
            client.sendall(b'dnd 1')
            assert json.loads(client.recv(65536))['dnd']
        env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in runtime.glob('wayland-*') if p.is_socket()), None), 'display', daemon)
        env['SWAYSOCK'] = str(wait_for(lambda: next(runtime.glob('sway-ipc*.sock'), None), 'Sway socket', daemon))
        for n in range(5):
            notify(f'Backup {n + 1}')
        shell = stack.enter_context(process([binary, '--shell', '--gpu', '0', '--shell-helper', ROOT / 'shell/desktop.py'], env, out / 'shell.log'))
        pointer = stack.enter_context(closing(VirtualPointer(runtime, env)))
        Atspi.init()

        def get(parent, name, role=Atspi.Role.PUSH_BUTTON):
            return wait_for(lambda: child(parent, name, role), name, shell)

        def box(node):
            b = node.get_extents(Atspi.CoordType.WINDOW)
            assert 0 <= b.x < b.x+b.width <= width and 0 <= b.y < b.y+b.height <= height, (node.get_name(), b)
            return [b.x, b.y, b.width, b.height]

        def tap(node):
            x, y, w, h = box(node)
            pointer.send(f'move {x+w//2} {y+h//2} {width} {height}')
            pointer.send('press')
            pointer.send('release')

        def capture(name):
            subprocess.run(['grim', '-o', 'HEADLESS-1', out / (name + '.png')], env=env, check=True)

        app = get(Atspi.get_desktop(0), 'Mainline Shell', Atspi.Role.APPLICATION)
        get(app, 'Home', Atspi.Role.FRAME)
        width, height = 540, 960
        pointer.move(180, 8)
        pointer.send('press')
        time.sleep(.08)
        pointer.move(180, 350)
        time.sleep(.08)
        pointer.move(180, 540)
        pointer.send('release')
        shade = get(app, 'Quick settings', Atspi.Role.FRAME)
        tap(get(shade, 'History'))
        history = get(app, 'Notifications', Atspi.Role.FRAME)
        results = {}
        for label, width, height in [('portrait', 540, 960), ('landscape', 680, 360), ('tablet', 820, 900)]:
            reply = subprocess.check_output(['swaymsg', '-r', f'output HEADLESS-1 mode {width}x{height}'], env=env)
            assert json.loads(reply)[0]['success']
            name = 'Weekly backup ' + label
            active = notify(name)
            row = get(history, name)
            assert body in row.get_description()
            first = box(row)
            second = box(get(history, 'Backup 5'))
            assert (first[1] == second[1]) == (label != 'portrait'), (first, second)
            capture(label + '-history')
            tap(row)
            detail = get(app, 'Notification', Atspi.Role.FRAME)
            description = detail.get_description()
            assert all(text in description for text in ('Backup', name, body)), description
            old_action = get(detail, 'View archive')
            action_box = box(old_action)
            first_action = box(get(detail, 'Show files'))
            assert first_action[0] < action_box[0] and first_action[1] < action_box[1]
            assert notify(name, active) == active

            def stale():
                try:
                    if not old_action.get_state_set().contains(Atspi.StateType.DEFUNCT):
                        return False
                    return not old_action.do_action(0)
                except GLib.Error:
                    return True

            wait_for(stale, 'old detail action defunct after replacement', shell)
            capture(label + '-detail')
            tap(get(detail, 'View archive'))

            def invoked():
                while GLib.MainContext.default().iteration(False):
                    pass
                return (active, 'inspect') in received

            wait_for(invoked, 'D-Bus sender received the selected action', shell)
            assert get(detail, 'History').do_action(0)
            history = get(app, 'Notifications', Atspi.Role.FRAME)
            old_row = get(history, name)
            tap(get(history, 'Next'))
            get(history, 'Backup 1')
            try:
                assert not old_row.do_action(0)
            except GLib.Error:
                pass
            assert get(history, 'Previous').do_action(0)
            tap(get(history, name))
            detail = get(app, 'Notification', Atspi.Role.FRAME)
            tap(get(detail, 'Remove'))
            history = get(app, 'Notifications', Atspi.Role.FRAME)
            get(history, 'Backup 5')
            assert child(history, name, Atspi.Role.PUSH_BUTTON) is None
            results[label] = {'surface': [width, height], 'first_row': first, 'second_row': second,
                              'clear_history': box(get(history, 'Clear history')),
                              'first_action': first_action, 'last_action': action_box, 'invoked': [active, 'inspect']}
    (out / 'result.json').write_text(json.dumps(results, indent=2) + '\n')
    print('PASS notification history, readback, paging, action identity and activation across three Sway sizes')


if __name__ == '__main__':
    start_private_test()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, default=ROOT / 'ui/mainline-shell')
    parser.add_argument('--artifacts', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        out = args.artifacts or Path(tmp)
        out.mkdir(parents=True, exist_ok=True)
        exercise(args.binary.resolve(), out)
