#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the material renderer switch through AT-SPI on a headless Sway output."""
import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import tempfile

from PIL import Image, ImageChops

from private_bus import start_private_test
from test_accessibility import ROOT, wait


def exercise(binary, helper, libs, out):
    import gi
    gi.require_version('Atspi', '2.0')
    from gi.repository import Atspi, GLib

    runtime = Path(os.environ['XDG_RUNTIME_DIR'])
    conf = runtime / 'sway.conf'
    conf.write_text('xwayland disable\noutput * mode 540x960\nseat seat0 fallback true\n')
    env = dict(os.environ, WLR_BACKENDS='headless', WLR_RENDERER='pixman', WLR_LIBINPUT_NO_DEVICES='1',
               DBUS_SYSTEM_BUS_ADDRESS=f'unix:path={runtime}/absent-system', MAINLINE_SHELL_PROFILE='1',
               LC_ALL='C', LANGUAGE='en')
    env.pop('MAINLINE_SHELL_GPU', None)
    installed = runtime / 'install'
    installed.mkdir()
    for module in (ROOT / 'shell').glob('*.py'):
        (installed / module.name).symlink_to(module)
    (installed / 'glass_gpu').symlink_to(helper)
    env['MAINLINE_SHELL_LIBDIR'] = str(installed)
    prefs = Path(env['XDG_CONFIG_HOME']) / 'mainline-shell/settings.json'
    prefs.parent.mkdir(exist_ok=True, parents=True)
    prefs.write_text(json.dumps({'theme': 'aurora', 'effects': 2, 'animation': 5}))
    receipt = {}

    @contextmanager
    def child(args, label, extra_env):
        with (out / (label+'.log')).open('wb') as log:
            proc = subprocess.Popen(args, env=dict(env, **extra_env), stdin=subprocess.DEVNULL,
                                    stdout=log, stderr=log)
            try:
                yield proc
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=8)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()

    def find(parent, role, name):
        try:
            for i in range(parent.get_child_count()):
                c = parent.get_child_at_index(i)
                if c and c.get_role() == role and c.get_name() == name:
                    return c
        except GLib.Error:
            pass
        return None

    with child(['sway', '-c', conf], 'sway', {}):
        env['WAYLAND_DISPLAY'] = wait(lambda: next((p.name for p in runtime.glob('wayland-*') if p.is_socket()), None), 'private display')
        env['SWAYSOCK'] = str(wait(lambda: next(runtime.glob('sway-ipc*.sock'), None), 'private IPC'))
        Atspi.init()
        desktop = Atspi.get_desktop(0)
        def run(label, args, extra_env, driver):
            with child([binary, '--shell', '--shell-helper', ROOT/'shell/desktop.py', *args], label, extra_env) as proc:
                app = wait(lambda: find(desktop, Atspi.Role.APPLICATION, 'Mainline Shell'), 'AT-SPI shell')
                def page(name):
                    return wait(lambda: find(app, Atspi.Role.FRAME, name), name)
                def click(name, text):
                    frame = page(name)
                    node = wait(lambda: find(frame, Atspi.Role.PUSH_BUTTON, text), text)
                    assert node.do_action(0)
                click('Home', 'Settings')
                click('Settings', 'Glass')
                glass = page('Glass')
                def gpu_pid():
                    tasks = Path(f'/proc/{proc.pid}/task')
                    for task in tasks.iterdir():
                        try:
                            ids=(task/'children').read_text().split()
                        except FileNotFoundError:
                            continue
                        for pid in ids:
                            try:
                                if Path(f'/proc/{pid}/exe').resolve() == helper:
                                    return int(pid)
                            except FileNotFoundError:
                                pass
                    return None
                log = out / (label+'.log')
                def shot(tag, gpu):
                    def presented_with_material():
                        text = log.read_text()
                        submitted = re.findall(r'shell-profile submit frame=(\d+) [^\n]*?helper_us=(\d+)', text)
                        if not submitted:
                            return False
                        frame, cost = submitted[-1]
                        return bool(int(cost)) == gpu and f'shell-profile presented frame={frame} ' in text
                    wait(presented_with_material, 'presented frame with selected renderer')
                    path = out / (tag+'.png')
                    subprocess.run(['grim', '-o', 'HEADLESS-1', str(path)], env=env, check=True)
                    assert path.stat().st_size>10000
                def toggle():
                    click('Glass', 'Glass on the GPU')
                def saved(value):
                    return wait(lambda: json.loads(prefs.read_text()).get('glass_gpu') is value, 'persisted renderer preference')
                result = driver(glass, gpu_pid, shot, toggle, saved, log)
                assert proc.poll() is None
            wait(lambda: find(desktop, Atspi.Role.APPLICATION, 'Mainline Shell') is None, 'shell exit')
            receipt[label] = result

        gpu_label = 'Glass on the GPU'
        def disable(glass, pid, shot, toggle, saved, log):
            before=wait(pid,'GPU helper from explicit --gpu')
            if libs:
                assert f'LD_LIBRARY_PATH={libs}'.encode() in Path(f'/proc/{before}/environ').read_bytes().split(b'\0')
            shot('on-before', True)
            toggle()
            saved(False)
            wait(lambda: not Path(f'/proc/{before}').exists(), 'helper exit')
            assert pid() is None
            shot('off-before-restart', False)
            return {'helper_before':before,'saved_after':False}

        def enable(glass, pid, shot, toggle, saved, log):
            assert not pid() and json.loads(prefs.read_text())['glass_gpu'] is False
            shot('off-after-restart', False)
            toggle()
            after=wait(pid,'same helper executable restarted')
            saved(True)
            wait(lambda:'glass on the GPU:' in log.read_text(),'GPU handshake')
            if libs:
                assert f'LD_LIBRARY_PATH={libs}'.encode() in Path(f'/proc/{after}/environ').read_bytes().split(b'\0')
            shot('on-after-restart', True)
            return {'restarted_helper':after,'saved_after':True}
        def verify(glass, pid, shot, toggle, saved, log):
            assert find(glass,Atspi.Role.PUSH_BUTTON,gpu_label)
            running=wait(pid,'persisted GPU preference')
            command=Path(f'/proc/{running}/cmdline').read_bytes().split(b'\0')[0].decode()
            return {'pid':running, 'path':command, 'saved':bool(saved(True))}
        def off(glass, pid, shot, toggle, saved, log):
            assert not pid() and find(glass, Atspi.Role.PUSH_BUTTON, gpu_label) is None
            return {'row_hidden':True}
        def retry(glass, pid, shot, toggle, saved, log):
            wait(lambda:'CPU material fallback' in log.read_text(),'failure fallback')
            assert not pid()
            shot('failed-helper', False)
            toggle()
            wait(lambda:log.read_text().count('CPU material fallback')>=2, 'retry after failed handshake')
            shot('failed-retry', False)
            return {'handshake_failures':log.read_text().count('CPU material fallback')}

        def crash(glass, pid, shot, toggle, saved, log):
            before=wait(pid,'GPU helper to stop')
            os.kill(before,signal.SIGKILL)
            style=wait(lambda:find(glass,Atspi.Role.PUSH_BUTTON,'Rainbow'), 'style control')
            assert style.do_action(0)
            wait(lambda:'CPU material fallback' in log.read_text(),'CPU replacement frame')
            shot('cpu-after-helper-death',False)
            assert pid() is None
            toggle()
            after=wait(pid,'renderer retry')
            assert after!=before
            shot('gpu-after-retry',True)
            return {'previous_pid':before,'restored_pid':after}

        explicit=['--gpu',helper] + (['--gpu-libs',libs] if libs else [])
        run('explicit', explicit, {'MAINLINE_SHELL_GPU':'0'}, disable)
        run('explicit-restart', explicit, {'MAINLINE_SHELL_GPU':'0'}, enable)
        run('environment', [], {'MAINLINE_SHELL_GPU':str(helper)}, verify)
        run('installed', [], {}, verify)
        assert receipt['environment']['path'] == str(helper)
        assert receipt['installed']['path'] == str(installed/'glass_gpu')
        run('crash', explicit, {}, crash)
        run('disabled', ['--gpu','0'], {}, off)
        run('missing', ['--gpu',str(runtime/'absent')], {}, off)
        run('failure', ['--gpu',shutil.which('false')], {}, retry)
    # Exclude the clock, cursor and navigation. The same Glass sample should
    # regain its original material after a restart and an explicit switch.
    region=(85,185,455,248)
    def sample(name):
        return Image.open(out/(name+'.png')).convert('RGB').crop(region)
    def changed(first,second):
        delta=ImageChops.difference(sample(first),sample(second))
        red, green, blue = delta.split()
        return sum(ImageChops.lighter(red, ImageChops.lighter(green, blue)).histogram()[3:])
    contrast=changed('on-before','off-before-restart')
    recovered=changed('on-before','on-after-restart')
    assert contrast>500 and recovered<contrast/10, (contrast,recovered)
    receipt['sample']={'region':region,'gpu_vs_cpu':contrast,'gpu_before_vs_restored':recovered}
    (out/'result.json').write_text(json.dumps(receipt,indent=2)+'\n')

if __name__ == '__main__':
    start_private_test()
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary',type=Path,default=ROOT/'ui/mainline-shell')
    parser.add_argument('--gpu',type=Path,default=ROOT/'ui/mainline-shell-glass-gpu')
    parser.add_argument('--gpu-libs',type=Path)
    parser.add_argument('--artifacts',type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        target=args.artifacts or Path(tmp)
        target.mkdir(exist_ok=True,parents=True)
        exercise(args.binary.resolve(),args.gpu.resolve(),args.gpu_libs,target)
    print('PASS Wayland GPU switch, recovery after failure and persisted renderer preference')
