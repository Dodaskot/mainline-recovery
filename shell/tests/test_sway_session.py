#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the session entry and real fullscreen navigation in private headless Sway."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]


def wait_for(check, description, session, timeout=12):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if session.poll() is not None:
            raise RuntimeError(f"Sway exited while waiting for {description}")
        value = check()
        if value:
            return value
        time.sleep(0.08)
    raise RuntimeError(f"Timed out waiting for {description}")


def nodes(tree):
    yield tree
    for node in tree["nodes"] + tree["floating_nodes"]:
        yield from nodes(node)


def notification_client(renderer_pid, runtime):
    from gi.repository import Gio, GLib
    # The renderer is a child of this test's newly-created compositor. Query
    # only its private bus address to publish exactly as an external app does.
    prefix = b'DBUS_SESSION_BUS_ADDRESS='
    address = next(field[len(prefix):].decode() for field in Path(f'/proc/{renderer_pid}/environ').read_bytes().split(b'\0')
                   if field.startswith(prefix))
    connection = Gio.DBusConnection.new_for_address_sync(
        address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION)
    name = 'org.freedesktop.Notifications'
    def post(summary, timeout):
        params = GLib.Variant('(susssasa{sv}i)', ('Files', 0, '', summary, 'The document is ready.', [], {}, timeout))
        result = connection.call_sync(name, '/org/freedesktop/Notifications', name, 'Notify',
                                      params, None, Gio.DBusCallFlags.NO_AUTO_START, 3000, None)
        return result.unpack()[0]
    def state():
        endpoint = next((runtime/'mainline-shell').glob('notifications-*.sock'))
        with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as peer:
            peer.settimeout(3)
            peer.connect(str(endpoint))
            return json.loads(peer.recv(65536))
    return post, state


def exercise(artifacts, binary):
    with tempfile.TemporaryDirectory(prefix="mainline-session-") as tmp:
        work = Path(tmp)
        runtime = work / "runtime"
        runtime.mkdir(mode=0o700)
        libdir = work / "lib"
        libdir.mkdir()
        (libdir / "mainline-shell").symlink_to(binary)
        for file in ("desktop.py", "files.py", "common.py", "controls.py", "notifications.py", "udisks.py"):
            (libdir / file).symlink_to(ROOT / "shell" / file)
        (libdir / "terminal.py").symlink_to(ROOT / "terminal.py")
        (libdir / "operation_lock.py").symlink_to(ROOT / "operation_lock.py")
        for file in ("navigation.py", "session-start"):
            (libdir / file).symlink_to(ROOT / "shell/session" / file)
        # Bind the shipped config's single install path to this test staging root.
        config = work / "sway.conf"
        config.write_text((ROOT / "shell/session/sway.conf").read_text().replace(
            "/usr/lib/mainline-shell/session-start", str(libdir / "session-start")) +
            "\noutput * mode 540x960\nseat seat0 fallback true\n")
        env = dict(os.environ)
        for key in ("SWAYSOCK", "I3SOCK", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
            env.pop(key, None)
        env.update(HOME=str(work), XDG_RUNTIME_DIR=str(runtime),
                   XDG_CONFIG_HOME=str(work / "config"), XDG_CACHE_HOME=str(work / "cache"),
                   XDG_DATA_HOME=str(work / "data"), XDG_STATE_HOME=str(work / "state"),
                   WAYLAND_DISPLAY="private-outer-test", WLR_BACKENDS="headless",
                   WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1",
                   MAINLINE_SHELL_SESSION_CONFIG=str(config), MAINLINE_SHELL_LIBDIR=str(libdir),
                   MAINLINE_SHELL_GPU="0", NO_AT_BRIDGE="1",
                   PATH=str(ROOT / "shell/session") + ":" + env["PATH"])
        checks = []
        client = None
        with (artifacts / "session.log").open("w") as log:
            session = subprocess.Popen([str(ROOT / "shell/session/mainline-shell-session")],
                                       env=env, stdout=log, stderr=log, start_new_session=True)
            try:
                env["SWAYSOCK"] = str(wait_for(lambda: next(runtime.glob("sway-ipc*.sock"), None),
                                               "private IPC socket", session))
                def ipc(kind, command=None):
                    args = ["swaymsg", "-s", env["SWAYSOCK"], "-r", "-t", kind]
                    if command:
                        args.append(command)
                    return json.loads(subprocess.check_output(args, env=env, text=True, timeout=4))
                def command(text):
                    assert all(record["success"] for record in ipc("command", text)), text
                def visible():
                    return ipc("get_outputs")[0]["current_workspace"]
                def snap(name):
                    subprocess.run(["grim", str(artifacts / name)], env=env, check=True, timeout=5)

                pidfile = runtime / "mainline-shell/shell.pid"
                def renderer():
                    try:
                        return int(pidfile.read_text())
                    except (FileNotFoundError, ValueError):
                        return 0
                pid = wait_for(renderer, "layer shell readiness", session)
                env["WAYLAND_DISPLAY"] = next(p.name for p in runtime.glob("wayland-*") if p.is_socket())
                assert visible() == "1: Home", visible()
                checks.append("session entry created Home and started the layer shell")

                client = subprocess.Popen(["weston-simple-shm"], env=env, stdout=log, stderr=log)
                def view():
                    return next((node for node in nodes(ipc("get_tree"))
                                 if node.get("pid") == client.pid), None)
                window = wait_for(view, "external xdg-shell window", session)
                apps = next(node for node in nodes(ipc("get_tree")) if node["name"] == "2: Apps")
                assert any(node["id"] == window["id"] for node in nodes(apps))
                checks.append("application launched on Home assigned to Apps")
                command('workspace "2: Apps"')
                command(f'[con_id={window["id"]}] fullscreen enable')
                assert view()["fullscreen_mode"] == 1
                def hit_handle():
                    command("seat seat0 cursor set 270 950; seat seat0 cursor press button1; seat seat0 cursor release button1")
                    return visible() == "1: Home"
                # Capture a real frame of the fullscreen client with its Home affordance.
                time.sleep(0.6)
                snap("fullscreen.png")
                wait_for(lambda: list((runtime/'mainline-shell').glob('notifications-*.sock')), 'notification service', session)
                post, notification_state = notification_client(pid, runtime)
                notice = post('Download complete', 1800)
                wait_for(lambda: notification_state()['banner'] == notice, 'fullscreen notification banner', session)
                time.sleep(.25)
                snap("notification.png")
                checks.append("external application posted a visible layer notification above its fullscreen window")
                wait_for(hit_handle, "Home overlay pointer click above fullscreen client", session)
                assert view()["fullscreen_mode"] == 1
                checks.append("pointer click above fullscreen client returned Home and preserved fullscreen")
                snap("home.png")
                wait_for(lambda: notification_state()['banner'] is None, 'expired banner', session)
                # The 720x1600 canvas is centered at x=54 in the 540x960 output.
                def click(x, y):
                    command(f"seat seat0 cursor set {x} {y}; seat seat0 cursor press button1; seat seat0 cursor release button1")
                command("seat seat0 cursor set 180 8; seat seat0 cursor press button1")
                time.sleep(.08)
                command("seat seat0 cursor set 180 350")
                time.sleep(.08)
                command("seat seat0 cursor set 180 540; seat seat0 cursor release button1")
                time.sleep(.65)
                snap("notification-shade.png")
                click(114,238)
                time.sleep(.55)
                snap("notification-history.png")
                click(178,165)
                wait_for(lambda: notification_state()['dnd'], 'DND toggle in the C history screen', session)
                quiet = post('Sync complete', 0)
                state = notification_state()
                assert state['banner'] is None and state['rows'][0]['id'] == quiet and state['total'] == 2
                snap("notification-dnd.png")
                checks.append("shade opened native history and C DND control suppressed the next banner while retaining the entry")
                os.kill(pid, signal.SIGTERM)
                wait_for(lambda: renderer() not in (0, pid), "replacement renderer", session)
                assert client.poll() is None and view()["id"] == window["id"]
                checks.append("renderer restarted and external window survived")
                command(f'[con_id={window["id"]}] kill')
                client.wait(timeout=5)
                checks.append("compositor closed the external client")
                subprocess.run(["swaymsg", "-s", env["SWAYSOCK"], "exit"], env=env,
                               stdout=log, stderr=log, timeout=3)
                assert session.wait(timeout=10) == 0
                checks.append("session exited through compositor IPC")
            finally:
                if client and client.poll() is None:
                    client.terminate()
                    client.wait(timeout=3)
                if session.poll() is None:
                    os.killpg(session.pid, signal.SIGTERM)
                    session.wait(timeout=5)
        return {"surface": "layer-shell", "entry": "mainline-shell-session",
                "compositor": "Sway headless pixman", "input": "compositor pointer",
                "binary_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(), "checks": checks}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artifacts", type=Path, required=True)
    parser.add_argument("--binary", type=Path, default=ROOT / "ui/mainline-shell")
    args = parser.parse_args()
    args.artifacts.mkdir(parents=True, exist_ok=True)
    receipt = exercise(args.artifacts.resolve(), args.binary.resolve())
    (args.artifacts / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt, indent=2))
