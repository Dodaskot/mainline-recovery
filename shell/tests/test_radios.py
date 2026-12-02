#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the shell's radio worker against NetworkManager and BlueZ on a private bus."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from gi.repository import Gio, GLib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "shell"))
from bluez import ADAPTER, AGENT_PATH, DEVICE as BT_DEVICE, SERVICE as BLUEZ
from wireless import AP, DEVICE, MANAGER, NM, PROFILE, WIRELESS

WLAN = MANAGER + "/Devices/1"
BSS = MANAGER + "/AccessPoint/1"
ACTIVE = MANAGER + "/ActiveConnection/1"
SAVED = MANAGER + "/Settings/1"
HCI = "/org/bluez/hci0"
MOUSE = HCI + "/dev_09_02_03_04_05_06"
ADDRESS = "09:02:03:04:05:06"
V = GLib.Variant


def service():
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    props = {
        (MANAGER, NM): {"Devices": V("ao", [WLAN]), "WirelessEnabled": V("b", True), "WirelessHardwareEnabled": V("b", True)},
        (WLAN, DEVICE): {"DeviceType": V("u", 2), "Managed": V("b", True), "ActiveConnection": V("o", "/"),
                         "AvailableConnections": V("ao", []), "Ip4Config": V("o", "/")},
        (WLAN, WIRELESS): {"AccessPoints": V("ao", [BSS]), "ActiveAccessPoint": V("o", "/")},
        (BSS, AP): {"Ssid": V("ay", b"Private"), "RsnFlags": V("u", 0x100), "Flags": V("u", 1),
                    "HwAddress": V("s", "00:02:03:04:05:06"), "Strength": V("y", 86), "Frequency": V("u", 5240)},
        (ACTIVE, NM+".Connection.Active"): {"Connection": V("o", SAVED)},
    }
    bt = {HCI: {ADAPTER: {"Powered": V("b", True), "Alias": V("s", "Laptop")}},
          MOUSE: {BT_DEVICE: {"Address": V("s", ADDRESS), "Alias": V("s", "Mouse"), "Adapter": V("o", HCI),
                              "Icon": V("s", "input-mouse"), "Paired": V("b", False), "Connected": V("b", False)}}}
    profile = {}
    agent = ""
    discovery_owner = ""
    calls = []

    def joined(on):
        props[WLAN, DEVICE]["ActiveConnection"] = V("o", ACTIVE if on else "/")
        props[WLAN, WIRELESS]["ActiveAccessPoint"] = V("o", BSS if on else "/")

    def method(_bus, sender, path, interface, name, params, invocation):
        nonlocal profile, agent, discovery_owner
        args = params.unpack()
        calls.append(name)
        # Two identically named entries can occupy the same result slot after a scan.
        if os.environ.get("MAINLINE_TEST_REPLACE_RADIOS") and name == "RequestScan":
            props[BSS, AP]["HwAddress"] = V("s", "00:02:03:04:05:07")
        if os.environ.get("MAINLINE_TEST_REPLACE_RADIOS") and name == "StartDiscovery":
            bt[MOUSE][BT_DEVICE]["Address"] = V("s", "09:02:03:04:05:07")
        if name == "StartDiscovery":
            discovery_owner = sender
        elif name == "StopDiscovery":
            if discovery_owner != sender:
                invocation.return_dbus_error(BLUEZ + ".Error.Failed", "No discovery session owned by this sender")
                return
            discovery_owner = ""
        if name == "GetManagedObjects":
            discovering = False
            if discovery_owner:
                discovering, = bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                             "NameHasOwner", V("(s)", (discovery_owner,)), None,
                                             Gio.DBusCallFlags.NONE, 1500, None).unpack()
            bt[HCI][ADAPTER]["Discovering"] = V("b", discovering)
            return invocation.return_value(V("(a{oa{sa{sv}}})", (bt,)))
        if name == "GetSettings":
            return invocation.return_value(V("(a{sa{sv}})", (profile,)))
        if name == "AddAndActivateConnection":
            values, wlan, ap = args
            assert wlan == WLAN and ap == BSS and bytes(values["802-11-wireless"]["ssid"]) == b"Private"
            assert values["802-11-wireless-security"] == {"key-mgmt": "wpa-psk", "psk": "test-key-only"}
            assert values["connection"]["permissions"] == [f"user:{__import__('pwd').getpwuid(os.getuid()).pw_name}:"]
            profile = {"connection": {"uuid": V("s", "fixture")}, "802-11-wireless": {"ssid": V("ay", b"Private")},
                       "802-11-wireless-security": {"key-mgmt": V("s", "wpa-psk")}}
            props[WLAN, DEVICE]["AvailableConnections"] = V("ao", [SAVED])
            joined(True)
            return invocation.return_value(V("(oo)", (SAVED, ACTIVE)))
        if name == "DeactivateConnection":
            assert args == (ACTIVE,)
            joined(False)
        elif name == "ActivateConnection":
            assert args == (SAVED, WLAN, BSS)
            joined(True)
            return invocation.return_value(V("(o)", (ACTIVE,)))
        elif name == "Delete":
            props[WLAN, DEVICE]["AvailableConnections"] = V("ao", [])
            joined(False)
        elif name == "RegisterAgent":
            assert args == (AGENT_PATH, "DisplayYesNo")
            agent = sender
        elif name == "Pair":
            assert agent == sender
            def confirmed(connection, result):
                try:
                    connection.call_finish(result)
                    bt[MOUSE][BT_DEVICE]["Paired"] = V("b", True)
                    invocation.return_value(None)
                except GLib.Error:
                    invocation.return_dbus_error(BLUEZ + ".Error.Rejected", "Pairing rejected")
            bus.call(agent, AGENT_PATH, BLUEZ + ".Agent1", "RequestConfirmation", V("(ou)", (MOUSE, 348512)),
                     None, Gio.DBusCallFlags.NONE, 15000, None, confirmed)
            return
        elif name in ("Connect", "Disconnect"):
            bt[MOUSE][BT_DEVICE]["Connected"] = V("b", name == "Connect")
        elif name == "RemoveDevice":
            assert args == (MOUSE,)
            del bt[MOUSE]
        invocation.return_value(None)

    def register(path, interface, methods=None):
        keys = props.get((path, interface), {})
        members = [f'<property name="{k}" type="{v.get_type_string()}" access="read"/>' for k,v in keys.items()]
        for name, (inputs, outputs) in (methods or {}).items():
            args = ''.join(f'<arg type="{t}" direction="{direction}"/>' for direction, types in
                           (("in", inputs), ("out", outputs)) for t in types)
            members.append(f'<method name="{name}">{args}</method>')
        xml = '<node><interface name="' + interface + '">' + ''.join(members) + '</interface></node>'
        info = Gio.DBusNodeInfo.new_for_xml(xml).interfaces[0]
        bus.register_object(path, info, method, lambda con,sender,path,iface,k: props[path,iface][k], None)

    register(MANAGER, NM, {"AddAndActivateConnection": (["a{sa{sv}}","o","o"], ["o","o"]),
                           "ActivateConnection": (["o","o","o"], ["o"]), "DeactivateConnection": (["o"], [])})
    register(WLAN, WIRELESS, {"RequestScan": (["a{sv}"], [])})
    for path, iface in ((WLAN,DEVICE), (ACTIVE,NM+".Connection.Active"), (BSS,AP)):
        register(path, iface)
    register(SAVED, PROFILE, {"GetSettings": ([], ["a{sa{sv}}"]), "Delete": ([], [])})
    register("/", "org.freedesktop.DBus.ObjectManager", {"GetManagedObjects": ([], ["a{oa{sa{sv}}}"])})
    register("/org/bluez", BLUEZ+".AgentManager1", {"RegisterAgent": (["o","s"], [])})
    register(HCI, ADAPTER, {"StartDiscovery": ([], []), "StopDiscovery": ([], []), "RemoveDevice": (["o"], [])})
    register(MOUSE, BT_DEVICE, {m: ([], []) for m in ("Pair","Connect","Disconnect","CancelPairing")})
    names = []
    def acquired(_, name):
        names.append(name)
        if len(names) == 2:
            print("ready", flush=True)
    for name in (NM, BLUEZ):
        Gio.bus_own_name_on_connection(bus, name, Gio.BusNameOwnerFlags.NONE, acquired, None)
    GLib.MainLoop().run()


def exercise(ui_binary=None):
    with tempfile.TemporaryDirectory() as work:
        env = dict(os.environ, MAINLINE_SHELL_LIBDIR=str(ROOT/"shell"), DBUS_SYSTEM_BUS_ADDRESS=os.environ["DBUS_SESSION_BUS_ADDRESS"],
                   XDG_RUNTIME_DIR=work, HOME=work, XDG_CONFIG_HOME=work)
        service_process = subprocess.Popen([sys.executable, "-B", __file__, "service"], env=env, stdout=subprocess.PIPE, text=True)
        parent, child = socket.socketpair(type=socket.SOCK_SEQPACKET)
        worker = subprocess.Popen([sys.executable, "-B", ROOT / "shell/controls.py", "--socket"], env=env, stdin=child)
        child.close()
        try:
            assert service_process.stdout.readline().strip() == "ready"
            if ui_binary:
                subprocess.run([ui_binary, "--radios"], env=env, check=True, timeout=30)
                return
            parent.settimeout(8)
            def request(text, error=False):
                parent.send(text.encode())
                reply = json.loads(parent.recv(65536))
                assert bool(reply["error"]) == error, (text.split()[:2], reply["error"])
                return reply.get("radio_page", {})
            def row(page):
                return page["rows"][0]
            wifi = request("radio-page wifi")
            ap = row(wifi)
            assert ap["ssid"] == "Private" and ap["security"] == "WPA2" and not ap["saved"] and ap["bars"] == 4
            request("wlan scan")
            request("wlan join removed -", error=True)
            after = row(request("wlan join " + ap["target"] + " " + b"test-key-only".hex()))
            assert after["saved"] and after["connected"] and after["target"] != ap["target"]
            after = row(request("wlan disconnect " + after["target"]))
            assert not after["connected"] and after["saved"]
            after = row(request("wlan join " + after["target"] + " -"))
            assert after["connected"]
            fresh = row(request("wlan forget " + after["target"]))
            assert not fresh["saved"] and not fresh["connected"]
            bt = request("radio-page bluetooth")
            address = row(bt)["address"]
            assert row(bt)["kind"] == "mouse" and not row(bt)["paired"]
            def blue(verb, *args, error=False):
                return request(" ".join(["bluez", verb, HCI, *args]), error)
            assert blue("scan")["scanning"]
            assert request("read")["scanning"]
            observer = Gio.bus_get_sync(Gio.BusType.SESSION)
            visible, = observer.call_sync(BLUEZ, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects",
                                          None, None, Gio.DBusCallFlags.NONE, 1500, None).unpack()
            assert visible[HCI][ADAPTER]["Discovering"], "BlueZ lost the caller's discovery session"
            blue("connect", "AA:00:00:00:00:00", error=True)
            blue("pair", address)
            def until(check):
                end = time.monotonic() + 5
                while time.monotonic() < end:
                    value = check(request("read"))
                    if value:
                        return value
                    time.sleep(.025)
                raise AssertionError("Bluetooth transition did not arrive")
            prompt = until(lambda data: data.get("prompt"))
            assert prompt["code"] == "348512" and prompt["kind"] == 1
            blue("answer", "stale", "yes", error=True)
            blue("answer", prompt["token"], "yes")
            until(lambda data: row(data)["paired"])
            assert row(blue("connect", address))["connected"]
            assert not row(blue("disconnect", address))["connected"]
            assert not blue("remove", address)["rows"]
            request("radio-page home")
            print(json.dumps({"private_dbus": True, "physical_radios_changed": False,
                              "wifi": ["AP list", "scan", "stale rejection", "per-user WPA join", "disconnect", "saved join", "forget"],
                              "bluetooth": ["list", "own discovery", "agent confirmation", "stale rejection", "connect", "disconnect", "remove"]}))
        finally:
            parent.close()
            worker.wait(timeout=5)
            service_process.terminate()
            service_process.wait(timeout=5)


if __name__ == "__main__":
    if sys.argv[1:] == ["service"]:
        service()
    elif sys.argv[1:2] == ["private"]:
        exercise(*sys.argv[2:])
    else:
        from private_bus import private_bus
        raise SystemExit(private_bus([sys.executable, "-B", __file__, "private", *sys.argv[1:]]))
