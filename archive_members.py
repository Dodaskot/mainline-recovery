# SPDX-License-Identifier: MIT
"""Tar member names and metadata shared by Recovery and desktop Files."""
import os
import stat
import tarfile

SUFFIXES = ('.tar.zst.enc', '.tar.zst', '.tar.gz', '.tar.xz', '.tgz', '.tar')


def archive_stem(name):
    lower = name.lower()
    for suffix in SUFFIXES:
        if lower.endswith(suffix) and len(name) > len(suffix):
            return name[:-len(suffix)]
    return None


def tar_info(directory, name, info, arcname):
    item = tarfile.TarInfo(arcname)
    item.mode, item.uid, item.gid, item.mtime = stat.S_IMODE(info.st_mode), info.st_uid, info.st_gid, int(info.st_mtime)
    if stat.S_ISREG(info.st_mode):
        item.type, item.size = tarfile.REGTYPE, info.st_size
    elif stat.S_ISDIR(info.st_mode):
        item.type = tarfile.DIRTYPE
    elif stat.S_ISLNK(info.st_mode):
        item.type, item.linkname = tarfile.SYMTYPE, os.readlink(name, dir_fd=directory)
    elif stat.S_ISFIFO(info.st_mode):
        item.type = tarfile.FIFOTYPE
    else:
        # Sockets and device nodes are not archived: no unpacking here makes them (2026-11-14 review).
        return None
    return item
