#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The published files this recovery installs with a new Linux system, pinned by SHA-256.

    set_release.py boot --version v149 --image boot.img [--url URL]
    set_release.py phone-ui --revision 2 --index phone-ui-packages.txt
    set_release.py voice --params off|copy|on
    set_release.py check

boot      makes IMAGE the Linux BOOT of catalog.json; the one named there before joins linux_boot_older.
          An image whose kernel is not the platform files' must bring its own modules.
phone-ui  names the release phone-ui-a22xN and the SHA-256 of its list in platform/build/a22x-phone-ui.sh.
voice     whether a new system gets this phone's own voice parameters (voice_params.py); off until tried.
check     nothing is left to fill in. Changes files of this checkout only; downloads and publishes nothing.
"""
import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import bootimage  # noqa: E402

CATALOG, SCRIPT = ROOT / 'catalog.json', ROOT / 'platform/build/a22x-phone-ui.sh'
PLATFORM_RELEASE = '7.2.0-a22x+'
URL = 'https://github.com/Dodaskot/a22x-mainline/releases/download/%s/boot.img'


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='what', required=True)
    b = sub.add_parser('boot'); b.add_argument('--version', required=True); b.add_argument('--image', type=Path, required=True); b.add_argument('--url')
    u = sub.add_parser('phone-ui'); u.add_argument('--revision', type=int, required=True); u.add_argument('--index', type=Path, required=True)
    v = sub.add_parser('voice'); v.add_argument('--params', choices=('off', 'copy', 'on'), required=True)
    sub.add_parser('check')
    a = p.parse_args()
    if a.what == 'boot':
        image = a.image.read_bytes()
        release = bootimage.linux_release(image)
        if len(image) != 33554432 or not release or not re.fullmatch(r'v[0-9]+', a.version):
            sys.exit('not a complete Linux BOOT for this phone, or a wrong version')
        own = bootimage.ramdisk_carries_modules(image, release)
        if not own and release != PLATFORM_RELEASE:
            sys.exit('its kernel has no modules: neither in the image nor in this recovery')
        entry = {'version': a.version, 'release': release, 'url': a.url or URL % a.version, 'sha256': hashlib.sha256(image).hexdigest(), 'size': len(image)}
        if own:
            entry['own_modules'] = True
        catalog = json.loads(CATALOG.read_text())
        before = catalog['linux_boot']
        if before['version'] != a.version:
            older = {k: v for k, v in before.items() if k != 'release' or before.get('own_modules')}
            catalog['linux_boot_older'] = [older, *(x for x in catalog.get('linux_boot_older', []) if x['version'] != before['version'])]
        catalog['linux_boot'] = entry
        CATALOG.write_text(json.dumps(catalog, indent=1, ensure_ascii=False) + '\n')
        print(entry['version'], entry['sha256'], release, 'with its modules' if own else 'with the platform modules')
    elif a.what == 'phone-ui':
        index = a.index.read_bytes()
        rows = [line.split() for line in index.decode().splitlines() if line and not line.startswith('#')]
        if not rows or any(len(r) != 3 or not re.fullmatch('[0-9a-f]{64}', r[2]) for r in rows) or a.revision < 2:
            sys.exit('not a list of phone program bundles')
        text = SCRIPT.read_text()
        text, one = re.subn(r'(?m)^REVISION=.*$', f'REVISION=a22x{a.revision}', text)
        text, two = re.subn(r'(?m)^INDEX_SHA256=.*$', 'INDEX_SHA256=' + hashlib.sha256(index).hexdigest(), text)
        assert one == two == 1
        SCRIPT.write_text(text)
        print('phone-ui-a22x%d' % a.revision, ' '.join(r[0] for r in rows))
    elif a.what == 'voice':
        catalog = json.loads(CATALOG.read_text())
        rest = {k: x for k, x in catalog.items() if k not in ('schema', 'linux_voice_params')}
        CATALOG.write_text(json.dumps({'schema': catalog['schema'], 'linux_voice_params': a.params, **rest}, indent=1, ensure_ascii=False) + '\n')
        print('voice parameters:', a.params)
    else:
        index = re.search(r'(?m)^INDEX_SHA256=(.*)$', SCRIPT.read_text())[1]
        boot = json.loads(CATALOG.read_text())['linux_boot']
        if not re.fullmatch('[0-9a-f]{64}', index) or not re.fullmatch('[0-9a-f]{64}', boot['sha256']):
            sys.exit('NOT READY: the phone program list or the BOOT is not named')
        print('ready:', boot['version'], 'and the list', index[:12], 'voice parameters:', json.loads(CATALOG.read_text()).get('linux_voice_params', 'off'))


if __name__ == '__main__':
    main()
