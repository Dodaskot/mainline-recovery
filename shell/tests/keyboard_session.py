# SPDX-License-Identifier: MIT
import subprocess
import time


def exercise(work, env, pointer, ipc, command, snap, session, log, wait_for, nodes):
    # foot forwards the Wayland keyboard events from the tapped panel to this
    # raw PTY. The ordinary client reads bytes exactly as an editor would.
    output = work / 'typed'
    reader = ("import os,sys,tty; tty.setraw(0); "
              "f=open(sys.argv[1],'wb',buffering=0); "
              "exec('while True: f.write(os.read(0,1))')")
    client = subprocess.Popen(['foot', '--app-id=org.mainline.OskTest', 'python3', '-c', reader, output],
                              env=env, stdout=log, stderr=log)

    def window():
        assert client.poll() is None, 'external input client exited early'
        return next((node for node in nodes(ipc('get_tree')) if node.get('app_id') == 'org.mainline.OskTest'), None)

    def swipe(right):
        pointer.move(261 if right else 284, 950)
        pointer.send('press')
        time.sleep(.08)
        pointer.move(301 if right else 241, 950)
        time.sleep(.08)
        pointer.send('release')

    try:
        target = wait_for(window, 'external terminal', session)
        command('workspace "2: Apps"')
        command(f'[con_id={target["id"]}] fullscreen enable')
        wait_for(output.exists, 'focused terminal PTY', session)
        def show():
            if window()['fullscreen_mode']:
                swipe(True)
            return window()['fullscreen_mode'] == 0
        wait_for(show, 'keyboard from a rightward Home handle swipe', session)
        time.sleep(.55)
        snap('system-keyboard.png')
        # Both supported US layouts have a row of letters in this area.
        # Probe up to three row positions for distributors using larger fonts.
        for y in (850, 810, 895):
            pointer.click(135, y)
            time.sleep(.15)
            data = output.read_bytes()
            if data and chr(data[-1]) in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ':
                pointer.click(135, y)
                wait_for(lambda: output.read_bytes().endswith(data[-1:]*2), 'repeated visible letter in PTY', session)
                break
        else:
            raise RuntimeError(f'No printable letter from the on-screen keyboard: {output.read_bytes()!r}')
        if env.get('MAINLINE_SHELL_OSK') == 'builtin':
            # The bundled panel uses five equal rows above the 24-pixel handle.
            # In the test's 540x960 output, click EN, then the first letter.
            prefix = output.read_bytes()
            pointer.click(135, 911)
            time.sleep(.10)
            pointer.click(22, 767)
            wait_for(lambda: output.read_bytes() == prefix + 'й'.encode(), 'Ukrainian key in the PTY', session)
            pointer.click(44, 911)
            time.sleep(.10)
            pointer.click(22, 767)
            wait_for(lambda: output.read_bytes() == prefix + 'йЙ'.encode(), 'shifted Ukrainian key in the PTY', session)
        assert window()['focused']
        swipe(False)
        wait_for(lambda: window()['fullscreen_mode'] == 1, 'fullscreen restored after keyboard hides', session)
        snap('system-keyboard-hidden.png')
        return output.read_bytes().decode('utf-8')
    finally:
        client.terminate()
        client.wait(timeout=5)
        command('workspace "1: Home"')
