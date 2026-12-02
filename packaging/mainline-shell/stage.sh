#!/bin/sh
# SPDX-License-Identifier: MIT
# Install only the desktop port into a staging root. Never installs recovery backends.
set -eu
[ "$#" -ge 1 ] && [ -n "$1" ] && [ "$1" != / ] || { echo "usage: stage.sh ABSOLUTE_STAGING_ROOT [PREFIX]" >&2; exit 2; }
case "$1" in /*) ;; *) echo "Use an absolute staging root." >&2; exit 2 ;; esac
dest=$1
prefix=${2:-/usr}
case "$prefix" in /*) ;; *) echo "Use an absolute install prefix." >&2; exit 2 ;; esac
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$here/../.." && pwd)
[ ! -e "$root/ui/font_w7.h" ] || { echo "Refusing to package a build containing the private Windows font." >&2; exit 1; }
lib="$dest$prefix/lib/mainline-shell"
share="$dest$prefix/share"
install -Dm755 "$root/ui/mainline-shell" "$lib/mainline-shell"
install -Dm755 "$root/ui/mainline-shell-keyboard" "$lib/mainline-shell-keyboard"
install -Dm755 "$root/ui/mainline-shell-output-modes" "$lib/mainline-shell-output-modes"
install -Dm755 "$root/ui/mainline-shell-player" "$lib/mainline-shell-player"
install -Dm755 "$root/ui/mainline-lock-keyboard.so" "$lib/lock-keyboard.so"
install -Dm755 "$root/ui/mainline-lock-keyboard-4.so" "$lib/lock-keyboard-4.so"
install -Dm755 "$root/ui/mainline-shell-glass-gpu" "$lib/glass_gpu"
for source in "$root"/shell/*.py; do
    [ -f "$source" ] || continue
    install -m644 "$source" "$lib/$(basename "$source")"
done
# This is the existing PTY implementation in explicit desktop mode, shared with recovery.
install -m644 "$root/archive_members.py" "$root/file_types.py" "$lib/"
install -m644 "$root/theme_codec.py" "$lib/theme_codec.py"
install -m644 "$root/terminal.py" "$lib/terminal.py"
install -m644 "$root/operation_lock.py" "$lib/operation_lock.py"
for source in mainline-shell mainline-shell-session; do
    install -Dm755 "$root/shell/session/$source" "$dest$prefix/bin/$source"
done
install -m644 "$root/shell/session/navigation.py" "$lib/navigation.py"
install -m644 "$root/shell/session/lock.ui" "$lib/lock.ui"
install -m644 "$root/shell/session/keyboard.py" "$lib/keyboard.py"
install -Dm644 "$root/shell/session/mainline-portals.conf" "$share/xdg-desktop-portal/mainline-portals.conf"
install -m755 "$root/shell/session/session-start" "$lib/session-start"
install -Dm644 "$root/shell/session/sway.conf" "$share/mainline-shell/sway.conf"
install -Dm644 "$root/shell/session/mainline-shell.desktop" "$share/applications/org.dodaskot.MainlineShell.desktop"
install -Dm644 "$root/shell/session/mainline-shell-session.desktop" "$share/wayland-sessions/mainline-shell.desktop"
install -Dm644 "$root/shell/session/mainline-shell.svg" "$share/icons/hicolor/scalable/apps/mainline-shell.svg"
licenses="$share/licenses/mainline-shell"
install -Dm644 "$root/LICENSE" "$licenses/LICENSE"
install -m644 "$root/ui/LICENSE" "$licenses/LICENSE.ui"
install -m644 "$root/ui/LICENSE.fonts" "$licenses/LICENSE.fonts"
# Preserve the complete two alternative notices from the bundled stb_image header.
sed -n '/^This software is available under 2 licenses/,$p' "$root/ui/stb_image.h" > "$licenses/LICENSE.stb_image"
install -m644 "$here/THIRD_PARTY.md" "$licenses/THIRD_PARTY.md"
install -d "$licenses/wayland-protocols"
for source in "$root"/ui/wayland-protocols/*.xml; do
    [ -f "$source" ] || continue
    install -m644 "$source" "$licenses/wayland-protocols/$(basename "$source")"
done
protocols=$(pkg-config --variable=pkgdatadir wayland-protocols)
install -m644 "$protocols/stable/xdg-shell/xdg-shell.xml" "$licenses/wayland-protocols/xdg-shell.xml"
install -m644 "$protocols/stable/presentation-time/presentation-time.xml" "$licenses/wayland-protocols/presentation-time.xml"
install -Dm644 "$here/README.md" "$share/doc/mainline-shell/README.md"
for source in "$root"/docs/mainline-shell*.md "$root"/docs/mainline-shell*.json; do
    [ -f "$source" ] || continue
    install -m644 "$source" "$share/doc/mainline-shell/$(basename "$source")"
done
for source in "$root"/ui/*font*provenance.json "$root"/ui/font-provenance.json; do
    [ -f "$source" ] || continue
    install -m644 "$source" "$licenses/$(basename "$source")"
done
if [ "$prefix" != /usr ]; then
    python3 - "$dest" "$prefix" <<'PY'
import pathlib, sys
dest, prefix = sys.argv[1:]
for rel in ('bin/mainline-shell', 'bin/mainline-shell-session', 'share/mainline-shell/sway.conf'):
    path = pathlib.Path(dest + prefix) / rel
    path.write_text(path.read_text().replace('/usr/lib/mainline-shell', prefix + '/lib/mainline-shell').replace('/usr/share/mainline-shell', prefix + '/share/mainline-shell'))
PY
fi
