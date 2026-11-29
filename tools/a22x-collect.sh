#!/bin/sh
# A22x recovery diagnostics collector, 1.1.0-beta37 (runs ON the phone, in the recovery; started on a
# computer, it takes itself there by adb and brings the archive back).
# Reads only; writes nothing but /tmp/a22x-logs.tar.gz (RAM). Serial numbers
# and MAC addresses are masked; recovery settings, saved Wi-Fi networks and
# adb/SSH logs are never collected, so the archive can go to a public issue.
#
# From a PC:
#   adb push a22x-collect.sh /tmp/
#   adb shell sh /tmp/a22x-collect.sh        (touch the screen when asked)
#   adb pull /tmp/a22x-logs.tar.gz
#
#   or simply, on the computer:  sh a22x-collect.sh
#
# Optional argument: seconds of touch capture (default 15).
set -u
# Started on a computer (2026-11-29, a tester, #13: run there, it found no /dev/input): the phone, in the
# recovery, has /opt/a22x-recovery; anywhere else the script goes to the phone by adb and runs there.
if [ ! -d /opt/a22x-recovery ]; then
    if [ -f "$0" ] && command -v adb >/dev/null 2>&1; then
        echo "== a22x-collect: this is a computer; running on the phone through adb =="
        adb push "$0" /tmp/a22x-collect.sh >/dev/null || exit 1
        adb shell sh /tmp/a22x-collect.sh "$@" || exit 1
        adb pull /tmp/a22x-logs.tar.gz . || exit 1
        echo "== done: ./a22x-logs.tar.gz =="
        exit 0
    fi
    echo "a22x-collect runs on the phone, in Mainline Recovery. From a computer with adb:" >&2
    echo "  adb push a22x-collect.sh /tmp/ && adb shell sh /tmp/a22x-collect.sh && adb pull /tmp/a22x-logs.tar.gz" >&2
    exit 2
fi
TOUCH_SECONDS=${1:-15}
OUT=/tmp/a22x-logs.tar.gz
D=$(mktemp -d /tmp/a22x-logs.XXXXXX) || exit 1
cd "$D" || exit 1

redact() {
    sed -E \
        -e 's/((serialno|ap_serial|androidboot\.un|androidboot\.uniqueno|androidboot\.kg\.ap|androidboot\.sn|imei[0-9]*|meid|wifimacaddr|btmacaddr|ethaddr)=)[^ "]*/\1REDACTED/g' \
        -e 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'
}
get() { f=$1; shift; "$@" 2>&1 | redact > "$f"; }

echo "== a22x-collect: reading logs =="
get dmesg.txt dmesg
get proc-cmdline.txt cat /proc/cmdline
get proc-version.txt cat /proc/version
get uptime.txt cat /proc/uptime
get dt-bootargs.txt cat /proc/device-tree/chosen/bootargs
get lk-videolfb.txt sh -c '
    cd /proc/device-tree/chosen || exit 0
    echo "lcmname=$(cat atag,videolfb-lcmname 2>/dev/null)"
    for f in atag,videolfb-*; do
        [ "$f" = atag,videolfb-lcmname ] && continue
        printf "%s=" "$f"; hexdump -v -e "1/1 \"%02x\"" "$f"; echo
    done
    for n in framebuffer@*; do
        [ -d "$n" ] || continue
        printf "%s reg=" "$n"; hexdump -v -e "1/1 \"%02x\"" "$n/reg"; echo
        printf "%s status=" "$n"; cat "$n/status" 2>/dev/null || echo okay; echo
    done'
get input-devices.txt cat /proc/bus/input/devices
get input-names.txt sh -c 'for n in /sys/class/input/event*/device/name; do echo "$n: $(cat "$n")"; done'
get spi-devices.txt sh -c '
    for d in /sys/bus/spi/devices/*; do
        drv=$(readlink "$d/driver" 2>/dev/null); drv=${drv##*/}
        echo "$d driver=${drv:-none} modalias=$(cat "$d/modalias" 2>/dev/null)"
    done'
get drm.txt sh -c 'ls -l /sys/class/drm/ /dev/fb* /dev/dri 2>&1; cat /proc/fb 2>&1'
get firmware.txt sh -c 'ls -l /lib/firmware; sha256sum /lib/firmware/*.bin'
get build.json cat /etc/a22x-recovery/build.json
get bcb.json python3 /opt/a22x-recovery/bcb.py --device read
# 1.1.0-beta3: why a normal start is refused, what the small partitions hold, how userdata is seen.
get boot-check.json python3 /opt/a22x-recovery/install.py --mode device boot-check
get partitions.json python3 -c 'import json, sys; sys.path.insert(0, "/opt/a22x-recovery"); import management; print(json.dumps(management.partition_summary(), indent=1))'
get userdata.json python3 -c '
import json, sys
sys.path.insert(0, "/opt/a22x-recovery")
import filesystem
keep = ("id", "fs_type", "mounted", "read_only", "mountable", "fscrypt_feature", "fresh_android_data",
        "unencrypted_android_data", "fscrypt_unused", "write_supported", "read_only_reason_code", "decrypt_state",
        "reason_code", "size_bytes")
for v in filesystem.DeviceContext().inventory()["volumes"]:
    print(json.dumps({k: v.get(k) for k in keep}))'
get display-panel.txt sh -c 'tr " " "\n" < /proc/cmdline | grep -iE "lcm|panel|vdo|cphy|dphy"; dmesg | grep -iE "a22x-display|panel|nt36|hx83|ili7807|ft8722|tianma|novatek|himax|jdi" | head -40'
# Native display state: which panel driver runs, its modes, brightness and power.
get display-native.txt sh -c '
    n=/proc/device-tree/display-ml/dsi-ml@14013000/panel@0
    printf "panel compatible: "; tr "\0" " " < "$n/compatible" 2>/dev/null; echo
    printf "dsi status: "; cat /proc/device-tree/display-ml/dsi-ml@14013000/status 2>/dev/null || echo okay; echo
    printf "framebuffer status: "; cat /proc/device-tree/chosen/framebuffer@7c9b0000/status 2>/dev/null; echo
    for p in /sys/module/mtk_a22x_display_select/parameters/* \
             /sys/module/panel_novatek_nt36672c_a22x/parameters/* \
             /sys/module/panel_himax_hx83112f/parameters/* \
             /sys/module/nt36xxx/parameters/*; do
        [ -f "$p" ] && echo "$p=$(cat "$p")"
    done
    for c in /sys/class/drm/card*-*; do
        [ -d "$c" ] || continue
        echo "$c status=$(cat "$c/status" 2>/dev/null) enabled=$(cat "$c/enabled" 2>/dev/null) dpms=$(cat "$c/dpms" 2>/dev/null)"
        sed "s/^/    mode /" "$c/modes" 2>/dev/null
    done
    for b in /sys/class/backlight/*; do
        [ -d "$b" ] || continue
        drv=$(readlink "$b/device/driver" 2>/dev/null)
        echo "$b driver=${drv##*/} type=$(cat "$b/type") max=$(cat "$b/max_brightness") brightness=$(cat "$b/brightness") actual=$(cat "$b/actual_brightness") bl_power=$(cat "$b/bl_power")"
    done
    for d in /sys/bus/mipi-dsi/devices/*; do
        [ -e "$d" ] || continue
        drv=$(readlink "$d/driver" 2>/dev/null)
        echo "$d driver=${drv##*/}"
    done
    dmesg | grep -iE "mediatek-drm|mtk-dsi|dsi|drm|nt36672c|nt36xxx|panel|fbcon" | tail -60'
get ps.txt ps
get mounts.txt cat /proc/mounts
get meminfo.txt cat /proc/meminfo
get interrupts-before.txt cat /proc/interrupts
# Allowlist: recovery state that explains touch, display and reboot behaviour.
# Never settings.json (password hash), wifi-*.json (networks, keys) or adbd/ssh logs.
mkdir run
for n in boot.json bcb.json restart-intent.json handoff.json flash-resume.json \
         filesystems.json clock.json display.log display-backlight.json display-service.json \
         diagnostics.log maintenance.log cache-check.log android-last.json android-last-kmsg.txt \
         power-bcb.json power-install.json power-systems.json power-volumes.json power-storage.json \
         ui.log ui.stdout ui.log.1 ui.log.2 ui.stdout.1 ui.stdout.2; do
    f=/run/a22x-recovery/$n
    [ -f "$f" ] && redact < "$f" > "run/$n"
done

echo "== touch the screen now for $TOUCH_SECONDS s: tap, drag, corners, two fingers =="
python3 - "$TOUCH_SECONDS" > touch-events.txt 2>&1 <<'PY'
import fcntl, os, select, struct, sys, time
NAMES = {'sec_touchscreen', 'himax-touchscreen', 'novatek-touchscreen', 'fts_ts',
         'ILITEK_TDDI_7807S', 'mtk-tpd'}
ABS = {0x00: 'X', 0x01: 'Y', 0x2f: 'SLOT', 0x30: 'MAJOR', 0x35: 'MT_X', 0x36: 'MT_Y',
       0x37: 'TOOL', 0x39: 'TRACKING_ID', 0x3a: 'PRESSURE'}
EVENT = struct.Struct('qqHHi')  # aarch64 struct input_event
def eviocgname(length):
    return (2 << 30) | (length << 16) | (ord('E') << 8) | 0x06
duration = float(sys.argv[1])
fds = {}
for entry in sorted(os.listdir('/dev/input')):
    if not entry.startswith('event'):
        continue
    path = '/dev/input/' + entry
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
    except OSError as e:
        print(path, 'open failed:', e)
        continue
    buf = bytearray(256)
    try:
        fcntl.ioctl(fd, eviocgname(len(buf)), buf)
        name = bytes(buf).split(b'\0')[0].decode(errors='replace')
    except OSError:
        name = '?'
    print('%s: %s' % (path, name))
    if name in NAMES:
        fds[fd] = path
    else:
        os.close(fd)
if not fds:
    print('RESULT: no touchscreen input device')
    sys.exit(0)
start, lines, counts, contacts = time.monotonic(), 0, {}, 0
while time.monotonic() - start < duration:
    ready, _, _ = select.select(list(fds), [], [], 0.5)
    for fd in ready:
        data = os.read(fd, EVENT.size * 64)
        for off in range(0, len(data) - EVENT.size + 1, EVENT.size):
            sec, usec, typ, code, value = EVENT.unpack_from(data, off)
            counts[typ] = counts.get(typ, 0) + 1
            if typ == 3 and code == 0x39 and value >= 0:
                contacts += 1
            if lines < 3000 and typ in (1, 3):
                label = ABS.get(code, hex(code)) if typ == 3 else 'KEY_' + hex(code)
                print('%.3f %s %s=%d' % (time.monotonic() - start, fds[fd], label, value))
                lines += 1
print('RESULT: %d new contacts, event counts by type %s' % (contacts, counts))
PY
tail -1 touch-events.txt
get interrupts-after.txt cat /proc/interrupts
get dmesg-after.txt dmesg

cd /tmp || exit 1
tar czf "$OUT" -C "$D" . && rm -rf "$D" || exit 1
echo "== done: $(ls -l "$OUT" | awk '{print $5}') bytes -> adb pull $OUT =="
