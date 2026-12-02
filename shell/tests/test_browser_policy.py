#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Browser startup denial and explicit, isolated GIO URI dispatch."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from unittest.mock import patch

SHELL = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SHELL))
from browser_policy import address, sandbox_permission_denied


def check_probe():
    scenarios = [
        ('1', 1, b'bwrap: setting up uid map: Permission denied', True),
        ('1', 1, b'bwrap: Creating new namespace failed: Operation not permitted', True),
        ('1', 1, b'bwrap: No permissions to create new namespace', True),
        ('1', 1, b'bwrap: execvp /usr/bin/true: Permission denied', False),
        ('1', 0, b'', False),
        ('1', 1, b'bwrap: execvp /usr/bin/true: No such file or directory', False),
        ('0', 1, b'bwrap: setting up uid map: Permission denied', False),
    ]
    for setting, code, error, expected in scenarios:
        result = subprocess.CompletedProcess([], code, stderr=error)
        with patch('browser_policy.Path.read_text', return_value=setting), \
             patch('browser_policy.Path.exists', return_value=False), \
             patch('browser_policy.subprocess.run', return_value=result) as run:
            assert sandbox_permission_denied() == expected
            if setting == '1':
                argv = run.call_args.args[0]
                assert argv[0] == '/usr/bin/bwrap' and argv[-2:] == ['--', '/usr/bin/true']
            else:
                run.assert_not_called()


def check_dispatch(root, binary):
    assert address('browser search') == 'https://www.google.com/search?q=browser+search'
    assert address('example.test/page') == 'https://example.test/page'
    for local in ('[::1]', '[fd00::7]:8443/private?q=1#heading', '[fe80::1%25wlan0]/status'):
        assert address(local) == 'https://' + local
    assert address('[release notes]') == 'https://www.google.com/search?q=%5Brelease+notes%5D'
    for name in ('runtime', 'config', 'home', 'empty', 'cache'):
        (root/name).mkdir(mode=0o700)
    apps = root/'data/applications'
    apps.mkdir(parents=True)
    env = dict(os.environ, HOME=str(root/'home'), XDG_RUNTIME_DIR=str(root/'runtime'),
               XDG_CONFIG_HOME=str(root/'config'), XDG_CONFIG_DIRS=str(root/'empty'),
               XDG_DATA_HOME=str(root/'data'), XDG_DATA_DIRS=str(root/'empty'),
               XDG_CACHE_HOME=str(root/'cache'), MAINLINE_SHELL_LIBDIR=str(SHELL),
               MAINLINE_SHELL_SESSION='0', DBUS_SESSION_BUS_ADDRESS='unix:path='+str(root/'no-bus'))
    env.pop('MAINLINE_SHELL_HELPER', None)
    def request(text):
        proc = subprocess.run([sys.executable, '-B', SHELL/'desktop.py', 'open-browser', '--', text],
                              env=env, capture_output=True, text=True, timeout=8)
        return json.loads(proc.stdout)
    assert request('file:///etc/hosts')['error']['code'] == 'INVALID_ADDRESS'
    for invalid in ('[::1', '[::1]extra', '[::1]:65536', 'http://[::1]:bad',
                    'https://example.test:99999', 'https://bad host.example/'):
        assert request(invalid)['error']['code'] == 'INVALID_ADDRESS', invalid
    assert request('https://user:secret@example.test/')['error']['code'] == 'INVALID_ADDRESS'
    assert request('https://example.test/')['error']['code'] == 'APP_UNAVAILABLE'

    receipt = root/'handler-argv.json'
    receiver = root/'receiver.py'
    receiver.write_text("import json, pathlib, sys\npathlib.Path(sys.argv[1]).write_text(json.dumps(sys.argv[2:]))")
    (apps/'org.test.Browser.desktop').write_text(
        f'[Desktop Entry]\nType=Application\nName=Test Browser\nExec={sys.executable} {receiver} {receipt} %u\n'
        'MimeType=x-scheme-handler/http;x-scheme-handler/https;\n')
    (root/'config/mimeapps.list').write_text('[Default Applications]\nx-scheme-handler/https=org.test.Browser.desktop;\n')
    local = '[fd00::7]:8443/a?x=1&y=two'
    expected = 'https://' + local
    if binary:
        blocked = root/'blocked.py'
        blocked.write_text('raise SystemExit(78)\n')
        subprocess.run([binary, '--browser-fallback', blocked], check=True, env=env, timeout=20)
    else:
        response = request(local)
        assert response['ok'] and response['app_id'] == 'org.test.Browser.desktop', response
    deadline = time.monotonic()+5
    while not receipt.exists() and time.monotonic()<deadline:
        time.sleep(.02)
    assert json.loads(receipt.read_text()) == [expected]


if __name__ == '__main__':
    check_probe()
    with tempfile.TemporaryDirectory(prefix='mainline-browser-policy-') as name:
        check_dispatch(Path(name), sys.argv[1] if len(sys.argv)>1 else None)
    print(json.dumps({'sandbox_probe_cases': 7, 'gio_uri_readback': True, 'invalid_uri_rejected': True,
                      'missing_handler_reported': True, 'c_fallback_button': len(sys.argv)>1}))
