#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Small user-session contracts shared by Mainline Shell adapters."""
from __future__ import annotations

import json
import os
from pathlib import Path
import stat
import tempfile


class ShellError(RuntimeError):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code


def require(value, code: str, message: str):
    if not value:
        raise ShellError(code, message)


def private_directory(path: Path) -> Path:
    """Never take ownership of, chmod, or follow an existing unsafe directory."""
    require(path.is_absolute(), "INVALID_DIRECTORY", "Use an absolute user directory")
    path.mkdir(mode=0o700, parents=True, exist_ok=True)
    info = path.lstat()
    require(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid()
            and not info.st_mode & 0o077,
            "UNSAFE_DIRECTORY", "The session directory must be private and owned by this user")
    return path


def runtime_directory() -> Path:
    require(os.geteuid() != 0, "USER_SESSION_REQUIRED", "Run Mainline Shell as a regular user")
    base = os.environ.get("XDG_RUNTIME_DIR", "")
    require(bool(base), "RUNTIME_UNAVAILABLE", "XDG_RUNTIME_DIR is not set")
    private_directory(Path(base))
    return private_directory(Path(base) / "mainline-shell")


def atomic_json(path: Path, value) -> None:
    private_directory(path.parent)
    fd, temporary = tempfile.mkstemp(prefix=".state-", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            json.dump(value, stream, ensure_ascii=False, separators=(",", ":"))
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def result_error(error: Exception):
    return {"ok": False, "mode": "desktop", "error": {
        "code": getattr(error, "code", "IO_ERROR"), "message": str(error)}}
