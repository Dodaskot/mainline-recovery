# SPDX-License-Identifier: MIT
"""Style the compositor's PAM locker using the shell's active theme."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from common import require, runtime_directory


def android_owns_lock():
    return (os.environ.get("MAINLINE_SHELL_NESTED") == "1"
            and os.environ.get("MAINLINE_SHELL_ANDROID_PREVIEW") == "1")


def lock_preferences():
    colors = ("0e1013", "191c21", "f4f5f7", "ff9a4b", "2b1605")
    language = None
    config = Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config")
    try:
        settings = json.loads((config / "mainline-shell/settings.json").read_text())
        if not isinstance(settings, dict):
            return colors, language
        language = settings.get("language")
        values = settings.get("lock_palette", [])
        if len(values) == 5 and all(type(v) is int and 0 <= v <= 0xffffff for v in values):
            colors = tuple(f"{value:06x}" for value in values)
    except (OSError, ValueError, TypeError):
        pass
    return colors, language if type(language) is int else None


def gtk_lock(executable, runtime, wallpaper, colors, language=None):
    # Both releases support ext-session-lock and our GTK layout. The loader
    # requires the module's exported major ABI to match the executable.
    version = subprocess.run([executable, "--version"], capture_output=True, text=True, timeout=2)
    major = re.search(r"\bv([45])\.", version.stdout)
    if version.returncode or not major:
        return False
    module_name = "lock-keyboard-4.so" if major[1] == "4" else "lock-keyboard.so"
    bg, panel, text, accent, on_accent = colors
    css = f"""
        window {{ background-color: #{bg}; color: #{text}; }}
        #lock-scroll, #lock-scroll > viewport {{ background-color: transparent; border: 0; }}
        label, image {{ color: #{text}; }}
        #lock-keys button {{ color: #{text}; background: #{panel}; border-radius: 6px;
                              min-width: 16px; min-height: 40px; border: 0; padding: 2px; }}
        .compact-lock #lock-keys button {{ min-height: 26px; padding: 2px 0; }}
        .compact-lock #clock-label {{ font-size: 32px; }}
        .compact-lock #date-label {{ font-size: 14px; }}
        .compact-lock #input-field {{ padding: 4px 8px; }}
        .compact-lock #unlock-button {{ padding: 4px 12px; }}
        #keyboard-toggle {{ color: #{text}; background: #{panel}; border-radius: 12px; }}
        #unlock-button label {{ color: #{on_accent}; }}
        #clock-label {{ font-family: Inter, Sans; font-weight: 600; font-size: 64px; }}
        #date-label {{ font-size: 17px; }}
        #input-field {{ border-radius: 12px; border: 1px solid #{accent};
                        background: #{panel}; color: #{text}; padding: 8px; }}
        #unlock-button {{ border-radius: 12px; background: #{accent};
                          color: #{on_accent}; padding: 7px 18px; }}
    """
    layout = Path(__file__).with_name("lock.ui")
    if not layout.is_file():
        layout = Path(__file__).with_name("session") / "lock.ui"
    with tempfile.TemporaryDirectory(dir=runtime, prefix="lock-") as directory:
        style = Path(directory) / "style.css"
        config = Path(directory) / "config.ini"
        style.write_text(css)
        config.write_text("[main]\n")
        command = [executable, "--daemonize", "--style", str(style),
                   "--config", str(config), "--layout", str(layout),
                   "--time-format", "%H:%M", "--date-format", "%A, %d %B"]
        module = Path(__file__).with_name(module_name)
        if not module.is_file():
            module = Path(__file__).resolve().parents[1] / "ui" / ("mainline-" + module_name)
        if module.is_file():
            command.extend(["--modules", str(module)])
        if wallpaper.is_file():
            command.extend(["--background", str(wallpaper)])
        env = os.environ.copy()
        if language is not None:
            env["MAINLINE_SHELL_LOCK_LANGUAGE"] = str(language)
        return subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, env=env).returncode == 0


def lock():
    require(not android_owns_lock(), "ANDROID_SCREEN_LOCK",
            "Use the Android power button to lock this phone")
    runtime = runtime_directory()
    wallpaper = runtime / "lock-wallpaper.png"
    colors, language = lock_preferences()
    gtk = shutil.which("gtklock")
    if gtk:
        try:
            if gtk_lock(gtk, runtime, wallpaper, colors, language):
                return {"ok": True, "mode": "desktop", "operation": "lock", "backend": "gtklock"}
        except (OSError, subprocess.SubprocessError):
            pass
    executable = shutil.which("swaylock")
    require(executable, "LOCKER_UNAVAILABLE", "Install gtklock or swaylock to lock the session")
    bg, panel, text, accent, _ = colors
    command = [executable, "--daemonize", "--color", bg, "--inside-color", panel,
               "--text-color", text, "--ring-color", accent]
    if wallpaper.is_file():
        command.extend(["--image", ":" + str(wallpaper), "--scaling", "fill"])
    result = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
    require(result.returncode == 0, "LOCK_FAILED", "The compositor did not accept session locking")
    return {"ok": True, "mode": "desktop", "operation": "lock", "backend": "swaylock"}
