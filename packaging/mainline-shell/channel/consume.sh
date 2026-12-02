#!/bin/sh
# SPDX-License-Identifier: MIT
# Run only in the ephemeral native CI consumer. All package downloads are anonymous.
set -eu
[ -f /.dockerenv ] && [ "$(id -u)" = 0 ] && [ "${MAINLINE_SHELL_CHANNEL_CI:-}" = 1 ] || exit 2
target=$1
case "$target" in *-arm64) test "$(uname -m)" = aarch64 ;; *-amd64) test "$(uname -m)" = x86_64 ;; *) exit 2 ;; esac
raw=https://raw.githubusercontent.com/Dodaskot/mainline-recovery
channel=$raw/mainline-shell-packages
fingerprint=AF8FA89C6EF24A2CC551E6BEB527FBF797719246
. /etc/os-release
sandbox=
case "$ID" in
  debian|ubuntu|mobian)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y --no-install-recommends ca-certificates curl gpg desktop-file-utils
    ;;
  fedora)
    dnf -y install ca-certificates 'curl' gnupg2 desktop-file-utils --allowerasing
    ;;
  arch|archarm|manjaro|manjaro-arm)
    pacman-key --init
    case "$target" in
      archlinux-amd64) pacman-key --populate archlinux ;;
      archlinuxarm-arm64) pacman-key --populate archlinuxarm ;;
      manjaro-arm64) pacman-key --populate archlinuxarm manjaro manjaro-arm ;;
    esac
    case "$(LC_ALL=C pacman -S --help)" in
      *--disable-sandbox-filesystem*) sandbox=--disable-sandbox-filesystem ;;
      *--disable-sandbox*) sandbox=--disable-sandbox ;;
    esac
    pacman -Syu $sandbox --noconfirm --needed curl ca-certificates gnupg desktop-file-utils
    ;;
  *) exit 2 ;;
esac
curl -fsSL --retry 3 "$channel/mainline-shell.asc" -o /tmp/mainline-shell.asc
# Accept exactly one primary key with the established full fingerprint.
actual=$(gpg --batch --with-colons --show-keys /tmp/mainline-shell.asc | awk -F: '$1=="pub"{nextf=1; next} nextf && $1=="fpr"{print $10; nextf=0}')
test "$actual" = "$fingerprint"

case "$ID" in
  debian|ubuntu|mobian) install -Dm644 /tmp/mainline-shell.asc /etc/apt/keyrings/mainline-shell.asc ;;
  fedora)
    install -Dm644 /tmp/mainline-shell.asc /etc/pki/rpm-gpg/RPM-GPG-KEY-mainline-shell
    rpm --import /etc/pki/rpm-gpg/RPM-GPG-KEY-mainline-shell
    ;;
  *) pacman-key --add /tmp/mainline-shell.asc; pacman-key --lsign-key "$fingerprint" ;;
esac
configure() {
    url=$1/$target
    case "$ID" in
      debian|ubuntu|mobian)
        echo "deb [signed-by=/etc/apt/keyrings/mainline-shell.asc] $url ./" > /etc/apt/sources.list.d/mainline-shell.list
        apt-get update -qq -o APT::Update::Error-Mode=any
        apt-cache policy mainline-shell
        ;;
      fedora)
        cat > /etc/yum.repos.d/mainline-shell.repo <<EOF
[mainline-shell]
name=Mainline Shell development packages
baseurl=$url/
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-mainline-shell
EOF
        dnf clean metadata
        ;;
      *)
        cp /etc/pacman.conf /tmp/channel-pacman.conf
        cat >> /tmp/channel-pacman.conf <<EOF

[mainline-shell]
SigLevel = Required DatabaseRequired
Server = $url
EOF
        pacman --config /tmp/channel-pacman.conf -Syy $sandbox --noconfirm
        pacman --config /tmp/channel-pacman.conf -Si mainline-shell/mainline-shell
        ;;
    esac
}
install_named() {
    case "$ID" in
      debian|ubuntu|mobian) apt-get install -y --no-install-recommends mainline-shell ;;
      fedora) dnf -y install mainline-shell ;;
      *) pacman --config /tmp/channel-pacman.conf -S $sandbox --noconfirm mainline-shell/mainline-shell ;;
    esac
}
version() {
    case "$ID" in
      debian|ubuntu|mobian) dpkg-query -W -f='${Version}' mainline-shell ;;
      fedora) rpm -q --qf '%{VERSION}-%{RELEASE}' mainline-shell ;;
      *) pacman -Q mainline-shell | awk '{print $2}' ;;
    esac
}
check_install() {
    installed=$(version)
    echo "Expected $1, installed $installed"
    test "$installed" = "$1"
    /usr/bin/mainline-shell --help
    test -x /usr/bin/mainline-shell-session
    desktop-file-validate /usr/share/wayland-sessions/mainline-shell.desktop
    python3 -c 'from gi.repository import Gio; assert Gio.AppInfo'
}
previous=${PRIOR_VERSION:-}
if [ -n "$previous" ]; then
    configure "$raw/$PRIOR_COMMIT"
    install_named
    check_install "$previous"
fi
configure "$channel"
if [ -z "$previous" ]; then
    install_named
else
    case "$ID" in
      debian|ubuntu|mobian) apt-get install -y --only-upgrade mainline-shell ;;
      fedora) dnf -y upgrade mainline-shell ;;
      *) pacman --config /tmp/channel-pacman.conf -Su $sandbox --noconfirm ;;
    esac
fi
check_install "$EXPECTED_VERSION"
case "$ID" in
  debian|ubuntu|mobian) apt-get purge -y mainline-shell ;;
  fedora) dnf -y remove --setopt=clean_requirements_on_remove=False mainline-shell ;;
  *) pacman -R --noconfirm mainline-shell ;;
esac
test ! -e /usr/bin/mainline-shell
test ! -e /usr/bin/mainline-shell-session
test ! -e /usr/share/wayland-sessions/mainline-shell.desktop
python3 - "$target" "$channel/$target" "$fingerprint" "$previous" "$EXPECTED_VERSION" <<'PY'
import json, pathlib, sys
target, url, key, previous, current = sys.argv[1:]
data = dict(target=target, repository=url, fingerprint=key, authenticated_install=current,
            upgraded_from=previous or None, dependencies_resolved=True, elf_loaded=True,
            session_entry_valid=True, removed=True)
pathlib.Path('/out/consumer.json').write_text(json.dumps(data, indent=2) + '\n')
PY
