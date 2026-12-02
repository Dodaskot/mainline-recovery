#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the dedicated notification service on a dbus-run-session bus."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from gi.repository import Gio, GLib

SERVICE = 'org.freedesktop.Notifications'
PATH = '/org/freedesktop/Notifications'
DAEMON = Path(__file__).resolve().parents[1] / 'notifications.py'


def run():
    assert 'DBUS_SESSION_BUS_ADDRESS' in os.environ, 'Use dbus-run-session'
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    def call(method, params=None):
        return bus.call_sync(SERVICE, PATH, SERVICE, method, params, None,
                             Gio.DBusCallFlags.NO_AUTO_START, 3000, None).unpack()
    def notify(summary, *, replace=0, expire=0, hints=None, actions=()):
        return call('Notify', GLib.Variant('(susssasa{sv}i)', ('Files test', replace, '', summary,
                    'Body <plain>', list(actions), hints or {}, expire)))[0]
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        endpoint = work/'mainline-shell/notices.sock'
        env = dict(os.environ, XDG_RUNTIME_DIR=name, XDG_STATE_HOME=str(work/'state'),
                   MAINLINE_SHELL_NOTIFICATIONS_SOCKET=str(endpoint), MAINLINE_SHELL_SESSION='1',
                   MAINLINE_SHELL_NESTED='0', GDK_BACKEND='wayland', NO_AT_BRIDGE='1')
        env.pop('WAYLAND_DISPLAY', None)
        env.pop('DISPLAY', None)
        def start():
            child = subprocess.Popen([sys.executable, '-B', DAEMON], env=env)
            for _ in range(120):
                if endpoint.exists():
                    break
                assert child.poll() is None
                time.sleep(.025)
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
            sock.settimeout(4)
            sock.connect(str(endpoint))
            return child, sock
        received = []
        bus.signal_subscribe(None, SERVICE, None, PATH, None, Gio.DBusSignalFlags.NONE,
                             lambda b, sender, path, iface, name, body: received.append((name,*body.unpack())))
        child, sock = start()
        def snapshot():
            return json.loads(sock.recv(65536))
        def command(cmd):
            sock.sendall(cmd.encode())
            return snapshot()
        try:
            assert snapshot()['total'] == 0
            assert call('GetCapabilities') == (['actions','body'],)
            assert call('GetServerInformation')[0]=='Mainline Shell'
            key = notify('First')
            assert snapshot()['rows'][0]['id'] == key
            assert notify('Changed', replace=key, actions=['open','Open file']) == key
            state = snapshot()
            assert state['total'] == 1 and state['rows'][0]['summary']=='Changed'
            command(f"action {key} 0 {state['rows'][0]['revision']}")
            assert command('dnd 1')['dnd']
            transient = notify('Transient', expire=150, hints={'transient': GLib.Variant('b', True)})
            assert snapshot()['total']==2
            assert snapshot()['total']==1
            withdrawn = notify('Withdrawn')
            assert snapshot()['total']==2
            call('CloseNotification', GLib.Variant('(u)', (withdrawn,)))
            assert snapshot()['total']==1
            for n in range(6):
                notify('Item ' + str(n))
                assert snapshot()['total'] == n+2
            assert command('page 1')['rows'][-1]['summary']=='Changed'
            poisoned = subprocess.run([sys.executable, '-B', DAEMON], env=env, capture_output=True, timeout=6)
            assert poisoned.returncode != 0 and b'Another notification provider' in poisoned.stderr
            context = GLib.MainContext.default()
            deadline = time.monotonic()+2
            while len(received)<4 and time.monotonic()<deadline:
                while context.iteration(False):
                    pass
                time.sleep(.02)
            assert ('ActionInvoked',key,'open') in received
            assert ('NotificationClosed',key,2) in received
            assert ('NotificationClosed',transient,1) in received
            assert ('NotificationClosed',withdrawn,3) in received
            child.terminate()
            child.wait(timeout=4)
            sock.close()
            statefile=work/'state/mainline-shell/notifications.json'
            assert statefile.stat().st_mode & 0o777 == 0o600
            child, sock = start()
            state = snapshot()
            assert state['dnd'] and state['total']==7
            assert command('clear')['total']==0
            assert not command('dnd 0')['dnd']
        finally:
            sock.close()
            child.terminate()
            child.wait(timeout=4)
        print(json.dumps({'dedicated_service':True,'bus':'private','checks':['replace','expiry','actions',
              'close reasons 1/2/3','DND','transient excluded','persistent private history','paging',
              'foreign owner preserved','clear']}))


if __name__ == '__main__':
    from private_bus import start_private_test
    start_private_test()
    run()
