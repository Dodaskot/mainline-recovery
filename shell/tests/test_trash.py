#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""XDG home trash, batch stale handling, partial results and restoration."""
import json
import os
from pathlib import Path
import tempfile
import subprocess
import time
from types import SimpleNamespace
import sys
from unittest.mock import patch
from urllib.parse import unquote_to_bytes

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'shell'))
import files
import trash
from common import ShellError


def test():
    with tempfile.TemporaryDirectory(prefix="mainline-trash-") as work:
        base=Path(work)
        home=base/"home"; home.mkdir()
        data=base/"xdg"; data.mkdir()
        runtime=base/"runtime"; runtime.mkdir(mode=0o700)
        env={"HOME":str(home),"XDG_DATA_HOME":str(data),"XDG_RUNTIME_DIR":str(runtime)}
        with patch.dict(os.environ,env):
            vol=next(v for v in files.directory_volumes() if v["id"]=="home")
            folder=home/"original";folder.mkdir()
            (folder/"a #%.txt").write_text("first");(folder/"b").mkdir()
            (folder/"b/inside").write_text("second")
            (folder/"current").symlink_to("b/inside")
            selected=runtime/"selection";selected.touch(mode=0o600)
            def call(op,**extra):
                fields=dict(operation=op,volume="home",expected_volume_token=vol["volume_token"], path="/original",
                            confirm=True,batch="",expected_selection_sha256="",selection_file=str(selected),
                            query="",kind="all",age_days=0,order="name",limit=32,offset=0)
                fields.update(extra)
                return files.execute(SimpleNamespace(**fields))
            def review():
                ls=call("list");assert ls["trash_available"]
                selected.write_text(json.dumps({"all":False,"names":[r["name"] for r in ls["entries"]],
                                               "tokens":[r["entry_token"] for r in ls["entries"]]}))
                return call("preview-trash")["selection_sha256"]
            preview=review()
            (folder/"a #%.txt").write_text("changed")
            try: call("trash",expected_selection_sha256=preview)
            except ShellError as e: assert e.code=="SELECTION_CHANGED"
            else: raise AssertionError("obsolete selection accepted")
            preview=review()
            def fail_one(src,name,dst,target):
                if name=="b": raise OSError("Temporary test failure")
                return original_move(src,name,dst,target)
            original_move=files.no_replace
            with patch.object(files,"no_replace",side_effect=fail_one):
                moved=call("trash",expected_selection_sha256=preview)
            assert set(moved["moved"])=={"a #%.txt","current"}
            assert [r["name"] for r in moved["remaining"]]==["b"] and (folder/"b/inside").is_file()
            payload=data/"Trash/files"
            for meta in (data/"Trash/info").iterdir():
                lines=meta.read_text().splitlines();assert lines[0]=="[Trash Info]"
                headers=dict(line.split("=",1) for line in lines[1:])
                name=Path(os.fsdecode(unquote_to_bytes(headers["Path"]))).name
                stored=payload/meta.name[:-10]
                if name=="current": assert stored.is_symlink() and os.readlink(stored)=="b/inside"
                else: assert stored.read_text()=="changed" and "%23%25" in headers["Path"]
            batch=call("list")["restore_batch"];assert batch==moved["batch"]
            (folder/"a #%.txt").write_text("new")
            restored=call("restore-trash",batch=batch)
            assert restored["restored"]==["current"] and restored["remaining"][0]["name"]=="a #%.txt"
            assert (folder/"a #%.txt").read_text()=="new" and (folder/"current").read_text()=="second"
            (folder/"a #%.txt").rename(folder/"new")
            assert call("restore-trash",batch=batch)["restored"]==["a #%.txt"]
            assert (folder/"a #%.txt").read_text()=="changed" and not call("list")["restore_batch"]
            assert not list(payload.iterdir()) and not list((data/"Trash/info").iterdir())
            before=review()
            chosen=call("trash",expected_selection_sha256=before)
            assert chosen["moved_count"]==4 and not chosen["remaining"]
            assert call("restore-trash",batch=chosen["batch"])["restored_count"]==4
            assert (folder/"b/inside").read_text()=="second"
            preview = review()
            def cancel_after_move(src, name, dst, target):
                original_move(src, name, dst, target)
                raise ShellError("CANCELLED", "Interrupted after rename")
            with patch.object(files, "no_replace", side_effect=cancel_after_move):
                interrupted = call("trash", expected_selection_sha256=preview)
            assert interrupted["moved_count"] == 1 and interrupted["remaining_count"] == 3
            assert call("restore-trash", batch=interrupted["batch"])["restored"] == interrupted["moved"]
            many = ["selected-" + str(i) for i in range(600)]
            large = trash.report({"moved": many, "moved_count": len(many), "remaining": []}, "moved")
            receipt = Path(large["full_report"])
            assert json.loads(receipt.read_text())["moved"] == many and not receipt.stat().st_mode & 0o077
            with files.parent_fd(vol,"/original/file") as (fd,_):
                assert not trash.status(fd,{"read_only":True})["trash_available"]
                if Path("/dev/shm").is_dir():
                    other=os.open("/dev/shm",files.DIRECTORY)
                    try:
                        if trash.mount_id(fd)!=trash.mount_id(other):
                            assert not trash.status(other,vol)["trash_available"]
                    finally: os.close(other)
            print("PASS XDG Trash batch, stale selection, per-item partial move/restore, collision, symlink, directory readback and mount capability")

def gio_readback():
    from gi.repository import Gio
    home = Path.home()
    name = "verified #%.txt"
    source = home / name
    source.write_text("Files to GIO to Files\n")
    vol = next(v for v in files.directory_volumes() if v["id"] == "home")
    request = Path(os.environ["XDG_RUNTIME_DIR"]) / "selected"
    entry = files.entry(vol, "/" + name)
    request.write_text(json.dumps({"all": False, "names": [name], "tokens": [entry["entry_token"]]}))
    request.chmod(0o600)
    args = SimpleNamespace(operation="preview-trash", volume="home", expected_volume_token=vol["volume_token"],
                           path="/", selection_file=str(request), confirm=True)
    args.expected_selection_sha256 = files.execute(args)["selection_sha256"]
    args.operation = "trash"
    assert files.execute(args)["moved"] == [name] and not source.exists()
    trash_root = Gio.File.new_for_uri("trash:///")
    deadline = time.monotonic() + 8
    child = None
    while not child and time.monotonic() < deadline:
        entries = trash_root.enumerate_children("standard::name,trash::orig-path", Gio.FileQueryInfoFlags.NONE)
        try:
            while info := entries.next_file(None):
                original = info.get_attribute_byte_string("trash::orig-path")
                if os.fsdecode(original or "") == str(source):
                    child = entries.get_child(info)
                    break
        finally:
            entries.close(None)
        if not child:
            time.sleep(.15)
    assert child, "GVfs did not expose the original path of the new entry"
    assert child.load_contents(None)[1] == b"Files to GIO to Files\n"
    child.move(Gio.File.new_for_path(str(source)), Gio.FileCopyFlags.NOFOLLOW_SYMLINKS, None, None, None)
    assert source.read_bytes() == b"Files to GIO to Files\n"
    print("PASS independent Gio/GVfs trash:/// original-path readback and native restore of Files output")


if __name__=="__main__":
    if sys.argv[1:] == ["--gio"]:
        with tempfile.TemporaryDirectory(prefix="mainline-trash-gio-") as work:
            base = Path(work)
            env = dict(os.environ)
            for var, name in (("HOME","home"), ("XDG_RUNTIME_DIR","runtime"), ("XDG_DATA_HOME","data"),
                              ("XDG_CACHE_HOME","cache"), ("XDG_CONFIG_HOME","config"), ("XDG_STATE_HOME","state")):
                path = base / name
                path.mkdir(mode=0o700)
                env[var] = str(path)
            for var in ("GIO_USE_VFS", "DBUS_SESSION_BUS_ADDRESS"):
                env.pop(var, None)
            subprocess.run(["dbus-run-session", "--", sys.executable, "-B", __file__, "--gio-private"],
                           env=env, check=True, timeout=30)
    elif sys.argv[1:] == ["--gio-private"]:
        gio_readback()
    else:
        test()
