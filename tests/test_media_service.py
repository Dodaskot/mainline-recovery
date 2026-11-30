"""media_service.py: which layers the player and Bluetooth run in, and the processes it leaves (2026-11-22)."""
import fcntl
import json
import os
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import media_service  # noqa: E402


class LayerTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        base = Path(self.folder.name)
        self.cache = base / 'web-cache'
        self.cache.mkdir()
        self.published = {}
        patches = [
            mock.patch.object(media_service.web_cache, 'CACHE', self.cache),
            mock.patch.object(media_service.web_cache, 'cached', lambda manifest=None: self.published.get(
                'engine' if manifest in (None, media_service.web_cache.MANIFEST) else str(manifest))),
            mock.patch.object(media_service.web_cache, 'notify', lambda message: None),
            mock.patch.object(media_service.web_cache, 'ensure', self.ensure),
        ]
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)
        self.ensured = []

    def tearDown(self):
        self.folder.cleanup()

    def ensure(self, wait=True, manifest=None, label=None, over=None):
        self.ensured.append(Path(manifest).name if manifest else 'engine')
        # the layer of its own stands alone; the small one goes over the engine (web_cache's default)
        self.assertEqual(over, () if manifest == media_service.FULL_MANIFEST else None)
        if manifest is None:
            # as web_cache.ensure: waits for the lock of a preparation under way, then finds it published
            with (self.cache.parent / 'web-cache.lock').open('a+b') as lock:
                fcntl.flock(lock, fcntl.LOCK_EX)
            return self.published.get('engine') or Path('/engine')
        return Path('/' + Path(manifest).name)

    def test_the_engine_in_ram_takes_the_small_layer(self):
        self.published['engine'] = Path('/engine')
        self.assertEqual(media_service.layers(), [Path('/media_packages.json'), Path('/engine')])
        self.assertEqual(self.ensured, ['media_packages.json'])

    def test_no_engine_and_none_coming_takes_the_layer_of_its_own(self):
        self.assertEqual(media_service.layers(), [Path('/media_full_packages.json')])

    def test_an_engine_being_prepared_is_waited_for(self):
        lock = (self.cache.parent / 'web-cache.lock').open('a+b')
        fcntl.flock(lock, fcntl.LOCK_EX)

        def publish():
            time.sleep(0.3)
            self.published['engine'] = Path('/engine')
            fcntl.flock(lock, fcntl.LOCK_UN)
            lock.close()
        threading.Thread(target=publish).start()
        self.assertEqual(media_service.layers(), [Path('/media_packages.json'), Path('/engine')])
        self.assertNotIn('media_full_packages.json', self.ensured)


class SharedPluginTests(unittest.TestCase):
    """#19 (2026-11-29): BlueALSA's plugin where a browser started first finds it (web_launch binds RUN/run/alsa)."""

    def test_the_plugin_is_copied_readable_and_replaced_whole(self):
        with tempfile.TemporaryDirectory() as folder:
            run, root = Path(folder, 'run'), Path(folder, 'root')
            source = root / 'usr/lib/alsa-lib/libasound_module_pcm_bluealsa.so'
            with mock.patch.object(media_service, 'RUN', run), mock.patch.object(media_service, 'ROOT', root):
                self.assertFalse(media_service.share_alsa_plugin())           # no runtime yet: the folder only
                self.assertEqual((run / 'run/alsa').stat().st_mode & 0o777, 0o755)
                source.parent.mkdir(parents=True)
                source.write_bytes(b'plugin one')
                self.assertTrue(media_service.share_alsa_plugin())
                shared = run / 'run/alsa' / source.name
                self.assertEqual((shared.read_bytes(), shared.stat().st_mode & 0o777), (b'plugin one', 0o644))
                source.write_bytes(b'plugin two')
                self.assertTrue(media_service.share_alsa_plugin())
                self.assertEqual(shared.read_bytes(), b'plugin two')
                self.assertEqual(sorted(p.name for p in (run / 'run/alsa').iterdir()), [source.name])


class SoundOutputTests(unittest.TestCase):
    """2026-11-22: the interface tells where the browser's sound goes; the service writes sound.py's file."""
    def test_the_chosen_device_and_the_phone_reach_the_file(self):
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            service = media_service.Service()
            told = []
            service.tell = told.append
            with mock.patch.object(media_service.sound, 'SELECT', root / 'output'), \
                    mock.patch.object(media_service.sound, 'STATE', root / 'sound.json'):
                service.request(None, '{"op":"sound-output","bluetooth":"aa:bb:cc:dd:ee:ff"}')
                self.assertEqual((root / 'output').read_text(), 'a22x_bt:DEV=AA:BB:CC:DD:EE:FF\n')
                service.request(None, '{"op":"sound-output","bluetooth":""}')
                self.assertEqual((root / 'output').read_text(), 'a22x_phone\n')
                service.request(None, '{"op":"sound-output","bluetooth":"default\\npcm.x"}')
                self.assertEqual((root / 'output').read_text(), 'a22x_phone\n')
            self.assertEqual([e['event'] for e in told], ['error'])

    def test_a_refused_connection_is_told_only_if_the_device_did_not_connect(self):
        # #19 (2026-11-30): the earbuds connected by themselves while Connect was refused, and the page said «Failed»
        told = []
        bt = media_service.Bluetooth.__new__(media_service.Bluetooth)
        bt.service = mock.Mock(tell=told.append)
        bt.pending = {7: ('connect', 'AA:BB:CC:DD:EE:01'), 8: ('connect', 'AA:BB:CC:DD:EE:02')}
        bt.refused = {}
        bt.question = None
        bt.devices = {}
        bt.path = lambda address: '/org/bluez/hci0/dev_' + address.replace(':', '_')
        failed = lambda serial: mock.Mock(kind=media_service.dbus_min.ERROR, fields={'reply': serial, 'error': 'org.bluez.Error.Failed'})
        bt.finished(failed(7)); bt.finished(failed(8))
        self.assertEqual(told, [])
        bt.devices[bt.path('AA:BB:CC:DD:EE:01')] = {'Connected': True}
        bt.refused = {a: (0, text) for a, (when, text) in bt.refused.items()}
        bt.tell_refused()
        self.assertEqual([e['address'] for e in told], ['AA:BB:CC:DD:EE:02'])
        self.assertEqual(bt.refused, {})

    def test_the_players_hold_takes_the_browser_off_the_headphones_and_gives_them_back(self):
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            service = media_service.Service()
            service.tell = lambda event: None
            with mock.patch.object(media_service.sound, 'SELECT', root / 'output'), \
                    mock.patch.object(media_service.sound, 'STATE', root / 'sound.json'):
                service.request(None, '{"op":"sound-output","bluetooth":"AA:BB:CC:DD:EE:FF"}')
                service.request(None, '{"op":"sound-hold","hold":true}')
                self.assertEqual((root / 'output').read_text(), 'a22x_quiet\n')
                # a device chosen while the player holds the output waits for the hold's end
                service.request(None, '{"op":"sound-output","bluetooth":"AA:BB:CC:DD:EE:01"}')
                self.assertEqual((root / 'output').read_text(), 'a22x_quiet\n')
                service.request(None, '{"op":"sound-hold","hold":false}')
                self.assertEqual((root / 'output').read_text(), 'a22x_bt:DEV=AA:BB:CC:DD:EE:01\n')
                # with the phone chosen a hold changes nothing
                service.request(None, '{"op":"sound-output","bluetooth":""}')
                service.request(None, '{"op":"sound-hold","hold":true}')
                service.request(None, '{"op":"sound-hold","hold":false}')
                self.assertEqual((root / 'output').read_text(), 'a22x_phone\n')

    def test_the_bus_lets_the_browser_speak_to_bluealsa_only(self):
        policy = media_service.BROWSER_SOUND_POLICY
        self.assertIn('<policy user="nobody">', policy)
        self.assertIn('<allow send_destination="org.bluealsa"/>', policy)
        self.assertEqual(policy.count('<allow'), 1)


class HeadphoneVolumeTests(unittest.TestCase):
    """#19 (2026-11-29): BlueALSA's own volume of the chosen headphones full and unmuted, the recovery's volume
    before it the one that changes."""
    ADDRESS = '00:11:22:33:44:55'

    def pcm(self, volume, transport='A2DP-source', mode='sink', device='/org/bluez/hci0/dev_00_11_22_33_44_55'):
        return {'Device': device, 'Transport': transport, 'Mode': mode, 'Volume': volume}

    def test_only_the_playback_to_the_chosen_device_is_set(self):
        sets = []

        class Bus:
            def set(self, *args):
                sets.append(args)
        bt = media_service.Bluetooth.__new__(media_service.Bluetooth)
        bt.bus = Bus()
        pcms = {'/a': self.pcm(0x2020), '/b': self.pcm(0x2020, transport='HFP-AG'), '/c': self.pcm(0x2020, mode='source'),
                '/d': self.pcm(0x2020, device='/org/bluez/hci0/dev_00_11_22_33_44_66'), '/e': self.pcm(0x7f7f)}
        with mock.patch.object(media_service, 'log'):
            self.assertEqual(bt.full_volume(self.ADDRESS.lower(), pcms), 1)
            self.assertEqual(bt.full_volume('', pcms), 0)
        self.assertEqual(sets, [('org.bluealsa', '/a', 'org.bluealsa.PCM1', 'Volume', 'q', 0x7f7f)])

    def test_soft_volume_is_turned_native_and_the_full_volume_sent(self):
        # #19 (beta45's log): soft volume never told the earbuds a volume; native, it goes to them over AVRCP
        sets = []

        class Bus:
            def set(self, *args):
                sets.append(args)
        bt = media_service.Bluetooth.__new__(media_service.Bluetooth)
        bt.bus = Bus()
        pcm = dict(self.pcm(0x7f7f), SoftVolume=True)
        with mock.patch.object(media_service, 'log') as log:
            self.assertEqual(bt.full_volume(self.ADDRESS, {'/a': pcm}), 1)
        self.assertEqual(sets, [('org.bluealsa', '/a', 'org.bluealsa.PCM1', 'SoftVolume', 'b', False),
                                ('org.bluealsa', '/a', 'org.bluealsa.PCM1', 'Volume', 'q', 0x7f7f)])
        self.assertIn('native', ' '.join(str(a) for call in log.call_args_list for a in call.args))
        # already native and full: nothing to do
        sets.clear()
        with mock.patch.object(media_service, 'log'):
            self.assertEqual(bt.full_volume(self.ADDRESS, {'/a': dict(self.pcm(0x7f7f), SoftVolume=False)}), 0)
        self.assertEqual(sets, [])

    def test_the_volume_as_bluealsa_has_it(self):
        self.assertEqual(media_service.full_volume_value(0x8080), ('q', 0x7f7f))  # muted
        self.assertIsNone(media_service.full_volume_value(0x7f7f))
        self.assertEqual(media_service.full_volume_value(b'\x10\x90'), ('ay', b'\x7f\x7f'))
        self.assertIsNone(media_service.full_volume_value(b'\x7f\x7f'))
        self.assertIsNone(media_service.full_volume_value(None))
        self.assertIsNone(media_service.full_volume_value(True))

    def test_a_new_pcm_of_the_chosen_device_gets_it(self):
        bt = media_service.Bluetooth.__new__(media_service.Bluetooth)
        message = mock.Mock(fields={'member': 'InterfacesAdded', 'path': '/'},
                            body=['/org/bluealsa/hci0/dev_00_11_22_33_44_55/a2dpsrc/sink', {'org.bluealsa.PCM1': self.pcm(0)}])
        with mock.patch.object(media_service.sound, 'state', return_value={'bluetooth': self.ADDRESS}), \
                mock.patch.object(bt, 'full_volume') as full:
            bt.signal(message)
        full.assert_called_once_with(self.ADDRESS, {message.body[0]: self.pcm(0)})

    def test_the_pcms_come_from_the_object_manager(self):
        # bluez-alsa 4 has no Manager1.GetPCMs: its PCMs are the objects with org.bluealsa.PCM1 at its root
        class Bus:
            def call(self, *args):
                self.args = args
                return [{'/org/bluealsa/hci0/dev_00_11_22_33_44_55/a2dpsrc/sink': {'org.bluealsa.PCM1': {'Volume': 1}},
                         '/org/bluealsa': {'org.bluealsa.Manager1': {'Version': '4.3.1'}}}]
        bus = Bus()
        self.assertEqual(media_service.bluealsa_pcms(bus), {'/org/bluealsa/hci0/dev_00_11_22_33_44_55/a2dpsrc/sink': {'Volume': 1}})
        self.assertEqual(bus.args, ('org.bluealsa', '/org/bluealsa', 'org.freedesktop.DBus.ObjectManager', 'GetManagedObjects'))


class CodecTests(unittest.TestCase):
    """#19: LDAC put on BlueALSA's list, AAC left on it, SBC always (2026-11-30: the tester's earbuds normally play LDAC)."""

    def test_bluealsa_offers_ldac_and_keeps_aac(self):
        self.assertIn('--codec=LDAC', media_service.BLUEALSA_ARGV)
        self.assertIn('--codec=AAC', media_service.BLUEALSA_ARGV)
        # the transport outlives a hand-over between the Player and the browser (#19, beta51)
        self.assertIn('--keep-alive=5', media_service.BLUEALSA_ARGV)
        self.assertNotIn('--codec=-AAC', media_service.BLUEALSA_ARGV)
        self.assertEqual(media_service.BLUEALSA_ARGV[0], '/usr/bin/bluealsa')
        # music only: no call profile beside it (#19, beta45)
        self.assertEqual([media_service.BLUEALSA_ARGV[k + 1] for k, a in enumerate(media_service.BLUEALSA_ARGV) if a == '-p'],
                         ['a2dp-source'])

    def test_a_bluealsa_that_refuses_the_option_starts_with_its_own_codecs(self):
        started = []

        class Gone:
            returncode = 1

            def poll(self):
                return 1

        class Running:
            def poll(self):
                return None

        def start(argv, **_):
            started.append(argv)
            return Gone() if len(started) == 1 else Running()
        with mock.patch.object(media_service, 'start', start), mock.patch.object(media_service, 'log'):
            self.assertIsInstance(media_service.start_bluealsa(wait=0.2), Running)
        self.assertEqual(started[0], media_service.BLUEALSA_ARGV)
        self.assertFalse([a for a in started[1] if a.startswith(('--codec=', '--keep-alive='))])
        self.assertEqual(started[1], ['/usr/bin/bluealsa', '--loglevel=info', '-p', 'a2dp-source'])

    def test_one_that_takes_it_is_kept(self):
        class Running:
            def poll(self):
                return None
        with mock.patch.object(media_service, 'start', return_value=Running()) as start:
            media_service.start_bluealsa(wait=0.1)
        start.assert_called_once_with(media_service.BLUEALSA_ARGV)

    def test_a_stream_starting_is_logged_without_the_device(self):
        bt = media_service.Bluetooth.__new__(media_service.Bluetooth)
        bt.service = mock.Mock()
        path = '/org/bluealsa/hci0/dev_00_11_22_33_44_55/a2dpsrc/sink'
        message = mock.Mock(fields={'member': 'PropertiesChanged', 'path': path},
                            body=['org.bluealsa.PCM1', {'Running': True, 'Codec': 'SBC'}, []])
        with mock.patch.object(media_service, 'log') as log:
            bt.signal(message)
        text = ' '.join(str(a) for call in log.call_args_list for a in call.args)
        self.assertIn('A2DP', text)
        self.assertIn('running yes', text)
        self.assertIn('codec SBC', text)
        self.assertNotIn('00_11_22', text)
        self.assertNotIn('00:11:22', text)
        self.assertEqual(media_service.stream_kind('/org/bluealsa/hci0/dev_00_11_22_33_44_55/sco/sink'), 'call audio')


class BluetoothTests(unittest.TestCase):
    def test_a_device_without_an_icon_is_known_by_its_profiles(self):
        """2026-11-22, live: Sennheiser MOMENTUM 4 gives BlueZ no Icon, only its UUIDs."""
        sink = '0000110B-0000-1000-8000-00805F9B34FB'
        self.assertEqual(media_service.device_kind({'UUIDs': [sink]}), 'audio')
        self.assertEqual(media_service.device_kind({'UUIDs': ['00001124-0000-1000-8000-00805f9b34fb']}), 'keyboard')
        self.assertEqual(media_service.device_kind({'UUIDs': ['00001812-0000-1000-8000-00805f9b34fb']}), 'keyboard')
        self.assertEqual(media_service.device_kind({'Icon': 'input-mouse', 'UUIDs': [sink]}), 'mouse')
        self.assertEqual(media_service.device_kind({}), 'other')

    def test_le_is_kept_on_the_1m_phy(self):
        """2026-11-22, live: the keyboard's LE link failed with 0x3e while 2M and Coded were offered."""
        everything, configurable = 0x7fff, 0x79fe
        want = media_service.le_phy_selection(everything, configurable)
        self.assertEqual(want, 0x07ff)                       # BR/EDR as it was, LE 1M only
        self.assertIsNone(media_service.le_phy_selection(want, configurable))
        # A controller with no 2M or Coded to configure is left alone.
        self.assertIsNone(media_service.le_phy_selection(0x07ff, 0x01fe))


class BluetoothStateTests(unittest.TestCase):
    def bt(self):
        told = []
        service = mock.Mock(tell=told.append)
        bt = media_service.Bluetooth(service)
        bt.bus = mock.Mock()
        return bt, told

    def test_the_switch_shows_where_the_adapter_is_going(self):
        """2026-11-22, the owner's video: on, back off while powering, on again."""
        bt, _ = self.bt()
        for power, powered, shown in (('off-enabling', False, True), ('on', True, True), ('on-disabling', True, False),
                                      ('off', False, False), (None, True, True)):
            bt.adapter = {'Powered': powered} if power is None else {'Powered': powered, 'PowerState': power}
            self.assertEqual(bt.state()['powered'], shown, power)

    def test_the_number_goes_when_the_pairing_ends(self):
        """2026-11-22, the owner: the keyboard's number stayed on the screen after it was paired."""
        bt, told = self.bt()
        for kind in (media_service.dbus_min.METHOD_RETURN if hasattr(media_service.dbus_min, 'METHOD_RETURN') else 2,
                     media_service.dbus_min.ERROR):
            told.clear()
            bt.pending = {7: ('pair', '00:11:22:33:44:66')}
            bt.question = ('call', 'confirm')
            message = mock.Mock(kind=kind, fields={'reply': 7, 'error': 'org.bluez.Error.AuthenticationCanceled'})
            with mock.patch.object(bt, 'call_async'), mock.patch.object(bt, 'path', return_value='/dev'):
                bt.finished(message)
            self.assertIn({'event': 'pairing', 'kind': 'none'}, told)
            self.assertIsNone(bt.question)


class StartTests(unittest.TestCase):
    """2026-11-27, issue 18: a start that failed showed a raw error and was never tried again."""

    def test_reasons_are_sentences_the_interface_translates(self):
        import socket
        import urllib.error
        offline = urllib.error.URLError(socket.gaierror(-3, 'Try again'))
        self.assertEqual(media_service.reason_of(offline), media_service.REASON_OFFLINE)
        self.assertEqual(media_service.reason_of(urllib.error.HTTPError('u', 503, 'x', {}, None)), media_service.REASON_PREPARE)
        self.assertEqual(media_service.reason_of(RuntimeError('Browser component did not contain a required file: a b')),
                         media_service.REASON_PREPARE)
        self.assertEqual(media_service.reason_of(RuntimeError('Insufficient free RAM for the player and bluetooth')),
                         media_service.REASON_MEMORY)
        self.assertEqual(media_service.reason_of(RuntimeError('BlueZ did not start')), 'BlueZ did not start')

    def test_a_failed_start_is_tried_again_when_asked_and_a_running_player_is_left_alone(self):
        service = media_service.Service()
        starts = []

        def start():
            starts.append(1)
            if len(starts) == 1:
                raise media_service.urllib.error.URLError('no network')
            service.processes['player'] = mock.Mock(poll=lambda: None)
        with mock.patch.object(service, 'start', start), mock.patch.object(service, 'stop'), \
                mock.patch.object(media_service, 'log'), mock.patch('traceback.print_exc'):
            self.assertFalse(service.attempt())
            self.assertEqual(service.reason, media_service.REASON_OFFLINE)
            service.retry()                       # too soon after the first try
            self.assertEqual(len(starts), 1)
            service.attempted -= media_service.RETRY_GAP + 1
            service.retry()
            self.assertEqual(len(starts), 2)
            self.assertIsNone(service.reason)
            service.attempted -= media_service.RETRY_GAP + 1
            service.retry()                       # the player runs: nothing is started again
            self.assertEqual(len(starts), 2)

    def test_the_diagnostics_name_no_device(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(media_service, 'PID_FILE', Path(tmp, 'pid')), \
                mock.patch.object(media_service, 'leftovers', lambda: []), \
                mock.patch.object(media_service.web_cache, 'CACHE', Path(tmp)):
            state = media_service.diagnostics()
        self.assertFalse(state['service_running'])
        self.assertIn('layers_in_ram', state)
        self.assertNotIn('devices', json.dumps(state))


class LeftoverTests(unittest.TestCase):
    def test_only_processes_in_the_media_root_are_ours(self):
        with mock.patch.object(media_service, 'ROOT', Path('/run/a22x-recovery/media/root')), \
             mock.patch.object(media_service.os, 'listdir', return_value=['1', '2', str(os.getpid()), 'self']), \
             mock.patch.object(media_service.os, 'readlink',
                               side_effect=lambda p: {'/proc/1/root': '/', '/proc/2/root': '/run/a22x-recovery/media/root'}.get(p, '/')):
            self.assertEqual(media_service.leftovers(), [2])


if __name__ == '__main__':
    unittest.main()
