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
    apt-get update -qq
    apt-get install -y --no-install-recommends build-essential pkg-config libwayland-dev libxkbcommon-dev libdrm-dev \
        wayland-protocols python3 debhelper dpkg-dev git ca-certificates xz-utils \
        libegl1 libgles2 libglib2.0-bin sway desktop-file-utils
    ;;
fedora)
    dnf -y install gcc make pkgconf-pkg-config wayland-devel libxkbcommon-devel libdrm-devel \
        wayland-protocols-devel python3 rpm-build git tar xz findutils glib2 sway \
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
        wayland-protocols libdrm sway mesa libglvnd glib2 desktop-file-utils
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

# Install into this disposable target system to resolve the actual runtime
# dependencies. This validates package metadata, rather than only its archive shape.
case "$ID" in
  debian|ubuntu|mobian) apt-get install -y --no-install-recommends /out/"$target"/*.deb ;;
  fedora) dnf -y install /out/"$target"/*.rpm ;;
  *) pacman -U --noconfirm /out/"$target"/*.pkg.tar.* ;;
esac
/usr/bin/mainline-shell --help
python3 -c 'from gi.repository import Gio; assert Gio.AppInfo is not None'
python3 -B /usr/lib/mainline-shell/desktop.py --help
python3 -B /usr/lib/mainline-shell/files.py --help
python3 -B /usr/lib/mainline-shell/terminal.py --help
