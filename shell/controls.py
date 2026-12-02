#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""System controls for the shared shade. The renderer owns the private socket."""
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys

from gi.repository import Gio, GLib

import orientation
from mpris import Mpris

NM = "org.freedesktop.NetworkManager"
NM_PATH = "/org/freedesktop/NetworkManager"
BLUEZ = "org.bluez"
POWER = "org.freedesktop.UPower"
LOGIN = "org.freedesktop.login1"
PROPS = "org.freedesktop.DBus.Properties"
SINK = "@DEFAULT_AUDIO_SINK@"
UNAVAILABLE = (GLib.Error, OSError, ValueError, subprocess.SubprocessError)


class Controls:
    def __init__(self):
        self.players = Mpris()

    def media(self):
        return self.players.snapshot()

    def call(self, service, path, interface, method, params=None, *, write=False):
        bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        flags = Gio.DBusCallFlags.ALLOW_INTERACTIVE_AUTHORIZATION if write else Gio.DBusCallFlags.NO_AUTO_START
        return bus.call_sync(service, path, interface, method, params, None, flags,
                             8000 if write else 1200, None).unpack()

    def properties(self, service, path, interface):
        return self.call(service, path, PROPS, "GetAll", GLib.Variant("(s)", (interface,)))[0]

    def set_property(self, service, path, interface, key, value):
        self.call(service, path, PROPS, "Set",
                  GLib.Variant("(ssv)", (interface, key, GLib.Variant("b", value))), write=True)

    def wifi(self):
        manager = self.properties(NM, NM_PATH, NM)
        devices = []
        for path in manager.get("Devices", []):
            if self.properties(NM, path, NM + ".Device").get("DeviceType") == 2:
                devices.append(path)
        if not devices:
            return None
        state = {"enabled": manager["WirelessEnabled"], "hardware": manager["WirelessHardwareEnabled"],
                 "connected": False, "ssid": ""}
        for path in devices:
            ap = self.properties(NM, path, NM + ".Device.Wireless").get("ActiveAccessPoint", "/")
            if ap != "/":
                props = self.properties(NM, ap, NM + ".AccessPoint")
                state.update(connected=True, ssid=bytes(props.get("Ssid", [])).decode("utf-8", "replace"))
                break
        return state

    def bluetooth(self):
        objects = self.call(BLUEZ, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects")[0]
        adapters = sorted(path for path, obj in objects.items() if BLUEZ + ".Adapter1" in obj)
        if not adapters:
            return None
        # Prefer an active controller. Tie-break by object path across refreshes.
        path = next((p for p in adapters if objects[p][BLUEZ + ".Adapter1"]["Powered"]), adapters[0])
        devices = []
        for interfaces in objects.values():
            device = interfaces.get(BLUEZ + ".Device1", {})
            if device.get("Adapter") == path and device.get("Connected"):
                devices.append({"name": str(device.get("Alias") or "Bluetooth")[:64],
                                "battery": interfaces.get(BLUEZ + ".Battery1", {}).get("Percentage")})
        return {"path": path, "powered": objects[path][BLUEZ + ".Adapter1"]["Powered"], "devices": devices[:24]}

    def battery(self):
        path = self.call(POWER, "/org/freedesktop/UPower", POWER, "GetDisplayDevice")[0]
        props = self.properties(POWER, path, POWER + ".Device")
        if not props.get("IsPresent") or props.get("Type") not in (2, 3):
            return None
        return {"percent": round(props["Percentage"]), "charging": props.get("State") in (1, 4, 5)}

    def light(self):
        root = Path("/sys/class/backlight")
        paths = sorted(root.iterdir())
        # A seat with multiple panels needs explicit panel-to-output mapping.
        if len(paths) != 1:
            return None
        path = paths[0]
        session = "/org/freedesktop/login1/session/auto"
        props = self.properties(LOGIN, session, LOGIN + ".Session")
        if props.get("Remote") or not props.get("Active") or not props.get("Seat", ("",))[0]:
            return None
        maximum = int((path / "max_brightness").read_text())
        if maximum < 1:
            return None
        level = int((path / "brightness").read_text())
        return {"device": path.name, "maximum": maximum, "percent": round(100 * level / maximum)}

    @staticmethod
    def wpctl(*args):
        return subprocess.run(["wpctl", *args], env=dict(os.environ, LC_ALL="C"),
                              capture_output=True, check=True, text=True, timeout=2).stdout.strip()

    def sound(self):
        m = re.fullmatch(r"Volume: ([0-9.]+)( \[MUTED\])?", self.wpctl("get-volume", SINK))
        if not m:
            return None
        return {"percent": round(float(m[1]) * 100), "muted": bool(m[2])}

    def rotation(self):
        return orientation.session_state()

    def snapshot(self):
        state = {}
        for read in (self.wifi, self.bluetooth, self.battery, self.light, self.sound, self.media, self.rotation):
            try:
                state[read.__name__] = read()
            except UNAVAILABLE:
                state[read.__name__] = None
        return state

    def change(self, words):
        if words == ["read"]:
            return
        if len(words) < 2:
            raise ValueError("Incomplete control request")
        key, value, *target = words
        if key == "rotation" and value in ("on", "off") and not target:
            if not self.rotation():
                raise ValueError("No accelerometer and active built-in display")
            orientation.atomic_json(orientation.config_file(), {"enabled": value == "on"})
        elif key == "media":
            self.players.change(words[1:])
        elif key == "wifi" and value in ("on", "off") and not target:
            state = self.wifi()
            if not state or not state["hardware"]:
                raise ValueError("Wi-Fi hardware unavailable")
            self.set_property(NM, NM_PATH, NM, "WirelessEnabled", value == "on")
        elif key == "bluetooth" and value in ("on", "off") and len(target) == 1:
            state = self.bluetooth()
            if not state or state["path"] != target[0]:
                raise ValueError("Bluetooth controller changed")
            self.set_property(BLUEZ, target[0], BLUEZ + ".Adapter1", "Powered", value == "on")
        elif key == "mute" and value in ("on", "off") and not target:
            self.wpctl("set-mute", SINK, "1" if value == "on" else "0")
        elif key == "volume" and value.isdecimal() and 0 <= int(value) <= 100 and not target:
            self.wpctl("set-volume", SINK, value + "%")
        elif key == "brightness" and value.isdecimal() and 1 <= int(value) <= 100 and len(target) == 1:
            state = self.light()
            if not state or state["device"] != target[0]:
                raise ValueError("Backlight changed")
            raw = max(1, (state["maximum"] * int(value) + 50) // 100)
            self.call(LOGIN, "/org/freedesktop/login1/session/auto", LOGIN + ".Session", "SetBrightness",
                      GLib.Variant("(ssu)", ("backlight", target[0], raw)), write=True)
        else:
            raise ValueError("Unknown control or invalid value")


def serve(channel):
    controls = Controls()
    while request := channel.recv(512):
        try:
            controls.change(request.decode("ascii").split())
            error = ""
        except UNAVAILABLE as failure:
            error = str(failure)[:256]
        response = dict(controls.snapshot(), error=error)
        channel.sendall(json.dumps(response, ensure_ascii=False).encode("utf-8"))


if __name__ == "__main__":
    if sys.argv[1:] == ["--socket"] and os.geteuid() != 0:
        with socket.socket(fileno=0) as channel:
            try:
                serve(channel)
            except (BrokenPipeError, ConnectionResetError):
                pass
    else:
        sys.exit("Expected a user-session control socket")
