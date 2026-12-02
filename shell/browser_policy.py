# SPDX-License-Identifier: MIT
"""HTTP address handling and the native Linux WebKit sandbox startup check."""
import os
from pathlib import Path
import re
import subprocess
from urllib.parse import quote_plus, urlsplit


def address(text):
    text = text.strip()
    if not text or len(text) > 2048 or any(ord(c) < 32 for c in text):
        raise ValueError('Enter an address or search')
    # A bracketed IPv6 destination without a scheme belongs in the address
    # handler too. Sending a local address and its path to a search leaks both.
    if (re.match(r'^\[[0-9a-fA-F.]*:', text) or
            re.fullmatch(r'(?:localhost|[\w-]+(?:\.[\w-]+)+)(?::\d+)?(?:[/?#][^\s]*)?', text)):
        text = 'https://' + text
    parts = urlsplit(text)
    if parts.scheme in ('http', 'https'):
        authority = parts.netloc
        if (not parts.hostname or parts.username is not None or any(c.isspace() for c in authority) or
                (authority.startswith('[') and not re.fullmatch(r'\[[^\]]+\](?::[0-9]+)?', authority))):
            raise ValueError('Enter an HTTP or HTTPS address')
        # urlsplit defers validation of nonnumeric and out-of-range ports.
        _ = parts.port
        return text
    if parts.scheme:
        raise ValueError('Enter an HTTP or HTTPS address')
    return 'https://www.google.com/search?q=' + quote_plus(text)


def sandbox_permission_denied():
    # A user namespace can be created on Noble even when uid_map or
    # capabilities inside it are denied. Exercise its actual setup with the
    # distribution's bubblewrap and a fixed payload that only exits.
    try:
        restricted = Path('/proc/sys/kernel/apparmor_restrict_unprivileged_userns').read_text().strip()
    except OSError:
        return False
    if restricted != '1' or Path('/.flatpak-info').exists():
        return False
    try:
        result = subprocess.run(['/usr/bin/bwrap', '--unshare-user', '--die-with-parent',
                                 '--ro-bind', '/', '/', '--chdir', '/', '--clearenv',
                                 '--', '/usr/bin/true'], env=dict(os.environ, LC_ALL='C'),
                                stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=subprocess.PIPE, timeout=4, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return result.returncode != 0 and any(
        line.startswith(b'bwrap:') and not line.startswith(b'bwrap: execvp ') and
        (b'Permission denied' in line or b'Operation not permitted' in line or
         b'No permissions to create new namespace' in line)
        for line in result.stderr.splitlines())
