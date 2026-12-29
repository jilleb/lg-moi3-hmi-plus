"""Run the ARM handoff fixture against mock procfs and the stock display API."""
import json
import os
from pathlib import Path
import subprocess
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from tempfile import TemporaryDirectory
from threading import Thread
import unittest


DISPLAY = '/displaymanagement/displays/native'
STREAM = '/displaymanagement/streamParameters/native'
SURFACE = '/displaymanagement/renderingSurfaces/native'
MSS = '/lge/app_ro/graphics/multi-display/multi-screen-server'
PEER = 'FF140000000000000000000000000204:A730'


class Rsi(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def respond(self, value):
        data = json.dumps(value).encode()
        self.send_response(200)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        surface = dict(uri=SURFACE, name='navi-kombi-renderingsurface', display=DISPLAY,
                       width=1280, height=480, internalIdentifier='33',
                       streamParameters=STREAM if self.server.linked else {})
        values = {
            DISPLAY.rsplit('/', 1)[0]: [dict(name='navi-kombi-display', uri=DISPLAY)],
            STREAM.rsplit('/', 1)[0]: [dict(name='navi-kombi-streamparameters', uri=STREAM,
                                           **self.server.endpoint)],
            SURFACE.rsplit('/', 1)[0]: [surface],
            SURFACE: surface,
        }
        self.respond(values[self.path])

    def do_POST(self):
        value = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        self.server.mutations.append((self.path, value))
        if self.path == SURFACE:
            self.server.linked = bool(value['streamParameters'])
        self.respond({'status': 'ok'})


def socket_row(port, inode, peer):
    return f'0: 00000000000000000000000000000001:{port:04X} {peer} 07 0:0 00:0 0 0 0 {inode}\n'


def owner(proc, pid, started, cmdline, exe):
    path = proc / str(pid)
    (path / 'fd').mkdir(parents=True)
    (path / 'cmdline').write_bytes(cmdline.encode() + b'\0')
    (path / 'stat').write_text(f'{pid} (multi-screen-server) S ' + ('0 ' * 18) + f'{started} 0\n')
    (path / 'exe').symlink_to(exe)
    return path / 'fd'


@unittest.skipUnless(os.environ.get('CARPLAY_HANDOVER_PROBE'), 'requires the ARM handover probe')
class HandoverTest(unittest.TestCase):
    def check_route(self, mode, *, port=49501, started=510, peer=PEER, exe=MSS,
                    owns_port=True, extra_socket=False, old_port_held=False, endpoint=None):
        with TemporaryDirectory() as work, ThreadingHTTPServer(('127.0.0.1', 0), Rsi) as rsi:
            rsi.linked = mode == 'park'
            rsi.endpoint = endpoint if endpoint is not None else dict(ip='ff14::2:4%lo', port=42800)
            rsi.mutations = []
            Thread(target=rsi.serve_forever, daemon=True).start()
            try:
                proc = Path(work)
                fd = owner(proc, 314, started, MSS, exe)
                (fd/'7').symlink_to('socket:[12345]' if owns_port else 'socket:[54321]')
                # The exact executable wins over a process that merely names it as an argument.
                distracting = owner(proc, 315, 515, '/bin/echo\0' + MSS, '/bin/echo')
                (distracting/'7').symlink_to('socket:[34567]')
                rows = socket_row(port, 12345, peer) + socket_row(49001, 34567, peer)
                if extra_socket:
                    (fd/'8').symlink_to('socket:[23456]')
                    rows += socket_row(49503, 23456, peer)
                if old_port_held:
                    rows += socket_row(49501, 45678, peer)
                (proc/'net').mkdir()
                (proc/'net/udp6').write_text(rows)
                (proc/'net/udp').touch()
                firmware = Path(os.environ.get('MOI3_ARM_RUNTIME', '/tmp/moi3-hmi-probe/root'))
                result = subprocess.run(
                    ['qemu-aarch64-static', '-L', str(firmware), str(firmware/'lib64/ld-linux-aarch64.so.1'),
                     '--library-path', str(firmware/'lib64'), os.environ['CARPLAY_HANDOVER_PROBE'], mode],
                    env=dict(os.environ, MOI3_HANDOVER_PROC=work,
                             MOI3_HANDOVER_RSI_PORT=str(rsi.server_port)),
                    capture_output=True, text=True, timeout=16)
                return result, rsi.linked, rsi.mutations
            finally:
                rsi.shutdown()

    def test_live_and_partial_destinations(self):
        for endpoint, expected in (
            (dict(ipAddress='ff14::2:5%lo', port=42801), 'live ff14::2:5%lo 42801'),
            (dict(ip='ff14::2:4%lo'), 'fallback ff14::2:4%lo 42800'),
        ):
            with self.subTest(endpoint=endpoint):
                result, _, changes = self.check_route('endpoint', endpoint=endpoint)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stdout.strip(), expected)
                self.assertEqual(changes, [])

    def test_native_socket_can_park_without_trace_listener(self):
        result, linked, changes = self.check_route('park')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f'journal 49501 314 510 {PEER}', result.stdout)
        self.assertFalse(linked)
        self.assertEqual(changes, [(SURFACE, {'streamParameters': {}})])

    def test_unverified_socket_cannot_park(self):
        for state in ({'owns_port': False}, {'extra_socket': True}, {'port': 49502}):
            with self.subTest(state=state):
                result, linked, changes = self.check_route('park', **state)
                self.assertEqual(result.returncode, 1, (result.stdout, result.stderr))
                self.assertNotIn('journal', result.stdout)
                self.assertTrue(linked)
                self.assertEqual(changes, [])

    def assert_restored(self, mode, **state):
        result, linked, changes = self.check_route(mode, **state)
        self.assertEqual(result.returncode, 0, (result.stdout, result.stderr))
        self.assertTrue(linked)
        self.assertEqual(changes, [(SURFACE, {'streamParameters': STREAM})])

    def test_original_port_can_restore_without_trace_listener(self):
        self.assert_restored('restore')
        self.assert_restored('legacy-restore')

    def test_verified_restart_can_restore_new_port(self):
        self.assert_restored('restore', port=49502, started=520)

    def test_unverified_restart_keeps_restore_unconfirmed(self):
        for mode, state in (
            ('restore', {'started': 510}),
            ('restore', {'started': 520, 'peer': PEER.replace('A730', 'A731')}),
            ('restore', {'started': 520, 'exe': '/bin/echo'}),
            ('restore', {'started': 520, 'old_port_held': True}),
            ('legacy-restore', {'started': 520}),
        ):
            with self.subTest(mode=mode, state=state):
                result, linked, changes = self.check_route(mode, port=49502, **state)
                self.assertEqual(result.returncode, 1, (result.stdout, result.stderr))
                self.assertTrue(linked)
                self.assertEqual(changes, [(SURFACE, {'streamParameters': STREAM})])
