#!/usr/bin/env python3
"""Exercise the actual shared UI in a fresh headless Wayland session.

Does not attach to the user's existing compositor or open input/framebuffer
devices. Each compositor and its children are owned by this test process.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import tempfile
import time

def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compositor", choices=("weston", "sway"), default="weston")
    parser.add_argument("--artifacts", type=Path)
    parser.add_argument("--gpu", action="store_true")
    parser.add_argument("--scale", type=int, choices=(1,2), default=1)
    args = parser.parse_args()
    if os.geteuid() == 0:
        parser.error("run as an ordinary user")
    source = Path(__file__).resolve().parent
    artifacts = (args.artifacts or source / ".wayland-shell" / ("smoke-" + args.compositor)).resolve()
    artifacts.mkdir(parents=True, exist_ok=True)
    records = []
    with tempfile.TemporaryDirectory(prefix="mainline-wayland-test-") as directory:
        work = Path(directory)
        runtime = work / "runtime"
        config = work / "config"
        data = work / "data"
        for path in (runtime, config, data):
            path.mkdir(mode=0o700)
        env = os.environ.copy()
        for key in ("SWAYSOCK", "WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
            env.pop(key, None)
        env.update(XDG_RUNTIME_DIR=str(runtime), XDG_CONFIG_HOME=str(config),
                   XDG_DATA_HOME=str(data), XDG_CACHE_HOME=str(work / "cache"),
                   MAINLINE_SHELL_LIBDIR=str(source.parent / "shell"))
        if args.compositor == "weston":
            env["WAYLAND_DISPLAY"] = "mainline-test"
            command = ["weston", "--backend=headless", "--renderer=pixman",
                       "--shell=kiosk-shell.so", "--socket=mainline-test",
                       f"--width={540*args.scale}", f"--height={1200*args.scale}", f"--scale={args.scale}", "--idle-time=0", "--no-config"]
        else:
            cfg = work / "sway.conf"
            cfg.write_text(f"output * mode {540*args.scale}x{1200*args.scale} scale {args.scale}\nseat seat0 fallback true\n"
                           "default_border none\nfocus_follows_mouse no\n")
            env.update(WLR_BACKENDS="headless", WLR_RENDERER="pixman",
                       WLR_LIBINPUT_NO_DEVICES="1")
            command = ["sway", "--config", str(cfg)]
        with (artifacts / "compositor.log").open("w") as log:
            compositor = subprocess.Popen(command, env=env, stdout=log, stderr=log,
                                          start_new_session=True)
            try:
                for _ in range(160):
                    sockets = [p for p in runtime.glob("wayland-*") if not p.name.endswith(".lock")]
                    if args.compositor == "weston":
                        sockets = [runtime / "mainline-test"] if (runtime / "mainline-test").exists() else []
                    if sockets:
                        env["WAYLAND_DISPLAY"] = sockets[0].name
                        break
                    if compositor.poll() is not None:
                        raise RuntimeError("compositor exited; read compositor.log")
                    time.sleep(.05)
                else:
                    raise RuntimeError("compositor socket timeout")
                flags = ["--wayland", "--shell"] if args.compositor == "weston" else ["--shell"]
                for flag in flags:
                    name = flag[2:]
                    command = [str(source / "mainline-shell"), flag, "--smoke-frames", "6",
                               "--gpu", str(source / "mainline-shell-glass-gpu") if args.gpu else "0",
                               "--terminal-helper", str(source.parent / "terminal.py"), "--effects", "max" if args.gpu else "balanced"]
                    trace = artifacts / (name + ".strace")
                    if shutil.which("strace"):
                        command = ["strace", "-f", "-e", "trace=open,openat,openat2,execve", "-o", str(trace)] + command
                    result = subprocess.run(command, env=env, capture_output=True, text=True, timeout=40)
                    (artifacts / (name + ".stdout")).write_text(result.stdout)
                    (artifacts / (name + ".stderr")).write_text(result.stderr)
                    if result.returncode:
                        raise RuntimeError(f"{name} exited {result.returncode}: {result.stderr[-2000:]}")
                    receipt = json.loads(result.stdout.strip().splitlines()[-1])
                    if not receipt["ok"] or receipt["frame_callbacks"] < 6 or receipt["buffer_releases"] < 1:
                        raise RuntimeError(f"invalid presentation receipt: {receipt}")
                    expected = "layer-shell" if args.compositor == "sway" else "xdg-shell"
                    if receipt["backend"] != expected:
                        raise RuntimeError(f"unexpected surface role: {receipt}")
                    if receipt.get("buffer_scale") != args.scale:
                        raise RuntimeError(f"HiDPI buffer scale mismatch: {receipt}")
                    if args.gpu and not receipt["gpu"]:
                        raise RuntimeError("GPU requested but unavailable")
                    forbidden = []
                    if trace.exists():
                        for line in trace.read_text().splitlines():
                            if any(path in line for path in ('"/dev/fb', '"/dev/input/', '"/dev/dri/card', 'execve("/opt/a22x-recovery/')):
                                forbidden.append(line)
                    if forbidden:
                        raise RuntimeError(f"recovery device access: {forbidden[:8]}")
                    records.append({"case":name, "presentation":receipt,
                                    "recovery_device_accesses":len(forbidden), "traced":trace.exists()})
            finally:
                stop(compositor)
    summary = {"ok":True, "compositor":args.compositor, "gpu_requested":args.gpu, "scale":args.scale, "binary_sha256":hashlib.sha256((source / "mainline-shell").read_bytes()).hexdigest(), "cases":records}
    (artifacts / "receipt.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary, indent=2))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
