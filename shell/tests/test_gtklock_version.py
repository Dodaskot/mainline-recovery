#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Lock a private headless Sway output with the installed gtklock ABI and tap its masked entry."""
import argparse
from contextlib import closing
import ctypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from private_bus import start_private_test
from test_sway_session import ROOT, VirtualPointer, verify_lock_key_input, wait_for


def exercise(libdir, out, width, height, ukrainian):
    runtime = Path(os.environ['XDG_RUNTIME_DIR'])
    config = runtime / 'sway.conf'
    config.write_text(f'xwayland disable\noutput * mode {width}x{height}\nseat seat0 fallback true\n')
    if ukrainian:
        prefs = Path(os.environ['XDG_CONFIG_HOME']) / 'mainline-shell/settings.json'
        prefs.parent.mkdir(parents=True, exist_ok=True)
        prefs.write_text(json.dumps({'language': 1}))
    env = dict(os.environ, WLR_BACKENDS='headless', WLR_RENDERER='pixman', WLR_LIBINPUT_NO_DEVICES='1',
               GDK_BACKEND='wayland', XDG_CURRENT_DESKTOP='sway', MAINLINE_SHELL_ANDROID_PREVIEW='0',
               DBUS_SYSTEM_BUS_ADDRESS=f'unix:path={runtime}/absent-system')
    version = subprocess.check_output(['gtklock', '--version'], env=env, text=True).strip()
    major = int(version.rsplit('v', 1)[1].split('.')[0])
    assert major in (4, 5), version
    module = 'lock-keyboard-4.so' if major == 4 else 'lock-keyboard.so'
    # Adopt daemonized descendants so the mapped library can be attributed to
    # this test's own locker without searching any other session's processes.
    assert ctypes.CDLL(None).prctl(36, 1, 0, 0, 0) == 0  # PR_SET_CHILD_SUBREAPER
    with (out / 'sway.log').open('w') as sway_log, subprocess.Popen(['sway', '-c', config], env=env, stderr=sway_log) as sway:
        try:
            env['WAYLAND_DISPLAY'] = wait_for(lambda: next((s.name for s in runtime.glob('wayland-*') if s.is_socket()), None), 'private display', sway)
            with closing(VirtualPointer(runtime, env)) as pointer:
                subprocess.run([sys.executable, '-B', ROOT / 'shell/tests/test_lock_keyboard.py', libdir / module], env=env, check=True)
                trace = out / 'lock-protocol.log'
                with trace.open('w') as log:
                    response = subprocess.run([sys.executable, '-Bc', 'import json, locker; print(json.dumps(locker.lock()))'],
                                              env=dict(env, WAYLAND_DEBUG='client'), cwd=libdir,
                                              stdout=subprocess.PIPE, stderr=log, text=True, timeout=15, check=True)
                assert json.loads(response.stdout)['backend'] == 'gtklock'
                wait_for(lambda: any('ext_session_lock_v1' in line and '.locked()' in line for line in trace.read_text().splitlines()),
                         'compositor locked', sway)

                def loaded():
                    for pid in Path(f'/proc/self/task/{os.getpid()}/children').read_text().split():
                        try:
                            lines = Path(f'/proc/{pid}/maps').read_text().splitlines()
                        except (FileNotFoundError, PermissionError):
                            continue
                        if any(line.endswith(str((libdir / module).resolve())) for line in lines):
                            return int(pid)
                    return None

                pid = wait_for(loaded, 'matching keyboard module in the locker process', sway)

                def snap(name):
                    subprocess.run(['grim', '-o', 'HEADLESS-1', out / name], env=env, check=True)

                time.sleep(.25)
                snap('locked.png')
                geometry = verify_lock_key_input(out, pointer, snap, [0x0e1013, 0x191c21, 0xf4f5f7, 0xff9a4b, 0x2b1605])
                assert geometry['numeric_row_width'] >= min(width * .65, 600), geometry
                if width < height:
                    ipc = next(runtime.glob('sway-ipc*.sock'))
                    for mode, name in [('680x360', 'rotated-landscape.png'), (f'{width}x{height}', 'rotated-portrait.png')]:
                        subprocess.run(['swaymsg', '-s', str(ipc), '-q', 'output HEADLESS-1 mode ' + mode], env=env, check=True)
                        time.sleep(.5)
                        snap(name)
                        # A too-large lock widget can commit the old minimum
                        # buffer size. Sway rejects that buffer and the client.
                        assert loaded() == pid and 'Protocol error' not in trace.read_text(), mode
                (out / 'result.json').write_text(json.dumps({'gtklock': version, 'module': module, 'pid': pid,
                    'protocol': 'ext_session_lock_v1.locked', 'masked_pointer_keys': 3, 'geometry': geometry}, indent=2) + '\n')
        finally:
            sway.terminate()
    print(f'PASS {version}, {module}, compositor lock and masked pointer input')


if __name__ == '__main__':
    start_private_test()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--size', default='540x960', help='Logical dimensions of the private Sway output')
    parser.add_argument('--ukrainian', action='store_true', help='Use the explicit Ukrainian shell preference')
    parser.add_argument('--libdir', type=Path, help='Staged shell library directory containing both ABI modules')
    parser.add_argument('--artifacts', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        out = args.artifacts or Path(temp) / 'artifacts'
        out.mkdir(parents=True, exist_ok=True)
        libdir = args.libdir
        if libdir is None:
            libdir = Path(temp) / 'lib'
            libdir.mkdir()
            for name in ('common.py', 'locker.py'):
                shutil.copyfile(ROOT / 'shell' / name, libdir / name)
            shutil.copyfile(ROOT / 'shell/session/lock.ui', libdir / 'lock.ui')
            for name in ('lock-keyboard.so', 'lock-keyboard-4.so'):
                shutil.copyfile(ROOT / 'ui' / ('mainline-' + name), libdir / name)
        width, height = map(int, args.size.split('x'))
        exercise(libdir.resolve(), out.resolve(), width, height, args.ukrainian)
