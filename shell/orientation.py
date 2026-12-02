#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rotate the dedicated Sway session's internal display using SensorProxy."""
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys

from gi.repository import Gio, GLib

from common import atomic_json, private_directory

SERVICE = 'net.hadess.SensorProxy'
PATH = '/net/hadess/SensorProxy'
ANGLES = {'normal': 0, 'right-up': 90, 'bottom-up': 180, 'left-up': 270}


def config_file():
    config = os.environ.get('XDG_CONFIG_HOME', '')
    root = Path(config) if os.path.isabs(config) else Path.home() / '.config'
    return private_directory(root / 'mainline-shell') / 'orientation.json'


def enabled():
    try:
        return json.loads(config_file().read_text()).get('enabled') is True
    except (OSError, ValueError, AttributeError):
        return False


def session_state():
    path = os.environ.get('MAINLINE_SHELL_ROTATION_STATE')
    if not path:
        return None
    try:
        state = json.loads(Path(path).read_text())
        if state['available']:
            return {'enabled': enabled(), 'output': state['output'], 'orientation': state['orientation']}
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return None


def select_output(outputs, requested):
    candidates = []
    for output in outputs:
        name = output['name']
        if not re.fullmatch(r'[A-Za-z0-9._-]+', name):
            continue
        matches = name == requested if requested else re.fullmatch(r'(?:DSI|eDP|LVDS)-[0-9]+', name)
        if not matches:
            continue
        if output.get('active') and output.get('power', True):
            candidates.append(output)
    return candidates[0] if len(candidates) == 1 else None


class Orientation:
    def __init__(self):
        self.sensor = None
        self.claimed = False
        self.base = {}
        self.last = None

    def claim(self, want):
        if self.claimed != want:
            method = 'ClaimAccelerometer' if want else 'ReleaseAccelerometer'
            self.sensor.call_sync(method, None, Gio.DBusCallFlags.NONE, 1500, None)
            self.claimed = want

    def update(self, *_):
        state = {'available': False, 'output': '', 'orientation': None}
        try:
            if self.sensor is not None:
                present = self.sensor.get_cached_property('HasAccelerometer')
                output = None
                if present and present.unpack():
                    result = subprocess.run(['swaymsg', '-rt', 'get_outputs'], check=True,
                                            capture_output=True, timeout=2, text=True)
                    output = select_output(json.loads(result.stdout), os.environ.get('MAINLINE_SHELL_ROTATION_OUTPUT'))
                self.claim(bool(output) and enabled())
                if output:
                    name = output['name']
                    actual = str(output['transform']).replace('normal', '0')
                    orientation = self.sensor.get_cached_property('AccelerometerOrientation')
                    reading = orientation.unpack() if self.claimed and orientation else None
                    state.update(available=actual in ('0','90','180','270'), output=name, orientation=reading)
                    if state['available']:
                        if name not in self.base:
                            self.base[name] = int(actual)
                        if reading in ANGLES:
                            target = (self.base[name] + ANGLES[reading]) % 360
                            if target != int(actual):
                                subprocess.run(['swaymsg', '-q', 'output', name, 'transform', str(target)],
                                               check=True, timeout=2)
        except (GLib.Error, OSError, subprocess.SubprocessError, ValueError, KeyError) as error:
            print('mainline-shell orientation:', error, file=sys.stderr)
        if state != self.last:
            atomic_json(Path(os.environ['MAINLINE_SHELL_ROTATION_STATE']), state)
            self.last = state

    def appeared(self, bus, _name, owner):
        self.sensor = Gio.DBusProxy.new_sync(bus, Gio.DBusProxyFlags.DO_NOT_AUTO_START,
                                              None, owner, PATH, SERVICE, None)
        self.sensor.connect('g-properties-changed', self.update)
        self.update()

    def vanished(self, *_):
        self.sensor = None
        self.claimed = False
        self.update()


def main():
    monitor = Orientation()
    loop = GLib.MainLoop()
    os.environ.setdefault("GIO_USE_VFS", "local")
    config = config_file()
    watcher = Gio.File.new_for_path(str(config.parent)).monitor_directory(Gio.FileMonitorFlags.NONE, None)
    def config_changed(_monitor, file, other, _event):
        if any(f and f.get_path() == str(config) for f in (file, other)):
            monitor.update()
    watcher.connect('changed', config_changed)
    watch = Gio.bus_watch_name(Gio.BusType.SYSTEM, SERVICE, Gio.BusNameWatcherFlags.AUTO_START,
                               monitor.appeared, monitor.vanished)
    events = subprocess.Popen(['swaymsg', '-mrt', 'subscribe', '["output","shutdown"]'], stdout=subprocess.PIPE, bufsize=0)
    def output_changed(_fd, condition):
        if condition & (GLib.IO_HUP | GLib.IO_ERR) or not events.stdout.readline():
            loop.quit()
            return False
        monitor.update()
        return True
    GLib.io_add_watch(events.stdout.fileno(), GLib.IO_IN | GLib.IO_HUP | GLib.IO_ERR, output_changed)
    for sig in (signal.SIGTERM, signal.SIGINT):
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, sig, lambda: (loop.quit(), False)[1])
    try:
        loop.run()
    finally:
        if monitor.claimed:
            try: monitor.claim(False)
            except GLib.Error: pass
        Gio.bus_unwatch_name(watch)
        watcher.cancel()
        events.terminate()
        events.wait()
        Path(os.environ['MAINLINE_SHELL_ROTATION_STATE']).unlink(missing_ok=True)


if __name__ == '__main__':
    main()
