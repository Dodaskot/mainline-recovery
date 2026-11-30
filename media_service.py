#!/usr/bin/python3
# SPDX-License-Identifier: MIT
"""The recovery's media and Bluetooth service (2026-11-22, the owner: a player for local music and video,
and Bluetooth: headphones, keyboards and mice).

What it runs comes from two layers web_cache.py downloads and checks: the browser's engine (Alpine's
FFmpeg, ALSA, D-Bus and GLib libraries are already there) and the media layer (media_packages.json:
BlueZ, the D-Bus daemon, BlueALSA, libswscale). They are joined read-only under a small RAM layer at
ROOT, and the daemons run in it with chroot: dbus-daemon, bluetoothd, bluealsa (sound to Bluetooth
headphones) and a22x-media (the player, /opt/a22x-recovery/a22x-media). Nothing of a card is mounted
there: the interface opens a file to play and hands its descriptor to the player.

Bluetooth's kernel part is the image's own modules (bt-modules/RELEASE-BUILD: bluetooth, rfcomm, hidp
and btmtk_stp, the HCI driver of the MT6833's combo chip behind its WMT/STP stack); its public address
is read from nvdata (APCFG/APRDEB/BT_Addr) without mounting it.

Backups, restores and flashing come first: the player decodes at nice 10 and idle I/O priority, the
daemons at nice 5.

The interface speaks to it on SOCKET, one JSON object a line:
  {"op":"status"} {"op":"bt-power","on":true} {"op":"bt-scan","on":true}
  {"op":"bt-pair"|"bt-connect"|"bt-disconnect"|"bt-remove","address":"AA:..."}
  {"op":"bt-answer","accept":true}            the answer to a pairing question
  {"op":"retry"}                              start again what could not start (no internet yet)
and is told {"event":"state",...} whenever something changes, {"event":"pairing",...} when a device asks.

    media_service.py serve
"""
import contextlib
import ctypes
import fcntl
import json
import os
from pathlib import Path
import re
import select
import signal
import socket
import struct
import subprocess
import sys
import time
import urllib.error

import dbus_min
import sound
import web_cache

HERE = Path(__file__).resolve().parent
RUN = Path('/run/a22x-recovery/media')
ROOT = RUN / 'root'
SOCKET = Path('/run/a22x-recovery/media.sock')
PID_FILE = Path('/run/a22x-recovery/media.pid')
PLAYER_SOCKET = RUN / 'run/a22x-media.sock'
MANIFEST = HERE / 'media_packages.json'
FULL_MANIFEST = HERE / 'media_full_packages.json'
PLAYER = HERE / 'a22x-media'
MODULES = HERE / 'bt-modules'
ASOUNDRC = Path('/run/a22x-recovery/sound/asoundrc')
# BlueALSA's own policy lets root and the group audio use it; the browser's user (nobody) plays to the
# headphones through BlueALSA's ALSA plugin, so it may call BlueALSA, and nothing else that root's is.
BROWSER_SOUND_POLICY = """<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-BUS Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <policy user="nobody">
    <allow send_destination="org.bluealsa"/>
  </policy>
</busconfig>
"""
BLUEZ = 'org.bluez'
BLUEALSA = 'org.bluealsa'
BLUEALSA_PCM = 'org.bluealsa.PCM1'
# org.bluealsa.PCM1's Volume, full and unmuted: 127 a channel, its top bit (128) the mute; bluez-alsa 4 has it as
# one uint16 (left in the high byte), later ones as a byte a channel
FULL_LEVEL = 127
INSMOD = ['/bin/busybox', 'insmod']
AGENT = '/a22x/agent'
KINDS = {'audio-headphones': 'audio', 'audio-headset': 'audio', 'audio-card': 'audio', 'audio-speakers': 'audio',
         'input-keyboard': 'keyboard', 'input-mouse': 'mouse', 'input-tablet': 'mouse', 'input-gaming': 'other',
         'phone': 'phone', 'computer': 'other'}
# Profiles of a device that says no Icon (2026-11-22, live: Sennheiser MOMENTUM 4 gives BlueZ neither Icon
# nor Class, only its UUIDs; as "other" it was neither taken for the sound nor listed as an output).
AUDIO_UUIDS = frozenset(('0000110b-0000-1000-8000-00805f9b34fb',   # Audio Sink (A2DP)
                         '00001108-0000-1000-8000-00805f9b34fb',   # Headset (HSP)
                         '0000111e-0000-1000-8000-00805f9b34fb'))  # Handsfree (HFP)
HID_UUIDS = frozenset(('00001124-0000-1000-8000-00805f9b34fb',     # HID (BR/EDR)
                       '00001812-0000-1000-8000-00805f9b34fb'))    # HID over GATT (LE)


# LE on the 1M PHY only (2026-11-22, live: a Logitech POP Icon Keys keyboard failed three times at
# its connection, HCI LE_ExtCreateConnection initiating on 1M, 2M and Coded, the link up and torn down
# 0.3 s later with 0x3e "connection failed to be established"; restricted to 1M it paired at the first
# attempt, in the same place). The kernel offers every PHY again at each power on, so this follows it.
MGMT_GET_PHY, MGMT_SET_PHY = 0x0044, 0x0045
PHY_LE_1M = (1 << 9) | (1 << 10)
PHY_LE_OTHER = (1 << 11) | (1 << 12) | (1 << 13) | (1 << 14)   # 2M and Coded, TX and RX


def le_phy_selection(selected, configurable):
    """The PHYs to select for LE on 1M only, or None when that is the selection already."""
    want = (selected & ~(PHY_LE_OTHER & configurable)) | (PHY_LE_1M & configurable)
    return None if want == selected else want


def limit_le_phy(index=0):
    """Through the kernel's management socket (as btmgmt phy). Returns what was done, for the log."""
    s = socket.socket(31, socket.SOCK_RAW | socket.SOCK_CLOEXEC, 1)   # AF_BLUETOOTH, BTPROTO_HCI
    try:
        address = struct.pack('<HHH', 31, 0xFFFF, 3)                    # HCI_DEV_NONE, HCI_CHANNEL_CONTROL
        if libc.bind(s.fileno(), ctypes.c_char_p(address), len(address)) != 0:
            return 'bind failed: errno %d' % ctypes.get_errno()
        s.settimeout(2.0)

        def mgmt(op, params=b''):
            s.send(struct.pack('<HHH', op, index, len(params)) + params)
            end = time.monotonic() + 3
            while time.monotonic() < end:
                data = s.recv(512)
                event, _, length = struct.unpack_from('<HHH', data)
                if event in (1, 2) and len(data) >= 9 and struct.unpack_from('<H', data, 6)[0] == op:
                    return data[8], data[9:6 + length]
            raise TimeoutError(hex(op))

        status, data = mgmt(MGMT_GET_PHY)
        if status or len(data) < 12:
            return 'phy configuration not read (status %d)' % status
        _, configurable, selected = struct.unpack_from('<III', data)
        want = le_phy_selection(selected, configurable)
        if want is None:
            return ''
        status, _ = mgmt(MGMT_SET_PHY, struct.pack('<I', want))
        return 'LE on 1M only (%#06x -> %#06x, status %d)' % (selected, want, status)
    except (OSError, TimeoutError) as error:
        return 'phy configuration: %s' % error
    finally:
        s.close()


def a2dp_playback(properties, address):
    """Whether a BlueALSA PCM (its properties) is the A2DP playback to the device ADDRESS: its Device is BlueZ's
    path of the device, its Transport A2DP's (the phone is the source), its Mode "sink" (it is played into)."""
    device = str(properties.get('Device', ''))
    return (bool(address) and device.endswith('/dev_' + address.upper().replace(':', '_'))
            and str(properties.get('Transport', '')).startswith('A2DP') and properties.get('Mode') == 'sink')


BLUEALSA_PATH = '/org/bluealsa'


def bluealsa_pcms(bus):
    """BlueALSA's PCMs, {path: properties}: bluez-alsa 4 lists them through D-Bus's ObjectManager at /org/bluealsa
    (its bluealsa-dbus.c; 3's Manager1.GetPCMs is gone and / has no ObjectManager: 4.3.1 on the phone answered both
    with UnknownMethod, #19, 2026-11-29)."""
    objects = bus.call(BLUEALSA, BLUEALSA_PATH, 'org.freedesktop.DBus.ObjectManager', 'GetManagedObjects')[0]
    return {path: interfaces[BLUEALSA_PCM] for path, interfaces in objects.items() if BLUEALSA_PCM in interfaces}


def full_volume_value(volume):
    """BlueALSA's volume as it has it (one uint16 or a byte a channel), full and unmuted: the value to set and
    its signature; None when it is already so, or of a kind not known."""
    if isinstance(volume, bool):
        return None
    if isinstance(volume, int):
        full = FULL_LEVEL << 8 | FULL_LEVEL
        return None if volume == full else ('q', full)
    if isinstance(volume, (bytes, bytearray, list, tuple)) and len(volume):
        full = bytes([FULL_LEVEL] * len(volume))
        return None if bytes(volume) == full else ('ay', full)
    return None


def device_kind(properties):
    """What a device is: its Icon when it names one, else what its profiles say."""
    kind = KINDS.get(properties.get('Icon', ''))
    if kind:
        return kind
    uuids = {str(u).lower() for u in properties.get('UUIDs') or ()}
    if uuids & AUDIO_UUIDS:
        return 'audio'
    if uuids & HID_UUIDS:
        return 'keyboard'
    return 'other'


libc = ctypes.CDLL(None, use_errno=True)


def log(*args):
    print('[media-service]', *args, file=sys.stderr, flush=True)


# What the interface shows when the start failed (2026-11-27, issue 18: it showed "Browser component did
# not contain a required file", or "<urlopen error [Errno -3] Try again>" without Wi-Fi). Fixed sentences,
# which the interface translates; the error itself goes to the log.
REASON_OFFLINE = 'The player and Bluetooth download their parts once after each restart: connect to Wi-Fi'
REASON_PREPARE = 'The parts of the player and Bluetooth could not be prepared. Export diagnostics and report it'
REASON_MEMORY = 'Not enough free memory for the player and Bluetooth'
RETRY_GAP = 10.0


def reason_of(error):
    if isinstance(error, urllib.error.HTTPError):
        return REASON_PREPARE
    if isinstance(error, (urllib.error.URLError, TimeoutError, ConnectionError, socket.gaierror)):
        return REASON_OFFLINE
    text = str(error)
    if text.startswith('Insufficient free RAM'):
        return REASON_MEMORY
    if text.startswith(('Browser component', 'Browser index', 'Unexpected browser', 'Browser cache')):
        return REASON_PREPARE
    return text or type(error).__name__


def mount(*args):
    subprocess.run(['/bin/mount', *map(str, args)], check=True)


def mounted(path):
    return any(line.split()[4] == str(path) for line in Path('/proc/self/mountinfo').read_text().splitlines())


# --- the runtime ------------------------------------------------------------------------------------------
def engine_preparing():
    """The engine's background preparation (web_cache.prefetch, after Wi-Fi joins) holds the cache lock."""
    try:
        with (web_cache.CACHE.parent / 'web-cache.lock').open('a+b') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            fcntl.flock(lock, fcntl.LOCK_UN)
            return False
    except BlockingIOError:
        return True
    except OSError:
        return False


def layers():
    """The trees the player and Bluetooth run in: over the browser's engine when it is in RAM already
    (a small layer of 19 MB), otherwise a layer of their own (about 108 MB) instead of a whole Chromium
    (about 460 MB) only for FFmpeg and ALSA (2026-11-22, measured on the phone). The engine comes into
    RAM by itself after Wi-Fi joins; while that is under way it is waited for: started a minute after
    the restart, Bluetooth had taken its own layer and both stayed in RAM."""
    engine = web_cache.cached(web_cache.MANIFEST)
    if not engine and FULL_MANIFEST.is_file() and engine_preparing():
        web_cache.notify('Waiting for the web engine...')
        engine = web_cache.ensure()
    if engine or not FULL_MANIFEST.is_file():
        engine = engine or web_cache.ensure()
        return [web_cache.ensure(manifest=MANIFEST, label='Player and Bluetooth'), engine]
    return [web_cache.ensure(manifest=FULL_MANIFEST, label='Player and Bluetooth', over=())]


def share_alsa_plugin():
    """BlueALSA's ALSA plugin, copied where a browser started before this service finds it (2026-11-29, a tester and the
    owner, #19: the browser opened before Bluetooth played to the speaker, its sandbox made without the plugin and the
    bus). web_launch binds RUN/run/alsa and RUN/run/dbus into every browser at its start, empty or not."""
    source = ROOT / 'usr/lib/alsa-lib/libasound_module_pcm_bluealsa.so'
    folder = RUN / 'run/alsa'
    folder.mkdir(mode=0o755, parents=True, exist_ok=True)
    folder.chmod(0o755)
    if not source.is_file():
        return False
    target = folder / source.name
    temporary = folder / (source.name + '.new')
    temporary.write_bytes(source.read_bytes())
    temporary.chmod(0o644)
    temporary.replace(target)
    return True


def prepare_root():
    """ROOT: the engine and the media layer under a RAM layer, with the system's /proc, /sys and /dev."""
    if mounted(ROOT):
        return
    lower = ':'.join(str(layer) for layer in layers())
    for d in (RUN, ROOT, RUN / 'upper', RUN / 'work', RUN / 'run'):
        d.mkdir(mode=0o700, parents=True, exist_ok=True)
    if not mounted(RUN):
        mount('-t', 'tmpfs', '-o', 'size=48m,mode=0700', 'tmpfs', RUN)
        for d in (ROOT, RUN / 'upper', RUN / 'work', RUN / 'run'):
            d.mkdir(mode=0o700, parents=True, exist_ok=True)
    mount('-t', 'overlay', '-o', f'lowerdir={lower},upperdir={RUN}/upper,workdir={RUN}/work', 'overlay', ROOT)
    for name in ('proc', 'sys', 'dev', 'run', 'tmp', 'etc', 'var/lib/bluetooth', 'opt'):
        (ROOT / name).mkdir(parents=True, exist_ok=True)
    mount('-t', 'proc', 'proc', ROOT / 'proc')
    mount('--rbind', '/sys', ROOT / 'sys')
    mount('--rbind', '/dev', ROOT / 'dev')
    mount('--bind', RUN / 'run', ROOT / 'run')
    (RUN / 'run/dbus').mkdir(exist_ok=True)
    # The browser (nobody, web_launch) reaches the bus for its sound to Bluetooth (2026-11-22): the
    # folder opens to it, and the bus lets it speak to BlueALSA only (BROWSER_SOUND_POLICY).
    (RUN / 'run/dbus').chmod(0o755)
    (ROOT / 'etc/passwd').write_text('root:x:0:0:root:/root:/bin/sh\nmessagebus:x:100:101:messagebus:/run/dbus:/sbin/nologin\n'
                                     'nobody:x:65534:65534:nobody:/:/sbin/nologin\n')
    (ROOT / 'etc/group').write_text('root:x:0:\nmessagebus:x:101:\naudio:x:18:\nbluetooth:x:102:\nnobody:x:65534:\n')
    (ROOT / 'etc/dbus-1').mkdir(exist_ok=True)
    (ROOT / 'etc/dbus-1/system-local.conf').write_text(BROWSER_SOUND_POLICY)
    (ROOT / 'etc/bluetooth').mkdir(exist_ok=True)
    # The recovery's name for others; pairing keys stay in RAM until the recovery restarts.
    (ROOT / 'etc/bluetooth/main.conf').write_text('[General]\nName = Mainline Recovery\nClass = 0x5a020c\n'
                                                  'JustWorksRepairing = always\n[Policy]\nAutoEnable=true\n')
    # The player's own copy: the phone's chain for the jack's state now, without the browser's switch.
    try:
        alsa = sound.asoundrc(sound.state().get('output', 'speaker'))
    except (OSError, ValueError):
        alsa = 'pcm.!default { type hw card 0 }\n'
    (ROOT / 'etc/a22x-alsa.conf').write_text(alsa)
    if PLAYER.is_file():
        (ROOT / 'opt/a22x-media').write_bytes(PLAYER.read_bytes())
        (ROOT / 'opt/a22x-media').chmod(0o755)


def module_folder():
    release = os.uname().release
    build = re.match(r'#(\d+)', os.uname().version)
    folder = MODULES / f"{release}-{build.group(1) if build else ''}"
    return folder if folder.is_dir() else None


def bdaddr():
    """The phone's public Bluetooth address from nvdata, as the stock system takes it."""
    try:
        data = subprocess.run(['/usr/sbin/debugfs', '-R', 'cat /APCFG/APRDEB/BT_Addr', '/dev/block/by-name/nvdata'],
                              capture_output=True, timeout=20).stdout[:6]
    except (OSError, subprocess.SubprocessError):
        return None
    if len(data) != 6 or data[0] & 1 or data in (bytes(6), b'\xff' * 6):
        return None
    return ':'.join('%02X' % b for b in data)


def load_modules():
    """Bluetooth's kernel modules. Returns a reason when Bluetooth cannot come up."""
    if Path('/sys/class/bluetooth/hci0').exists():
        return None
    folder = module_folder()
    if folder is None:
        return 'This recovery has no Bluetooth modules for its kernel'
    if not Path('/sys/module/wmt_drv').exists():
        return 'Bluetooth needs the Wi-Fi chip, which did not start'
    loaded = Path('/proc/modules').read_text()
    # The recovery's insmod is busybox's, in /bin (2026-11-22, on the phone: /sbin/insmod is not there).
    for name in ('bluetooth', 'rfcomm', 'hidp'):
        if f'{name} ' not in loaded:
            done = subprocess.run(INSMOD + [str(folder / f'{name}.ko')], capture_output=True, timeout=30)
            if done.returncode:
                log('insmod', name, done.stderr.decode(errors='replace').strip()[:200])
    address = bdaddr()
    args = INSMOD + [str(folder / 'btmtk_stp.ko')] + ([f'bdaddr={address}'] if address else [])
    if 'btmtk_stp ' not in loaded:
        done = subprocess.run(args, capture_output=True, timeout=30)
        if done.returncode:
            log('insmod btmtk_stp', done.stderr.decode(errors='replace').strip()[:200])
    for _ in range(30):
        if Path('/sys/class/bluetooth/hci0').exists():
            return None if address else 'The phone\'s Bluetooth address could not be read'
        time.sleep(0.1)
    return 'The Bluetooth chip did not start'


def lowered(nice, idle_io):
    def setup():
        os.setsid()
        os.nice(nice)
        if idle_io:
            libc.syscall(30, 1, 0, 3 << 13)   # ioprio_set(IOPRIO_WHO_PROCESS, self, IOPRIO_CLASS_IDLE)
        os.chroot(ROOT)
        os.chdir('/')
    return setup


def start(argv, nice=5, idle_io=False, env=None):
    log('start', argv[0])
    return subprocess.Popen(argv, preexec_fn=lowered(nice, idle_io), stdin=subprocess.DEVNULL,
                            stdout=subprocess.DEVNULL, stderr=open(RUN / (Path(argv[0]).name + '.log'), 'ab'),
                            env=env or {'PATH': '/usr/bin:/usr/sbin:/bin:/sbin'})


# The codecs: LDAC, AAC and SBC, the headphones choosing (2026-11-30, a tester, #19: «lower than usual volume could be
# due to SBC; I use them with LDAC normally»). beta45 took AAC off after a log showed AAC and silence; beta46's log
# showed SBC and silence too, and the cause was the headphones' own volume, which BlueALSA never sent (fixed in beta46:
# native volume, sent full). LDAC is not on BlueALSA's default list (bluealsa(8)): --codec=LDAC puts it on; the image's
# BlueALSA has libldac and fdk-aac; AAC is named too, so the list does not depend on BlueALSA's defaults. SBC stays on:
# every A2DP device takes it.
# Music only, A2DP: with SBC the stream played and the earbuds stayed silent while they had their call profile (HFP)
# open beside it (#19, beta45's log); the recovery has no use for call audio.
# --loglevel=info: its log tells each stream it opened (#19).
# --keep-alive=5: the A2DP transport stays open 5 s after its last program closed the PCM (2026-11-30, a tester, #19,
# beta51's log: the Player let the earbuds go and the browser's sound moved to them at once; BlueALSA took it in real
# time, 71680 frames in 1.5 s, and nothing was heard until the earbuds were chosen again, seconds later. Closed with
# the player's PCM, the transport was suspended and started again in the same moment.) A hand-over between the Player
# and the browser keeps it running.
BLUEALSA_ARGV = ['/usr/bin/bluealsa', '--loglevel=info', '--codec=AAC', '--codec=LDAC', '--keep-alive=5', '-p', 'a2dp-source']
BLUEALSA_OPTIONAL = ('--codec=', '--keep-alive=')   # left out by a BlueALSA that refuses them


def start_bluealsa(wait=0.5):
    """BlueALSA with LDAC as well; with its own codecs when it refuses the option (one built without LDAC would not
    know the name, and Bluetooth sound would be gone)."""
    process = start(BLUEALSA_ARGV)
    deadline = time.monotonic() + wait
    while process.poll() is None and time.monotonic() < deadline:
        time.sleep(0.05)
    if process.poll() is None:
        return process
    log('bluealsa refused its options (exit %s): started with its own codecs, no keep-alive' % process.returncode)
    return start([arg for arg in BLUEALSA_ARGV if not arg.startswith(BLUEALSA_OPTIONAL)])


def stream_kind(path):
    """What a BlueALSA PCM carries, from its path, for the logs: never the device's address in it."""
    tail = str(path).rsplit('/', 2)[-2:]
    transport = tail[0] if len(tail) == 2 else ''
    return 'A2DP' if transport.startswith('a2dp') else ('call audio' if transport.startswith(('sco', 'hfp', 'hsp')) else 'stream')


# --- Bluetooth -------------------------------------------------------------------------------------------
class Bluetooth:
    def __init__(self, service):
        self.service = service
        self.bus = None
        self.devices = {}         # path -> properties
        self.batteries = {}       # path -> percent
        self.adapter = {}
        self.pending = {}         # serial -> (what, address)
        self.refused = {}         # address -> (when to tell, the message): a connection refused, told if still not connected then
        self.question = None      # (call message, kind) waiting for the owner's answer

    def connect(self):
        sock = RUN / 'run/dbus/system_bus_socket'
        for _ in range(50):
            if sock.exists():
                break
            time.sleep(0.1)
        self.bus = dbus_min.Bus(str(sock))
        self.bus.handlers[AGENT] = self.agent_call
        self.bus.match("type='signal',sender='org.bluez'")
        self.bus.match("type='signal',sender='org.bluealsa',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesAdded'")
        # when a stream starts and stops playing, for the logs (#19)
        self.bus.match("type='signal',sender='org.bluealsa',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'")
        for _ in range(50):
            try:
                objects = self.bus.call(BLUEZ, '/', 'org.freedesktop.DBus.ObjectManager', 'GetManagedObjects')[0]
                break
            except dbus_min.DBusError:
                time.sleep(0.1)
        else:
            raise RuntimeError('BlueZ did not start')
        for path, interfaces in objects.items():
            self.added(path, interfaces)
        if self.adapter.get('Powered'):
            self.powered()
        self.bus.call(BLUEZ, '/org/bluez', 'org.bluez.AgentManager1', 'RegisterAgent', 'os', (AGENT, 'KeyboardDisplay'))
        self.bus.call(BLUEZ, '/org/bluez', 'org.bluez.AgentManager1', 'RequestDefaultAgent', 'o', (AGENT,))
        try:
            self.bus.set(BLUEZ, '/org/bluez/hci0', 'org.bluez.Adapter1', 'Pairable', 'b', True)
        except dbus_min.DBusError:
            pass

    def powered(self):
        done = limit_le_phy()
        if done:
            log('bluetooth', done)

    def added(self, path, interfaces):
        if 'org.bluez.Adapter1' in interfaces:
            self.adapter.update(interfaces['org.bluez.Adapter1'])
        if 'org.bluez.Device1' in interfaces:
            self.devices.setdefault(path, {}).update(interfaces['org.bluez.Device1'])
        if 'org.bluez.Battery1' in interfaces:
            self.batteries[path] = interfaces['org.bluez.Battery1'].get('Percentage', -1)

    def full_volume(self, address, pcms=None):
        """BlueALSA's own volume of the A2DP playback to ADDRESS, full and unmuted: the recovery's volume before
        it (sound.py, its softvol) is the one the keys and the sliders change. Headphones with AVRCP's absolute
        volume take BlueALSA's for theirs, and kept the level they came with, down to silence (a tester's
        earbuds, #19, 2026-11-29: the browser played to them, BlueALSA had them, nothing was heard)."""
        if not address:
            return 0
        if pcms is None:
            try:
                pcms = bluealsa_pcms(self.bus)
            except dbus_min.DBusError as error:
                log('bluealsa: its PCMs could not be read:', error.name)
                return 0
        done = found = switched = 0
        for path, properties in pcms.items():
            if not a2dp_playback(properties, address):
                continue
            found += 1
            # what plays to them, for the logs: no name, no address (#19, 2026-11-29: the volume was full, and the
            # earbuds still silent)
            volume = properties.get('Volume')
            log('bluealsa: A2DP to the headphones:', f"codec {properties.get('Codec', '?')},",
                f"volume {volume:#06x}," if isinstance(volume, int) and not isinstance(volume, bool) else f'volume {volume!r},',
                f"soft volume {'yes' if properties.get('SoftVolume') else 'no'},",
                f"rate {properties.get('Rate', properties.get('Sampling', '?'))},", f"running {'yes' if properties.get('Running') else 'no'}")
            # Native volume (#19, beta45's log: SBC, the stream running at full volume, the earbuds silent): with its soft
            # volume, BlueALSA scales the samples and never tells the headphones a volume (bluealsa(8)), so theirs stays
            # wherever it was, silence for the tester's earbuds. Native, the volume goes to them over AVRCP; the
            # recovery's own volume before BlueALSA (sound.py's softvol) stays the one that changes.
            native = False
            if properties.get('SoftVolume'):
                try:
                    self.bus.set(BLUEALSA, path, BLUEALSA_PCM, 'SoftVolume', 'b', False)
                    native = True
                except dbus_min.DBusError as error:
                    log('bluealsa soft volume:', error.name)
            value = full_volume_value(properties.get('Volume'))
            if native and value is None:
                # already full for BlueALSA, never sent: written again, now it goes to the headphones
                volume = properties.get('Volume')
                value = ('ay', bytes([FULL_LEVEL] * len(volume))) if isinstance(volume, (bytes, bytearray, list, tuple)) and len(volume) \
                    else ('q', FULL_LEVEL << 8 | FULL_LEVEL)
            if value:
                try:
                    self.bus.set(BLUEALSA, path, BLUEALSA_PCM, 'Volume', value[0], value[1])
                    done += 1
                except dbus_min.DBusError as error:
                    log('bluealsa volume:', error.name)
            if native:
                switched += 1
        if switched:
            log('bluealsa: the headphones\' own volume native (AVRCP), set full')
        elif done:
            log('bluealsa: the headphones\' own volume set full')
        elif found:
            log('bluealsa: the headphones\' own volume already full')
        return done

    def signal(self, message):
        member, path = message.fields.get('member'), message.fields.get('path', '')
        if member == 'InterfacesAdded' and len(message.body) >= 2 and BLUEALSA_PCM in message.body[1]:
            # BlueALSA's PCM of a device just connected: the one chosen for the sound gets its full volume
            try:
                address = sound.state().get('bluetooth')
            except (OSError, ValueError):
                address = None
            if address:
                self.full_volume(address, {message.body[0]: message.body[1][BLUEALSA_PCM]})
            return
        if member == 'InterfacesAdded':
            self.added(message.body[0], message.body[1])
        elif member == 'InterfacesRemoved':
            if 'org.bluez.Device1' in message.body[1]:
                self.devices.pop(message.body[0], None)
                self.service.pairings_due = time.monotonic() + 2   # a device forgotten
            self.batteries.pop(message.body[0], None)
        elif member == 'PropertiesChanged':
            interface, changed = message.body[0], message.body[1]
            if interface == 'org.bluez.Adapter1':
                self.adapter.update(changed)
                if changed.get('Powered'):
                    self.powered()
            elif interface == 'org.bluez.Device1':
                self.devices.setdefault(path, {}).update(changed)
                # BlueZ writes the keys of a pairing as it ends; they are kept a moment later.
                if any(key in changed for key in ('Paired', 'Bonded', 'Trusted', 'Blocked')):
                    self.service.pairings_due = time.monotonic() + 2
            elif interface == 'org.bluez.Battery1' and 'Percentage' in changed:
                self.batteries[path] = changed['Percentage']
            elif interface == BLUEALSA_PCM and ('Running' in changed or 'Codec' in changed):
                # a stream to the headphones started or stopped playing (#19): its kind, codec and state only
                parts = []
                if 'Codec' in changed:
                    parts.append('codec %s' % changed['Codec'])
                if 'Running' in changed:
                    parts.append('running %s' % ('yes' if changed['Running'] else 'no'))
                log('bluealsa: %s:' % stream_kind(path), ', '.join(parts))
                # A stream to the chosen headphones starts: their own volume full again. Earbuds set their own level
                # when a stream starts (2026-11-30, a tester's beta47 log, #19: set full when they connected, at half
                # (0x4040) when the MP3 played, «a lot lower than normal»).
                if changed.get('Running'):
                    try:
                        chosen = sound.state()
                    except (OSError, ValueError):
                        chosen = {}
                    address = chosen.get('bluetooth')
                    if address:
                        self.full_volume(address)
                        # how loud the recovery itself is (sound.py's softvol before BlueALSA, the keys and Quick
                        # Settings): with the headphones full, it is what sets the level (#19: «still kinda low»)
                        log("sound: the recovery's own volume %s%%" % chosen.get('volume', '?'))
                return
        self.service.changed = True

    def state(self):
        rows = []
        for path, p in self.devices.items():
            if not p.get('Address'):
                continue
            rows.append({'address': p['Address'], 'name': p.get('Alias') or p.get('Name') or p['Address'],
                         'kind': device_kind(p), 'paired': bool(p.get('Paired')),
                         'connected': bool(p.get('Connected')), 'trusted': bool(p.get('Trusted')),
                         'battery': self.batteries.get(path, -1), 'rssi': p.get('RSSI', -999),
                         'named': bool(p.get('Name'))})
        # Connected first, then paired, then the ones heard best.
        rows.sort(key=lambda r: (not r['connected'], not r['paired'], not r['named'], -r['rssi']))
        # The state the adapter goes to while it changes (BlueZ's PowerState; 2026-11-22, the owner's video:
        # turned on, the switch went on, back off while the adapter was still powering, then on again).
        power = self.adapter.get('PowerState')
        powered = power in ('on', 'off-enabling') if power else bool(self.adapter.get('Powered'))
        return {'powered': powered, 'scanning': bool(self.adapter.get('Discovering')),
                'devices': rows[:24]}

    def path(self, address):
        for path, p in self.devices.items():
            if p.get('Address') == address:
                return path
        raise RuntimeError('This device is no longer in range')

    def call_async(self, what, address, path, interface, member, signature='', args=()):
        serial = self.bus.send(dbus_min.METHOD_CALL, {'path': path, 'interface': interface, 'member': member,
                                                      'destination': BLUEZ}, signature, args)
        self.pending[serial] = (what, address)

    def command(self, op, request):
        adapter = '/org/bluez/hci0'
        if op == 'bt-power':
            self.bus.set(BLUEZ, adapter, 'org.bluez.Adapter1', 'Powered', 'b', bool(request.get('on')))
        elif op == 'bt-scan':
            if request.get('on'):
                try:
                    self.bus.call(BLUEZ, adapter, 'org.bluez.Adapter1', 'SetDiscoveryFilter', 'a{sv}',
                                  ({'Transport': dbus_min.Variant('s', 'auto')},))
                except dbus_min.DBusError:
                    pass
                self.call_async('scan', '', adapter, 'org.bluez.Adapter1', 'StartDiscovery')
            else:
                self.call_async('scan-stop', '', adapter, 'org.bluez.Adapter1', 'StopDiscovery')
        elif op in ('bt-pair', 'bt-connect', 'bt-disconnect'):
            address = request['address']
            path = self.path(address)
            member = {'bt-pair': 'Pair', 'bt-connect': 'Connect', 'bt-disconnect': 'Disconnect'}[op]
            if op == 'bt-pair' and self.devices[path].get('Paired'):
                member, op = 'Connect', 'bt-connect'
            self.call_async(op[3:], address, path, 'org.bluez.Device1', member)
        elif op == 'bt-remove':
            self.bus.call(BLUEZ, adapter, 'org.bluez.Adapter1', 'RemoveDevice', 'o', (self.path(request['address']),))
        elif op == 'bt-answer' and self.question:
            call, kind = self.question
            self.question = None
            if request.get('accept'):
                self.bus.reply(call)
            else:
                self.bus.error(call, 'org.bluez.Error.Rejected')

    def finished(self, message):
        what, address = self.pending.pop(message.fields.get('reply'), (None, None))
        if what is None:
            return
        if what == 'pair':
            # The pairing has ended, done or not: its number is no longer asked for (2026-11-22, the owner:
            # the keyboard's number stayed on the screen, "Waiting...", after the keyboard was paired).
            self.question = None
            self.service.tell({'event': 'pairing', 'kind': 'none'})
        if message.kind == dbus_min.ERROR:
            name = message.fields.get('error', '')
            text = {'org.bluez.Error.AuthenticationFailed': 'The device refused the pairing',
                    'org.bluez.Error.AuthenticationCanceled': 'The pairing was cancelled',
                    'org.bluez.Error.ConnectionAttemptFailed': 'The device did not answer',
                    'org.bluez.Error.InProgress': None, 'org.bluez.Error.AlreadyExists': None}.get(name, 'Bluetooth: ' + name.split('.')[-1])
            if text and what == 'connect' and address:
                # Headphones that connect by themselves at the same moment make BlueZ refuse the request
                # (2026-11-30, a tester, #19: «the Bluetooth page says error when I hit connect», the earbuds
                # connected; bluetoothd: «Operation already in progress»): told only if, two seconds later, the
                # device is still not connected.
                self.refused[address] = (time.monotonic() + 2, text)
            elif text:
                self.service.tell({'event': 'error', 'message': text, 'address': address})
        elif what == 'pair':
            # Paired: trusted, so it may come back by itself, then connected.
            try:
                self.bus.set(BLUEZ, self.path(address), 'org.bluez.Device1', 'Trusted', 'b', True)
            except (dbus_min.DBusError, RuntimeError):
                pass
            self.call_async('connect', address, self.path(address), 'org.bluez.Device1', 'Connect')
        self.service.changed = True

    def tell_refused(self):
        """The refusals of connections whose two seconds are over, told unless the device connected meanwhile."""
        now = time.monotonic()
        for address, (when, text) in list(self.refused.items()):
            if now < when:
                continue
            del self.refused[address]
            if not self.devices.get(self.path(address), {}).get('Connected'):
                self.service.tell({'event': 'error', 'message': text, 'address': address})

    def agent_call(self, call):
        """org.bluez.Agent1: numbers to compare or to type on a keyboard go to the interface."""
        member, body = call.fields.get('member'), call.body
        device = self.devices.get(body[0], {}) if body else {}
        name = device.get('Alias') or device.get('Name') or device.get('Address', '')
        address = device.get('Address', '')
        if member == 'RequestConfirmation':
            self.question = (call, 'confirm')
            self.service.tell({'event': 'pairing', 'kind': 'confirm', 'name': name, 'address': address,
                               'passkey': '%06u' % body[1]})
        elif member == 'DisplayPasskey':
            self.service.tell({'event': 'pairing', 'kind': 'type', 'name': name, 'address': address,
                               'passkey': '%06u' % body[1], 'entered': body[2]})
            self.bus.reply(call)
        elif member == 'DisplayPinCode':
            self.service.tell({'event': 'pairing', 'kind': 'type', 'name': name, 'address': address, 'passkey': body[1]})
            self.bus.reply(call)
        elif member == 'RequestPinCode':
            self.service.tell({'event': 'pairing', 'kind': 'type', 'name': name, 'address': address, 'passkey': '0000'})
            self.bus.reply(call, 's', ('0000',))
        elif member == 'RequestPasskey':
            self.bus.reply(call, 'u', (0,))
        elif member in ('RequestAuthorization', 'AuthorizeService', 'Release'):
            self.bus.reply(call)
        elif member == 'Cancel':
            self.question = None
            self.service.tell({'event': 'pairing', 'kind': 'none'})
            self.bus.reply(call)
        else:
            self.bus.error(call, 'org.bluez.Error.Rejected')

    def pump(self):
        while True:
            message = self.bus.read(block=False)
            if message is None:
                return
            if message.kind == dbus_min.SIGNAL:
                self.signal(message)
            elif message.kind == dbus_min.METHOD_CALL:
                self.bus.dispatch(message)
            else:
                self.finished(message)


# --- the service ------------------------------------------------------------------------------------------
def restore_pairings():
    """The pairings kept in misc, back into ROOT before bluetoothd starts (bt_pairings.py). Returns the
    record read, which a save compares with: None when there is none or it cannot be read now."""
    import bt_pairings
    import misc_store
    try:
        data = misc_store.read('pairings')
    except (OSError, ValueError) as error:  # misc_store.Damaged is a ValueError
        log('bluetooth pairings not read:', type(error).__name__)
        return None
    if data:
        try:
            log('bluetooth pairings restored:', bt_pairings.restore(ROOT, data))
        except (OSError, ValueError) as error:
            log('bluetooth pairings not restored:', type(error).__name__)
    return data


def save_pairings(saved):
    """ROOT's pairings into misc when they changed since SAVED (the record last read or written), under
    the lock the settings and the Wi-Fi list are saved with. Returns (the record now kept, whether this
    is done; False: to be tried again, the lock taken or misc not written now)."""
    import bt_pairings
    import misc_store
    payload = bt_pairings.snapshot(ROOT, misc_store.payload_max('pairings'))
    if payload == saved or (saved is None and not json.loads(payload)['files']):
        return saved, True
    import filesystem as fs
    from operation_lock import lease
    context = fs.DeviceContext()
    try:
        with lease(context.lock_path, context.mode):
            misc_store.write('pairings', payload)
    except BlockingIOError:
        return saved, False
    except misc_store.Foreign:
        log('bluetooth pairings not saved: misc holds another program\'s bytes there')
        return payload, True
    except (OSError, ValueError) as error:
        log('bluetooth pairings not saved:', type(error).__name__)
        return saved, False
    log('bluetooth pairings saved:', sum(name.endswith('/info') for name in json.loads(payload)['files']))
    return payload, True


class Service:
    def __init__(self):
        self.clients = []
        self.changed = True
        self.reason = None
        self.bt = None
        self.processes = {}
        self.pairings = None        # the record of pairings in misc, as last read or written
        self.pairings_due = 0.0     # when to save them: a while after a pairing changed
        self.sound_hold = False     # the player has the sound output: the browser's sound is off the headphones
        self.attempted = 0.0        # when start() last ran

    def stop(self):
        """What start() began, ended: a daemon left behind would keep its socket for the next start."""
        self.bt = None
        for name, process in list(self.processes.items()):
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(5)
                except subprocess.TimeoutExpired:
                    process.kill()
            self.processes.pop(name, None)
        (RUN / 'run/dbus/system_bus_socket').unlink(missing_ok=True)

    def tell(self, event):
        line = (json.dumps(event, separators=(',', ':')) + '\n').encode()
        for client in list(self.clients):
            try:
                client.sendall(line)
            except OSError:
                self.clients.remove(client)
                client.close()

    def state(self):
        bt = self.bt.state() if self.bt else {'powered': False, 'scanning': False, 'devices': []}
        return {'event': 'state', 'available': self.bt is not None, 'reason': self.reason,
                'player': PLAYER_SOCKET.exists(), 'player_socket': str(PLAYER_SOCKET), 'bt': bt}

    def start(self):
        # web_cache tells its progress on fd 0, the browser's control socket; here it goes to the interface.
        web_cache.notify = lambda message: (log(message), self.tell({'event': 'progress', 'message': message}))
        prepare_root()
        share_alsa_plugin()
        self.pairings = restore_pairings()
        (RUN / 'run/dbus/system_bus_socket').unlink(missing_ok=True)  # of a service that stopped hard
        dbus = start(['/usr/bin/dbus-daemon', '--system', '--nofork', '--nopidfile'])
        self.processes['dbus'] = dbus
        reason = load_modules()
        if Path('/sys/class/bluetooth/hci0').exists():
            self.processes['bluetoothd'] = start(['/usr/lib/bluetooth/bluetoothd', '-n'])
            self.processes['bluealsa'] = start_bluealsa()
            try:
                self.bt = Bluetooth(self)
                self.bt.connect()
            except (RuntimeError, OSError, dbus_min.DBusError) as error:
                self.bt, reason = None, str(error)
        self.reason = reason
        if (ROOT / 'opt/a22x-media').is_file():
            env = {'PATH': '/usr/bin', 'HOME': '/tmp',
                   'ALSA_CONFIG_PATH': '/etc/a22x-alsa.conf:/etc/alsa/conf.d/20-bluealsa.conf'}
            self.processes['player'] = start(['/opt/a22x-media', '/run/a22x-media.sock'], nice=10, idle_io=True, env=env)

    def attempt(self):
        """start(); a failure leaves its reason for the interface and stops what had started."""
        self.attempted = time.monotonic()
        self.reason = None
        try:
            self.start()
            return True
        except Exception as error:  # noqa: BLE001 - every failure reaches the interface as a reason
            import traceback
            traceback.print_exc()
            self.reason = reason_of(error)
            log('start failed:', f'{type(error).__name__}: {error}')
            self.stop()
            return False

    def player_running(self):
        process = self.processes.get('player')
        return process is not None and process.poll() is None

    def retry(self):
        """What could not start is started again when the interface asks, at most every RETRY_GAP
        seconds (2026-11-27: without Wi-Fi at the first try, the player stayed unavailable until the
        recovery restarted, though Wi-Fi had been connected since)."""
        if self.player_running():
            return  # a player that runs is never stopped for this (Bluetooth alone is not started again)
        if time.monotonic() - self.attempted < RETRY_GAP:
            return
        log('starting again')
        self.stop()
        self.attempt()

    def request(self, client, line):
        try:
            request = json.loads(line)
            op = request.get('op')
            if op == 'status':
                self.changed = True
            elif op == 'retry':
                self.retry()
                self.changed = True
            elif op and op.startswith('bt-'):
                if not self.bt:
                    raise RuntimeError(self.reason or 'Bluetooth is not available')
                self.bt.command(op, request)
                self.changed = True
            elif op == 'sound-output':
                # Where the browser's sound goes (sound.py; 2026-11-22): the Bluetooth device the
                # interface chose (the player's output), or the phone with an empty address.
                address = str(request.get('bluetooth') or '').upper() or None
                sound.select_output(address, quiet=bool(self.sound_hold and address))
                sound.save(bluetooth=address)
                log('sound: the browser to %s%s' % ('the headphones' if address else 'the phone',
                                                    ' (silent while the player has them)' if self.sound_hold and address else ''))
                if address and self.bt:
                    self.bt.full_volume(address)
            elif op == 'sound-hold':
                # The player has the headphones while it plays (2026-11-30, a tester, #19): BlueALSA gives a
                # device's stream to one program, so the browser's sound goes nowhere for that time (a22x_quiet:
                # its switch moves it within a moment and the headphones are free) and back when the player
                # pauses or ends. With the phone's own output chosen nothing changes.
                self.sound_hold = bool(request.get('hold'))
                try:
                    address = sound.state().get('bluetooth')
                except (OSError, ValueError):
                    address = None
                sound.select_output(address or None, quiet=bool(self.sound_hold and address))
                if address:
                    log('sound: the player %s the headphones; the browser %s' % (
                        'has' if self.sound_hold else 'lets go of', 'silent' if self.sound_hold else 'to them again'))
        except (ValueError, KeyError, RuntimeError, dbus_min.DBusError, OSError) as error:
            self.tell({'event': 'error', 'message': str(error)})

    def serve(self):
        SOCKET.unlink(missing_ok=True)
        server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        old = os.umask(0o077)
        server.bind(str(SOCKET))
        os.umask(old)
        server.listen(4)
        self.attempt()
        buffers = {}
        last_state = 0.0
        while True:
            ready = [server] + self.clients + ([self.bt.bus] if self.bt else [])
            readable, _, _ = select.select(ready, [], [], 0.5)
            for item in readable:
                if item is server:
                    client, _ = server.accept()
                    self.clients.append(client)
                    buffers[client] = b''
                    self.changed = True
                elif self.bt and item is self.bt.bus:
                    try:
                        self.bt.pump()
                    except dbus_min.DBusError as error:
                        self.reason, self.bt = 'Bluetooth stopped: ' + str(error), None
                        self.changed = True
                else:
                    try:
                        data = item.recv(4096)
                    except OSError:  # a client gone without a goodbye (2026-11-22: it ended the service)
                        data = b''
                    if not data:
                        self.clients.remove(item)
                        buffers.pop(item, None)
                        item.close()
                        continue
                    buffers[item] += data
                    while b'\n' in buffers[item]:
                        line, buffers[item] = buffers[item].split(b'\n', 1)
                        self.request(item, line)
            # What the bus sent while a call waited for its reply (a device removed: BlueZ's signal comes before
            # its answer) is handled now, not when the bus next speaks (2026-11-30, a tester, #19: «Forget device
            # doesn't forget it immediately»: the list kept the device until some other signal came).
            if self.bt and self.bt.bus.queued():
                try:
                    self.bt.pump()
                except dbus_min.DBusError as error:
                    self.reason, self.bt = 'Bluetooth stopped: ' + str(error), None
                    self.changed = True
            for name, process in list(self.processes.items()):
                if process.poll() is not None:
                    log(name, 'ended with', process.returncode)
                    del self.processes[name]
                    self.changed = True
            if self.bt and self.bt.refused:
                self.bt.tell_refused()
            if self.pairings_due and time.monotonic() >= self.pairings_due:
                self.pairings, done = save_pairings(self.pairings)
                self.pairings_due = 0.0 if done else time.monotonic() + 5
            if self.changed and time.monotonic() - last_state > 0.2:
                self.changed = False
                last_state = time.monotonic()
                self.tell(self.state())


def leftovers():
    """Processes still running in ROOT from a service that ended before it could stop them: its
    dbus-daemon, bluetoothd, bluealsa and player (2026-11-22, on the phone: three of each after the
    interface had started the service again)."""
    found = []
    for pid in os.listdir('/proc'):
        if not pid.isdigit() or int(pid) == os.getpid():
            continue
        try:
            if os.readlink(f'/proc/{pid}/root') == str(ROOT):
                found.append(int(pid))
        except OSError:
            continue
    return found


def end_leftovers():
    pids = leftovers()
    for pid in pids:
        with contextlib.suppress(OSError):
            os.kill(pid, signal.SIGTERM)
    for _ in range(50):
        if not leftovers():
            return
        time.sleep(0.1)
    for pid in leftovers():
        with contextlib.suppress(OSError):
            os.kill(pid, signal.SIGKILL)


def diagnostics():
    """The state of the media service and the player for a diagnostic export (2026-11-27, issue 18: a
    tester's report of a file that would not play held nothing of them). No names of devices or files."""
    out = {'schema': 'a22x.media.diagnostics.v1'}
    try:
        pid = int(PID_FILE.read_text().strip())
        out['service_running'] = Path(f'/proc/{pid}').is_dir()
    except (OSError, ValueError):
        out['service_running'] = False
    out['service_socket'] = SOCKET.exists()
    out['player_socket'] = PLAYER_SOCKET.exists()
    out['player_binary'] = PLAYER.is_file()
    try:
        out['root_mounted'] = mounted(ROOT)
    except OSError:
        out['root_mounted'] = None
    running = []
    for pid in leftovers():
        try:
            running.append(Path(f'/proc/{pid}/comm').read_text().strip())
        except OSError:
            pass
    out['processes'] = sorted(running)
    layers = {}
    for name, manifest in (('engine', web_cache.MANIFEST), ('media', MANIFEST), ('media_full', FULL_MANIFEST)):
        try:
            layers[name] = web_cache.cached(manifest) is not None
        except OSError:
            layers[name] = None
    out['layers_in_ram'] = layers
    try:
        out['layer_progress'] = web_cache.PROGRESS.read_text()[:200].strip()
    except OSError:
        out['layer_progress'] = None
    try:
        meminfo = dict(line.split(':', 1) for line in Path('/proc/meminfo').read_text().splitlines())
        out['ram_available_mib'] = int(meminfo['MemAvailable'].split()[0]) // 1024
    except (OSError, ValueError, KeyError):
        pass
    try:
        out['alsa_cards'] = Path('/proc/asound/cards').read_text()[:1024]
    except OSError:
        out['alsa_cards'] = None
    try:
        out['sound_output'] = 'bluetooth' if sound.state().get('bluetooth') else 'phone'
    except (OSError, ValueError, AttributeError):
        pass
    # BlueALSA's PCMs, without their devices: what plays where, its codec, its own volume (#19, 2026-11-29)
    sock = RUN / 'run/dbus/system_bus_socket'
    if sock.exists():
        try:
            bus = dbus_min.Bus(str(sock), timeout=2.0)
            try:
                pcms = bluealsa_pcms(bus)
            finally:
                bus.sock.close()
            out['bluealsa_pcms'] = [{key: (value.hex() if isinstance(value, (bytes, bytearray)) else value)
                                     for key, value in properties.items()
                                     if key in ('Transport', 'Mode', 'Running', 'Codec', 'Volume', 'SoftVolume', 'Sampling', 'Rate', 'Channels', 'Delay')}
                                    for properties in pcms.values()]
        except (OSError, dbus_min.DBusError, IndexError, AttributeError) as error:
            out['bluealsa_pcms'] = 'unavailable: ' + str(getattr(error, 'name', '') or type(error).__name__)[:120]
    out['bluetooth_modules'] = module_folder() is not None
    out['bluetooth_adapter'] = Path('/sys/class/bluetooth/hci0').exists()
    return out


def main(argv):
    if argv[1:] != ['serve']:
        print(__doc__, file=sys.stderr)
        return 2
    signal.signal(signal.SIGPIPE, signal.SIG_IGN)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    end_leftovers()
    service = Service()
    # For init: a power action ends the service before it unmounts storage (its player holds a file).
    PID_FILE.write_text(str(os.getpid()))
    try:
        service.serve()
    finally:
        service.stop()
        PID_FILE.unlink(missing_ok=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv))
