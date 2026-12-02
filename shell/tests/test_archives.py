#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive Files' archive routes using a temporary Home and an unmounted private bus."""
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'shell'))
import archives
import files


def exercise(binary=None):
    with tempfile.TemporaryDirectory(prefix='mainline-archives-') as tmp:
        base=Path(tmp)
        home=base/'home'; home.mkdir(mode=0o700)
        run=base/'runtime'; run.mkdir(mode=0o700)
        cfg=base/'config'; cfg.mkdir(mode=0o700)
        source=home/'source-folder'; source.mkdir()
        (source/'inside.txt').write_text('Synthetic archive payload\n')
        (source/'link').symlink_to('inside.txt')
        picture=home/'sample.ppm'; picture.write_bytes(b'P6\n1 1\n255\nabc')
        env=dict(os.environ, HOME=str(home),XDG_CONFIG_HOME=str(cfg),XDG_RUNTIME_DIR=str(run),
                 XDG_DATA_HOME=str(base/'data'),XDG_CACHE_HOME=str(base/'cache'), DBUS_SYSTEM_BUS_ADDRESS='unix:path='+str(run/'absent'),
                 MAINLINE_SHELL_LIBDIR=str(ROOT/'shell'))
        if binary:
            subprocess.run([binary,'--archives'],env=env,check=True,timeout=40)
        def call(op,*args,ok=True):
            cmd=[sys.executable,'-B',ROOT/'shell/files.py','--desktop',op,*args]
            proc=subprocess.run(cmd,capture_output=True,env=env,timeout=15)
            result=json.loads(proc.stdout)
            assert result['ok']==ok and (proc.returncode==0)==ok,(op,result,proc.stderr)
            return result
        token=next(v['volume_token'] for v in call('inventory')['volumes'] if v['id']=='home')
        common=['--volume','home','--expected-volume-token',token]
        listing=call('list',*common)
        selection=run/'selection.json'
        def select(**values):
            selection.write_text(json.dumps(values));selection.chmod(0o600)
        def pack(name,ok=True):
            return call('pack',*common,'--selection-file',str(selection),'--destination-volume','home',
                        '--expected-destination-volume-token',token,'--destination','/'+name,'--confirm',ok=ok)
        def unpack(name,ok=True,version=None):
            version=version or call('stat',*common,'--path','/'+name)['entry']['entry_token']
            return call('unpack',*common,'--path','/'+name,'--expected-entry-token',version,'--confirm',ok=ok)
        entries={item['name']:item['entry_token'] for item in listing['entries']}
        picked=['source-folder','sample.ppm']
        select(all=False,names=picked,tokens=[entries[n] for n in picked])
        saved=pack('result.tar.zst')
        assert saved['published'] and saved['entries']==4
        assert pack('result.tar.zst',False)['error']['code']=='DESTINATION_EXISTS'
        result=unpack('result.tar.zst')
        assert result['published'] and (home/'result/source-folder/link').is_symlink()
        assert (home/'result/source-folder/link').read_bytes()==(source/'inside.txt').read_bytes()
        assert (home/'result/sample.ppm').read_bytes()==picture.read_bytes()
        assert unpack('result.tar.zst',False)['error']['code']=='DESTINATION_EXISTS'
        assert unpack('result.tar.zst',False,'0'*64)['error']['code']=='ENTRY_CHANGED'
        old=picture.read_bytes();picture.write_bytes(old+b'changed')
        assert pack('stale.tar.zst',False)['error']['code']=='SELECTION_CHANGED'
        select(all=True,names=[],revision=listing['listing_revision'])
        assert pack('all-changed.tar.zst',False)['error']['code']=='SELECTION_CHANGED'
        now=call('list',*common)
        select(all=True,names=[item['name'] for item in now['entries'] if item['name']!='sample.ppm'],
               revision=now['listing_revision'])
        assert pack('except.tar.zst')['entries']==1
        outside=base/'outside';outside.write_text('preserved')
        with tarfile.open(home/'unsafe.tar','w') as archive:
            link=tarfile.TarInfo('unsafe-link'); link.type=tarfile.SYMTYPE;link.linkname='../outside';archive.addfile(link)
        assert unpack('unsafe.tar',False)['error']['code']=='ARCHIVE_UNSAFE'
        assert not (home/'unsafe').exists() and outside.read_text()=='preserved'
        with tarfile.open(home/'safe.tar.gz','w:gz') as archive:
            data=b'file'; info=tarfile.TarInfo('first');info.size=len(data);archive.addfile(info,io.BytesIO(data))
            link=tarfile.TarInfo('second');link.type=tarfile.LNKTYPE;link.linkname='first';archive.addfile(link)
        assert unpack('safe.tar.gz')['published']
        assert os.path.samefile(home/'safe/first',home/'safe/second')
        # A competing writer creates the final name after the initial check.
        parent=os.open(home,files.DIRECTORY)
        try:
            def other_writer(src,tmp,dst,name):
                fd=os.open(name,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600,dir_fd=dst)
                try: os.write(fd,b'first publication')
                finally: os.close(fd)
                files.no_replace(src,tmp,dst,name)
            with files.file_fd({'mountpoint':str(home)},'/safe.tar.gz') as fd:
                try:
                    archives.unpack(fd,parent,'concurrent','safe.tar.gz',files.entry_identity(os.fstat(fd)),
                                    files.entry_identity,other_writer,lambda:None)
                except archives.ShellError as error:
                    assert error.code=='DESTINATION_EXISTS'
                else:
                    raise AssertionError('The concurrent destination was replaced')
        finally:
            os.close(parent)
        assert (home/'concurrent').read_bytes()==b'first publication'
        assert not list(home.glob('.mainline-*'))
        print('PASS archive CLI, no-clobber publication, explicit and all-except selection, stale entries, safe links and cleanup')


if __name__=='__main__':
    exercise(*sys.argv[1:])
