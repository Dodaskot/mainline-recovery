# SPDX-License-Identifier: MIT
"""Now-playing metadata and transport for the user's MPRIS session players."""
import hashlib
import json
import os
from urllib.parse import unquote, urlsplit

from gi.repository import Gio, GLib

ROOT = "org.mpris.MediaPlayer2"
PLAYER = ROOT + ".Player"
PATH = "/org/mpris/MediaPlayer2"
DBUS = "org.freedesktop.DBus"
BUS_PATH = "/org/freedesktop/DBus"
PROPS = DBUS + ".Properties"


def call(bus, name, path, interface, method, params=None):
    return bus.call_sync(name, path, interface, method, params, None,
                         Gio.DBusCallFlags.NO_AUTO_START, 1000, None).unpack()


def service_owner(bus, name):
    return call(bus, DBUS, BUS_PATH, DBUS, "GetNameOwner", GLib.Variant("(s)", (name,)))[0]


def properties(bus, owner, interface):
    return call(bus, owner, PATH, PROPS, "GetAll", GLib.Variant("(s)", (interface,)))[0]


class Mpris:
    def __init__(self):
        self.target = None

    def player(self, bus, name):
        owner = service_owner(bus, name)
        player = properties(bus, owner, PLAYER)
        root = properties(bus, owner, ROOT)
        status = player.get("PlaybackStatus")
        if status not in ("Playing", "Paused", "Stopped"):
            raise ValueError("Invalid MPRIS playback status")
        meta = player.get("Metadata", {})
        track = meta.get("mpris:trackid", "")
        control = player.get("CanControl", False)
        seekable = bool(track and track != PATH + "/TrackList/NoTrack" and player.get("CanSeek"))
        title = meta.get("xesam:title", "")
        artists = meta.get("xesam:artist", [])
        identity = root.get("Identity") or name.removeprefix(ROOT + ".")
        # A player process or track replaced under the same well-known name
        # must not receive a gesture that began on the previous card.
        token = hashlib.sha256(json.dumps([name, owner, track, title, artists, meta.get("xesam:url")],
                                          ensure_ascii=True).encode()).hexdigest()
        duration = min(max(0, meta.get("mpris:length", 0) // 1000), 0xffffffff)
        url = urlsplit(meta.get("xesam:url", ""))
        filename = unquote(url.path.rsplit("/", 1)[-1]) if url.scheme == "file" else ""
        state = dict(token=token, title=str(title or filename or identity)[:96],
                     subtitle=", ".join(artists)[:96] or str(identity)[:96],
                     playing=status == "Playing", position=min(max(0, player.get("Position", 0) // 1000), 0xffffffff),
                     duration=duration, unit_rate=player.get("Rate", 1.0) == 1.0 and "Position" in player,
                     previous=bool(control and player.get("CanGoPrevious")),
                     next=bool(control and player.get("CanGoNext")),
                     play=bool(control and player.get("CanPlay") and status != "Playing"),
                     pause=bool(control and player.get("CanPause") and status == "Playing"),
                     seek=bool(control and seekable and duration), raise_player=bool(root.get("CanRaise")))
        return (name, owner, track, status, state)

    def snapshot(self):
        bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        names = call(bus, DBUS, BUS_PATH, DBUS, "ListNames")[0]
        players = []
        own_name = f"{ROOT}.MainlineShell.instance{os.getppid()}"
        for name in sorted(name for name in names if name.startswith(ROOT + ".") and name != own_name):
            try:
                players.append(self.player(bus, name))
            except (GLib.Error, ValueError, TypeError):
                continue  # Disappearing and nonconforming players do not hide the rest.
        previous = self.target[1] if self.target else None
        order = {"Playing": 0, "Paused": 1, "Stopped": 2}
        self.target = min(players, key=lambda p: (order[p[3]], p[1] != previous), default=None)
        return self.target[4] if self.target else None

    def change(self, words):
        if len(words) not in (2, 3) or not self.target:
            raise ValueError("Media player unavailable")
        action, token, *position = words
        bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        name, owner, track, _, state = self.player(bus, self.target[0])
        if token != state["token"] or token != self.target[4]["token"]:
            raise ValueError("Media player or track changed")
        methods = {"play": "Play", "pause": "Pause", "next": "Next", "previous": "Previous",
                   "seek": "SetPosition", "raise_player": "Raise"}
        if action not in methods or not state[action] or bool(position) != (action == "seek"):
            raise ValueError("Media control unavailable")
        params = None
        if action == "seek":
            if not position[0].isdecimal() or int(position[0]) > state["duration"]:
                raise ValueError("Invalid media position")
            params = GLib.Variant("(ox)", (track, int(position[0]) * 1000))
        call(bus, owner, PATH, ROOT if action == "raise_player" else PLAYER, methods[action], params)
