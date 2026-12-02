#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Measure decoded PCM through an isolated PipeWire graph and ALSA plugin."""
import array
import hashlib
import json
import math
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time
import wave

ROOT = Path(__file__).resolve().parents[2]
PLAYER = ROOT / "ui/mainline-shell-player"


def run(work):
    pipeconf = work / "pipewire/pipewire.conf.d"
    pipeconf.mkdir(parents=True)
    (pipeconf / "90-test-sink.conf").write_text("""
context.objects = [
 { factory = adapter args = {
    factory.name = support.null-audio-sink
    node.name = mainline-null media.class = Audio/Sink
    audio.position = [ FL FR ]
 } }
]
""")
    (work / "asound.conf").write_text('pcm.!default { type pipewire server "pipewire-0" playback_node "mainline-null" }\n')
    sound = work / "tone.wav"
    samples = array.array("h", (round(12000 * math.sin(t * math.tau * 440 / 48000)) for t in range(48000)))
    with wave.open(str(sound), "wb") as stream:
        stream.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        stream.writeframes(samples.tobytes() * 5)

    processes = []
    def start(args, **kwargs):
        process = subprocess.Popen(args, stderr=log, **kwargs)
        processes.append(process)
        return process
    with (work / "audio.log").open("w") as log:
        try:
            start(["pipewire"], stdout=log)
            for _ in range(100):
                if (work / "pipewire-0").is_socket():
                    break
                time.sleep(.05)
            # The policy-only profile manages software nodes and links.
            start(["wireplumber", "--profile", "policy"], stdout=log)
            for _ in range(80):
                info = subprocess.run(["wpctl", "status"], capture_output=True, text=True, timeout=3)
                if info.returncode == 0 and "mainline-null" in info.stdout:
                    break
                time.sleep(.05)
            raw = work / "capture.s16"
            with raw.open("wb") as output:
                recorder = start(["pw-record", "--target=mainline-null", "-P", "stream.capture.sink=true",
                                  "--rate=48000", "--channels=1", "--format=s16", "--raw", "-"], stdout=output)
                time.sleep(.3)
                parent, child = socket.socketpair()
                with parent, child, sound.open("rb") as source:
                    player = start([PLAYER, "--session"], stdin=child, stdout=log)
                    child.close()
                    parent.settimeout(8)
                    data, fds, _, _ = socket.recv_fds(parent, 1024, 1)
                    assert data == b"shm\n" and len(fds) == 1
                    os.close(fds[0])
                    socket.send_fds(parent, [b"openfd\n"], [source.fileno()])
                    deadline = time.monotonic() + 8
                    reports = b""
                    while b"ended\n" not in reports and time.monotonic() < deadline:
                        packet = parent.recv(4096)
                        if not packet:
                            break
                        reports += packet
                    assert b"state playing=1" in reports and b"ended\n" in reports, reports[-500:]
                    parent.sendall(b"quit\n")
                    assert player.wait(timeout=4) == 0
                recorder.send_signal(signal.SIGINT)
                recorder.wait(timeout=4)
            measured = array.array("h")
            measured.frombytes(raw.read_bytes())
            # Count full positive-going cycles across the audible portion.
            active = [i for i, value in enumerate(measured) if abs(value) > 400]
            assert active and (active[-1] - active[0]) > 4 * 48000
            audible = measured[active[0]:active[-1] + 1]
            crossings = sum(a <= 0 < b for a, b in zip(audible, audible[1:]))
            hz = crossings * 48000 / len(audible)
            assert abs(hz - 440) < 3, hz
            print(json.dumps(dict(ok=True, output="private ALSA/PipeWire null sink monitor", rate=48000,
                                  peak=max(audible), seconds=round(len(audible)/48000, 3), measured_hz=round(hz, 2),
                                  player_sha256=hashlib.sha256(PLAYER.read_bytes()).hexdigest())))
        except Exception:
            log.flush()
            print((work / "audio.log").read_text(errors="replace")[-2000:], file=sys.stderr)
            raise
        finally:
            for process in reversed(processes):
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)


if __name__ == "__main__":
    if len(sys.argv) > 1:
        run(Path(sys.argv[1]))
    else:
        with tempfile.TemporaryDirectory(prefix="mainline-player-audio-") as name:
            env = dict(os.environ, HOME=name, GIO_USE_VFS="local", XDG_RUNTIME_DIR=name, PIPEWIRE_RUNTIME_DIR=name, XDG_CACHE_HOME=name,
                       XDG_CONFIG_HOME=name, XDG_DATA_HOME=name, XDG_STATE_HOME=name, ALSA_CONFIG_PATH=name + "/asound.conf",
                       DBUS_SYSTEM_BUS_ADDRESS="unix:path=" + name + "/absent", PIPEWIRE_REMOTE="pipewire-0")
            for key in ("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
                env.pop(key, None)
            subprocess.run(["dbus-run-session", "--", sys.executable, "-B", __file__, name], env=env, check=True)
