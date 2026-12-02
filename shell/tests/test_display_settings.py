#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive Display settings through real Sway, AT-SPI and a virtual pointer."""
import argparse
import hashlib
import json
import os
import socket
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from test_sway_session import ROOT, VirtualPointer, wait_for


def run(artifacts):
    import gi
    gi.require_version('Atspi', '2.0')
    from gi.repository import Atspi, GLib
    artifacts.mkdir(parents=True, exist_ok=True)
    records = []
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        runtime = work/'runtime'
        runtime.mkdir(mode=0o700)
        profile = work/'config/mainline-shell'
        profile.mkdir(parents=True, mode=0o700)
        (profile/'settings.json').write_text('{"theme":"daylight","animation":0}')
        conf = work/'sway.conf'
        conf.write_text('output HEADLESS-1 mode 1280x720 pos 0 0\noutput HEADLESS-2 mode 800x600 pos 1600 0\nseat seat0 fallback true\n')
        env = dict(os.environ, HOME=name, XDG_RUNTIME_DIR=str(runtime), XDG_CONFIG_HOME=str(work/'config'),
                   MAINLINE_SHELL_LIBDIR=str(ROOT/'shell'), WLR_BACKENDS='headless', WLR_RENDERER='pixman',
                   MAINLINE_SHELL_PROFILE='1', WLR_LIBINPUT_NO_DEVICES='1', WLR_HEADLESS_OUTPUTS='1')
        for key in ('WAYLAND_DISPLAY', 'SWAYSOCK', 'DISPLAY'):
            env.pop(key, None)
        with (artifacts/'sway.log').open('w') as sway_log, (artifacts/'renderer.log').open('w') as render_log:
            sway = subprocess.Popen(['sway', '-c', conf], env=env, stderr=sway_log)
            shell = pointer = None
            try:
                env['SWAYSOCK'] = str(wait_for(lambda: next(runtime.glob('sway-ipc*.sock'), None), 'private Sway', sway))
                env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in runtime.glob('wayland-*') if p.is_socket()), None), 'Wayland socket', sway)
                def command(*args):
                    subprocess.run(['swaymsg', '-q', *args], env=env, check=True)
                def outputs():
                    return json.loads(subprocess.check_output(['swaymsg','-rt','get_outputs'], env=env))
                shell = subprocess.Popen([ROOT/'ui/mainline-shell', '--shell', '--gpu', '0'], env=env, stderr=render_log)
                wait_for(lambda:'presented frame=' in (artifacts/'renderer.log').read_text(), 'first shell frame', shell)
                pointer = VirtualPointer(work, env)
                command('create_output')
                probe = ROOT/'ui/mainline-shell-output-modes'
                mode_flags = subprocess.check_output([probe], text=True, env=env, timeout=3).splitlines()
                for line in mode_flags:
                    connector, width, height, refresh = line.split('\t')
                    assert any(o['name'] == connector for o in outputs())
                    assert int(width) > 0 and int(height) > 0 and int(refresh) >= 0
                command('focus','output','HEADLESS-1')
                Atspi.init()
                def find(parent, name, role):
                    def lookup():
                        while GLib.MainContext.default().iteration(False): pass
                        parent.clear_cache()
                        for i in range(parent.get_child_count()):
                            child=parent.get_child_at_index(i)
                            if child and child.get_name()==name and child.get_role()==role:return child
                    return wait_for(lookup,name,shell)
                app=find(Atspi.get_desktop(0),'Mainline Shell',Atspi.Role.APPLICATION)
                def page(name):return find(app,name,Atspi.Role.FRAME)
                def press(frame, label):
                    btn=find(frame,label,Atspi.Role.PUSH_BUTTON)
                    wait_for(lambda:btn.get_state_set().contains(Atspi.StateType.ENABLED),label+' enabled',shell)
                    box=Atspi.Component.get_extents(btn,Atspi.CoordType.WINDOW)
                    assert box.width>0 and box.height>0, (label,box)
                    out=outputs()
                    width=max(o['rect']['x']+o['rect']['width'] for o in out)
                    height=max(o['rect']['y']+o['rect']['height'] for o in out)
                    pointer.send(f'move {box.x+box.width//2} {box.y+box.height//2} {width} {height}')
                    pointer.send('press');pointer.send('release');time.sleep(.4)
                def state(frame, needle):
                    def read():
                        frame.clear_cache();value=frame.get_description() or ''
                        return value if needle in value else None
                    return wait_for(read,needle,shell)
                def shot(label):
                    dst=artifacts/(label+'.png')
                    subprocess.run(['grim','-o','HEADLESS-1',dst],env=env,check=True)
                    return hashlib.sha256(dst.read_bytes()).hexdigest()
                press(page('Home'),'Settings');press(page('Settings'),'Display');frame=page('Display settings')
                state(frame,'HEADLESS-1')
                for case,mode in [('desktop','1280x720'),('portrait','540x960')]:
                    command('output','HEADLESS-1','mode',mode)
                    state(frame,mode.replace('x',' × '))
                    before=outputs()
                    record={'case':case,'before':before,'before_png':shot(case+'-display')}
                    press(frame,'Next output');state(frame,'HEADLESS-2')
                    press(frame,'Larger scale')
                    wait_for(lambda:next(o['scale'] for o in outputs() if o['name']=='HEADLESS-2')==1.25,'requested scale',shell)
                    record['preview']=outputs()
                    record['confirm_png']=shot(case+'-confirm')
                    press(frame,'Revert' if case=='desktop' else 'Keep change')
                    expected=1 if case=='desktop' else 1.25
                    wait_for(lambda:next(o['scale'] for o in outputs() if o['name']=='HEADLESS-2')==expected,'readback',shell)
                    record['after']=outputs()
                    assert all(next(o['scale'] for o in moment if o['name']=='HEADLESS-1')==1 for moment in (before,record['preview'],record['after']))
                    press(frame,'Previous output');state(frame,'HEADLESS-1')
                    records.append(record)
                saved=json.loads((profile/'displays.json').read_text())
                assert any(v.get('scale')==1.25 and 'HEADLESS-2' in k for k,v in saved.items())
                press(frame,'Larger scale');time.sleep(.3)
                assert next(o['scale'] for o in outputs() if o['name']=='HEADLESS-1')==1.25
                client, worker = socket.socketpair(type=socket.SOCK_SEQPACKET)
                supervisor = subprocess.Popen([sys.executable, ROOT/'shell/display_settings.py', '--socket'], stdin=worker, env=env)
                worker.close();client.settimeout(4)
                try:
                    other=json.loads(client.recv(4096))
                    assert other['name']=='HEADLESS-1'
                    client.send(f"larger {other['id']} {other['scale_units']} {other['mode_current']} {other['mode_pick']}".encode())
                    assert 'already open' in json.loads(client.recv(4096))['notice']
                finally:
                    client.close();supervisor.wait(timeout=5)
                command('output','HEADLESS-1','scale','1.5')
                state(frame,'150.00%')
                assert next(o['scale'] for o in outputs() if o['name']=='HEADLESS-1')==1.5
                command('output','HEADLESS-1','scale','1')
                state(frame,'100.00%')
                press(frame,'Larger scale')
                wait_for(lambda:next(o['scale'] for o in outputs() if o['name']=='HEADLESS-1')==1.25,'preview before compositor client exit',shell)
                shell.kill();shell.wait(timeout=5)
                wait_for(lambda:next(o['scale'] for o in outputs() if o['name']=='HEADLESS-1')==1,'rollback after renderer exit',sway)
                client, worker = socket.socketpair(type=socket.SOCK_SEQPACKET)
                supervisor = subprocess.Popen([sys.executable, ROOT/'shell/display_settings.py', '--socket'], stdin=worker, env=env)
                worker.close();client.settimeout(6)
                try:
                    snapshot=json.loads(client.recv(4096))
                    name,old=snapshot['name'],snapshot['scale_units']/10000
                    client.send(f"larger {snapshot['id']} {snapshot['scale_units']} {snapshot['mode_current']} {snapshot['mode_pick']}".encode())
                    assert json.loads(client.recv(4096))['seconds']>0
                    supervisor.terminate();supervisor.wait(timeout=6)
                    assert next(o['scale'] for o in outputs() if o['name']==name)==old
                finally:
                    client.close()
                    if supervisor.poll() is None:supervisor.terminate();supervisor.wait(timeout=6)
                result={'cases':records,'saved':saved,'renderer_crash_rollback':True, 'worker_sigterm_rollback':True, 'concurrent_preview_rejected':True,
                        'external_scale_preserved':True, 'protocol_preferred_modes':mode_flags,
                        'shell_sha256':hashlib.sha256((ROOT/'ui/mainline-shell').read_bytes()).hexdigest()}
                (artifacts/'receipt.json').write_text(json.dumps(result,indent=2)+'\n')
            finally:
                if pointer:pointer.close()
                if shell and shell.poll() is None:shell.terminate();shell.wait(timeout=8)
                sway.terminate();sway.wait(timeout=8)


if __name__=='__main__':
    if '--private-bus' not in sys.argv:
        env=dict(os.environ, GIO_USE_VFS='local', GSETTINGS_BACKEND='memory', LC_ALL='C.UTF-8')
        for key in ('DBUS_SESSION_BUS_ADDRESS','AT_SPI_BUS_ADDRESS','NO_AT_BRIDGE'):env.pop(key,None)
        raise SystemExit(subprocess.call(['dbus-run-session','--',sys.executable,'-B',__file__,'--private-bus',*sys.argv[1:]],env=env))
    sys.argv.remove('--private-bus')
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts',type=Path,required=True)
    run(parser.parse_args().artifacts)
