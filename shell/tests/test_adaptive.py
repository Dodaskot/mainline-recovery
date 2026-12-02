#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Open a real XDG entry through reflowed Home and app grids on headless Sway."""
import argparse
import hashlib
import signal
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from test_sway_session import ROOT, VirtualPointer, wait_for

import gi
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import GdkPixbuf


def point(width,height,apps,x,y):
    height_units=1000 if apps else 938
    scale=min((width-16)/1464,(height-8)/height_units)
    return (round((width-1464*scale)/2+x*scale),round((height-height_units*scale)/2+y*scale))


def portrait_point(width,height,x,y):
    scale=min(width/720,height/1600)
    return round((width-720*scale)/2+x*scale),round((height-1600*scale)/2+y*scale)


def sample(pid):
    # Collect only this shell and its descendants. GPU fdinfo counters are
    # per client and survive idle periods without measuring the user's desktop.
    tree=[pid]; memory=0; cpu=0; gpu={}
    for ident in tree:
        proc=Path('/proc')/str(ident)
        try:
            children=(proc/'task'/str(ident)/'children').read_text().split()
            tree.extend(int(i) for i in children if int(i) not in tree)
            stat=(proc/'stat').read_text().rsplit(')',1)[1].split()
            cpu+=int(stat[11])+int(stat[12])
            for line in (proc/'smaps_rollup').read_text().splitlines():
                if line.startswith('Pss:'):memory+=int(line.split()[1])
            seen=set()
            for f in (proc/'fdinfo').iterdir():
                info=dict(line.split(':',1) for line in f.read_text().splitlines() if ':' in line)
                client=info.get('drm-client-id')
                if not client or client in seen:continue
                seen.add(client)
                for k,v in info.items():
                    if k.startswith('drm-engine-') and v.strip().endswith(' ns'):
                        gpu[k]=gpu.get(k,0)+int(v.split()[0])
        except (FileNotFoundError,ProcessLookupError,PermissionError):pass
    return {'cpu_ticks':cpu,'pss_kib':memory,'gpu_engine_ns':gpu,'processes':len(tree)}


def run(artifacts,gpu):
    artifacts.mkdir(parents=True,exist_ok=True)
    records=[]
    with tempfile.TemporaryDirectory() as name:
        work=Path(name); runtime=work/'run';runtime.mkdir(mode=0o700)
        conf=work/'config';profile=conf/'mainline-shell';profile.mkdir(parents=True,mode=0o700)
        (profile/'settings.json').write_text('{"theme":"daylight","animation":0}')
        apps=work/'data/applications';apps.mkdir(parents=True)
        icons = work/'data/icons/hicolor'
        (icons/'72x72/apps').mkdir(parents=True)
        (icons/'index.theme').write_text('[Icon Theme]\nName=hicolor\nDirectories=72x72/apps\n'
            '[72x72/apps]\nSize=72\nContext=Applications\nType=Fixed\n')
        themed = icons/'72x72/apps/mainline-test-launcher.png'
        local = work/'Mainline test icon.png'
        for file, color in [(themed,0xc529b7ff),(local,0x1acd8aff)]:
            pixbuf=GdkPixbuf.Pixbuf.new(GdkPixbuf.Colorspace.RGB,True,8,48,32)
            pixbuf.fill(color)
            pixbuf.savev(str(file),'png',[],[])
        for i in range(8):
            icon={0:'mainline-test-launcher',2:str(local)}.get(i,'missing-mainline-application')
            (apps/f'app{i}.desktop').write_text(f'[Desktop Entry]\nType=Application\nName=Application {i}\nIcon={icon}\nExec=/usr/bin/touch {work}/launched{i}\n')
        folder=work/'000 Adaptive fixture';folder.mkdir()
        (folder/'inside.txt').write_text('inside')
        empty=work/'empty';empty.mkdir()
        for name in ('mime','glycin-loaders'):
            resource=Path('/usr/share')/name
            if resource.is_dir():(empty/name).symlink_to(resource)
        config=work/'sway.conf';config.write_text('output * mode 1280x720\nseat seat0 fallback true\n'
            'for_window [app_id="^adaptive-"] move to workspace number 2\n')
        env=dict(os.environ,XDG_RUNTIME_DIR=str(runtime),XDG_CONFIG_HOME=str(conf),HOME=str(work),
                 XDG_DATA_HOME=str(work/'data'),XDG_DATA_DIRS=str(empty),MAINLINE_SHELL_LIBDIR=str(ROOT/'shell'),
                 WLR_BACKENDS='headless',WLR_RENDERER='pixman',WLR_LIBINPUT_NO_DEVICES='1',
                 GIO_USE_VFS='local',MAINLINE_SHELL_PROFILE='1')
        for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','AT_SPI_BUS_ADDRESS','NO_AT_BRIDGE'):env.pop(key,None)
        shell=None;pointer=None
        with (artifacts/'compositor.log').open('w') as log,(artifacts/'renderer.log').open('w') as frames:
            sway=subprocess.Popen(['sway','-c',config],env=env,stderr=log)
            try:
                sock=wait_for(lambda:next(runtime.glob('sway-ipc*.sock'),None),'Sway IPC',sway)
                env['SWAYSOCK']=str(sock)
                env['WAYLAND_DISPLAY']=wait_for(lambda:next((p for p in runtime.glob('wayland-*') if p.is_socket()),None),'display',sway).name
                binary=ROOT/'ui/mainline-shell'
                shell=subprocess.Popen([binary,'--shell','--gpu',str(ROOT/'ui/mainline-shell-glass-gpu') if gpu else '0',
                                        '--effects','max' if gpu else 'balanced'],env=env,stderr=frames)
                wait_for(lambda:'presented frame=' in (artifacts/'renderer.log').read_text(),'first frame',shell)
                pointer=VirtualPointer(work,env)
                from adaptive_pages import verify_pages
                for label,width,height,scale in [('desktop',1280,720,1),('tablet',820,900,1),
                                                  ('landscape-phone',680,360,1),('portrait-phone',540,960,2)]:
                    mode=f'{width*scale}x{height*scale}'
                    subprocess.run(['swaymsg','-q','output','HEADLESS-1','mode',mode,'scale',str(scale)],
                                   env=env,check=True)
                    def configured():
                        outputs=json.loads(subprocess.check_output(['swaymsg','-rt','get_outputs'],env=env))
                        return any(o['rect']['width']==width and o['rect']['height']==height and o['scale']==scale for o in outputs)
                    wait_for(configured,mode,shell)
                    wide=width>=600 and width*5>=height*4
                    def click(x,y):
                        pointer.send(f'move {x} {y} {width} {height}');pointer.send('press');pointer.send('release')
                    def shot(page):
                        path=artifacts/(label+'-'+page+'.png')
                        subprocess.run(['grim',path],env=env,check=True)
                        return hashlib.sha256(path.read_bytes()).hexdigest()
                    time.sleep(.65)
                    home=shot('home')
                    # Drag from the physical lower edge, including letterboxed orientations.
                    pointer.send(f'move {width//2} {height-2} {width} {height}')
                    pointer.send('press')
                    pointer.send(f'move {width//2} {height*2//3} {width} {height}')
                    pointer.send('release')
                    time.sleep(.85)
                    # The GPU glass transmits and tints the pixels below its surface.
                    # Sample both known icon centers so a generic fallback cannot pass.
                    def rendered_icons():
                        shot('apps')
                        image=GdkPixbuf.Pixbuf.new_from_file(str(artifacts/(label+'-apps.png')))
                        pixels=image.get_pixels()
                        for index, rgb in [(0,(197,41,183)),(2,(26,205,138))]:
                            x,y=(point(width,height,True,(744 if index else 0)+78,392)
                                 if wide else portrait_point(width,height,78,392+(index//2)*226))
                            px=x*image.get_width()//width;py=y*image.get_height()//height
                            offset=py*image.get_rowstride()+px*image.get_n_channels()
                            color=pixels[offset:offset+3]
                            if any(abs(actual-wanted)>(60 if gpu else 0) for actual,wanted in zip(color,rgb)):
                                return False
                        return True
                    wait_for(rendered_icons,'themed and absolute application icons',shell)
                    catalog=hashlib.sha256((artifacts/(label+'-apps.png')).read_bytes()).hexdigest()
                    assert home!=catalog

                    click(*(point(width,height,True,744+165,336+110) if wide else portrait_point(width,height,180,680)))
                    marker=work/'launched2'
                    wait_for(marker.exists,'third desktop entry launched',shell)
                    marker.unlink()
                    records.append({'case':label,'size':[width,height],'scale':scale,'home_png':home,'apps_png':catalog,
                                    'icons':'themed and absolute file icon pixels matched','action':'GIO launched third desktop entry'})
                    # Dedicated Home request returns to the first view.
                    shell.send_signal(signal.SIGUSR2)
                    time.sleep(.35)
                    records[-1]['workspace_actions'] = verify_pages(shell,env,(width,height),click,shot)
                # Reach quiet state after interaction before sampling.
                time.sleep(2);before=sample(shell.pid);start=time.monotonic()
                time.sleep(5);after=sample(shell.pid);elapsed=time.monotonic()-start
                usage=(after['cpu_ticks']-before['cpu_ticks'])/os.sysconf('SC_CLK_TCK')/elapsed*100
                report={'cases':records,'shell_sha256':hashlib.sha256((Path('/proc')/str(shell.pid)/'exe').read_bytes()).hexdigest(),
                        'gpu_requested':gpu,'idle_sample_seconds':elapsed,'one_core_percent':round(usage,2),
                        'before':before,'after':after,'physical_power_w':None}
                (artifacts/'receipt.json').write_text(json.dumps(report,indent=2)+'\n')
                print(json.dumps(report))
            finally:
                if pointer:pointer.close()
                if shell:shell.terminate();shell.wait(timeout=12)
                sway.terminate();sway.wait(timeout=5)


if __name__=='__main__':
    if '--private-bus' not in sys.argv:
        context = dict(os.environ, GIO_USE_VFS='local', GSETTINGS_BACKEND='memory', LC_ALL='C.UTF-8')
        for key in ('AT_SPI_BUS_ADDRESS','NO_AT_BRIDGE','DBUS_SESSION_BUS_ADDRESS'):
            context.pop(key,None)
        raise SystemExit(subprocess.call(['dbus-run-session','--',sys.executable,'-B',__file__,
                                         '--private-bus',*sys.argv[1:]], env=context))
    sys.argv.remove('--private-bus')
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--artifacts',type=Path,required=True)
    parser.add_argument('--gpu',action='store_true');args=parser.parse_args();run(args.artifacts,args.gpu)
