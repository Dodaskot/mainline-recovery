# SPDX-License-Identifier: MIT
"""Same-mount XDG home Trash with an undoable batch for each Files folder."""
from contextlib import contextmanager, ExitStack, suppress
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import stat
import time
from urllib.parse import quote_from_bytes, unquote_to_bytes

from common import ShellError, atomic_json, require, runtime_directory

DIR = os.O_DIRECTORY | os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW


def report(result, completed):
    # The C worker parses 8192 JSON tokens and displays 64 KiB of text. Keep
    # every item of a larger batch in a private file the result identifies.
    if max(len(result[completed]), len(result["remaining"])) > 512 or len(json.dumps(result)) > 48000:
        path = runtime_directory() / ("trash-result-" + secrets.token_hex(12) + ".json")
        atomic_json(path, result)
        return {**result, completed: result[completed][:16], "remaining": result["remaining"][:16],
                "full_report": str(path)}
    return result


def data_home():
    configured = Path(os.environ.get("XDG_DATA_HOME", ""))
    return configured if configured.is_absolute() else Path.home() / ".local/share"


def mount_id(fd):
    for line in Path(f"/proc/self/fdinfo/{fd}").read_text().splitlines():
        if line.startswith("mnt_id:"):
            return int(line.split()[1])
    raise ShellError("MOUNT_UNKNOWN", "The filesystem mount could not be identified")


def location(folder, writable):
    """Offer the home trash only for entries on its mount. Never copy or unlink across mounts."""
    require(writable, "READ_ONLY", "This volume is read-only")
    require(os.access(".", os.W_OK | os.X_OK, dir_fd=folder), "TRASH_UNAVAILABLE",
            "This folder does not permit moving entries")
    data = data_home()
    nearest = data
    while not nearest.exists():
        nearest = nearest.parent
    check = os.open(nearest, DIR)
    try:
        require(mount_id(folder) == mount_id(check), "TRASH_UNAVAILABLE",
                "This volume has no supported same-mount Trash")
    finally:
        os.close(check)
    original = Path(os.readlink(f"/proc/self/fd/{folder}"))
    root = data.resolve() / "Trash"
    if not root.is_dir():
        require(os.access(nearest, os.W_OK | os.X_OK), "TRASH_UNAVAILABLE",
                "The home Trash cannot be created")
    require(not original.is_relative_to(root), "TRASH_UNAVAILABLE", "This folder is already in Trash")
    return root, original


def scope(volume, folder):
    info = os.fstat(folder)
    return hashlib.sha256(f"{volume}:{info.st_dev}:{info.st_ino}".encode()).hexdigest()[:20]


@contextmanager
def directories(root, create):
    if create:
        root.parent.mkdir(parents=True, mode=0o700, exist_ok=True)
    with ExitStack() as stack:
        def open_dir(parent, path):
            if create:
                with suppress(FileExistsError):
                    os.mkdir(path, 0o700, dir_fd=parent)
            fd = os.open(path, DIR, dir_fd=parent)
            stack.callback(os.close, fd)
            st = os.fstat(fd)
            require(st.st_uid == os.getuid() and not st.st_mode & 0o077,
                    "TRASH_UNAVAILABLE", "The Trash directory must be private")
            return fd
        trash = open_dir(None, str(root))
        yield open_dir(trash, "info"), open_dir(trash, "files")


def batches(info, files, key, batch=None):
    rows = {}
    pattern = re.compile(r"\.msh-" + key + r"-([0-9a-f]{32})\.trashinfo$")
    for name in os.listdir(info):
        match = pattern.search(name)
        if not match or batch is not None and batch != match[1]:
            continue
        item = name[:-10]
        try:
            os.stat(item, dir_fd=files, follow_symlinks=False)
        except FileNotFoundError:
            continue
        rows.setdefault(match[1], []).append(item)
    return rows


def status(folder, vol):
    try:
        root, _ = location(folder, not vol["read_only"])
        with directories(root, False) as (info, files):
            if not (mount_id(files) == mount_id(info) == mount_id(folder)):
                return {"trash_available": False}
            groups = batches(info, files, scope(vol["id"], folder))
        batch = max(groups, default="")
        return {"trash_available": True, "restore_batch": batch, "restore_count": len(groups.get(batch, ()))}
    except FileNotFoundError:
        return {"trash_available": True}
    except (OSError, ShellError):
        return {"trash_available": False}


def signature(st):
    # Moving an entry changes ctime. Its filesystem object, mode and payload stay identifiable.
    return f"{st.st_dev}:{st.st_ino}:{st.st_mode}:{st.st_size}:{st.st_mtime_ns}"


def preflight(folder, vol, selected, digest, identity):
    root, original = location(folder, not vol["read_only"])
    rows = {}
    for name in selected:
        candidate = original / name
        require(not root.is_relative_to(candidate) and candidate != root, "TRASH_PROTECTED",
                "The selection contains the Trash directory")
        st = os.stat(name, dir_fd=folder, follow_symlinks=False)
        handle = os.open(name, os.O_PATH | os.O_NOFOLLOW | os.O_CLOEXEC, dir_fd=folder)
        try:
            require(mount_id(handle) == mount_id(folder), "TRASH_UNAVAILABLE", "Choose entries on the same mount")
        finally:
            os.close(handle)
        require(stat.S_ISREG(st.st_mode) or stat.S_ISDIR(st.st_mode) or stat.S_ISLNK(st.st_mode),
                "UNSUPPORTED_ENTRY", "Choose ordinary files, folders or symbolic links")
        rows[name] = (identity(st), signature(st), st.st_size if stat.S_ISREG(st.st_mode) else 0)
    key = scope(vol["id"], folder)
    return root, original, rows, digest([key, vol["volume_token"], str(original), rows])


def move(folder, vol, selected, args, digest, identity, publish, write_all, recheck):
    root, original, rows, revision = preflight(folder, vol, selected, digest, identity)
    if args.operation == "preview-trash":
        return {"volume": vol["id"], "selected_count": len(rows), "bytes": sum(row[2] for row in rows.values()),
                "selection_sha256": revision}
    require(args.confirm and args.expected_selection_sha256 == revision, "SELECTION_CHANGED",
            "The reviewed selection changed. Review it again.")
    batch = f"{time.time_ns():016x}{secrets.token_hex(8)}"
    suffix = f".msh-{scope(vol['id'], folder)}-{batch}"
    moved, remaining = [], []
    with directories(root, True) as (info, files):
        require(mount_id(folder) == mount_id(files) == mount_id(info), "TRASH_UNAVAILABLE", "This entry is on another mount")
        for index, (name, (token, object_id, _)) in enumerate(rows.items()):
            # Leave room for .trashinfo and the identifier on common 255-byte filesystems.
            label = os.fsencode(name)[:160].decode("utf-8", "ignore") or "item"
            item = f"{label}.{index}{suffix}"
            metadata = item + ".trashinfo"
            reserved = False
            committed = False
            try:
                recheck()
                require(os.path.samestat((root / "files").lstat(), os.fstat(files))
                        and os.path.samestat((root / "info").lstat(), os.fstat(info)), "TRASH_CHANGED",
                        "The Trash moved. Refresh the folder.")
                st = os.stat(name, dir_fd=folder, follow_symlinks=False)
                require(identity(st) == token, "ENTRY_CHANGED", "The selected entry changed")
                fd = os.open(metadata, os.O_CREAT | os.O_EXCL | os.O_WRONLY | os.O_NOFOLLOW, 0o600, dir_fd=info)
                reserved = True
                try:
                    path = quote_from_bytes(os.fsencode(original / name))
                    stamp = datetime.now().strftime("%Y-%m-%dT%H:%M:%S")
                    write_all(fd, f"[Trash Info]\nPath={path}\nDeletionDate={stamp}\nX-Mainline-Object={object_id}\n".encode())
                    os.fsync(fd)
                finally:
                    os.close(fd)
                os.fsync(info)
                require(identity(os.stat(name, dir_fd=folder, follow_symlinks=False)) == token,
                        "ENTRY_CHANGED", "The selection changed before moving")
                publish(folder, name, files, item)
                committed = True
                now = os.stat(item, dir_fd=files, follow_symlinks=False)
                if signature(now) != object_id:
                    # Restore a racing replacement to its name if it is still free.
                    publish(files, item, folder, name)
                    committed = False
                    raise ShellError("ENTRY_CHANGED", "The selected entry changed during the move")
                moved.append(name)
            except (OSError, ShellError) as error:
                # A signal can arrive between returning from renameat2 and the
                # next Python assignment. Preserve metadata for a committed move.
                if reserved and not committed:
                    try:
                        committed = signature(os.stat(item, dir_fd=files, follow_symlinks=False)) == object_id
                    except FileNotFoundError:
                        pass
                if committed:
                    if name not in moved:
                        moved.append(name)
                else:
                    remaining.append({"name": name, "reason": str(error)})
                if getattr(error, "code", None) == "CANCELLED":
                    remaining.extend({"name": pending, "reason": "Cancelled"} for pending in selected[index + 1:])
                    break
            finally:
                if reserved and not committed:
                    os.unlink(metadata, dir_fd=info)
        os.fsync(files)
        os.fsync(folder)
    return report({"moved": moved, "remaining": remaining, "batch": batch,
                   "moved_count": len(moved), "remaining_count": len(remaining)}, "moved")


def restore(folder, vol, batch, publish, recheck):
    root, original = location(folder, not vol["read_only"])
    require(re.fullmatch(r"[a-f0-9]{32}", batch), "INVALID_BATCH", "Choose a current Trash batch")
    restored, remaining = [], []
    with directories(root, False) as (info, files):
        require(mount_id(folder) == mount_id(files), "TRASH_UNAVAILABLE", "This entry is on another mount")
        items = batches(info, files, scope(vol["id"], folder), batch).get(batch, [])
        require(items, "BATCH_CHANGED", "The Trash batch is no longer available")
        for item in items:
            name = item
            metadata = item + ".trashinfo"
            try:
                recheck()
                fd = os.open(metadata, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK, dir_fd=info)
                with os.fdopen(fd, "rb") as stream:
                    st = os.fstat(fd)
                    require(stat.S_ISREG(st.st_mode) and st.st_uid == os.getuid() and st.st_size < 32768,
                            "TRASH_CHANGED", "Trash metadata changed")
                    lines = stream.read(32768).decode("ascii").splitlines()
                require(lines and lines[0] == "[Trash Info]", "TRASH_CHANGED", "Trash metadata changed")
                fields = dict(line.split("=", 1) for line in reversed(lines[1:]) if "=" in line)
                dest = Path(os.fsdecode(unquote_to_bytes(fields.get("Path", ""))))
                require(dest.parent == original and dest.name not in ("", ".", ".."), "TRASH_CHANGED",
                        "The original location changed")
                name = dest.name
                require(signature(os.stat(item, dir_fd=files, follow_symlinks=False)) == fields.get("X-Mainline-Object"),
                        "TRASH_CHANGED", "The item in Trash changed")
                publish(files, item, folder, name)
                restored.append(name)
                os.unlink(metadata, dir_fd=info)
            except (OSError, UnicodeError, ShellError) as error:
                if name not in restored:
                    remaining.append({"name": name, "reason": str(error)})
        for fd in (info, files, folder):
            os.fsync(fd)
    return report({"restored": restored, "remaining": remaining,
                   "restored_count": len(restored), "remaining_count": len(remaining)}, "restored")
