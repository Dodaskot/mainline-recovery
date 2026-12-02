# SPDX-License-Identifier: MIT
"""Removable filesystems from the system UDisks2 ObjectManager."""
import hashlib
import json
import os
from pathlib import Path

from gi.repository import Gio, GLib

from common import ShellError, require

SERVICE = 'org.freedesktop.UDisks2'
ROOT = '/org/freedesktop/UDisks2'
MANAGER = 'org.freedesktop.DBus.ObjectManager'
FILESYSTEM = SERVICE + '.Filesystem'
BLOCK = SERVICE + '.Block'
DRIVE = SERVICE + '.Drive'


def token(fields):
    return hashlib.sha256(json.dumps(fields, sort_keys=True).encode()).hexdigest()


class UDisks:
    def __init__(self):
        try:
            self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
            proxy = Gio.DBusProxy.new_sync(self.bus, Gio.DBusProxyFlags.DO_NOT_LOAD_PROPERTIES |
                                           Gio.DBusProxyFlags.DO_NOT_CONNECT_SIGNALS,
                                           None, SERVICE, ROOT, MANAGER, None)
            self.owner = proxy.get_name_owner()
        except GLib.Error as error:
            raise ShellError('UDISKS_UNAVAILABLE', error.message) from error
        require(self.owner, 'UDISKS_UNAVAILABLE', 'UDisks2 is unavailable on the system bus')

    def call(self, path, interface, method, args=None, *, write=False):
        flags = Gio.DBusCallFlags.ALLOW_INTERACTIVE_AUTHORIZATION if write else Gio.DBusCallFlags.NONE
        try:
            return self.bus.call_sync(self.owner, path, interface, method, args, None,
                                      flags, 120000 if write else 2500, None).unpack()
        except GLib.Error as error:
            remote = Gio.DBusError.get_remote_error(error) or ''
            code = ('VOLUME_BUSY' if remote.endswith('.DeviceBusy') else
                    'NOT_AUTHORIZED' if '.NotAuthorized' in remote else 'UDISKS_ERROR')
            raise ShellError(code, error.message) from error

    def rows(self):
        objects = self.call(ROOT, MANAGER, 'GetManagedObjects')[0]
        rows = []
        for obj, interfaces in sorted(objects.items()):
            fs, block = interfaces.get(FILESYSTEM), interfaces.get(BLOCK)
            if fs is None or not block or block.get('IdUsage') != 'filesystem':
                continue
            drive = objects.get(block.get('Drive'), {}).get(DRIVE, {})
            if (block.get('HintIgnore', True) or block.get('HintSystem', True)
                    or not (drive.get('Removable') or drive.get('MediaRemovable')
                            or drive.get('ConnectionBus') in ('usb', 'ieee1394'))):
                continue
            # UDisks delegates fstab devices to mount(8), which ignores a
            # client's mount options. Keep these out of the RO/RW controls.
            if any(kind == 'fstab' for kind, _ in block.get('Configuration', [])):
                continue
            points = [os.fsdecode(bytes(raw).rstrip(b'\0')) for raw in fs['MountPoints']]
            points = sorted(p for p in points if p.startswith('/'))
            if any(p == '/' or Path.home().is_relative_to(p) for p in points):
                continue
            device = int(block['DeviceNumber'])
            physical = token([self.owner, obj, device, block.get('IdUUID'), block.get('Id'),
                              block.get('Size'), block.get('Drive'), drive.get('Id'),
                              drive.get('TimeDetected'), drive.get('TimeMediaDetected')])
            root = points[0] if points else ''
            fs_ro = bool(block.get('ReadOnly', True))
            identity = None
            free = 0
            can_write = not fs_ro
            fs_mounted_ro = fs_ro
            if root:
                try:
                    info = os.stat(root)
                    space = os.statvfs(root)
                    if os.path.ismount(root):
                        identity = [info.st_dev, info.st_ino]
                    fs_mounted_ro |= bool(space.f_flag & os.ST_RDONLY)
                    can_write = bool(identity and not fs_mounted_ro and os.access(root, os.W_OK))
                    free = space.f_bavail * space.f_frsize
                except OSError:
                    can_write = False
            rows.append(dict(id='udisks-' + token(obj)[:24], label=block.get('IdLabel') or
                             str(drive.get('Model', '')).strip() or Path(obj).name,
                             fs_type=block.get('IdType', ''), mountpoint=root, mounted=bool(points),
                             mountable=not points, mount_owner='udisks2', read_only=not can_write,
                             write_supported=can_write, access_modes=['ro'] if fs_ro else ['ro', 'rw'],
                             available_access_modes=[] if points else (['ro'] if fs_ro else ['ro','rw']),
                             current_access_mode=('ro' if fs_mounted_ro else 'rw') if points else '',
                             format_supported=False, size_bytes=block.get('Size', 0), free_bytes=free,
                             reason='Unmount to change the access mode.' if root else '',
                             volume_token=token([physical, points, identity, can_write, fs_mounted_ro]),
                             object_path=obj, physical_volume_token=physical, mount_identity=identity))
        return rows

    def change(self, vol, mount, mode, confirm):
        if mount:
            require(mode in ('ro', 'rw') and mode in vol['available_access_modes'],
                    'MOUNT_UNAVAILABLE', 'Refresh the removable volume and choose an available access mode')
            require(mode == 'ro' or confirm, 'CONFIRM_REQUIRED', 'Confirm the read and write mount')
            args = {'options': GLib.Variant('s', mode)}
            reply = self.call(vol['object_path'], FILESYSTEM, 'Mount', GLib.Variant('(a{sv})', (args,)), write=True)
        else:
            require(vol['mounted'], 'NOT_MOUNTED', 'The removable volume is already unmounted')
            self.call(vol['object_path'], FILESYSTEM, 'Unmount', GLib.Variant('(a{sv})', ({},)), write=True)
        current = next((row for row in self.rows() if row['id'] == vol['id']), None)
        require(current and current['physical_volume_token'] == vol['physical_volume_token'] and
                current['mounted'] == mount, 'VOLUME_CHANGED', 'Refresh to check the current removable volume')
        if mount:
            require(current['mount_identity'] and current['mountpoint'] == reply[0] and
                    current['current_access_mode'] == mode, 'MOUNT_MODE_UNCONFIRMED',
                    'UDisks2 returned a mount but its path or access mode could not be confirmed')
        return current
