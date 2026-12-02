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

ROOT = Path(__file__).resolve().parents[2]
UI = ROOT / 'ui'


def run(arguments, **kwargs):
    subprocess.run([str(value) for value in arguments], check=True, **kwargs)


def main():
    if os.geteuid() == 0:
        raise SystemExit('Run the real desktop-service tests as an ordinary user')
    protocols = Path(subprocess.check_output(['pkg-config', '--variable=pkgdatadir', 'wayland-protocols'], text=True).strip())
    flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'wayland-client', 'xkbcommon'], text=True))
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
        settings = build / 'config'
        settings.mkdir(mode=0o700)
        run([binary, settings])
        home = build / 'home'
        runtime = build / 'runtime'
        home.mkdir(mode=0o700)
        runtime.mkdir(mode=0o700)
        (home / 'sample.ppm').write_bytes(b'P6\n2 1\n255\n' + bytes.fromhex('ff00000000ff'))
        (home / 'sample.a22xtheme').write_text(json.dumps({
            'format': 1, 'code': 'sample', 'name': 'Sample', 'colors': {
                'bg': '#101214', 'panel': '#1c1f24', 'text': '#f5f5f5', 'muted': '#b0b6c0',
                'accent': '#ffaa44', 'on_accent': '#201000'}}))
        isolated = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(settings),
                        XDG_RUNTIME_DIR=str(runtime), MAINLINE_SHELL_LIBDIR=str(ROOT / 'shell'),
                        DBUS_SYSTEM_BUS_ADDRESS='unix:path=' + str(runtime / 'absent'))
        run([binary, '--photo-theme'], env=isolated)
        environment = dict(os.environ, MAINLINE_SHELL_TEST_PARSER=str(binary))
        run([sys.executable, '-B', ROOT / 'shell/tests/test_services.py'], env=environment)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
