# SPDX-License-Identifier: MIT
"""Receive WebKit files privately, then publish completed files into XDG Downloads."""
from contextlib import ExitStack
import fcntl
import os
from pathlib import Path
import re
import stat
import unicodedata
import uuid

from gi.repository import GLib
from files import no_replace

DIRECTORY = os.O_DIRECTORY | os.O_CLOEXEC | os.O_RDONLY | os.O_NOFOLLOW
STAGE = re.compile(r'^\.mainline-browser-part-[0-9a-f]{32}$')
PART = 'content'


def name_for(suggested):
    raw = unicodedata.normalize('NFC', (suggested or '').replace('\\', '/').rsplit('/', 1)[-1])
    raw = ''.join(c if c.isprintable() else '_' for c in raw).strip(' .') or 'download'
    return raw.encode()[:190].decode('utf-8', 'ignore') or 'download'


def cleanup(parent, fd, stage):
    for name in (PART, PART + '.wkdownload'):
        try:
            os.unlink(name, dir_fd=fd)
        except FileNotFoundError:
            pass
    try:
        # Removing only an empty staging directory protects unrecognized files.
        os.rmdir(stage, dir_fd=parent)
    except OSError:
        pass


class Transfer:
    def __init__(self, path, suggested):
        self.name = name_for(suggested)
        self.stage = '.mainline-browser-part-' + uuid.uuid4().hex
        path.mkdir(mode=0o700, parents=True, exist_ok=True)
        with ExitStack() as undo:
            self.parent = os.open(path, DIRECTORY)
            undo.callback(os.close, self.parent)
            fcntl.flock(self.parent, fcntl.LOCK_EX)
            os.mkdir(self.stage, 0o700, dir_fd=self.parent)
            undo.callback(os.rmdir, self.stage, dir_fd=self.parent)
            self.fd = os.open(self.stage, DIRECTORY, dir_fd=self.parent)
            undo.callback(os.close, self.fd)
            fcntl.flock(self.fd, fcntl.LOCK_EX)
            self.uri = (path/self.stage/PART).as_uri()
            fcntl.flock(self.parent, fcntl.LOCK_UN)
            undo.pop_all()  # close() owns both descriptors and the staging directory.

    def publish(self):
        fd = os.open(PART, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC, dir_fd=self.fd)
        try:
            if not stat.S_ISREG(os.fstat(fd).st_mode):
                raise ValueError('The completed download is not a regular file')
            os.fsync(fd)
        finally:
            os.close(fd)
        base = Path(self.name)
        for n in range(10000):
            candidate = base.name if not n else f'{base.stem} ({n}){base.suffix}'
            try:
                no_replace(self.fd, PART, self.parent, candidate)
            except FileExistsError:
                continue
            os.fsync(self.parent)
            return candidate
        raise FileExistsError('No available filename for this download')

    def close(self):
        try:
            cleanup(self.parent, self.fd, self.stage)
        finally:
            os.close(self.fd)
            os.close(self.parent)


class Downloads:
    def __init__(self, send):
        self.send = send
        self.path = Path(GLib.get_user_special_dir(GLib.UserDirectory.DIRECTORY_DOWNLOAD) or Path.home()/'Downloads').resolve()
        self.active = {}
        self.last = None
        self.clean_interrupted()

    def clean_interrupted(self):
        try:
            parent = os.open(self.path, DIRECTORY)
        except OSError:
            return
        try:
            try:
                fcntl.flock(parent, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                return
            for name in os.listdir(parent):
                if not STAGE.fullmatch(name):
                    continue
                try:
                    fd = os.open(name, DIRECTORY, dir_fd=parent)
                except OSError:
                    continue
                try:
                    st = os.fstat(fd)
                    if st.st_uid == os.geteuid() and stat.S_IMODE(st.st_mode) == 0o700:
                        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                        cleanup(parent, fd, name)
                except OSError:
                    pass
                finally:
                    os.close(fd)
        finally:
            os.close(parent)

    def progress(self, *_):
        progress = [int(item.get_estimated_progress()*100) for item in self.active]
        value = '' if not progress else ('-' if min(progress) == 0 else str(min(progress)))
        if value != self.last:
            self.send('P' + value)
            self.last = value

    def start(self, _context, item):
        self.active[item] = None
        item.connect('decide-destination', self.destination)
        item.connect('notify::estimated-progress', self.progress)
        item.connect('failed', self.failed)
        item.connect('finished', self.finished)
        self.progress()

    def destination(self, item, suggested):
        try:
            transfer = Transfer(self.path, suggested)
            self.active[item] = transfer
            item.set_allow_overwrite(False)
            item.set_destination(transfer.uri)
        except (OSError, ValueError):
            item.cancel()
        return True

    def failed(self, item, _error):
        if item not in self.active:
            return
        transfer = self.active.pop(item)
        if transfer:
            transfer.close()
        self.progress()
        self.send('SDownload failed')

    def finished(self, item):
        if item not in self.active:  # WebKit emits finished after failed, too.
            return
        transfer = self.active.pop(item)
        self.progress()
        if not transfer:
            return
        try:
            name = transfer.publish()
        except (OSError, ValueError):
            self.send('SCould not save the download')
        else:
            self.send('Y' + name)
            self.send('SDownloads')
        finally:
            transfer.close()

    def close(self):
        for item, transfer in list(self.active.items()):
            self.active.pop(item, None)
            item.cancel()
            if transfer:
                transfer.close()
