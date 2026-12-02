#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Desktop quick-settings contracts, including private worker IPC."""
import json
from pathlib import Path
import socket
import subprocess
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import controls


class DeviceControls(unittest.TestCase):
    def setUp(self):
        self.backend = controls.Controls()

    def test_wireless_device_and_active_ap(self):
        properties = {
            controls.NM_PATH: {"Devices": ["/wire", "/wlan"], "WirelessEnabled": True, "WirelessHardwareEnabled": True},
            "/wire": {"DeviceType": 1},
            "/wlan": {"DeviceType": 2, "ActiveAccessPoint": "/ap"},
            "/ap": {"Ssid": "Мережа".encode()},
        }
        def read(service, path, interface):
            self.assertEqual(service, controls.NM)
            return properties[path]
        with patch.object(self.backend, "properties", side_effect=read):
            self.assertEqual(self.backend.wifi()["ssid"], "Мережа")
            with patch.object(self.backend, "call") as call:
                self.backend.change(["wifi", "off"])
                args = call.call_args
                self.assertEqual(args.args[:4], (controls.NM, controls.NM_PATH, controls.PROPS, "Set"))
                self.assertEqual(args.args[4].unpack(), (controls.NM, "WirelessEnabled", False))
                self.assertTrue(args.kwargs["write"])
                properties[controls.NM_PATH]["Devices"] = ["/wire"]
                with self.assertRaises(ValueError):
                    self.backend.change(["wifi", "on"])
                call.assert_called_once()

    def test_controller_selection_and_device_ownership(self):
        interfaces = {
            "/bt0": {"org.bluez.Adapter1": {"Powered": False}},
            "/bt1": {"org.bluez.Adapter1": {"Powered": True}},
            "/bt1/dev": {"org.bluez.Device1": {"Adapter": "/bt1", "Connected": True, "Alias": "Headset"},
                         "org.bluez.Battery1": {"Percentage": 14}},
        }
        with patch.object(self.backend, "call", return_value=(interfaces,)):
            self.assertEqual(self.backend.bluetooth(), {"path": "/bt1", "powered": True,
                             "devices": [{"name": "Headset", "battery": 14}]})
            with self.assertRaises(ValueError):
                self.backend.change(["bluetooth", "off", "/bt0"])
            with patch.object(self.backend, "set_property") as write:
                self.backend.change(["bluetooth", "off", "/bt1"])
                write.assert_called_once_with(controls.BLUEZ, "/bt1", "org.bluez.Adapter1", "Powered", False)

    def test_light_binds_logind_write_to_selected_backlight(self):
        with patch.object(self.backend, "light", return_value={"device": "panel", "maximum": 3071}):
            with patch.object(self.backend, "call") as call:
                self.backend.change(["brightness", "41", "panel"])
                self.assertEqual(call.call_args.args[4].unpack(), ("backlight", "panel", 1259))
                for value, device in [("0", "panel"), ("101", "panel"), ("30", "other")]:
                    with self.assertRaises(ValueError):
                        self.backend.change(["brightness", value, device])
                call.assert_called_once()

    def test_worker_session_read_and_bad_request(self):
        parent, child = socket.socketpair(type=socket.SOCK_SEQPACKET)
        with parent, child:
            process = subprocess.Popen([sys.executable, "-B", controls.__file__, "--socket"], stdin=child)
            child.close()
            try:
                parent.settimeout(20)
                for request, failed in [(b"read", False), (b"volume 120", True)]:
                    parent.send(request)
                    result = json.loads(parent.recv(16384))
                    self.assertEqual(bool(result["error"]), failed)
                    self.assertTrue({"sound", "light", "bluetooth", "wifi", "battery"} <= result.keys())
                parent.close()
                self.assertEqual(process.wait(timeout=3), 0)
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=3)


if __name__ == "__main__":
    unittest.main()
