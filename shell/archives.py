# SPDX-License-Identifier: MIT
"""Build and extract ordinary user tar archives on descriptor-pinned directories."""
from contextlib import contextmanager, suppress
import json
import os
from pathlib import Path, PurePosixPath
import secrets
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import time

from common import ShellError, require
if not (Path(__file__).parent / 'archive_members.py').is_file():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from archive_members import archive_stem, tar_info
import file_types

DIR = os.O_DIRECTORY | os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW
READ = os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK
LIMIT = 1 << 20


@contextmanager
def directory(root, parts, create=False):
    fd = os.dup(root)
    try:
        for part in parts:
            if create:
                with suppress(FileExistsError):
                    os.mkdir(part, 0o700, dir_fd=fd)
            child = os.open(part, DIR, dir_fd=fd)
            os.close(fd)
            fd = child
        yield fd
    finally:
        os.close(fd)


def names(root, request, identity, digest, exclude=()):
    require(type(request) is dict and type(request.get('all')) is bool and type(request.get('names')) is list,
            'INVALID_SELECTION', 'Choose entries in Files')
    listed = request['names']
    require(len(listed) <= 512 and all(type(n) is str and n and '/' not in n and n not in ('.','..') for n in listed)
            and len(listed)==len(set(listed)), 'INVALID_SELECTION', 'The selection contains an invalid entry')
    if request['all']:
        current = {name: identity(os.stat(name, dir_fd=root, follow_symlinks=False)) for name in os.listdir(root)
                   if name not in exclude}
        require(request.get('revision') == digest(sorted(current.items())), 'SELECTION_CHANGED',
                'The folder changed after Select all. Review the current entries.')
        result = sorted(current.keys() - set(listed))
    else:
        tokens = request.get('tokens')
        require(type(tokens) is list and len(listed)==len(tokens), 'INVALID_SELECTION', 'Select the current entries again')
        for name, token in zip(listed,tokens):
            require(identity(os.stat(name,dir_fd=root,follow_symlinks=False))==token, 'SELECTION_CHANGED',
                    'A selected entry changed. Select it again.')
        result = listed
    require(result,'NOTHING_SELECTED','Select at least one entry')
    return result


def records(root, selected, identity, destination):
    rows = {}
    device = os.fstat(root).st_dev
    def visit(parent, name, path):
        st = os.stat(name, dir_fd=parent, follow_symlinks=False)
        require(st.st_dev == device, 'NESTED_MOUNT', 'Archive mounted filesystems separately')
        require(len(rows) < LIMIT and len(path) <= 128, 'ARCHIVE_LIMIT', 'The archive exceeds its entry or nesting limit')
        require(stat.S_ISREG(st.st_mode) or stat.S_ISDIR(st.st_mode) or stat.S_ISLNK(st.st_mode),
                'UNSUPPORTED_ENTRY', 'The selection contains a special file')
        rows[path] = identity(st)
        if stat.S_ISDIR(st.st_mode):
            require((st.st_dev,st.st_ino)!=destination, 'INVALID_DESTINATION', 'Choose a destination outside the selected folders')
            with directory(parent,[name]) as child:
                require(identity(os.fstat(child))==rows[path], 'SELECTION_CHANGED', 'A selected directory changed')
                for leaf in sorted(os.listdir(child)):
                    visit(child,leaf,path+(leaf,))
    for name in selected:
        visit(root,name,(name,))
    return rows


def unused(fd, name):
    try:
        os.stat(name, dir_fd=fd, follow_symlinks=False)
    except FileNotFoundError:
        return
    raise ShellError('DESTINATION_EXISTS','An entry with the destination name already exists')


def staged_at(parent, name, st):
    try:
        return os.path.samestat(os.stat(name,dir_fd=parent,follow_symlinks=False),st)
    except FileNotFoundError:
        return False


def publish_new(parent, temporary, name, st, publish):
    require(staged_at(parent,temporary,st), 'STAGE_CHANGED', 'The staged archive output moved')
    try:
        publish(parent,temporary,parent,name)
    except FileExistsError as error:
        raise ShellError('DESTINATION_EXISTS','An entry with the destination name already exists') from error
    os.fsync(parent)


@contextmanager
def zstd_stream(fd, reading):
    args = ['zstd','-q','-dc'] if reading else ['zstd','-q','-c']
    with subprocess.Popen(args,stdin=fd if reading else subprocess.PIPE,stdout=subprocess.PIPE if reading else fd,
                          stderr=subprocess.DEVNULL) as process:
        stream = process.stdout if reading else process.stdin
        try:
            yield stream
            if reading:
                while stream.read(1024*1024):
                    pass
            stream.close()
            require(process.wait()==0,'ARCHIVE_STREAM_ERROR','The compressed archive stream failed')
        finally:
            if process.poll() is None:
                process.kill()
            stream.close()


def pack(root, dest, target, request, args, identity, digest, publish, recheck, write_all):
    require(target.lower().endswith('.tar.zst') and len(target)>8, 'INVALID_DESTINATION', 'Use a .tar.zst archive name')
    unused(dest,target)
    selected = names(root,request,identity,digest)
    dst = os.fstat(dest)
    rows = records(root,selected,identity,(dst.st_dev,dst.st_ino))
    kinds = file_types.parse(args.kinds)
    part = '.mainline-archive-' + secrets.token_hex(16)
    out = os.open(part,os.O_WRONLY|os.O_CREAT|os.O_EXCL|os.O_NOFOLLOW|os.O_CLOEXEC,0o600,dir_fd=dest)
    staged = os.fstat(out)
    try:
        count = size = 0
        with zstd_stream(out,False) as stream, tarfile.open(fileobj=stream,mode='w|',format=tarfile.PAX_FORMAT) as tar:
            for path, token in rows.items():
                with directory(root,path[:-1]) as parent:
                    name = path[-1]
                    st = os.stat(name,dir_fd=parent,follow_symlinks=False)
                    require(identity(st)==token,'SELECTION_CHANGED','A selected entry changed during archiving')
                    if kinds and not stat.S_ISDIR(st.st_mode) and file_types.kind_of(name) not in kinds:
                        continue
                    item = tar_info(parent,name,st,'/'.join(path))
                    if item.isreg():
                        with os.fdopen(os.open(name,READ,dir_fd=parent),'rb') as source:
                            require(identity(os.fstat(source.fileno()))==token,'SELECTION_CHANGED','A selected file changed')
                            tar.addfile(item,source)
                            size += item.size
                    else:
                        tar.addfile(item)
                    count += 1
        require(count,'NOTHING_SELECTED','No selected entries match these file types')
        # Recovery Files can inspect the published archive's zstd skippable footer.
        manifest = json.dumps({'schema':'a22x.files.v1','source':{'volume':args.volume,'folder':args.path},
                               'created':int(time.time()),'entries':count,'bytes':size,'top':selected[:64]},
                              ensure_ascii=False).encode()
        tail = manifest+struct.pack('<Q',len(manifest))+b'a22xtar1'
        write_all(out,struct.pack('<II',0x184D2A5E,len(tail))+tail)
        os.fsync(out)
        stored = os.fstat(out).st_size
        source = os.fstat(root)
        temporary = [part] if (source.st_dev,source.st_ino)==(dst.st_dev,dst.st_ino) else []
        names(root,request,identity,digest,temporary)
        require(records(root,selected,identity,(dst.st_dev,dst.st_ino))==rows,'SELECTION_CHANGED',
                'The selection changed before the archive was published')
        recheck()
        publish_new(dest,part,target,staged,publish)
        return {'archive':{'volume':args.destination_volume,'path':args.destination,'bytes':stored},
                'entries':count,'bytes':size,'published':True}
    finally:
        os.close(out)
        if staged_at(dest,part,staged):
            os.unlink(part,dir_fd=dest)


def safe_parts(value):
    path = PurePosixPath(value)
    require(not path.is_absolute() and '..' not in path.parts and '\0' not in value and len(path.parts)<=128,
            'ARCHIVE_UNSAFE','The archive contains an unsafe path')
    return path.parts


def unpack(src, parent, target, name, token, identity, publish, recheck):
    require(identity(os.fstat(src))==token,'ENTRY_CHANGED','The archive changed before extraction')
    unused(parent,target)
    stage = '.mainline-extract-' + secrets.token_hex(16)
    os.mkdir(stage,0o700,dir_fd=parent)
    staged = os.stat(stage,dir_fd=parent,follow_symlinks=False)
    try:
        count = size = 0
        dirs = {}
        links = []
        visited = set()
        with directory(parent,[stage]) as root:
            with (zstd_stream(src,True) if name.lower().endswith('.tar.zst') else os.fdopen(os.dup(src),'rb')) as stream:
                with tarfile.open(fileobj=stream,mode='r|*') as tar:
                    for m in tar:
                        parts = safe_parts(m.name)
                        if not parts and m.isdir():
                            continue
                        require(parts and parts not in visited and len(visited)<LIMIT,'ARCHIVE_UNSAFE',
                                'The archive contains an invalid or repeated entry')
                        visited.add(parts)
                        with directory(root,parts[:-1],create=True) as dst:
                            leaf=parts[-1]
                            if m.isdir():
                                with directory(dst,[leaf],create=True):
                                    pass
                                dirs[parts] = (m.mode & 0o755,m.mtime)
                            elif m.issym():
                                link = PurePosixPath(m.linkname)
                                joined = os.path.normpath(str(PurePosixPath(*parts[:-1]) / link))
                                require(m.linkname and not link.is_absolute() and joined!='..' and not joined.startswith('../'),
                                        'ARCHIVE_UNSAFE','A symbolic link leaves the extraction folder')
                                os.symlink(m.linkname,leaf,dir_fd=dst)
                                links.append(parts)
                            elif m.islnk():
                                origin = safe_parts(m.linkname)
                                require(origin and origin in visited,'ARCHIVE_UNSAFE','A hard link has no extracted source')
                                with directory(root,origin[:-1]) as other:
                                    require(stat.S_ISREG(os.stat(origin[-1],dir_fd=other,follow_symlinks=False).st_mode),
                                            'ARCHIVE_UNSAFE','The hard link source must be a regular file')
                                    os.link(origin[-1],leaf,src_dir_fd=other,dst_dir_fd=dst,follow_symlinks=False)
                            elif m.isfile():
                                space = os.fstatvfs(dst)
                                require(0<=m.size<=space.f_bavail*space.f_frsize,'INSUFFICIENT_SPACE','Insufficient space to extract the archive')
                                with os.fdopen(os.open(leaf,os.O_CREAT|os.O_EXCL|os.O_WRONLY|os.O_CLOEXEC,0o600,dir_fd=dst),'wb') as out:
                                    with tar.extractfile(m) as content:
                                        shutil.copyfileobj(content,out,1024*1024)
                                    out.flush()
                                    os.fchmod(out.fileno(),m.mode & 0o755)
                                    os.utime(out.fileno(),(m.mtime,m.mtime))
                                    os.fsync(out.fileno())
                                size+=m.size
                            else:
                                raise ShellError('ARCHIVE_UNSAFE','The archive contains a special entry')
                        count+=1
            require(count,'EMPTY_ARCHIVE','The archive contains no entries')
            rootpath = os.path.realpath('/proc/self/fd/'+str(root))
            for parts in links:
                require(os.path.commonpath([rootpath,os.path.realpath(os.path.join(rootpath,*parts))])==rootpath,
                        'ARCHIVE_UNSAFE','A symbolic link leaves the extraction folder')
            for path,(mode,mtime) in sorted(dirs.items(),key=lambda i:-len(i[0])):
                with directory(root,path) as fd:
                    os.utime(fd,(mtime,mtime))
                    os.fchmod(fd,mode | 0o700)
                    os.fsync(fd)
        require(identity(os.fstat(src))==token,'ENTRY_CHANGED','The archive changed during extraction')
        recheck()
        publish_new(parent,stage,target,staged,publish)
        return {'entries':count,'bytes':size,'published':True}
    except (tarfile.TarError, EOFError, OverflowError) as error:
        raise ShellError('ARCHIVE_DAMAGED','The archive could not be read') from error
    finally:
        if staged_at(parent,stage,staged):
            shutil.rmtree(stage,dir_fd=parent)
