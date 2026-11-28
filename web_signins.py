#!/usr/bin/python3
# SPDX-License-Identifier: MIT
"""The browser's sign-ins kept across restarts (2026-11-28, the owner: "the login to YouTube, Google and
so on should stay after a restart").

The browser's profile lives in RAM (web_cache.profile) and goes with every restart. Its session
(web_session.py) asks Chromium for its cookies through the control pipe (Storage.getCookies) and keeps
the lasting ones, those with an expiry, in SIGNINS in the profile: Chromium's own files are never
copied (their databases change while it runs, and the recovery's Python has no SQLite to copy them
whole). This helper keeps that file on the recovery's own storage, beside the settings and themes
(STORE on the volume settings.py chooses: cache, else userdata), never on a card; and before the first
browser of a restart it puts the file back into the new profile, where the session gives the cookies
back to Chromium (Storage.setCookies) before its first page.

    web_signins.py save     keep the session's last sign-ins (when they changed); 75 when storage is busy
    web_signins.py clear    forget them: the kept file and the session's

The interface runs "save" when the browser ends, when it leaves the browser, every few minutes while
the browser runs, and before a power action; "clear" with Clear browsing data and when the owner turns
keeping sign-ins off. The file holds cookies as the browser had them, as readable as Chromium's own on
this phone (it has no keyring): the settings page says so.
"""
import errno
import hashlib
import json
import os
from pathlib import Path
import stat
import sys

import filesystem as fs
import settings
from operation_lock import lease

STORE = Path('a22x-recovery/browser-signins.json')
SIGNINS = 'a22x-signins.json'             # in the browser's profile, written by web_session.py
RESTORED = '.a22x-signins-restored'       # in the profile: this restart's first browser was given them
SAVED = Path('/run/a22x-recovery/web-signins.saved')  # the digest of what STORE holds now
PROFILE = Path('/run/a22x-recovery/web-cache/profile')
LIMIT = 4 << 20
MOST_COOKIES = 4000
SCHEMA = 'a22x.browser.signins.v1'
SAME_SITE = ('Strict', 'Lax', 'None')
PRIORITY = ('Low', 'Medium', 'High')
SOURCE_SCHEME = ('Unset', 'NonSecure', 'Secure')
BROWSER_UID = 65534


def _text(value, most, empty=False):
    return isinstance(value, str) and len(value) <= most and (empty or value != '') and '\0' not in value


def cookie(entry):
    """ENTRY as a cookie Storage.setCookies takes, or None when it is not one this keeps: lasting (an
    expiry in the future), of a sensible size, its fields of the types the protocol names."""
    if not isinstance(entry, dict):
        return None
    name, value, domain, path = entry.get('name'), entry.get('value'), entry.get('domain'), entry.get('path', '/')
    expires = entry.get('expires')
    if not (_text(name, 4096, empty=True) and _text(value, 8192, empty=True) and _text(domain, 255) and _text(path, 1024)):
        return None
    if name == '' and value == '':
        return None
    if isinstance(expires, bool) or not isinstance(expires, (int, float)) or expires <= 0 or entry.get('session') is True:
        return None
    out = {'name': name, 'value': value, 'domain': domain, 'path': path, 'expires': float(expires),
           'secure': entry.get('secure') is True, 'httpOnly': entry.get('httpOnly') is True}
    if entry.get('sameSite') in SAME_SITE:
        out['sameSite'] = entry['sameSite']
    if entry.get('priority') in PRIORITY:
        out['priority'] = entry['priority']
    if entry.get('sourceScheme') in SOURCE_SCHEME:
        out['sourceScheme'] = entry['sourceScheme']
    port = entry.get('sourcePort')
    if isinstance(port, int) and not isinstance(port, bool) and -1 <= port <= 65535:
        out['sourcePort'] = port
    key = entry.get('partitionKey')
    if key is not None:
        # A partitioned cookie (CHIPS) keeps its partition, or it is not kept: given back without it,
        # it would be shared with every site.
        if not (isinstance(key, dict) and _text(key.get('topLevelSite'), 255) and isinstance(key.get('hasCrossSiteAncestor'), bool)):
            return None
        out['partitionKey'] = {'topLevelSite': key['topLevelSite'], 'hasCrossSiteAncestor': key['hasCrossSiteAncestor']}
    return out


def cookies_of(data, now):
    """The cookies DATA (a JSON document: SCHEMA, or the bare list Storage.getCookies gives) holds that
    are still to last at NOW, in a stable order; ValueError when it is no such document."""
    try:
        document = json.loads(data)
    except (ValueError, RecursionError):
        raise ValueError('Not a list of sign-ins') from None
    if isinstance(document, dict):
        if document.get('schema') != SCHEMA:
            raise ValueError('Not a list of sign-ins')
        document = document.get('cookies')
    if not isinstance(document, list) or len(document) > MOST_COOKIES * 4:
        raise ValueError('Not a list of sign-ins')
    kept = {}
    for entry in document:
        one = cookie(entry)
        if one is not None and one['expires'] > now + 60:
            key = (one['domain'], one['path'], one['name'], json.dumps(one.get('partitionKey'), sort_keys=True))
            kept[key] = one
    return [kept[key] for key in sorted(kept)][:MOST_COOKIES]


def encode(cookies):
    return json.dumps({'schema': SCHEMA, 'cookies': cookies}, sort_keys=True, separators=(',', ':')).encode()


def _read_regular(directory, name, owners):
    """The bytes of the regular file NAME in the open folder DIRECTORY, owned by one of OWNERS, read
    without following a link; None when it is not there."""
    try:
        fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC, dir_fd=directory)
    except FileNotFoundError:
        return None
    except OSError as error:
        if error.errno == errno.ELOOP:  # a link
            raise ValueError('The sign-ins are not a regular file') from None
        raise
    with os.fdopen(fd, 'rb') as stream:
        st = os.fstat(stream.fileno())
        if not stat.S_ISREG(st.st_mode) or st.st_uid not in owners or st.st_size > LIMIT:
            raise ValueError('The sign-ins are not a regular file of the browser')
        return stream.read(LIMIT + 1)[:LIMIT]


def _write_into(directory, name, data, uid):
    """DATA as NAME in the open folder DIRECTORY, whole or not at all, owned by UID, 0600."""
    temporary = '.%s.%s' % (name, os.urandom(6).hex())
    fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600, dir_fd=directory)
    try:
        try:
            view = memoryview(data)
            while view:
                view = view[os.write(fd, view):]
            os.fchown(fd, uid, uid if os.geteuid() == 0 else -1)  # the browser's user and group (root does it)
            os.fsync(fd)
        finally:
            os.close(fd)
        os.replace(temporary, name, src_dir_fd=directory, dst_dir_fd=directory)
    except BaseException:
        try:
            os.unlink(temporary, dir_fd=directory)
        except OSError:
            pass
        raise


def _on_store(context, mode, work):
    """WORK(root) on the volume that keeps the settings, opened in MODE under the operation lock taken
    without waiting: BlockingIOError while an operation holds storage (the browser never waits for one)."""
    if context.mode != 'device':
        return work(context.root)
    with lease(context.lock_path, context.mode):
        with settings.settings_root(context, mode) as (_, root):
            return work(root)


def _store_read(root):
    state, folder = settings._folder(root, STORE)
    if state != 'ok':
        return None
    directory = os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
    try:
        return _read_regular(directory, STORE.name, (0, os.geteuid()))
    finally:
        os.close(directory)


def _store_remove(root):
    state, folder = settings._folder(root, STORE)
    if state != 'ok':
        return
    try:
        os.unlink(folder / STORE.name)
    except FileNotFoundError:
        pass


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def restore(context, profile_fd, uid=BROWSER_UID, now=None):
    """Before the first browser of this restart: the kept sign-ins into the profile (the open folder
    PROFILE_FD), for its session to give back. Done once a restart: later starts keep what the session
    has. Returns how many were given; BlockingIOError when storage is busy (tried again next start)."""
    import time
    now = time.time() if now is None else now
    try:
        os.stat(RESTORED, dir_fd=profile_fd, follow_symlinks=False)
        return 0
    except FileNotFoundError:
        pass
    data = _on_store(context, 'ro', _store_read)
    given = 0
    if data is not None:
        cookies = cookies_of(data, now)
        if cookies:
            present = True
            try:
                os.stat(SIGNINS, dir_fd=profile_fd, follow_symlinks=False)
            except FileNotFoundError:
                present = False
            if not present:
                _write_into(profile_fd, SIGNINS, encode(cookies), uid)
                given = len(cookies)
    _write_into(profile_fd, RESTORED, b'', os.geteuid())  # the recovery's own mark (root)
    if data is not None:
        _remember(_digest(data))
    return given


def _remember(digest):
    try:
        SAVED.write_text(digest + '\n')
    except OSError:
        pass


def _remembered():
    try:
        return SAVED.read_text().strip()
    except OSError:
        return None


def save(context, profile=PROFILE, now=None):
    """The session's sign-ins onto the recovery's storage when they changed since they were last kept.
    Returns 'saved', 'unchanged' or 'none' (no session wrote any yet); BlockingIOError when busy."""
    import time
    now = time.time() if now is None else now
    try:
        directory = os.open(profile, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC)
    except FileNotFoundError:
        return 'none'
    try:
        data = _read_regular(directory, SIGNINS, (0, BROWSER_UID))
    finally:
        os.close(directory)
    if data is None:
        return 'none'
    encoded = encode(cookies_of(data, now))
    digest = _digest(encoded)
    if digest == _remembered():
        return 'unchanged'

    def keep(root):
        settings.write_bytes(root, STORE, encoded)
    _on_store(context, 'rw', keep)
    _remember(digest)
    return 'saved'


def clear(context, profile=PROFILE):
    """Forget the sign-ins: the kept file, and the session's (the session clears Chromium's cookies)."""
    try:
        directory = os.open(profile, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC)
    except FileNotFoundError:
        directory = None
    if directory is not None:
        try:
            os.unlink(SIGNINS, dir_fd=directory)
        except FileNotFoundError:
            pass
        finally:
            os.close(directory)
    _on_store(context, 'rw', _store_remove)
    try:
        SAVED.unlink()
    except FileNotFoundError:
        pass
    return 'cleared'


def main(argv):
    if len(argv) != 2 or argv[1] not in ('save', 'clear'):
        print(__doc__, file=sys.stderr)
        return 2
    context = fs.DeviceContext()
    try:
        result = save(context) if argv[1] == 'save' else clear(context)
    except BlockingIOError:
        print(json.dumps({'ok': False, 'busy': True}))
        return 75
    except (OSError, ValueError, fs.FilesystemError) as error:
        print(json.dumps({'ok': False, 'error': type(error).__name__}))
        return 1
    print(json.dumps({'ok': True, 'result': result}))
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv))
