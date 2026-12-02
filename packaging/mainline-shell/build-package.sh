#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the native package without installing dependencies or changing the host.
set -eu
[ "$#" -ge 1 ] || { echo "usage: build-package.sh OUTPUT_DIR [TARGET_LABEL]" >&2; exit 2; }
out=$(realpath -m "$1")
target=${2:-native}
case "$target" in *[!A-Za-z0-9._-]*|'') echo "Invalid target label." >&2; exit 2 ;; esac
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$here/../.." && pwd)
version=$(cat "$here/VERSION")
SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git -C "$root" log -1 --format=%ct)}
export SOURCE_DATE_EPOCH
mkdir -p "$out/$target"
archive=$(python3 "$here/source-archive.py" "$out")
work=$(mktemp -d "${TMPDIR:-/tmp}/mainline-shell-package.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
. /etc/os-release
case "$ID" in
arch|archarm|manjaro|manjaro-arm)
    command -v makepkg >/dev/null
    [ "$(id -u)" -ne 0 ] || { echo "makepkg must run as an unprivileged user." >&2; exit 1; }
    cp "$archive" "$work/"
    sum=$(sha256sum "$archive" | cut -d' ' -f1)
    sed "s/@SOURCE_SHA256@/$sum/" "$here/PKGBUILD.in" > "$work/PKGBUILD"
    (cd "$work" && makepkg --noconfirm)
    for package in "$work"/*.pkg.tar.*; do
        [ -f "$package" ] && cp "$package" "$out/$target/"
    done
    ;;
debian|ubuntu|mobian)
    command -v dpkg-buildpackage >/dev/null
    tar -xJf "$archive" -C "$work"
    source="$work/mainline-shell-$version"
    cp -R "$source/packaging/mainline-shell/debian" "$source/debian"
    (cd "$source" && dpkg-buildpackage -us -uc -b)
    for package in "$work"/*.deb; do
        [ -f "$package" ] && cp "$package" "$out/$target/"
    done
    ;;
fedora)
    command -v rpmbuild >/dev/null
    mkdir -p "$work/rpm/SOURCES"
    cp "$archive" "$work/rpm/SOURCES/"
    rpmbuild -ba --define "use_source_date_epoch_as_buildtime 1" --define "clamp_mtime_to_source_date_epoch 1" --define "_topdir $work/rpm" "$here/mainline-shell.spec"
    find "$work/rpm/RPMS" -name '*.rpm' -exec cp '{}' "$out/$target/" ';'
    ;;
*)
    echo "No native package recipe for $ID. Use the matching target distribution." >&2
    exit 1
    ;;
esac
python3 - "$out/$target" "$target" "$version" <<'PY'
import hashlib, json, pathlib, platform, sys
directory, target, version = sys.argv[1:]
root = pathlib.Path(directory)
packages = []
for path in sorted(root.iterdir()):
    if path.name.endswith(('.deb', '.rpm', '.pkg.tar.zst', '.pkg.tar.xz', '.pkg.tar.gz')):
        packages.append({'file': path.name, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest(), 'bytes': path.stat().st_size})
if not packages:
    raise SystemExit('The build produced no native packages.')
manifest = {'schema': 'mainline-shell.packages.v1', 'target': target, 'version': version, 'architecture': platform.machine(), 'packages': packages}
(root / 'packages.json').write_text(json.dumps(manifest, indent=2) + '\n')
print(json.dumps(manifest, indent=2))
PY
