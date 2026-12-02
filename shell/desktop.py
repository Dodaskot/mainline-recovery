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
import unicodedata

from locker import android_owns_lock, lock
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


def search_text(text):
    return unicodedata.normalize("NFC", text.casefold())


def session_capabilities():
    sway = os.environ.get("SWAYSOCK")
    dedicated = os.environ.get("MAINLINE_SHELL_SESSION") == "1" and bool(sway and Path(sway).is_socket())
    notices = os.environ.get("MAINLINE_SHELL_NOTIFICATIONS_SOCKET")
    bundled = Path(os.environ.get("MAINLINE_SHELL_LIBDIR") or "/usr/lib/mainline-shell") / "mainline-shell-keyboard"
    return {"applications": True, "user_files": True, "user_terminal": True,
            "external_locker": not android_owns_lock() and bool(shutil.which("swaylock") or shutil.which("gtklock")),
            "notification_server": dedicated and bool(notices and Path(notices).is_socket()),
            "system_keyboard": dedicated and (os.access(bundled, os.X_OK) or
                                 bool(shutil.which("squeekboard") or shutil.which("wvkbd-mobintl")))}


def catalog(query="", page=0, limit=512, icons=False):
    require(page >= 0 and 1 <= limit <= 512, "INVALID_PAGE", "Choose a valid application page")
    require(not icons or limit <= 8, "INVALID_PAGE", "Icon pages contain up to eight applications")
    apps = applications()
    terms = search_text(query).split()
    matches = []
    for identifier, app in apps.items():
        if terms:
            fields = [identifier, app.get_display_name(), app.get_description() or ""]
            if hasattr(app, "get_keywords"):
                fields.extend(app.get_keywords() or [])
            searchable = search_text(" ".join(fields))
            if not all(term in searchable for term in terms):
                continue
        matches.append((identifier, app))
    matches.sort(key=lambda item: (search_text(item[1].get_display_name()), item[0]))
    page = min(page, max(0, (len(matches) - 1) // limit))
    offset = page * limit
    items = []
    theme = None
    for identifier, app in matches[offset:offset + limit]:
        icon = app.get_icon()
        item = {"id": identifier, "name": app.get_display_name(), "description": app.get_description() or "",
                "icon": icon.to_string() if icon else ""}
        if icon and icons:
            from launcher_icons import icon_theme, raster
            if theme is None:
                theme = icon_theme()
            pixels = raster(theme, icon)
            if pixels:
                item["icon_rgba"] = pixels
        items.append(item)
    os_name = "Linux"
    try:
        import platform
        os_name = platform.freedesktop_os_release().get("PRETTY_NAME", "Linux")
    except (OSError, AttributeError):
        pass
    return {"ok": True, "mode": "desktop", "schema": "mainline.shell.catalog.v1",
            "apps": items, "total": len(apps), "matched": len(matches), "page": page,
            "truncated": len(matches) > len(items),
            "user": pwd.getpwuid(os.getuid()).pw_name, "os": os_name,
            "capabilities": session_capabilities()}


def application_workspace():
    # This is session policy, not arbitrary command construction. Other
    # compositors simply use their normal activation policy.
    if os.environ.get("MAINLINE_SHELL_SESSION") == "1" and os.environ.get("SWAYSOCK") and shutil.which("swaymsg"):
        run = subprocess.run(["swaymsg", "-t", "command", 'workspace "2: Apps"'],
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
    if name == "downloads":
        from gi.repository import GLib
        folder = Path(GLib.get_user_special_dir(GLib.UserDirectory.DIRECTORY_DOWNLOAD) or Path.home() / "Downloads")
        folder.mkdir(parents=True, exist_ok=True)
        application_workspace()
        require(Gio.AppInfo.launch_default_for_uri(folder.as_uri(), None), "LAUNCH_FAILED", "Could not open Downloads")
        return {"ok": True, "mode": "desktop", "operation": "launch"}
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


def open_browser(text):
    from browser_policy import address
    try:
        uri = address(text)
    except ValueError as error:
        raise ShellError('INVALID_ADDRESS', str(error)) from error
    Gio = gio()
    from gi.repository import GLib
    app = Gio.AppInfo.get_default_for_uri_scheme(uri.split(':', 1)[0].lower())
    require(app is not None, 'APP_UNAVAILABLE', 'Choose a default web browser in the system settings')
    application_workspace()
    try:
        require(app.launch_uris([uri], None), 'LAUNCH_FAILED', 'The system browser could not open this page')
    except GLib.Error as error:
        raise ShellError('LAUNCH_FAILED', 'The system browser could not open this page') from error
    return {'ok': True, 'mode': 'desktop', 'operation': 'open-browser', 'app_id': app.get_id()}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    commands = parser.add_subparsers(dest="operation", required=True)
    command = commands.add_parser("catalog")
    command.add_argument("--icons", action="store_true")
    command.add_argument("--query", default="")
    command.add_argument("--page", type=int, default=0)
    command.add_argument("--limit", type=int, default=512)
    command = commands.add_parser("launch"); command.add_argument("app_id")
    command = commands.add_parser("role"); command.add_argument("name")
    command = commands.add_parser("open-browser"); command.add_argument("address")
    commands.add_parser("lock")
    command = commands.add_parser("open-file")
    command.add_argument("volume_id"); command.add_argument("expected_token"); command.add_argument("path")
    args = parser.parse_args(argv)
    try:
        runtime_directory()
        if args.operation == "catalog": value = catalog(args.query, args.page, args.limit, args.icons)
        elif args.operation == "launch": value = launch(args.app_id)
        elif args.operation == "role": value = role(args.name)
        elif args.operation == "open-browser": value = open_browser(args.address)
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
