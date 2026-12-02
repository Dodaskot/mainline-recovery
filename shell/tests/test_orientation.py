#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Use a private SensorProxy fixture and independently read real Sway output transforms."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from gi.repository import Gio, GLib

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import orientation as rot

XML = f"""<node><interface name="{rot.SERVICE}">
<method name="ClaimAccelerometer"/><method name="ReleaseAccelerometer"/>
<property name="HasAccelerometer" type="b" access="read"/>
<property name="AccelerometerOrientation" type="s" access="read"/>
</interface></node>"""


def sensor(log):
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    def method(_bus,_sender,_path,_interface,method,_params,request):
        with log.open('a') as f: print(method, file=f)
        request.return_value(None)
    def prop(_bus,_sender,_path,_interface,name):
        return GLib.Variant('b', True) if name=='HasAccelerometer' else GLib.Variant('s','left-up')
    interface = Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0]
    bus.register_object(rot.PATH,interface,method,prop,None)
    Gio.bus_own_name_on_connection(bus,rot.SERVICE,Gio.BusNameOwnerFlags.NONE,None,None)
    GLib.MainLoop().run()


def wait_for(check):
    for _ in range(120):
        value=check()
        if value: return value
        time.sleep(.05)
    raise RuntimeError(f'Timed out waiting for {check}')


def exercise():
    assert rot.select_output([{'name':'HDMI-A-1','active':True}],None) is None
    assert rot.select_output([{'name':'DSI-1','active':True},{'name':'eDP-1','active':True}],None) is None
    with tempfile.TemporaryDirectory() as name:
        work=Path(name)
        config=work/'sway.conf'
        config.write_text('output * mode 540x960\nseat seat0 fallback true\n')
        control=work/'config/mainline-shell/orientation.json'
        log=work/'calls'
        state=work/'state.json'
        env=dict(os.environ,XDG_RUNTIME_DIR=name,XDG_CONFIG_HOME=str(work/'config'),
                 DBUS_SYSTEM_BUS_ADDRESS=os.environ['DBUS_SESSION_BUS_ADDRESS'],
                 WLR_BACKENDS='headless',WLR_RENDERER='pixman',WLR_LIBINPUT_NO_DEVICES='1',
                 MAINLINE_SHELL_ROTATION_OUTPUT='HEADLESS-1',MAINLINE_SHELL_ROTATION_STATE=str(state))
        for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK'): env.pop(key,None)
        children=[]
        try:
            children.append(subprocess.Popen(['sway','-c',config],env=env,stderr=subprocess.DEVNULL))
            env['SWAYSOCK']=str(wait_for(lambda:next(work.glob('sway-ipc*.sock'),None)))
            children.append(subprocess.Popen([sys.executable,__file__,'--sensor',str(log)],env=env))
            children.append(subprocess.Popen([sys.executable,'-B',rot.__file__],env=env))
            wait_for(lambda:state.exists() and json.loads(state.read_text())['available'])
            def transform():
                return json.loads(subprocess.check_output(['swaymsg','-rt','get_outputs'],env=env))[0]['transform']
            assert transform()=='normal' and not log.exists()
            rot.atomic_json(control,{'enabled':True})
            wait_for(lambda:transform()=='270')
            assert log.read_text().splitlines()==['ClaimAccelerometer']
            rot.atomic_json(control,{'enabled':False})
            wait_for(lambda:'ReleaseAccelerometer' in log.read_text())
            rot.atomic_json(control,{'enabled':True})
            wait_for(lambda:log.read_text().count('ClaimAccelerometer')==2)
            assert transform()=='270'
            print(json.dumps({'sensor':'private D-Bus fixture','compositor':'real Sway headless',
                              'orientation':'left-up','output_transform':transform(),'release_on_lock':True}))
        finally:
            for child in reversed(children):
                child.terminate()
                child.wait(timeout=4)


if __name__=='__main__':
    if sys.argv[1:2] == ['--sensor']:
        sensor(Path(sys.argv[2]))
    else:
        from private_bus import start_private_test
        start_private_test()
        exercise()
