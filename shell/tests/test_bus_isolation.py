#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""An outer AT-SPI bus must survive a headless test and a nested Wayland login."""
import json
import os
from pathlib import Path
import shlex
import signal
import socket
import subprocess
import sys
import tempfile
from urllib.parse import unquote

from gi.repository import Gio
from private_bus import private_bus
from test_sway_session import ROOT, wait_for


def bus_state():
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    address, = bus.call_sync("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress",
                             None, None, Gio.DBusCallFlags.NONE, 5000, None).unpack()
    connection = Gio.DBusConnection.new_for_address_sync(
        address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION)
    connection.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus.Peer",
                         "Ping", None, None, Gio.DBusCallFlags.NONE, 3000, None)
    inode = None
    if address.startswith("unix:path="):
        path = Path(unquote(address.removeprefix("unix:path=").split(",")[0]))
        assert Path(os.environ["XDG_RUNTIME_DIR"]) in path.parents, path
        inode = path.stat().st_ino
    return dict(address=address, inode=inode, guid=connection.get_guid())


def child(output, outer_runtime):
    assert os.environ["XDG_RUNTIME_DIR"] != outer_runtime
    assert "AT_SPI_BUS_ADDRESS" not in os.environ
    state = bus_state()
    if os.environ.get("SWAYSOCK"):
        outputs = json.loads(subprocess.check_output(["swaymsg", "-rt", "get_outputs"]))
        state["output"] = next(output["name"] for output in outputs if output["active"])
        assert state["output"].startswith("WL-"), outputs
    output.write_text(json.dumps(state))


def exercise():
    outer_runtime = os.environ["XDG_RUNTIME_DIR"]
    original = bus_state()
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        child_args = [sys.executable, "-B", __file__, "child", str(work / "child.json"), outer_runtime]
        assert private_bus(child_args) == 0
        test_bus = json.loads((work / "child.json").read_text())
        assert bus_state() == original
        (work / "child.json").unlink()

        config = work / "outer.conf"
        config.write_text("output * mode 640x480\nseat seat0 fallback true\n")
        env = dict(os.environ, WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1")
        with subprocess.Popen(["sway", "-c", config], env=env) as outer:
            try:
                def wayland_socket():
                    return next((p.name for p in Path(outer_runtime).glob("wayland-*") if p.is_socket()), None)
                display = wait_for(wayland_socket, "disposable outer Wayland display", outer)
                config = work / "inner.conf"
                config.write_text("seat seat0 fallback true\nexec " + shlex.join(child_args) + "\n")
                env.update(WAYLAND_DISPLAY=display, WLR_BACKENDS="wayland", MAINLINE_SHELL_SESSION_CONFIG=str(config),
                           AT_SPI_BUS_ADDRESS=original["address"])
                session = subprocess.Popen([ROOT / "shell/session/mainline-shell-session"], env=env,
                                           start_new_session=True)
                try:
                    # wlroots 0.17 queues its initial xdg-surface commit and
                    # waits in the local event loop. Connecting a Wayland client
                    # wakes this loop on a quiet headless seat.
                    def nested_display():
                        sockets = Path(outer_runtime).glob("ml-sway.*/wayland-*")
                        return next((p for p in sockets if p.is_socket()), None)
                    endpoint = wait_for(nested_display, "nested Wayland socket", session)
                    with socket.socket(socket.AF_UNIX) as client:
                        client.connect(str(endpoint))
                    wait_for((work / "child.json").is_file, "nested AT-SPI probe", session)
                    ipc = next(endpoint.parent.glob("sway-ipc*.sock"))
                    # Sway may close its IPC connection before replying to exit.
                    subprocess.run(["swaymsg", "-s", ipc, "-q", "exit"], stderr=subprocess.DEVNULL, timeout=3)
                    assert session.wait(timeout=10) == 0
                finally:
                    if session.poll() is None:
                        os.killpg(session.pid, signal.SIGKILL)
                        session.wait()
                nested = json.loads((work / "child.json").read_text())
            finally:
                outer.terminate()
    assert len({original["guid"], test_bus["guid"], nested["guid"]}) == 3
    assert bus_state() == original
    print(json.dumps({"outer": original, "test": test_bus, "nested": nested, "outer_ping_after_exit": True}))


if __name__ == "__main__":
    if sys.argv[1:2] == ["child"]:
        child(Path(sys.argv[2]), sys.argv[3])
    elif sys.argv[1:2] == ["outer"]:
        exercise()
    else:
        sys.exit(private_bus([sys.executable, "-B", __file__, "outer"]))
