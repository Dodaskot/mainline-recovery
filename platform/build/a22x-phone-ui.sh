#!/bin/sh
# SPDX-License-Identifier: MIT
# a22x-phone-ui.sh: Phosh, GNOME Calls, Chatty and GNOME Settings with the multi-SIM patches
# (mainline-shell, packaging/a22x/ui), built for each distribution on GitHub's arm64 machines,
# in place of the distribution's own. 2026-12-18, the owner: when Phosh is chosen on any system,
# or the image brings Phosh, the recovery installs this build, not the official one.
#
# Reads the release's index (one line per system: target, file, SHA-256), downloads the bundle for
# this system, checks its SHA-256 and the SHA-256 of every package in it, and installs the
# packages named in its install.list with the distribution's package manager. The distribution
# keeps them: APT prefers them (pin 1001), pacman and dnf leave them out of upgrades.
#
# Exit status: 0 installed (or already this revision), 1 no bundle for this system or no Phosh
# (the distribution's Phosh stays), 2 a bundle was found but could not be installed (the package
# manager refused before changing anything, or the change failed).
set -u
REVISION=a22x1
RELEASE=${A22X_PHONE_UI_RELEASE:-https://github.com/Dodaskot/mainline-recovery/releases/download/phone-ui-$REVISION}
STATE=/var/lib/a22x-phone-ui
CACHE=/var/cache/a22x-build/packages
log() { echo "a22x-phone-ui: $*"; }

[ "$(id -u)" = 0 ] || { log "run this as root"; exit 2; }
[ "$(uname -m)" = aarch64 ] || exit 1
. /etc/os-release
VERSION_ID=${VERSION_ID:-}
major=${VERSION_ID%%.*}
# Mobian is Debian 13 with its own Phosh: the Debian 13 bundle, refused if it would remove anything.
# Manjaro ARM follows Arch Linux ARM with a delay: the Arch bundle, if pacman accepts it.
case "${ID:-}" in
debian|mobian) target=debian-${major:-13} family=apt ;;
ubuntu) target=ubuntu-$VERSION_ID family=apt ;;
fedora) target=fedora-$VERSION_ID family=dnf ;;
arch|archarm|manjaro|manjaro-arm) target=archlinuxarm family=pacman ;;
*) log "no packages for ${ID:-this system}"; exit 1 ;;
esac
case "$family" in
apt) installed() { [ "$(dpkg-query -W -f='${db:Status-Status}' "$1" 2>/dev/null)" = installed ]; } ;;
dnf) installed() { rpm -q "$1" >/dev/null 2>&1; } ;;
pacman) installed() { pacman -Q "$1" >/dev/null 2>&1; } ;;
esac
installed phosh || { log "Phosh is not installed"; exit 1; }
want="$target $REVISION"
if [ "$(cat "$STATE/installed" 2>/dev/null)" = "$want" ]; then
    log "already there: $want"
    exit 0
fi

command -v curl >/dev/null || { log "curl is missing"; exit 1; }
index=$(curl -fsSL --retry 4 --retry-delay 3 --max-time 120 "$RELEASE/phone-ui-packages.txt") || { log "the index cannot be read"; exit 1; }
line=$(printf '%s\n' "$index" | awk -v t="$target" '$1 == t { print; exit }')
[ -n "$line" ] || { log "no bundle for $target"; exit 1; }
file=$(printf '%s\n' "$line" | awk '{print $2}')
sum=$(printf '%s\n' "$line" | awk '{print $3}')
case "$file" in */*|''|.*) log "bad index line"; exit 2 ;; esac
case "$sum" in *[!0-9a-f]*|'') log "bad index line"; exit 2 ;; esac
[ ${#sum} -eq 64 ] || { log "bad index line"; exit 2; }
mkdir -p "$CACHE"
path=$CACHE/$file
if ! echo "$sum  $path" | sha256sum -c - >/dev/null 2>&1; then
    log "downloading $file"
    curl -fsSL --retry 4 --retry-delay 3 --max-time 1800 -o "$path.part" "$RELEASE/$file" || { rm -f "$path.part"; log "download failed"; exit 2; }
    mv -f "$path.part" "$path"
fi
echo "$sum  $path" | sha256sum -c - >/dev/null 2>&1 || { rm -f "$path"; log "$file is not the published one"; exit 2; }

# The bundle: a22x-ui-TARGET/repo (packages and their SHA256SUMS) and a22x-ui-TARGET/install.list.
new=$STATE/new
rm -rf "$new"
mkdir -p "$new"
tar -C "$new" -xf "$path" || { log "$file cannot be unpacked"; exit 2; }
top=$new/a22x-ui-$target
[ -f "$top/install.list" ] && [ -f "$top/repo/SHA256SUMS" ] || { log "$file has no install.list or SHA256SUMS"; exit 2; }
(cd "$top/repo" && sha256sum -c --quiet SHA256SUMS) || { log "a package in $file does not match its SHA-256"; exit 2; }
rm -rf "$STATE/repo" "$STATE/install.list"
mv "$top/repo" "$STATE/repo"
mv "$top/install.list" "$STATE/install.list"
rm -rf "$new"
chmod -R a+rX "$STATE"

# install.list: APT names (Debian may add /trixie-backports), RPM "name version arch", pacman "name version".
case "$family" in
apt)
    set --
    while IFS= read -r pkg; do
        case "$pkg" in
        */trixie-backports) name=${pkg%/*} ;;
        *) name=$pkg ;;
        esac
        case "$name" in ''|*[!a-z0-9+.-]*) log "bad package name in install.list"; exit 2 ;; esac
        set -- "$@" "$pkg"
    done < "$STATE/install.list"
    [ "$#" -gt 0 ] || { log "empty install.list"; exit 2; }
    printf 'deb [trusted=yes] file:%s/repo ./\n' "$STATE" > /etc/apt/sources.list.d/a22x-phone-ui.list
    # Only this local repository has no origin; its packages win over the distribution's.
    printf 'Package: *\nPin: origin ""\nPin-Priority: 1001\n' > /etc/apt/preferences.d/a22x-phone-ui
    case "$target" in
    debian-*)
        # GTK and phoc of this build need Wayland and xkbcommon from trixie-backports (named in
        # install.list); everything else keeps the suite's normal priority.
        grep -rqs 'trixie-backports' /etc/apt/sources.list /etc/apt/sources.list.d ||
            echo "deb http://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/a22x-backports.list ;;
    esac
    undo() {
        rm -f /etc/apt/sources.list.d/a22x-phone-ui.list /etc/apt/preferences.d/a22x-phone-ui /etc/apt/sources.list.d/a22x-backports.list
        apt-get update >/dev/null 2>&1
    }
    export DEBIAN_FRONTEND=noninteractive
    apt-get update || { undo; log "apt-get update failed"; exit 2; }
    # A populated system (Mobian) must not lose a package for this.
    plan=$(apt-get -s -y --no-install-recommends install "$@" 2>&1) || { undo; log "APT cannot install the bundle:"; printf '%s\n' "$plan" | tail -n 20; exit 2; }
    if printf '%s\n' "$plan" | grep -q '^Remv '; then
        undo
        log "the bundle would remove packages; the distribution's Phosh stays:"
        printf '%s\n' "$plan" | grep '^Remv '
        exit 2
    fi
    apt-get -y --no-install-recommends --no-remove install "$@" || { log "APT failed while installing"; exit 2; }
    ;;
dnf)
    set --
    names=
    while read -r name version arch; do
        case "$name$version$arch" in ''|*[!A-Za-z0-9+._-]*) log "bad line in install.list"; exit 2 ;; esac
        f=$STATE/repo/$name-$version.$arch.rpm
        [ -f "$f" ] || { log "missing $name-$version.$arch.rpm"; exit 2; }
        set -- "$@" "$f"
        names="$names $name"
    done < "$STATE/install.list"
    [ "$#" -gt 0 ] || { log "empty install.list"; exit 2; }
    # Without --allowerasing dnf removes nothing.
    dnf install -y "$@" || { log "dnf refused the bundle"; exit 2; }
    # Upgrades leave these packages alone until a new bundle replaces them. dnf.conf has no
    # comments at the end of a line: the marker is the line before.
    conf=/etc/dnf/dnf.conf
    [ -f "$conf" ] || printf '[main]\n' > "$conf"
    sed -i '/^# a22x-phone-ui$/,+1d' "$conf"
    sed -i "/^\[main\]/a # a22x-phone-ui\nexcludepkgs=$(echo $names | tr ' ' ',')" "$conf"
    ;;
pacman)
    set --
    names=
    while read -r name version; do
        case "$name$version" in ''|*[!A-Za-z0-9+._:-]*) log "bad line in install.list"; exit 2 ;; esac
        f=$(ls "$STATE/repo/$name-$version-"*.pkg.tar.* 2>/dev/null | head -n 1)
        [ -n "$f" ] || { log "missing package $name $version"; exit 2; }
        set -- "$@" "$f"
        names="$names $name"
    done < "$STATE/install.list"
    [ "$#" -gt 0 ] || { log "empty install.list"; exit 2; }
    pacman -U --noconfirm --needed "$@" || { log "pacman refused the bundle"; exit 2; }
    # Upgrades leave these packages alone until a new bundle replaces them.
    sed -i '/# a22x-phone-ui$/d' /etc/pacman.conf
    sed -i "/^\[options\]/a IgnorePkg = $(echo $names) # a22x-phone-ui" /etc/pacman.conf
    ;;
esac
printf '%s\n' "$want" > "$STATE/installed"
log "done: $want"
