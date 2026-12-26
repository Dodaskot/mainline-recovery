#!/bin/sh
# SPDX-License-Identifier: MIT
# a22x-phone-ui.sh: the A22x builds of Phosh, GNOME Calls, Chatty, GNOME Settings and what belongs to
# them (mainline-shell, packaging/a22x/ui), in place of the distribution's own. Unofficial builds.
#
#   install    (default) the set this recovery names. The first start and its retry timer run it.
#   update     the newest published set, if its list carries this project's signature
#   official   back to the distribution's packages; install then leaves them alone
#   check      after a system upgrade: does every program still find its libraries? If not: official
#   status     one line for the screen
#
# Trust: this file names the SHA-256 of the list of its release (INDEX_SHA256), the list names each
# bundle's, the bundle each package's. An update's list must be signed with the key in keys/.
# Nothing is changed before everything is downloaded and checked. The distribution's Phosh is there
# first, so a refused or missing bundle leaves a working system.
#
# Exit status: 0 done (or nothing to do), 1 no bundle for this system or no Phosh, 2 refused: a
# wrong checksum or signature, or the package manager; the distribution's packages stay,
# 3 the network failed: try again later.
set -u
REVISION=a22x3
INDEX_SHA256=a64b469a962eaddeb85b1d87ece21a910b3d1581550dbec1e073bd65058f8b10
DOWNLOADS=${A22X_PHONE_UI_DOWNLOADS:-https://github.com/Dodaskot/mainline-recovery/releases/download}
CURRENT=phone-ui-current  # the release whose signed list names the newest set
HERE=$(cd "$(dirname "$0")" && pwd)
KEY=$HERE/keys/a22x-phone-ui.pem
STATE=/var/lib/a22x-phone-ui
CACHE=/var/cache/a22x-build/packages
# The set's programs, and those of the distribution that share its libgmobile (the compositor, the keyboard).
PROGRAMS=${A22X_PHONE_UI_PROGRAMS:-'/usr/bin/gnome-calls /usr/bin/chatty /usr/bin/gnome-control-center /usr/bin/gnome-contacts /usr/bin/phoc /usr/bin/phosh-osk-stevia /usr/libexec/phosh /usr/lib/phosh/phosh /usr/lib/phosh/plugins/*.so /usr/lib/*/phosh/plugins/*.so /usr/lib64/phosh/plugins/*.so'}
log() { echo "a22x-phone-ui: $*"; }
note() { mkdir -p "$STATE"; printf '%s\n' "$*" > "$STATE/result.new" && mv -f "$STATE/result.new" "$STATE/result"; chmod 755 "$STATE"; chmod 644 "$STATE/result"; log "$*"; }

mode=${1:-install}
case "$mode" in install|update|official|check|status) ;; *) log "unknown command $mode"; exit 2 ;; esac
if [ "$mode" = status ]; then
    cat "$STATE/result" 2>/dev/null || echo "the distribution's phone programs"
    exit 0
fi
[ "$(id -u)" = 0 ] || { log "run this as root"; exit 2; }
[ "$(uname -m)" = aarch64 ] || exit 1
. /etc/os-release
VERSION_ID=${VERSION_ID:-}
major=${VERSION_ID%%.*}
# Mobian is Debian 13 with its own Phosh: the Debian 13 bundle, refused if it would remove anything.
# The SIM marks are colour emoji of the system's font: without one they are empty boxes.
case "${ID:-}" in
debian|mobian) target=debian-${major:-13} family=apt font=fonts-noto-color-emoji ;;
ubuntu) target=ubuntu-$VERSION_ID family=apt font=fonts-noto-color-emoji ;;
fedora) target=fedora-$VERSION_ID family=dnf font=google-noto-color-emoji-fonts ;;
arch|archarm) target=archlinuxarm family=pacman font=noto-fonts-emoji ;;
*) log "no packages for ${ID:-this system}"; exit 1 ;;
esac
case "$family" in
apt) installed() { [ "$(dpkg-query -W -f='${db:Status-Status}' "$1" 2>/dev/null)" = installed ]; } ;;
dnf) installed() { rpm -q "$1" >/dev/null 2>&1; } ;;
pacman) installed() { pacman -Q "$1" >/dev/null 2>&1; } ;;
esac
installed phosh || { log "Phosh is not installed"; rm -f "$STATE/pending"; exit 1; }
mkdir -p "$STATE" "$CACHE" && chmod 755 "$STATE"

# Package names of the set installed now, one per line.
names() {
    case "$family" in
    apt) sed 's#/.*##' "$STATE/install.list" ;;
    *) awk '{print $1}' "$STATE/install.list" ;;
    esac 2>/dev/null
}
unpin() {
    case "$family" in
    apt) rm -f /etc/apt/sources.list.d/a22x-phone-ui.list /etc/apt/preferences.d/a22x-phone-ui ;;
    dnf) [ ! -f /etc/dnf/dnf.conf ] || sed -i '/^# a22x-phone-ui$/,+1d' /etc/dnf/dnf.conf ;;
    pacman) sed -i '/# a22x-phone-ui$/d' /etc/pacman.conf; rm -f /etc/pacman.d/hooks/a22x-phone-ui.hook ;;
    esac
}
# What the programs do not find: libraries, their versions, and symbols (a library may keep its name and
# lose a function). A plugin takes symbols from the program that loads it: what it lacked when the set was
# installed is known and does not count. ldd runs only on the programs above.
gaps() {
    for program in $PROGRAMS; do
        [ -f "$program" ] || continue
        ldd -r "$program" 2>&1 | awk -v p="${program##*/}" '
            /=> not found/ { print p, $1; next }
            /version .* not found/ { match($0, /version .* not found/); print p, substr($0, RSTART, RLENGTH - 10); next }
            /^undefined symbol: / { print p, $3 }'
    done | sort -u
}
broken() {
    gaps > "$STATE/gaps.new"
    if [ -f "$STATE/known-gaps" ]; then grep -vxFf "$STATE/known-gaps" "$STATE/gaps.new"
    else awk '$1 !~ /\.so$/ || $2 ~ /^lib|^version/' "$STATE/gaps.new"; fi | head -n 4 | tr '\n' ';' | sed 's/;$//; s/;/; /g'
}
# Packages of a set carry "+a22x" and the set's number in their version.
ours() { dpkg-query -W -f='${db:Status-Status} ${Version} ${Package}\n' 2>/dev/null | awk '$1 == "installed" && $2 ~ /[+]a22x[0-9]+~/ {print $3}'; }
# The version the distribution offers. Asked without the installed packages: APT never prefers an older one to those.
offered() { apt-cache -o Dir::State::status=/dev/null policy "$1" 2>/dev/null | awk '$1 == "Candidate:" && $2 != "(none)" {print $2}'; }
# Whether a package that goes has its successor in the set, which says so itself (Replaces: the keyboard
# for the one before it, GTK for its media part). Besides, GNOME's first-start assistant may go:
# recovery made the user, and the assistant of Debian 13 does not fit the set's settings daemon.
replaced() {
    [ "$1" != gnome-initial-setup ] || return 0
    awk -v want="$1" '/^Replaces:/ { sub(/^Replaces:/, ""); n = split($0, a, ","); for (i = 1; i <= n; i++) { split(a[i], w, " "); if (w[1] == want) found = 1 } }
        END { exit !found }' "$STATE/repo/Packages" 2>/dev/null
}
# Installed packages built from the same source as one that the set takes from trixie-backports: they need
# each other in one version, and APT would remove those it is not told about.
siblings() {
    dpkg-query -W -f='${db:Status-Status} ${source:Package} ${Package}\n' 2>/dev/null | awk -v want=" $* " '
        $1 == "installed" { source[$3] = $2; if (index(want, " " $3 "/trixie-backports ")) take[$2] = 1 }
        END { for (n in source) if ((source[n] in take) && !index(want, " " n "/trixie-backports ")) print n }' | sort |
    while read -r sibling; do
        ! apt-cache madison "$sibling" 2>/dev/null | grep -q 'trixie-backports' || echo "$sibling/trixie-backports"
    done
}
official() {
    list=$(names)
    unpin
    [ -n "$list" ] || { printf 'official\n' > "$STATE/choice"; rm -f "$STATE/pending"; return 0; }
    case "$family" in
    apt)
        apt-get update || return 3
        # Every package of the set, also the libraries it brought, at the version the distribution offers;
        # what the distribution does not have goes. Nothing else may.
        set --
        for name in $(ours); do
            version=$(offered "$name")
            if [ -n "$version" ]; then set -- "$@" "$name=$version"; else set -- "$@" "$name-"; fi
        done
        # What the set took the place of comes back: without it Debian has no keyboard on the screen.
        for name in $(cat "$STATE/replaced" 2>/dev/null); do
            [ -z "$(offered "$name")" ] || set -- "$@" "$name"
        done
        if [ "$#" -gt 0 ]; then
            export DEBIAN_FRONTEND=noninteractive
            plan=$(apt-get -s -y --no-install-recommends --allow-downgrades install "$@" 2>&1) || { printf '%s\n' "$plan" | tail -n 20; return 2; }
            foreign=$(printf '%s\n' "$plan" | awk '$1 == "Remv" && $3 !~ /[+]a22x[0-9]+~/ {print $2}')
            [ -z "$foreign" ] || { log "the way back would remove $foreign"; return 2; }
            apt-get install -y --no-install-recommends --allow-downgrades "$@" || return 2
        fi ;;
    dnf)
        theirs= own=
        for name in $(rpm -qa --qf '%{RELEASE} %{NAME}\n' | awk '$1 ~ /[.]a22x[0-9]+$/ {print $2}'); do
            if [ -n "$(dnf -q repoquery --available "$name" 2>/dev/null)" ]; then theirs="$theirs $name"; else own="$own $name"; fi
        done
        # shellcheck disable=SC2086
        [ -z "$theirs" ] || dnf distro-sync -y $theirs || return 2
        # What the distribution does not have goes; rpm refuses when something needs it.
        # shellcheck disable=SC2086
        [ -z "$own" ] || rpm -e $own || log "still installed:$own" ;;
    pacman)
        set --
        for name in $list; do
            if pacman -Si "$name" >/dev/null 2>&1; then set -- "$@" "$name"; fi
        done
        [ "$#" -gt 0 ] || return 3
        pacman -S --noconfirm "$@" || return 2 ;;
    esac
    rm -rf "$STATE/installed" "$STATE/install.list" "$STATE/repo" "$STATE/revision" "$STATE/pending" "$STATE/known-gaps" "$STATE/gaps.new" "$STATE/replaced"
    printf 'official\n' > "$STATE/choice"
    note "the distribution's phone programs are installed; restart the phone"
}

case "$mode" in
official)
    official; status=$?
    [ $status -eq 0 ] || { [ ! -f "$STATE/install.list" ] || log "the way back did not finish"; note "the distribution's phone programs could not be installed; try again with Wi-Fi"; }
    exit $status ;;
check)
    # Started by the package manager's own hook: it ends first.
    waited=0
    while [ -e /var/lib/pacman/db.lck ] && [ $waited -lt 120 ]; do sleep 5; waited=$((waited + 1)); done
    rm -f "$STATE/recheck"
    [ -f "$STATE/installed" ] || exit 0
    lost=$(broken)
    [ -n "$lost" ] || exit 0
    log "missing libraries after an upgrade: $lost"
    official || { note "a system upgrade broke the phone programs ($lost); connect Wi-Fi: the distribution's come back"; : > "$STATE/repair"; exit 2; }
    rm -f "$STATE/repair"
    exit 0 ;;
install)
    if [ -f "$STATE/repair" ]; then sh "$0" check; exit $?; fi
    if [ "$(cat "$STATE/choice" 2>/dev/null)" = official ]; then log "the distribution's programs were chosen"; exit 0; fi ;;
update)
    rm -f "$STATE/choice"
    # After the way back, or before the first set: the one this recovery names comes first.
    [ -f "$STATE/installed" ] || exec sh "$0" install ;;
esac

command -v curl >/dev/null || { log "curl is missing"; : > "$STATE/pending"; exit 3; }
# Every download resumes a part left by a dropped connection.
get() {
    curl -fsSL --retry 4 --retry-delay 3 --connect-timeout 30 --max-time 1800 -C - -o "$2.part" "$1" || {
        # Refused by the server (also a part that is whole already): the next try starts anew.
        case $? in 22|33|36) rm -f "$2.part" ;; esac
        [ "${3:-}" != fresh ] || rm -f "$2.part"
        return 3
    }
    mv -f "$2.part" "$2"
}
later() { : > "$STATE/pending"; note "$1; it is installed when the network is there"; exit 3; }
matches() { echo "$2  $1" | sha256sum -c - >/dev/null 2>&1; }
hex64() { case "$1" in *[!0-9a-f]*|'') return 1 ;; esac; [ ${#1} -eq 64 ]; }

index=$CACHE/phone-ui-packages.txt
if [ "$mode" = install ]; then
    release=phone-ui-$REVISION
    hex64 "$INDEX_SHA256" || { log "this recovery names no phone program release"; exit 1; }
    if ! matches "$index" "$INDEX_SHA256"; then
        rm -f "$index" "$index.part"
        get "$DOWNLOADS/$release/phone-ui-packages.txt" "$index" fresh || later "the list of the phone programs could not be read"
        matches "$index" "$INDEX_SHA256" || { rm -f "$index"; note "the list of the phone programs is not the published one; the distribution's stay"; exit 2; }
    fi
    number=${REVISION#a22x}
else
    [ -f "$KEY" ] && command -v openssl >/dev/null || { note "updates of the phone programs come with the next Mainline Recovery"; exit 1; }
    new=$CACHE/current; rm -f "$new" "$new.sig" "$new.part" "$new.sig.part"
    get "$DOWNLOADS/$CURRENT/phone-ui-packages.txt" "$new" fresh && get "$DOWNLOADS/$CURRENT/phone-ui-packages.txt.sig" "$new.sig" fresh ||
        { note "no connection: the phone programs were not updated"; exit 3; }
    openssl pkeyutl -verify -pubin -inkey "$KEY" -rawin -in "$new" -sigfile "$new.sig" >/dev/null 2>&1 ||
        { rm -f "$new" "$new.sig"; note "the update of the phone programs is not signed by this project; nothing was changed"; exit 2; }
    # First line of a signed list: "# phone-ui NUMBER". An older list is not taken again.
    number=$(sed -n '1s/^# phone-ui \([0-9][0-9]*\)$/\1/p' "$new")
    [ -n "$number" ] || { note "the list of the update cannot be read; nothing was changed"; exit 2; }
    [ "$number" -gt "$(cat "$STATE/revision" 2>/dev/null || echo 0)" ] || { note "the phone programs are up to date"; exit 0; }
    release=phone-ui-a22x$number index=$new
fi
want="$target a22x$number"
have=$(cat "$STATE/installed" 2>/dev/null)
# The same set, or a newer one from an update, stays.
if [ "$have" = "$want" ] || { [ "${have% *}" = "$target" ] && [ "$(cat "$STATE/revision" 2>/dev/null || echo 0)" -ge "$number" ]; }; then
    rm -f "$STATE/pending"
    log "already there: $have"
    exit 0
fi
line=$(awk -v t="$target" '$1 == t { print; exit }' "$index")
[ -n "$line" ] || { rm -f "$STATE/pending"; note "no A22x phone programs for this system yet; the distribution's stay"; exit 1; }
file=$(printf '%s\n' "$line" | awk '{print $2}')
sum=$(printf '%s\n' "$line" | awk '{print $3}')
case "$file" in */*|''|.*|*[!A-Za-z0-9._-]*) log "bad line in the list"; exit 2 ;; esac
hex64 "$sum" || { log "bad line in the list"; exit 2; }
path=$CACHE/$file
if ! matches "$path" "$sum"; then
    log "downloading $file"
    rm -f "$path"
    get "$DOWNLOADS/$release/$file" "$path" || later "the phone programs could not be downloaded"
    # A part kept from another try may not fit: once more from the start before it counts as wrong.
    matches "$path" "$sum" || { rm -f "$path"; get "$DOWNLOADS/$release/$file" "$path" fresh || later "the phone programs could not be downloaded"; }
    matches "$path" "$sum" || { rm -f "$path"; note "the phone programs are not the published ones; the distribution's stay"; exit 2; }
fi

# The bundle: a22x-ui-TARGET/repo (packages and their SHA256SUMS) and a22x-ui-TARGET/install.list.
new=$STATE/new
rm -rf "$new"
mkdir -p "$new"
tar -C "$new" -xf "$path" || { rm -rf "$new"; log "$file cannot be unpacked"; exit 2; }
top=$new/a22x-ui-$target
[ -s "$top/install.list" ] && [ -f "$top/repo/SHA256SUMS" ] || { log "$file has no install.list or SHA256SUMS"; exit 2; }
(cd "$top/repo" && sha256sum -c SHA256SUMS >/dev/null 2>&1) || { log "a package in $file does not match its SHA-256"; exit 2; }
# Kept until the new set is in: a failure puts them back.
rm -rf "$STATE/before"; mkdir -p "$STATE/before"
for item in repo install.list; do [ ! -e "$STATE/$item" ] || mv "$STATE/$item" "$STATE/before/"; done
mv "$top/repo" "$STATE/repo"
mv "$top/install.list" "$STATE/install.list"
rm -rf "$new"
chmod -R a+rX "$STATE"
refuse() {
    rm -rf "$STATE/repo" "$STATE/install.list"
    for item in repo install.list; do [ ! -e "$STATE/before/$item" ] || mv "$STATE/before/$item" "$STATE/$item"; done
    rm -rf "$STATE/before"
    [ -f "$STATE/installed" ] || unpin
    [ "${2:-2}" -ne 3 ] || : > "$STATE/pending"
    note "$1"
    exit "${2:-2}"
}
refused="the package manager refused the phone programs; the ones there stay"

# install.list: APT names (Debian may add /trixie-backports), RPM "name version arch", pacman "name version".
set --
case "$family" in
apt)
    while IFS= read -r pkg; do
        case "$pkg" in
        */trixie-backports) name=${pkg%/*} ;;
        *) name=$pkg ;;
        esac
        case "$name" in ''|*[!a-z0-9+.-]*) refuse "bad package name in install.list" ;; esac
        set -- "$@" "$pkg"
    done < "$STATE/install.list"
    printf 'deb [trusted=yes] file:%s/repo ./\n' "$STATE" > /etc/apt/sources.list.d/a22x-phone-ui.list
    # Only this local repository has no origin; its packages win over the distribution's.
    printf 'Package: *\nPin: origin ""\nPin-Priority: 1001\n' > /etc/apt/preferences.d/a22x-phone-ui
    case "$target" in
    debian-*)
        # GTK and phoc of this build need Wayland and xkbcommon from trixie-backports, the call buttons of
        # headsets its PipeWire (all named in install.list); everything else keeps the suite's normal priority.
        grep -rqs 'trixie-backports' /etc/apt/sources.list /etc/apt/sources.list.d ||
            echo "deb http://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/a22x-backports.list ;;
    esac
    export DEBIAN_FRONTEND=noninteractive
    set -- "$@" "$font"
    apt-get update || refuse "the package servers could not be reached; the phone programs are installed later" 3
    # shellcheck disable=SC2046
    set -- "$@" $(siblings "$@")
    # A populated system (Mobian) must not lose a package for this, except to its successor.
    plan=$(apt-get -s -y --no-install-recommends install "$@" 2>&1) || { printf '%s\n' "$plan" | tail -n 20; refuse "$refused"; }
    foreign=
    for name in $(printf '%s\n' "$plan" | awk '$1 == "Remv" {print $2}'); do replaced "${name%%:*}" || foreign="$foreign $name"; done
    if [ -n "$foreign" ]; then
        log "would be removed:$foreign"
        refuse "the phone programs would remove packages of this system; the distribution's stay"
    fi
    apt-get -y --no-install-recommends install "$@" || refuse "$refused"
    for name in $(printf '%s\n' "$plan" | awk '$1 == "Remv" {print $2}'); do echo "${name%%:*}" >> "$STATE/replaced"; done
    ;;
dnf)
    names=
    while read -r name version arch; do
        case "$name$version$arch" in ''|*[!A-Za-z0-9+._-]*) refuse "bad line in install.list" ;; esac
        f=$STATE/repo/$name-$version.$arch.rpm
        [ -f "$f" ] || refuse "missing $name-$version.$arch.rpm"
        set -- "$@" "$f"
        names="$names $name"
    done < "$STATE/install.list"
    set -- "$@" "$font"
    # Without --allowerasing dnf removes nothing.
    dnf install -y "$@" || refuse "$refused"
    # Upgrades leave these packages alone until a new bundle replaces them. dnf.conf has no
    # comments at the end of a line: the marker is the line before.
    conf=/etc/dnf/dnf.conf
    [ -f "$conf" ] || printf '[main]\n' > "$conf"
    sed -i '/^# a22x-phone-ui$/,+1d' "$conf"
    sed -i "/^\[main\]/a # a22x-phone-ui\nexcludepkgs=$(echo $names | tr ' ' ',')" "$conf"
    ;;
pacman)
    names=
    while read -r name version; do
        case "$name$version" in ''|*[!A-Za-z0-9+._:-]*) refuse "bad line in install.list" ;; esac
        f=$(ls "$STATE/repo/$name-$version-"*.pkg.tar.* 2>/dev/null | head -n 1)
        [ -n "$f" ] || refuse "missing package $name $version"
        set -- "$@" "$f"
        names="$names $name"
    done < "$STATE/install.list"
    installed "$font" || pacman -S --noconfirm --needed "$font" || refuse "$font could not be downloaded; the phone programs are installed later" 3
    # What the set needs from the distribution is downloaded first: a lost network changes nothing.
    pacman -Uw --noconfirm "$@" || refuse "packages the phone programs need could not be downloaded; they are installed later" 3
    pacman -U --noconfirm --needed "$@" || refuse "$refused"
    # Upgrades leave these packages alone until a new bundle replaces them.
    sed -i '/# a22x-phone-ui$/d' /etc/pacman.conf
    sed -i "/^\[options\]/a IgnorePkg = $(echo $names) # a22x-phone-ui" /etc/pacman.conf
    # Arch replaces libraries under a program that stays: look after every upgrade.
    mkdir -p /etc/pacman.d/hooks
    printf '%s\n' '[Trigger]' 'Operation = Upgrade' 'Type = Path' 'Target = usr/lib/*.so*' '' '[Action]' \
        'Description = Checking the A22x phone programs...' 'When = PostTransaction' \
        "Exec = /bin/sh -c '[ ! -f $STATE/installed ] || : > $STATE/recheck'" > /etc/pacman.d/hooks/a22x-phone-ui.hook
    ;;
esac
printf '%s\n' "$want" > "$STATE/installed"
printf '%s\n' "$number" > "$STATE/revision"
rm -rf "$STATE/before" "$STATE/pending" "$STATE/recheck" "$STATE/known-gaps"
lost=$(broken)
[ -n "$lost" ] || mv -f "$STATE/gaps.new" "$STATE/known-gaps"
if [ -n "$lost" ]; then
    log "this system lacks libraries of the set: $lost"
    if official; then note "the phone programs do not fit this system yet; the distribution's are installed"
    else : > "$STATE/repair"; note "the phone programs do not start on this system; connect Wi-Fi: the distribution's come back"; fi
    exit 2
fi
rm -f "$path"
note "the A22x phone programs are installed (a22x$number)"
