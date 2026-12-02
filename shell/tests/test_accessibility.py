#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the compiled Wayland shell via a real private AT-SPI registry."""
from __future__ import annotations

import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]


def wait(check, description, timeout=16):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = check()
        if value:
            return value
        time.sleep(.08)
    raise RuntimeError(f"Timed out waiting for {description}")


def stop(process):
    if process and process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(4)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(4)


def session(base):
    import gi
    gi.require_version("Atspi", "2.0")
    from gi.repository import Atspi, GLib

    def children(obj):
        obj.clear_cache()
        return [obj.get_child_at_index(i) for i in range(obj.get_child_count())]

    def named(parent, name, role):
        while GLib.MainContext.default().iteration(False):
            pass
        for child in children(parent):
            if child and child.get_role() == role and child.get_name() == name:
                return child
        return None

    runtime = Path(os.environ["XDG_RUNTIME_DIR"])
    conf = base / "sway.conf"
    conf.write_text("output * mode 540x960\nseat seat0 fallback true\n")
    shell = None
    compositor = subprocess.Popen(["sway", "-c", conf], start_new_session=True,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        display = wait(lambda: next((p for p in runtime.glob("wayland-*") if p.is_socket()), None), "Sway")
        os.environ["WAYLAND_DISPLAY"] = display.name
        os.environ["SWAYSOCK"] = str(wait(lambda: next(runtime.glob("sway-ipc*.sock"), None), "Sway IPC"))
        shell = subprocess.Popen([ROOT / "ui/mainline-shell", "--shell", "--gpu", "0", "--shell-helper",
                                  ROOT / "shell/desktop.py", "--terminal-helper", ROOT / "terminal.py"],
                                 start_new_session=True, stdout=subprocess.DEVNULL)
        Atspi.init()
        desktop = Atspi.get_desktop(0)
        app = wait(lambda: named(desktop, "Mainline Shell", Atspi.Role.APPLICATION), "shell AT-SPI application")
        frame = wait(lambda: named(app, "Home", Atspi.Role.FRAME), "Home frame")
        apps = wait(lambda: named(frame, "Applications", Atspi.Role.PUSH_BUTTON), "Home Applications button")
        assert apps.grab_focus()
        def focused():
            apps.clear_cache()
            return apps.get_state_set().contains(Atspi.StateType.FOCUSED)
        wait(focused, "button focus")
        assert apps.get_action_name(0) == "activate" and apps.do_action(0)
        catalog = wait(lambda: named(app, "Applications", Atspi.Role.FRAME), "application catalog")
        entry = wait(lambda: named(catalog, "Search applications", Atspi.Role.ENTRY), "editable search")
        assert entry.is_editable_text() and entry.grab_focus()
        assert entry.set_text_contents("Sapphire fixture")
        wait(lambda: Atspi.Text.get_text(entry, 0, -1) == "Sapphire fixture", "AT-SPI query readback")
        result = wait(lambda: named(catalog, "Sapphire fixture", Atspi.Role.PUSH_BUTTON), "filtered GIO result")
        assert result.do_action(0)
        wait((base / "launched").is_file, "fixture .desktop Exec receipt")
        print("PASS private Sway/AT-SPI root, Home, focus, editable search, query readback, filtered GIO launch", flush=True)
    finally:
        stop(shell)
        stop(compositor)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--session":
        session(Path(sys.argv[2]))
        return
    with tempfile.TemporaryDirectory(prefix="mainline-atspi-") as directory:
        base = Path(directory)
        dirs = {key: base / value for key, value in {
            "HOME": "home", "XDG_RUNTIME_DIR": "runtime", "XDG_CONFIG_HOME": "config",
            "XDG_DATA_HOME": "data", "XDG_CACHE_HOME": "cache"}.items()}
        for p in dirs.values():
            p.mkdir(mode=0o700)
        entries = dirs["XDG_DATA_HOME"] / "applications"
        entries.mkdir()
        (entries / "org.mainline.SapphireFixture.desktop").write_text(
            "[Desktop Entry]\nType=Application\nName=Sapphire fixture\n"
            f'Exec=/usr/bin/touch "{base / "launched"}"\nTerminal=false\n')
        env = dict(os.environ, **{k: str(v) for k, v in dirs.items()}, MAINLINE_SHELL_LIBDIR=str(ROOT / "shell"),
                   WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1",
                   GIO_USE_VFS="local", GSETTINGS_BACKEND="memory", LC_ALL="C.UTF-8")
        for key in ("SWAYSOCK", "DISPLAY", "WAYLAND_DISPLAY", "AT_SPI_BUS_ADDRESS", "NO_AT_BRIDGE",
                    "DBUS_SESSION_BUS_ADDRESS"):
            env.pop(key, None)
        subprocess.run(["dbus-run-session", "--", sys.executable, "-B", __file__, "--session", directory],
                       env=env, check=True, timeout=80)


if __name__ == "__main__":
    main()
