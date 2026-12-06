#!/usr/bin/env python3
"""Offline test of the in-menu update path: OLD installed -> menu preview + install NEW -> rollback.

Uses the same simulated H42.325.89 unit as test_install.py. The menu buttons map
to the worker actions 'preview' ("Check USB update") and 'install' with
require_preview=True ("Install / update from USB"); no USB path is supplied, so
the installer must discover the stick itself.

Usage: test_upgrade.py OLD_PACKAGE NEW_PACKAGE HMIPROBE_OUT NAVPROBE_OUT WORK_DIR
"""
import importlib.util
import json
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_install as t


def load_engine(usb):
    spec = importlib.util.spec_from_file_location('engine_' + str(abs(hash(usb))), os.path.join(usb, 'installer/engine.py'))
    engine = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(engine)
    return engine


def main():
    old, new, hp, nav, work = sys.argv[1:6]
    root, usb = t.build_root(work, old, hp, nav)
    engine = load_engine(usb)
    runner = t.Runner(root)
    runner.stop = engine.Stop
    originals = dict((p, t.digest(os.path.join(root, p.lstrip('/')))) for p in (engine.ENTRY, engine.HOOK, engine.AUDIO))
    home = os.path.join(root, 'vw/hmiplus')
    current = lambda: os.path.join(home, 'releases', open(os.path.join(home, 'current')).read().strip())

    print('== install OLD from software-update entry')
    record = engine.Device(root, runner).run('install', usb)
    t.check(record['state'] == 'complete', 'OLD installed: ' + record['message'])
    old_release = current()
    engine.Device(root, runner).boot_select()

    print('== swap USB stick to NEW package')
    stick = os.path.dirname(usb)
    shutil.rmtree(stick)
    shutil.copytree(new, stick)
    new_engine = load_engine(usb)
    runner.stop = engine.Stop

    print('== reboot, then menu: Check USB update -> Install')
    shutil.rmtree(os.path.join(root, 'run'), ignore_errors=True)
    device = engine.Device(root, runner)  # installed engine handles menu requests
    device.boot_select()
    record = device.run('preview')
    t.check(record['state'] == 'ready', 'preview ready: ' + record['message'])
    # The preview record lives in /run (tmpfs): it survives between button
    # presses but not a reboot. Install without a current preview must fail.
    preview = os.path.join(root, 'run/hmiplus/preview.json')
    saved = open(preview).read()
    os.unlink(preview)
    try:
        engine.Device(root, runner).run('install', require_preview=True)
        t.check(False, 'install refused without preview (after reboot)')
    except (engine.Stop, IOError, OSError) as error:
        t.check(True, 'install refused without preview: ' + str(error)[:60])
    with open(preview, 'w') as stream:
        stream.write(saved)
    record = engine.Device(root, runner).run('install', require_preview=True)
    t.check(record['state'] == 'complete', 'NEW installed from menu: ' + record['message'])
    new_release = current()
    meta = json.load(open(os.path.join(new_release, 'installed.json')))
    t.check(meta['release'] == json.load(open(os.path.join(new, 'HMI+/package.json')))['release'], 'current release is NEW')
    t.check(not meta['compatibility']['native_enabled'], 'NEW: cluster part disabled (native_enabled false)')
    t.check(not os.path.exists(os.path.join(new_release, 'cluster/COMPATIBLE')), 'NEW: no cluster COMPATIBLE marker (boot-register skips)')
    t.check(open(os.path.join(home, 'previous')).read().strip() == os.path.basename(old_release), 'previous points to OLD')
    t.check(sorted(meta['module_ids']) == sorted(json.load(open(os.path.join(new, 'HMI+/package.json')))['module_ids']), 'NEW module set: ' + ','.join(meta['module_ids']))
    t.check(meta['audio_enabled'], 'NEW keeps audio patch')

    print('== rollback from menu')
    record = engine.Device(root, runner).run('rollback')
    t.check(record['state'] == 'complete', 'rollback: ' + record['message'])
    t.check(current() == old_release, 'current is OLD again')

    print('== update again, then full uninstall')
    engine.Device(root, runner).run('preview')
    record = engine.Device(root, runner).run('install', require_preview=True)
    t.check(record['state'] == 'complete', 'NEW reinstalled: ' + record['message'])
    record = engine.Device(root, runner).run('uninstall')
    t.put(root, '/proc/sys/kernel/random/boot_id', data='boot-2\n')
    shutil.rmtree(os.path.join(root, 'run'), ignore_errors=True)
    record = engine.Device(root, runner).run('uninstall')
    t.check('Uninstall complete' in record['message'], 'uninstall complete')
    for path, value in originals.items():
        t.check(t.digest(os.path.join(root, path.lstrip('/'))) == value, 'final byte-identical: ' + path)


if __name__ == '__main__':
    main()
    print('\nRESULT:', 'ALL PASSED' if not t.failures else '%d FAILED' % len(t.failures))
    sys.exit(1 if t.failures else 0)
