#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run a headless test and its D-Bus-activated services in a disposable runtime."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def private_bus(command, **overrides):
    # The bus daemon supplies the launch environment for org.a11y.Bus.
    # Setting XDG_RUNTIME_DIR only in the test child is too late.
    directory = tempfile.mkdtemp(prefix="mainline-bus-")
    try:
        base = Path(directory)
        env = dict(os.environ, HOME=directory, XDG_RUNTIME_DIR=directory,
                   XDG_CONFIG_HOME=str(base / "config"), XDG_CACHE_HOME=str(base / "cache"),
                   XDG_DATA_HOME=str(base / "data"), XDG_STATE_HOME=str(base / "state"),
                   GIO_USE_VFS="local", GSETTINGS_BACKEND="memory", **overrides)
        for key in ("DBUS_SESSION_BUS_ADDRESS", "AT_SPI_BUS_ADDRESS", "DISPLAY",
                    "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "SWAYSOCK", "I3SOCK", "NO_AT_BRIDGE"):
            env.pop(key, None)
        return subprocess.call(["dbus-run-session", "--", *command], env=env)
    finally:
        # The document portal may still be unmounting its FUSE filesystem as
        # dbus-run-session exits. Never recurse into an activated service's mount.
        for _ in range(50):
            cleanup = subprocess.run(["find", directory, "-xdev", "-depth", "-delete"], capture_output=True)
            if cleanup.returncode == 0 or not base.exists():
                break
            time.sleep(.1)
        else:
            raise RuntimeError(f"Could not remove test runtime {directory}: {cleanup.stderr.decode()}")


def start_private_test(**overrides):
    if sys.argv[1:2] != ["--private-bus"]:
        sys.exit(private_bus([sys.executable, "-B", sys.argv[0], "--private-bus", *sys.argv[1:]], **overrides))
    del sys.argv[1]
