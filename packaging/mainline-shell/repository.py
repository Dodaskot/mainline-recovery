#!/usr/bin/env python3
"""Build a signed native package repository from one target's build manifest."""
# SPDX-License-Identifier: MIT
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def generate(manifest, destination, fingerprint):
    if not re.fullmatch(r'(?:[A-Fa-f0-9]{40}|[A-Fa-f0-9]{64})', fingerprint):
        raise ValueError('Provide the full OpenPGP signing key fingerprint.')
    data = json.loads(manifest.read_text())
    if data['schema'] != 'mainline-shell.packages.v1':
        raise ValueError('Unrecognized build manifest.')
    if destination.exists():
        raise FileExistsError(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        repo = Path(tmp) / 'repository'
        repo.mkdir(mode=0o755)
        packages = []
        formats = set()
        for entry in data['packages']:
            name = entry['file']
            if Path(name).name != name or name.startswith('.'):
                raise ValueError('Invalid native package filename.')
            src = manifest.parent / name
            if src.is_symlink() or not src.is_file():
                raise ValueError('Expected regular package file: ' + name)
            with src.open('rb') as stream:
                if hashlib.file_digest(stream, 'sha256').hexdigest() != entry['sha256']:
                    raise ValueError('Package differs from build manifest: ' + name)
            if name.endswith('.deb'):
                formats.add('apt')
            elif name.endswith('.rpm'):
                formats.add('dnf')
            elif name.endswith(('.pkg.tar.zst', '.pkg.tar.gz', '.pkg.tar.xz')):
                formats.add('pacman')
            else:
                raise ValueError('Unknown package format: ' + name)
            shutil.copyfile(src, repo / name)
            packages.append(name)
        if len(formats) != 1 or len(packages) != len(set(packages)):
            raise ValueError('Expected a nonempty manifest for one target and format.')
        def run(*args, capture=False):
            return subprocess.run(args, cwd=repo, check=True, stdout=subprocess.PIPE if capture else None).stdout
        gpg = ('gpg', '--batch', '--local-user', fingerprint)
        key = run('gpg', '--batch', '--armor', '--export', fingerprint, capture=True)
        if not key:
            raise ValueError('Signing key is absent.')
        (repo / 'mainline-shell.asc').write_bytes(key)
        fmt = formats.pop()
        if fmt == 'pacman':
            for package in packages:
                run(*gpg, '--detach-sign', package)
            run('repo-add', '--sign', '--key', fingerprint, 'mainline-shell.db.tar.gz', *packages)
        elif fmt == 'apt':
            index = run('apt-ftparchive', 'packages', '.', capture=True)
            (repo / 'Packages').write_bytes(index)
            (repo / 'Packages.gz').write_bytes(gzip.compress(index, mtime=0))
            release = run('apt-ftparchive', '-o', 'APT::FTPArchive::Release::Origin=Mainline Shell',
                          'release', '.', capture=True)
            (repo / 'Release').write_bytes(release)
            run(*gpg, '--clearsign', '--output', 'InRelease', 'Release')
            run(*gpg, '--armor', '--detach-sign', '--output', 'Release.gpg', 'Release')
        else:
            for package in packages:
                run('rpmsign', '--define', '_openpgp_sign gpg', '--define',
                    '_openpgp_sign_id ' + fingerprint, '--addsign', package)
            run('createrepo_c', '.')
            run(*gpg, '--armor', '--detach-sign', 'repodata/repomd.xml')
        repo.rename(destination)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('destination', type=Path, help='new directory for this repository snapshot')
    parser.add_argument('fingerprint')
    options = parser.parse_args()
    generate(options.manifest.resolve(), options.destination.resolve(), options.fingerprint)
