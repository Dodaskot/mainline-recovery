#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""System controls for the shared shade. The renderer owns the private socket."""
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys

from gi.repository import Gio, GLib

from bluez import Bluetooth
from common import ShellError
from locker import lock
from wireless import Wireless, ssid_label
import orientation
import monitor_light
from mpris import Mpris

NM = "org.freedesktop.NetworkManager"
NM_PATH = "/org/freedesktop/NetworkManager"
BLUEZ = "org.bluez"
POWER = "org.freedesktop.UPower"
LOGIN = "org.freedesktop.login1"
DISPLAY_MANAGER = "org.freedesktop.DisplayManager"
PROPS = "org.freedesktop.DBus.Properties"
SINK = "@DEFAULT_AUDIO_SINK@"
UNAVAILABLE = (GLib.Error, OSError, ValueError, ShellError, subprocess.SubprocessError)


class Controls:
    def __init__(self):
        self.bus = None
        self.players = Mpris()
        self.wlan = Wireless(self)
        self.bluez = Bluetooth(self)
        self.page = "home"

    def media(self):
        return self.players.snapshot()

    def system_bus(self):
        # BlueZ owns discovery and pairing registrations by D-Bus sender.
        if self.bus is None or self.bus.is_closed():
            self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        return self.bus

    def call(self, service, path, interface, method, params=None, *, write=False, activate=False):
        bus = self.system_bus()
        flags = Gio.DBusCallFlags.NONE if activate else Gio.DBusCallFlags.NO_AUTO_START
        if write:
            flags = Gio.DBusCallFlags.ALLOW_INTERACTIVE_AUTHORIZATION
        return bus.call_sync(service, path, interface, method, params, None, flags,
                             120000 if method in ("Suspend", "Reboot", "PowerOff") else 8000 if write else 1200, None).unpack()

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
                state.update(connected=True, ssid=ssid_label(props.get("Ssid", [])))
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
        # UPower is usually D-Bus-activated and may have no owner at login.
        path = self.call(POWER, "/org/freedesktop/UPower", POWER, "GetDisplayDevice", activate=True)[0]
        props = self.properties(POWER, path, POWER + ".Device")
        if not props.get("IsPresent") or props.get("Type") not in (2, 3):
            return None
        return {"percent": round(props["Percentage"]), "charging": props.get("State") in (1, 4, 5)}

    def sleep(self):
        if (os.environ.get("MAINLINE_SHELL_SESSION") != "1" or os.environ.get("MAINLINE_SHELL_NESTED") != "0"
                or not os.environ.get("MAINLINE_SHELL_IDLE_PID", "").isdecimal()):
            return None
        # The session's own swayidle must hold the delay inhibitor. It acquires
        # the compositor lock at PrepareForSleep, after any interactive Polkit check.
        path = "/org/freedesktop/login1"
        props = self.properties(LOGIN, path + "/session/auto", LOGIN + ".Session")
        if not props.get("Active") or props.get("Remote") or not props.get("Seat", ("",))[0]:
            return None
        inhibitors, = self.call(LOGIN, path, LOGIN + ".Manager", "ListInhibitors")
        pid = int(os.environ["MAINLINE_SHELL_IDLE_PID"])
        if not any("sleep" in what.split(":") and mode == "delay" and uid == os.getuid() and holder == pid
                   for what, _, _, mode, uid, holder in inhibitors):
            return None
        permission, = self.call(LOGIN, path, LOGIN + ".Manager", "CanSuspend")
        return {"authorization": permission} if permission in ("yes", "challenge") else None

    def power(self):
        compositor = os.environ.get("SWAYSOCK")
        if (os.environ.get("MAINLINE_SHELL_SESSION") != "1" or not compositor
                or not Path(compositor).is_socket()):
            return None
        available = {"logout": True}
        if os.environ.get("MAINLINE_SHELL_NESTED") != "0":
            return available
        path = "/org/freedesktop/login1"
        try:
            session = self.properties(LOGIN, path + "/session/auto", LOGIN + ".Session")
            if session.get("Active") and not session.get("Remote") and session.get("Seat", ("",))[0]:
                for action, method in (("restart", "CanReboot"), ("off", "CanPowerOff")):
                    permission, = self.call(LOGIN, path, LOGIN + ".Manager", method)
                    available[action] = permission in ("yes", "challenge")
                # The display manager supplies the seat object for this login.
                seat = os.environ.get("XDG_SEAT_PATH", "")
                if (seat and GLib.Variant.is_object_path(seat)
                        and os.environ.get("XDG_SEAT") == session["Seat"][0]
                        and (shutil.which("swaylock") or shutil.which("gtklock"))):
                    if self.properties(DISPLAY_MANAGER, seat, DISPLAY_MANAGER + ".Seat").get("CanSwitch"):
                        available["switch"] = True
        except UNAVAILABLE:
            pass  # Logging out of this compositor also works without logind.
        return available

    def change_power(self, action):
        if not (self.power() or {}).get(action):
            raise ValueError("This session action is unavailable")
        if action == "logout":
            subprocess.run(["swaymsg", "-q", "exit"], check=True, timeout=5)
        elif action == "switch":
            # Keep applications running behind the acquired compositor lock.
            lock()
            self.call(DISPLAY_MANAGER, os.environ["XDG_SEAT_PATH"], DISPLAY_MANAGER + ".Seat",
                      "SwitchToGreeter", write=True)
        else:
            method = {"restart": "Reboot", "off": "PowerOff"}[action]
            self.call(LOGIN, "/org/freedesktop/login1", LOGIN + ".Manager", method,
                      GLib.Variant("(b)", (True,)), write=True)

    def light(self):
        root = Path("/sys/class/backlight")
        paths = sorted(root.iterdir())
        session = "/org/freedesktop/login1/session/auto"
        props = self.properties(LOGIN, session, LOGIN + ".Session")
        if props.get("Remote") or not props.get("Active") or not props.get("Seat", ("",))[0]:
            return None
        if not paths:
            return monitor_light.read()
        if len(paths) != 1:
            return None
        path = paths[0]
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
        for read in (self.wifi, self.bluetooth, self.battery, self.light, self.sound, self.media, self.rotation, self.sleep, self.power):
            try:
                state[read.__name__] = read()
            except UNAVAILABLE:
                state[read.__name__] = None
        details = self.wlan.networks if self.page == "wifi" else self.bluez.details if self.page == "bluetooth" else None
        if details:
            try:
                state["radio_page"] = dict(details(), page=self.page)
            except UNAVAILABLE as error:
                state["radio_page"] = {"page": self.page, "error": str(error)[:200], "rows": []}
        return state

    def change(self, words):
        if words == ["read"]:
            return
        if len(words) < 2:
            raise ValueError("Incomplete control request")
        key, value, *target = words
        if key == "radio-page" and value in ("home", "wifi", "bluetooth") and not target:
            if self.page == "bluetooth" and value != self.page:
                self.bluez.leave()
            self.page = value
        elif key == "wlan" and self.page == "wifi":
            self.wlan.change(words[1:])
        elif key == "bluez" and self.page == "bluetooth":
            self.bluez.change(words[1:])
        elif key == "rotation" and value in ("on", "off") and not target:
            if not self.rotation():
                raise ValueError("No accelerometer and active built-in display")
            orientation.atomic_json(orientation.config_file(), {"enabled": value == "on"})
        elif key == "power" and value in ("logout", "restart", "off", "switch") and not target:
            self.change_power(value)
        elif words == ["sleep", "suspend"]:
            if not self.sleep():
                raise ValueError("Suspend requires an active local session with pre-sleep locking")
            self.call(LOGIN, "/org/freedesktop/login1", LOGIN + ".Manager", "Suspend",
                      GLib.Variant("(b)", (True,)), write=True)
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
            if state.get("provider") == "ddc":
                monitor_light.write(state["device"], raw)
            else:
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
