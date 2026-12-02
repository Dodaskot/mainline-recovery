#!/usr/bin/env python3
"""Verify every native CI package and its scoped source before assembling a release."""
# SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import tarfile
import tempfile

HERE = Path(__file__).resolve().parent
selected = runpy.run_path(str(HERE / 'source-archive.py'))['selected']


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def source_blobs(repository, commit):
    tree = subprocess.check_output(['git', '-C', repository, 'ls-tree', '-r', '-z', commit])
    blobs = {}
    for entry in tree.split(b'\0'):
        if not entry:
            continue
        attributes, name = entry.decode().split('\t', 1)
        if selected(name):
            mode, kind, oid = attributes.split()
            if kind != 'blob' or mode not in ('100644', '100755'):
                raise ValueError('Invalid source object: ' + name)
            blobs[name] = (oid, int(mode, 8) & 0o777)
    return blobs


def check_source(path, version, commit, blobs):
    prefix = 'mainline-shell-' + version + '/'
    checksums = {}
    manifest = None
    with tarfile.open(path, 'r|xz') as archive:
        for member in archive:
            if not member.isfile() or not member.name.startswith(prefix):
                raise ValueError('Unexpected source archive entry: ' + member.name)
            name = member.name[len(prefix):]
            data = archive.extractfile(member).read()
            if name == 'SOURCE_MANIFEST.json' and manifest is None:
                manifest = json.loads(data)
                continue
            if name in checksums or name not in blobs:
                raise ValueError('Unlisted or repeated source: ' + name)
            oid, mode = blobs[name]
            git_hash = hashlib.new('sha1' if len(oid) == 40 else 'sha256')
            git_hash.update(f'blob {len(data)}\0'.encode())
            git_hash.update(data)
            if git_hash.hexdigest() != oid or member.mode != mode:
                raise ValueError('Source differs from release commit: ' + name)
            checksums[name] = hashlib.sha256(data).hexdigest()
    if (set(checksums) != set(blobs) or not manifest or manifest['files'] != checksums
            or manifest['version'] != version or manifest['base_commit'] != commit
            or manifest['schema'] != 'mainline-shell.sources.v1'):
        raise ValueError('Invalid or incomplete source manifest: ' + str(path))


def collect(artifacts, output, repository, commit):
    commit = subprocess.check_output(['git', '-C', repository, 'rev-parse', '--verify',
                                      commit + '^{commit}'], text=True).strip()
    version = subprocess.check_output(['git', '-C', repository, 'show',
                                       commit + ':packaging/mainline-shell/VERSION'], text=True).strip()
    archive_name = f'mainline-shell-{version}.tar.xz'
    targets = [row['target'] for row in json.loads((HERE / 'targets.json').read_text())['include']]
    expected_dirs = {'mainline-shell-' + target for target in targets}
    if {p.name for p in artifacts.iterdir()} != expected_dirs:
        raise ValueError('Artifact directories differ from the build matrix.')
    blobs = source_blobs(repository, commit)
    entries = []
    src_digest = None
    if output.exists():
        raise FileExistsError(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        stage = Path(tmp) / 'release'
        stage.mkdir()
        for target in targets:
            job = artifacts / ('mainline-shell-' + target)
            if {p.name for p in job.iterdir()} != {target, archive_name}:
                raise ValueError('Expected one version-matched source and native output: ' + target)
            archive = job / archive_name
            if not archive.is_file() or archive.is_symlink():
                raise ValueError('Expected source archive: ' + str(archive))
            check_source(archive, version, commit, blobs)
            if src_digest is None:
                src_digest = digest(archive)
                shutil.copyfile(archive, stage / archive_name)
            directory = job / target
            record = json.loads((directory / 'packages.json').read_text())
            arch = 'aarch64' if target.endswith('-arm64') else 'x86_64'
            if (record['schema'] != 'mainline-shell.packages.v1' or record['target'] != target
                    or record['version'] != version or record['architecture'] != arch or not record['packages']):
                raise ValueError('Native manifest differs from build matrix: ' + target)
            if target.startswith(('arch', 'manjaro')):
                suffix = ('.pkg.tar.xz', '.pkg.tar.gz', '.pkg.tar.zst')
            else:
                suffix = '.rpm' if target.startswith('fedora') else '.deb'
            names = set()
            for package in record['packages']:
                name = package['file']
                if Path(name).name != name or not name.startswith('mainline-shell') or not name.endswith(suffix) or name in names:
                    raise ValueError('Invalid native package: ' + name)
                names.add(name)
                path = directory / name
                if path.is_symlink() or path.stat().st_size != package['bytes'] or digest(path) != package['sha256']:
                    raise ValueError('Native package differs from build manifest: ' + str(path))
                release_name = target + '_' + name
                shutil.copyfile(path, stage / release_name)
                entries.append(dict(package, file=release_name, target=target, architecture=arch))
            if names != {p.name for p in directory.iterdir() if p.name.endswith(suffix)}:
                raise ValueError('Native package is missing from manifest: ' + target)
        metadata = {'schema': 'mainline-shell.release.v1', 'version': version, 'commit': commit,
                    'packages': entries, 'source': {'file': archive_name, 'sha256': src_digest}}
        (stage / 'packages.json').write_text(json.dumps(metadata, indent=2) + '\n')
        sums = [f'{digest(path)}  {path.name}\n' for path in sorted(stage.iterdir())]
        (stage / 'SHA256SUMS').write_text(''.join(sums))
        stage.rename(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('artifacts', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--repository', type=Path, default=HERE.parents[1])
    parser.add_argument('--commit', required=True)
    args = parser.parse_args()
    collect(args.artifacts, args.output, args.repository, args.commit)
