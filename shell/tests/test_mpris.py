#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run the shade worker against VLC on a new private session bus and dummy audio."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import wave

ROOT = Path(__file__).resolve().parents[2]


def exercise(work):
    tracks = []
    for stem in ("First", "Second"):
        path = work / (stem + ".wav")
        with wave.open(str(path), "wb") as stream:
            stream.setparams((1, 2, 8000, 0, "NONE", "not compressed"))
            stream.writeframes(bytes(30 * 8000 * 2))
        tracks.append(str(path))
    command = ["vlc", "--ignore-config", "-I", "dummy", "--extraintf", "dbus", "--aout", "dummy",
               "--no-video", "--no-media-library", "--no-random", *tracks]
    parent, child = socket.socketpair(type=socket.SOCK_SEQPACKET)
    with parent, child, (work / "vlc.log").open("w") as log:
        player = subprocess.Popen(command, stdout=log, stderr=log)
        worker = subprocess.Popen([sys.executable, "-B", ROOT / "shell/controls.py", "--socket"], stdin=child)
        child.close()
        try:
            def request(text="read", *, rejected=False):
                parent.settimeout(8)
                parent.send(text.encode())
                reply = json.loads(parent.recv(16384))
                assert bool(reply["error"]) == rejected, (text.split()[:2], reply["error"])
                return reply["media"]

            def await_state(check):
                media = None
                until = time.monotonic() + 8
                while time.monotonic() < until and player.poll() is None:
                    media = request()
                    if media and check(media):
                        return media
                    time.sleep(.1)
                log.flush()
                raise RuntimeError(f"No matching VLC state, last read {media}, log {(work / 'vlc.log').read_text()[-1500:]}")

            first = await_state(lambda m: m["playing"] and m["pause"] and m["duration"] == 30000)
            token = first["token"]
            request(f"media pause {token}")
            paused = await_state(lambda m: m["play"] and not m["playing"])
            assert paused["seek"] and paused["token"] == token
            request(f"media seek {token} 5000")
            positioned = await_state(lambda m: abs(m["position"] - 5000) < 250)
            request(f"media play {token}")
            resumed = await_state(lambda m: m["playing"] and m["next"])
            request(f"media next {token}")
            second = await_state(lambda m: m["token"] != token and m["playing"])
            request(f"media seek {token} 6000", rejected=True)
            after_rejection = request()
            assert after_rejection["token"] == second["token"]
            if second["previous"]:
                request("media previous " + second["token"])
                await_state(lambda m: m["token"] == token)
            player.terminate()
            player.wait(timeout=5)
            assert request() is None
            return dict(ok=True, bus="private dbus-run-session", service="VLC MPRIS", audio="dummy",
                        duration_ms=first["duration"], paused=not paused["playing"], seek_ms=positioned["position"],
                        resumed=resumed["playing"], first=first["title"], next=second["title"],
                        previous=second["previous"], stale_track_rejected=True, player_exit_clears_card=True)
        finally:
            parent.close()
            if player.poll() is None:
                player.terminate()
                player.wait(timeout=5)
            worker.wait(timeout=5)


if __name__ == "__main__":
    if len(sys.argv) > 1:
        print(json.dumps(exercise(Path(sys.argv[1])), ensure_ascii=False))
    else:
        with tempfile.TemporaryDirectory(prefix="mainline-mpris-") as name:
            work = Path(name)
            env = dict(os.environ, HOME=name, XDG_RUNTIME_DIR=name, XDG_CONFIG_HOME=name,
                       XDG_CACHE_HOME=name, XDG_DATA_HOME=name, DBUS_SYSTEM_BUS_ADDRESS="unix:path=" + name + "/absent")
            for key in ("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
                env.pop(key, None)
            subprocess.run(["dbus-run-session", "--", sys.executable, "-B", __file__, name], env=env, check=True)
