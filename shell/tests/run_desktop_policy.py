#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compile shared C policy in a temporary directory, then exercise real PTY JSON.

Requires the same compiler/Wayland/xkbcommon development packages as the shell.
Never connects to a compositor, opens a device, launches a login shell, or writes
into the source/build directories. All test files and processes are isolated.
"""
from __future__ import annotations
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
UI = ROOT / 'ui'


def run(arguments, **kwargs):
    subprocess.run([str(value) for value in arguments], check=True, **kwargs)


def clipboard_test(binary, build, env):
    config = build / 'sway-clipboard.conf'
    config.write_text('output * mode 540x960\nseat seat0 fallback true\n')
    env = dict(env, WLR_BACKENDS='headless', WLR_RENDERER='pixman', WLR_LIBINPUT_NO_DEVICES='1')
    for key in ('WAYLAND_DISPLAY', 'SWAYSOCK', 'DISPLAY'):
        env.pop(key, None)
    with subprocess.Popen(['sway', '-c', config], env=env, stderr=subprocess.DEVNULL) as sway:
        try:
            for _ in range(150):
                sockets = [p for p in Path(env['XDG_RUNTIME_DIR']).glob('wayland-*') if p.is_socket()]
                if sockets:
                    break
                if sway.poll() is not None:
                    raise RuntimeError('Isolated clipboard compositor stopped')
                time.sleep(.04)
            env['WAYLAND_DISPLAY'] = sockets[0].name
            run([binary, '--clipboard', 'copy'], env=env)
            assert subprocess.check_output(['wl-paste', '-n'], env=env, timeout=5).decode() == 'З оболонки\n'
            for data, case in [('Інший клієнт\n', 'paste'), ('pending', 'leave'), ('x' * 65537, 'oversize')]:
                run(['wl-copy', '--type', 'text/plain;charset=utf-8'], env=env, input=data.encode(), timeout=6)
                run([binary, '--clipboard', case], env=env, timeout=8)
            print('PASS Wayland clipboard Unicode copy/paste, pending navigation and editor size limit')
        finally:
            sway.terminate()


def main():
    if os.geteuid() == 0:
        raise SystemExit('Run the real desktop-service tests as an ordinary user')
    protocols = Path(subprocess.check_output(['pkg-config', '--variable=pkgdatadir', 'wayland-protocols'], text=True).strip())
    flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'wayland-client', 'xkbcommon', 'pangocairo', 'atk-bridge-2.0', 'atk'], text=True))
    with tempfile.TemporaryDirectory(prefix='mainline-desktop-policy-') as name:
        build = Path(name)
        definitions = (
            ('presentation-time', protocols / 'stable/presentation-time/presentation-time.xml'),
            ('xdg-shell', protocols / 'stable/xdg-shell/xdg-shell.xml'),
            ('wlr-layer-shell', UI / 'wayland-protocols/wlr-layer-shell-unstable-v1.xml'),
            ('wlr-foreign-toplevel', UI / 'wayland-protocols/wlr-foreign-toplevel-management-unstable-v1.xml'),
        )
        sources = []
        for stem, xml in definitions:
            header = build / (stem + '-client-protocol.h')
            source = build / (stem + '-protocol.c')
            run(['wayland-scanner', 'client-header', xml, header])
            run(['wayland-scanner', 'private-code', xml, source])
            sources.append(source)
        binary = build / 'test-desktop-policy'
        # Assertions and behavior matter here; use O0 to avoid optimizing the
        # entire shared renderer for several minutes merely to test its policy.
        run([*shlex.split(os.environ.get('CC', 'cc')), '-std=c11', '-O0', '-Wall', '-Wextra', '-Werror',
             '-Wno-format-truncation', '-DMAINLINE_SHELL', '-I' + str(build), '-I' + str(UI),
             UI / 'test_desktop_policy.c', UI / 'json_min.c', *sources, '-o', binary,
             '-lm', '-pthread', *flags])
        if '--glass' in sys.argv:
            helper = build / 'glass-gpu'
            run([*shlex.split(os.environ.get('CC', 'cc')), '-std=c11', '-O2', '-DMAINLINE_SHELL',
                 UI / 'gpu/glass_gpu.c', '-o', helper, '-ldl', '-lm'])
            run([binary, '--glass', helper])
            return 0
        run([binary, '--typography'])
        if '--typography' in sys.argv:
            return 0
        run([sys.executable, '-B', ROOT / 'shell/tests/test_browser_policy.py', binary])
        if '--browser' in sys.argv:
            return 0
        settings = build / 'config'
        settings.mkdir(mode=0o700)
        run([binary, settings])
        run([sys.executable, "-B", ROOT / "shell/tests/test_radios.py", binary])
        home = build / 'home'
        runtime = build / 'runtime'
        home.mkdir(mode=0o700)
        runtime.mkdir(mode=0o700)
        (home / 'source-folder').mkdir()
        (home / 'source-folder/inside.txt').write_text('inside')
        (home / 'sample.ppm').write_bytes(b'P6\n2 1\n255\n' + bytes.fromhex('ff00000000ff'))
        (home / 'sample.a22xtheme').write_text(json.dumps({
            'format': 1, 'code': 'sample', 'name': 'Sample', 'colors': {
                'bg': '#101214', 'panel': '#1c1f24', 'text': '#f5f5f5', 'muted': '#b0b6c0',
                'accent': '#ffaa44', 'on_accent': '#201000'}}))
        isolated = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(settings),
                        XDG_DATA_HOME=str(build/'xdg-data'), XDG_RUNTIME_DIR=str(runtime), MAINLINE_SHELL_LIBDIR=str(ROOT / 'shell'),
                        DBUS_SYSTEM_BUS_ADDRESS='unix:path=' + str(runtime / 'absent'))
        editor_home = build / 'editor-home'
        (editor_home / 'source-folder').mkdir(parents=True)
        (editor_home / 'source.txt').write_text('original\n')
        (editor_home / 'collision.txt').write_text('untouched\n')
        run([binary, '--save-as'], env=dict(isolated, HOME=str(editor_home)))
        assert (editor_home / 'source.txt').read_text() == 'original\n'
        assert (editor_home / 'collision.txt').read_text() == 'untouched\n'
        assert (editor_home / 'source-folder/копія.txt').read_text() == 'оновлено\n'
        assert (editor_home / 'read-only-copy.txt').read_text() == 'з іншого тому\n'
        if '--save-as' in sys.argv:
            return 0
        run([binary, '--archives'], env=isolated)
        run([sys.executable, '-B', ROOT / 'shell/tests/test_archives.py'])
        run([sys.executable, '-B', ROOT / 'shell/tests/test_trash.py'])
        run([binary, '--photo-theme'], env=isolated)
        if '--player' in sys.argv:
            run(['make', '-C', UI, 'mainline-shell-player'])
            from PIL import Image
            with Image.open(home / 'sample.ppm') as image:
                image.save(home / 'sample.webp', lossless=True)
                image.save(home / 'sample.tiff')
            run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=size=96x64:rate=15',
                 '-t', '12', '-c:v', 'ffv1', home / 'demo.mkv'])
            (home / 'replacement').write_bytes(b'changed path')
            run(['dbus-run-session', '--', binary, '--player'], env=dict(isolated,
                MAINLINE_SHELL_TEST_MPRIS_PROBE=str(ROOT / 'shell/tests/check_local_player.py'),
                MAINLINE_SHELL_PLAYER=str(UI / 'mainline-shell-player')))
        if '--clipboard' in sys.argv:
            clipboard_test(binary, build, isolated)
        environment = dict(os.environ, MAINLINE_SHELL_TEST_PARSER=str(binary))
        run([sys.executable, '-B', ROOT / 'shell/tests/test_services.py'], env=environment)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
