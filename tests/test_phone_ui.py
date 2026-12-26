"""a22x-phone-ui.sh and a22x-ready.sh in a throwaway system (2026-12-22).

bwrap gives the script a root of its own: this computer's /usr under a writable layer that is thrown
away, its own /etc and /var, no network. Package managers are stand-ins that keep a list of packages;
curl is the real one on file:// addresses, behind a wrapper that can cut any chosen download.
"""
import hashlib
import io
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / 'platform/build/a22x-phone-ui.sh'
READY = ROOT / 'platform/build/a22x-ready.sh'
FIRSTBOOT = ROOT / 'platform/a22x-firstboot.sh'
SET = {'phosh': '0.59.0-1.14', 'gnome-calls': '51.1-2.15', 'chatty': '0.8.9-10.11'}

PACMAN = r'''#!/bin/bash
# -Q, -Si, -S, -U and -Uw on the list /var/pkgs; /srv/repo is the distribution's.
echo "pacman $*" >> /var/calls
db=/var/pkgs; op=$1; shift; args=()
for a; do case "$a" in -*) ;; *) args+=("$a") ;; esac; done
put() { grep -v "^$1 " $db > $db.n; echo "$1 $2" >> $db.n; mv $db.n $db; }
case "$op" in
-Q) grep "^${args[0]} " $db ;;
-Si) grep "^${args[0]} " /srv/repo >/dev/null ;;
-S) [ ! -e /srv/no-mirror ] || exit 1
    for a in "${args[@]}"; do l=$(grep "^$a " /srv/repo) || exit 1; put $l; done ;;
-Uw) [ ! -e /srv/no-mirror ] ;;
-U) [ ! -e /srv/refuse ] || exit 1
    for a in "${args[@]}"; do b=$(basename "$a" -aarch64.pkg.tar.xz); r=${b##*-}; b=${b%-*}; put "${b%-*}" "${b##*-}-$r"; done ;;
esac
'''
APT = r'''#!/bin/bash
echo "$(basename $0) $*" >> /var/calls
db=/var/pkgs
case "$(basename $0) $*" in
"dpkg-query -W -f=\${db:Status-Status} \${"*) cat /srv/dpkg 2>/dev/null ;;
dpkg-query*) grep -q "^${!#} " $db && echo -n installed ;;
"apt-get update") [ ! -e /srv/no-mirror ] ;;
"apt-get -s"*) cat /srv/removes 2>/dev/null; exit 0 ;;
"apt-cache -o Dir::State::status=/dev/null policy a22x-"*) echo "  Candidate: (none)" ;;
"apt-cache -o Dir::State::status=/dev/null policy"*) echo "  Candidate: 1.0-distribution" ;;
"apt-cache madison own-build") echo "own-build | 1 | http://example.org trixie/main" ;;
"apt-cache madison"*) echo "$3 | 1.6.9-2~bpo13+1 | http://deb.debian.org/debian trixie-backports/main arm64 Packages" ;;
esac
'''
CURL = r'''#!/bin/bash
# The real curl, except for downloads named in /srv/cut: those stop after some bytes, as on a lost Wi-Fi.
url=${!#}; name=$(basename "$url"); out=
for ((i=1;i<=$#;i++)); do [ "${!i}" != -o ] || { j=$((i+1)); out=${!j}; }; done
echo "curl $name" >> /var/calls
if grep -qsx "$name" /srv/cut; then head -c 100 "${url#file://}" > "$out"; exit 56; fi
args=(); skip=; for a; do case "$a" in --retry|--retry-delay|--connect-timeout) skip=1 ;; *) [ -n "$skip" ] || args+=("$a"); skip= ;; esac; done
exec /usr/bin/curl "${args[@]}"
'''


def usable():
    if not shutil.which('bwrap') or not shutil.which('curl'):
        return False
    return subprocess.run(['bwrap', '--overlay-src', '/usr', '--tmp-overlay', '/usr', '--unshare-all', '--symlink', 'usr/lib', '/lib',
                           '--symlink', 'usr/lib', '/lib64', '/usr/bin/true'], capture_output=True).returncode == 0


def bundle(target, packages, suffix='-aarch64.pkg.tar.xz', listed='{0} {1}\n', broken=False):
    top, files = 'a22x-ui-' + target, {}
    for name, version in packages.items():
        files[f'{top}/repo/{name}-{version}{suffix}'] = f'{name} {version}'.encode()
    files[f'{top}/repo/SHA256SUMS'] = ''.join(f'{hashlib.sha256(b"x" if broken else d).hexdigest()}  {n.rsplit("/", 1)[1]}\n' for n, d in files.items()).encode()
    files[f'{top}/install.list'] = ''.join(listed.format(n, v) for n, v in packages.items()).encode()
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w') as t:
        for name, data in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            t.addfile(info, io.BytesIO(data))
    return out.getvalue()


@unittest.skipUnless(usable(), 'needs bwrap with overlays, and curl')
class PhoneUi(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='a22x-phone-ui-', dir=os.environ.get('TMPDIR')))
        self.addCleanup(shutil.rmtree, self.root, True)
        for d in ('etc', 'var/lib/pacman', 'srv', 'stubs', 'home', 'build/keys'):
            (self.root / d).mkdir(parents=True)
        self.system('arch')
        self.write('etc/pacman.conf', '[options]\nHoldPkg = pacman\n')
        self.write('var/pkgs', 'phosh 0.59.0-1\ngnome-calls 51.1-2\n')
        self.write('srv/repo', 'phosh 0.59.0-1\ngnome-calls 51.1-2\nchatty 0.8.9-10\nnoto-fonts-emoji 1:20260924-1\n')
        self.stub('pacman', PACMAN)
        for name in ('apt-get', 'apt-cache', 'dpkg-query'):
            self.stub(name, APT)
        self.stub('curl', CURL)
        self.stub('uname', '#!/bin/sh\necho aarch64\n')
        self.stub('ldd', '#!/bin/sh\n[ "$1" = -r ] || exit 9\ncat "/srv/ldd-${2##*/}" /srv/ldd 2>/dev/null\n')
        self.publish(2, bundle('archlinuxarm', SET))

    def system(self, name, version=''):
        self.write('etc/os-release', f'ID={name}\nVERSION_ID={version}\n')

    def write(self, path, text, mode=0o644):
        p = self.root / path
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(text) if isinstance(text, bytes) else p.write_text(text)
        p.chmod(mode)

    def stub(self, name, text):
        self.write('stubs/' + name, text, 0o755)

    def publish(self, number, data, target='archlinuxarm', pinned=True, head=''):
        file = f'a22x-ui-{target}.tar'
        index = f'{head}{target} {file} {hashlib.sha256(data).hexdigest()}\n'.encode()
        self.write(f'srv/phone-ui-a22x{number}/{file}', data)
        self.write(f'srv/phone-ui-a22x{number}/phone-ui-packages.txt', index)
        if pinned:
            self.pin(hashlib.sha256(index).hexdigest())
        return index

    def pin(self, digest):
        import re
        # The tests' sets start at a22x2, whichever set this recovery names.
        text = re.sub(r'(?m)^REVISION=.*$', 'REVISION=a22x2', SCRIPT.read_text())
        self.write('build/a22x-phone-ui.sh', re.sub(r'(?m)^INDEX_SHA256=.*$', 'INDEX_SHA256=' + digest, text), 0o755)

    def run_ui(self, *mode, script='/build/a22x-phone-ui.sh'):
        r = subprocess.run(
            ['bwrap', '--unshare-all', '--uid', '0', '--gid', '0', '--die-with-parent', '--overlay-src', '/usr', '--tmp-overlay', '/usr',
             '--symlink', 'usr/bin', '/bin', '--symlink', 'usr/lib', '/lib', '--symlink', 'usr/lib', '/lib64', '--proc', '/proc', '--dev', '/dev',
             '--tmpfs', '/tmp', '--bind', self.root / 'etc', '/etc', '--bind', self.root / 'var', '/var', '--ro-bind', self.root / 'srv', '/srv',
             '--ro-bind', self.root / 'stubs', '/stubs', '--ro-bind', self.root / 'build', '/build', '--clearenv', '--setenv', 'PATH', '/stubs:/usr/bin',
             '--setenv', 'A22X_PHONE_UI_DOWNLOADS', 'file:///srv', '--setenv', 'A22X_PHONE_UI_PROGRAMS', '/usr/libexec/phosh /usr/libexec/phoc /usr/libexec/*.so', '/bin/sh', '-c',
             'mkdir -p /usr/libexec; for f in phosh phoc one.so; do echo x > /usr/libexec/$f; done; exec /bin/sh "$0" "$@"', script, *mode], capture_output=True, text=True, timeout=120)
        self.out = r.stdout + r.stderr
        return r.returncode

    def read(self, path):
        p = self.root / path
        return p.read_text() if p.exists() else ''

    def packages(self):
        return dict(line.split() for line in self.read('var/pkgs').splitlines())

    def calls(self):
        text = self.read('var/calls')
        (self.root / 'var/calls').unlink(missing_ok=True)
        return text

    def untouched(self):
        # The font may be there already: it replaces nothing.
        have = {k: v for k, v in self.packages().items() if k != 'noto-fonts-emoji'}
        self.assertEqual(have, {'phosh': '0.59.0-1', 'gnome-calls': '51.1-2'}, self.out)
        self.assertNotIn('IgnorePkg', self.read('etc/pacman.conf'))
        self.assertFalse((self.root / 'var/lib/a22x-phone-ui/installed').exists())

    def test_the_set_replaces_the_distributions_and_is_pinned(self):
        self.assertEqual(self.run_ui(), 0, self.out)
        have = self.packages()
        self.assertEqual({k: have[k] for k in SET}, SET)
        self.assertIn('noto-fonts-emoji', have)
        self.assertIn('IgnorePkg = phosh gnome-calls chatty # a22x-phone-ui\n', self.read('etc/pacman.conf'))
        self.assertIn('installed (a22x2)', self.read('var/lib/a22x-phone-ui/result'))
        # Everything is downloaded before the system changes.
        calls = self.calls()
        self.assertLess(calls.index('pacman -Uw'), calls.index('pacman -U '))
        # Once more: nothing to do, nothing downloaded.
        self.assertEqual(self.run_ui(), 0)
        self.assertNotIn('curl', self.calls())

    def test_a_lost_network_at_every_download_changes_nothing_and_is_tried_again(self):
        for cut in ('phone-ui-packages.txt', 'a22x-ui-archlinuxarm.tar', 'mirror'):
            with self.subTest(cut=cut):
                self.write('srv/no-mirror' if cut == 'mirror' else 'srv/cut', cut + '\n')
                self.assertEqual(self.run_ui(), 3, self.out)
                self.untouched()
                self.assertTrue((self.root / 'var/lib/a22x-phone-ui/pending').exists())
        for f in ('srv/cut', 'srv/no-mirror'):
            (self.root / f).unlink()
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertEqual(self.packages()['phosh'], SET['phosh'])
        self.assertFalse((self.root / 'var/lib/a22x-phone-ui/pending').exists())

    def test_wrong_checksums_are_refused(self):
        good = bundle('archlinuxarm', SET)
        self.write('srv/phone-ui-a22x2/a22x-ui-archlinuxarm.tar', good[:-1] + b'x')
        self.assertEqual(self.run_ui(), 2, self.out)
        self.untouched()
        self.publish(2, bundle('archlinuxarm', SET, broken=True))  # a package inside
        self.assertEqual(self.run_ui(), 2, self.out)
        self.untouched()
        self.publish(2, good)
        self.pin('0' * 64)  # another list than the recovery names
        self.assertEqual(self.run_ui(), 2, self.out)
        self.untouched()
        self.pin('@PHONE_UI_INDEX_SHA256@')  # a recovery built without one
        self.assertEqual(self.run_ui(), 1, self.out)
        self.untouched()

    def test_a_part_of_another_file_is_thrown_away_once(self):
        self.write('var/cache/a22x-build/packages/a22x-ui-archlinuxarm.tar.part', b'z' * 700)
        self.assertEqual(self.run_ui(), 0, self.out)

    def test_a_refusing_package_manager_leaves_the_distributions(self):
        self.write('srv/refuse', '')
        self.assertEqual(self.run_ui(), 2, self.out)
        self.untouched()
        self.assertIn('stay', self.read('var/lib/a22x-phone-ui/result'))

    def test_a_set_that_misses_libraries_is_taken_back(self):
        self.write('srv/ldd', '\tlibphonenumber.so.8 => not found\n')
        self.assertEqual(self.run_ui(), 2, self.out)
        self.assertEqual(self.packages()['phosh'], '0.59.0-1')
        self.assertNotIn('IgnorePkg', self.read('etc/pacman.conf'))
        self.assertIn("the distribution's are installed", self.read('var/lib/a22x-phone-ui/result'))

    def test_an_upgrade_that_breaks_the_set_brings_the_distributions_back(self):
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertEqual(self.run_ui('check'), 0)
        self.assertEqual(self.packages()['phosh'], SET['phosh'])
        self.write('srv/ldd', '\tlibphonenumber.so.8 => not found\n')
        self.write('srv/no-mirror', '')
        self.assertEqual(self.run_ui('check'), 2, self.out)
        self.assertTrue((self.root / 'var/lib/a22x-phone-ui/repair').exists())
        (self.root / 'srv/no-mirror').unlink()
        self.assertEqual(self.run_ui('check'), 0, self.out)
        self.assertEqual(self.packages()['phosh'], '0.59.0-1')
        self.assertFalse((self.root / 'var/lib/a22x-phone-ui/repair').exists())

    def test_a_library_that_keeps_its_name_but_loses_a_function(self):
        """A plugin always lacks symbols of the shell that loads it: those are known since the installation.
        A new gap in the shell or in the distribution's compositor, which shares libgmobile, counts."""
        plugin = 'undefined symbol: phosh_shell_get_default\t(/usr/libexec/one.so)\n'
        self.write('srv/ldd-one.so', plugin)
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertEqual(self.run_ui('check'), 0, self.out)
        self.assertEqual(self.packages()['phosh'], SET['phosh'])
        for name, text in (('phoc', 'undefined symbol: gm_display_panel_new_thing\t(/usr/bin/phoc)\n'),
                           ('phosh', "/usr/libexec/phosh: /usr/lib/libgtk-4.so.1: version `GTK_4_99' not found (required by /usr/libexec/phosh)\n"),
                           ('one.so', plugin + 'undefined symbol: gone\t(/usr/libexec/one.so)\n')):
            with self.subTest(name):
                self.write('srv/ldd-one.so', plugin)
                self.write('srv/ldd-' + name, text)
                self.assertEqual(self.run_ui('check'), 0, self.out)
                self.assertEqual(self.packages()['phosh'], '0.59.0-1', self.out)
                self.write('srv/ldd-' + name, plugin if name == 'one.so' else '')
                self.assertEqual(self.run_ui('update'), 0, self.out)
                self.assertEqual(self.packages()['phosh'], SET['phosh'], self.out)

    def test_a_program_that_lacks_a_symbol_from_the_start_is_not_kept(self):
        self.write('srv/ldd-phosh', 'undefined symbol: gone\t(/usr/libexec/phosh)\n')
        self.assertEqual(self.run_ui(), 2, self.out)
        self.assertEqual(self.packages()['phosh'], '0.59.0-1')

    def test_the_way_back_stays_chosen(self):
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertEqual(self.run_ui('official'), 0, self.out)
        self.assertEqual({k: self.packages()[k] for k in SET}, {'phosh': '0.59.0-1', 'gnome-calls': '51.1-2', 'chatty': '0.8.9-10'})
        self.assertNotIn('IgnorePkg', self.read('etc/pacman.conf'))
        self.assertEqual(self.run_ui(), 0)
        self.assertEqual(self.packages()['phosh'], '0.59.0-1')
        # The other button brings this recovery's set again, also without a key for updates.
        self.assertEqual(self.run_ui('update'), 0, self.out)
        self.assertEqual(self.packages()['phosh'], SET['phosh'])

    def sign(self, index, key):
        self.write('srv/phone-ui-current/phone-ui-packages.txt', index)
        path = self.root / 'srv/phone-ui-current/phone-ui-packages.txt'
        subprocess.run(['openssl', 'pkeyutl', '-sign', '-inkey', key, '-rawin', '-in', path, '-out', str(path) + '.sig'], check=True)

    def test_an_update_needs_this_projects_signature_and_a_newer_number(self):
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertEqual(self.run_ui('update'), 1, self.out)  # this recovery has no key: said, nothing changed
        keys = []
        for name in ('own', 'other'):
            keys.append(self.root / (name + '.key'))
            subprocess.run(['openssl', 'genpkey', '-algorithm', 'ed25519', '-out', keys[-1]], check=True, capture_output=True)
        subprocess.run(['openssl', 'pkey', '-in', keys[0], '-pubout', '-out', self.root / 'build/keys/a22x-phone-ui.pem'], check=True)
        newer = {**SET, 'phosh': '0.60.0-1.1'}
        index = self.publish(3, bundle('archlinuxarm', newer), pinned=False, head='# phone-ui 3\n')
        self.sign(index, keys[1])
        self.assertEqual(self.run_ui('update'), 2, self.out)
        self.sign(index, keys[0])
        self.write('srv/phone-ui-current/phone-ui-packages.txt', index + b'x y z\n')  # changed after signing
        self.assertEqual(self.run_ui('update'), 2, self.out)
        self.assertEqual(self.packages()['phosh'], SET['phosh'])
        self.sign(index, keys[0])
        self.write('srv/cut', 'a22x-ui-archlinuxarm.tar\n')
        self.assertEqual(self.run_ui('update'), 3, self.out)
        self.assertEqual(self.packages()['phosh'], SET['phosh'])
        (self.root / 'srv/cut').unlink()
        self.assertEqual(self.run_ui('update'), 0, self.out)
        self.assertEqual(self.packages()['phosh'], '0.60.0-1.1')
        self.sign(self.publish(2, bundle('archlinuxarm', SET), pinned=False, head='# phone-ui 2\n'), keys[0])
        self.assertEqual(self.run_ui('update'), 0)  # an older signed list is not taken
        self.assertEqual(self.packages()['phosh'], '0.60.0-1.1')
        # The recovery's own older set does not replace the newer one either.
        self.pin(hashlib.sha256((self.root / 'srv/phone-ui-a22x2/phone-ui-packages.txt').read_bytes()).hexdigest())
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertEqual(self.packages()['phosh'], '0.60.0-1.1')

    def test_a_system_without_a_bundle_or_phosh_is_left_alone(self):
        self.system('ubuntu', '27.04')
        self.assertEqual(self.run_ui(), 1, self.out)
        self.system('arch')
        self.write('var/pkgs', 'gnome-calls 51.1-2\n')
        self.assertEqual(self.run_ui(), 1, self.out)
        self.assertNotIn('pacman -U', self.calls())

    def debian(self, listed='{0}\n', control=''):
        self.system('debian', '13')
        self.write('etc/apt/sources.list', 'deb http://deb.debian.org/debian trixie main\n')
        for d in ('etc/apt/sources.list.d', 'etc/apt/preferences.d'):
            (self.root / d).mkdir(exist_ok=True)
        data = bundle('debian-13', SET, '_arm64.deb', listed)
        if control:
            # The list of the set's packages, as apt-ftparchive makes it.
            inside = io.BytesIO(data)
            with tarfile.open(fileobj=inside, mode='a') as t:
                info = tarfile.TarInfo('a22x-ui-debian-13/repo/Packages')
                info.size = len(control.encode())
                t.addfile(info, io.BytesIO(control.encode()))
            data = inside.getvalue()
        self.publish(2, data, 'debian-13')

    def test_apt_keeps_every_package_of_the_system(self):
        self.debian()
        self.write('srv/removes', 'Remv precious [1]\n')
        self.assertEqual(self.run_ui(), 2, self.out)
        self.assertIn('would be removed: precious', self.out)
        self.assertNotIn('apt-get -y', self.calls())
        self.assertFalse((self.root / 'etc/apt/preferences.d/a22x-phone-ui').exists())
        (self.root / 'srv/removes').unlink()
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertRegex(self.calls(), r'apt-get -y --no-install-recommends install phosh gnome-calls chatty fonts-noto-color-emoji')
        self.assertIn('1001', self.read('etc/apt/preferences.d/a22x-phone-ui'))

    def test_a_package_may_go_to_its_successor(self):
        """2026-12-26: every clean Debian 13 refused the set, for its new keyboard replaces the old one."""
        control = ('Package: phosh-osk-stevia\nReplaces: phosh-osk-stub (<< 0.49~)\n\n'
                   'Package: libgtk-4-1\nReplaces: other, libgtk-4-media-gstreamer (<< 4.19.2)\n')
        self.debian(control=control)
        fine = 'Remv phosh-osk-stub [0.46.0-1] []\nRemv libgtk-4-media-gstreamer [4.18.6+ds-2] []\nRemv gnome-initial-setup [48.1-1]\n'
        self.write('srv/removes', fine + 'Remv libgtk-4 [4.18]\n')
        self.assertEqual(self.run_ui(), 2, self.out)
        self.assertIn('would be removed: libgtk-4\n', self.out)
        self.write('srv/removes', fine)
        self.assertEqual(self.run_ui(), 0, self.out)
        # The way back brings the one before it again: a phone without a keyboard on the screen is no phone.
        self.write('srv/dpkg', 'installed 0.59.0-1+a22x16~debian13 phosh-osk-stevia\n')
        self.write('srv/removes', '')
        self.calls()
        self.assertEqual(self.run_ui('official'), 0, self.out)
        self.assertRegex(self.calls(), r'(?m)^apt-get install .* phosh-osk-stevia=1.0-distribution phosh-osk-stub libgtk-4-media-gstreamer gnome-initial-setup$')
        self.assertEqual(self.read('var/lib/a22x-phone-ui/replaced'), '')

    def test_packages_of_one_source_come_together_from_the_backports(self):
        """Mobian has parts of PipeWire that the set does not name: APT would remove them."""
        self.debian('{0}/trixie-backports\n')
        self.write('srv/dpkg', 'installed phosh phosh\ninstalled phosh phosh-libcamera\ninstalled phosh own-build\n'
                               'config-files phosh gone\ninstalled other other\n')
        self.assertEqual(self.run_ui(), 0, self.out)
        self.assertRegex(self.calls(), r'(?m)^apt-get -y --no-install-recommends install phosh/trixie-backports gnome-calls/trixie-backports '
                                       r'chatty/trixie-backports fonts-noto-color-emoji phosh-libcamera/trixie-backports$')

    def test_the_way_back_takes_every_package_of_the_set(self):
        """2026-12-26: APT named the set's own newer version as the best one, and nothing went back."""
        self.debian()
        self.assertEqual(self.run_ui(), 0, self.out)
        self.write('srv/dpkg', 'installed 0.59.0-1+a22x16~debian13 phosh\ninstalled 4.22.4-1+a22x16~debian13 libgtk-4-1\n'
                               'installed 0.1.0-1+a22x16~debian13 a22x-alarm\ninstalled 1.0 precious\nconfig-files 1+a22x16~debian13 gone\n')
        self.write('srv/removes', 'Remv precious [1.0]\n')
        self.calls()
        self.assertEqual(self.run_ui('official'), 2, self.out)
        self.assertNotIn('apt-get install', self.calls())
        self.write('srv/removes', 'Remv a22x-alarm [0.1.0-1+a22x16~debian13]\n')
        self.assertEqual(self.run_ui('official'), 0, self.out)
        self.assertRegex(self.calls(), r'(?m)^apt-get install -y --no-install-recommends --allow-downgrades '
                                       r'phosh=1.0-distribution libgtk-4-1=1.0-distribution a22x-alarm-$')
        self.assertFalse((self.root / 'etc/apt/preferences.d/a22x-phone-ui').exists())


class Ready(unittest.TestCase):
    """The notice after the sign-in: stand-ins for busctl, systemctl and gdbus, nothing else runs."""
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='a22x-ready-', dir=os.environ.get('TMPDIR')))
        self.addCleanup(shutil.rmtree, self.root, True)
        for d in ('stubs', 'home', 'run/a22x/native-r', 'var/lib/a22x', 'var/lib/a22x-phone-ui', 'etc/a22x', 'mm'):
            (self.root / d).mkdir(parents=True)
        (self.root / 'run/a22x/native-r/runtime.json').write_text('{}')
        self.stub('busctl', '#!/bin/sh\nn=${4##*/}; cat "%s/mm/$n.$6" 2>/dev/null\n' % self.root)
        self.stub('systemctl', '#!/bin/sh\n[ -e "%s/failed" ]\n' % self.root)
        self.stub('gdbus', '#!/bin/sh\necho "$*" >> "%s/shown"\n' % self.root)

    def stub(self, name, text):
        (self.root / 'stubs' / name).write_text(text)
        (self.root / 'stubs' / name).chmod(0o755)

    def sim(self, n, unlock=1, state=1, name='Net'):
        for key, value in (('Sim', 'o "/org/freedesktop/ModemManager1/SIM/%d"' % n), ('UnlockRequired', 'u %d' % unlock),
                           ('RegistrationState', 'u %d' % state), ('OperatorName', 's "%s"' % name)):
            (self.root / 'mm' / f'{n}.{key}').write_text(value + '\n')

    def run_ready(self, *args, lang='C'):
        env = {'PATH': f'{self.root}/stubs:/usr/bin', 'HOME': str(self.root / 'home'), 'LANG': lang, 'A22X_READY_ROOT': str(self.root), 'A22X_READY_WAIT': '0'}
        r = subprocess.run(['sh', str(READY), *args], env=env, capture_output=True, text=True, timeout=60)
        self.assertEqual((r.returncode, r.stderr), (0, ''))
        return r.stdout

    def test_every_state_has_its_words(self):
        self.assertIn('calm: No SIM card', self.run_ready('--print'))
        self.sim(0, name='Telekom.de')
        self.assertEqual(self.run_ready('--print'), 'ready: Mobile network is ready: SIM 1 Telekom.de.\n')
        self.sim(1, unlock=2)
        self.assertIn('calm: SIM 2 is locked: enter its PIN', self.run_ready('--print'))
        self.sim(1, state=2)
        self.assertIn('wait: Still looking', self.run_ready('--print'))
        self.sim(1, state=3)
        self.assertIn('wait: The network refused SIM 2', self.run_ready('--print'))
        self.sim(1, state=5, name='Vodafone')
        self.assertIn('SIM 1 Telekom.de, SIM 2 Vodafone', self.run_ready('--print'))
        (self.root / 'failed').touch()
        self.assertIn('fault: The modem service', self.run_ready('--print'))
        (self.root / 'run/a22x/native-r/runtime.json').unlink()
        self.assertIn('fault: This BOOT has no modem driver', self.run_ready('--print'))
        (self.root / 'var/lib/a22x/modem-missing').write_text('pipewire alsa-utils\n')
        self.assertIn('more programs: pipewire alsa-utils.', self.run_ready('--print'))
        (self.root / 'etc/a22x/firstboot.conf').touch()
        self.assertIn('fault: The setup is not finished', self.run_ready('--print'))
        self.assertIn('Налаштування ще не завершено', self.run_ready('--print', lang='uk_UA.UTF-8'))
        self.assertIn('Die Einrichtung', self.run_ready('--print', lang='de_DE.UTF-8'))

    def test_the_same_news_is_shown_once(self):
        self.sim(0)
        self.run_ready(); self.run_ready()
        shown = (self.root / 'shown').read_text()
        self.assertEqual(shown.count('Mobile network is ready'), 1)
        (self.root / 'var/lib/a22x-phone-ui/result').write_text('the phone programs could not be downloaded; it is installed when the network is there\n')
        (self.root / 'var/lib/a22x-phone-ui/pending').touch()
        self.run_ready()
        self.assertIn('could not be downloaded', (self.root / 'shown').read_text())


if __name__ == '__main__':
    unittest.main()
