#!/usr/bin/env python
"""Enable only the stock LG CarPlay display interfaces for this boot.

Derived from the MU1940 AltScreen loader. No receiver executable is replaced,
no addresses are scanned, and an unknown or already redirected slot aborts
activation. An installed receiver stays resident but inert without /display.
"""
from __future__ import print_function

import ctypes
import hashlib
import os
import signal
import struct
import subprocess
import sys
import time

APP = '/lge/app_rw'
RECEIVER = os.path.join(os.path.dirname(os.path.realpath(__file__)), 'carplay-receiver.so')
OVERRIDE = '/run/systemd/system/carplay.service.d/80-hmiplus-carplay.conf'
STOCK = (
    ('smartlink/carplay/carplay.sh',
     'aca72269589a14c38ceef28bd8d1a316964b7baf3490365ea2b85ea2528c7325',
     'aca72269589a14c38ceef28bd8d1a316964b7baf3490365ea2b85ea2528c7325'),
    ('smartlink/carplay/carplay',
     '796a7f7e4461010c2ff347838686af11c78132d24707d92515d321e1c9e5e37c',
     '415911e408de71d388e7fac65d7cb409cff991de574c2bbf8d9be89aaa2e4181'),
    ('lib64/libAirPlay.so',
     '809588fd64dfba8007e67e0f4cc03cc4b47e8872f98579aa198faacc6bfa9b7c',
     '5904c942de1164f82d679b2353a3cd0f2e2e12d5fd408287a25a17233ac4dadc'),
    ('lib64/libCarPlayAppFramework.so',
     'f657a16d0f42c0f80f3bb184a46746542181c22485f31f1de29bd8f32bb7494a',
     '003a838881fce2c8fe29a4c0bf08f28131b61c4889fd744512c6a3db9367e87d'),
)
# Both pinned builds use the same three named R_AARCH64_JUMP_SLOTs.
# Name, holding object's index in STOCK, relocation, libAirPlay function.
DISPLAY = (
    ('AirPlayInfoArrayAddScreenDisplay', 3, 0x49cd0, 0x1f670),
    ('AirPlayReceiverSessionSetup', 2, 0x3e440, 0x1a418),
    ('AirPlayCopyServerInfo', 2, 0x3ec40, 0xe20c),
)


def firmware(root):
    hashes = []
    for name, _, _ in STOCK:
        h = hashlib.sha256()
        with open(os.path.join(root, name), 'rb') as f:
            for chunk in iter(lambda: f.read(131072), b''):
                h.update(chunk)
        hashes.append(h.hexdigest())
    for column, version in ((1, '1940'), (2, '1988')):
        if hashes == [entry[column] for entry in STOCK]:
            return version
    raise ValueError('unsupported CarPlay firmware')


def elf_dynsym(path):
    f = open(path, "rb").read()
    e_shoff     = struct.unpack_from("<Q", f, 0x28)[0]
    e_shentsize = struct.unpack_from("<H", f, 0x3a)[0]
    e_shnum     = struct.unpack_from("<H", f, 0x3c)[0]
    e_shstrndx  = struct.unpack_from("<H", f, 0x3e)[0]
    sh = [struct.unpack_from("<IIQQQQIIQQ", f, e_shoff + i * e_shentsize)
          for i in range(e_shnum)]
    def sname(i):
        o = sh[e_shstrndx][4] + sh[i][0]
        return f[o:f.index(b"\0", o)].decode("latin1")
    syms = {}
    for i, s in enumerate(sh):
        if sname(i) != ".dynsym":
            continue
        symoff, symsize, link = s[4], s[5], s[6]
        stroff = sh[link][4]
        for k in range(symsize // 24):
            o = symoff + k * 24
            nameoff, info, other, shndx, val, size = struct.unpack_from("<IBBHQQ", f, o)
            if nameoff:
                n = f[stroff + nameoff:f.index(b"\0", stroff + nameoff)].decode("latin1")
                syms[n] = val
    return syms


def protect_service():
    # systemd applies this to a running service at daemon-reload. Keep it
    # for this boot: the library outlives the cluster supervisor. Neither
    # BindsTo helper is modified and the factory service is never restarted.
    unit = 'carplay.service'
    query = ['systemctl', 'show', '-p', 'FailureAction', unit]
    if subprocess.check_output(query).strip() == b'FailureAction=none':
        return
    directory = os.path.dirname(OVERRIDE)
    if not os.path.isdir(directory):
        os.mkdir(directory, 0o755)
    with open(OVERRIDE + '.tmp', 'w') as f:
        f.write('[Service]\nFailureAction=none\n')
    os.rename(OVERRIDE + '.tmp', OVERRIDE)
    subprocess.check_call(['systemctl', 'daemon-reload'])
    if subprocess.check_output(query).strip() != b'FailureAction=none':
        raise RuntimeError('carplay.service reboot policy still active')


def base(pid, path):
    st = os.stat(path)
    with open('/proc/%d/maps' % pid) as f:
        for line in f:
            row = line.split()
            if len(row) == 6 and int(row[2], 16) == 0 and int(row[4]) == st.st_ino:
                major, minor = (int(n, 16) for n in row[3].split(':'))
                if os.makedev(major, minor) == st.st_dev:
                    return int(row[0].split('-')[0], 16)
    return None


libc = ctypes.CDLL('libc.so.6', use_errno=True)
libc.ptrace.restype = ctypes.c_long
libc.ptrace.argtypes = [ctypes.c_ulong, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_void_p]
ATTACH, DETACH, CONT = 16, 17, 7
GETREGSET, SETREGSET = 0x4204, 0x4205


def trace(pid, op, addr=0, data=0):
    if libc.ptrace(op, pid, addr, data) == -1:
        raise OSError(os.strerror(ctypes.get_errno()))


def registers(pid, bank, size, data=None):
    buf = ctypes.create_string_buffer(size)
    if data is not None:
        buf.raw = data
    vec = (ctypes.c_ulong * 2)(ctypes.addressof(buf), size)
    trace(pid, GETREGSET if data is None else SETREGSET, bank, ctypes.addressof(vec))
    if vec[1] != size:
        raise RuntimeError('unexpected register layout')
    return buf.raw


def stopped(pid):
    until = time.time() + 3
    while time.time() < until:
        child, status = os.waitpid(pid, os.WNOHANG | 0x40000000)
        if child:
            if os.WIFSTOPPED(status):
                return os.WSTOPSIG(status)
            raise RuntimeError('carplay exited')
        time.sleep(.005)
    raise RuntimeError('carplay did not stop')


def read_at(mem, offset, size):
    mem.seek(offset)
    data = mem.read(size)
    if len(data) != size:
        raise IOError('short process read')
    return data


def write_at(mem, offset, data):
    mem.seek(offset)
    mem.write(data)
    if read_at(mem, offset, len(data)) != data:
        raise IOError('process write verification failed')


def load_receiver(pid, mem):
    # Only the service main thread is stopped: other threads can release the
    # loader lock. Use the unit's libdl, not the loader's own ASLR addresses.
    dl = '/lib64/libdl.so.2'
    address = base(pid, dl) + elf_dynsym(dl)['dlopen']
    saved = registers(pid, 1, 272)
    fp = registers(pid, 2, 528)
    regs = list(struct.unpack('<34Q', saved))
    with open('/proc/%d/maps' % pid) as maps:
        low = next(int(line.split('-')[0], 16) for line in maps if line.rstrip().endswith('[stack]'))
    path = RECEIVER.encode('ascii') + b'\0'
    scratch = low + 512
    if scratch + len(path) > regs[31] - 32768:
        raise RuntimeError('insufficient main stack')
    original = read_at(mem, scratch, len(path))
    try:
        write_at(mem, scratch, path)
        # dlopen(path, RTLD_NOW | RTLD_LOCAL), stop at the null return PC.
        regs[0], regs[1], regs[30], regs[32] = scratch, 2, 0, address
        registers(pid, 1, 272, struct.pack('<34Q', *regs))
        trace(pid, CONT)
        try:
            sig = stopped(pid)
        except RuntimeError:
            os.kill(pid, signal.SIGSTOP)
            stopped(pid)
            raise
        result = struct.unpack('<34Q', registers(pid, 1, 272))
        if sig != signal.SIGSEGV or result[32] or not result[0]:
            raise RuntimeError('receiver load failed')
    finally:
        try:
            registers(pid, 1, 272, saved)
            registers(pid, 2, 528, fp)
        finally:
            write_at(mem, scratch, original)


def switch(mem, slots):
    for addr, old, new in slots:
        if read_at(mem, addr, 8) != old:
            raise ValueError('foreign display handler')
    changed = []
    try:
        for addr, old, new in slots:
            changed.append((addr, old))
            write_at(mem, addr, new)
    except Exception:
        for addr, old in reversed(changed):
            write_at(mem, addr, old)
        raise


def activate():
    output = subprocess.check_output(['systemctl', 'show', '-p', 'MainPID', 'carplay.service'])
    key, _, raw = output.strip().partition(b'=')
    if key != b'MainPID' or not raw.isdigit() or int(raw) <= 1:
        raise RuntimeError('waiting for carplay.service')
    pid = int(raw)
    if not os.path.samefile('/proc/%d/exe' % pid, os.path.join(APP, STOCK[1][0])):
        raise ValueError('factory CarPlay process unavailable')
    firmware(APP)
    libs = {i: base(pid, os.path.join(APP, STOCK[i][0])) for i in (2, 3)}
    symbols = elf_dynsym(RECEIVER)
    if not all(libs.values()) or not all(symbols.get(item[0]) for item in DISPLAY):
        raise ValueError('missing display interfaces')
    # Never gate on a partially installed receiver. Leave all slots original
    # if another in-memory implementation or an unresolved PLT is present.
    word = lambda x: struct.pack('<Q', x)
    with open('/proc/%d/mem' % pid, 'r+b', 0) as mem:
        resident = base(pid, RECEIVER)
        if not resident:
            for _, index, off, real in DISPLAY:
                if read_at(mem, libs[index] + off, 8) != word(libs[2] + real):
                    raise ValueError('non-stock display binding')
            protect_service()
            trace(pid, ATTACH)
            try:
                if stopped(pid) != signal.SIGSTOP:
                    raise RuntimeError('unexpected stop')
                load_receiver(pid, mem)
            finally:
                trace(pid, DETACH)
        start = base(pid, RECEIVER)
        if not start:
            raise RuntimeError('receiver not mapped')
        if resident:
            protect_service()
        slots = [(libs[i] + off, word(libs[2] + real), word(start + symbols[name]))
                 for name, i, off, real in DISPLAY]
        if not all(read_at(mem, addr, 8) == new for addr, _, new in slots):
            switch(mem, slots)
    return pid


if __name__ == '__main__':
    try:
        if sys.argv[1:] == ['--check']:
            print('CarPlay firmware MU' + firmware(APP))
        elif not sys.argv[1:]:
            signal.signal(signal.SIGTERM, signal.SIG_IGN)
            print(activate())
        else:
            sys.exit(2)
    except (IOError, OSError, RuntimeError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit('CarPlay: %s' % error)
