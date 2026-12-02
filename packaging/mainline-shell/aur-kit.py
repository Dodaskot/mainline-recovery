#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare the two AUR submission files at a published upstream branch tip."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


URL = 'https://github.com/Dodaskot/mainline-recovery.git'
BRANCH = 'feature/mainline-shell-wayland-20261201'
RECIPE = Path('packaging/mainline-shell/aur/PKGBUILD')


def prepare(commit, output):
    if not re.fullmatch(r'[0-9a-f]{40}', commit):
        raise ValueError('Pass the full 40-character upstream commit SHA')
    with tempfile.TemporaryDirectory(prefix='mainline-aur-') as name:
        work = Path(name)
        upstream = work / 'mainline-shell'
        subprocess.run(['git', 'clone', '--quiet', '--single-branch', '--no-tags',
                        '--branch', BRANCH, URL, upstream], check=True)
        actual = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=upstream, text=True).strip()
        if actual != commit:
            raise ValueError(f'Public {BRANCH} is at {actual}, expected {commit}')
        pkgver = subprocess.check_output(
            ['bash', '-eu', '-c', 'source "$1"; srcdir=$2; pkgver', 'bash', upstream / RECIPE, work],
            cwd=upstream, text=True).strip()
        if not re.fullmatch(r'[0-9]+(?:\.[0-9]+)+\.r[0-9]+\.g[0-9a-f]+', pkgver):
            raise ValueError(f'Unexpected VCS version {pkgver!r}')
        recipe, n = re.subn(r'^pkgver=[^\n]+$', 'pkgver=' + pkgver,
                            (upstream / RECIPE).read_text(), flags=re.MULTILINE)
        if n != 1:
            raise ValueError('Expected one pkgver assignment in PKGBUILD')
        (work / 'PKGBUILD').write_text(recipe)
        srcinfo = subprocess.check_output(['makepkg', '--printsrcinfo'], cwd=work)
        files = {'PKGBUILD': recipe.encode(), '.SRCINFO': srcinfo}
        output.mkdir(parents=True, exist_ok=True)
        for filename, data in files.items():
            (output / filename).write_bytes(data)
        return {'upstream': URL, 'branch': BRANCH, 'commit': commit, 'pkgver': pkgver,
                'files': {filename: hashlib.sha256(data).hexdigest() for filename, data in files.items()}}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('commit')
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    print(json.dumps(prepare(args.commit, args.directory), indent=2))
