#!/bin/sh
# SPDX-License-Identifier: MIT
# CI-only native distro builder. /src is mounted read-only and /out is an artifact mount.
set -eu
[ "${MAINLINE_SHELL_BUILD_CONTAINER:-0}" = 1 ] && [ -f /.dockerenv ] && [ "$(id -u)" -eq 0 ] || {
    echo "This dependency installer runs only in the explicitly selected CI Docker container." >&2
    exit 2
}
[ "$#" -eq 1 ] || { echo "usage: container-build.sh TARGET" >&2; exit 2; }
target=$1
case "$target" in *-arm64) [ "$(uname -m)" = aarch64 ] ;; *-amd64) [ "$(uname -m)" = x86_64 ] ;; *) exit 2 ;; esac
. /etc/os-release
case "$ID" in
debian|ubuntu|mobian)
    export DEBIAN_FRONTEND=noninteractive
    # A mirror may still be rotating a newly signed Packages index.
    apt-get update -qq -o Acquire::Retries=3 -o APT::Update::Error-Mode=any || {
        sleep 15
        apt-get update -qq -o Acquire::Retries=3 -o APT::Update::Error-Mode=any
    }
    apt-get install -y --no-install-recommends build-essential pkg-config libatk-bridge2.0-dev libpango1.0-dev libgtk-3-dev libgtk-layer-shell-dev libavformat-dev libavcodec-dev libavutil-dev libswresample-dev libswscale-dev libasound2-dev libwayland-dev libxkbcommon-dev libdrm-dev \
        wayland-protocols python3 debhelper dpkg-dev apt-utils gnupg git ca-certificates xz-utils \
        libegl1 libgles2 libglib2.0-bin sway desktop-file-utils
    ;;
fedora)
    dnf -y install "pkgconfig(atk-bridge-2.0)" "pkgconfig(pangocairo)" "pkgconfig(gtk-layer-shell-0)" "pkgconfig(gtk+-3.0)" "pkgconfig(libavformat)" "pkgconfig(libavcodec)" "pkgconfig(libavutil)" "pkgconfig(libswscale)" "pkgconfig(libswresample)" "pkgconfig(alsa)" gcc make pkgconf-pkg-config wayland-devel libxkbcommon-devel libdrm-devel \
        wayland-protocols-devel python3 rpm-build rpm-sign createrepo_c gnupg2 git tar xz findutils glib2 sway \
        libglvnd-egl libglvnd-gles desktop-file-utils
    ;;
arch|archarm|manjaro|manjaro-arm)
    pacman-key --init
    case "$ID" in
      arch) if [ "$(uname -m)" = aarch64 ]; then pacman-key --populate archlinuxarm; else pacman-key --populate archlinux; fi ;;
      archarm) pacman-key --populate archlinuxarm ;;
      *) pacman-key --populate archlinuxarm manjaro manjaro-arm ;;
    esac
    # Package download isolation cannot use Landlock in all CI Docker kernels.
    # This applies only inside this throwaway container, not to the user's host.
    sandbox=
    sync_help=$(LC_ALL=C pacman -S --help)
    case "$sync_help" in
      *--disable-sandbox-filesystem*) sandbox=--disable-sandbox-filesystem ;;
      *--disable-sandbox*) sandbox=--disable-sandbox ;;
    esac
    pacman -Syu --noconfirm --needed $sandbox base-devel git python python-gobject dbus wayland libxkbcommon \
        wayland-protocols libdrm ffmpeg alsa-lib sway swaylock swayidle squeekboard wl-clipboard webkit2gtk-4.1 python-cairo at-spi2-core pango gtk3 gtk-layer-shell mesa libglvnd glib2 desktop-file-utils
    ;;
*) echo "Unsupported build distribution: $ID" >&2; exit 1 ;;
esac
mkdir -p /build
cp -a /src/. /build/
cd /build
# The .git directory is a copy from the read-only checkout, contained in this container.
git config --global --add safe.directory /build
if [ "$ID" = arch ] || [ "$ID" = archarm ] || [ "$ID" = manjaro ] || [ "$ID" = manjaro-arm ]; then
    useradd --create-home builder
    chown -R builder:builder /build /out
    runuser -u builder -- sh packaging/mainline-shell/build-package.sh /out "$target"
else
    sh packaging/mainline-shell/build-package.sh /out "$target"
fi
# Validate desktop syntax and basic ELF loading using the installed distro tools.
desktop-file-validate shell/session/mainline-shell.desktop shell/session/mainline-shell-session.desktop

# Validate discovery through signed metadata using a throwaway CI key. Only
# the public key is installed in this disposable target's consumer keyring.
export GNUPGHOME
GNUPGHOME=$(mktemp -d)
gpg --batch --passphrase '' --quick-generate-key 'Mainline Shell CI repository' rsa3072 sign 1d
fingerprint=$(gpg --batch --with-colons --list-keys | awk -F: '$1=="fpr"{print $10; exit}')
repository=/build/ci-local-repository
python3 packaging/mainline-shell/repository.py "/out/$target/packages.json" "$repository" "$fingerprint"
case "$ID" in
  debian|ubuntu|mobian)
    install -m644 "$repository/mainline-shell.asc" /etc/apt/keyrings/mainline-shell-ci.asc
    echo "deb [signed-by=/etc/apt/keyrings/mainline-shell-ci.asc] file://$repository ./" > /etc/apt/sources.list.d/mainline-shell-ci.list
    apt-get update -qq
    apt-get install -y --no-install-recommends mainline-shell
    ;;
  fedora)
    rpm --import "$repository/mainline-shell.asc"
    cat > /etc/yum.repos.d/mainline-shell-ci.repo <<EOF
[mainline-shell-ci]
name=Mainline Shell CI
baseurl=file://$repository
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=file://$repository/mainline-shell.asc
EOF
    dnf -y install mainline-shell
    ;;
  *)
    pacman-key --add "$repository/mainline-shell.asc"
    pacman-key --lsign-key "$fingerprint"
    cp /etc/pacman.conf /tmp/mainline-shell-ci-pacman.conf
    cat >> /tmp/mainline-shell-ci-pacman.conf <<EOF

[mainline-shell]
SigLevel = Required DatabaseRequired
Server = file://$repository
EOF
    pacman --config /tmp/mainline-shell-ci-pacman.conf -Sy --noconfirm $sandbox mainline-shell/mainline-shell
    ;;
esac
/usr/bin/mainline-shell --help
python3 -c 'import gi; gi.require_version("GtkLayerShell", "0.1"); from gi.repository import Gio, GtkLayerShell; assert Gio.AppInfo and GtkLayerShell'
python3 -B /usr/lib/mainline-shell/desktop.py --help
python3 -B -c "import sys; sys.path.insert(0, '/usr/lib/mainline-shell'); from browser_policy import address; assert address('example.test') == 'https://example.test'"
python3 -B -c "import sys; sys.path.insert(0, '/usr/lib/mainline-shell'); from browser_downloads import Downloads, name_for; assert name_for('report.bin') == 'report.bin'"
python3 -B /usr/lib/mainline-shell/files.py --help
python3 -B /usr/lib/mainline-shell/terminal.py --help
test -r /usr/lib/mainline-shell/navigation.py
test -r /usr/lib/mainline-shell/keyboard.py
test -r /usr/lib/mainline-shell/lock.ui
test -r /usr/lib/mainline-shell/lock-keyboard.so
test -r /usr/lib/mainline-shell/lock-keyboard-4.so
test -r /usr/share/xdg-desktop-portal/mainline-portals.conf
command -v wl-copy
command -v wl-paste
test -r /usr/share/dbus-1/services/org.a11y.Bus.service
test -x /usr/lib/mainline-shell/mainline-shell-output-modes
test -x /usr/lib/mainline-shell/mainline-shell-keyboard
desktop-file-validate /usr/share/wayland-sessions/mainline-shell.desktop
case "$target" in
  debian-13-amd64|debian-13-arm64)
    # Debian 13 provides gtklock 4. Exercise the installed module and lock UI
    # on this native target, where the locker can load that ABI.
    apt-get install -y --no-install-recommends gtklock grim fonts-dejavu-core
    useradd --create-home lock-test
    install -d -m755 -o lock-test "/out/$target/gtklock"
    runuser -u lock-test -- env -u GNUPGHOME python3 -B shell/tests/test_gtklock_version.py \
        --libdir /usr/lib/mainline-shell --artifacts "/out/$target/gtklock"
    ;;
esac
case "$ID" in
  debian|ubuntu|mobian) apt-get purge -y mainline-shell ;;
  fedora) dnf -y remove --setopt=clean_requirements_on_remove=False mainline-shell ;;
  *) pacman -R --noconfirm mainline-shell ;;
esac
test ! -e /usr/bin/mainline-shell
test ! -e /usr/lib/mainline-shell/session-start
test ! -e /usr/share/wayland-sessions/mainline-shell.desktop
python3 - "$target" "$fingerprint" <<'PYRECEIPT'
import json, pathlib, sys
target, fingerprint = sys.argv[1:]
receipt = {"target": target, "signing_key": fingerprint, "transport": "file",
           "named_install": True, "signed_repository": True, "loaded_binary": True,
           "session_entry_valid": True, "removed": True}
(pathlib.Path('/out') / target / 'repository-test.json').write_text(json.dumps(receipt, indent=2) + '\n')
PYRECEIPT
