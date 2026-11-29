#!/usr/bin/env python3
"""tools/a22x-collect.sh started on a computer: it runs itself on the phone through adb (#13, 2026-11-29)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / 'tools/a22x-collect.sh'


@unittest.skipIf(Path('/opt/a22x-recovery').exists(), 'this is the phone')
class OnAComputer(unittest.TestCase):
    def run_script(self, folder, *arguments):
        return subprocess.run(['/bin/sh', str(SCRIPT), *arguments], cwd=folder, capture_output=True, text=True,
                              env={'PATH': str(Path(folder, 'bin')), 'HOME': folder}, timeout=20)

    def test_it_goes_to_the_phone_through_adb(self):
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, 'bin').mkdir()
            adb = Path(folder, 'bin/adb')
            adb.write_text('#!/bin/sh\necho "$*" >> "$HOME/adb.log"\n')
            adb.chmod(0o755)
            result = self.run_script(folder, '20')
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(Path(folder, 'adb.log').read_text().splitlines(), [
                f'push {SCRIPT} /tmp/a22x-collect.sh',
                'shell sh /tmp/a22x-collect.sh 20',
                'pull /tmp/a22x-logs.tar.gz .',
            ])
            self.assertNotIn('FileNotFoundError', result.stdout + result.stderr)

    def test_without_adb_it_says_how_and_collects_nothing(self):
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, 'bin').mkdir()
            before = set(os.listdir('/tmp'))
            result = self.run_script(folder)
            self.assertEqual(result.returncode, 2)
            self.assertIn('adb shell sh /tmp/a22x-collect.sh', result.stderr)
            self.assertFalse({name for name in set(os.listdir('/tmp')) - before if name.startswith('a22x-logs.')})

    def test_a_failed_push_stops_it(self):
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, 'bin').mkdir()
            adb = Path(folder, 'bin/adb')
            adb.write_text('#!/bin/sh\necho "$*" >> "$HOME/adb.log"\n[ "$1" != push ]\n')
            adb.chmod(0o755)
            self.assertEqual(self.run_script(folder).returncode, 1)
            self.assertEqual(Path(folder, 'adb.log').read_text().splitlines(), [f'push {SCRIPT} /tmp/a22x-collect.sh'])


if __name__ == '__main__':
    unittest.main()
