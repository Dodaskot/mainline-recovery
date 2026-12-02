# SPDX-License-Identifier: MIT
"""BlueZ actions and an agent scoped to pairing initiated in the Bluetooth page."""
import secrets
import threading

from gi.repository import Gio, GLib

SERVICE = "org.bluez"
ADAPTER = SERVICE + ".Adapter1"
DEVICE = SERVICE + ".Device1"
AGENT_MANAGER = SERVICE + ".AgentManager1"
AGENT_PATH = "/org/mainline/Shell/Pairing"
AGENT = Gio.DBusNodeInfo.new_for_xml("""<node><interface name="org.bluez.Agent1">
 <method name="Release"/><method name="Cancel"/>
 <method name="RequestConfirmation"><arg type="o" direction="in"/><arg type="u" direction="in"/></method>
 <method name="DisplayPasskey"><arg type="o" direction="in"/><arg type="u" direction="in"/><arg type="q" direction="in"/></method>
 <method name="DisplayPinCode"><arg type="o" direction="in"/><arg type="s" direction="in"/></method>
 <method name="RequestAuthorization"><arg type="o" direction="in"/></method>
 <method name="AuthorizeService"><arg type="o" direction="in"/><arg type="s" direction="in"/></method>
</interface></node>""")


class Bluetooth:
    def __init__(self, controls):
        self.controls = controls
        self.discovery = None
        self.agent_bus = None
        self.loop = None
        self.owner = ""
        self.pairing = None
        self.prompt = None
        self.reply = None
        self.error = ""
        self.mutex = threading.RLock()

    def call(self, path, interface, method, params=None):
        return self.controls.call(SERVICE, path, interface, method, params, write=True)

    def objects(self):
        return self.controls.call(SERVICE, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects")[0]

    def inventory(self):
        objects = self.objects()
        paths = sorted(path for path, obj in objects.items() if ADAPTER in obj)
        if not paths:
            raise ValueError("No Bluetooth adapter")
        path = next((p for p in paths if objects[p][ADAPTER].get("Powered")), paths[0])
        return path, objects[path][ADAPTER], {p: obj for p, obj in objects.items()
                                               if obj.get(DEVICE, {}).get("Adapter") == path}

    def details(self):
        adapter, props, devices = self.inventory()
        rows = []
        for obj in devices.values():
            dev = obj[DEVICE]
            icon = dev.get("Icon", "")
            kind = ("keyboard" if "keyboard" in icon else "mouse" if "mouse" in icon else
                    "phone" if "phone" in icon else "audio" if any(word in icon for word in
                    ("audio", "headset", "headphone", "speaker")) else "other")
            rows.append({"address": dev.get("Address", ""), "name": dev.get("Alias") or dev.get("Address"),
                         "kind": kind, "connected": dev.get("Connected", False), "paired": dev.get("Paired", False),
                         "battery": obj.get(SERVICE + ".Battery1", {}).get("Percentage", 101)})
        rows.sort(key=lambda d: (not d["connected"], not d["paired"], d["name"] or "", d["address"]))
        with self.mutex:
            error, self.error = self.error, ""
            return {"adapter": adapter, "alias": props.get("Alias", ""), "scanning": self.discovery == adapter and props.get("Discovering", True),
                    "rows": rows[:24], "prompt": self.prompt, "error": error}

    def stop_discovery(self):
        if self.discovery:
            path, self.discovery = self.discovery, None
            try:
                self.call(path, ADAPTER, "StopDiscovery")
            except GLib.Error:
                pass

    def change(self, words):
        if len(words) < 2:
            raise ValueError("Incomplete Bluetooth action")
        verb, expected, *args = words
        adapter, props, devices = self.inventory()
        if adapter != expected:
            raise ValueError("Bluetooth controller changed")
        if verb in ("scan", "stop") and not args:
            if verb == "stop":
                self.stop_discovery()
            elif self.discovery != adapter or not props.get("Discovering", True):
                self.stop_discovery()
                self.call(adapter, ADAPTER, "StartDiscovery")
                self.discovery = adapter
            return
        if verb == "answer" and len(args) == 2:
            self.answer(*args)
            return
        if len(args) != 1:
            raise ValueError("No selected Bluetooth device")
        path = next((p for p, obj in devices.items() if obj[DEVICE].get("Address") == args[0]), None)
        if not path:
            raise ValueError("The selected Bluetooth device disappeared")
        if verb == "remove":
            self.call(adapter, ADAPTER, "RemoveDevice", GLib.Variant("(o)", (path,)))
        elif verb in ("connect", "disconnect"):
            self.call(path, DEVICE, "Connect" if verb == "connect" else "Disconnect")
        elif verb == "pair":
            self.pair(path, devices[path][DEVICE].get("Alias") or args[0])
        else:
            raise ValueError("Invalid Bluetooth action")

    def ensure_agent(self):
        bus = self.controls.system_bus()
        owner, = self.controls.call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus", "GetNameOwner", GLib.Variant("(s)", (SERVICE,)))
        if self.agent_bus != bus:
            bus.register_object(AGENT_PATH, AGENT.interfaces[0], self.handle, None, None)
            self.agent_bus = bus
            self.owner = ""
        if self.loop is None:
            # Agent callbacks must run while the worker is waiting for UI requests.
            self.loop = GLib.MainLoop()
            threading.Thread(target=self.loop.run, daemon=True).start()
        if self.owner != owner:
            self.call("/org/bluez", AGENT_MANAGER, "RegisterAgent",
                      GLib.Variant("(os)", (AGENT_PATH, "DisplayYesNo")))
            self.owner = owner
        return bus

    def clear_prompt(self):
        if self.reply:
            self.reply.return_dbus_error("org.bluez.Error.Rejected", "Pairing cancelled")
        self.reply = self.prompt = None

    def leave(self):
        self.stop_discovery()
        with self.mutex:
            pending = self.pairing
            self.clear_prompt()
        if pending:
            try:
                self.call(pending[0], DEVICE, "CancelPairing")
            except GLib.Error:
                pass

    def pair(self, path, name):
        bus = self.ensure_agent()
        with self.mutex:
            if self.pairing:
                raise ValueError("Pairing already in progress")
            self.pairing = (path, name)
        def done(connection, result):
            with self.mutex:
                try:
                    connection.call_finish(result)
                except GLib.Error as exc:
                    self.error = exc.message[:200]
                finally:
                    self.clear_prompt()
                    self.pairing = None
        bus.call(self.owner, path, DEVICE, "Pair", None, None, Gio.DBusCallFlags.NONE, 90000, None, done)

    def handle(self, _bus, sender, _path, _interface, member, parameters, invocation):
        args = parameters.unpack()
        with self.mutex:
            if sender != self.owner:
                invocation.return_dbus_error("org.bluez.Error.Rejected", "Unknown sender")
                return
            if member in ("Cancel", "Release"):
                self.clear_prompt()
                if member == "Release":
                    self.owner = ""
                invocation.return_value(None)
                return
            if not self.pairing or not args or args[0] != self.pairing[0]:
                invocation.return_dbus_error("org.bluez.Error.Rejected", "No matching pairing request")
                return
            if member == "AuthorizeService":
                invocation.return_value(None)
                return
            if member in ("RequestConfirmation", "RequestAuthorization", "DisplayPinCode", "DisplayPasskey"):
                self.clear_prompt()
                display = member.startswith("Display")
                code = (f"{args[1]:06d}" if member in ("RequestConfirmation", "DisplayPasskey") else
                        args[1] if member == "DisplayPinCode" else "")
                self.prompt = {"name": self.pairing[1], "code": code, "token": secrets.token_hex(16),
                               "kind": 2 if display else 1 if code else 3}
                if display:
                    invocation.return_value(None)
                else:
                    self.reply = invocation
            else:
                invocation.return_dbus_error("org.bluez.Error.Rejected", "Unsupported pairing request")

    def answer(self, token, accepted):
        with self.mutex:
            if not self.prompt or token != self.prompt["token"] or accepted not in ("yes", "no"):
                raise ValueError("The pairing request changed")
            if self.reply and accepted == "yes":
                self.reply.return_value(None)
                self.reply = self.prompt = None
                return
            if accepted == "yes":
                raise ValueError("Type the code on the Bluetooth device")
            self.clear_prompt()
            path = self.pairing[0] if self.pairing else None
        if path:
            self.call(path, DEVICE, "CancelPairing")
