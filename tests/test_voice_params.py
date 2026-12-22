"""voice_params.py (2026-12-23): the phone's own voice files from its vendor, read only, behind a switch.
Every file here is invented; none is Samsung's."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import voice_params as v


def content(name, pad=0):
    return b'<?xml version="1.0"?>\n<AudioParam name="%s">%s</AudioParam>\n' % (name.encode(), b' ' * pad)


@unittest.skipUnless(shutil.which('mke2fs') and shutil.which('debugfs'), 'no e2fsprogs')
class VoiceParams(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='a22x-voice-', dir=os.environ.get('TMPDIR')))
        self.addCleanup(shutil.rmtree, self.root, True)
        self.tree = self.root / 'tree'
        self.audio = self.tree / 'etc/audio_param_cust/audio_param'
        self.audio.mkdir(parents=True)
        (self.tree / 'etc/audio_param').mkdir()
        for n, name in enumerate(v.NAMES):
            (self.audio / (name + '.xml')).write_bytes(content(name, n * 3000))
        # One file is a link to the common version, as on the phone.
        (self.tree / 'etc/audio_param/Volume_AudioParam.xml').write_bytes(content('common'))
        (self.audio / 'Volume_AudioParam.xml').unlink()
        (self.audio / 'Volume_AudioParam.xml').symlink_to('/vendor/etc/audio_param/Volume_AudioParam.xml')
        self.manager = self.root / 'userdata/.a22x-systems'
        self.manager.mkdir(parents=True)
        self.var = self.manager / 'shared/modem/var'
        self.context = types.SimpleNamespace(mode='fixture', root=self.root)

    def image(self):
        path = self.root / 'vendor.img'
        path.unlink(missing_ok=True)
        subprocess.run(['mke2fs', '-q', '-t', 'ext4', '-b', '4096', '-d', str(self.tree), str(path), '4096'], check=True)
        return path

    def give(self, chosen, clean=True):
        return v.give(self.context, self.manager, {'linux_voice_params': chosen}, clean)

    def test_off_reads_and_writes_nothing(self):
        for catalog in ({}, {'linux_voice_params': 'off'}, {'linux_voice_params': True}, {'linux_voice_params': 'yes'}):
            with mock.patch.object(v, 'from_vendor', side_effect=AssertionError('read')):
                self.assertEqual(v.give(self.context, self.manager, catalog, True), 'off')
        self.assertEqual(list(self.manager.iterdir()), [])

    def test_the_files_arrive_whole_and_vendor_is_unchanged(self):
        image = self.image()
        before = hashlib.sha256(image.read_bytes()).digest()
        image.chmod(0o400)
        self.assertEqual(self.give('copy'), 'placed')
        self.assertEqual(hashlib.sha256(image.read_bytes()).digest(), before)
        folder = self.var / 'audio_param'
        self.assertEqual(sorted(p.name for p in folder.iterdir()), sorted(n + '.xml' for n in v.NAMES))
        self.assertEqual((folder / 'Volume_AudioParam.xml').read_bytes(), content('common'))
        self.assertEqual((folder / 'VolumeGainMap_AudioParam.xml').read_bytes(), content('VolumeGainMap_AudioParam', 30000))
        # The modes a22x-system asks of the shared state, and the service of its files.
        self.assertEqual([oct(p.stat().st_mode & 0o777) for p in (self.manager / 'shared', self.manager / 'shared/modem', self.var, folder, next(folder.iterdir()))],
                         ['0o700', '0o700', '0o700', '0o755', '0o644'])
        self.assertFalse((self.var / 'speech-params').exists())  # copied is not switched on
        self.assertEqual(self.give('on'), 'kept')
        self.assertEqual((self.var / 'speech-params').read_text(), 'speaker gains\n')

    def test_a_choice_of_the_owner_stays(self):
        self.image()
        self.give('copy')
        (self.var / 'speech-params').write_text('')
        (self.var / 'audio_param/own').write_text('x')
        self.assertEqual(self.give('on'), 'kept')
        self.assertEqual((self.var / 'speech-params').read_text(), '')
        self.assertTrue((self.var / 'audio_param/own').exists())

    def test_a_system_that_has_not_shared_its_state_yet_loses_nothing(self):
        """Beside an older system the shared place must stay empty until its first start has copied its state."""
        self.image()
        self.assertEqual(self.give('on', clean=False), 'VOICE_PARAMS_LATER')
        self.assertFalse(self.var.exists())
        self.var.mkdir(parents=True)
        self.assertEqual(self.give('on', clean=False), 'VOICE_PARAMS_LATER')
        (self.var / 'network-mode').write_text('30\n')
        self.assertEqual(self.give('on', clean=False), 'placed')
        self.assertEqual((self.var / 'network-mode').read_text(), '30\n')

    def test_other_vendors_are_left_alone(self):
        def missing(): (self.audio / 'SpeechVol_AudioParam.xml').unlink()
        def cut(): (self.audio / 'Speech_AudioParam.xml').write_bytes(b'<AudioParam>')
        def empty(): (self.audio / 'Speech_AudioParam.xml').write_bytes(b'')
        def away():
            (self.audio / 'Speech_AudioParam.xml').unlink()
            (self.audio / 'Speech_AudioParam.xml').symlink_to('/vendor/etc/../../data/x.xml')
        def none(): shutil.rmtree(self.tree / 'etc'), (self.tree / 'etc').mkdir()
        for change, code in ((missing, 'VOICE_PARAMS_ABSENT'), (cut, 'VOICE_PARAMS_UNUSABLE'), (empty, 'VOICE_PARAMS_ABSENT'),
                             (away, 'VOICE_PARAMS_UNUSABLE'), (none, 'VOICE_PARAMS_ABSENT')):
            with self.subTest(change.__name__):
                change()
                self.image()
                self.assertEqual(self.give('on'), code)
                self.assertFalse(self.var.exists())
                if change is not none:
                    (self.audio / 'Speech_AudioParam.xml').unlink(missing_ok=True)
                    for name in ('Speech_AudioParam', 'SpeechVol_AudioParam'):
                        (self.audio / (name + '.xml')).write_bytes(content(name))
        (self.root / 'vendor.img').write_bytes(bytes(1 << 20))
        self.assertEqual(self.give('on'), 'VENDOR_NOT_EXT4')
        (self.root / 'vendor.img').unlink()
        self.assertEqual(self.give('on'), 'FileNotFoundError')

    def test_a_full_disk_leaves_no_half_folder(self):
        self.image()
        with mock.patch.object(v.os, 'fsync', side_effect=OSError(28, 'full')):
            self.assertEqual(self.give('on'), 'OSError')
        self.assertEqual(list(self.var.iterdir()), [])

    def test_the_installation_never_fails_for_them(self):
        import distro as d
        plan = {'binding': {'boot': {}}}
        with mock.patch.object(d, 'install_image_system', return_value={'installed_slot': 'x', 'clean_install': True}), \
                mock.patch.object(d, 'catalog_builtin', return_value={'linux_voice_params': 'on'}), \
                mock.patch.object(d.fs, 'PinnedVolume', side_effect=OSError('gone')):
            self.assertEqual(d.install_image(self.context, plan, True), {'installed_slot': 'x', 'clean_install': True, 'voice_params': 'OSError'})

    def test_this_checkout_ships_them_off(self):
        # Until the trial on the phone (s14-echo) has passed.
        self.assertEqual(v.policy(json.loads((Path(__file__).resolve().parents[1] / 'catalog.json').read_text())), 'off')


if __name__ == '__main__':
    unittest.main()
