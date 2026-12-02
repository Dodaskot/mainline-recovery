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


def lock_palette():
    config = Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config")
    try:
        values = json.loads((config / "mainline-shell/settings.json").read_text())["lock_palette"]
        if len(values) == 5 and all(type(v) is int and 0 <= v <= 0xffffff for v in values):
            return tuple(f"{value:06x}" for value in values)
    except (OSError, ValueError, TypeError, KeyError):
        pass
    return ("0e1013", "191c21", "f4f5f7", "ff9a4b", "2b1605")


def gtk_lock(executable, runtime, wallpaper, colors):
    # Before ext-session-lock support gtklock used a different protocol.
    # Our compact GTK layout targets the v5 widget contract.
    version = subprocess.run([executable, "--version"], capture_output=True, text=True, timeout=2)
    if not re.search(r"\bv5\.", version.stdout):
        return False
    bg, panel, text, accent, on_accent = colors
    css = f"""
        window {{ background-color: #{bg}; color: #{text}; }}
        label, image {{ color: #{text}; }}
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
    with tempfile.NamedTemporaryFile(mode="w", dir=runtime, suffix=".css") as style:
        style.write(css)
        style.flush()
        command = [executable, "--daemonize", "--style", style.name,
                   "--config", "/dev/null", "--layout", str(layout),
                   "--time-format", "%H:%M", "--date-format", "%A, %d %B"]
        if wallpaper.is_file():
            command.extend(["--background", str(wallpaper)])
        return subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL).returncode == 0


def lock():
    runtime = runtime_directory()
    wallpaper = runtime / "lock-wallpaper.png"
    colors = lock_palette()
    gtk = shutil.which("gtklock")
    if gtk:
        try:
            if gtk_lock(gtk, runtime, wallpaper, colors):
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
