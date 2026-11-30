"""The image builder's check of the glass's GPU renderer (tools/build_decrypt_image.py --gpu-glass)."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_decrypt_image as builder  # noqa: E402


def elf(machine=183, size=4096):
    data = bytearray(size)
    data[:6] = b'\x7fELF\x02\x01'
    struct.pack_into('<H', data, 18, machine)
    return bytes(data)


class GpuGlassBundle(unittest.TestCase):
    def bundle(self, root, extra=None, machine=183, gallium='lib/libgallium-25.0.7.so'):
        for name in (*builder.GPU_GLASS_FILES, gallium, *(extra or ())):
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(elf(machine))
        return root

    def test_the_set_is_taken(self):
        with tempfile.TemporaryDirectory() as temporary:
            found = builder.gpu_glass_files(self.bundle(Path(temporary).resolve()))
        self.assertEqual(sorted(found), sorted('opt/a22x-recovery/gpu/' + name
                                               for name in (*builder.GPU_GLASS_FILES, 'lib/libgallium-25.0.7.so')))
        self.assertEqual(found['opt/a22x-recovery/gpu/glass_gpu'][1], 0o100755)
        self.assertEqual(found['opt/a22x-recovery/gpu/lib/libEGL.so.1'][1], 0o100644)

    def test_another_file_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaises(ValueError):
                builder.gpu_glass_files(self.bundle(Path(temporary).resolve(), extra=('lib/libLLVM.so.22.1',)))

    def test_a_missing_file_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = self.bundle(Path(temporary).resolve())
            (root / 'lib/libdrm.so.2').unlink()
            with self.assertRaises(ValueError):
                builder.gpu_glass_files(root)

    def test_another_architecture_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaises(ValueError):
                builder.gpu_glass_files(self.bundle(Path(temporary).resolve(), machine=62))

    def test_a_link_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = self.bundle(Path(temporary).resolve())
            (root / 'lib/libEGL.so.1').unlink()
            (root / 'lib/libEGL.so.1').symlink_to('libgbm.so.1')
            with self.assertRaises((ValueError, OSError)):
                builder.gpu_glass_files(root)


if __name__ == '__main__':
    unittest.main()
