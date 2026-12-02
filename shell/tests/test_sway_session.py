#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the session entry and real fullscreen navigation in private headless Sway."""
import argparse
import hashlib
import keyboard_session
import json
import os
from pathlib import Path
import select
import signal
import shutil
import shlex
import socket
import sys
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


def session_bus(renderer_pid):
    from gi.repository import Gio, GLib
    # The renderer is a child of this test's newly-created compositor. Query
    # only its private bus address to publish exactly as an external app does.
    prefix = b'DBUS_SESSION_BUS_ADDRESS='
    address = next(field[len(prefix):].decode() for field in Path(f'/proc/{renderer_pid}/environ').read_bytes().split(b'\0')
                   if field.startswith(prefix))
    return Gio.DBusConnection.new_for_address_sync(
        address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION)


def notification_client(renderer_pid, runtime):
    from gi.repository import Gio, GLib
    connection = session_bus(renderer_pid)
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


def verify_portals(renderer_pid):
    from gi.repository import Gio, GLib
    bus = session_bus(renderer_pid)
    destination = "org.freedesktop.portal.Desktop"
    path = "/org/freedesktop/portal/desktop"
    flags = Gio.DBusCallFlags.NONE
    appearance = bus.call_sync(destination, path, "org.freedesktop.portal.Settings", "Read",
                               GLib.Variant("(ss)", ("org.freedesktop.appearance", "color-scheme")),
                               None, flags, 15000, None).unpack()[0]
    assert appearance in (0, 1, 2), appearance
    options = {"handle_token": GLib.Variant("s", "mainlineshelltest")}
    request, = bus.call_sync(destination, path, "org.freedesktop.portal.FileChooser", "OpenFile",
                             GLib.Variant("(ssa{sv})", ("", "Mainline test document", options)),
                             None, flags, 10000, None).unpack()
    assert request.startswith(path + "/request/"), request
    return bus, request


def verify_idle_lock(renderer_pid, command, window, pointer, visible, trace, session):
    # Select only the session supervisor's own swayidle child.
    status = Path(f"/proc/{renderer_pid}/status").read_text().splitlines()
    parent = int(next(line.split()[1] for line in status if line.startswith("PPid:")))
    children = Path(f"/proc/{parent}/task/{parent}/children").read_text().split()
    idle = [int(pid) for pid in children if Path(f"/proc/{pid}/comm").read_text().strip() == "swayidle"]
    assert len(idle) == 1, f"expected one session-owned idle daemon, found {idle}"
    command('workspace "2: Apps"')
    command(f'[con_id={window["id"]}] fullscreen enable')
    # swayidle's documented SIGUSR1 forces the same idle state transition as inactivity.
    os.kill(idle[0], signal.SIGUSR1)
    def locked():
        return trace.exists() and any("ext_session_lock_v1" in line and ".locked()" in line
                                      for line in trace.read_text().splitlines())
    wait_for(locked, "compositor ext-session-lock acknowledgement", session)
    pointer.click(270, 950)
    time.sleep(.25)
    assert visible() == "2: Apps", "the underlying Home affordance accepted input while locked"


def verify_lock_key_input(artifacts, pointer, snap, palette):
    import gi
    gi.require_version("GdkPixbuf", "2.0")
    from gi.repository import GdkPixbuf

    def load(name):
        image = GdkPixbuf.Pixbuf.new_from_file(str(artifacts / name))
        data, stride, channels = image.get_pixels(), image.get_rowstride(), image.get_n_channels()
        def pixel(x, y):
            pos = y * stride + x * channels
            return data[pos:pos + 3]
        return pixel, image.get_width(), image.get_height()

    def spans(pixel, width, y, color):
        starts = []
        begin = None
        for x in range(width):
            if pixel(x, y) == color:
                if begin is None:
                    begin = x
            elif begin is not None:
                if x - begin >= 10:
                    starts.append((begin, x))
                begin = None
        return starts

    panel, accent = palette[1].to_bytes(3, 'big'), palette[3].to_bytes(3, 'big')
    pixel, width, height = load('locked.png')

    def tap(x, y):
        pointer.send(f'move {x} {y} {width} {height}')
        pointer.send('press')
        pointer.send('release')

    # The full-width panel following the accent-colored Unlock button is the
    # keyboard toggle. Its position depends on the output and the GTK theme.
    unlock_bottom = max(y for y in range(height) if any(b-a>=100 for a,b in spans(pixel,width,y,accent)))
    for y in range(unlock_bottom+1,height):
        toggle = [(a,b) for a,b in spans(pixel,width,y,panel) if b-a>=100]
        if toggle:
            break
    else:
        raise AssertionError('The keyboard toggle is outside the lock surface')
    tap(sum(toggle[0])//2, y+8)
    time.sleep(.25)
    snap("locked-keyboard.png")
    pixel, width, height = load("locked-keyboard.png")
    for y in range(height):
        keys = spans(pixel, width, y, panel)
        if len(keys) == 10:
            break
    else:
        raise AssertionError("The secure keyboard did not open on the locked output")
    # The rounded top edge of each key is narrower than its usable interior.
    for sample_y in range(y+1, min(height,y+11)):
        samples = spans(pixel,width,sample_y,panel)
        if len(samples)==10 and samples[-1][1]-samples[0][0] > keys[-1][1]-keys[0][0]:
            keys = samples
    for entry_y in range(y):
        edge = [start for start, end in spans(pixel, width, entry_y, accent) if end-start >= 100]
        if edge:
            break
    else:
        raise AssertionError("Could not locate the locker's password entry")

    def bright_samples(pixel):
        return sum(min(pixel(x, yy)) > 150 for yy in range(entry_y + 12, entry_y + 37)
                   for x in range(edge[0], edge[0] + 52))
    before = bright_samples(pixel)
    for key in (keys[0], keys[4], keys[9]):
        tap(sum(key)//2, y+9)
        time.sleep(.10)
    time.sleep(1.2)  # GTK themes may briefly reveal the last typed character.
    snap("locked-keyboard-input.png")
    after, _, _ = load("locked-keyboard-input.png")
    assert bright_samples(after) > before + 25, "Tapping the locker's keys did not fill its masked entry"
    return {'size':[width,height], 'numeric_row_width':keys[-1][1]-keys[0][0],
            'number_key_width':min(b-a for a,b in keys)}


class VirtualPointer:
    def __init__(self, work, env):
        xml = ROOT / 'ui/wayland-protocols/wlr-virtual-pointer-unstable-v1.xml'
        protocol = work / 'virtual-pointer.c'
        binary = work / 'test-pointer'
        subprocess.run(['wayland-scanner', 'client-header', xml, work / 'virtual-pointer-client.h'], check=True)
        subprocess.run(['wayland-scanner', 'private-code', xml, protocol], check=True)
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', work,
                        ROOT / 'ui/test_session_pointer.c', protocol, '-lwayland-client', '-o', binary], check=True)
        self.process = subprocess.Popen([binary], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, bufsize=1)
        self.expect('ready')

    def expect(self, message):
        stream = self.process.stdout
        if not select.select([stream], [], [], 4)[0] or stream.readline().strip() != message:
            raise RuntimeError(f'virtual pointer did not acknowledge {message}')

    def send(self, command):
        self.process.stdin.write(command + '\n')
        self.process.stdin.flush()
        self.expect('ok')

    def move(self, x, y):
        self.send(f'move {x} {y} 540 960')

    def click(self, x, y):
        self.move(x, y)
        self.send('press')
        self.send('release')

    def close(self):
        self.process.stdin.close()
        self.process.wait(timeout=4)
        self.process.stdout.close()


def exercise(artifacts, binary, portals=False, idle_lock=False):
    with tempfile.TemporaryDirectory(prefix="mainline-session-") as tmp:
        work = Path(tmp)
        runtime = work / "runtime"
        runtime.mkdir(mode=0o700)
        libdir = work / "lib"
        libdir.mkdir()
        (libdir / "mainline-shell").symlink_to(binary)
        (libdir / "mainline-shell-keyboard").symlink_to(ROOT / "ui/mainline-shell-keyboard")
        for module in ("lock-keyboard.so", "lock-keyboard-4.so"):
            (libdir / module).symlink_to(ROOT / "ui" / ("mainline-" + module))
        for source in (ROOT / "shell").glob("*.py"):
            (libdir / source.name).symlink_to(source)
        for file in ("terminal.py", "operation_lock.py", "theme_codec.py"):
            (libdir / file).symlink_to(ROOT / file)
        for file in ("navigation.py", "keyboard.py", "session-start", "lock.ui"):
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
                   MAINLINE_SHELL_GPU="0", NO_AT_BRIDGE="1", GIO_USE_VFS="local",
                   PATH=str(ROOT / "shell/session") + ":" + env["PATH"])
        if portals:
            portal_dir = work / "data/xdg-desktop-portal"
            portal_dir.mkdir(parents=True)
            shutil.copyfile(ROOT / "shell/session/mainline-portals.conf", portal_dir / "mainline-portals.conf")
        if idle_lock:
            config_dir = work / "config/mainline-shell"
            config_dir.mkdir(parents=True, mode=0o700)
            (config_dir / "settings.json").write_text(json.dumps({"theme": "aurora"}))
            backend = "gtklock" if shutil.which("gtklock") else "swaylock"
            locker = shutil.which(backend)
            if not locker or not shutil.which("swayidle"):
                raise RuntimeError("--idle-lock requires swayidle and a compositor locker in PATH")
            trace = artifacts / "lock-protocol.log"
            test_bin = work / "bin"
            test_bin.mkdir()
            wrapper = test_bin / backend
            wrapper.write_text("#!/bin/sh\nexec env WAYLAND_DEBUG=client " + shlex.quote(locker) +
                               ' "$@" 2>' + shlex.quote(str(trace)) + "\n")
            wrapper.chmod(0o700)
            env["PATH"] = str(test_bin) + ":" + env["PATH"]
        checks = []
        client = None
        pointer = None
        with (artifacts / "session.log").open("w") as log:
            session = subprocess.Popen([str(ROOT / "shell/session/mainline-shell-session")],
                                       env=env, stdout=log, stderr=log, start_new_session=True)
            try:
                env["SWAYSOCK"] = str(wait_for(lambda: next(runtime.glob("ml-sway.*/sway-ipc*.sock"), None),
                                               "private IPC socket", session))
                runtime = Path(env["SWAYSOCK"]).parent
                env["XDG_RUNTIME_DIR"] = str(runtime)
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
                if idle_lock and backend == "gtklock":
                    subprocess.run([sys.executable, "-B", ROOT / "shell/tests/test_lock_keyboard.py",
                                    libdir / "lock-keyboard.so", libdir / "lock-keyboard-4.so"], env=env, check=True, stdout=log)
                    checks.append("inside-locker GTK keypad edited synthetic Unicode text in a masked entry")
                pointer = VirtualPointer(work, env)
                assert visible() == "1: Home", visible()
                checks.append("session entry created Home and started the layer shell")

                if portals:
                    bus, request = verify_portals(pid)
                    wait_for(lambda: any(node.get("name") == "Mainline test document"
                                          for node in nodes(ipc("get_tree"))), "GTK portal file chooser", session)
                    from gi.repository import Gio
                    bus.call_sync("org.freedesktop.portal.Desktop", request,
                                  "org.freedesktop.portal.Request", "Close", None, None,
                                  Gio.DBusCallFlags.NONE, 3000, None)
                    checks.append("activated Settings portal and GTK file chooser on the new session bus")
                typed = keyboard_session.exercise(work, env, pointer, ipc, command, snap, session, log, wait_for, nodes)
                checks.append(f"system keyboard typed {typed!r} in external foot PTY and restored fullscreen")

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
                    pointer.click(270, 950)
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
                # Compare the title against the same shell opened through its Applications tile.
                from gi.repository import GdkPixbuf
                def heading(name):
                    snap(name)
                    frame=GdkPixbuf.Pixbuf.new_from_file(str(artifacts/name))
                    crop=frame.new_subpixbuf(63,62,310,36)
                    return tuple(bytes(crop.get_pixels()[y*crop.get_rowstride():y*crop.get_rowstride()+310*crop.get_n_channels()]) for y in range(36))
                home_title=heading('edge-home.png')
                pointer.click(162,372)
                time.sleep(.65)
                apps_title=heading('edge-apps-reference.png')
                assert apps_title!=home_title
                command('workspace "2: Apps"')
                time.sleep(.45)
                pointer.move(95,955)
                pointer.send('press')
                pointer.move(98,900)
                pointer.move(99,715)
                pointer.send('release')
                wait_for(lambda: visible()=='1: Home', 'swipe from fullscreen', session)
                wait_for(lambda: heading('edge-apps.png')==apps_title,'Applications after fullscreen swipe',session)
                assert view()['fullscreen_mode']==1
                checks.append('bottom swipe above fullscreen opened Applications and kept the external client')
                command('exec swaymsg -q -t send_tick mainline-home')
                time.sleep(.45)
                # The 720x1600 canvas is centered at x=54 in the 540x960 output.
                pointer.move(180, 8)
                pointer.send('press')
                time.sleep(.08)
                pointer.move(180, 350)
                time.sleep(.08)
                pointer.move(180, 540)
                pointer.send('release')
                time.sleep(.65)
                snap("notification-shade.png")
                pointer.click(114,238)
                time.sleep(.55)
                snap("notification-history.png")
                pointer.click(178,165)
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
                if idle_lock:
                    settings = json.loads((work / "config/mainline-shell/settings.json").read_text())
                    assert settings["theme"] == "aurora" and settings["lock_palette"][0] == 0x080f1f
                    wallpaper = runtime / "mainline-shell/lock-wallpaper.png"
                    assert wallpaper.read_bytes().startswith(b"\x89PNG") and not wallpaper.stat().st_mode & 0o077
                    verify_idle_lock(renderer(), command, window, pointer, visible, trace, session)
                    snap("locked.png")
                    if backend == "gtklock":
                        verify_lock_key_input(artifacts, pointer, snap, settings["lock_palette"])
                        checks.append("buttons on the compositor lock surface entered three synthetic masked characters")
                    checks.append("swayidle triggered " + backend + ", compositor acquired ext-session-lock and blocked Home input")
                command(f'[con_id={window["id"]}] kill')
                client.wait(timeout=5)
                checks.append("compositor closed the external client")
                if idle_lock:
                    subprocess.run(["swaymsg", "-s", env["SWAYSOCK"], "exit"], env=env,
                                   stdout=log, stderr=log, timeout=3)
                else:
                    # The restarted renderer is on Home. Exercise the visible
                    # logout and its cancellation before closing this compositor.
                    command('workspace "1: Home"')
                    wait_for(lambda: heading("restarted-home.png") == home_title,
                             "first visible Home frame from the replacement renderer", session)
                    def open_settings():
                        pointer.click(372,650)
                        time.sleep(.6)
                        return heading("settings.png") != home_title
                    wait_for(open_settings, "Settings after returning to Home", session)
                    # Sway's 540×960 output fits the 720×1600 portrait canvas
                    # at 0.6× with a 54px left margin. Power occupies the right
                    # half of Settings' action row (368,182,324,74).
                    def click_page(x, y, image):
                        pointer.click(x, y)
                        time.sleep(.45)  # let the page transition finish
                        return heading(image)
                    settings_title = heading("settings.png")
                    power_title = click_page(372, 131, "power.png")
                    assert power_title != settings_title, "Settings did not open Power"
                    confirm_title = click_page(270, 356, "logout-confirm.png")
                    assert confirm_title != power_title, "Power did not open logout confirmation"
                    assert click_page(270, 690, "logout-cancel.png") == power_title, "Cancel did not return to Power"
                    assert click_page(270, 356, "logout-reopened.png") == confirm_title, "Logout confirmation did not reopen"
                    pointer.click(270, 776)
                assert session.wait(timeout=12) == 0
                checks.append("locked compositor closed through IPC" if idle_lock else
                              "Settings > Power > Log out canceled once and confirmed from the C interface")
                pointer.close()
                pointer = None
            finally:
                if pointer:
                    pointer.close()
                if client and client.poll() is None:
                    client.terminate()
                    client.wait(timeout=3)
                if session.poll() is None:
                    os.killpg(session.pid, signal.SIGTERM)
                    session.wait(timeout=5)
        return {"surface": "layer-shell", "entry": "mainline-shell-session",
                "compositor": "Sway headless pixman", "input": "wlr virtual pointer on isolated compositor",
                "binary_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(), "checks": checks}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artifacts", type=Path, required=True)
    parser.add_argument("--binary", type=Path, default=ROOT / "ui/mainline-shell")
    parser.add_argument("--portals", action="store_true", help="exercise installed desktop and GTK portals")
    parser.add_argument("--idle-lock", action="store_true", help="verify real swayidle and compositor session locking")
    args = parser.parse_args()
    args.artifacts.mkdir(parents=True, exist_ok=True)
    receipt = exercise(args.artifacts.resolve(), args.binary.resolve(), args.portals, args.idle_lock)
    (args.artifacts / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt, indent=2))
