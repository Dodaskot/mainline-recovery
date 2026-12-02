#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""User filesystem adapter for the existing Recovery file browser/editor.

User directories and removable UDisks2 filesystems share the volume model.
All path traversal uses directory descriptors and O_NOFOLLOW. Symlinks may be
inspected; following one is an explicit separate resolve operation.
"""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import ctypes
import hashlib
import file_tree
import json
import os
from pathlib import Path, PurePosixPath
import secrets
import signal
import stat
import sys
import time

from common import ShellError, require, result_error, runtime_directory

MAX_TEXT = 65536
DIRECTORY = os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC | os.O_NOFOLLOW


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def directory_volumes():
    home = Path.home().resolve()
    choices = [("home", "Home", home, True), ("root", "Linux filesystem", Path("/"), False)]
    user = __import__("pwd").getpwuid(os.getuid()).pw_name
    for parent in (Path("/run/media") / user, Path("/media") / user):
        if not parent.is_dir():
            continue
        for path in sorted(parent.iterdir()):
            if not path.is_symlink() and path.is_dir() and os.path.ismount(path):
                choices.append(("media-" + digest(str(path))[:16], path.name, path, True))
    result = []
    for identifier, label, path, writable in choices:
        try:
            info = path.stat()
            space = os.statvfs(path)
            rw = writable and os.access(path, os.W_OK) and not (space.f_flag & os.ST_RDONLY)
        except OSError:
            continue
        token = digest([str(path), info.st_dev, info.st_ino, os.getuid(), rw])
        result.append({"id": identifier, "label": label, "fs_type": "directory",
                       "mountpoint": str(path), "volume_token": token, "mounted": True,
                       "mountable": False, "read_only": not rw, "write_supported": rw,
                       "reason": "", "mount_owner": "desktop", "size_bytes": space.f_blocks * space.f_frsize,
                       "free_bytes": space.f_bavail * space.f_frsize,
                       "current_access_mode": "rw" if rw else "ro", "access_modes": ["rw" if rw else "ro"],
                       "available_access_modes": [], "format_supported": False})
    return result


def volume_inventory():
    directories = directory_volumes()
    try:
        from udisks import UDisks
        removable = UDisks().rows()
    except (ImportError, ShellError) as error:
        return directories, {"available": False, "reason": str(error)}
    mounts = {v['mountpoint'] for v in removable if v['mounted']}
    rows = [v for v in directories if v['id'] in ('home', 'root') or v['mountpoint'] not in mounts]
    return rows + removable, {"available": True, "removable_filesystems": len(removable)}


def volumes():
    return volume_inventory()[0]


def volume(args, destination=False, service=None):
    identifier = args.destination_volume if destination else args.volume
    expected = args.expected_destination_volume_token if destination else args.expected_volume_token
    if identifier.startswith('udisks-'):
        from udisks import UDisks
        rows = (service or UDisks()).rows()
    else:
        rows = directory_volumes()
    selected = next((v for v in rows if v["id"] == identifier), None)
    require(selected is not None, "VOLUME_UNAVAILABLE", "Refresh the directory list")
    require(expected == selected["volume_token"], "VOLUME_CHANGED", "The directory identity changed; refresh it")
    if service is None:
        require(selected['mounted'], 'NOT_MOUNTED', 'Mount this volume before browsing files')
    return selected


def path_parts(value):
    require(isinstance(value, str) and value.startswith("/") and "\0" not in value,
            "INVALID_PATH", "Use a path relative to the selected directory")
    raw = value.split("/")
    require(".." not in raw, "PATH_ESCAPE", "Parent traversal is not allowed")
    return [part for part in raw if part and part != "."]


@contextmanager
def parent_fd(vol, path):
    parts = path_parts(path)
    fd = os.open(vol["mountpoint"], DIRECTORY)
    try:
        if vol.get('mount_owner') == 'udisks2':
            info = os.fstat(fd)
            require([info.st_dev, info.st_ino] == vol['mount_identity'], 'VOLUME_CHANGED',
                    'The mount changed before opening the directory')
        for part in parts[:-1]:
            child = os.open(part, DIRECTORY, dir_fd=fd)
            os.close(fd); fd = child
        yield fd, parts[-1] if parts else "."
    finally:
        os.close(fd)


@contextmanager
def file_fd(vol, path):
    with parent_fd(vol, path) as (parent, name):
        fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC, dir_fd=parent)
        try:
            require(stat.S_ISREG(os.fstat(fd).st_mode), "NOT_REGULAR", "This operation requires a regular file")
            yield fd
        finally:
            os.close(fd)


def entry_identity(info):
    return digest([info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns])


def entry(vol, path):
    with parent_fd(vol, path) as (parent, name):
        info = os.stat(name, dir_fd=parent, follow_symlinks=False)
        kind = ("directory" if stat.S_ISDIR(info.st_mode) else "file" if stat.S_ISREG(info.st_mode)
                else "symlink" if stat.S_ISLNK(info.st_mode) else "other")
        meta = (not vol["read_only"] and bool(path_parts(path)) and kind in ("directory", "file")
                and info.st_uid == os.getuid() and (kind == "directory" or info.st_nlink == 1))
        return {"name": PurePosixPath(path).name or "/", "path": path, "type": kind,
                "size": info.st_size, "mode": stat.S_IMODE(info.st_mode), "uid": info.st_uid,
                "gid": info.st_gid, "device_number": info.st_dev, "inode": info.st_ino, "nlink": info.st_nlink, "mtime_ns": info.st_mtime_ns,
                "entry_token": entry_identity(info),
                "metadata_supported": meta, "metadata_reason": "" if meta else "Metadata changes are unavailable",
                "link_target": os.readlink(name, dir_fd=parent) if kind == "symlink" else ""}


def read_data(fd, maximum=MAX_TEXT + 1):
    chunks = []
    while maximum > 0:
        chunk = os.read(fd, min(maximum, 65536))
        if not chunk: break
        chunks.append(chunk); maximum -= len(chunk)
    return b"".join(chunks)


def checked_entry(vol, args):
    if args.operation in ("rename", "copy", "copy-tree", "delete"):
        require(bool(args.expected_entry_token), "ENTRY_TOKEN_REQUIRED",
                "Refresh and inspect the selected entry before changing it")
    selected = entry(vol, args.path)
    if args.expected_entry_token:
        require(selected["entry_token"] == args.expected_entry_token, "ENTRY_CHANGED", "The selected entry changed")
    return selected


def no_replace(source_parent, source, dest_parent, dest):
    libc = ctypes.CDLL(None, use_errno=True)
    fn = libc.renameat2
    fn.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    fn.restype = ctypes.c_int
    if fn(source_parent, os.fsencode(source), dest_parent, os.fsencode(dest), 1) != 0:
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error))


def write_all(fd, data):
    view = memoryview(data)
    while view:
        count = os.write(fd, view)
        require(count > 0, "WRITE_FAILED", "The file write did not make progress")
        view = view[count:]


def selection_request(path):
    flags = os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC
    with os.fdopen(os.open(path, flags), "rb") as stream:
        info = os.fstat(stream.fileno())
        require(stat.S_ISREG(info.st_mode) and info.st_uid == os.getuid() and not info.st_mode & 0o077
                and info.st_size <= 1024 * 1024, "INVALID_SELECTION", "Choose entries in Files")
        return json.load(stream)


def execute(args):
    runtime_directory()
    if args.operation == "inventory":
        rows, udisks = volume_inventory()
        return {"ok": True, "mode": "desktop", "operation": "inventory", "volumes": rows,
                "capabilities": {"copy_directories": True, "udisks2": udisks, "mount": any(v["mountable"] for v in rows), "format": False, "archives": True}}
    if args.operation in ('mount', 'unmount'):
        require(args.volume.startswith('udisks-'), 'MOUNT_UNAVAILABLE', 'Choose a removable UDisks2 filesystem')
        from udisks import UDisks
        service = UDisks()
        selected = volume(args, service=service)
        changed = service.change(selected, args.operation == 'mount', args.mode, args.confirm)
        return {"ok": True, "mode": "desktop", "operation": args.operation, "volume": changed,
                "volume_id": changed["id"], "volume_token": changed["volume_token"]}
    vol = volume(args)
    common = {"ok": True, "mode": "desktop", "operation": args.operation,
              "volume": vol, "volume_id": vol["id"], "volume_token": vol["volume_token"],
              "path": args.path, "read_only": vol["read_only"], "write_supported": vol["write_supported"]}
    path_parts(args.path)
    if args.operation == "list":
        require(0 <= args.offset < 2**32 and 1 <= args.limit <= 256, "INVALID_PAGE", "Invalid directory page")
        with parent_fd(vol, args.path) as (parent, name):
            fd = os.open(name, DIRECTORY, dir_fd=parent)
            try:
                import trash
                trash_state = trash.status(fd, vol)
                names = os.listdir(fd)
            finally: os.close(fd)
        items = []
        for name in names:
            if args.query.casefold() not in name.casefold(): continue
            child = str(PurePosixPath(args.path) / name)
            try: item = entry(vol, child)
            except OSError: continue
            if args.kind not in ("all", ""):
                kinds = {"directories": "directory", "folders": "directory", "files": "file", "links": "symlink"}
                target = kinds.get(args.kind, args.kind)
                if item["type"] != target: continue
            if args.age_days and item["mtime_ns"] / 1e9 < time.time() - args.age_days * 86400: continue
            items.append(item)
        require(args.order in ("name", "newest", "oldest", "largest", "size", "date", "modified"),
                "INVALID_ORDER", "Unknown directory sort order")
        def key(item):
            value = (-item["size"] if args.order in ("largest", "size") else
                     -item["mtime_ns"] if args.order in ("newest", "date", "modified") else
                     item["mtime_ns"] if args.order == "oldest" else 0)
            return (item["type"] != "directory", value, item["name"].casefold(), item["name"])
        items.sort(key=key)
        revision = digest(sorted((row["name"],row["entry_token"]) for row in items))
        return {**common, **trash_state, "listing_revision": revision, "entries": items[args.offset:args.offset + args.limit], "total": len(items),
                "offset": args.offset, "has_more": args.offset + args.limit < len(items)}
    if args.operation == "stat":
        return {**common, "entry": entry(vol, args.path)}
    if args.operation == "resolve":
        checked_entry(vol, args)
        root = Path(vol["mountpoint"])
        resolved = (root / args.path.lstrip("/")).resolve(strict=True)
        require(resolved.is_relative_to(root), "PATH_ESCAPE", "The link points outside this directory")
        relative = "/" + str(resolved.relative_to(root))
        if relative == "/.": relative = "/"
        return {**common, "resolved_path": relative, "entry": entry(vol, relative)}
    if args.operation == "read":
        maximum = max(1, min(args.max_bytes, MAX_TEXT))
        with file_fd(vol, args.path) as fd: data = read_data(fd, maximum + 1)
        truncated = len(data) > maximum
        try: content = data[:maximum].decode("utf-8", errors="strict" if not truncated else "ignore")
        except UnicodeDecodeError as error: raise ShellError("NOT_TEXT", "This file is not UTF-8 text") from error
        require("\0" not in content, "NOT_TEXT", "This file contains binary data")
        return {**common, "content": content, "truncated": truncated,
                "sha256": "" if truncated else hashlib.sha256(data).hexdigest()}
    if args.operation in ("preview-trash", "trash", "restore-trash"):
        from archives import directory, names
        import trash
        with parent_fd(vol, args.path) as (p, leaf), directory(p, [leaf]) as folder:
            def recheck():
                with parent_fd(volume(args), args.path) as (parent, name), directory(parent, [name]) as current:
                    require(os.path.samestat(os.fstat(current), os.fstat(folder)), "VOLUME_CHANGED",
                            "The original folder moved")
            if args.operation == "restore-trash":
                require(args.confirm, "CONFIRMATION_REQUIRED", "Choose Restore from Trash")
                result = trash.restore(folder, vol, args.batch, no_replace, recheck)
            else:
                selected = names(folder, selection_request(args.selection_file), entry_identity, digest)
                result = trash.move(folder, vol, selected, args, digest, entry_identity, no_replace, write_all, recheck)
            return {**common, **result}
    if args.operation in ("pack","unpack"):
        from archives import archive_stem, directory, pack, unpack
        require(args.confirm,"CONFIRMATION_REQUIRED","Review the archive operation first")
        destvol = volume(args,destination=True) if args.operation=="pack" else vol
        require(not destvol["read_only"],"READ_ONLY","Choose a writable archive destination")
        def recheck_directory(relative, fd, destination=False):
            current = volume(args,destination=destination)
            with parent_fd(current, relative) as (p, leaf), directory(p,[leaf]) as now:
                require(os.path.samestat(os.fstat(now),os.fstat(fd)),"VOLUME_CHANGED","The selected directory moved")
        if args.operation == "pack":
            parts = path_parts(args.destination)
            require(parts,"INVALID_DESTINATION","Choose an archive file name")
            request = selection_request(args.selection_file)
            with parent_fd(vol,args.path) as (p,name), directory(p,[name]) as source, parent_fd(destvol,args.destination) as (dest,target):
                def recheck():
                    recheck_directory(args.path,source)
                    recheck_directory(str(PurePosixPath(args.destination).parent),dest,True)
                result=pack(source,dest,target,request,args,entry_identity,digest,no_replace,recheck,write_all)
        else:
            require(args.expected_entry_token,"ENTRY_TOKEN_REQUIRED","Inspect the selected archive again")
            with parent_fd(vol,args.path) as (dest,name), file_fd(vol,args.path) as source:
                stem=archive_stem(name)
                require(stem and stem not in (".","..") and not name.lower().endswith(".enc"),
                        "NOT_AN_ARCHIVE","Select an unencrypted tar archive")
                def recheck():
                    recheck_directory(str(PurePosixPath(args.path).parent),dest)
                    require(entry(vol,args.path)["entry_token"]==args.expected_entry_token,"ENTRY_CHANGED","The selected archive changed")
                result=unpack(source,dest,stem,name,args.expected_entry_token,entry_identity,no_replace,recheck)
                result["folder"]=str(PurePosixPath(args.path).parent/stem)
        return {**common,**result}
    require(args.confirm and (args.operation in ("copy", "copy-tree") or not vol["read_only"]),
            "WRITE_NOT_ADMITTED", "Confirm a write in a writable user directory")
    require(bool(path_parts(args.path)), "ROOT_PROTECTED", "The root directory cannot be changed")
    if args.operation == "write":
        source = os.open(args.text_file, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW | os.O_NONBLOCK)
        try:
            info = os.fstat(source)
            require(stat.S_ISREG(info.st_mode) and info.st_uid == os.getuid(), "UNSAFE_SOURCE", "The editor buffer must belong to this user")
            data = read_data(source)
        finally: os.close(source)
        require(len(data) <= MAX_TEXT and b"\0" not in data, "TEXT_TOO_LARGE", "The editor supports complete UTF-8 files up to 64 KiB")
        data.decode("utf-8")
        old = None
        if not args.create:
            with file_fd(vol, args.path) as fd:
                old = os.fstat(fd); current = read_data(fd)
                require(old.st_nlink == 1, "HARDLINK_UNSUPPORTED", "Editing files with multiple hard links is unavailable")
            require(hashlib.sha256(current).hexdigest() == args.expected_sha256, "FILE_CHANGED", "The file changed since it was opened")
        with parent_fd(vol, args.path) as (parent, name):
            temporary = ".mainline-edit-" + secrets.token_hex(12)
            fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600, dir_fd=parent)
            try:
                try:
                    write_all(fd, data)
                    if old: os.fchmod(fd, stat.S_IMODE(old.st_mode) & 0o777)
                    os.fsync(fd)
                finally: os.close(fd)
                if args.create: no_replace(parent, temporary, parent, name)
                else:
                    latest = os.stat(name, dir_fd=parent, follow_symlinks=False)
                    require((latest.st_dev, latest.st_ino, latest.st_mtime_ns, latest.st_size) ==
                            (old.st_dev, old.st_ino, old.st_mtime_ns, old.st_size), "FILE_CHANGED", "The file changed while saving")
                    os.replace(temporary, name, src_dir_fd=parent, dst_dir_fd=parent)
                os.fsync(parent)
            finally:
                try: os.unlink(temporary, dir_fd=parent)
                except FileNotFoundError: pass
        return {**common, "sha256": hashlib.sha256(data).hexdigest(), "bytes_written": len(data)}
    if args.operation == "mkdir":
        with parent_fd(vol, args.path) as (parent, name): os.mkdir(name, 0o755, dir_fd=parent)
    elif args.operation in ("rename", "copy", "copy-tree"):
        selected = checked_entry(vol, args)
        destvol = vol if args.operation == "rename" else volume(args, destination=True)
        require(not destvol["read_only"], "READ_ONLY", "The destination directory is read-only")
        require(bool(path_parts(args.destination)), "ROOT_PROTECTED", "Choose a file or directory name")
        with parent_fd(vol, args.path) as (source, name), parent_fd(destvol, args.destination) as (dest, target):
            current = os.stat(name, dir_fd=source, follow_symlinks=False)
            require(entry_identity(current) == selected["entry_token"], "ENTRY_CHANGED", "The selected entry changed")
            if args.operation == "copy-tree":
                def recheck_destination(parent_id):
                    current_volume = volume(args, destination=True)
                    with parent_fd(current_volume, args.destination) as (current_dir, _):
                        actual = os.fstat(current_dir)
                        require((actual.st_dev, actual.st_ino) == parent_id, 'DESTINATION_CHANGED',
                                'The destination directory moved during copying')
                counts = file_tree.copy(source, name, dest, target, selected["entry_token"],
                                        entry_identity, no_replace, write_all, recheck_destination)
                return {**common, **counts, "destination": args.destination, "published": True}
            if args.operation == "rename": no_replace(source, name, dest, target)
            else:
                require(selected["type"] == "file", "NOT_REGULAR", "Copy supports regular files")
                with file_fd(vol, args.path) as input_fd:
                    require(entry_identity(os.fstat(input_fd)) == selected["entry_token"],
                            "ENTRY_CHANGED", "The selected file changed before copying")
                    temporary = ".mainline-copy-" + secrets.token_hex(12)
                    output_fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC,
                                        0o600, dir_fd=dest)
                    try:
                        try:
                            while True:
                                data = os.read(input_fd, 1024 * 1024)
                                if not data: break
                                write_all(output_fd, data)
                            require(entry_identity(os.fstat(input_fd)) == selected["entry_token"],
                                    "ENTRY_CHANGED", "The source changed while copying")
                            os.fchmod(output_fd, selected["mode"] & 0o777)
                            os.fsync(output_fd)
                        finally: os.close(output_fd)
                        no_replace(dest, temporary, dest, target)
                        os.fsync(dest)
                    finally:
                        try: os.unlink(temporary, dir_fd=dest)
                        except FileNotFoundError: pass
    elif args.operation == "delete":
        selected = checked_entry(vol, args)
        with parent_fd(vol, args.path) as (parent, name):
            require(entry_identity(os.stat(name, dir_fd=parent, follow_symlinks=False)) == selected["entry_token"],
                    "ENTRY_CHANGED", "The selected entry changed before removal")
            if selected["type"] == "directory": os.rmdir(name, dir_fd=parent)
            elif selected["type"] in ("file", "symlink"): os.unlink(name, dir_fd=parent)
            else: raise ShellError("UNSUPPORTED_ENTRY", "Special files cannot be removed here")
    elif args.operation in ("chmod", "chown"):
        selected = checked_entry(vol, args)
        require(selected["metadata_supported"], "METADATA_UNAVAILABLE", "Metadata cannot be changed for this entry")
        mode = int(args.mode, 8)
        uid = int(args.uid, 10) if args.uid else -1
        gid = int(args.gid, 10) if args.gid else -1
        if args.operation == "chmod":
            require(0 <= mode <= 0o777, "INVALID_MODE", "Only ordinary user permissions are supported")
        else:
            require(uid in (-1, os.getuid()), "OWNER_UNAVAILABLE", "A user session cannot transfer ownership to another user")
            require(gid == -1 or gid in set(os.getgroups()) | {os.getgid()},
                    "GROUP_UNAVAILABLE", "Choose a group this user belongs to")
            require(uid != -1 or gid != -1, "INVALID_OWNER", "Choose an owner or group")
        with parent_fd(vol, args.path) as (parent, name):
            fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC, dir_fd=parent)
            try:
                current = os.fstat(fd)
                require(entry_identity(current) == selected["entry_token"],
                        "ENTRY_CHANGED", "The selected entry changed before metadata was updated")
                require(current.st_uid == os.getuid() and
                        (stat.S_ISDIR(current.st_mode) or stat.S_ISREG(current.st_mode) and current.st_nlink == 1),
                        "METADATA_UNAVAILABLE", "Metadata cannot be changed for this entry")
                if args.operation == "chmod": os.fchmod(fd, mode)
                else: os.fchown(fd, uid, gid)
            finally: os.close(fd)
    else:
        raise ShellError("NOT_AVAILABLE", "This operation needs a desktop service adapter")
    if args.operation in ("chmod", "chown"):
        return {**common, "entry": entry(vol, args.path)}
    return common


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--desktop", action="store_true")
    # Compatibility with the existing UI's old prefix, not fixture behavior.
    parser.add_argument("--fixture", help=argparse.SUPPRESS)
    parser.add_argument("operation", choices=("inventory", "mount", "unmount", "list", "stat", "read", "write", "mkdir", "rename", "copy", "copy-tree", "delete", "chmod", "chown", "resolve", "pack", "unpack", "preview-trash", "trash", "restore-trash"))
    for name in ("volume", "expected-volume-token", "destination-volume", "expected-destination-volume-token",
                 "expected-entry-token", "expected-sha256", "destination", "text-file", "selection-file", "expected-selection-sha256", "batch", "kinds", "uid", "gid"):
        parser.add_argument("--" + name, default="")
    parser.add_argument("--path", default="/")
    parser.add_argument("--mode", default="0644")
    parser.add_argument("--query", default="")
    parser.add_argument("--kind", default="all")
    parser.add_argument("--order", default="name")
    parser.add_argument("--offset", type=int, default=0)
    parser.add_argument("--limit", type=int, default=64)
    parser.add_argument("--max-bytes", type=int, default=MAX_TEXT)
    parser.add_argument("--age-days", type=int, default=0)
    parser.add_argument("--confirm", action="store_true")
    parser.add_argument("--create", action="store_true")
    args = parser.parse_args(argv)
    def cancel(signum, frame):
        # Unwind descriptor/temp-file finally blocks. A signal after an atomic
        # commit may mean the change already happened; never promise a rollback.
        raise ShellError("CANCELLED", "The file operation was interrupted. Refresh before retrying")
    previous_handler = signal.signal(signal.SIGTERM, cancel)
    try:
        try: value = execute(args)
        except (ShellError, OSError, ValueError) as error: value = result_error(error)
    finally:
        signal.signal(signal.SIGTERM, previous_handler)
    print(json.dumps(value, ensure_ascii=False))
    return 0 if value.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
