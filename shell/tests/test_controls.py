#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Desktop quick-settings contracts, including private worker IPC."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import controls


class DeviceControls(unittest.TestCase):
    def setUp(self):
        self.backend = controls.Controls()

    def test_battery_query_can_start_upower_at_login(self):
        path = "/org/freedesktop/UPower/devices/DisplayDevice"
        variant = controls.GLib.Variant
        flags = controls.Gio.DBusCallFlags
        properties = {"IsPresent": variant("b", True), "Type": variant("u", 2),
                      "Percentage": variant("d", 75.0), "State": variant("u", 1)}
        with patch.object(self.backend, "system_bus") as bus:
            call = bus.return_value.call_sync
            call.side_effect = [variant("(o)", (path,)), variant("(a{sv})", (properties,))]
            self.assertEqual(self.backend.battery(), {"percent": 75, "charging": True})
        query, read = (item.args for item in call.call_args_list)
        self.assertEqual((query[0], query[3], query[6]), (controls.POWER, "GetDisplayDevice", flags.NONE))
        self.assertEqual((read[0], read[1], read[6]), (controls.POWER, path, flags.NO_AUTO_START))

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

    def test_external_brightness_follows_focused_edid_and_rejects_replaced_target(self):
        monitor = controls.monitor_light
        row = (1, 0, 0, "Test", "Desktop monitor", "", 0, "edid-one", 0)
        values = []
        def call(method, params):
            if method == "ListDetected": return 1, [row]
            if method == "GetVcp": return 23, 80, ""
            values.append(params.unpack())
            return ()
        with patch.object(monitor, "focused_edid", return_value="edid-one"), patch.object(monitor, "call", side_effect=call):
            light = monitor.read()
            self.assertEqual((light["model"], light["percent"]), ("Desktop monitor", 29))
            with patch.object(self.backend, "light", return_value=light):
                self.backend.change(["brightness", "41", light["device"]])
                with patch.object(monitor, "focused_edid", return_value="edid-two"):
                    with self.assertRaises(ValueError): self.backend.change(["brightness", "42", light["device"]])
        self.assertEqual(values, [(-1, "edid-one", 16, 33, 0)])

    def test_suspend_rechecks_active_seat_and_our_pre_sleep_inhibitor(self):
        uid = os.getuid()
        slot = {"Active": True, "Seat": ("seat0", "/seat"), "Remote": False}
        holds = [("sleep", "swayidle", "lock before sleep", "delay", uid, 123)]
        writes = []
        permission = "challenge"
        def call(service, path, interface, method, params=None, *, write=False):
            self.assertEqual((service, path, interface), (controls.LOGIN, "/org/freedesktop/login1", controls.LOGIN+".Manager"))
            if method == "ListInhibitors": return (holds,)
            if method == "CanSuspend": return (permission,)
            self.assertTrue(write)
            writes.append((method, params.unpack()))
        env = {"MAINLINE_SHELL_SESSION": "1", "MAINLINE_SHELL_NESTED": "0", "MAINLINE_SHELL_IDLE_PID": "123"}
        with patch.dict(os.environ, env), patch.object(self.backend, "properties", return_value=slot), patch.object(self.backend, "call", side_effect=call):
            self.assertEqual(self.backend.sleep(), {"authorization": "challenge"})
            self.backend.change(["sleep", "suspend"])
            with patch.dict(os.environ, {"MAINLINE_SHELL_NESTED":"1"}):
                self.assertIsNone(self.backend.sleep())
            permission = "no"
            with self.assertRaises(ValueError): self.backend.change(["sleep", "suspend"])
            permission = "yes"
            slot["Remote"] = True
            self.assertIsNone(self.backend.sleep())
            slot["Remote"] = False
            holds[0] = ("sleep", "other", "lock", "delay", uid, 122)
            with self.assertRaises(ValueError): self.backend.change(["sleep", "suspend"])
        self.assertEqual(writes, [("Suspend", (True,))])

    def test_system_power_rechecks_seat_and_interactive_authorization(self):
        session = {"Seat": ("seat0", "/seat"), "Active": True, "Remote": False}
        writes = []
        def call(service, path, interface, method, params=None, *, write=False):
            if method == "CanReboot": return ("challenge",)
            if method == "CanPowerOff": return ("no",)
            writes.append((method, params.unpack(), write))
        with socket.socket(socket.AF_UNIX) as compositor:
            import tempfile
            with tempfile.TemporaryDirectory() as work:
                name = str(Path(work) / "sway.sock")
                compositor.bind(name)
                env = {"MAINLINE_SHELL_SESSION": "1", "MAINLINE_SHELL_NESTED": "0", "SWAYSOCK": name}
                with patch.dict(os.environ, env), patch.object(self.backend, "properties", return_value=session), \
                     patch.object(self.backend, "call", side_effect=call):
                    self.assertEqual(self.backend.power(), {"logout": True, "restart": True, "off": False})
                    self.backend.change(["power", "restart"])
                    with self.assertRaises(ValueError): self.backend.change(["power", "off"])
                    session["Remote"] = True
                    with self.assertRaises(ValueError): self.backend.change(["power", "restart"])
                    with patch.dict(os.environ, {"MAINLINE_SHELL_NESTED":"1"}):
                        self.assertEqual(self.backend.power(), {"logout": True})
                    with patch.dict(os.environ, {"MAINLINE_SHELL_SESSION":"0"}):
                        with self.assertRaises(ValueError): self.backend.change(["power", "logout"])
        self.assertEqual(writes, [("Reboot", (True,), True)])

    def test_switch_user_requires_live_seat_and_completed_lock(self):
        seat = "/org/freedesktop/DisplayManager/Seat3"
        login = {"Active": True, "Remote": False, "Seat": ("seat3", "/seat3")}
        capability = {"CanSwitch": True}
        actions = []

        def properties(service, path, interface):
            if service == controls.LOGIN:
                return login
            self.assertEqual((service, path, interface), (controls.DISPLAY_MANAGER, seat, controls.DISPLAY_MANAGER + ".Seat"))
            return capability

        def call(service, path, interface, method, params=None, *, write=False):
            if write:
                self.assertEqual((service, path), (controls.DISPLAY_MANAGER, seat))
                actions.append(method)
            return ("yes",)

        with tempfile.TemporaryDirectory() as work, socket.socket(socket.AF_UNIX) as compositor:
            name = str(Path(work) / "sway.sock")
            compositor.bind(name)
            env = {"MAINLINE_SHELL_SESSION": "1", "MAINLINE_SHELL_NESTED": "0", "SWAYSOCK": name,
                   "XDG_SEAT": "seat3", "XDG_SEAT_PATH": seat}
            with patch.dict(os.environ, env), patch.object(self.backend, "properties", side_effect=properties), \
                 patch.object(self.backend, "call", side_effect=call), patch.object(controls.shutil, "which", return_value="/bin/swaylock"), \
                 patch.object(controls, "lock", side_effect=lambda: actions.append("lock")):
                self.backend.change(["power", "switch"])
                self.assertEqual(actions, ["lock", "SwitchToGreeter"])
                with patch.object(controls, "lock", side_effect=controls.ShellError("LOCK_FAILED", "Lock failed")):
                    with self.assertRaises(controls.ShellError): self.backend.change(["power", "switch"])
                capability["CanSwitch"] = False
                with self.assertRaises(ValueError): self.backend.change(["power", "switch"])
                capability["CanSwitch"] = True
                for override in ({"XDG_SEAT": "seat0"}, {"MAINLINE_SHELL_NESTED": "1"}):
                    with patch.dict(os.environ, override), self.assertRaises(ValueError):
                        self.backend.change(["power", "switch"])
                self.assertEqual(actions, ["lock", "SwitchToGreeter"])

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
