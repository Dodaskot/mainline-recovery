#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Observe read-only IIO sampling, glass frames and visibility in a private Sway seat."""
import argparse
from contextlib import contextmanager, ExitStack
import ctypes
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import time

from PIL import Image, ImageChops
from private_bus import start_private_test
from test_sway_session import ROOT, nodes, wait_for


@contextmanager
def process(args, env, log):
    with log.open("wb") as stream:
        child = subprocess.Popen(args, env=env, stdin=subprocess.DEVNULL, stdout=stream, stderr=stream)
        try:
            yield child
        finally:
            if child.poll() is None:
                child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()


def sensor_reads(path, duration=0.85):
    # Watch the real syscalls. IN_OPEN separates successive IN_CLOSE_NOWRITE
    # records so the kernel cannot combine two identical reads into one event.
    libc = ctypes.CDLL(None, use_errno=True)
    fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
    if fd < 0:
        raise OSError(ctypes.get_errno(), "inotify_init1")
    try:
        if libc.inotify_add_watch(fd, os.fsencode(path), 0x20 | 0x10) < 0:
            raise OSError(ctypes.get_errno(), "inotify_add_watch")
        time.sleep(duration)
        try:
            data = os.read(fd, 65536)
        except BlockingIOError:
            return 0
        # A watch on a file has no variable-length filename field.
        return sum(1 for _, mask, _, size in struct.iter_unpack("iIII", data)
                   if size == 0 and mask & 0x10)
    finally:
        os.close(fd)


def process_usage(pid):
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return {"ticks": int(fields[11]) + int(fields[12]),
            "rss_kib": int(fields[21]) * os.sysconf("SC_PAGE_SIZE") // 1024}


def observed_interval(axis, duration, processes):
    before = {name: process_usage(pid) for name, pid in processes.items()}
    began = time.monotonic()
    reads = sensor_reads(axis, duration)
    elapsed = time.monotonic() - began
    after = {name: process_usage(pid) for name, pid in processes.items()}
    return reads, {"elapsed_s": round(elapsed, 3), "ticks_per_second": os.sysconf("SC_CLK_TCK"),
                   "processes": {name: {"cpu_ticks": end["ticks"] - before[name]["ticks"],
                                        "rss_kib": end["rss_kib"]} for name, end in after.items()}}


def frame_counts(log):
    text = log.read_text(errors="replace")
    return (len(re.findall(r" -> wl_surface[@#]\d+\.frame\(", text)),
            text.count("shell-profile submit frame="),
            len(re.findall(r"shell-profile submit [^\n]*\blight_only=1\b", text)))


def exercise(args, artifacts):
    runtime = Path(os.environ["XDG_RUNTIME_DIR"])
    sensor_root = runtime / "iio"
    device = sensor_root / "iio:device0"
    device.mkdir(parents=True)
    values = {"label": "accel-display", "in_accel_scale": "0.001",
              "in_accel_x_raw": "0", "in_accel_y_raw": "0", "in_accel_z_raw": "9807"}
    for key, value in values.items():
        (device / key).write_text(value + "\n")
    x_axis = device / "in_accel_x_raw"
    no_sensors = runtime / "empty-iio"
    no_sensors.mkdir()
    config_home = Path(os.environ["XDG_CONFIG_HOME"])
    config_home.mkdir(mode=0o700, exist_ok=True)
    preferences = config_home / "mainline-shell"
    preferences.mkdir(mode=0o700)
    (preferences / "settings.json").write_text(json.dumps({
        "theme": "daylight", "effects": 2, "glass_light": 0, "glass_height": 45,
        "glass_motion": True, "animation": 5}))
    config = runtime / "test.sway"
    config.write_text("xwayland disable\noutput * mode 540x800\nseat seat0 fallback true\n")
    env = dict(os.environ, WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1")
    receipt = {}
    (artifacts / "result.json").unlink(missing_ok=True)
    with ExitStack() as stack:
        sway = stack.enter_context(process(["sway", "-c", config], env, artifacts / "sway.log"))
        def socket_path(pattern):
            return next((p for p in runtime.glob(pattern) if p.is_socket()), None)
        env["WAYLAND_DISPLAY"] = wait_for(lambda: socket_path("wayland-*"), "Wayland display", sway).name
        env["SWAYSOCK"] = str(wait_for(lambda: socket_path("sway-ipc*.sock"), "Sway IPC", sway))
        client = dict(env, MAINLINE_SHELL_PROFILE="1", MAINLINE_SHELL_GPU=str(args.gpu),
                      MAINLINE_SHELL_IIO_ROOT=str(sensor_root), WAYLAND_DEBUG="client")
        cmd = [args.binary, "--shell", "--shell-helper", ROOT / "shell/desktop.py"]
        def ipc(*command):
            out = subprocess.check_output(["swaymsg", "-r", *command], env=env)
            result = json.loads(out)
            if command[0] != "-t":
                assert result and all(x.get("success") for x in result), result
            return result
        def snapshot(name):
            png = subprocess.check_output(["grim", "-o", "HEADLESS-1", "-"], env=env)
            (artifacts / (name + ".png")).write_bytes(png)
            return Image.open(io.BytesIO(png)).convert("RGB")
        empty_log = artifacts / "no-sensors.log"
        with process(cmd, dict(client, MAINLINE_SHELL_IIO_ROOT=str(no_sensors)), empty_log) as empty:
            wait_for(lambda: frame_counts(empty_log)[1], "initial frame without sensors", empty)
            time.sleep(2)
            before = frame_counts(empty_log)
            time.sleep(1.7)
            after = frame_counts(empty_log)
            normal = after[1] - before[1]
            extra = after[0] - before[0] - normal
            assert extra <= 0 and after[2] == before[2], (before, after)
            receipt["idle_without_sensor"] = {"callback_only_requests": extra, "normal_frames": normal}

        log = artifacts / "client.log"
        shell = stack.enter_context(process(cmd, client, log))
        def reading():
            return sensor_reads(x_axis, 0.3)
        wait_for(reading, "visible shell reading accelerometer", shell)
        time.sleep(1.5)
        flat = snapshot("flat")
        pre = frame_counts(log)[2]
        x_axis.write_text("6935\n")
        (device / "in_accel_z_raw").write_text("6935\n")
        wait_for(lambda: frame_counts(log)[2] > pre, "tilt-only frame", shell)
        time.sleep(1.5)
        def angles():
            text = log.read_text()
            match = re.findall(r"shell-profile motion-sample frame=(\d+) azimuth=([\d.-]+) elevation=([\d.-]+)", text)
            return tuple(map(float, match[-1][1:])) if match else None

        def measured_pose(azimuth, elevation):
            pose = angles()
            if pose and abs((pose[0] - azimuth + 180) % 360 - 180) < 1 and abs(pose[1] - elevation) < 1:
                return pose
            return None

        # A physical 45-degree tilt towards +X with a north-facing light.
        receipt["upright_display_pose"] = wait_for(lambda: measured_pose(28.69, 36.29),
                                                    "east tilt in native orientation", shell)
        tilt = snapshot("tilt")
        # Exclude the clock, top bar and bottom navigation from this proof.
        width, height = flat.size
        region = (width // 8, height // 4, width * 7 // 8, height * 3 // 4)
        delta = ImageChops.difference(flat.crop(region), tilt.crop(region))
        red, green, blue = delta.split()
        moved = sum(ImageChops.lighter(ImageChops.lighter(red, green), blue).histogram()[3:])
        assert moved >= 30, f"Only {moved} visibly changed glass pixels"
        receipt["tilt_pixels"] = moved
        # The filter continues converging after a physical tilt. Establish a
        # first quiet interval, then independently count reads and light frames.
        def quiet():
            last = frame_counts(log)[2]
            time.sleep(1.3)
            return last == frame_counts(log)[2]
        wait_for(quiet, "settled gravity filter", shell)
        before = frame_counts(log)
        children = Path(f"/proc/{shell.pid}/task/{shell.pid}/children").read_text().split()
        gpu = next(int(pid) for pid in children if os.path.realpath(f"/proc/{pid}/exe") == str(args.gpu.resolve()))
        processes = {"renderer": shell.pid, "glass_gpu": gpu}
        reads, usage = observed_interval(x_axis, 1.7, processes)
        after = frame_counts(log)
        assert reads > 0 and before[2] == after[2], (before, after, reads)
        receipt["at_rest"] = {"reads": reads, "usage": usage, "light_frames": after[2] - before[2],
                              "callback_only_requests": after[0] - before[0] - (after[1] - before[1])}

        def paused(name):
            time.sleep(2)
            before = frame_counts(log)[2]
            count, usage = observed_interval(x_axis, 1.0, processes)
            assert count == 0 and frame_counts(log)[2] == before, (name, count)
            receipt[name] = {"reads": count, "usage": usage, "light_frames": frame_counts(log)[2] - before}
        def resumed(name):
            count = wait_for(reading, name, shell)
            receipt[name] = {"reads": count}

        with process(["foot", "-a", "mainline-motion-cover", "sleep", "90"], env, artifacts / "cover.log") as cover:
            wait_for(lambda: any(n.get("app_id") == "mainline-motion-cover" for n in nodes(ipc("-t", "get_tree"))),
                     "external window", cover)
            ipc('[app_id="mainline-motion-cover"] fullscreen enable')
            paused("covered")
        resumed("uncovered")
        ipc("output HEADLESS-1 power off")
        output = ipc("-t", "get_outputs")[0]
        assert output.get("power", output.get("dpms")) is False
        paused("power_off")
        ipc("output HEADLESS-1 power on")
        resumed("power_on")

        ipc("output HEADLESS-1 transform 90")
        assert ipc("-t", "get_outputs")[0]["transform"] == "90"
        # Sway's clockwise 90 control announces wl_output transform 270 CCW.
        # A logical up marker then scans out physically right (Bochs DRM).
        # A positive panel-X signal must therefore appear on logical +Y.
        wait_for(lambda: re.search(r"shell-profile motion [^\n]*transform=3\b", log.read_text()),
                 "90-degree transform delivered to renderer", shell)
        receipt["rotated_display_pose"] = wait_for(lambda: measured_pose(0, 11.82),
                                                    "same physical tilt after rotating display", shell)
        receipt["rotation_90"] = snapshot("rotated").size
        # In a flipped-90 scanout the logical +X marker is physically up.
        # Move the fixture toward physical +Y and check the measured reflection.
        ipc("output HEADLESS-1 transform flipped-90")
        assert ipc("-t", "get_outputs")[0]["transform"] == "flipped-90"
        wait_for(lambda: re.search(r"shell-profile motion [^\n]*transform=7\b", log.read_text()),
                 "reflected transform delivered to renderer", shell)
        x_axis.write_text("0\n")
        (device / "in_accel_y_raw").write_text("6935\n")
        receipt["reflected_display_pose"] = wait_for(lambda: measured_pose(28.69, 36.29),
                                                      "logical east from physical north after reflection", shell)
        ipc("output HEADLESS-1 transform normal")

        if args.locker:
            locker_log = artifacts / "lock.log"
            locker = stack.enter_context(process([args.locker], dict(env, WAYLAND_DEBUG="client"), locker_log))
            wait_for(lambda: re.search(r"ext_session_lock_v1[@#]\d+\.locked\(", locker_log.read_text()),
                     "ext-session-lock acknowledgement", locker)
            paused("locked")
    (artifacts / "result.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt))


if __name__ == "__main__":
    start_private_test()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=ROOT / "ui/mainline-shell")
    parser.add_argument("--gpu", type=Path, default=ROOT / "ui/mainline-shell-glass-gpu")
    parser.add_argument("--locker", default=shutil.which("swaylock"),
                        help="foreground ext-session-lock client (default: swaylock if available)")
    parser.add_argument("--artifacts", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        target = args.artifacts or Path(temp)
        target.mkdir(parents=True, exist_ok=True)
        exercise(args, target)
