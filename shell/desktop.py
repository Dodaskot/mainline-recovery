#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""XDG application discovery and launch. No shell parsing of desktop Exec keys.

The renderer and all its visual widgets remain in the existing C UI. This helper
only speaks to the current user's desktop environment. It never uses sudo,
loads kernel modules, mounts a recovery volume, or starts a private system bus.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import pwd
import shutil
import subprocess
import sys

from common import ShellError, atomic_json, require, result_error, runtime_directory


def gio():
    try:
        import gi
        gi.require_version("Gio", "2.0")
        from gi.repository import Gio
        return Gio
    except (ImportError, ValueError) as error:
        raise ShellError("GIO_UNAVAILABLE", "Install the distribution's Python GObject package") from error


def applications():
    Gio = gio()
    result = {}
    for app in Gio.AppInfo.get_all():
        identifier = app.get_id()
        if not identifier or not app.should_show():
            continue
        if identifier in ("org.mainline.Shell.desktop", "mainline-shell.desktop", "org.dodaskot.MainlineShell.desktop"):
            continue
        result[identifier] = app
    return result


def catalog():
    apps = applications()
    items = []
    for identifier, app in sorted(apps.items(), key=lambda item: (item[1].get_display_name().casefold(), item[0])):
        icon = app.get_icon()
        items.append({"id": identifier, "name": app.get_display_name(),
                      "description": app.get_description() or "", "icon": icon.to_string() if icon else ""})
    os_name = "Linux"
    try:
        import platform
        os_name = platform.freedesktop_os_release().get("PRETTY_NAME", "Linux")
    except (OSError, AttributeError):
        pass
    return {"ok": True, "mode": "desktop", "schema": "mainline.shell.catalog.v1",
            "apps": items[:512], "total": len(items), "truncated": len(items) > 512,
            "user": pwd.getpwuid(os.getuid()).pw_name, "os": os_name,
            "capabilities": {"applications": True, "user_files": True, "user_terminal": True,
                             "external_locker": bool(shutil.which("swaylock")),
                             "notification_server": False, "system_keyboard": False}}


def application_workspace():
    # This is session policy, not arbitrary command construction. Other
    # compositors simply use their normal activation policy.
    if os.environ.get("MAINLINE_SHELL_SESSION") == "1" and os.environ.get("SWAYSOCK") and shutil.which("swaymsg"):
        run = subprocess.run(["swaymsg", "-t", "command", "workspace number 2"],
                             stdin=subprocess.DEVNULL, capture_output=True, timeout=3, check=False)
        require(run.returncode == 0, "WORKSPACE_FAILED", "The compositor could not show the applications workspace")


def launch(identifier: str):
    apps = applications()
    require(identifier in apps, "APP_UNAVAILABLE", "The application is no longer in the desktop catalog")
    application_workspace()
    require(apps[identifier].launch([], None), "LAUNCH_FAILED", "The desktop application could not be launched")
    return {"ok": True, "mode": "desktop", "operation": "launch", "app_id": identifier}


def role(name: str):
    Gio = gio()
    if name == "browser":
        app = Gio.AppInfo.get_default_for_uri_scheme("https")
        require(app is not None, "APP_UNAVAILABLE", "Choose a default web browser in the system settings")
        application_workspace()
        require(app.launch([], None), "LAUNCH_FAILED", "The web browser could not be launched")
        return {"ok": True, "mode": "desktop", "operation": "launch", "app_id": app.get_id()}
    candidates = {
        "network": ("nm-connection-editor.desktop", "org.gnome.Settings.desktop", "systemsettings.desktop"),
        "bluetooth": ("blueman-manager.desktop", "org.gnome.Settings.desktop", "systemsettings.desktop"),
        "sound": ("org.pulseaudio.pavucontrol.desktop", "pavucontrol.desktop", "org.gnome.Settings.desktop", "systemsettings.desktop"),
        "settings": ("org.gnome.Settings.desktop", "systemsettings.desktop"),
        "media": ("org.gnome.Showtime.desktop", "org.kde.haruna.desktop", "mpv.desktop", "vlc.desktop"),
    }
    require(name in candidates, "INVALID_ROLE", "Unknown desktop application category")
    apps = applications()
    for identifier in candidates[name]:
        if identifier in apps:
            return launch(identifier)
    raise ShellError("APP_UNAVAILABLE", "Install an application for this category, then refresh Applications")


def open_file(volume_id, expected_token, path):
    import types
    from files import volume, entry, file_fd
    args = types.SimpleNamespace(volume=volume_id, expected_volume_token=expected_token)
    selected = volume(args)
    current = entry(selected, path)
    require(current['type'] == 'file', 'NOT_REGULAR', 'Choose a regular file')
    with file_fd(selected, path):
        uri = (Path(selected['mountpoint']) / path.lstrip('/')).as_uri()
        application_workspace()
        require(gio().AppInfo.launch_default_for_uri(uri, None), 'LAUNCH_FAILED', 'No application could open this file')
    return {'ok': True, 'mode': 'desktop', 'operation': 'open-file'}


def lock():
    executable = shutil.which("swaylock")
    require(executable, "LOCKER_UNAVAILABLE", "Install swaylock to lock the Wayland session")
    # A compositor session locker authenticates through PAM. The recovery
    # password page is deliberately not treated as a desktop security boundary.
    run = subprocess.run([executable, "--daemonize"], stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=15, check=False)
    require(run.returncode == 0, "LOCK_FAILED", "The compositor did not accept session locking")
    return {"ok": True, "mode": "desktop", "operation": "lock"}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    commands = parser.add_subparsers(dest="operation", required=True)
    commands.add_parser("catalog")
    command = commands.add_parser("launch"); command.add_argument("app_id")
    command = commands.add_parser("role"); command.add_argument("name")
    commands.add_parser("lock")
    command = commands.add_parser("open-file")
    command.add_argument("volume_id"); command.add_argument("expected_token"); command.add_argument("path")
    args = parser.parse_args(argv)
    try:
        runtime_directory()
        if args.operation == "catalog": value = catalog()
        elif args.operation == "launch": value = launch(args.app_id)
        elif args.operation == "role": value = role(args.name)
        elif args.operation == "open-file": value = open_file(args.volume_id, args.expected_token, args.path)
        else: value = lock()
    except (ShellError, OSError, subprocess.SubprocessError) as error:
        value = result_error(error)
    if args.output:
        atomic_json(args.output, value)
    else:
        print(json.dumps(value, ensure_ascii=False))
    return 0 if value.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
