#!/usr/bin/python3
# SPDX-License-Identifier: MIT
"""The recovery's logs kept on the SD card (or a USB drive) while it runs, so that they outlive a freeze and the
restart after it (2026-11-30, a tester, #19: «we need a mechanism to retain logs»; the screen froze twice, Power
restarted the phone, and the logs, kept in memory under /run, were gone with it).

Every INTERVAL seconds, when something changed, the tails of the recovery's logs and of the kernel's are copied into
A22xLogs/<start>-<boot id>/ on a removable volume already mounted for writing. Nothing is mounted here: a card the
recovery did not mount (the default mounts it for writing at start) gets nothing. The storage lease is taken shared
and without waiting, as the Files page's work: a round is skipped while a volume is formatted or the like. The newest
KEEP starts are kept; older folders of A22xLogs are removed. The logs stay on the card for the owner to read or
attach; a diagnostic export takes the previous start's as well (management.py).

    logkeep.py run          (the loop; init starts it in the background)
    logkeep.py save         (one round; prints one JSON result)
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

from operation_lock import DEVICE_LOCK, operation_lock

RUN = Path('/run/a22x-recovery')
FOLDER = 'A22xLogs'
INTERVAL = 20
KEEP = 5
TAIL = 512 * 1024          # bytes of each log kept, its end
KERNEL_TAIL = 256 * 1024
# What is copied: the recovery's own logs (the same allowlist as a diagnostic export's)
NAMES = ('boot.json', 'ui.log', 'ui.stdout', 'media-service.log', 'display.log', 'maintenance.log',
         'diagnostics.log', 'media/a22x-media.log', 'media/bluealsa.log', 'media/bluetoothd.log')
REMOVABLE = re.compile(r'/dev/(mmcblk1p\d+|sd[a-z]+\d*)$')   # the SD card's partitions, a USB drive's
OURS = re.compile(r'\d{8}-\d{6}-[0-9a-f]{8}$')
MAC = re.compile(rb'(?i)(?<![0-9a-f])[0-9a-f]{2}([:_])(?:[0-9a-f]{2}\1){4}([0-9a-f]{2})(?![0-9a-f])')


def unescape(field):
    return re.sub(r'\\([0-7]{3})', lambda m: chr(int(m.group(1), 8)), field)


def destinations(mountinfo='/proc/self/mountinfo', volumes='/mnt/volumes'):
    """Mount points under VOLUMES of removable volumes mounted for writing, in name order."""
    found = []
    try:
        lines = Path(mountinfo).read_text().splitlines()
    except OSError:
        return found
    for line in lines:
        head, _, tail = line.partition(' - ')
        fields, rest = head.split(), tail.split()
        if len(fields) < 6 or len(rest) < 2:
            continue
        point, options, source = unescape(fields[4]), fields[5].split(','), rest[1]
        if point.startswith(volumes.rstrip('/') + '/') and 'rw' in options and REMOVABLE.search(source):
            found.append(point)
    return sorted(set(found))


def tail(path, limit):
    try:
        with open(path, 'rb') as f:
            size = os.fstat(f.fileno()).st_size
            if size > limit:
                f.seek(size - limit)
            return f.read(limit)
    except OSError:
        return None


def kernel_log(limit=KERNEL_TAIL):
    try:
        out = subprocess.run(['/bin/busybox', 'dmesg'], capture_output=True, timeout=5).stdout
    except (OSError, subprocess.SubprocessError):
        return None
    return out[-limit:]


def gather(run=RUN, kernel=kernel_log):
    """{name: bytes} of what is kept; Bluetooth addresses keep only their last byte."""
    items = {}
    for name in NAMES:
        data = tail(run / name, TAIL)
        if data is not None:
            items[name.replace('/', '-')] = MAC.sub(lambda m: (b'XX' + m.group(1)) * 5 + m.group(2), data)
    data = kernel()
    if data:
        items['dmesg.txt'] = data
    # the interrupts counted so far: whether the touchscreen still reports touches when the screen seems frozen
    data = tail('/proc/interrupts', 64 * 1024)
    if data:
        items['interrupts.txt'] = data
    return items


def boot_folder(run=RUN, clock=time.time):
    """<start>-<boot id's first 8>: the start's own folder, named once per start."""
    try:
        boot = json.loads((run / 'boot.json').read_text())['boot_id']
    except (OSError, ValueError, KeyError, TypeError):
        boot = Path('/proc/sys/kernel/random/boot_id').read_text().strip()
    boot = re.sub(r'[^0-9a-f]', '', boot.lower())[:8].ljust(8, '0')
    try:
        uptime = float(Path('/proc/uptime').read_text().split()[0])
    except (OSError, ValueError, IndexError):
        uptime = 0.0
    start = time.strftime('%Y%m%d-%H%M%S', time.localtime(clock() - uptime))
    return f'{start}-{boot}'


def write(folder, items):
    folder.mkdir(parents=True, exist_ok=True)
    for name, data in items.items():
        temporary = folder / ('.' + name + '.new')
        with open(temporary, 'wb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(temporary, folder / name)


def tidy(root, keep=KEEP, current=None):
    """Only the newest KEEP of this tool's folders stay (the current start's always)."""
    ours = sorted((p for p in root.iterdir() if p.is_dir() and OURS.fullmatch(p.name)), key=lambda p: p.name)
    removed = []
    for old in ours[:-keep] if len(ours) > keep else []:
        if old.name != current:
            shutil.rmtree(old, ignore_errors=True)
            removed.append(old.name)
    return removed


def save(run=RUN, places=None, lock=DEVICE_LOCK, mode='device', state=None, kernel=kernel_log, folder_name=None):
    places = destinations() if places is None else places
    if not places:
        return {'saved': False, 'reason': 'no removable volume mounted for writing'}
    items = gather(run, kernel)
    signature = hashlib.sha256(b''.join(k.encode() + hashlib.sha256(v).digest() for k, v in sorted(items.items()) if k not in ('dmesg.txt', 'interrupts.txt'))).hexdigest()
    state = state or run / 'logkeep.json'
    try:
        last = json.loads(Path(state).read_text())
    except (OSError, ValueError):
        last = {}
    name = folder_name or last.get('folder') or boot_folder(run)
    if last.get('signature') == signature and last.get('place') == places[0]:
        return {'saved': False, 'reason': 'unchanged', 'folder': name}
    try:
        with operation_lock(lock, mode, shared=True):
            root = Path(places[0]) / FOLDER
            write(root / name, items)
            removed = tidy(root, current=name)
            os.sync()
    except (BlockingIOError, PermissionError) as error:
        return {'saved': False, 'reason': 'storage busy: ' + type(error).__name__, 'folder': name}
    except OSError as error:
        return {'saved': False, 'reason': 'not written: ' + (error.strerror or type(error).__name__), 'folder': name}
    try:
        Path(state).write_text(json.dumps({'signature': signature, 'place': places[0], 'folder': name}))
    except OSError:
        pass
    return {'saved': True, 'place': places[0], 'folder': name, 'files': sorted(items), 'removed': removed}


def previous(places=None, current=None):
    """The folder of the newest start before this one, on the first volume that has one (for an export)."""
    places = destinations() if places is None else places
    for place in places:
        root = Path(place) / FOLDER
        try:
            ours = sorted((p for p in root.iterdir() if p.is_dir() and OURS.fullmatch(p.name)), key=lambda p: p.name)
        except OSError:
            continue
        older = [p for p in ours if p.name != current]
        if older:
            return older[-1]
    return None


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('run', 'save'))
    args = parser.parse_args(argv)
    if args.command == 'save':
        print(json.dumps(save()))
        return 0
    while True:
        try:
            result = save()
            if result.get('saved') is False and result.get('reason', '').startswith('not written'):
                print('logkeep:', result['reason'], file=sys.stderr, flush=True)
        except Exception as error:  # the loop outlives any one round
            print('logkeep:', type(error).__name__, error, file=sys.stderr, flush=True)
        time.sleep(INTERVAL)


if __name__ == '__main__':
    sys.exit(main())
