# SPDX-License-Identifier: MIT
"""NetworkManager access points and per-user Wi-Fi connections for the Wi-Fi page."""
import hashlib
import os
import pwd

from gi.repository import GLib

NM = "org.freedesktop.NetworkManager"
MANAGER = "/org/freedesktop/NetworkManager"
DEVICE = NM + ".Device"
WIRELESS = DEVICE + ".Wireless"
AP = NM + ".AccessPoint"
PROFILE = NM + ".Settings.Connection"


def ssid_label(ssid):
    return "".join(char if char.isprintable() else "�" for char in bytes(ssid).decode("utf-8", "replace"))


def protection(props):
    flags = props.get("RsnFlags", 0) | props.get("WpaFlags", 0)
    if flags & 0x400:
        return "WPA3", "sae"
    if flags & 0x100:
        return ("WPA2" if props.get("RsnFlags", 0) else "WPA"), "wpa-psk"
    if flags & (0x800 | 0x1000):
        return "OWE", "owe"
    if flags & (0x200 | 0x2000):
        return "802.1X", "enterprise"
    return ("WEP", "wep") if props.get("Flags", 0) & 1 else ("Open", "open")


def profile_matches(settings, props, mode):
    wifi = settings.get("802-11-wireless", {})
    sec = settings.get("802-11-wireless-security", {}).get("key-mgmt", "open")
    rsn = props.get("RsnFlags", 0) | props.get("WpaFlags", 0)
    same_method = (sec == mode or (sec == "wpa-psk" and rsn & 0x100)
                   or (mode == "enterprise" and sec in ("wpa-eap", "wpa-eap-suite-b-192", "ieee8021x"))
                   or (mode == "wep" and sec == "none"))
    bssid = wifi.get("bssid", "")
    if not isinstance(bssid, str):
        bssid = ":".join(f"{n:02X}" for n in bssid)
    return (bytes(wifi.get("ssid", ())) == bytes(props.get("Ssid", ())) and same_method
            and (not bssid or bssid.upper() == props.get("HwAddress", "").upper()))


class Wireless:
    def __init__(self, controls):
        self.controls = controls
        self.targets = {}

    def props(self, path, interface):
        return self.controls.properties(NM, path, interface)

    def call(self, path, interface, method, params=None, write=True):
        return self.controls.call(NM, path, interface, method, params, write=write)

    def device(self):
        manager = self.props(MANAGER, NM)
        devices = []
        for path in manager.get("Devices", ()):
            dev = self.props(path, DEVICE)
            if dev.get("DeviceType") == 2 and dev.get("Managed", True):
                devices.append((path, dev))
        if not devices:
            raise ValueError("No managed Wi-Fi adapter")
        return min(devices, key=lambda item: (item[1].get("ActiveConnection", "/") == "/", item[0]))

    def networks(self):
        wlan, dev = self.device()
        radio = self.props(wlan, WIRELESS)
        active = radio.get("ActiveAccessPoint", "/")
        active_connection = dev.get("ActiveConnection", "/")
        current_profile = "/"
        if active_connection != "/":
            current_profile = self.props(active_connection, NM + ".Connection.Active").get("Connection", "/")
        profiles = {}
        for profile in dev.get("AvailableConnections", ()):
            try:
                settings, = self.call(profile, PROFILE, "GetSettings", write=False)
                if "802-11-wireless" in settings:
                    profiles[profile] = settings
            except GLib.Error:
                continue
        self.targets = {}
        rows = {}
        for ap in set(radio.get("AccessPoints", ())):
            try:
                props = self.props(ap, AP)
            except GLib.Error:  # AP disappeared during this scan.
                continue
            ssid = bytes(props.get("Ssid", ()))
            if not 0 < len(ssid) <= 32:
                continue
            name = ssid_label(ssid)
            security, mode = protection(props)
            matches = [p for p, settings in profiles.items() if profile_matches(settings, props, mode)]
            profile = min(matches, key=lambda p: (p != current_profile,
                          -profiles[p]["connection"].get("autoconnect-priority", 0), p), default="/")
            uuid = profiles.get(profile, {}).get("connection", {}).get("uuid", "")
            identity = (wlan, ap, props.get("HwAddress", ""), ssid.hex(), mode, uuid)
            key = hashlib.sha256("\0".join(identity).encode()).hexdigest()
            priority = (ap != active, -props.get("Strength", 0), ap)
            frequency = props.get("Frequency", 0)
            row = {"ssid": name, "ssid_hex": ssid.hex(), "target": key, "security": security,
                   "band": "6 GHz" if frequency >= 5925 else "5 GHz" if frequency >= 4900 else "2.4 GHz",
                   "bars": min(4, (props.get("Strength", 0) + 24)//25), "secure": mode not in ("open", "owe"),
                   "supported": profile != "/" or mode in ("open", "owe", "wpa-psk", "sae"),
                   "connected": ap == active, "saved": profile != "/"}
            self.targets[key] = (wlan, ap, ssid, mode, profile, active_connection, current_profile)
            group = (ssid, mode)
            if group not in rows or priority < rows[group][0]:
                rows[group] = priority, row
        ordered = sorted(rows.values(), key=lambda item: (item[0][0], item[0][1], item[1]["ssid"]))
        address = ""
        if dev.get("Ip4Config", "/") != "/":
            entries = self.props(dev["Ip4Config"], NM + ".IP4Config").get("AddressData", [])
            address = entries[0].get("address", "") if entries else ""
        return {"rows": [r for _, r in ordered[:32]], "address": address, "adapter": wlan}

    def change(self, words):
        verb = words[0] if words else None
        if verb == "scan" and len(words) == 1:
            wlan, _ = self.device()
            self.call(wlan, WIRELESS, "RequestScan", GLib.Variant("(a{sv})", ({},)))
            return
        if len(words) < 2:
            raise ValueError("No selected Wi-Fi network")
        if verb == "hidden" and len(words) == 4:
            wlan, _ = self.device()
            if wlan != words[1]:
                raise ValueError("Wi-Fi adapter changed")
            ssid = bytes.fromhex(words[2])
            if not 0 < len(ssid) <= 32:
                raise ValueError("Invalid hidden network name")
            password = bytes.fromhex(words[3]).decode() if words[3] != "-" else ""
            return self.add(wlan, "/", ssid, "wpa-psk" if password else "open", password, hidden=True)
        self.networks()  # Revalidate AP security, BSSID, controller and selected profile at action time.
        target = self.targets.get(words[1])
        if not target:
            raise ValueError("The selected network changed. Refresh Wi-Fi.")
        wlan, ap, ssid, mode, profile, active, current_profile = target
        if verb in ("disconnect", "forget") and len(words) == 2:
            if active == "/" or ap != self.props(wlan, WIRELESS).get("ActiveAccessPoint"):
                raise ValueError("The selected connection is no longer active")
            if verb == "forget":
                if profile == "/" or profile != current_profile:
                    raise ValueError("The saved connection changed")
                self.call(profile, PROFILE, "Delete")
            else:
                self.call(MANAGER, NM, "DeactivateConnection", GLib.Variant("(o)", (active,)))
            return
        if verb != "join" or len(words) != 3:
            raise ValueError("Invalid Wi-Fi action")
        if profile != "/" and words[2] == "-":
            self.call(MANAGER, NM, "ActivateConnection", GLib.Variant("(ooo)", (profile, wlan, ap)))
            return
        secret = bytes.fromhex(words[2]).decode() if words[2] != "-" else ""
        self.add(wlan, ap, ssid, mode, secret)

    def add(self, wlan, ap, ssid, mode, password, hidden=False):
        if mode not in ("open", "owe", "wpa-psk", "sae"):
            raise ValueError("Configure this authentication method in system network settings")
        if mode in ("wpa-psk", "sae") and not password:
            raise ValueError("This network requires a password")
        if mode in ("open", "owe") and password:
            raise ValueError("The network security changed")
        string = lambda value: GLib.Variant("s", value)
        username = pwd.getpwuid(os.getuid()).pw_name
        settings = {"connection": {"type": string("802-11-wireless"),
                                   "id": string(ssid_label(ssid)),
                                   "permissions": GLib.Variant("as", [f"user:{username}:"])},
                    "802-11-wireless": {"ssid": GLib.Variant("ay", list(ssid)),
                                        "hidden": GLib.Variant("b", hidden)}}
        if mode != "open":
            settings["802-11-wireless-security"] = {"key-mgmt": string(mode)}
            if password:
                settings["802-11-wireless-security"]["psk"] = string(password)
        self.call(MANAGER, NM, "AddAndActivateConnection", GLib.Variant("(a{sa{sv}}oo)", (settings, wlan, ap)))
