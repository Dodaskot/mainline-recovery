# SPDX-License-Identifier: MIT
"""Hardware luminance of the active Sway output through the user's DDC service."""
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from typing import NamedTuple

from gi.repository import Gio, GLib

SERVICE = "com.ddcutil.DdcutilService"
OBJECT = "/com/ddcutil/DdcutilObject"
INTERFACE = "com.ddcutil.DdcutilInterface"
LUMINANCE = 0x10


class Monitor(NamedTuple):
    edid: str
    token: str
    model: str


def call(method, params):
    bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    reply = bus.call_sync(SERVICE, OBJECT, INTERFACE, method, params, None,
                          Gio.DBusCallFlags.NONE, 4000, None).unpack()
    if reply[-2] != 0:
        raise ValueError(f"Display brightness unavailable: {reply[-1]}")
    return reply[:-2]


def focused_edid():
    if not os.environ.get("SWAYSOCK"):
        return None
    outputs = json.loads(subprocess.run(["swaymsg", "-rt", "get_outputs"], check=True,
                         capture_output=True, text=True, timeout=2).stdout)
    selected = [o["name"] for o in outputs if o.get("active") and o.get("focused") and o.get("power", True)]
    if len(selected) != 1 or not re.fullmatch(r"[a-zA-Z0-9_-]+", selected[0]):
        return None
    connected = []
    for path in Path("/sys/class/drm").glob("card[0-9]*-" + selected[0]):
        if (path / "status").read_text().strip() == "connected":
            with (path / "edid").open("rb") as source:
                connected.append(source.read(128))
    if len(connected) == 1 and len(connected[0]) == 128:
        return base64.b64encode(connected[0]).decode("ascii")
    return None


def target():
    edid = focused_edid()
    if not edid:
        return None
    _, monitors = call("ListDetected", GLib.Variant("(u)", (0,)))
    matches = [row for row in monitors if row[0] > 0 and row[7] == edid]
    if len(matches) != 1:
        return None
    return Monitor(edid, "ddc-" + hashlib.sha256(edid.encode()).hexdigest(), matches[0][4])


def read():
    selected = target()
    if not selected:
        return None
    value, maximum, _ = call("GetVcp", GLib.Variant("(isyu)", (-1, selected.edid, LUMINANCE, 0)))
    if not 0 <= value <= maximum or maximum < 1:
        return None
    return {"provider": "ddc", "device": selected.token, "model": selected.model, "maximum": maximum, "percent": round(100 * value / maximum)}


def write(token, value):
    selected = target()
    if not selected or selected.token != token:
        raise ValueError("The focused display changed")
    call("SetVcp", GLib.Variant("(isyqu)", (-1, selected.edid, LUMINANCE, value, 0)))
