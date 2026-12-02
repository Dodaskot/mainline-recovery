#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Inspect Sway outputs and supervise a temporary, confirmed scale change."""
import fcntl
import json
import math
import os
import tempfile
from dataclasses import dataclass
from pathlib import Path
import re
import select
import signal
import socket
import struct
import subprocess
import sys
import time


PREVIEW_SECONDS = 15
ERRORS = (OSError, ValueError, RuntimeError, subprocess.SubprocessError)


def peer(path):
    with socket.socket(socket.AF_UNIX) as connection:
        connection.settimeout(1)
        connection.connect(str(path))
        return struct.unpack('3i', connection.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))[:2]


def mode_of(mode):
    if not mode:
        return None
    return (mode['width'], mode['height'], mode['refresh'])


def mode_text(mode):
    if not mode:
        return ''
    dimensions = f'{mode[0]} × {mode[1]}'
    return f'{dimensions} · {mode[2]/1000:g} Hz' if mode[2] else dimensions


def mode_key(mode):
    return 'x'.join(str(i) for i in mode) if mode else '-'


def preferred_modes():
    helper = Path(os.environ.get('MAINLINE_SHELL_LIBDIR', '/usr/lib/mainline-shell'))/'mainline-shell-output-modes'
    try:
        proc = subprocess.run([helper], capture_output=True, text=True, timeout=2, check=True)
    except FileNotFoundError:
        pass
    else:
        result = {}
        for line in proc.stdout.splitlines():
            name, width, height, refresh = line.split('\t')
            result[name] = (int(width), int(height), int(refresh))
        return result

    # Development and older installations can use the external client.
    # Noble's wlr-randr predates --json. This output comes from the Wayland
    # output-management protocol's preferred flag, which Sway IPC omits.
    proc = subprocess.run(['wlr-randr'], capture_output=True, text=True, timeout=2,
                          env=dict(os.environ, LC_ALL='C'), check=True)
    result = {}
    name = None
    for line in proc.stdout.splitlines():
        if line and not line[0].isspace():
            name = line.split(' ', 1)[0]
        elif name and 'preferred' in line:
            match = re.match(r'\s+(\d+)x(\d+) px, ([0-9.]+) Hz.*\bpreferred\b', line)
            if match:
                result[name] = (int(match[1]), int(match[2]), round(float(match[3])*1000))
    return result


@dataclass
class Preview:
    identity: tuple
    kind: str
    old: object
    target: object
    policy: str
    deadline: float


def settings_dir():
    return Path(os.environ.get('XDG_CONFIG_HOME') or Path.home()/'.config')/'mainline-shell'


def saved_states():
    try:
        with (settings_dir()/'displays.json').open() as stream:
            states = json.load(stream)
        if not isinstance(states, dict):
            raise ValueError('Invalid display settings file')
        return states
    except FileNotFoundError:
        return {}


def save_output(identity, key, value):
    directory = settings_dir()
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    with (directory/'displays.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        states = saved_states()
        states.setdefault(json.dumps(identity[1:]), {})[key] = value
        with tempfile.NamedTemporaryFile(mode='w', dir=directory, delete=False) as update:
            try:
                json.dump(states, update)
                update.flush()
                os.fsync(update.fileno())
                os.replace(update.name, directory/'displays.json')
            finally:
                Path(update.name).unlink(missing_ok=True)


class Displays:
    def __init__(self):
        self.runtime = Path(os.environ['XDG_RUNTIME_DIR'])
        self.ipc = os.environ.get('SWAYSOCK', '')
        wayland = os.environ.get('WAYLAND_DISPLAY', 'wayland-0')
        self.owner = peer(self.runtime / wayland)
        if not self.ipc or self.owner[1] != os.getuid() or peer(self.ipc) != self.owner:
            raise ValueError('This Wayland display has no matching Sway session')
        self.selected = None
        self.pending = None
        self.lock = None
        self.notice = ''
        self.picker = None
        self.catalog = None
        self.preferred = {}

    def sway(self, kind, *args):
        if peer(self.ipc) != self.owner:
            raise ValueError('The Sway session changed')
        proc = subprocess.run(['swaymsg', '-s', self.ipc, '-rt', kind, *args],
                              capture_output=True, timeout=2, check=True)
        return json.loads(proc.stdout)

    def outputs(self):
        return [o for o in self.sway('get_outputs') if o.get('active') and not o.get('non_desktop')]

    @staticmethod
    def identity(output):
        return tuple(output.get(key) for key in ('id', 'name', 'make', 'model', 'serial'))

    def modes(self, output):
        return list(dict.fromkeys(mode_of(m) for m in output.get('modes', [])))

    def preferred_for(self, output, modes):
        signature = (self.identity(output), tuple(modes))
        if self.catalog != signature:
            try:
                self.preferred = preferred_modes() if modes else {}
            except ERRORS:
                self.preferred = {}
            self.catalog = signature
            self.picker = mode_of(output.get('current_mode'))
        preferred = self.preferred.get(output['name'])
        return preferred if preferred in modes else None

    @staticmethod
    def value(output, kind):
        return output['scale'] if kind == 'scale' else mode_of(output.get('current_mode'))

    @staticmethod
    def equal(kind, a, b):
        return math.isclose(a, b, abs_tol=.0001) if kind == 'scale' else a == b

    def write(self, output, kind, value):
        name = output['name']
        if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]*', name):
            raise ValueError('This output name cannot be addressed safely')
        if kind == 'mode':
            if value not in self.modes(output):
                raise ValueError('The driver no longer advertises this display mode')
            setting = f'mode {value[0]}x{value[1]}@{value[2]/1000:.3f}Hz'
        else:
            setting = f'scale {value:.8f}'
        result = self.sway('command', f'output {name} {setting}')
        if not result or not all(item.get('success') for item in result):
            raise ValueError('Sway declined the display change')
        until = time.monotonic() + 3
        while time.monotonic() < until:
            actual = next((o for o in self.outputs() if self.identity(o) == self.identity(output)), None)
            if actual and self.equal(kind, self.value(actual, kind), value):
                return
            time.sleep(.06)
        raise ValueError('Sway did not report the requested display setting')

    def finish(self, keep=False):
        if self.pending is None:
            return
        preview = self.pending
        current = next((o for o in self.outputs() if self.identity(o) == preview.identity), None)
        if not current or not self.equal(preview.kind, self.value(current, preview.kind), preview.target):
            self.notice = 'Output changed outside Display settings'
        elif keep:
            value = 'preferred' if preview.policy == 'preferred' else preview.target
            save_output(preview.identity, preview.kind, value)
            self.notice = 'Display setting saved'
        else:
            self.write(current, preview.kind, preview.old)
            self.notice = 'Previous display setting restored'
        self.picker = None
        self.pending = None
        self.lock.close()
        self.lock = None

    def snapshot(self):
        outputs = self.outputs()
        current = next((o for o in outputs if self.identity(o) == self.selected), None)
        if current is None and outputs:
            current = next((o for o in outputs if o.get('focused')), outputs[0])
        self.selected = self.identity(current) if current else None
        if self.pending and (time.monotonic() >= self.pending.deadline or self.pending.identity != self.selected
                             or not self.equal(self.pending.kind, self.value(current, self.pending.kind), self.pending.target)):
            self.finish()
            return self.snapshot()
        state = {'count': len(outputs), 'notice': self.notice}
        if current:
            mode, rect = self.value(current, 'mode'), current['rect']
            modes = self.modes(current)
            preferred = self.preferred_for(current, modes)
            if self.picker not in modes:
                self.picker = mode if mode in modes else (modes[0] if modes else None)
            state.update(id=current['id'], name=current['name'], index=outputs.index(current) + 1,
                         model=' '.join(s for s in (current.get('make'), current.get('model')) if s and s != 'Unknown'),
                         mode=mode_text(mode), mode_count=len(modes), mode_current=mode_key(mode),
                         mode_pick=mode_key(self.picker), choice=mode_text(self.picker),
                         can_mode=bool(modes and mode in modes), can_prefer=bool(preferred and mode in modes),
                         preferred=self.picker is not None and self.picker == preferred,
                         logical=f"{rect['width']} × {rect['height']}", scale_units=round(current['scale']*10000))
        if self.pending:
            state['seconds'] = max(1, math.ceil(self.pending.deadline - time.monotonic()))
        return state

    def command(self, words):
        if words == ['read']:
            return
        if len(words) != 5:
            raise ValueError('Invalid display request')
        op, expected, scale_units, mode_current, mode_pick = words
        state = self.snapshot()
        if not state.get('id') or state['id'] != int(expected) or state['scale_units'] != int(scale_units):
            raise ValueError('The selected output changed; refresh and try again')
        if state['mode_current'] != mode_current or state['mode_pick'] != mode_pick:
            raise ValueError('Available display modes changed')
        if self.pending:
            if op not in ('keep', 'revert'):
                raise ValueError('Confirm or revert the pending scale first')
            self.finish(keep=op == 'keep')
            return
        outputs = self.outputs()
        current = next((o for o in outputs if self.identity(o) == self.selected), None)
        if not current or round(current['scale']*10000) != int(scale_units):
            raise ValueError('The selected output changed')
        if op in ('prev', 'next'):
            self.selected = self.identity(outputs[(outputs.index(current) + (1 if op == 'next' else -1)) % len(outputs)])
            self.notice = ''
            return
        kind = 'scale' if op in ('smaller', 'larger') else 'mode'
        old = self.value(current, kind)
        if kind == 'mode':
            modes = self.modes(current)
            preferred = self.preferred_for(current, modes)
            if old not in modes or not modes:
                raise ValueError('The compositor did not advertise switchable modes')
            if op in ('prev-mode', 'next-mode'):
                self.picker = modes[(modes.index(self.picker) + (1 if op == 'next-mode' else -1)) % len(modes)]
                return
            if op not in ('preferred', 'set-mode'):
                raise ValueError('Unknown display action')
            target = preferred if op == 'preferred' else self.picker
            if target not in modes:
                raise ValueError('No preferred mode was advertised')
        else:
            target = (math.ceil(old*4-.0001)-1 if op == 'smaller' else math.floor(old*4+.0001)+1)/4
            target = min(4, max(.5, target))
            if self.equal('scale', target, old):
                raise ValueError('Preview scales range from 50% to 400%')
        lock_path = self.runtime / f'mainline-display-{self.owner[0]}-{current["id"]}.lock'
        lock = os.fdopen(os.open(lock_path, os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600), 'r+')
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            fresh = next((o for o in self.outputs() if self.identity(o) == self.selected), None)
            if not fresh or not self.equal(kind, self.value(fresh, kind), old):
                raise ValueError('The selected output changed')
        except BlockingIOError as error:
            lock.close()
            raise ValueError('Another display preview is already open for this output') from error
        except BaseException:
            lock.close()
            raise
        self.lock = lock
        self.pending = Preview(self.selected, kind, old, target, op, time.monotonic() + PREVIEW_SECONDS)
        self.notice = ''
        try:
            self.write(current, kind, target)
            if kind == 'mode':
                self.picker = target
        except BaseException:
            self.finish()
            raise


def restore_session():
    if os.environ.get('MAINLINE_SHELL_SESSION') != '1':
        return
    displays = Displays()
    states = saved_states()
    for output in displays.outputs():
        saved = states.get(json.dumps(displays.identity(output)[1:]), {})
        modes = displays.modes(output)
        choice = saved.get('mode', 'preferred')
        mode = displays.preferred_for(output, modes) if choice == 'preferred' else tuple(choice) if isinstance(choice, list) else None
        if mode in modes and mode != displays.value(output, 'mode'):
            try:
                displays.write(output, 'mode', mode)
            except ERRORS as error:
                print(f'Display mode: {error}', file=sys.stderr)
        scale = saved.get('scale')
        if isinstance(scale, (int, float)) and .5 <= scale <= 4 and not displays.equal('scale', scale, output['scale']):
            try:
                displays.write(output, 'scale', scale)
            except ERRORS as error:
                print(f'Display scale: {error}', file=sys.stderr)


def serve(channel):
    displays = None
    last = None
    force = True
    try:
        while True:
            try:
                if displays is None:
                    displays = Displays()
                state = displays.snapshot()
            except ERRORS as error:
                state = {'count': 0, 'notice': str(error)}
            packet = json.dumps(state, ensure_ascii=False).encode()
            if force or last != packet:
                channel.send(packet)
                last = packet
            force = False
            if select.select([channel], [], [], 1 if displays and displays.pending else 2)[0]:
                request = channel.recv(128)
                if not request:
                    break
                if displays:
                    try:
                        displays.command(request.decode('ascii').split())
                    except ERRORS as error:
                        displays.notice = str(error)
                force = True
    except (BrokenPipeError, ConnectionResetError):
        pass
    finally:
        if displays and displays.pending:
            displays.finish()


def stop_worker(_signum, _frame):
    raise SystemExit(0)


if __name__ == '__main__' and sys.argv[1:] == ['--socket']:
    signal.signal(signal.SIGTERM, stop_worker)
    with socket.socket(fileno=0) as channel:
        serve(channel)
elif __name__ == '__main__' and sys.argv[1:] == ['--restore']:
    try:
        restore_session()
    except ERRORS as error:
        print(f'Display settings unavailable: {error}', file=sys.stderr)
