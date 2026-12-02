#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Companion to the C Player scenario. The C parent keeps pumping its shared UI."""
import os
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from gi.repository import Gio, GLib
import mpris


def check():
    bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    name = f"{mpris.ROOT}.MainlineShell.instance{os.getppid()}"
    def await_props(predicate):
        deadline = time.monotonic() + 4
        last = None
        while time.monotonic() < deadline:
            try:
                last = mpris.properties(bus, name, mpris.PLAYER)
            except GLib.Error as error:
                last = str(error)
            if isinstance(last, dict) and predicate(last):
                return last
            time.sleep(.04)
        raise AssertionError(last)
    state = await_props(lambda p: p["PlaybackStatus"] == "Playing" and p["CanSeek"])
    meta = state["Metadata"]
    assert meta["xesam:title"] == "demo.mkv" and meta["mpris:length"] == 12_000_000, meta
    def send(method, params=None):
        mpris.call(bus, name, mpris.PATH, mpris.PLAYER, method, params)
    send("Pause")
    await_props(lambda p: p["PlaybackStatus"] == "Paused")
    send("SetPosition", GLib.Variant("(ox)", (meta["mpris:trackid"], 2_000_000)))
    await_props(lambda p: abs(p["Position"] - 2_000_000) < 100_000)
    send("SetPosition", GLib.Variant("(ox)", ("/org/test/Stale", 8_000_000)))
    mpris.call(bus, name, mpris.PATH, mpris.PROPS, "Set",
               GLib.Variant("(ssv)", (mpris.PLAYER, "Volume", GLib.Variant("d", .35))))
    await_props(lambda p: p["Volume"] == .35 and abs(p["Position"] - 2_000_000) < 100_000)
    send("Play")
    await_props(lambda p: p["PlaybackStatus"] == "Playing")
    print("PASS external MPRIS client -> Mainline Player metadata, pause/seek/play, stale track and stream gain")


if __name__ == "__main__":
    check()
