#!/usr/bin/python3
# SPDX-License-Identifier: MIT
"""The phone's own voice parameters for its Linux systems (2026-12-23).

The modem cancels echo with a set of parameters for each way out (earpiece, loudspeaker, headset). Samsung's
Android reads them from thirteen files of /vendor/etc/audio_param and hands them over at every call; without
them the modem uses built-in ones, and the other side may hear itself while the loudspeaker is on. The files
are Samsung's: this recovery does not carry them. It copies them from the vendor partition of this phone to
its own Linux systems and nowhere else.

Read only: vendor is mapped read-only and never mounted (a mount could replay a journal); debugfs reads the
files. Nothing in super is written. Whatever goes wrong, the installation goes on without them.

The catalog decides (linux_voice_params):
    off     (default, also for anything unknown) nothing is read or written
    copy    the files are placed; the modem service uses them only when it is told to
    on      as copy, and the service is told to use them for the loudspeaker
They go to the state every system on the phone shares, because the BOOT binds that over /var/lib/a22x-modem.
"""
import contextlib
import os
from pathlib import Path
import re
import shutil
import types

import nofbe
from nofbe import debugfs, require, require_ext4

NAMES = ('AudioParamOptions', 'Speech_AudioParam', 'Speech_ParamUnitDesc', 'SpeechGeneral_AudioParam', 'SpeechDMNR_AudioParam',
         'SpeechDMNR_ParamUnitDesc', 'SpeechMagiClarity_AudioParam', 'SpeechNetwork_AudioParam', 'SpeechNetwork_ParamUnitDesc',
         'SpeechVol_AudioParam', 'VolumeGainMap_AudioParam', 'VolumeGainMapUL_AudioParam', 'Volume_AudioParam')
PLACES = ('/etc/audio_param_cust/audio_param', '/etc/audio_param')
SHARED = ('shared', 'modem', 'var')  # below the manager's folder; a22x-system (shared.rs) wants each 0700
LIMIT, TOTAL = 4 << 20, 16 << 20
WHOLE = re.compile(rb'</(?:AudioParam|ParamUnitDesc|AudioParamOptions)>\s*$')
CHOICE = 'speaker gains\n'


def policy(catalog):
    value = catalog.get('linux_voice_params')
    return value if value in ('copy', 'on') else 'off'


def kind(device, path):
    """The type debugfs names for PATH (regular, directory, symlink), its size, and a link's target."""
    text = debugfs(device, 'stat ' + path).decode('utf-8', 'replace')
    found, size = re.search(r'Type: (\w+)', text), re.search(r'Size: (\d+)', text)
    link = re.search(r'Fast link dest: "([^"\n]*)"', text)
    return (found.group(1) if found else ''), int(size.group(1)) if size else 0, link.group(1) if link else ''


def read(device):
    """{name.xml: content} of the thirteen files in the vendor filesystem at DEVICE, all or none."""
    require_ext4(device)
    place = next((p for p in PLACES if kind(device, p)[0] == 'directory'), None)
    require(place, 'VOICE_PARAMS_ABSENT', 'This vendor has no voice parameters')
    files = {}
    for name in NAMES:
        path = '%s/%s.xml' % (place, name)
        what, size, target = kind(device, path)
        if what == 'symlink':
            # Samsung links some files to their common version; only inside vendor's own audio folders.
            require(re.fullmatch(r'/vendor(/etc/audio_param[A-Za-z0-9_]*(?:/[A-Za-z0-9_]+)*/[A-Za-z0-9_]+\.xml)', target),
                    'VOICE_PARAMS_UNUSABLE', 'A voice parameter file leads elsewhere', file=name)
            path = target[len('/vendor'):]
            what, size, _ = kind(device, path)
        require(what == 'regular' and 0 < size <= LIMIT, 'VOICE_PARAMS_ABSENT', 'A voice parameter file is missing', file=name)
        data = debugfs(device, 'cat ' + path)
        require(len(data) == size and WHOLE.search(data[-200:]), 'VOICE_PARAMS_UNUSABLE', 'A voice parameter file is not whole', file=name)
        files[name + '.xml'] = data
    require(sum(map(len, files.values())) <= TOTAL, 'VOICE_PARAMS_UNUSABLE', 'The voice parameters are too large')
    return files


def place(manager, files, chosen, clean):
    """FILES into the shared state below MANAGER (a real folder). What is there already stays. A system
    that has not shared its modem state yet copies it at its first start only into an EMPTY place
    (shared.rs): there nothing is put, except beside a clean installation, which has no state."""
    folder = Path(manager)
    require(folder.is_dir() and not folder.is_symlink(), 'VOICE_PARAMS_NO_SYSTEM', 'There is no Linux system for them')
    for name in SHARED:
        folder = folder / name
        if name == SHARED[-1] and not clean:
            require(folder.is_dir() and any(folder.iterdir()), 'VOICE_PARAMS_LATER', 'The modem state is not shared yet')
        require(not folder.is_symlink(), 'VOICE_PARAMS_UNUSABLE', 'The shared modem state is a link')
        if not folder.exists():
            folder.mkdir(mode=0o700)
            os.chmod(folder, 0o700)
    target = folder / 'audio_param'
    placed = not (target.exists() or target.is_symlink())
    if placed:
        new = folder / '.audio_param.new'
        if new.is_symlink() or new.is_file():
            new.unlink()
        shutil.rmtree(new, ignore_errors=True)
        try:
            new.mkdir(mode=0o755)
            for name, data in files.items():
                with open(new / name, 'xb') as out:
                    out.write(data)
                    out.flush()
                    os.fsync(out.fileno())
                os.chmod(new / name, 0o644)
            os.chmod(new, 0o755)
            os.rename(new, target)
        except BaseException:
            shutil.rmtree(new, ignore_errors=True)
            raise
    word = folder / 'speech-params'
    if chosen == 'on' and not word.exists() and not word.is_symlink():
        with open(word, 'x') as out:
            out.write(CHOICE)
        os.chmod(word, 0o644)
    return 'placed' if placed else 'kept'


@contextlib.contextmanager
def lent(context):
    """The installer's context for super, with the lease this helper already holds."""
    if context.mode == 'fixture':
        yield types.SimpleNamespace(mode='fixture', root=context.root)
        return
    import install as installer
    from operation_lock import ENV_FD
    before = os.environ.get(ENV_FD)
    os.environ[ENV_FD] = str(context.lock_fd)
    try:
        yield installer.DeviceContext()
    finally:
        if before is None:
            os.environ.pop(ENV_FD, None)
        else:
            os.environ[ENV_FD] = before


def from_vendor(context):
    with lent(context) as owner, nofbe.vendor_device(owner) as (device, _):
        return read(device)


def give(context, manager, catalog, clean=False):
    """One word for the installation's result: off, placed, kept, or the code of what stood in the way."""
    chosen = policy(catalog)
    if chosen == 'off':
        return 'off'
    try:
        return place(manager, from_vendor(context), chosen, clean)
    except Exception as error:  # noqa: BLE001 - a call without them works as before
        return getattr(error, 'code', None) or type(error).__name__
