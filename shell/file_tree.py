# SPDX-License-Identifier: MIT
"""Copy a selected directory to a new name in a user-owned volume."""
import os
import secrets
import shutil
import stat

from common import require

DIRECTORY = os.O_DIRECTORY | os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC


def stamp(st):
    return st.st_dev, st.st_ino, st.st_mode, st.st_size, st.st_mtime_ns, st.st_ctime_ns


def walk(root, dest_parent):
    """Keep the original file manager's path, size and entry limits."""
    records = {}
    seen = set()
    size = 0
    device = os.fstat(root).st_dev
    def visit(directory, prefix, depth):
        nonlocal size
        info = os.fstat(directory)
        require(depth <= 64, 'TREE_DEPTH_LIMIT', 'Directory nesting exceeds 64 levels')
        require((info.st_dev,info.st_ino) != dest_parent, 'INVALID_DESTINATION', 'Choose a destination outside the source')
        with os.scandir(directory) as entries:
            for child in entries:
                path = prefix + (child.name,)
                require(len(records) < 10000 and len(os.fsencode('/'.join(path))) <= 4096,
                        'TREE_ENTRY_LIMIT', 'Directory copy exceeds the file manager limits')
                st = os.stat(child.name, dir_fd=directory, follow_symlinks=False)
                require(st.st_dev == device, 'NESTED_MOUNT', 'Copy mounted filesystems separately')
                require(stat.S_ISDIR(st.st_mode) or stat.S_ISREG(st.st_mode) or stat.S_ISLNK(st.st_mode),
                        'SPECIAL_FILE_REJECTED', 'The folder contains a special file')
                records[path] = stamp(st)
                key = st.st_dev, st.st_ino
                if stat.S_ISREG(st.st_mode) and key not in seen:
                    size += st.st_size
                    require(size <= 8*1024**3, 'TREE_BYTE_LIMIT', 'Directory copy exceeds 8 GiB')
                seen.add(key)
                if stat.S_ISDIR(st.st_mode):
                    fd = os.open(child.name, DIRECTORY, dir_fd=directory)
                    try:
                        require(stamp(os.fstat(fd)) == records[path], 'ENTRY_CHANGED', 'A source directory changed')
                        visit(fd, path, depth+1)
                    finally:
                        os.close(fd)
        require(stamp(os.fstat(directory)) == stamp(info), 'ENTRY_CHANGED', 'A source directory changed')
    visit(root, (), 0)
    return records


def copy(source_parent, name, destination, target, token, identity, publish, write_all, check_destination):
    root = os.open(name, DIRECTORY, dir_fd=source_parent)
    wrapper = '.mainline-tree-' + secrets.token_hex(16)
    container = -1
    created = False
    links = {}
    counts = dict(files=0, directories=1, symlinks=0, bytes_copied=0)
    try:
        selected = os.fstat(root)
        require(identity(selected) == token, 'ENTRY_CHANGED', 'Select the current directory')
        dest = os.fstat(destination)
        parent_id = dest.st_dev, dest.st_ino
        records = walk(root, parent_id)
        os.mkdir(wrapper, 0o700, dir_fd=destination)
        created = True
        container = os.open(wrapper, DIRECTORY, dir_fd=destination)
        os.mkdir('tree', 0o700, dir_fd=container)
        stage = os.open('tree', DIRECTORY, dir_fd=container)
        def transfer(src, dst, prefix):
            for entry in os.listdir(src):
                path = prefix + (entry,)
                st = os.stat(entry, dir_fd=src, follow_symlinks=False)
                require(stamp(st) == records.get(path), 'ENTRY_CHANGED', 'The source changed during copying')
                inode = st.st_dev, st.st_ino
                if stat.S_ISDIR(st.st_mode):
                    os.mkdir(entry, 0o700, dir_fd=dst)
                    source_fd = os.open(entry, DIRECTORY, dir_fd=src)
                    try:
                        require(stamp(os.fstat(source_fd)) == records[path], 'ENTRY_CHANGED', 'Source directory changed')
                        target_fd = os.open(entry, DIRECTORY, dir_fd=dst)
                        try: transfer(source_fd, target_fd, path)
                        finally: os.close(target_fd)
                    finally: os.close(source_fd)
                    counts['directories'] += 1
                elif stat.S_ISLNK(st.st_mode):
                    os.symlink(os.readlink(entry, dir_fd=src), entry, dir_fd=dst)
                    counts['symlinks'] += 1
                else:
                    if inode in links:
                        os.link(links[inode], entry, src_dir_fd=stage, dst_dir_fd=dst, follow_symlinks=False)
                    else:
                        source_fd = os.open(entry, os.O_RDONLY|os.O_NOFOLLOW|os.O_NONBLOCK|os.O_CLOEXEC, dir_fd=src)
                        try:
                            require(stamp(os.fstat(source_fd)) == records[path], 'ENTRY_CHANGED', 'Source file changed')
                            out = os.open(entry, os.O_CREAT|os.O_EXCL|os.O_WRONLY|os.O_CLOEXEC, 0o600, dir_fd=dst)
                            try:
                                remaining = st.st_size
                                while remaining:
                                    block = os.read(source_fd, min(remaining, 1024*1024))
                                    require(bool(block), 'ENTRY_CHANGED', 'Source file shrank during copying')
                                    write_all(out, block)
                                    remaining -= len(block)
                                require(stamp(os.fstat(source_fd)) == records[path],
                                        'ENTRY_CHANGED', 'Source file changed during copying')
                                os.fchmod(out, stat.S_IMODE(st.st_mode) & 0o777)
                                os.utime(out, ns=(st.st_atime_ns,st.st_mtime_ns))
                                os.fsync(out)
                            finally: os.close(out)
                        finally: os.close(source_fd)
                        links[inode] = '/'.join(path)
                        counts['bytes_copied'] += st.st_size
                    counts['files'] += 1
            info = os.fstat(src)
            os.fchmod(dst, info.st_mode & 0o777)
            os.utime(dst, ns=(info.st_atime_ns,info.st_mtime_ns))
            os.fsync(dst)
        try:
            transfer(root, stage, ())
            require(walk(root,parent_id) == records and
                    identity(os.stat(name,dir_fd=source_parent,follow_symlinks=False)) == token,
                    'ENTRY_CHANGED', 'Source changed before the copy could be published')
            check_destination(parent_id)
            publish(container,'tree',destination,target)
            os.fsync(destination)
        finally: os.close(stage)
        return counts
    finally:
        os.close(root)
        if container >= 0:
            try:
                # Restore owner access to partial copied directories before removing them.
                if 'tree' in os.listdir(container):
                    for _, _, _, fd in os.fwalk('tree',topdown=True,dir_fd=container,follow_symlinks=False):
                        os.fchmod(fd,0o700)
                    shutil.rmtree('tree',dir_fd=container)
            finally: os.close(container)
        if created: os.rmdir(wrapper, dir_fd=destination)
