#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the compiled Wayland shell via a real private AT-SPI registry."""
from __future__ import annotations

import json
import os
import platform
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


def session(base, radios=False, localized=False):
    import gi
    gi.require_version("Atspi", "2.0")
    from gi.repository import Atspi, GLib

    def children(obj):
        obj.clear_cache()
        return [obj.get_child_at_index(i) for i in range(obj.get_child_count())]

    def named(parent, name, role):
        while GLib.MainContext.default().iteration(False):
            pass
        try:
            for child in children(parent):
                if child and child.get_role() == role and child.get_name() == name:
                    return child
        except GLib.Error as error:
            # A Files inventory can replace a row between two AT-SPI calls.
            if "does not exist" not in error.message:
                raise
        return None

    runtime = Path(os.environ["XDG_RUNTIME_DIR"])
    conf = base / "sway.conf"
    conf.write_text("output * mode 540x960\nseat seat0 fallback true\n")
    shell = radio_service = None
    compositor = subprocess.Popen(["sway", "-c", conf], start_new_session=True,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        display = wait(lambda: next((p for p in runtime.glob("wayland-*") if p.is_socket()), None), "Sway")
        os.environ["WAYLAND_DISPLAY"] = display.name
        os.environ["SWAYSOCK"] = str(wait(lambda: next(runtime.glob("sway-ipc*.sock"), None), "Sway IPC"))
        if radios:
            # Radio selection uses the same isolated D-Bus service as the C policy tests.
            os.environ["DBUS_SYSTEM_BUS_ADDRESS"] = os.environ["DBUS_SESSION_BUS_ADDRESS"]
            radio_service = subprocess.Popen([sys.executable, "-B", ROOT / "shell/tests/test_radios.py", "service"],
                                            start_new_session=True, stdout=subprocess.PIPE, text=True,
                                            env=dict(os.environ, MAINLINE_TEST_REPLACE_RADIOS="1"))
            assert radio_service.stdout.readline().strip() == "ready"
        shell = subprocess.Popen([ROOT / "ui/mainline-shell", "--shell", "--gpu", "0", "--shell-helper",
                                  ROOT / "shell/desktop.py", "--terminal-helper", ROOT / "terminal.py"],
                                 start_new_session=True, stdout=subprocess.DEVNULL)
        Atspi.init()
        desktop = Atspi.get_desktop(0)
        app = wait(lambda: named(desktop, "Mainline Shell", Atspi.Role.APPLICATION), "shell AT-SPI application")
        def click(page, label):
            frame = wait(lambda: named(app, page, Atspi.Role.FRAME), page)
            btn = wait(lambda: named(frame, label, Atspi.Role.PUSH_BUTTON), label)
            assert btn.do_action(0), label

        def search_catalog(entry, query):
            assert entry.set_text_contents(query)
            # The input changes before the renderer replaces the previous rows.
            # The entry description is published with the updated AT-SPI tree.
            def published():
                entry.clear_cache()
                return entry.get_description() == query
            wait(published, f"published launcher query {query!r}")

        if localized:
            evidence = os.environ.get("MAINLINE_SHELL_LOCALE_EVIDENCE")
            if evidence:
                Path(evidence).mkdir(parents=True, exist_ok=True)
                home = wait(lambda: named(app, "Домівка", Atspi.Role.FRAME), "localized Home")
                wait(lambda: named(home, "Програми", Atspi.Role.PUSH_BUTTON), "localized Applications tile")
                subprocess.run(["grim", Path(evidence) / "home-uk.png"], check=True)
            click("Домівка", "Програми")
            catalog = wait(lambda: named(app, "Програми", Atspi.Role.FRAME), "localized launcher")
            search = wait(lambda: named(catalog, "Пошук програм", Atspi.Role.ENTRY), "localized search")
            search_catalog(search, "locale-parity-fixture")
            # This is the installed application's localized name, already provided by GIO.
            # The shell's own translation of "Files" must not replace it.
            result = wait(lambda: named(catalog, "Files", Atspi.Role.PUSH_BUTTON), "verbatim application name")
            if evidence:
                subprocess.run(["grim", Path(evidence) / "applications-uk.png"], check=True)
            assert result.do_action(0)
            wait((base / "locale-launched").is_file, "localized launcher Exec receipt")
            print("PASS locale fallback, Ukrainian Home and launcher, verbatim XDG entry name and launch", flush=True)
            return
        click("Home", "Settings")
        if radios:
            def rescan(page, label):
                frame = wait(lambda: named(app, page, Atspi.Role.FRAME), page)
                lookup = lambda: named(frame, label, Atspi.Role.PUSH_BUTTON)
                original = wait(lookup, label)
                click(page, "Search")
                wait(lambda: (current := lookup()) and current != original, "replacement " + label)
                try:
                    assert not original.do_action(0)
                except GLib.Error:
                    # AT-SPI can drop the remote handle as soon as the old row is
                    # unregistered. The next click must still activate its replacement.
                    assert shell.poll() is None
            click("Settings", "Network")
            rescan("Wi-Fi", "Private")
            click("Wi-Fi", "Private")
            private = wait(lambda: named(app, "Protected input", Atspi.Role.FRAME), "protected Wi-Fi input")
            assert not children(private)
            os.kill(shell.pid, signal.SIGUSR1)
            click("Home", "Settings")
            click("Settings", "Bluetooth")
            rescan("Bluetooth", "Mouse")
            click("Bluetooth", "Mouse")
            click("Bluetooth", "Cancel")
            click("Bluetooth", "Back")
            print("PASS AT-SPI selects the named SSID and Bluetooth peer and omits the password field", flush=True)
            return
        click("Settings", "Power")
        click("Power", "System information")
        system = wait(lambda: named(app, "System information", Atspi.Role.FRAME), "system information")
        click("System information", "Refresh")
        def details():
            system.clear_cache()
            return dict(row.split("  ", 1) for row in (system.get_description() or "").splitlines())
        info = wait(details, "system data")
        assert info["Operating system"] == platform.freedesktop_os_release()["PRETTY_NAME"]
        assert info["Kernel"] == os.uname().release and info["Architecture"] == os.uname().machine
        assert int(info["Logical CPUs online"]) == os.sysconf("SC_NPROCESSORS_ONLN")
        total = next(int(row.split()[1]) for row in Path("/proc/meminfo").read_text().splitlines() if row.startswith("MemTotal:"))
        assert info["Memory"].split() == GLib.format_size_full(total*1024, GLib.FormatSizeFlags.IEC_UNITS).split()
        assert info["Wayland surface"] == "540 × 960  ·  1×"
        evidence = os.environ.get("MAINLINE_SHELL_SYSTEM_EVIDENCE")
        if evidence:
            target = Path(evidence)
            target.mkdir(parents=True, exist_ok=True)
            (target / "system.json").write_text(json.dumps(info, indent=2) + "\n")
            subprocess.run(["grim", target / "system.png"], check=True)
        click("System information", "Storage")
        storage = wait(lambda: named(app, "Storage volumes", Atspi.Role.FRAME), "storage volumes")
        wait(lambda: named(storage, "Linux filesystem", Atspi.Role.PUSH_BUTTON), "root volume")
        if evidence:
            subprocess.run(["grim", target / "volumes.png"], check=True)
        click("Storage volumes", "Home")
        files = wait(lambda: named(app, "Files", Atspi.Role.FRAME), "home directory")
        wait(lambda: named(files, "system-test.txt", Atspi.Role.PUSH_BUTTON), "real file in home")
        click("Files", "Back")
        click("Storage volumes", "Back")
        click("System information", "Back")
        click("Power", "Back")
        click("Settings", "Buttons")
        click("Settings", "Home")
        frame = wait(lambda: named(app, "Home", Atspi.Role.FRAME), "Home frame")
        print("PASS System information host values, Storage volumes, real home file and back navigation", flush=True)
        apps = wait(lambda: named(frame, "Applications", Atspi.Role.PUSH_BUTTON), "Home Applications button")
        assert apps.grab_focus()
        def focused():
            apps.clear_cache()
            return apps.get_state_set().contains(Atspi.StateType.FOCUSED)
        wait(focused, "button focus")
        assert apps.get_action_name(0) == "activate" and apps.do_action(0)
        catalog = wait(lambda: named(app, "Applications", Atspi.Role.FRAME), "application catalog")
        entry = wait(lambda: named(catalog, "Search applications", Atspi.Role.ENTRY), "editable search")
        assert entry.grab_focus()
        search_catalog(entry, "Sapphire fixture")
        wait(lambda: Atspi.Text.get_text(entry, 0, -1) == "Sapphire fixture", "AT-SPI query readback")
        result = wait(lambda: named(catalog, "Sapphire fixture", Atspi.Role.PUSH_BUTTON), "filtered GIO result")
        assert result.do_action(0)
        wait((base / "launched").is_file, "fixture .desktop Exec receipt")
        print("PASS private Sway/AT-SPI root, Home, focus, editable search, query readback, filtered GIO launch", flush=True)
    finally:
        stop(shell)
        stop(radio_service)
        stop(compositor)


def main():
    if len(sys.argv) == 3 and sys.argv[1] in ("--session", "--radio-session", "--locale-session"):
        session(Path(sys.argv[2]), radios=sys.argv[1] == "--radio-session", localized=sys.argv[1] == "--locale-session")
        return
    with tempfile.TemporaryDirectory(prefix="mainline-atspi-") as directory:
        base = Path(directory)
        dirs = {key: base / value for key, value in {
            "HOME": "home", "XDG_RUNTIME_DIR": "runtime", "XDG_CONFIG_HOME": "config",
            "XDG_DATA_HOME": "data", "XDG_CACHE_HOME": "cache"}.items()}
        for p in dirs.values():
            p.mkdir(mode=0o700)
        (dirs["HOME"] / "system-test.txt").write_text("storage fixture")
        entries = dirs["XDG_DATA_HOME"] / "applications"
        entries.mkdir()
        (entries / "org.mainline.SapphireFixture.desktop").write_text(
            "[Desktop Entry]\nType=Application\nName=Sapphire fixture\n"
            f'Exec=/usr/bin/touch "{base / "launched"}"\nTerminal=false\n')
        (entries / "org.mainline.LocaleFixture.desktop").write_text(
            "[Desktop Entry]\nType=Application\nName=Locale fixture\nName[uk]=Files\nKeywords=locale-parity-fixture;\n"
            f'Exec=/usr/bin/touch "{base / "locale-launched"}"\n')
        env = dict(os.environ, **{k: str(v) for k, v in dirs.items()}, MAINLINE_SHELL_LIBDIR=str(ROOT / "shell"),
                   WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1",
                   GIO_USE_VFS="local", GSETTINGS_BACKEND="memory", LC_ALL="C.UTF-8")
        for key in ("SWAYSOCK", "DISPLAY", "WAYLAND_DISPLAY", "AT_SPI_BUS_ADDRESS", "NO_AT_BRIDGE",
                    "DBUS_SESSION_BUS_ADDRESS"):
            env.pop(key, None)
        for mode in (("--radio-session",) if "--radios-only" in sys.argv else ("--locale-session", "--session", "--radio-session")):
            subprocess.run(["dbus-run-session", "--", sys.executable, "-B", __file__, mode, directory],
                           env=dict(env, LANGUAGE="zz:uk_UA:en" if mode == "--locale-session" else "en",
                                    XDG_CONFIG_HOME=str(base / ("locale-config" if mode == "--locale-session" else "config"))), check=True, timeout=80)


if __name__ == "__main__":
    main()
