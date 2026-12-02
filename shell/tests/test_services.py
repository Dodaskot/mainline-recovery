#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Owned temporary-file and real user-PTY tests; no mounts, root or live desktop changes.

The PTY uses the real desktop Context/service, IPC credentials and process cleanup.
Only its shell and cwd are redirected in the test child to /bin/sh and a temporary
folder, so the user's startup files and history are never executed or modified.
"""
from __future__ import annotations

import argparse
import base64
import contextlib
import errno
import io
import json
import multiprocessing
import os
from pathlib import Path
import secrets
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'shell'))
sys.path.insert(0, str(ROOT))
import common
import desktop
import files
import terminal


@unittest.skipIf(os.geteuid() == 0, 'Run the user-session service suite as an ordinary user')
class OwnedSessionTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='msh-service-', dir='/tmp')
        self.base = Path(self.temporary.name)
        self.home = self.base / 'home'
        self.home.mkdir(mode=0o700)
        self.runtime = self.base / 'run'
        self.runtime.mkdir(mode=0o700)
        self.env = mock.patch.dict(os.environ, {'XDG_RUNTIME_DIR': str(self.runtime)}, clear=False)
        self.env.start()
        self.home_patch = mock.patch.object(files.Path, 'home', return_value=self.home)
        self.home_patch.start()
        # These tests cover ordinary directories; the UDisks suite starts its own bus.
        disks_patch = mock.patch('udisks.UDisks', side_effect=common.ShellError('UDISKS_UNAVAILABLE', 'test'))
        disks_patch.start()
        self.addCleanup(disks_patch.stop)
        self.addCleanup(self.temporary.cleanup)
        self.addCleanup(self.env.stop)
        self.addCleanup(self.home_patch.stop)

    def call(self, operation, *, volume='home', success=True, **fields):
        args = argparse.Namespace(operation=operation, volume=volume,
            expected_volume_token='', destination_volume='', expected_destination_volume_token='',
            expected_entry_token='', expected_sha256='', destination='', text_file='', uid='', gid='',
            path='/', mode='0644', query='', kind='all', order='name', offset=0, limit=64,
            max_bytes=65536, age_days=0, confirm=False, create=False, desktop=True, fixture=None)
        if operation != 'inventory':
            args.expected_volume_token = next(v for v in files.volumes() if v['id'] == volume)['volume_token']
        for name, value in fields.items(): setattr(args, name, value)
        if args.destination_volume and not args.expected_destination_volume_token:
            args.expected_destination_volume_token = next(v for v in files.volumes() if v['id'] == args.destination_volume)['volume_token']
        return files.execute(args)

    def buffer(self, data: bytes):
        target = self.runtime / ('editor-' + secrets.token_hex(4))
        target.write_bytes(data)
        return str(target)

    def test_inventory_exposes_home_rw_and_system_ro_without_mount_capability(self):
        value = self.call('inventory')
        rows = {v['id']: v for v in value['volumes']}
        self.assertEqual(value['mode'], 'desktop')
        self.assertFalse(rows['home']['read_only'])
        self.assertTrue(rows['root']['read_only'])
        self.assertFalse(rows['root']['mountable'])
        self.assertFalse(value['capabilities']['format'])

    def test_editor_roundtrip_and_stale_hash_refusal(self):
        self.call('mkdir', path='/folder', confirm=True)
        path = '/folder/дані.txt'
        self.call('write', path=path, text_file=self.buffer('Перший рядок\n'.encode()), create=True, confirm=True)
        first = self.call('read', path=path)
        self.assertEqual(first['content'], 'Перший рядок\n')
        self.call('write', path=path, text_file=self.buffer('Другий рядок\n'.encode()),
                  expected_sha256=first['sha256'], confirm=True)
        with self.assertRaises(common.ShellError) as caught:
            self.call('write', path=path, text_file=self.buffer(b'obsolete'),
                      expected_sha256=first['sha256'], confirm=True)
        self.assertEqual(caught.exception.code, 'FILE_CHANGED')
        self.assertEqual((self.home / 'folder/дані.txt').read_text(), 'Другий рядок\n')

    def test_mutation_requires_the_selected_entry_token(self):
        original = self.home / 'selected'
        original.write_text('preserve me')
        for operation in ('rename', 'copy', 'delete'):
            with self.subTest(operation=operation):
                with self.assertRaises(common.ShellError) as caught:
                    self.call(operation, path='/selected', destination='/other', destination_volume='home', confirm=True)
                self.assertEqual(caught.exception.code, 'ENTRY_TOKEN_REQUIRED')
                self.assertEqual(original.read_text(), 'preserve me')
                self.assertFalse((self.home / 'other').exists())

    def test_create_and_rename_never_overwrite_an_existing_file(self):
        (self.home / 'one').write_text('one')
        (self.home / 'two').write_text('two')
        with self.assertRaises(FileExistsError):
            self.call('write', path='/two', text_file=self.buffer(b'new'), create=True, confirm=True)
        token = self.call('stat', path='/one')['entry']['entry_token']
        with self.assertRaises(FileExistsError):
            self.call('rename', path='/one', destination='/two', expected_entry_token=token, confirm=True)
        self.assertEqual((self.home / 'one').read_text(), 'one')
        self.assertEqual((self.home / 'two').read_text(), 'two')
        self.assertFalse(any(p.name.startswith('.mainline-edit-') for p in self.home.iterdir()))

    def test_copy_from_read_only_system_tree_to_home(self):
        source = self.base / 'read-only-source'
        source.write_text('from read-only view')
        token = self.call('stat', volume='root', path=str(source))['entry']['entry_token']
        value = self.call('copy', volume='root', path=str(source), destination_volume='home',
                          destination='/copied', expected_entry_token=token, confirm=True)
        self.assertTrue(value['ok'])
        self.assertEqual((self.home / 'copied').read_text(), 'from read-only view')
        self.assertEqual(source.read_text(), 'from read-only view')
        self.assertFalse(any(p.name.startswith('.mainline-copy-') for p in self.home.iterdir()))

    def test_copy_tree_publishes_files_links_and_refuses_recursive_destination(self):
        root = self.home / 'directory'
        folder = root / 'folder'
        folder.mkdir(parents=True)
        (folder / 'text').write_text('різні дані')
        os.link(folder / 'text', root / 'hardlink')
        (root / 'symlink').symlink_to('/a/link/target')
        def clone(destination):
            token = self.call('stat', path='/directory')['entry']['entry_token']
            return self.call('copy-tree', path='/directory', expected_entry_token=token,
                             destination_volume='home', destination=destination, confirm=True)
        with self.assertRaisesRegex(common.ShellError, 'outside the source'):
            clone('/directory/folder/child')
        result = clone('/duplicate')
        duplicate = self.home / 'duplicate'
        self.assertTrue(result['published'])
        self.assertEqual((duplicate / 'folder/text').read_text(), 'різні дані')
        self.assertEqual((duplicate / 'hardlink').stat().st_ino, (duplicate / 'folder/text').stat().st_ino)
        self.assertEqual(os.readlink(duplicate / 'symlink'), '/a/link/target')
        with self.assertRaises(FileExistsError): clone('/duplicate')
        with mock.patch.object(files, 'write_all', side_effect=OSError(errno.ENOSPC, 'full')):
            with self.assertRaises(OSError): clone('/interrupted')
        self.assertFalse((self.home / 'interrupted').exists())
        self.assertFalse(any(p.name.startswith('.mainline-tree-') for p in self.home.iterdir()))

    def test_failed_edit_leaves_original_and_no_temporary_file(self):
        (self.home / 'file').write_text('original')
        digest = self.call('read', path='/file')['sha256']
        with mock.patch.object(files, 'write_all', side_effect=OSError(errno.ENOSPC, 'full')):
            with self.assertRaises(OSError):
                self.call('write', path='/file', text_file=self.buffer(b'replacement'),
                          expected_sha256=digest, confirm=True)
        self.assertEqual((self.home / 'file').read_text(), 'original')
        self.assertFalse(any(p.name.startswith('.mainline-edit-') for p in self.home.iterdir()))

    def test_failed_copy_is_not_published_or_left_partial(self):
        (self.home / 'source').write_bytes(b'source-data')
        token = self.call('stat', path='/source')['entry']['entry_token']
        with mock.patch.object(files, 'write_all', side_effect=OSError(errno.ENOSPC, 'full')):
            with self.assertRaises(OSError):
                self.call('copy', path='/source', destination_volume='home', destination='/target',
                          expected_entry_token=token, confirm=True)
        self.assertFalse((self.home / 'target').exists())
        self.assertFalse(any(p.name.startswith('.mainline-copy-') for p in self.home.iterdir()))

    def test_sigterm_during_staged_edit_or_copy_cleans_temporary_output(self):
        context = multiprocessing.get_context('fork')
        for operation in ('write', 'copy'):
            with self.subTest(operation=operation):
                source = self.home / 'cancel-source'
                source.write_text('original')
                volume_token = next(v for v in files.volumes() if v['id'] == 'home')['volume_token']
                arguments = ['--desktop', operation, '--volume', 'home', '--expected-volume-token', volume_token,
                             '--path', '/cancel-source', '--confirm']
                if operation == 'write':
                    arguments += ['--text-file', self.buffer(b'replacement'), '--expected-sha256',
                                  self.call('read', path='/cancel-source')['sha256']]
                else:
                    arguments += ['--destination-volume', 'home', '--expected-destination-volume-token', volume_token,
                                  '--destination', '/cancel-target', '--expected-entry-token',
                                  self.call('stat', path='/cancel-source')['entry']['entry_token']]
                ready = context.Event()
                results = context.Queue()
                def child():
                    def pause_after_temp_open(fd, data):
                        ready.set()
                        signal.pause()
                    output = io.StringIO()
                    with mock.patch.object(files, 'write_all', side_effect=pause_after_temp_open):
                        with contextlib.redirect_stdout(output): code = files.main(arguments)
                    results.put((code, output.getvalue()))
                worker = context.Process(target=child)
                worker.start()
                try:
                    self.assertTrue(ready.wait(5), 'Writer did not reach its temporary-file stage')
                    os.kill(worker.pid, signal.SIGTERM)
                    worker.join(5)
                    self.assertFalse(worker.is_alive(), 'Cancelled writer did not terminate')
                    self.assertEqual(worker.exitcode, 0)
                    code, output = results.get(timeout=2)
                    self.assertEqual(code, 1)
                    self.assertEqual(json.loads(output)['error']['code'], 'CANCELLED')
                    self.assertEqual(source.read_text(), 'original')
                    self.assertFalse((self.home / 'cancel-target').exists())
                    self.assertFalse(any(p.name.startswith(('.mainline-edit-', '.mainline-copy-')) for p in self.home.iterdir()))
                finally:
                    if worker.is_alive(): worker.kill(); worker.join(5)
                    results.close(); results.join_thread()

    def test_source_change_during_copy_is_refused(self):
        path = self.home / 'source'
        path.write_bytes(b'original')
        token = self.call('stat', path='/source')['entry']['entry_token']
        real_write = files.write_all
        def changed(fd, data):
            real_write(fd, data)
            path.write_bytes(b'changed source')
        with mock.patch.object(files, 'write_all', side_effect=changed):
            with self.assertRaises(common.ShellError) as caught:
                self.call('copy', path='/source', destination_volume='home', destination='/target',
                          expected_entry_token=token, confirm=True)
        self.assertEqual(caught.exception.code, 'ENTRY_CHANGED')
        self.assertFalse((self.home / 'target').exists())

    def test_stale_entry_refuses_delete_and_read_only_refuses_write(self):
        (self.home / 'selected').write_text('old')
        token = self.call('stat', path='/selected')['entry']['entry_token']
        (self.home / 'replacement').write_text('new')
        (self.home / 'replacement').replace(self.home / 'selected')
        with self.assertRaises(common.ShellError) as caught:
            self.call('delete', path='/selected', expected_entry_token=token, confirm=True)
        self.assertEqual(caught.exception.code, 'ENTRY_CHANGED')
        with self.assertRaises(common.ShellError):
            self.call('write', volume='root', path=str(self.home / 'selected'),
                      text_file=self.buffer(b'overwrite'), create=False, confirm=True)
        self.assertEqual((self.home / 'selected').read_text(), 'new')

    def test_symlink_traversal_is_explicit_and_confined(self):
        (self.home / 'file').write_text('inside')
        (self.home / 'inside-link').symlink_to('file')
        (self.base / 'outside').write_text('outside')
        (self.home / 'outside-link').symlink_to(self.base / 'outside')
        with self.assertRaises(OSError): self.call('read', path='/inside-link')
        resolved = self.call('resolve', path='/inside-link')
        self.assertEqual(resolved['resolved_path'], '/file')
        self.assertEqual(resolved['entry']['type'], 'file')
        with self.assertRaises(common.ShellError) as caught: self.call('resolve', path='/outside-link')
        self.assertEqual(caught.exception.code, 'PATH_ESCAPE')
        with self.assertRaises(common.ShellError): self.call('read', path='/../outside')

    def test_exact_ui_sort_orders(self):
        for name, size, seconds in [('z-old', 2, 1000000100), ('m-new', 5, 1000000300), ('a-middle', 20, 1000000200)]:
            path = self.home / name
            path.write_bytes(b'x' * size)
            os.utime(path, (seconds, seconds))
        expected = {'name':['a-middle','m-new','z-old'], 'newest':['m-new','a-middle','z-old'],
                    'oldest':['z-old','a-middle','m-new'], 'largest':['a-middle','m-new','z-old']}
        for order, names in expected.items():
            with self.subTest(order=order): self.assertEqual([x['name'] for x in self.call('list', order=order)['entries']], names)

    def test_metadata_owned_directory_and_permission_contract(self):
        (self.home / 'dir').mkdir()
        (self.home / 'dir' / 'nested').mkdir()
        initial = self.call('stat', path='/dir')
        self.assertTrue(initial['write_supported'])
        self.assertTrue(initial['entry']['metadata_supported'])
        changed = self.call('chmod', path='/dir', mode='0700', expected_entry_token=initial['entry']['entry_token'], confirm=True)
        self.assertEqual(changed['entry']['mode'], 0o700)
        changed = self.call('chown', path='/dir', uid=str(os.getuid()), gid=str(os.getgid()),
                            expected_entry_token=changed['entry']['entry_token'], confirm=True)
        self.assertEqual(changed['entry']['uid'], os.getuid())
        with self.assertRaises(common.ShellError) as caught:
            self.call('chown', path='/dir', uid='0', expected_entry_token=changed['entry']['entry_token'], confirm=True)
        self.assertEqual(caught.exception.code, 'OWNER_UNAVAILABLE')
        self.assertFalse(self.call('stat', path='/')['entry']['metadata_supported'])
        self.assertFalse(self.call('stat', volume='root', path=str(self.home / 'dir'))['entry']['metadata_supported'])

    def test_read_truncation_and_binary_refusal(self):
        (self.home / 'long').write_text('ж' * 40000)
        long = self.call('read', path='/long')
        self.assertTrue(long['truncated'])
        self.assertEqual(long['sha256'], '')
        self.assertLessEqual(len(long['content'].encode()), 65536)
        (self.home / 'binary').write_bytes(b'a\0b')
        with self.assertRaises(common.ShellError): self.call('read', path='/binary')

    def test_private_runtime_rejects_symlink_and_public_directory(self):
        linked = self.base / 'linked'
        linked.symlink_to(self.runtime, target_is_directory=True)
        with mock.patch.dict(os.environ, {'XDG_RUNTIME_DIR': str(linked)}), self.assertRaises(common.ShellError):
            common.runtime_directory()
        self.runtime.chmod(0o755)
        with self.assertRaises(common.ShellError): common.runtime_directory()
        self.assertEqual(stat.S_IMODE(self.runtime.stat().st_mode), 0o755)
        self.runtime.chmod(0o700)

    def test_android_preview_uses_the_host_lock(self):
        for nested, android, expected in [('1','1',False),('0','1',True),('1','0',True)]:
            with self.subTest(nested=nested, android=android), mock.patch.dict(os.environ, {
                    'MAINLINE_SHELL_NESTED': nested, 'MAINLINE_SHELL_ANDROID_PREVIEW': android}), \
                    mock.patch.object(desktop.shutil, 'which', return_value='/usr/bin/swaylock'):
                self.assertEqual(desktop.session_capabilities()['external_locker'], expected)
                if not expected:
                    with self.assertRaises(common.ShellError) as caught:
                        desktop.lock()
                    self.assertEqual(caught.exception.code, 'ANDROID_SCREEN_LOCK')

    def test_unknown_application_never_executes(self):
        with mock.patch.object(desktop, 'applications', return_value={}), mock.patch.object(subprocess, 'run') as command:
            with self.assertRaises(common.ShellError) as caught: desktop.launch('missing.desktop;touch anything')
            self.assertEqual(caught.exception.code, 'APP_UNAVAILABLE')
            command.assert_not_called()

    def test_launch_goes_through_gio_without_exec_string_parsing(self):
        app = mock.Mock()
        app.launch.return_value = True
        identifier = 'org.test.Name;not-a-shell-command.desktop'
        with mock.patch.object(desktop, 'applications', return_value={identifier:app}), mock.patch.object(desktop, 'application_workspace'):
            value = desktop.launch(identifier)
        self.assertEqual(value['app_id'], identifier)
        app.launch.assert_called_once_with([], None)

    def test_catalog_missing_gio_is_machine_readable_error(self):
        output = io.StringIO()
        with mock.patch.object(desktop, 'gio', side_effect=common.ShellError('GIO_UNAVAILABLE','unavailable')):
            with contextlib.redirect_stdout(output): code = desktop.main(['catalog'])
        value = json.loads(output.getvalue())
        self.assertEqual(code, 1)
        self.assertFalse(value['ok'])
        self.assertEqual(value['error']['code'], 'GIO_UNAVAILABLE')

    def test_launcher_search_and_launch_with_real_gio(self):
        parser = os.environ.get('MAINLINE_SHELL_TEST_PARSER')
        if not parser:
            self.skipTest('run via run_desktop_policy.py for the C UI and Wayland adapter')
        entries = self.base / 'share' / 'applications'
        entries.mkdir(parents=True)
        def entry(identifier, name, extra=''):
            path = entries / (identifier + '.desktop')
            marker = self.base / (identifier + '.launched')
            path.write_text(f'[Desktop Entry]\nType=Application\nName={name}\n'
                            f'Exec=/usr/bin/touch {marker}\n{extra}', encoding='utf-8')
        for i in range(512):
            entry(f'org.test.Tool{i:03}', f'Application {i:03}')
        for i in range(11):
            entry(f'org.test.Note{i:02}', f'Zeta {i:02}', 'Keywords=Notes;Straße;Музика;\n')
        entry('org.test.Hidden', 'Notes hidden', 'NoDisplay=true\n')
        env = dict(os.environ, XDG_DATA_HOME=str(entries.parent), XDG_DATA_DIRS=str(self.base / 'empty'),
                   XDG_CACHE_HOME=str(self.base / 'cache'), XDG_CURRENT_DESKTOP='Mainline',
                   HOME=str(self.home), MAINLINE_SHELL_SESSION='0', DBUS_SESSION_BUS_ADDRESS='disabled:')
        helper = str(ROOT / 'shell' / 'desktop.py')
        command = [sys.executable, '-B', helper, 'catalog', '--query=STRASSE МУЗИКА', '--page=100', '--limit=8']
        page = json.loads(subprocess.check_output(command, env=env, text=True))
        self.assertEqual((page['total'], page['matched'], page['page']), (523, 11, 1))
        self.assertEqual(len(page['apps']), 3)
        subprocess.run([parser, '--launcher', str(self.runtime), helper], env=env, check=True, timeout=40)
        marker = self.base / 'org.test.Note08.launched'
        for _ in range(100):
            if marker.exists():
                break
            time.sleep(.02)
        self.assertEqual(list(self.base.glob('*.launched')), [marker])

    def desktop_terminal_cli(self, operation, *arguments):
        # Never CLI start: the existing supervisor already runs our isolated /bin/sh.
        self.assertNotIn(operation, ('start', 'serve'))
        result = subprocess.run([sys.executable, '-B', str(ROOT / 'terminal.py'), '--mode', 'desktop',
                                 operation, *map(str, arguments)], capture_output=True, text=True, timeout=8)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        value = json.loads(result.stdout)
        self.assertTrue(value['ok'])
        self.assertEqual(value['operation'], operation)
        return value

    def check_c_terminal_response(self, value, operation, token='-', after=0, expected='-', accepted=True):
        binary = os.environ.get('MAINLINE_SHELL_TEST_PARSER')
        if not binary:
            return
        receipt = self.base / 'terminal-response.json'
        receipt.write_text(json.dumps(value), encoding='utf-8')
        result = subprocess.run([binary, '--terminal', operation, str(receipt), token, str(after), expected],
                                capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0 if accepted else 1, result.stdout + result.stderr)
        if accepted:
            self.assertTrue(json.loads(result.stdout)['c_ui_terminal_contract'])

    def test_shutdown_requires_desktop_before_admitting_context(self):
        for mode in ('device', 'fixture'):
            with self.subTest(mode=mode):
                output = io.StringIO()
                with mock.patch.object(terminal, 'Context') as context:
                    with contextlib.redirect_stdout(output): code = terminal.main(['--mode', mode, 'shutdown'])
                context.assert_not_called()
                self.assertEqual(code, 2)
                value = json.loads(output.getvalue())
                self.assertFalse(value['ok'])
                self.assertEqual(value['operation'], 'shutdown')

    def test_desktop_shutdown_handles_no_session_and_stops_its_private_pty(self):
        for name in ('config','data','cache','state'): (self.base / name).mkdir(mode=0o700)
        env = {'XDG_CONFIG_HOME':str(self.base/'config'), 'XDG_DATA_HOME':str(self.base/'data'),
               'XDG_CACHE_HOME':str(self.base/'cache'), 'XDG_STATE_HOME':str(self.base/'state'),
               'HISTFILE':'/dev/null', 'HISTSIZE':'0', 'ENV':'/dev/null', 'BASH_ENV':'/dev/null', 'fish_history':''}
        with mock.patch.dict(os.environ, env):
            empty = self.desktop_terminal_cli('shutdown')
            self.assertEqual(empty['state'], 'stopped')
            self.assertFalse(empty['storage_lease_held'])
            context = terminal.Context(argparse.Namespace(mode='desktop', fixture=None, fixture_shell=None, fixture_shell_sha256=None))
            context.root = self.home
            context.shell_path = Path('/bin/sh')
            token = secrets.token_hex(32)
            arguments = argparse.Namespace(session_token=token, rows=24, cols=80)
            worker = multiprocessing.get_context('fork').Process(target=terminal.serve, args=(context,arguments))
            worker.start()
            try:
                deadline = time.monotonic() + 8
                while time.monotonic() < deadline:
                    record = context.record()
                    if record and record.get('state') == 'active': break
                    self.assertTrue(worker.is_alive(), 'PTY service exited during startup')
                    time.sleep(.025)
                else: self.fail('PTY service startup timed out')
                # No UI token is passed: shutdown must pin the current private
                # session record, as during UI exit before Start was collected.
                closed = self.desktop_terminal_cli('shutdown')
                self.assertEqual(closed['state'], 'stopped')
                self.assertFalse(closed['storage_lease_held'])
                worker.join(5)
                self.assertFalse(worker.is_alive())
                self.assertEqual(worker.exitcode, 0)
                self.assertTrue(context.record()['clean'])
                self.assertFalse(context.socket_path.exists())
                again = self.desktop_terminal_cli('shutdown')
                self.assertEqual(again['state'], 'stopped')
            finally:
                if worker.is_alive():
                    record = context.record()
                    try:
                        if record: terminal.request(context, record, 'stop', session_token=token)
                    except Exception: worker.terminate()
                    worker.join(5)
                if worker.is_alive(): worker.kill(); worker.join(5)

    def test_real_desktop_pty_ipc_output_and_cleanup(self):
        for name in ('config','data','cache','state'): (self.base / name).mkdir(mode=0o700)
        env = {'XDG_CONFIG_HOME':str(self.base/'config'), 'XDG_DATA_HOME':str(self.base/'data'),
               'XDG_CACHE_HOME':str(self.base/'cache'), 'XDG_STATE_HOME':str(self.base/'state'),
               'HISTFILE':'/dev/null', 'HISTSIZE':'0', 'ENV':'/dev/null', 'BASH_ENV':'/dev/null', 'fish_history':''}
        with mock.patch.dict(os.environ, env):
            context = terminal.Context(argparse.Namespace(mode='desktop', fixture=None, fixture_shell=None, fixture_shell_sha256=None))
            self.assertIsNone(context.lock_path)
            context.root = self.home
            context.shell_path = Path('/bin/sh')
            token = secrets.token_hex(32)
            arguments = argparse.Namespace(session_token=token, rows=24, cols=80)
            worker = multiprocessing.get_context('fork').Process(target=terminal.serve, args=(context,arguments))
            worker.start()
            try:
                deadline = time.monotonic() + 8
                while time.monotonic() < deadline:
                    record = context.record()
                    if record and record.get('state') == 'active': break
                    self.assertTrue(worker.is_alive(), 'PTY service exited during startup')
                    time.sleep(.025)
                else: self.fail('PTY service startup timed out')
                status = self.desktop_terminal_cli('status')
                self.assertEqual(status['mode'], 'desktop')
                self.assertFalse(status['storage_lease_held'])
                self.check_c_terminal_response(status, 'status', expected='active')
                self.check_c_terminal_response(dict(status, mode='fixture'), 'status', accepted=False)
                self.check_c_terminal_response(dict(status, storage_lease_held=True), 'status', accepted=False)
                command = b"printf 'MAINLINE_%s\\n' 'PTY_ACCEPTED'\r"
                written = self.desktop_terminal_cli('write', '--expected-session-token', token,
                                                    '--data-base64', base64.b64encode(command).decode())
                self.check_c_terminal_response(written, 'write', token, expected='active')
                output = b''; cursor = 0
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline and b'MAINLINE_PTY_ACCEPTED' not in output:
                    chunk = self.desktop_terminal_cli('read', '--expected-session-token', token,
                                                      '--after-seq', cursor, '--max-bytes', 16384)
                    self.check_c_terminal_response(chunk, 'read', token, cursor, 'active')
                    output += base64.b64decode(chunk['data_base64'])
                    cursor = chunk['next_seq']
                    time.sleep(.025)
                self.assertIn(b'MAINLINE_PTY_ACCEPTED', output)
                resize = self.desktop_terminal_cli('resize', '--expected-session-token', token, '--rows', 30, '--cols', 70)
                self.assertEqual((resize['rows'],resize['cols']),(30,70))
                self.check_c_terminal_response(resize, 'resize', token, expected='active')
                closed = self.desktop_terminal_cli('stop', '--expected-session-token', token)
                self.assertFalse(closed['storage_lease_held'])
                self.check_c_terminal_response(closed, 'stop', token, expected='stopped')
                worker.join(5)
                self.assertFalse(worker.is_alive())
                self.assertEqual(worker.exitcode, 0)
                self.assertTrue(context.record()['clean'])
                self.assertFalse(context.socket_path.exists())
                stopped = self.desktop_terminal_cli('status')
                self.assertEqual(stopped['state'], 'stopped')
                self.check_c_terminal_response(stopped, 'status', expected='stopped')
            finally:
                if worker.is_alive():
                    record = context.record()
                    try:
                        if record: terminal.request(context, record, 'stop', session_token=token)
                    except Exception: worker.terminate()
                    worker.join(5)
                if worker.is_alive(): worker.kill(); worker.join(5)


if __name__ == '__main__':
    unittest.main(verbosity=2)
