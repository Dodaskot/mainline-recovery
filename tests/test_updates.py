"""Updates of the recovery and of the Linux BOOT from Settings (updates.py, 2026-11-12)."""
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'tests'))
import updates
from test_bootimage import boot, dt_table, fdt, kernel, ramdisk

MAINLINE = fdt('Samsung Galaxy A22 5G (SM-A226B)', ['samsung,a22x', 'mediatek,mt6833'])
BOOT_SHA = 'b3f59daa37ad50e0ac6bfaed83f6954147536d07119f1b46a9981ee19d9b17ab'


def recovery_image(tree=MAINLINE):
    image = boot(kernel('7.2.0-a22x-recovery+'), ramdisk(), dt_table(tree))
    return image + bytes(updates.RECOVERY_BYTES - len(image))


class Updates(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='a22x-updates-', dir=os.environ.get('TMPDIR')))
        self.addCleanup(shutil.rmtree, self.root, True)
        (self.root / 'cache').mkdir()
        (self.root / 'downloads').mkdir()
        self.config = {'schema': 'a22x.filesystem.fixture.v1',
                       'volumes': [{'id': 'cache', 'path': 'cache', 'fs_type': 'ext4', 'mounted': False, 'read_only': True}],
                       'recovery_version': '0.6.199'}
        self.release(recovery_image(), '0.6.201')

    def release(self, image, version):
        name = 'recovery-a22x-%s.img' % version
        (self.root / 'downloads' / name).write_bytes(image)
        self.config['recovery_release'] = {'version': 'v' + version, 'file': name, 'url': 'https://example.invalid/' + name,
                                           'size': len(image), 'sha256': hashlib.sha256(image).hexdigest()}
        self.write()

    def write(self):
        (self.root / 'filesystem-fixture.json').write_text(json.dumps(self.config))

    def call(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            code = updates.main(['--fixture', str(self.root), *args])
        return code, json.loads(out.getvalue().splitlines()[-1])

    def test_versions_compare_as_numbers(self):
        self.assertGreater(updates.version_key('v0.6.201'), updates.version_key('0.6.199'))
        self.assertGreater(updates.version_key('0.6.1000'), updates.version_key('0.6.999'))
        self.assertEqual(updates.version_key('nightly'), ())
        # 2026-11-12 review: a public build calls itself 0.6.NN-public.
        self.assertEqual(updates.version_key('0.6.206-public'), updates.version_key('0.6.206'))
        self.assertGreater(updates.version_key('0.6.207'), updates.version_key('0.6.206-public'))
        self.assertGreater(updates.version_key('0.6.206-r2'), updates.version_key('0.6.206'))
        # 1.0.0 (2026-11-13): after every 0.6, public or not, and never the other way round.
        self.assertGreater(updates.version_key('v1.0.0'), updates.version_key('0.6.235-public'))
        self.assertGreater(updates.version_key('v1.0.0'), updates.version_key('0.6.206'))
        self.assertLess(updates.version_key('v0.6.206'), updates.version_key('1.0.0-public'))
        # 2026-11-14 review: other suffixes, fewer numbers and revisions.
        self.assertEqual(updates.version_key('0.6.206-g1a2b3c-dirty'), updates.version_key('0.6.206'))
        self.assertGreater(updates.version_key('v1.0.0'), updates.version_key('0.6.206-g1a2b3c-dirty'))
        self.assertEqual(updates.version_key('1.0'), updates.version_key('1.0.0'))
        self.assertNotEqual(updates.version_key('1.0.0-r1'), updates.version_key('1.0.0.1'))
        self.assertGreater(updates.version_key('1.0.0-r1'), updates.version_key('1.0.0'))
        self.assertGreater(updates.version_key('1.0.1'), updates.version_key('1.0.0-r10'))
        self.assertEqual(updates.version_key('v1.0.0-public-r2'), updates.version_key('1.0.0-r2'))
        self.assertEqual(updates.version_key('1.0.0 extra'), ())
        # A pre-release comes before its version (2026-11-14 review: 1.0.0-rc1 was 1.0.0, never offered 1.0.0).
        self.assertLess(updates.version_key('1.0.0-rc1'), updates.version_key('1.0.0'))
        self.assertLess(updates.version_key('v1.0.0-beta'), updates.version_key('1.0.0-rc1'))
        self.assertLess(updates.version_key('1.0.0-rc1'), updates.version_key('1.0.0-rc2'))
        self.assertGreater(updates.version_key('1.0.0-rc1'), updates.version_key('0.6.235'))
        self.assertLess(updates.version_key('1.0.0-RC2-public'), updates.version_key('1.0.0-public'))
        self.assertEqual(updates.version_name('1.0.1-rc1'), '1.0.1')
        # The kind before its number (2026-11-14 review of that rule).
        order = ['1.0.0-dev3', '1.0.0-alpha3', '1.0.0-beta', '1.0.0-beta2', '1.0.0-pre1', '1.0.0-rc', '1.0.0-rc1', '1.0.0', '1.0.0-r1']
        keys = [updates.version_key(v) for v in order]
        self.assertEqual(keys, sorted(keys))
        self.assertEqual(len(set(keys)), len(keys))
        self.assertEqual(updates.version_name('1.0.0-rc2-r3'), '1.0.0.0.3')
        self.assertEqual((updates.version_name('v1.0.0'), updates.version_name('1.0.0-r10'), updates.version_name('0.6.206-public')),
                         ('1.0.0', '1.0.0.0.10', '0.6.206'))
        with self.assertRaises(updates.fs.FilesystemError):
            updates.version_name('')

    def test_a_failed_check_is_said_as_text_and_boot_errors_keep_the_recovery_half(self):
        # 2026-11-14 review: urllib's HTTPError carries the status as a number in .code.
        import urllib.error
        self.assertEqual(updates.error_code(urllib.error.HTTPError('u', 403, 'rate limit', {}, None)), 'HTTP_403')
        self.assertEqual(updates.error_code(OSError(5, 'eio')), 'UPDATE_UNAVAILABLE')
        self.assertEqual(updates.error_code(updates.fs.FilesystemError('X_CODE', 'm')), 'X_CODE')
        context = updates.fs.FixtureContext(self.root)
        with mock.patch.object(updates, 'latest_recovery', side_effect=urllib.error.HTTPError('u', 404, 'gone', {}, None)), \
                mock.patch('distro.network_joined', return_value=True):
            found = updates.check(context)
        self.assertEqual((found['recovery']['error'], found['recovery']['newer']), ('HTTP_404', False))
        # BOOT that cannot be read: the recovery's half stays, BOOT is not taken for Android.
        with mock.patch.object(updates, 'boot_state', side_effect=OSError(5, 'Input/output error')), \
                mock.patch('distro.network_joined', return_value=True):
            found = updates.check(context)
        self.assertEqual((found['recovery']['newer'], found['boot']['kind'], found['boot']['error']), (True, 'unknown', 'IO_ERROR'))
        with mock.patch('distro.boot_identity', side_effect=updates.fs.FilesystemError('SHORT_READ', 'short')):
            self.assertEqual(updates.boot_state(context)['kind'], 'unknown')

    def test_a_newer_recovery_is_offered_and_an_older_one_is_not(self):
        code, found = self.call('check')
        self.assertEqual((code, found['recovery']['installed'], found['recovery']['newer']), (0, '0.6.199', True))
        self.config['recovery_version'] = '0.6.205'
        self.write()
        self.assertFalse(self.call('check')[1]['recovery']['newer'])

    def test_a_beta_is_offered_only_when_asked(self):
        # #24 (2026-12-01): updates to beta versions from the recovery itself
        self.config['recovery_version'] = '1.1.0-beta60'
        self.release(recovery_image(), '1.0.9')                       # the newest stable release: older
        beta = recovery_image()
        name = 'recovery-a22x-1.1.0-beta61.img'
        (self.root / 'downloads' / name).write_bytes(beta)
        self.config['recovery_beta_release'] = {'version': 'v1.1.0-beta61', 'file': name, 'url': 'https://example.invalid/' + name,
                                                'size': len(beta), 'sha256': hashlib.sha256(beta).hexdigest(), 'prerelease': True}
        self.write()
        self.assertFalse(self.call('check')[1]['recovery']['newer'])
        code, found = self.call('check', '--beta')
        self.assertEqual((code, found['recovery']['newer'], found['recovery']['latest']['version'], found['recovery']['beta']),
                         (0, True, 'v1.1.0-beta61', True))
        code, done = self.call('fetch', '--what', 'recovery', '--sha256', self.config['recovery_beta_release']['sha256'], '--beta')
        self.assertEqual(code, 0, done)

    def test_the_newest_release_of_any_kind_is_picked_by_version(self):
        import root
        from unittest import mock
        digest = lambda c: 'sha256:' + c * 64
        def asset(name, c):
            return {'name': name, 'digest': digest(c), 'size': 41943040, 'browser_download_url': 'https://example.invalid/' + name}
        releases = [
            {'tag_name': 'v1.2.0-beta1', 'draft': True, 'assets': [asset('recovery-a22x-1.2.0-beta1.img', 'a')]},
            {'tag_name': 'v1.1.0-beta61', 'prerelease': True, 'assets': [asset('recovery-a22x-1.1.0-beta61-ili7807s-test.img', 'b'),
                                                                          asset('recovery-a22x-1.1.0-beta61.img', 'c')]},
            {'tag_name': 'v1.0.9', 'assets': [asset('recovery-a22x-1.0.9.img', 'd')]},
            {'tag_name': 'v1.1.0-beta60', 'prerelease': True, 'assets': [asset('recovery-a22x-1.1.0-beta60-ili7807s-test.img', 'e')]}]
        reply = mock.MagicMock()
        reply.__enter__.return_value.read.return_value = json.dumps(releases).encode()
        with mock.patch.object(root.urllib.request, 'urlopen', return_value=reply), mock.patch.object(root, 'tls_context', return_value=None):
            best = root.newest('owner/repo', updates.ASSET_BETA, updates.version_key)
        self.assertEqual((best['version'], best['file'], best['sha256'], best['prerelease']),
                         ('v1.1.0-beta61', 'recovery-a22x-1.1.0-beta61.img', 'c' * 64, True))
        self.assertIsNone(updates.ASSET.match('recovery-a22x-1.1.0-beta61.img'))
        self.assertIsNone(updates.ASSET_BETA.match('recovery-a22x-1.1.0-beta61-ili7807s-test.img'))

    def test_without_wifi_the_answer_comes_at_once(self):
        self.config['offline'] = True
        self.write()
        code, found = self.call('check')
        self.assertEqual((code, found['recovery']['error'], found['recovery']['newer'], found['recovery']['installed']),
                         (0, 'NO_NETWORK', False, '0.6.199'))

    def test_the_linux_boot_is_offered_only_over_an_older_release(self):
        self.config['linux_boot_release'] = {'sha256': 'ab' * 32, 'release': '7.2.0-a22x+', 'url': 'https://example.invalid/boot.img',
                                             'size': 33554432, 'version': 'v147'}
        self.config['linux_boot_older_sha256'] = [BOOT_SHA]
        self.write()
        boot_now = self.call('check')[1]['boot']
        self.assertEqual((boot_now['kind'], boot_now['state'], boot_now['newer']), ('linux', 'older', True))
        self.config['linux_boot_older_sha256'] = []
        self.write()
        self.assertEqual(self.call('check')[1]['boot']['state'], 'own')
        self.config['android_boot'] = True
        self.write()
        self.assertEqual(self.call('check')[1]['boot'], {**self.call('check')[1]['boot'], 'kind': 'android', 'newer': False})

    def test_an_update_is_fetched_beside_usb_files_and_the_terminal_but_not_a_backup(self):
        # #15 (2026-12-01): «Before updating the recovery, I had to stop MTP», «I have to kill the terminal»
        import fcntl
        sha = self.config['recovery_release']['sha256']
        lock = os.open(self.root / '.operation.lock', os.O_RDWR | os.O_CREAT | os.O_CLOEXEC, 0o600)
        self.addCleanup(os.close, lock)
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)   # a backup's: the lease to itself
        self.assertEqual(self.call('fetch', '--what', 'recovery', '--sha256', sha)[1]['error']['code'], 'OPERATION_BUSY')
        fcntl.flock(lock, fcntl.LOCK_SH | fcntl.LOCK_NB)   # the terminal's or a share's
        code, done = self.call('fetch', '--what', 'recovery', '--sha256', sha)
        self.assertEqual(code, 0, done)
        self.assertEqual(hashlib.sha256((self.root / 'cache' / done['path'].lstrip('/')).read_bytes()).hexdigest(), sha)
        state = self.root / '.usb-files'
        state.mkdir()
        (state / 'state.json').write_text(json.dumps({'state': 'active', 'mode': 'fixture', 'exports': [{'id': 'sdcard-p1'}, {'id': 'internal'}]}))
        self.assertEqual(self.call('fetch', '--what', 'recovery', '--sha256', sha)[0], 0)

    def test_a_fetched_recovery_waits_on_cache_for_flash_a_partition(self):
        sha = self.config['recovery_release']['sha256']
        code, done = self.call('fetch', '--what', 'recovery', '--sha256', sha)
        self.assertEqual(code, 0, done)
        self.assertEqual((done['volume'], done['target'], done['path']), ('cache', 'recovery', '/a22x-recovery/updates/recovery-0.6.201.img'))
        self.assertEqual(hashlib.sha256((self.root / 'cache' / done['path'].lstrip('/')).read_bytes()).hexdigest(), sha)
        # A newer release only after the next check; an image for another phone is never kept.
        self.assertEqual(self.call('fetch', '--what', 'recovery', '--sha256', '0' * 64)[1]['error']['code'], 'UPDATE_CHANGED')
        self.release(recovery_image(fdt('Redmi', ['xiaomi,camellia', 'mediatek,mt6833'])), '0.6.202')
        code, refused = self.call('fetch', '--what', 'recovery', '--sha256', self.config['recovery_release']['sha256'])
        self.assertEqual((code, refused['error']['code']), (2, 'BOOT_OTHER_PHONE'))
        self.assertFalse((self.root / 'cache/a22x-recovery/updates/recovery-0.6.202.img').exists())
        # 2026-11-12 review: an older download goes when a newer one is fetched (cache was left read-only
        # and nothing was ever removed).
        self.release(recovery_image(), '0.6.203')
        code, done = self.call('fetch', '--what', 'recovery', '--sha256', self.config['recovery_release']['sha256'])
        self.assertEqual(code, 0, done)
        self.assertEqual(sorted(p.name for p in (self.root / 'cache/a22x-recovery/updates').glob('recovery-*.img')), ['recovery-0.6.203.img'])
        # 2026-11-14 review: a revision is no part of the patch number in the file name, and the
        # rule of the start (keep the newest) decides; a download is never removed for an older one.
        self.release(recovery_image(), '0.6.203-r10')
        code, done = self.call('fetch', '--what', 'recovery', '--sha256', self.config['recovery_release']['sha256'])
        self.assertEqual((code, done['path']), (0, '/a22x-recovery/updates/recovery-0.6.203.0.10.img'))
        self.assertEqual(sorted(p.name for p in (self.root / 'cache/a22x-recovery/updates').glob('recovery-*.img')), ['recovery-0.6.203.0.10.img'])
        self.release(recovery_image(), '0.6.203')
        code, done = self.call('fetch', '--what', 'recovery', '--sha256', self.config['recovery_release']['sha256'])
        self.assertEqual(code, 0, done)
        self.assertEqual(sorted(p.name for p in (self.root / 'cache/a22x-recovery/updates').glob('recovery-*.img')),
                         ['recovery-0.6.203.0.10.img', 'recovery-0.6.203.img'])


if __name__ == '__main__':
    unittest.main()
