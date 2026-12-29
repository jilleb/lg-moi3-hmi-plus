"""Attach the overlay filter to an already running factory SimpleNav (Python 2.7)."""
from __future__ import print_function

import ctypes
import errno
import hashlib
import os
import signal
import struct
import subprocess
import sys

# Reuse the sealed release's ARM64 loader in this companion's own interpreter.
# No CarPlay activation, display bindings or firmware selector run here.
import activate as loader

UNIT = 'simplenav.service'
APP = '/lge/app_rw/smartlink/simplenav/simplenav'
SETTINGS = '/vw/moi3-hmi-trial'
RUN = '/run/hmiplus-cluster-overlays'
OVERRIDE = '/run/systemd/system/simplenav.service.d/87-hmiplus-cluster-overlays.conf'
UNIT_SHA = '79522413e01fa7bf7507d4fe970193a43e39fdd39547929ecb73ac686e9f7b5c'
# R_AARCH64_JUMP_SLOT(read), relative to the mapped PIE. Stock and SmartLink fixes.
READ_SLOT = {
    # MU1940, v1.3 beta, v1.31
    '925fe647edd907f6efda22a3920f46857e2cdfc114386ec9afc76b6074742db6': 0x509b0,
    'e4af71cc97aee5167be6afde83d93bb2c34a10eb49232ece3bf9a7fa6cf12c64': 0x509b0,
    '1965ee420c69ea0d251950b274de76183c38faf170af6f01af170ff229d065c7': 0x509b0,
    # MU1988
    'f75f8f1926d88e5945e25556a3af661367e31bbb07d6c2611b8ccb773b5cb1cd': 0x4f9a8,
    '834fba2efd5e8e93e68414447518d1291ec4cc848fb404453f4b230ab5414425': 0x4f9a8,
    # MU1989
    'b30a3180126b618a23ee2069d681b5f1b957ca1d95824ef7ec63d39c7f89795a': 0x4f9a8,
    '8804a66fb365e6a8fbc8672cc3b99905f6d5edfb6260d3f98b2085746d385ff8': 0x4f9a8,
}


def digest(path):
    with open(path, 'rb') as source:
        return hashlib.sha256(source.read()).hexdigest()


def property_value(name):
    output = subprocess.check_output(['systemctl', 'show', '-p', name, UNIT]).strip()
    key, _, value = output.partition(b'=')
    if key != name.encode('ascii'):
        raise RuntimeError('missing service property ' + name)
    return value


def protect():
    # A hook can outlive its controller. Like CarPlay, keep this boot-only
    # protection while attached. Never modify StartLimitAction or restart the unit.
    if property_value('FailureAction') == b'none':
        return False
    folder = os.path.dirname(OVERRIDE)
    if not os.path.isdir(folder):
        os.mkdir(folder, 0o755)
    fd = os.open(OVERRIDE, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o644)
    with os.fdopen(fd, 'w') as f:
        f.write('[Service]\nFailureAction=none\n')
    return True


def attach():
    pid = int(property_value('MainPID'))
    exe = '/proc/%d/exe' % pid
    if (pid <= 1 or property_value('ActiveState') != b'active' or
            not os.path.samefile(exe, APP) or digest('/lib/systemd/system/' + UNIT) != UNIT_SHA):
        raise ValueError('not the running factory SimpleNav')
    offset = READ_SLOT.get(digest(exe))
    base = loader.base(pid, APP)
    if not offset or not base:
        raise ValueError('unknown SimpleNav build')
    slot = base + offset
    loader.PACKAGE = os.path.join(os.path.dirname(__file__), 'cluster-overlays.so')
    loader.RECEIVER = RUN + '.so'
    symbol = loader.elf_dynsym(loader.PACKAGE).get('overlay_read')
    if not symbol or not loader.base(pid, '/lib64/libdl.so.2'):
        raise ValueError('missing filter or loader')
    with open('/proc/%d/mem' % pid, 'r+b', 0) as mem:
        old = loader.read_at(mem, slot, 8)
        resident = loader.base(pid, loader.RECEIVER) if os.path.exists(loader.RECEIVER) else None
        if resident:
            if (digest(loader.RECEIVER) != digest(loader.PACKAGE) or
                    old != struct.pack('<Q', resident + symbol) or property_value('FailureAction') != b'none'):
                raise ValueError('inconsistent resident filter')
            return pid
        for lib in ('/lib64/libpthread.so.0', '/lib64/libc.so.6'):
            start = loader.base(pid, lib)
            if start and old == struct.pack('<Q', start + loader.elf_dynsym(lib)['read']):
                break
        else:
            raise ValueError('foreign or unresolved SimpleNav read binding')
        loader.stage_receiver()
        created = protect()
        try:
            if created:
                subprocess.check_call(['systemctl', 'daemon-reload'])
            if property_value('FailureAction') != b'none' or int(property_value('MainPID')) != pid:
                raise RuntimeError('unsafe service state')
            loader.trace(pid, loader.ATTACH)
            try:
                if loader.stopped(pid) != signal.SIGSTOP or not os.path.samefile(exe, APP):
                    raise RuntimeError('unexpected attach stop')
                loader.load_receiver(pid, mem)
            finally:
                loader.trace(pid, loader.DETACH)
            mapped = loader.base(pid, loader.RECEIVER)
            if not mapped:
                raise RuntimeError('filter not mapped')
            loader.switch(mem, [(slot, old, struct.pack('<Q', mapped + symbol))])
        except Exception:
            if created:
                os.unlink(OVERRIDE)
                subprocess.check_call(['systemctl', 'daemon-reload'])
            raise
    return pid


def mirror():
    # SimpleNav cannot traverse hmi::app. Publish only the positive enable bit;
    # absence (including loss of the companion's RuntimeDirectory) passes through.
    enabled = RUN + '/enabled'
    try:
        os.lstat(SETTINGS + '/cluster-overlays.disabled')
    except OSError as error:
        if error.errno != errno.ENOENT or not os.path.isdir(SETTINGS):
            raise
        os.close(os.open(enabled, os.O_CREAT | os.O_WRONLY | os.O_NOFOLLOW, 0o644))
    else:
        try:
            os.unlink(enabled)
        except OSError as error:
            if error.errno != errno.ENOENT:
                raise


def main():
    # Watch before sampling so changes during attachment are not lost.
    fd = loader.libc.inotify_init()
    # CREATE, DELETE, MOVED_FROM/TO, DELETE_SELF, MOVE_SELF, ONLYDIR, DONT_FOLLOW.
    if fd < 0 or loader.libc.inotify_add_watch(fd, SETTINGS.encode('ascii'), 0x03000fc0) < 0:
        raise OSError(os.strerror(ctypes.get_errno()))
    # Defer a stop until the target is detached, but never lose that stop.
    stopping = []
    previous = signal.signal(signal.SIGTERM, lambda *_: stopping.append(True))
    try:
        pid = attach()
    finally:
        signal.signal(signal.SIGTERM, previous)
    if stopping:
        return
    mirror()
    with open(RUN + '/ready', 'w') as f:
        f.write('%d\n' % pid)
    while True:
        events = os.read(fd, 4096)
        pos = 0
        while pos < len(events):
            _, mask, _, length = struct.unpack_from('iIII', events, pos)
            if mask & 0x8c00:  # watch removed or settings directory moved/deleted
                raise RuntimeError('settings directory lost')
            pos += 16 + length
        mirror()


if __name__ == '__main__':
    try:
        main()
    except (IOError, OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit('Cluster overlays: %s' % error)
