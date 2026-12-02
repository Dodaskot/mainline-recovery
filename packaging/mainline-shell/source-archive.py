#!/usr/bin/env python3
"""Make a deterministic, explicitly scoped source archive of the desktop port."""
# SPDX-License-Identifier: MIT
from __future__ import annotations
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[2]
VERSION = (ROOT / 'packaging/mainline-shell/VERSION').read_text().strip()

def selected(name: str) -> bool:
    p = Path(name)
    if any(part.startswith('.') for part in p.parts):
        return name in ('.github/workflows/mainline-shell.yml', 'packaging/mainline-shell/aur/.SRCINFO')
    if name in ('archive_members.py', 'file_types.py', 'media/a22x_media.c', 'LICENSE', 'terminal.py', 'theme_codec.py', 'operation_lock.py', 'keys/archlinuxarm.asc'):
        return True
    if name.startswith('packaging/mainline-shell/'):
        return name.removeprefix('packaging/mainline-shell/') in {
            'VERSION', 'README.md', 'THIRD_PARTY.md', 'stage.sh', 'source-archive.py',
            'build-package.sh', 'container-build.sh', 'repository.py', 'collect-release.py', 'targets.json', 'PKGBUILD.in', 'mainline-shell.spec',
            'channel/verify.yml', 'channel/consume.sh', 'channel/previous.py', 'channel/stage.sh',
            'aur/PKGBUILD', 'aur/.SRCINFO', 'aur-kit.py', 'debian/control', 'debian/rules',
            'debian/changelog', 'debian/copyright', 'debian/source/format',
        }
    if name == 'shell/preview/android_gravity.c':
        return True
    if name.startswith('shell/'):
        return '__pycache__' not in p.parts and (p.suffix in ('.py', '.md', '.json', '.sh') or p.parts[1] == 'session')
    if name.startswith('docs/mainline-shell'):
        return p.suffix in ('.md', '.json')
    if name.startswith('tests/'):
        return p.name.startswith(('test_mainline_shell', 'test_desktop_shell')) and p.suffix == '.py'
    if name.startswith('ui/wayland-protocols/'):
        return p.suffix == '.xml' or p.name.startswith(('LICENSE', 'COPYING'))
    if len(p.parts) == 2 and p.parts[0] == 'ui':
        return p.name not in ('font_w7.h', 'app_icons_data.h') and (p.suffix in ('.c', '.h') or p.name in ('Makefile', 'LICENSE', 'LICENSE.fonts', 'wayland_smoke.py') or p.name.endswith('provenance.json'))
    if len(p.parts) == 3 and p.parts[:2] == ('ui', 'gpu'):
        return p.suffix in ('.c', '.h')
    # Preserve the font/icon provenance generators, without importing their host assets.
    return name in ('ui/tools/generate_app_icons.py', 'ui/tools/generate_native_fonts.py', 'ui/tools/generate_glass_fonts.py')

def archive(output: Path) -> Path:
    tracked = subprocess.check_output(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], cwd=ROOT).decode().split('\0')
    files = sorted({name for name in tracked if name and selected(name)})
    for needed in ('ui/recovery_ui.c', 'ui/wayland_backend.h', 'shell/desktop.py', 'terminal.py', 'operation_lock.py'):
        if needed not in files:
            raise SystemExit('Missing required desktop source: ' + needed)
    epoch = int(os.environ.get('SOURCE_DATE_EPOCH') or subprocess.check_output(['git', 'log', '-1', '--format=%ct'], cwd=ROOT))
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    output.mkdir(parents=True, exist_ok=True)
    target = output / ('mainline-shell-' + VERSION + '.tar.xz')
    manifest = {'schema': 'mainline-shell.sources.v1', 'version': VERSION, 'base_commit': commit, 'source_date_epoch': epoch, 'files': {}}
    with tarfile.open(target, 'w:xz', format=tarfile.PAX_FORMAT) as tar:
        for name in files:
            path = ROOT / name
            if path.is_symlink() or not path.is_file():
                raise SystemExit('Source must be a regular file: ' + name)
            data = path.read_bytes()
            info = tarfile.TarInfo('mainline-shell-' + VERSION + '/' + name)
            info.size, info.mtime, info.uid, info.gid = len(data), epoch, 0, 0
            info.uname = info.gname = 'root'
            info.mode = 0o755 if path.stat().st_mode & 0o111 else 0o644
            tar.addfile(info, io.BytesIO(data))
            manifest['files'][name] = hashlib.sha256(data).hexdigest()
        data = (json.dumps(manifest, sort_keys=True, indent=2) + '\n').encode()
        info = tarfile.TarInfo('mainline-shell-' + VERSION + '/SOURCE_MANIFEST.json')
        info.size, info.mtime, info.mode = len(data), epoch, 0o644
        info.uname = info.gname = 'root'
        tar.addfile(info, io.BytesIO(data))
    print(target)
    return target

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    archive(parser.parse_args().output.resolve())
