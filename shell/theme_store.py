#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Import and edit themes in the current user's XDG configuration."""
import argparse
import fcntl
import json
import os
from pathlib import Path
import re
import sys

from common import ShellError, private_directory, require, result_error, runtime_directory
from files import entry_identity, file_fd, read_data, volume

# Source checkout and installed layout share the same compiler.
if not (Path(__file__).parent / "theme_codec.py").is_file():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import theme_codec as codec


def execute(args):
    runtime = runtime_directory()
    config = os.environ.get("XDG_CONFIG_HOME", "")
    base = Path(config) if os.path.isabs(config) else Path.home() / ".config"
    folder = private_directory(private_directory(base / "mainline-shell") / "themes")
    lock = os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX)
        warnings = []
        if args.command == "remove":
            require(re.fullmatch(r"[a-z0-9-]{3,23}", args.code) and args.code not in codec.RESERVED,
                    "THEME_BAD_CODE", "Choose an imported theme")
            (folder / (args.code + ".theme")).unlink()
            os.fsync(lock)
            return {"ok": True, "operation": "remove", "kept": True, "code": args.code}
        if args.command == "import":
            with file_fd(volume(args), args.path) as fd:
                require(entry_identity(os.fstat(fd)) == args.expected_entry_token,
                        "ENTRY_CHANGED", "Refresh the folder and choose the theme again")
                data = read_data(fd, codec.SOURCE_LIMIT + 1)
                require(entry_identity(os.fstat(fd)) == args.expected_entry_token,
                        "ENTRY_CHANGED", "The theme changed while it was being read")
            code, name, flags, data = codec.compile_theme(data, codec.code_from_name(Path(args.path).stem))
        else:
            draft = args.draft
            require(draft.parent == runtime and not draft.is_symlink() and draft.is_file(),
                    "THEME_BAD_FORMAT", "Choose the current editor draft")
            code, name, flags, data = codec.compile_editor(draft, folder, folder, warnings=warnings)
            require(not warnings or args.allow_low_contrast, "THEME_UNREADABLE", warnings[0] if warnings else "")
        installed = {p.stem for p in folder.glob("*.theme")}
        require(code in installed or len(installed) < codec.INSTALLED_LIMIT, "THEME_LIMIT", "Remove a custom theme first")
        codec.write_file(folder, code + ".theme", data)
        os.fsync(lock)
        return {"ok": True, "operation": args.command, "kept": True, "code": code, "name": name,
                "interface": bool(flags & codec.FLAG_UI), "terminal": bool(flags & codec.FLAG_TERMINAL),
                "low_contrast": bool(warnings)}
    finally:
        os.close(lock)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    add = sub.add_parser("import")
    add.add_argument("--volume", required=True)
    add.add_argument("--expected-volume-token", required=True)
    add.add_argument("--path", required=True)
    add.add_argument("--expected-entry-token", required=True)
    sub.add_parser("remove").add_argument("--code", required=True)
    edit = sub.add_parser("save-editor")
    edit.add_argument("draft", type=Path)
    edit.add_argument("--allow-low-contrast", action="store_true")
    try:
        result = execute(parser.parse_args())
    except (OSError, ValueError, ShellError, codec.ThemeError) as error:
        result = result_error(error)
    print(json.dumps(result, ensure_ascii=False))
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
