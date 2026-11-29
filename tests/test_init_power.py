#!/usr/bin/env python3
"""The power actions of ramdisk/init: what holds the storage lease ends before the checks that need it."""
from pathlib import Path
import unittest

INIT = (Path(__file__).resolve().parents[1] / 'ramdisk/init').read_text()


class PowerActionOrder(unittest.TestCase):
    def test_usb_file_sharing_ends_before_the_checks_of_a_normal_boot(self):
        # #13 (2026-11-29): MTP's lease made install.py boot-check answer OPERATION_BUSY, so a normal reboot was
        # refused as "a backup, restore or installation is still running" until sharing was stopped by hand
        power = INIT[INIT.index('        200|201|202|203)'):]
        stop = power.index('usb_files.py --mode device stop')
        stuck = power.index('usb_files.py --mode device end-stuck')
        install_check = power.index('install.py --mode device boot-check')
        systems_check = power.index('distro.py --device boot-check')
        terminal_stop = power.index('terminal.py --mode device stop')
        self.assertLess(terminal_stop, stop)
        self.assertLess(stop, stuck)
        self.assertLess(stuck, install_check)
        self.assertLess(stuck, systems_check)
        self.assertEqual(power.count('usb_files.py --mode device stop'), 1)


if __name__ == '__main__':
    unittest.main()
