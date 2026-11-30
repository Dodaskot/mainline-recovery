"""logkeep.py: the recovery's logs kept on a removable volume mounted for writing (2026-11-30, #19)."""
import fcntl
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import logkeep  # noqa: E402


class Keep(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.run_dir, self.card, self.lock = root / 'run', root / 'card', root / 'lock'
        (self.run_dir / 'media').mkdir(parents=True)
        self.card.mkdir()
        (self.run_dir / 'boot.json').write_text(json.dumps({'boot_id': '0220bd73-3b36-4218-af97-e36f8b99c542'}))
        (self.run_dir / 'ui.log').write_bytes(b'x' * (logkeep.TAIL + 10) + b'\nlast line\n')
        (self.run_dir / 'media' / 'bluealsa.log').write_bytes(b'device 3C:B0:ED:D3:3C:C6 connected\n')

    def tearDown(self):
        self.tmp.cleanup()

    def save(self, **kw):
        return logkeep.save(run=self.run_dir, places=[str(self.card)], lock=self.lock, mode='fixture',
                            state=self.run_dir / 'logkeep.json', kernel=lambda: b'[ 1.0] kernel\n',
                            folder_name='20261130-120000-0220bd73', **kw)

    def test_tails_are_kept_with_addresses_cut(self):
        result = self.save()
        self.assertTrue(result['saved'], result)
        folder = self.card / 'A22xLogs' / '20261130-120000-0220bd73'
        ui = (folder / 'ui.log').read_bytes()
        self.assertEqual(len(ui), logkeep.TAIL)
        self.assertTrue(ui.endswith(b'last line\n'))
        self.assertIn(b'XX:XX:XX:XX:XX:C6', (folder / 'media-bluealsa.log').read_bytes())
        self.assertEqual((folder / 'dmesg.txt').read_bytes(), b'[ 1.0] kernel\n')
        self.assertEqual(self.save()['reason'], 'unchanged')

    def test_a_volume_in_exclusive_use_is_left_alone(self):
        fd = os.open(self.lock, os.O_RDWR | os.O_CREAT, 0o600)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            result = self.save()
        finally:
            os.close(fd)
        self.assertFalse(result['saved'])
        self.assertTrue(result['reason'].startswith('storage busy'))
        self.assertFalse((self.card / 'A22xLogs').exists())

    def test_only_the_newest_starts_stay(self):
        root = self.card / 'A22xLogs'
        for n in range(7):
            (root / f'2026112{n}-000000-0000000{n}').mkdir(parents=True)
        (root / 'notes').mkdir()
        self.save()
        names = sorted(p.name for p in root.iterdir())
        self.assertIn('notes', names)
        self.assertEqual(len([n for n in names if logkeep.OURS.fullmatch(n)]), logkeep.KEEP)
        self.assertIn('20261130-120000-0220bd73', names)
        self.assertEqual(logkeep.previous([str(self.card)], current='20261130-120000-0220bd73').name, '20261126-000000-00000006')

    def test_only_removable_volumes_mounted_for_writing(self):
        info = Path(self.tmp.name) / 'mountinfo'
        info.write_text(
            '30 1 179:65 / /mnt/volumes/sdcard-p1 rw,nosuid - exfat /dev/mmcblk1p1 rw\n'
            '31 1 179:66 / /mnt/volumes/sdcard-p2 ro,nosuid - ext4 /dev/mmcblk1p2 ro\n'
            '32 1 179:54 / /mnt/volumes/userdata rw - ext4 /dev/mmcblk0p54 rw\n'
            '33 1 8:1 / /mnt/volumes/usb\\040p1 rw - vfat /dev/sda1 rw\n')
        self.assertEqual(logkeep.destinations(str(info)), ['/mnt/volumes/sdcard-p1', '/mnt/volumes/usb p1'])

    def test_nothing_mounted_nothing_written(self):
        result = logkeep.save(run=self.run_dir, places=[], lock=self.lock, mode='fixture')
        self.assertFalse(result['saved'])


if __name__ == '__main__':
    unittest.main()
