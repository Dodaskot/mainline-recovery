#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the Ukrainian Settings and Glass pages through Wayland and AT-SPI."""
import argparse
from contextlib import closing
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from PIL import Image
import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, GLib

from private_bus import start_private_test
from test_motion_wayland import process
from test_sway_session import ROOT, VirtualPointer, wait_for


def child(parent, name, role):
    try:
        for i in range(parent.get_child_count()):
            node = parent.get_child_at_index(i)
            if node and node.get_role() == role and node.get_name() == name:
                return node
    except GLib.Error:
        pass
    return None


def heading_bounds(frame, display):
    # Daylight's dark heading should form a complete line above both actions.
    button_x, button_y, button_width, _ = display
    scale = button_width / 324
    origin_x = button_x - 28 * scale
    origin_y = button_y - 182 * scale
    box = tuple(round(v) for v in (origin_x + 25 * scale, origin_y + 100 * scale,
                                   origin_x + 690 * scale, button_y))
    with Image.open(frame) as image:
        ink = image.convert("RGB").crop(box).convert("L").point(lambda value: 255 if value < 80 else 0)
        bounds = ink.getbbox()
    assert bounds and bounds[2] - bounds[0] > button_width, (box, bounds)
    assert box[1] + bounds[3] < button_y - 2, (box, bounds, button_y)
    return [box[0] + bounds[0], box[1] + bounds[1], box[0] + bounds[2], box[1] + bounds[3]]


def exercise(out):
    runtime = Path(os.environ["XDG_RUNTIME_DIR"])
    conf = runtime / "sway.conf"
    conf.write_text("xwayland disable\noutput * mode 540x1204\nseat seat0 fallback true\n")
    env = dict(os.environ, LANGUAGE="uk", WLR_BACKENDS="headless", WLR_RENDERER="pixman",
               WLR_LIBINPUT_NO_DEVICES="1", MAINLINE_SHELL_LIBDIR=str(ROOT / "shell"),
               MAINLINE_SHELL_IIO_ROOT=str(runtime / "absent-iio"),
               DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={runtime}/absent-system")
    config = Path(env["XDG_CONFIG_HOME"])
    config.mkdir(mode=0o700)
    prefs = config / "mainline-shell/settings.json"
    prefs.parent.mkdir(mode=0o700)
    prefs.write_text(json.dumps({"theme":"daylight", "effects":1, "animation":5, "language":1}))
    modes = ("Вимк.", "Збалансовано", "Максимально")
    receipt = {}
    with process(["sway", "-c", conf], env, out / "sway.log") as sway:
        env["WAYLAND_DISPLAY"] = wait_for(lambda: next((p.name for p in runtime.glob("wayland-*") if p.is_socket()), None), "display", sway)
        env["SWAYSOCK"] = str(wait_for(lambda: next(runtime.glob("sway-ipc*.sock"), None), "IPC", sway))
        Atspi.init()
        desktop = Atspi.get_desktop(0)
        cmd = [ROOT / "ui/mainline-shell", "--shell", "--gpu", ROOT / "ui/mainline-shell-glass-gpu",
               "--shell-helper", ROOT / "shell/desktop.py"]
        with closing(VirtualPointer(runtime, env)) as pointer:
            for label, width, height, initial in (("portrait",540,1204,1), ("landscape",1204,540,2)):
                ack = json.loads(subprocess.check_output(["swaymsg","-r",f"output HEADLESS-1 mode {width}x{height}"],env=env))
                assert ack[0]["success"], ack
                with process(cmd, env, out / (label+".log")) as shell:
                    def get(parent, name, role):
                        return wait_for(lambda: child(parent, name, role), name, shell)
                    def bounds(node):
                        b = node.get_extents(Atspi.CoordType.WINDOW)
                        assert b.width>0 and b.height>0 and 0<=b.x<b.x+b.width<=width and 0<=b.y<b.y+b.height<=height, (node.get_name(), b)
                        return [b.x,b.y,b.width,b.height]
                    def tap(node):
                        x,y,w,h=bounds(node)
                        pointer.send(f"move {x+w//2} {y+h//2} {width} {height}")
                        pointer.send("press")
                        pointer.send("release")
                    def capture(name):
                        time.sleep(.28)
                        subprocess.run(["grim","-o","HEADLESS-1",out/f"{label}-{name}.png"],env=env,check=True)
                    app = get(desktop,"Mainline Shell",Atspi.Role.APPLICATION)
                    home = get(app,"Домівка",Atspi.Role.FRAME)
                    tap(get(home,"Налаштування",Atspi.Role.PUSH_BUTTON))
                    settings = get(app,"Налаштування",Atspi.Role.FRAME)
                    display = get(settings,"Дисплей",Atspi.Role.PUSH_BUTTON)
                    power = get(settings,"Живлення",Atspi.Role.PUSH_BUTTON)
                    display_box, power_box = bounds(display), bounds(power)
                    assert display_box[0]+display_box[2]<=power_box[0] and display_box[1]==power_box[1]
                    capture("settings")
                    title = heading_bounds(out / f"{label}-settings.png", display_box)
                    tap(get(settings,"Скло",Atspi.Role.PUSH_BUTTON))
                    glass = get(app,"Скло",Atspi.Role.FRAME)
                    reflection = get(glass,"Відбиття на склі",Atspi.Role.TOGGLE_BUTTON)
                    tilt = get(glass,"Світло стежить за телефоном",Atspi.Role.TOGGLE_BUTTON)
                    assert not tilt.get_state_set().contains(Atspi.StateType.SENSITIVE)
                    def has_reflection():
                        current = get(glass,"Відбиття на склі",Atspi.Role.TOGGLE_BUTTON)
                        return current.get_state_set().contains(Atspi.StateType.CHECKED)
                    assert has_reflection() and reflection.do_action(0)
                    wait_for(lambda: not has_reflection(), "reflection disabled", shell)
                    assert get(glass,"Відбиття на склі",Atspi.Role.TOGGLE_BUTTON).do_action(0)
                    wait_for(has_reflection, "reflection restored", shell)
                    def options():
                        return [get(glass,name,Atspi.Role.RADIO_BUTTON) for name in modes]
                    def selected():
                        return [n.get_state_set().contains(Atspi.StateType.CHECKED) for n in options()]
                    def selection(index):
                        return selected() == [i==index for i in range(3)]
                    wait_for(lambda: selection(initial),"restored effect",shell)
                    assert all(n.get_state_set().contains(Atspi.StateType.CHECKABLE) for n in options())
                    targets=[bounds(n) for n in options()]
                    assert all(targets[n][0]+targets[n][2] <= targets[n+1][0] for n in range(2))
                    for index in (0,1,2):
                        if index==1:
                            assert options()[index].do_action(0)
                        else:
                            tap(options()[index])
                        wait_for(lambda: selection(index) and json.loads(prefs.read_text())["effects"]==index,"selected + saved "+modes[index],shell)
                        capture(("off","balanced","maximum")[index])
                    gpu=bounds(get(glass,"Скло на GPU",Atspi.Role.PUSH_BUTTON))
                    if width>height:
                        assert targets[-1][0]+targets[-1][2]<=gpu[0], (targets,gpu)
                    receipt[label]={"size":[width,height],"display":display_box,"power":power_box,
                                    "title_ink_xyxy":title,"gap_above_actions":display_box[1]-title[3],
                                    "effect_radio_controls":targets,"gpu":gpu,"initial_effect":initial,"saved":2}
                wait_for(lambda: child(desktop,"Mainline Shell",Atspi.Role.APPLICATION) is None,"shell shutdown",sway)
    (out/"result.json").write_text(json.dumps(receipt,indent=2)+"\n")
    print("PASS Ukrainian Settings and Glass, pointer, radio states, persistence and both orientations")


if __name__=="__main__":
    start_private_test()
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artifacts",type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        target=args.artifacts or Path(temp)
        target.mkdir(parents=True,exist_ok=True)
        exercise(target)
