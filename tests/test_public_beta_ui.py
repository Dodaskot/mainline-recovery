"""Pinned final UI replacement keeps the qualified image and GPU contents intact."""
import copy
import hashlib
import os
import stat
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_public_beta as builder  # noqa: E402


def executable(machine=183, kind=2, payload=b'new private UI'):
    data = bytearray(64)
    data[:7] = b'\x7fELF\x02\x01\x01'
    struct.pack_into('<HHI', data, 16, kind, machine, 1)
    return bytes(data) + payload


def entry(name, data, mode=0o100755, inode=1):
    return [[inode, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name) + 1, 0], name, data]


class FinalUI(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.path = self.root / 'new-ui'
        self.data = executable()
        self.path.write_bytes(self.data)
        self.path.chmod(0o700)
        self.digest = hashlib.sha256(self.data).hexdigest()

    def test_absent_flags_keep_the_original_cpio_byte_for_byte(self):
        entries = [entry('bin/recovery-ui', b'old UI'), entry('init', b'qualified init', inode=2)]
        before = builder.b.write_cpio(copy.deepcopy(entries))
        self.assertIsNone(builder.ui_overlay_input(None, None))
        self.assertIsNone(builder.overlay_ui(entries, None))
        self.assertEqual(before, builder.b.write_cpio(entries))

    def test_both_flags_are_required(self):
        for path, digest in ((self.path, None), (None, self.digest)):
            with self.subTest(path=path, digest=digest), self.assertRaisesRegex(ValueError, 'supplied together'):
                builder.ui_overlay_input(path, digest)

    def test_cli_rejects_an_unpaired_flag_before_reading_the_base(self):
        cmd = [sys.executable, str(Path(builder.__file__)), '--base', str(self.root / 'missing-base'),
               '--base-sha256', '0' * 64, '--kernel-image', str(self.root / 'missing-kernel'),
               '--modules', str(self.root / 'missing-modules'), '--version', 'test',
               '--output', str(self.root / 'never-created'), '--ui', str(self.path)]
        result = subprocess.run(cmd, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('--ui and --ui-sha256 must be supplied together', result.stderr)
        self.assertNotIn('FileNotFoundError', result.stderr)
        self.assertFalse((self.root / 'never-created').exists())

    def test_wrong_hash_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
            builder.ui_overlay_input(self.path, '0' * 64)
        with self.assertRaisesRegex(ValueError, 'SHA-256 format'):
            builder.ui_overlay_input(self.path, 'sha256:' + self.digest)

    def test_regular_executable_input_is_required(self):
        self.path.chmod(0o600)
        with self.assertRaisesRegex(ValueError, 'must be executable'):
            builder.ui_overlay_input(self.path, self.digest)
        self.path.chmod(0o700)
        link = self.root / 'ui-link'
        link.symlink_to(self.path.name)
        with self.assertRaisesRegex(ValueError, 'regular file'):
            builder.ui_overlay_input(link, self.digest)
        with self.assertRaises((ValueError, OSError)):
            builder.ui_overlay_input(self.root, self.digest)

    def test_fifo_is_rejected_without_waiting_for_a_writer(self):
        fifo = self.root / 'named-pipe'
        os.mkfifo(fifo, 0o700)
        code = 'import sys; sys.path.insert(0,sys.argv[1]); import build_public_beta as b; b.ui_overlay_input(sys.argv[2],sys.argv[3])'
        result = subprocess.run([sys.executable, '-c', code, str(Path(builder.__file__).parent), str(fifo), self.digest],
                                capture_output=True, text=True, timeout=2)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('UI input must be a regular file', result.stderr)

    def test_elf_architecture_class_and_type_are_checked(self):
        wrong = [executable(machine=62), executable(kind=1), b'not an ELF', executable()[:63]]
        class32 = bytearray(executable()); class32[4] = 1; wrong.append(bytes(class32))
        for data in wrong:
            with self.subTest(length=len(data)):
                self.path.write_bytes(data)
                with self.assertRaisesRegex(ValueError, 'aarch64 executable ELF'):
                    builder.ui_overlay_input(self.path, builder.sha(data))
        pie = executable(kind=3)
        self.path.write_bytes(pie)
        self.assertEqual(builder.ui_overlay_input(self.path, builder.sha(pie)), pie)

    def test_final_cpio_has_exact_new_ui_and_preserves_all_gpu_files(self):
        bundle = self.root / 'gpu'
        for name in (*builder.b.GPU_GLASS_FILES, 'lib/libgallium-25.0.7.so'):
            path = bundle / name; path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(executable(payload=name.encode()))
        gpu = builder.b.gpu_glass_files(bundle)
        entries = [entry('bin/recovery-ui', b'qualified old UI'), entry('init', b'qualified init', inode=2)]
        entries += [entry(name, data, mode, i + 3) for i, (name, (data, mode)) in enumerate(sorted(gpu.items()))]
        before = copy.deepcopy(entries)
        change = builder.overlay_ui(entries, builder.ui_overlay_input(self.path, self.digest))
        packed = builder.b.write_cpio(entries)
        unpacked = {name: (fields[1], data) for fields, name, data in builder.b.read_cpio(packed)}
        self.assertEqual(unpacked['bin/recovery-ui'], (0o100755, self.data))
        self.assertEqual(change, {'before': builder.sha(before[0][2]), 'after': self.digest, 'size_bytes': len(self.data)})
        for fields, name, data in before[1:]:
            self.assertEqual(unpacked[name], (fields[1], data), name)
        self.assertEqual(len(gpu), 7)
        self.assertEqual(set(unpacked), {e[1] for e in before})

    def test_missing_duplicate_or_non_executable_base_ui_is_rejected(self):
        for entries in ([], [entry('bin/recovery-ui', b'a'), entry('bin/recovery-ui', b'b', inode=2)],
                        [entry('bin/recovery-ui', b'a', stat.S_IFREG | 0o644)]):
            with self.subTest(entries=len(entries)), self.assertRaises(ValueError):
                builder.overlay_ui(entries, self.data)


if __name__ == '__main__':
    unittest.main()
