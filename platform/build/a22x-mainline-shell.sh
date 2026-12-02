#!/bin/sh
# Install the native Mainline Shell package in the target system.
set -eu
family=${1:?package manager required}
. /etc/os-release
machine=$(uname -m)
case "$machine:$family:$ID:${VERSION_ID:-}" in
    aarch64:apt:debian:13) target=debian-13-arm64 ;;
    aarch64:apt:mobian:13*) target=mobian-13-arm64 ;;
    aarch64:apt:ubuntu:24.04|aarch64:apt:ubuntu:26.04) target=ubuntu-$VERSION_ID-arm64 ;;
    aarch64:dnf:fedora:45) target=fedora-45-arm64 ;;
    aarch64:pacman:arch:*|aarch64:pacman:archarm:*) target=archlinuxarm-arm64 ;;
    aarch64:pacman:manjaro:*|aarch64:pacman:manjaro-arm:*) target=manjaro-arm64 ;;
    *) echo "No Mainline Shell package channel for $ID ${VERSION_ID:-} ($machine, $family)" >&2; exit 1 ;;
esac
url=https://raw.githubusercontent.com/Dodaskot/mainline-recovery/mainline-shell-packages/$target
key=/opt/a22x-conn/build/keys/mainline-shell.gpg
fingerprint=AF8FA89C6EF24A2CC551E6BEB527FBF797719246
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export GNUPGHOME=$work/gnupg
mkdir -m 700 "$GNUPGHOME"
actual=$(gpg --no-options --batch --with-colons --show-keys "$key" |
    awk -F: '$1=="pub"{primary=1; next} primary && $1=="fpr"{print $10; primary=0}')
[ "$actual" = "$fingerprint" ] || { echo "Mainline Shell signing key mismatch" >&2; exit 1; }

case "$family" in
apt)
    repo=/etc/apt/sources.list.d/mainline-shell.list
    install -Dm644 "$key" /usr/share/keyrings/a22x-mainline-shell.gpg
    echo "deb [signed-by=/usr/share/keyrings/a22x-mainline-shell.gpg] $url ./" > "$repo"
    # Download from this signed repository, then let all distro sources resolve dependencies.
    signed_apt() {
        apt-get -o Dir::Etc::sourcelist="$repo" -o Dir::Etc::sourceparts=- \
            -o APT::Get::List-Cleanup=false -o APT::Update::Error-Mode=any "$@"
    }
    signed_apt update
    cd "$work"
    signed_apt download mainline-shell
    set -- "$work"/mainline-shell_*.deb
    [ "$#" = 1 ] && [ -f "$1" ] || exit 1
    apt-get install -y --no-install-recommends "$1"
    ;;
dnf)
    armored=/etc/pki/rpm-gpg/RPM-GPG-KEY-mainline-shell
    gpg --no-options --batch --import "$key"
    gpg --no-options --batch --armor --export "$fingerprint" > "$armored"
    rpm --import "$armored"
    cat > /etc/yum.repos.d/mainline-shell.repo <<CONF
[mainline-shell]
name=Mainline Shell
baseurl=$url/
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=file://$armored
CONF
    dnf -y --refresh install --from-repo=mainline-shell mainline-shell
    ;;
pacman)
    pacman-key --add "$key"
    pacman-key --lsign-key "$fingerprint"
    repo=/etc/pacman.d/a22x-mainline-shell.conf
    if ! grep -Fxq "Include = $repo" /etc/pacman.conf; then
        if grep -Eq '^[[:space:]]*\[mainline-shell\]' /etc/pacman.conf; then
            echo "An existing mainline-shell repository needs review in /etc/pacman.conf" >&2
            exit 1
        fi
        printf '\nInclude = %s\n' "$repo" >> /etc/pacman.conf
    fi
    printf '[mainline-shell]\nSigLevel = Required DatabaseRequired\nServer = %s\n' "$url" > "$repo"
    pacman -Syu --noconfirm --needed mainline-shell/mainline-shell
    ;;
esac
test -x /usr/bin/mainline-shell-session
test -f /usr/share/wayland-sessions/mainline-shell.desktop
