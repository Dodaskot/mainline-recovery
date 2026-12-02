#!/usr/bin/env python3
"""Find the last distinct package version on the target channel's first-parent history."""
import json
from pathlib import Path
import re
import subprocess
import sys

target = sys.argv[1]
if not re.fullmatch(r'[a-z0-9.-]+', target):
    raise SystemExit('Invalid target')
commits = subprocess.check_output(['git', 'log', '--first-parent', '--format=%H', '--', target], text=True).splitlines()
if target.startswith(('arch', 'manjaro')):
    pattern = r'mainline-shell-([0-9][^/]*)-(?:aarch64|x86_64)\.pkg\.tar\.(?:xz|zst|gz)'
elif target.startswith('fedora'):
    pattern = r'mainline-shell-([0-9][^/]*?)\.(?:aarch64|x86_64)\.rpm'
else:
    pattern = r'mainline-shell_([^_]+)_(?:arm64|amd64)\.deb'
versions = []
for commit in commits:
    listing = subprocess.check_output(['git', 'ls-tree', '--name-only', commit + ':' + target], text=True)
    matches = [m.group(1) for name in listing.splitlines() if (m := re.fullmatch(pattern, name))]
    if len(matches) != 1:
        raise SystemExit('Expected one primary Mainline Shell version in ' + target + ' at ' + commit)
    if not versions or matches[0] != versions[0]['version']:
        versions.append(dict(commit=commit, version=matches[0]))
    if len(versions) == 2:
        break
if not versions:
    raise SystemExit('Target has no package history')
print(json.dumps({'current': versions[0], 'previous': versions[1] if len(versions) > 1 else None}))
