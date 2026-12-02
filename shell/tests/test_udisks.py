#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise Files against a UDisks2 service on a private D-Bus session."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'shell'))
from udisks import BLOCK, DRIVE, FILESYSTEM, MANAGER, ROOT as BUS_ROOT, SERVICE

DISK = BUS_ROOT + '/block_devices/mock'
DRIVE_PATH = BUS_ROOT + '/drives/mock'
INTERFACES = '''<node>
<interface name="org.freedesktop.DBus.ObjectManager">
 <method name="GetManagedObjects"><arg direction="out" type="a{oa{sa{sv}}}"/></method>
</interface>
<interface name="org.freedesktop.UDisks2.Filesystem">
 <method name="Mount"><arg direction="in" type="a{sv}"/><arg direction="out" type="s"/></method>
 <method name="Unmount"><arg direction="in" type="a{sv}"/></method>
</interface></node>'''


def service(state):
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    mounted = False
    def dispatch(connection, sender, path, interface, method, params, invocation):
        nonlocal mounted
        def value(t, v):
            return GLib.Variant(t, v)
        if method == 'GetManagedObjects':
            block = {'IdUsage': value('s', 'filesystem'), 'IdType': value('s', 'ext4'),
                     'IdLabel': value('s', 'Removable fixture'), 'IdUUID': value('s', 'fixture'),
                     'HintSystem': value('b', False), 'HintIgnore': value('b', False),
                     'Drive': value('o', DRIVE_PATH), 'ReadOnly': value('b', False),
                     'DeviceNumber': value('t', 42), 'Size': value('t', 4194304)}
            fs = {'MountPoints': value('aay', [b'/dev/shm\x00'] if mounted else [])}
            rows = {DRIVE_PATH: {DRIVE: {'Removable': value('b', True)}},
                    DISK: {BLOCK: block, FILESYSTEM: fs},
                    DISK + 'system': {BLOCK: {**block, 'HintSystem': value('b', True)}, FILESYSTEM: fs},
                    DISK + 'fstab': {BLOCK: {**block, 'Configuration': value('a(sa{sv})', [('fstab', {})])}, FILESYSTEM: fs},
                    DISK + 'ignored': {BLOCK: {**block, 'HintIgnore': value('b', True)}, FILESYSTEM: fs}}
            invocation.return_value(value('(a{oa{sa{sv}}})', (rows,)))
        else:
            assert path == DISK
            with (state / 'calls').open('a') as log:
                log.write(json.dumps([method, params.unpack()]) + '\n')
            if (state / 'deny').exists():
                invocation.return_dbus_error(SERVICE + '.Error.NotAuthorized', 'Denied by test policy')
            elif (state / 'busy').exists():
                invocation.return_dbus_error(SERVICE + '.Error.DeviceBusy', 'Test volume busy')
            elif method == 'Mount':
                mounted = True
                invocation.return_value(value('(s)', ('/dev/shm',)))
            else:
                mounted = False
                invocation.return_value(value('()', ()))
    node = Gio.DBusNodeInfo.new_for_xml(INTERFACES)
    bus.register_object(BUS_ROOT, node.interfaces[0], dispatch, None, None)
    bus.register_object(DISK, node.interfaces[1], dispatch, None, None)
    def ready(*args):
        print('ready', flush=True)
    Gio.bus_own_name_on_connection(bus, SERVICE, Gio.BusNameOwnerFlags.NONE, ready, None)
    GLib.MainLoop().run()


def exercise():
    if not os.environ.get('DBUS_SESSION_BUS_ADDRESS'):
        raise SystemExit('Start this test using dbus-run-session')
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        env = dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=os.environ['DBUS_SESSION_BUS_ADDRESS'],
                   XDG_RUNTIME_DIR=name)
        fixture = subprocess.Popen([sys.executable, __file__, '--service', name], env=env, stdout=subprocess.PIPE, text=True)
        try:
            assert fixture.stdout.readline().strip() == 'ready'
            def call(op, row=None, *options, error=None):
                args = [sys.executable, '-B', ROOT/'shell/files.py', '--desktop', op]
                if row:
                    args += ['--volume', row['id'], '--expected-volume-token', row['volume_token']]
                result = subprocess.run(args + list(options), env=env, capture_output=True, text=True, timeout=8)
                data = json.loads(result.stdout)
                if error:
                    assert result.returncode == 1 and data['error']['code'] == error, data
                else:
                    assert result.returncode == 0 and data['ok'], data
                return data
            first = call('inventory')
            assert first['capabilities']['udisks2'] == {'available': True, 'removable_filesystems': 1}
            row, = [r for r in first['volumes'] if r['mount_owner'] == 'udisks2']
            assert row['mountable'] and not row['mounted'] and row['id'].startswith('udisks-')
            call('list', row, error='NOT_MOUNTED')
            call('mount', row, '--mode', 'rw', error='CONFIRM_REQUIRED')
            fake = dict(row, volume_token='stale')
            call('mount', fake, '--mode', 'rw', '--confirm', error='VOLUME_CHANGED')
            call('unmount', first['volumes'][0], error='MOUNT_UNAVAILABLE')
            assert not (work/'calls').exists()
            (work/'deny').touch()
            call('mount', row, '--mode', 'ro', error='NOT_AUTHORIZED')
            (work/'deny').unlink()
            current = call('mount', row, '--mode', 'rw', '--confirm')['volume']
            assert current['mounted'] and current['current_access_mode'] == 'rw' and current['mount_identity']
            assert current['id'] == row['id'] and current['volume_token'] != row['volume_token']
            assert call('stat', current)['entry']['type'] == 'directory'
            call('unmount', row, error='VOLUME_CHANGED')
            (work/'busy').touch()
            call('unmount', current, error='VOLUME_BUSY')
            (work/'busy').unlink()
            assert not call('unmount', current)['volume']['mounted']
            calls = [json.loads(line) for line in (work/'calls').read_text().splitlines()]
            assert calls == [['Mount', [{'options':'ro'}]], ['Mount', [{'options':'rw'}]], ['Unmount',[{}]], ['Unmount',[{}]]], calls
            print(json.dumps({'service':'private D-Bus UDisks2 fixture', 'mounted_real_media':False,
                              'verified':['inventory filters', 'identity', 'RO and RW options',
                                          'polkit error', 'mount readback', 'mounted stat', 'busy', 'unmount readback']}))
        finally:
            fixture.terminate()
            fixture.wait(timeout=4)


if __name__ == '__main__':
    if sys.argv[1:2] != ["--service"]:
        from private_bus import start_private_test
        start_private_test()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--service', type=Path)
    opts = parser.parse_args()
    if opts.service:
        service(opts.service)
    else:
        exercise()
