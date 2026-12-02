#!/bin/sh
# SPDX-License-Identifier: MIT
# Run "sh termux.sh setup" once and "sh termux.sh start" from Termux.
set -eu
guest=mainline-shell-trixie
copy_guest_script() {
    proot-distro login "$guest" -- sh -ec '
        target=$1
        install -d "$(dirname -- "$target")"
        staging=$(mktemp "$target.XXXXXXXX")
        cleanup_copy() { rm -f -- "$staging"; }
        trap cleanup_copy EXIT
        cat > "$staging"
        test -s "$staging"
        chmod 755 "$staging"
        mv -- "$staging" "$target"
    ' sh "$2" < "$1"
}
case ${1:-} in
setup)
    command -v pkg >/dev/null || { echo "Run setup in the Android Termux app." >&2; exit 1; }
    command -v proot-distro >/dev/null || pkg install -y proot-distro
    if ! command -v termux-x11 >/dev/null; then
        pkg install -y x11-repo
        pkg install -y termux-x11-nightly
    fi
    if ! proot-distro login "$guest" -- /bin/true 2>/dev/null; then
        proot-distro install debian:trixie --name "$guest"
    fi
    sources=$(dirname -- "$0")/../../ui/gpu
    if [ -f "$sources/glass_gpu.c" ]; then
        command -v clang >/dev/null || pkg install -y clang
        native=$(mktemp "${TMPDIR:?}/glass-gpu.XXXXXXXX")
        trap 'rm -f -- "$native"' EXIT
        if clang --target=aarch64-linux-android30 -O2 -std=c11 -DMAINLINE_SHELL "$sources/glass_gpu.c" -o "$native" -ldl -lm && "$native" --probe; then
            copy_guest_script "$native" /usr/local/lib/mainline-android-preview/glass_gpu.android
        fi
        rm -f -- "$native"
        trap - EXIT
    fi
    if [ -f "$(dirname -- "$0")/android_gravity.c" ] && command -v clang >/dev/null; then
        sh "$0" setup-gravity || echo "Android gravity unavailable to the guest." >&2
    fi
    supervisor=$(dirname -- "$0")/../session/session-start
    if [ -f "$supervisor" ]; then
        copy_guest_script "$supervisor" /usr/local/lib/mainline-android-preview/session-start
    fi
    copy_guest_script "$0" /usr/local/bin/mainline-android-preview
    exec proot-distro login "$guest" -- /usr/local/bin/mainline-android-preview guest-setup
    ;;
setup-gravity)
    # Android's linker selects the libandroid/APEX namespace from the
    # executable's location. Keep it in Termux app storage, also visible
    # inside PRoot, and expose its usual guest path through a symlink.
    host_dir="$HOME/.local/share/mainline-shell-preview"
    install -d -m700 "$host_dir"
    native=$(mktemp "$host_dir/.gravity.XXXXXXXX")
    trap 'rm -f -- "$native"' EXIT
    clang --target=aarch64-linux-android30 -O2 -std=c11 "$(dirname -- "$0")/android_gravity.c" -landroid -o "$native"
    chmod 700 "$native"
    proot-distro login "$guest" --shared-tmp -- sh -ec '
        target=$1
        candidate=$2
        dir=/usr/local/lib/mainline-android-preview
        install -d "$dir"
        stage=$(mktemp -d "$dir/.gravity-link.XXXXXXXX")
        cleanup_link() { rm -f -- "$stage/gravity.android"; rmdir -- "$stage"; }
        trap cleanup_link EXIT
        ln -s -- "$candidate" "$stage/gravity.android"
        "$stage/gravity.android" --probe >/dev/null
        if ! cmp -s "$candidate" "$target"; then mv -f -- "$candidate" "$target"; fi
        if [ "$(readlink "$dir/gravity.android" || :)" != "$target" ]; then
            ln -sfn -- "$target" "$stage/gravity.android"
            mv -Tf -- "$stage/gravity.android" "$dir/gravity.android"
        fi
        "$dir/gravity.android" --probe >/dev/null
    ' sh "$host_dir/gravity.android" "$native"
    ;;
guest-setup)
    . /etc/os-release
    [ "${VERSION_CODENAME:-}" = trixie ] && [ "$(dpkg --print-architecture)" = arm64 ] || {
        echo "This setup targets Debian 13 arm64." >&2; exit 1;
    }
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y --no-install-recommends ca-certificates curl gpg passwd
    base=https://raw.githubusercontent.com/Dodaskot/mainline-recovery/mainline-shell-packages
    key=$(mktemp)
    trap 'rm -f "$key"' EXIT
    curl -fsSL --retry 3 "$base/mainline-shell.asc" -o "$key"
    actual=$(gpg --batch --with-colons --show-keys "$key" | awk -F: '$1=="pub"{primary=1; next} primary && $1=="fpr"{print $10; primary=0}')
    [ "$actual" = AF8FA89C6EF24A2CC551E6BEB527FBF797719246 ] || { echo "Unexpected package signing key." >&2; exit 1; }
    install -Dm644 "$key" /etc/apt/keyrings/mainline-shell.asc
    echo "deb [signed-by=/etc/apt/keyrings/mainline-shell.asc] $base/debian-13-arm64 ./" > /etc/apt/sources.list.d/mainline-shell.list
    apt-get update -o APT::Update::Error-Mode=any
    apt-get install -y --no-install-recommends mainline-shell weston x11-utils xwayland foot fonts-dejavu-core
    id preview >/dev/null 2>&1 || useradd -m -s /bin/bash preview
    dpkg-query -W mainline-shell
    ;;
start)
    command -v termux-x11 >/dev/null || { echo "Run setup in Termux first." >&2; exit 1; }
    state="$HOME/.local/state/mainline-shell-preview"
    install -d -m700 "$state"
    exec 9>"$state/launch.lock"
    if ! flock -n 9; then
        exec am start --user 0 -n com.termux.x11/com.termux.x11.MainActivity
    fi
    number=4
    while [ -e "${TMPDIR:?}/.X11-unix/X$number" ] && [ "$number" -lt 16 ]; do number=$((number+1)); done
    [ "$number" -lt 16 ] || { echo "No free preview display." >&2; exit 1; }
    display=":$number"
    termux-x11 "$display" -legacy-drawing 9>&- & xpid=$!
    trap 'kill "$xpid" 2>/dev/null || :' EXIT
    trap 'exit 130' INT TERM HUP
    n=0
    until [ -S "${TMPDIR:?}/.X11-unix/X$number" ]; do
        kill -0 "$xpid" 2>/dev/null && [ "$n" -lt 100 ] || { echo "Termux:X11 could not open $display. Check its Android APK." >&2; exit 1; }
        sleep .1; n=$((n+1))
    done
    am start --user 0 -n com.termux.x11/com.termux.x11.MainActivity >/dev/null
    proot-distro login "$guest" --user preview --shared-tmp -- env DISPLAY="$display" /usr/local/bin/mainline-android-preview guest-start
    ;;
stop)
    exec proot-distro login "$guest" --user preview --shared-tmp -- /usr/local/bin/mainline-android-preview guest-stop
    ;;
guest-stop)
    record="$HOME/.cache/mainline-android-preview/runtime"
    [ -r "$record" ] || exit 0
    IFS= read -r run < "$record"
    case "$run" in /tmp/ms-wayland.*) ;; *) exit 1 ;; esac
    for ipc in "$run"/ml-sway.*/sway-ipc.*.sock "$run"/sway-ipc.*.sock; do
        [ -S "$ipc" ] || continue
        swaymsg -s "$ipc" -q exit || [ ! -S "$ipc" ]
    done
    ;;
guest-start)
    [ "$(id -u)" != 0 ] || { echo "Start as the Debian preview user." >&2; exit 1; }
    : "${DISPLAY:?The Android X11 display is required}"
    XDG_RUNTIME_DIR=$(mktemp -d /tmp/ms-wayland.XXXXXXXX)
    export XDG_RUNTIME_DIR WLR_BACKENDS=wayland WLR_RENDERER=pixman GIO_USE_VFS=local NO_AT_BRIDGE=1 MAINLINE_SHELL_ANDROID_PREVIEW=1
    native=/usr/local/lib/mainline-android-preview/glass_gpu.android
    if [ -x "$native" ]; then export MAINLINE_SHELL_GPU="${MAINLINE_SHELL_GPU:-$native}"; fi
    gravity=/usr/local/lib/mainline-android-preview/gravity.android
    if [ -x "$gravity" ]; then export MAINLINE_SHELL_GRAVITY_HELPER="${MAINLINE_SHELL_GRAVITY_HELPER-$gravity}"; fi
    unset WAYLAND_DISPLAY WAYLAND_SOCKET SWAYSOCK
    state="$HOME/.cache/mainline-android-preview"
    install -d -m700 "$state"
    printf '%s\n' "$XDG_RUNTIME_DIR" > "$state/runtime"
    trap 'rm -f -- "$state/runtime"; rm -rf --one-file-system -- "$XDG_RUNTIME_DIR"' EXIT
    # The X server reports 1280x1024 until the Android activity attaches.
    n=0
    while [ "$n" -lt 24 ] && xdpyinfo | grep -q 'dimensions: *1280x1024 pixels'; do
        sleep .25; n=$((n+1))
    done
    dimensions=$(xdpyinfo | awk '/dimensions:/ {print $2; exit}')
    width=${dimensions%x*}; height=${dimensions#*x}
    base_config=${MAINLINE_SHELL_SESSION_CONFIG:-/usr/share/mainline-shell/sway.conf}
    MAINLINE_SHELL_SESSION_CONFIG="$XDG_RUNTIME_DIR/sway.conf"
    export MAINLINE_SHELL_SESSION_CONFIG
    scale=$(awk -v w="$width" -v h="$height" 'BEGIN {s=int((w<h?w:h)/480); print (s>1?s:1)}')
    if [ -x /usr/local/lib/mainline-android-preview/session-start ]; then
        export MAINLINE_SHELL_LIBDIR=/usr/lib/mainline-shell
        sed 's@^exec /usr/lib/mainline-shell/session-start$@exec /usr/local/lib/mainline-android-preview/session-start@' "$base_config" > "$MAINLINE_SHELL_SESSION_CONFIG"
    else
        cat "$base_config" > "$MAINLINE_SHELL_SESSION_CONFIG"
    fi
    printf '\noutput * mode %sx%s scale %s\n' "$width" "$height" "$scale" >> "$MAINLINE_SHELL_SESSION_CONFIG"
    parent_socket=mainline-android-parent
    weston --socket="$parent_socket" --no-config --backend=x11 --renderer=pixman --shell=kiosk-shell.so --width="$width" --height="$height" --idle-time=0 & parent_pid=$!
    trap 'kill "$parent_pid" 2>/dev/null || :; wait "$parent_pid" 2>/dev/null || :; rm -f -- "$state/runtime"; rm -rf --one-file-system -- "$XDG_RUNTIME_DIR"' EXIT
    n=0
    until [ -S "$XDG_RUNTIME_DIR/$parent_socket" ]; do
        kill -0 "$parent_pid" 2>/dev/null && [ "$n" -lt 100 ] || exit 1
        sleep .1; n=$((n+1))
    done
    WAYLAND_DISPLAY="$parent_socket" mainline-shell-session
    ;;
*) echo "Usage: sh termux.sh setup | setup-gravity | start | stop" >&2; exit 2 ;;
esac
