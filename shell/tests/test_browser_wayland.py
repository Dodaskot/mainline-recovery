#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise WebKit links, tab history and downloads through the C interface on Wayland."""
import argparse
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from PIL import Image

from test_sway_session import ROOT, VirtualPointer, wait_for
sys.path.insert(0, str(ROOT / 'shell'))
from browser_policy import sandbox_permission_denied


PAYLOAD = bytes(range(256)) * 8192


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.requests.append(self.path)
        if self.path == '/file':
            self.send_response(200)
            self.send_header('Content-type', 'application/octet-stream')
            self.send_header('Content-Disposition', 'attachment; filename="Report.bin"')
            self.send_header('Content-Length', str(len(PAYLOAD)))
            self.end_headers()
            self.wfile.write(PAYLOAD[:len(PAYLOAD)//2])
            self.wfile.flush()
            self.server.release.wait(24)
            self.wfile.write(PAYLOAD[len(PAYLOAD)//2:])
            return
        pages = {
            '/': ('Start', '#1266a4', '<a href="/next">Continue</a>'),
            '/next': ('Article', '#327844', '<a href="/reference" target="_blank">Open reference</a>'
                      '<a href="/file">Download file</a>'),
            '/reference': ('Reference', '#a65432', '<a href="/detail">Reference detail</a>'),
            '/detail': ('Detail', '#9c812e', '<p>Reference detail</p>'),
        }
        if self.path not in pages:
            self.send_error(404)
            return
        title, color, body = pages[self.path]
        html = (f'<!doctype html><title>{title}</title><style>body{{margin:0;background:{color}}}'
                f'a{{display:block;height:50vh;color:white}}</style>{body}')
        self.send_response(200)
        self.send_header('Content-type', 'text/html; charset=utf-8')
        self.end_headers()
        self.wfile.write(html.encode())


def exercise(artifacts, work, server):
    import gi
    gi.require_version('Atspi', '2.0')
    from gi.repository import Atspi, GLib
    def child(parent, label, role):
        while GLib.MainContext.default().iteration(False):
            pass
        parent.clear_cache()
        for i in range(parent.get_child_count()):
            node = parent.get_child_at_index(i)
            if node and node.get_role() == role and node.get_name() == label:
                return node
        return None

    folder = work/'Documents'/'Received files'
    folder.mkdir(parents=True)
    (folder/'Report.bin').write_bytes(b'existing file')
    config_home = work/'config'
    config_home.mkdir()
    (config_home/'user-dirs.dirs').write_text('XDG_DOWNLOAD_DIR="$HOME/Documents/Received files"\n')
    runtime = work / 'runtime'
    runtime.mkdir(mode=0o700)
    env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), HOME=str(work), XDG_CONFIG_HOME=str(work/'config'),
               XDG_DATA_HOME=str(work/'data'), XDG_CACHE_HOME=str(work/'cache'), WLR_BACKENDS='headless',
               WLR_RENDERER='pixman', WLR_LIBINPUT_NO_DEVICES='1', MAINLINE_SHELL_LIBDIR=str(ROOT/'shell'),
               GIO_USE_VFS='local', GSETTINGS_BACKEND='memory')
    for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK'):
        env.pop(key, None)
    config = work / 'sway.conf'
    config.write_text('output * mode 540x960\nseat seat0 fallback true\n')
    with (artifacts/'compositor.log').open('w') as comp, (artifacts/'renderer.log').open('w') as log:
        sway = subprocess.Popen(['sway', '-c', config], env=env, stderr=comp)
        shell = pointer = None
        try:
            env['SWAYSOCK'] = str(wait_for(lambda: next(runtime.glob('sway-ipc*.sock'), None), 'Sway IPC', sway))
            env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p for p in runtime.glob('wayland-*') if p.is_socket()), None),
                                               'Wayland display', sway).name
            shell = subprocess.Popen([ROOT/'ui/mainline-shell', '--shell', '--gpu', '0'], env=env, stderr=log)
            pointer = VirtualPointer(work, env)

            def tap(x, y):
                pointer.send(f'move {round(54+x*.6)} {round(y*.6)} 540 960')
                pointer.send('press')
                pointer.send('release')

            def capture(name):
                path = artifacts/(name + '.png')
                subprocess.run(['grim', path], check=True, env=env)
                return path

            def page_visible(name, color):
                with Image.open(capture(name)) as frame:
                    # A grid thumbnail contains the same pixels as its page.
                    area = frame.width * frame.height
                    return any(rgb == color and count > area // 2
                               for count, rgb in frame.convert('RGB').getcolors(area))

            def grid_visible(name, expected):
                with Image.open(capture(name)) as frame:
                    image = frame.convert('RGB')
                    # The card interiors carry the thumbnail of each WebKit view.
                    right = expected[1] if expected[1] is not None else image.getpixel((370, 700))
                    return [image.getpixel((x, 280)) for x in (160, 370)] == [expected[0], right]

            time.sleep(1.2)
            tap(180, 1110)
            time.sleep(.6)
            tap(300, 465)
            time.sleep(.4)
            url = f'http://127.0.0.1:{server.server_port}/'
            subprocess.run(['wtype', '-s', '250', '-d', '55', url], env=env, check=True)
            capture('address')
            subprocess.run(['wtype', '-s', '250', '-k', 'Return'], env=env, check=True)
            wait_for(lambda: '/' in server.requests, 'first HTTP request', shell, 16)
            wait_for(lambda: page_visible('first', (18, 102, 164)), 'first WebKit frame', shell, 14)
            tap(250, 500)
            wait_for(lambda: '/next' in server.requests, 'link opened by pointer', shell)
            wait_for(lambda: page_visible('second', (50, 120, 68)), 'second WebKit frame', shell, 14)
            def show_grid():
                tap(586, 130)
                time.sleep(.45)

            def choose_card(x):
                show_grid()
                tap(x, 400)

            def history(x):
                tap(670, 130)
                time.sleep(.45)
                tap(x, 150)

            tap(250, 500)
            wait_for(lambda: page_visible('linked-tab', (166, 84, 50)), 'link opened in WebKit', shell)
            tap(250, 500)
            wait_for(lambda: page_visible('linked-detail', (156, 129, 46)), 'linked tab detail', shell)
            choose_card(165)
            wait_for(lambda: page_visible('restored-article', (50, 120, 68)), 'original tab restored', shell)
            history(360)
            wait_for(lambda: page_visible('article-back', (18, 102, 164)), 'original tab Back', shell)
            history(495)
            wait_for(lambda: page_visible('article-forward', (50, 120, 68)), 'original tab Forward', shell)
            choose_card(530)
            wait_for(lambda: page_visible('restored-detail', (156, 129, 46)), 'second tab restored', shell)
            history(360)
            wait_for(lambda: page_visible('reference-back', (166, 84, 50)), 'second tab Back', shell)
            show_grid()
            wait_for(lambda: grid_visible('two-tabs', [(50, 120, 68), (166, 84, 50)]), 'two live cards', shell)
            tap(658, 228)  # close the selected second card
            wait_for(lambda: grid_visible('one-tab', [(50, 120, 68), None]), 'one surviving card', shell)
            tap(165, 400)
            wait_for(lambda: page_visible('after-tab-close', (50, 120, 68)), 'surviving tab', shell)
            def keyboard(*keys):
                subprocess.run(['wtype', '-s', '250', *keys], env=env, check=True)

            keyboard('-M', 'alt', '-k', 'Left', '-m', 'alt')
            wait_for(lambda: page_visible('keyboard-back', (18, 102, 164)), 'keyboard Back', shell)
            keyboard('-M', 'alt', '-k', 'Right', '-m', 'alt')
            wait_for(lambda: page_visible('keyboard-forward', (50, 120, 68)), 'keyboard Forward', shell)
            for shortcut, keys in [('Ctrl+R', ['-M', 'ctrl', '-k', 'r', '-m', 'ctrl']),
                                   ('F5', ['-k', 'F5'])]:
                count = server.requests.count('/next')
                keyboard(*keys)
                wait_for(lambda: server.requests.count('/next') > count, shortcut + ' HTTP reload', shell)
                wait_for(lambda: page_visible('keyboard-reload', (50, 120, 68)), shortcut + ' frame', shell)

            # Holding a shortcut past the seat repeat delay must open just one card.
            keyboard('-M', 'ctrl', '-P', 't', '-s', '900', '-p', 't', '-m', 'ctrl')
            capture('keyboard-new-tab')
            keyboard('-d', '20', url + 'detail')
            keyboard('-k', 'Return')
            wait_for(lambda: page_visible('keyboard-new-page', (156, 129, 46)), 'new tab address', shell)
            keyboard('-M', 'ctrl', '-k', 'w', '-m', 'ctrl')
            wait_for(lambda: page_visible('keyboard-tab-closed', (50, 120, 68)), 'previous tab restored', shell)
            Atspi.init()
            app = wait_for(lambda: child(Atspi.get_desktop(0), 'Mainline Shell', Atspi.Role.APPLICATION),
                           'shell accessibility tree', shell)
            def frame(name):
                return child(app, name, Atspi.Role.FRAME)
            # Pause the HTTP response halfway so staged bytes and the progress
            # screen can be inspected before the public filename appears.
            tap(250,1100)
            wait_for(lambda: any(p.stat().st_size for p in folder.glob('.mainline-browser-part-*/*')),
                     'private partial download', shell)
            assert not (folder/'Report (1).bin').exists()
            tap(670,130)
            time.sleep(.45)
            tap(470,566)
            wait_for(lambda: frame('Downloads'), 'browser Downloads', shell)
            capture('downloading')
            server.release.set()
            result = folder/'Report (1).bin'
            wait_for(result.is_file, 'atomic publication', shell)
            assert result.read_bytes() == PAYLOAD and (folder/'Report.bin').read_bytes() == b'existing file'
            assert not list(folder.glob('.mainline-browser-part-*'))
            downloads = wait_for(lambda: frame('Downloads'), 'completed Downloads', shell)
            selected = wait_for(lambda: child(downloads, result.name, Atspi.Role.PUSH_BUTTON),
                                'downloaded entry in the native browser list', shell)
            capture('downloads')
            assert Atspi.Action.do_action(selected,0)
            reveal = wait_for(lambda: child(downloads, 'Show in Files', Atspi.Role.PUSH_BUTTON),
                              'download details', shell)
            assert Atspi.Action.do_action(reveal,0)
            files = wait_for(lambda: frame('Files'), 'internal Files screen', shell)
            wait_for(lambda: child(files, result.name, Atspi.Role.PUSH_BUTTON), 'saved file in XDG folder', shell)
            capture('download-in-files')
            return {'download_name': result.name, 'bytes': len(PAYLOAD), 'sha256': hashlib.sha256(PAYLOAD).hexdigest(),
                    'partial_hidden': True, 'existing_preserved': True, 'opened_in_files': True,
                    'native_page_render': True, 'backend': 'WebKitGTK 4.1 on Wayland',
                    'requests': server.requests, 'pixel_colors': ['1266a4', '327844', 'a65432', '9c812e'],
                    'keyboard_shortcuts': ['Alt+Left', 'Alt+Right', 'Ctrl+R', 'F5', 'Ctrl+T', 'Ctrl+W'],
                    'held_shortcut_opened_one_tab': True, 'new_tab_address_focused': True,
                    'link_opened_in_new_tab': True, 'independent_tab_history': True, 'closed_linked_tab': True}
        finally:
            server.release.set()
            if pointer:
                pointer.close()
            if shell:
                shell.terminate()
                shell.wait(timeout=12)
            sway.terminate()
            sway.wait(timeout=8)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    args = parser.parse_args()
    args.artifacts.mkdir(parents=True, exist_ok=True)
    if sandbox_permission_denied():
        result = {'native_page_render': False, 'reason': 'system policy refused the WebKit user namespace'}
    else:
        if not shutil.which('wtype'):
            raise RuntimeError('Install wtype to exercise the virtual Wayland keyboard')
        with tempfile.TemporaryDirectory() as name, ThreadingHTTPServer(('127.0.0.1', 0), Page) as server:
            server.requests = []
            server.release = threading.Event()
            threading.Thread(target=server.serve_forever, daemon=True).start()
            try:
                result = exercise(args.artifacts, Path(name), server)
            finally:
                server.shutdown()
    (args.artifacts/'receipt.json').write_text(json.dumps(result, indent=2)+'\n')
    print(json.dumps(result))


if __name__ == '__main__':
    from private_bus import start_private_test
    start_private_test()
    main()
