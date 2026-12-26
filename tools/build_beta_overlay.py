#!/usr/bin/env python3
"""A public beta from the previous public beta: the same kernel, modules and UI, with the recovery's
own files (the Python helpers under opt/a22x-recovery and platform/) taken from this checkout.

For a release whose changes are only in those files (beta75: installing beside any A22x BOOT, the
first start's modem packages). Every replaced or added file is listed in RESULT.json; anything else
in the ramdisk stays byte for byte. --ui takes the interface program too (beta76: texts). The base's public-image rules (no SSH key, unqualified stock
profile, zero Bluetooth address, no builder paths) are checked again on the result.
"""
import argparse
import hashlib
import json
import lzma
import os
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_decrypt_image as b  # noqa: E402
from build_public_beta import overlay_ui, ui_overlay_input  # noqa: E402

ROOT = 'opt/a22x-recovery/'
NEW_HELPERS = ('voice_params.py',)  # beta76


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--base', type=Path, required=True)
    ap.add_argument('--base-sha256', required=True)
    ap.add_argument('--version', required=True)
    ap.add_argument('--output', type=Path, required=True)
    ap.add_argument('--ui', type=Path, help='bin/recovery-ui built from ui/ of this checkout; absent: the one of the base')
    ap.add_argument('--ui-sha256')
    args = ap.parse_args()
    project = Path(__file__).resolve().parents[1]
    base = args.base.read_bytes()
    b.require(len(base) == b.PARTITION_SIZE and sha(base) == args.base_sha256, 'Base image pin')
    page, parts, _ = b.parse(base)
    entries = b.read_cpio(lzma.decompress(parts[1]))
    byname = {e[1]: e for e in entries}
    b.require(len(byname) == len(entries), 'Duplicate CPIO entry')
    build = json.loads(byname['etc/a22x-recovery/build.json'][2])
    b.require(build.get('public_beta') and not build.get('decryption'), 'Base is not a public beta')

    changed = {}
    ui = overlay_ui(entries, ui_overlay_input(args.ui, args.ui_sha256))
    if ui:
        changed['bin/recovery-ui'] = ui
    inode = max(e[0][0] for e in entries) + 1
    # The checkout's copy of every top-level helper the base carries, and every platform file.
    wanted = {}
    for name in byname:
        rel = name[len(ROOT):] if name.startswith(ROOT) else None
        if rel and '/' not in rel and byname[name][0][1] & 0o100000 and (project / rel).is_file():
            wanted[name] = ((project / rel).read_bytes(), byname[name][0][1])
    # Helpers that are new since the base: named here, so that nothing else of the checkout slips in.
    for rel in NEW_HELPERS:
        wanted[ROOT + rel] = ((project / rel).read_bytes(), 0o100644)
    for path in [*project.glob('platform/*.sh'), *(p for p in project.glob('platform/build/**/*') if p.is_file())]:
        wanted[ROOT + str(path.relative_to(project))] = (path.read_bytes(), 0o100755 if path.suffix == '.sh' else 0o100644)
    for name, (data, mode) in sorted(wanted.items()):
        if name in byname:
            if byname[name][2] != data:
                changed[name] = {'before': sha(byname[name][2]), 'after': sha(data), 'size_bytes': len(data)}
                byname[name][2] = data
            continue
        b.require(str(Path(name).parent) in byname, 'New file outside the tree: ' + name)
        entries.append([[inode, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name) + 1, 0], name, data])
        byname[name] = entries[-1]
        changed[name] = {'before': None, 'after': sha(data), 'size_bytes': len(data)}
        inode += 1

    build['public_beta']['overlay_of'] = {'base_image_sha256': args.base_sha256, 'base_version': build.get('version')}
    build['version'] = args.version
    git = subprocess.run(['git', '-C', str(project), 'rev-parse', 'HEAD'], capture_output=True, text=True, check=True).stdout.strip()
    dirty = subprocess.run(['git', '-C', str(project), 'status', '--porcelain', '--untracked-files=no'],
                           capture_output=True, text=True, check=True).stdout.strip()
    b.require(not dirty, 'Uncommitted changes in the checkout')
    build['public_beta']['overlay_of']['source_commit'] = git
    byname['etc/a22x-recovery/build.json'][2] = (json.dumps(build, indent=2, sort_keys=True) + '\n').encode()

    home = os.path.normpath(os.path.expanduser('~')).encode()
    for entry in entries:
        b.require(home not in entry[2], 'Builder path in ' + entry[1])
    b.require(byname['etc/a22x-recovery/authorized_keys'][2] == b'', 'SSH key in the image')
    b.require(json.loads(byname['etc/a22x-recovery/install-stock-profile.json'][2]).get('qualified') is False,
              'Stock profile is qualified')

    raw = b.write_cpio(entries)
    compressed = b.compress_ramdisk(raw)
    b.require(lzma.decompress(compressed) == raw, 'Ramdisk roundtrip')
    parts[1] = compressed
    header = bytearray(base[:page])
    struct.pack_into('<I', header, 16, len(parts[1]))
    struct.pack_into('<Q', header, 1636, page + sum(b.align(len(p), page) for p in parts[:3]) if parts[3] else 0)
    header[576:608] = b.digest(parts)
    allowed = set(range(16, 20)) | set(range(576, 608)) | set(range(1636, 1644))
    b.require(all(x == y or i in allowed for i, (x, y) in enumerate(zip(base[:page], header))), 'Unlisted header mutation')
    image = bytearray(header)
    for part in parts:
        image.extend(part)
        image.extend(bytes(-len(image) % page))
    b.require(len(image) < b.PARTITION_SIZE - 131072, 'Recovery image exceeds partition budget')
    args.output.mkdir(parents=True, exist_ok=False)
    target = args.output / 'recovery.img'
    target.write_bytes(image)
    for command in (['avbtool', 'add_hash_footer', '--image', str(target), '--partition_name', 'recovery',
                     '--partition_size', str(b.PARTITION_SIZE), '--algorithm', 'NONE', '--salt', b.SALT],
                    ['avbtool', 'verify_image', '--image', str(target)]):
        subprocess.run(command, check=True, capture_output=True)
    final = target.read_bytes()
    b.require(b.parse(final)[1] == parts, 'Final image roundtrip')
    report = {'schema': 'a22x.public-beta-overlay.v1', 'version': args.version, 'image_sha256': sha(final),
              'base_sha256': args.base_sha256, 'source_commit': git, 'changed': changed, 'avb_verified': True}
    (args.output / 'RESULT.json').write_text(json.dumps(report, indent=2, sort_keys=True) + '\n')
    (args.output / 'SHA256SUMS').write_text(sha(final) + '  recovery.img\n')
    print(json.dumps({'version': args.version, 'image_sha256': sha(final), 'changed': sorted(changed)}, indent=2))


if __name__ == '__main__':
    main()
