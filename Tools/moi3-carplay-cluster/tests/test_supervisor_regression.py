"""Exercise the Linux supervisor without vehicle services or real-time sleeps."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


@unittest.skipUnless(sys.platform.startswith('linux'), 'requires Linux supervisor headers')
class SupervisorRegressionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        build = TemporaryDirectory()
        cls.addClassCleanup(build.cleanup)
        cls.probe = Path(build.name) / 'supervisor_probe'
        source = Path(__file__).with_name('supervisor_probe.c')
        subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                        source, '-o', cls.probe], check=True)
        cls.sender = Path(build.name) / 'carplay-sender'
        subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', source.parent.parent / 'sender.c',
                        '-o', cls.sender], check=True)

    def run_case(self, mode):
        with TemporaryDirectory() as work:
            (Path(work) / 'carplay-sender').symlink_to(self.sender)
            subprocess.run([self.probe, mode], cwd=work, check=True, timeout=5)

    def test_reconnect(self):
        for mode in ('quick', 'disconnect', 'wireless', 'scene'):
            with self.subTest(mode=mode):
                self.run_case(mode)

    def test_disconnect_during_takeover(self):
        for mode in ('probe', 'park', 'before-bind', 'bind', 'no-ack'):
            with self.subTest(mode=mode):
                self.run_case(mode)

    def test_destination_on_reconnect(self):
        for mode in ('address', 'interface', 'port', 'fallback'):
            with self.subTest(mode=mode):
                self.run_case(mode)

    def test_stalled_output(self):
        self.run_case('stall')

    def test_handback_failure(self):
        for mode in ('stale', 'held', 'restore'):
            with self.subTest(mode=mode):
                self.run_case(mode)
