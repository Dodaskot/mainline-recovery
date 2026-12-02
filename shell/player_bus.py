#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Expose the shell's local Player queue on the session bus."""
import os
import socket
import sys
import time

from gi.repository import Gio, GLib

from mpris import ROOT, PATH, PLAYER, PROPS

TRACK = "/org/mainline/Shell/Track/"
METHODS = {"Next": "next", "Previous": "previous", "Pause": "pause", "Play": "play",
           "PlayPause": "toggle", "Stop": "stop"}
FLAGS = {"CanQuit": False, "CanRaise": False, "HasTrackList": False}
ROOT_PROPS = dict(Identity=("s", "Mainline Player"), DesktopEntry=("s", "org.dodaskot.MainlineShell"),
                  SupportedUriSchemes=("as", []), SupportedMimeTypes=("as", []),
                  **{key: ("b", value) for key, value in FLAGS.items()})
PLAYER_TYPES = {"PlaybackStatus": "s", "Rate": "d", "Metadata": "a{sv}", "Volume": "d", "Position": "x",
                "MinimumRate": "d", "MaximumRate": "d", "CanGoNext": "b", "CanGoPrevious": "b",
                "CanPlay": "b", "CanPause": "b", "CanControl": "b", "CanSeek": "b"}


def interface(name, methods, properties):
    result = ''.join(f'<method name="{m}">{args}</method>' for m, args in methods.items())
    for prop, sig in properties.items():
        access = "readwrite" if prop in ("Rate", "Volume") else "read"
        result += f'<property name="{prop}" type="{sig}" access="{access}"/>'
    if name == PLAYER:
        result += '<signal name="Seeked"><arg type="x" name="Position"/></signal>'
    return f'<interface name="{name}">{result}</interface>'


def arguments(*types):
    return ''.join(f'<arg type="{t}" direction="in"/>' for t in types)


XML = "<node>" + interface(ROOT, {"Quit": "", "Raise": ""}, {k: v[0] for k, v in ROOT_PROPS.items()}) + interface(
    PLAYER, {**dict.fromkeys(METHODS, ""), "Seek": arguments("x"), "SetPosition": arguments("o", "x"),
             "OpenUri": arguments("s")}, PLAYER_TYPES) + "</node>"


class PlayerBus:
    def __init__(self, channel):
        self.socket = channel
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        self.loop = GLib.MainLoop()
        self.stamp = time.monotonic()
        self.track = 0
        self.props = dict(PlaybackStatus="Stopped", Rate=1., MinimumRate=1., MaximumRate=1.,
                          Metadata={}, Volume=1., Position=0, CanControl=True, CanSeek=False,
                          CanPlay=False, CanPause=False, CanGoNext=False, CanGoPrevious=False)
        self.info = Gio.DBusNodeInfo.new_for_xml(XML)
        for iface in self.info.interfaces:
            self.bus.register_object(PATH, iface, self.method, self.get_prop, self.set_prop)
        name = f"{ROOT}.MainlineShell.instance{os.getppid()}"
        self.owner = Gio.bus_own_name_on_connection(self.bus, name, Gio.BusNameOwnerFlags.NONE, None, None)

    def send(self, command, argument=0):
        self.socket.send(f"{command} {self.track} {argument}".encode())

    def position(self):
        value = self.props["Position"]
        if self.props["PlaybackStatus"] == "Playing":
            value += int((time.monotonic() - self.stamp) * 1_000_000)
        duration = self.props["Metadata"].get("mpris:length")
        return min(value, duration.unpack()) if duration else value

    def method(self, conn, sender, path, iface, method, params, invocation):
        args = params.unpack()
        try:
            if iface != PLAYER:
                raise ValueError("Unsupported player operation")
            if method == "SetPosition" and args[0] != TRACK + str(self.track):
                pass  # The MPRIS standard ignores SetPosition on an old track.
            elif method in ("SetPosition", "Seek") and self.props["CanSeek"]:
                duration = self.props["Metadata"]["mpris:length"].unpack()
                target = args[-1] if method == "SetPosition" else self.position() + args[0]
                if method == "Seek" and target > duration:
                    self.send("next")
                elif target <= duration:
                    self.send("seek", max(0, target) // 1000)
            elif method in METHODS and self.track:
                self.send(METHODS[method])
            else:
                raise ValueError("Unsupported player operation")
            invocation.return_value(None)
        except (ValueError, OSError) as exc:
            invocation.return_dbus_error("org.freedesktop.DBus.Error.NotSupported", str(exc))

    def get_prop(self, conn, sender, path, iface, key):
        if iface == ROOT:
            return GLib.Variant(*ROOT_PROPS[key])
        return GLib.Variant(PLAYER_TYPES[key], self.position() if key == "Position" else self.props[key])

    def set_prop(self, conn, sender, path, iface, key, value):
        if iface == PLAYER and key == "Volume":
            self.send("volume", min(100, max(0, round(value.unpack() * 100))))
            return True
        return iface == PLAYER and key == "Rate" and value.unpack() == 1.

    def incoming(self, channel, condition):
        packet = self.socket.recv(4096)
        if not packet:
            self.loop.quit()
            return False
        head, title, artist = packet.decode("utf-8", "replace").split("\n", 2)
        track, playing, pos, duration, prev, nxt, volume, seeked = map(int, head.split())
        metadata = {}
        if track:
            metadata = {"mpris:trackid": GLib.Variant("o", TRACK + str(track)),
                        "xesam:title": GLib.Variant("s", title), "xesam:artist": GLib.Variant("as", [artist])}
            if duration:
                metadata["mpris:length"] = GLib.Variant("x", duration * 1000)
        updates = dict(PlaybackStatus="Playing" if playing == 1 else ("Paused" if track and playing == 0 else "Stopped"),
                       Metadata=metadata, CanPlay=bool(track), CanPause=bool(track), CanSeek=bool(duration),
                       CanGoPrevious=bool(prev), CanGoNext=bool(nxt), Volume=volume / 100.)
        changed = {key: GLib.Variant(PLAYER_TYPES[key], value) for key, value in updates.items()
                   if self.props[key] != value}
        self.track = track
        self.props.update(updates, Position=pos * 1000)
        self.stamp = time.monotonic()
        if changed:
            self.bus.emit_signal(None, PATH, PROPS, "PropertiesChanged",
                                 GLib.Variant("(sa{sv}as)", (PLAYER, changed, [])))
        if seeked:
            self.bus.emit_signal(None, PATH, PLAYER, "Seeked", GLib.Variant("(x)", (pos * 1000,)))
        return True

    def run(self):
        GLib.io_add_watch(self.socket.fileno(), GLib.PRIORITY_DEFAULT, GLib.IO_IN | GLib.IO_HUP, self.incoming)
        self.loop.run()


if __name__ == "__main__" and sys.argv[1:] == ["--socket"] and os.geteuid() != 0:
    with socket.socket(fileno=0) as sock:
        try:
            PlayerBus(sock).run()
        except (BrokenPipeError, ConnectionResetError, GLib.Error) as error:
            print("Mainline Player MPRIS:", error, file=sys.stderr)
