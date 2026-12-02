# SPDX-License-Identifier: MIT
"""Cross-check reflowed controls using AT-SPI coordinates and a Wayland pointer."""
import json
import signal
import subprocess
import time

import gi
gi.require_version('Atspi', '2.0')
from gi.repository import Atspi, GLib

from test_sway_session import nodes, wait_for


def verify_pages(shell, env, size, click, capture):
    width, height = size
    wide = width >= 600 and width * 5 >= height * 4
    Atspi.init()

    def children(obj):
        while GLib.MainContext.default().iteration(False):
            pass
        obj.clear_cache()
        return [obj.get_child_at_index(i) for i in range(obj.get_child_count())]

    def get(parent, name, role):
        def match():
            return next((child for child in children(parent) if child and child.get_name() == name
                         and child.get_role() == role), None)
        return wait_for(match, name, shell)

    app = get(Atspi.get_desktop(0), 'Mainline Shell', Atspi.Role.APPLICATION)

    def page(name):
        frame = get(app, name, Atspi.Role.FRAME)
        # The accessibility tree can announce a new page before the first
        # compositor presentation after its transition.
        time.sleep(.45)
        return frame

    def button(parent, name):
        return get(parent, name, Atspi.Role.PUSH_BUTTON)

    def center(node):
        def within():
            box = Atspi.Component.get_extents(node, Atspi.CoordType.WINDOW)
            if box.width > 0 and box.height > 0:
                x, y = box.x + box.width // 2, box.y + box.height // 2
                if 0 <= x < width and 0 <= y < height:
                    return x, y
            return None
        return wait_for(within, node.get_name() + ' bounds', shell)

    def press(parent, name):
        node = button(parent, name)
        wait_for(lambda: node.get_state_set().contains(Atspi.StateType.ENABLED), name + ' enabled', shell)
        point = center(node)
        click(*point)
        return point

    def home():
        subprocess.run(['swaymsg', '-q', 'workspace', 'number', '1'], env=env, check=True)
        shell.send_signal(signal.SIGUSR2)
        return page('Home')

    def tree():
        return list(nodes(json.loads(subprocess.check_output(['swaymsg','-rt','get_tree'], env=env))))

    report = {}
    press(home(), 'Settings')
    settings = page('Settings')
    glass = center(button(settings, 'Glass'))
    theme = center(button(settings, 'Theme'))
    if wide:
        assert theme[0] < width // 2 < glass[0] and abs(theme[1]-glass[1]) <= 1
    else:
        assert abs(theme[0]-glass[0]) <= 1 and theme[1] < glass[1]
    report['settings_png'] = capture('settings')
    click(*glass)
    page('Glass')
    report['settings_glass'] = glass

    press(home(), 'Files')
    volumes = page('Storage volumes')
    volume = press(volumes, 'Home')
    files = page('Files')
    refresh = center(button(files, 'Refresh'))
    directory = center(button(files, '000 Adaptive fixture'))
    if wide:
        assert refresh[0] < width // 2 < directory[0] and volume[0] > width // 2
    else:
        assert directory[1] > refresh[1]
    report['files_png'] = capture('files')
    click(*directory)
    button(files, 'inside.txt')
    report['files_folder'] = directory

    clients = []
    try:
        for i in range(2):
            process = subprocess.Popen(['foot', '-a', f'adaptive-{i}', '-T', f'Adaptive {i}',
                                        '/usr/bin/sleep', '120'], env=env, stderr=subprocess.DEVNULL)
            clients.append(process)
            wait_for(lambda: any(n.get('app_id') == f'adaptive-{i}' for n in tree()), 'foot window', shell)
        press(home(), 'Running apps')
        tasks = page('Running applications')
        positions = [(center(button(tasks, f'Adaptive {i}')), i) for i in range(2)]
        (left, _), (right, index) = sorted(positions, key=lambda row: row[0][0 if wide else 1])
        if wide:
            assert left[0] < width // 2 < right[0] and abs(left[1]-right[1]) <= 1
        else:
            assert abs(left[0]-right[0]) <= 1 and left[1] < right[1]
        report['tasks_png'] = capture('running')
        click(*right)
        wait_for(lambda: any(n.get('app_id') == f'adaptive-{index}' and n['focused'] for n in tree()),
                 'selected window focused', shell)
        press(home(), 'Running apps')
        tasks = page('Running applications')
        close_buttons = [node for node in children(tasks) if node and node.get_name() == '×']
        assert len(close_buttons) == 2
        close = max(center(node) for node in close_buttons)
        click(*close)
        wait_for(lambda: clients[index].poll() is not None, 'selected window closed', shell)
        assert clients[1-index].poll() is None
        report.update(tasks_activate=right, tasks_close=close, closed_window=f'Adaptive {index}')
    finally:
        for process in clients:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=5)
        home()
    return report
