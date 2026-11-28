"""The browser's sign-ins kept across restarts (web_signins.py, web_session.py; 2026-11-28)."""
import http.server
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import filesystem as fs  # noqa: E402
import web_signins  # noqa: E402

NOW = 1_800_000_000.0


def entry(name, expires=NOW + 86400 * 30, **extra):
    one = dict(name=name, value='v-' + name, domain='.example.org', path='/', expires=expires, size=10,
               httpOnly=True, secure=True, session=False, sameSite='Lax', priority='Medium',
               sourceScheme='Secure', sourcePort=443)
    one.update(extra)
    return one


class Cookies(unittest.TestCase):
    def test_only_lasting_cookies_are_kept_with_the_fields_set_cookies_takes(self):
        data = json.dumps([entry('SID'), entry('gone', expires=NOW - 5), entry('soon', expires=NOW + 30),
                           dict(entry('tab'), session=True, expires=-1), entry('x', sameSite='Weird'),
                           'not a cookie', dict(entry('bad'), domain='')])
        kept = web_signins.cookies_of(data, NOW)
        self.assertEqual([c['name'] for c in kept], ['SID', 'x'])
        self.assertNotIn('size', kept[0])
        self.assertNotIn('session', kept[0])
        self.assertNotIn('sameSite', kept[1])  # a value the protocol does not name is left out
        self.assertEqual(kept[0]['sourcePort'], 443)

    def test_a_partitioned_cookie_keeps_its_partition_or_is_not_kept(self):
        good = entry('chips', partitionKey={'topLevelSite': 'https://example.org', 'hasCrossSiteAncestor': False})
        old = entry('old', partitionKey='https://example.org')
        kept = web_signins.cookies_of(json.dumps([good, old]), NOW)
        self.assertEqual([(c['name'], c['partitionKey']['topLevelSite']) for c in kept], [('chips', 'https://example.org')])

    def test_the_document_round_trips_and_refuses_what_it_is_not(self):
        encoded = web_signins.encode(web_signins.cookies_of(json.dumps([entry('A'), entry('B')]), NOW))
        self.assertEqual(len(web_signins.cookies_of(encoded, NOW)), 2)
        for bad in (b'{', b'"text"', json.dumps({'schema': 'other', 'cookies': []}).encode()):
            with self.assertRaises(ValueError):
                web_signins.cookies_of(bad, NOW)


class Store(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        base = Path(self.temp.name)
        (base / 'volume').mkdir()
        (base / 'filesystem-fixture.json').write_text(json.dumps({'schema': 'a22x.filesystem.fixture.v1', 'volumes': []}))
        self.context = fs.FixtureContext(base)
        self.profile = base / 'profile'
        self.profile.mkdir(mode=0o700)
        self.saved = base / 'saved'
        patches = [mock.patch.object(web_signins, 'SAVED', self.saved), mock.patch.object(web_signins, 'BROWSER_UID', os.getuid())]
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)
        self.addCleanup(self.temp.cleanup)

    def session_writes(self, cookies):
        (self.profile / web_signins.SIGNINS).write_text(json.dumps({'schema': web_signins.SCHEMA, 'cookies': cookies}))

    def test_saved_then_given_back_once_after_a_restart(self):
        self.session_writes([entry('SID'), entry('HSID')])
        self.assertEqual(web_signins.save(self.context, self.profile, now=NOW), 'saved')
        self.assertEqual(web_signins.save(self.context, self.profile, now=NOW), 'unchanged')
        stored = self.context.root / web_signins.STORE
        self.assertEqual(stored.stat().st_mode & 0o777, 0o600)
        # a restart: RAM is empty again
        fresh = self.context.root / 'fresh'
        fresh.mkdir(mode=0o700)
        self.saved.unlink()
        fd = os.open(fresh, os.O_RDONLY | os.O_DIRECTORY)
        try:
            self.assertEqual(web_signins.restore(self.context, fd, os.getuid(), now=NOW), 2)
            self.assertEqual(web_signins.restore(self.context, fd, os.getuid(), now=NOW), 0)  # once a restart
        finally:
            os.close(fd)
        given = json.loads((fresh / web_signins.SIGNINS).read_text())
        self.assertEqual(sorted(c['name'] for c in given['cookies']), ['HSID', 'SID'])
        self.assertEqual((fresh / web_signins.SIGNINS).stat().st_mode & 0o777, 0o600)

    def test_a_session_that_wrote_its_own_keeps_them(self):
        self.session_writes([entry('OLD')])
        web_signins.save(self.context, self.profile, now=NOW)
        self.session_writes([entry('NEW')])
        fd = os.open(self.profile, os.O_RDONLY | os.O_DIRECTORY)
        try:
            web_signins.restore(self.context, fd, os.getuid(), now=NOW)
        finally:
            os.close(fd)
        self.assertEqual([c['name'] for c in json.loads((self.profile / web_signins.SIGNINS).read_text())['cookies']], ['NEW'])

    def test_a_link_in_place_of_the_session_file_is_refused(self):
        secret = self.context.root / 'secret'
        secret.write_text('{"schema":"a22x.browser.signins.v1","cookies":[]}')
        (self.profile / web_signins.SIGNINS).symlink_to(secret)
        with self.assertRaises(ValueError):
            web_signins.save(self.context, self.profile, now=NOW)
        self.assertFalse((self.context.root / web_signins.STORE).exists())

    def test_clear_forgets_both(self):
        self.session_writes([entry('SID')])
        web_signins.save(self.context, self.profile, now=NOW)
        self.assertEqual(web_signins.clear(self.context, self.profile), 'cleared')
        self.assertFalse((self.context.root / web_signins.STORE).exists())
        self.assertFalse((self.profile / web_signins.SIGNINS).exists())
        self.assertEqual(web_signins.save(self.context, self.profile, now=NOW), 'none')


CHROMIUM = shutil.which('chromium')


class Handler(http.server.BaseHTTPRequestHandler):
    seen = []

    def do_GET(self):
        Handler.seen.append(self.headers.get('Cookie') or '')
        self.send_response(200)
        if self.path == '/login':
            self.send_header('Set-Cookie', 'SID=signed-in; Max-Age=86400; Path=/; HttpOnly')
            self.send_header('Set-Cookie', 'TAB=session-only; Path=/')
        self.end_headers()
        self.wfile.write(b'ok')

    def log_message(self, *args):
        pass


@unittest.skipUnless(CHROMIUM, 'needs chromium on the host')
class RealEngine(unittest.TestCase):
    """The session's own calls (Storage.getCookies, lasting_cookies, Storage.setCookies) with a real engine:
    a sign-in set in one profile is sent by a browser with an empty profile once given back."""

    def setUp(self):
        sys.path.insert(0, str(ROOT))
        import web_session
        self.ws = web_session
        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.shutdown)
        self.base = f'http://127.0.0.1:{self.server.server_address[1]}'
        Handler.seen = []

    def engine(self, profile):
        # As web_session.start_engine: the pipe's ends as fds 3 and 4 of the engine.
        incoming, writer = os.pipe()
        reader, outgoing = os.pipe()
        arguments = [CHROMIUM, '--headless=new', '--remote-debugging-pipe', '--no-first-run', '--password-store=basic',
                     '--disk-cache-dir=' + str(Path(profile) / 'cache'), '--user-data-dir=' + str(profile), 'about:blank']
        if os.geteuid() == 0:  # the test runner's user namespace: Chromium's sandbox needs a user of its own
            arguments.insert(1, '--no-sandbox')
        pid = os.fork()
        if not pid:
            try:
                a, b = [os.dup(fd) for fd in (incoming, outgoing)]
                a, b = [__import__('fcntl').fcntl(fd, __import__('fcntl').F_DUPFD, 8) for fd in (a, b)]
                os.dup2(a, 3)
                os.dup2(b, 4)
                null = os.open('/dev/null', os.O_RDWR)
                for fd in (0, 1, 2):
                    os.dup2(null, fd)
                os.closerange(5, 65536)
                os.execv(CHROMIUM, arguments)
            finally:
                os._exit(127)
        os.close(incoming)
        os.close(outgoing)

        def stop():
            try:
                os.kill(pid, 9)
                os.waitpid(pid, 0)
            except OSError:
                pass
        self.addCleanup(stop)
        serial, buffer = [0], bytearray()

        def call(method, params=None, session=None):
            serial[0] += 1
            msg = dict(id=serial[0], method=method, params=params or {})
            if session:
                msg['sessionId'] = session
            os.write(writer, json.dumps(msg).encode() + b'\0')
            end = time.monotonic() + 20
            while time.monotonic() < end:
                while 0 in buffer:
                    stop = buffer.index(0)
                    reply = json.loads(buffer[:stop])
                    del buffer[:stop + 1]
                    if reply.get('id') == serial[0]:
                        if 'error' in reply:
                            raise RuntimeError(reply['error'])
                        return reply['result']
                buffer.extend(os.read(reader, 65536))
            raise TimeoutError(method)
        return call

    def visit(self, call, path):
        target = call('Target.createTarget', {'url': 'about:blank'})['targetId']
        session = call('Target.attachToTarget', {'targetId': target, 'flatten': True})['sessionId']
        call('Page.navigate', {'url': self.base + path}, session)
        time.sleep(1.5)

    def test_a_sign_in_comes_back_in_an_empty_profile(self):
        with tempfile.TemporaryDirectory() as first, tempfile.TemporaryDirectory() as second:
            call = self.engine(first)
            self.visit(call, '/login')
            lasting = self.ws.lasting_cookies(call('Storage.getCookies')['cookies'])
            self.assertEqual([c['name'] for c in lasting], ['SID'])  # the session cookie is not kept
            document = json.dumps({'schema': self.ws.SIGNINS_SCHEMA, 'cookies': lasting})
            kept = web_signins.cookies_of(document, time.time())  # as the recovery keeps it
            call = self.engine(second)
            call('Storage.setCookies', {'cookies': kept})
            Handler.seen = []
            self.visit(call, '/page')
            self.assertTrue(any('SID=signed-in' in c for c in Handler.seen), Handler.seen)
            self.assertFalse(any('TAB=' in c for c in Handler.seen))


if __name__ == '__main__':
    unittest.main()
