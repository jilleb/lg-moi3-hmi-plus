#!/usr/bin/env python3
"""Offline lifecycle test of an HMI+ USB package against a simulated H42.325.89 unit.

The fake root is assembled from files copied off the real unit by the read-only
probes. The real installer (engine.py from the package) runs through its
documented test seam Device(root, runner). The runner executes real tools where
they exist on macOS (sh -n, xmllint, java) and simulates unit-only tools
(chsmack, mount, sync, systemctl, ksend).

Usage: test_install.py PACKAGE_DIR HMIPROBE_OUT NAVPROBE_OUT WORK_DIR [--expect-reject]
"""
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys

REF_MAIN = 'af2412ae4674fef3f69868a3a5b0ace6cfe5008a3583d57c0ec02a951afe85db'
failures = []


def check(condition, message):
    print(('  PASS ' if condition else '  FAIL ') + message)
    if not condition:
        failures.append(message)


def digest(path):
    with open(path, 'rb') as stream:
        return hashlib.sha256(stream.read()).hexdigest()


def put(root, path, source=None, data=None):
    target = os.path.join(root, path.lstrip('/'))
    os.makedirs(os.path.dirname(target), exist_ok=True)
    if source:
        shutil.copyfile(source, target)
    else:
        with open(target, 'w') as stream:
            stream.write(data)
    return target


def build_root(work, package, hp, nav):
    root = os.path.join(work, 'root')
    if os.path.exists(root):
        shutil.rmtree(root)
    f = lambda name: os.path.join(hp, 'files', name)
    put(root, '/proc/mounts', data='/dev/mmcblk0p55 /vw ext4 ro,lazytime,noatime 0 0\n/dev/mmcblk0p20 /data ext4 rw 0 0\n')
    put(root, '/proc/sys/kernel/random/boot_id', data='boot-1\n')
    for jar in os.listdir(os.path.join(hp, 'jar')):
        if jar != 'viewhandler.jar':
            put(root, '/vw/hmi/jar/' + jar, os.path.join(hp, 'jar', jar))
    put(root, '/vw/hmi/Resources/skin2/viewhandler.jar', os.path.join(hp, 'jar', 'viewhandler.jar'))
    put(root, '/vw/hmi/runHMI.sh', f('vw_hmi_runHMI.sh'))
    put(root, '/vw/hmiroot.sh', f('vw_hmiroot.sh'))
    put(root, '/lib/systemd/system/vw-hmi.service', f('lib_systemd_system_vw-hmi.service'))
    put(root, '/lge/app_ro/audiomgnt/audiotable/MIB3_Audiotable_MQB37w.xml', f('lge_app_ro_audiomgnt_audiotable_MIB3_Audiotable_MQB37w.xml'))
    put(root, '/lge/app_ro/audiomgnt/audiotable/MIB3_Audiotable17.xsd', f('lge_app_ro_audiomgnt_audiotable_MIB3_Audiotable17.xsd'))
    put(root, '/data/lge/audiomgnt/audiotable/MIB3_Audiotable_MQB37w.xml', f('data_lge_audiomgnt_audiotable_MIB3_Audiotable_MQB37w.xml'))
    put(root, '/lge/app_rw/smartlink/androidauto/androidauto', os.path.join(nav, 'aa', 'androidauto'))
    put(root, '/lge/app_rw/lib64/libreceiver-lib.so', os.path.join(nav, 'aa', 'lib64', 'libreceiver-lib.so'))
    put(root, '/vw/ESD/sample.esd', data='esd\n')
    os.makedirs(os.path.join(root, 'etc/gem'), exist_ok=True)
    os.symlink('../../vw/ESD', os.path.join(root, 'etc/gem/esd'))
    os.makedirs(os.path.join(root, 'lge/app_ro/bin'), exist_ok=True)
    usb = os.path.join(root, 'tmp/USB/PORT2/PART1')
    shutil.copytree(package, usb)
    return root, os.path.join(usb, 'HMI+')


class Runner(object):
    def __init__(self, root):
        self.root = root
        self.log = []

    def __call__(self, args, timeout=60):
        self.log.append(args)
        name = os.path.basename(args[0])
        if args[0] == 'sh' and args[1] == '-n':
            subprocess.run(['sh', '-n', args[2]], check=True)
            return ''
        if args[0] == 'sh' and args[1] == '-c' and args[2].startswith('command -v'):
            return '/usr/bin/' + args[2].split()[-1]
        if args[0] == 'sh' and 'remount,rw' in args[2]:
            mounts = os.path.join(self.root, 'proc/mounts')
            with open(mounts) as stream:
                value = stream.read()
            with open(mounts, 'w') as stream:
                stream.write(value.replace('/vw ext4 ro,', '/vw ext4 rw,'))
            return ''
        if name in ('chsmack', 'sync', 'systemctl'):
            return ''
        if name == 'xmllint':
            result = subprocess.run(args, capture_output=True, text=True)
            if result.returncode:
                raise self.stop('xmllint: ' + result.stderr)
            return result.stdout
        if name == 'ksend':
            return ''
        if name == 'validate.sh':
            return self.validate(args[0])
        raise self.stop('Unexpected command in test: %r' % (args,))

    def validate(self, script):
        stage = os.path.dirname(os.path.dirname(script))
        with open(script) as stream:
            text = stream.read()
        main = re.search(r'--discover \S+ "\$session" (\S+)', text).group(1)
        target = re.search(r'experimentalTargetSha256=(\w+)', text).group(1)
        reference = re.search(r'referenceTargetSha256=(\w+)', text).group(1)
        jars = sorted(os.path.join(self.root, 'vw/hmi/jar', j) for j in os.listdir(os.path.join(self.root, 'vw/hmi/jar')))
        session = os.path.join(stage, 'validation')
        os.makedirs(session, exist_ok=True)
        flags = ['-Dmoi3.oncar.experimentalTargetSha256=' + target, '-Dmoi3.oncar.referenceTargetSha256=' + reference,
                 '-Xmx256m', '-Xshare:off']
        loader = os.path.join(stage, 'hmi/loader.jar')
        discover = subprocess.run(['java'] + flags + ['-Xbootclasspath/a:' + loader + ':' + ':'.join(jars), 'moi3.oncar.OnCarMain',
                                  '--discover', os.path.join(stage, 'hmi/modules'), session,
                                  os.path.join(self.root, main.lstrip('/'))], capture_output=True, text=True)
        out = discover.stdout + discover.stderr
        report = os.path.join(session, 'discovery-report.txt')
        if discover.returncode or 'REJECTED ' in open(report).read():
            return out
        with open(os.path.join(session, 'classpath')) as stream:
            classpath = stream.read().strip()
        with open(os.path.join(session, 'config.sha256')) as stream:
            config = stream.read().strip()
        test = subprocess.run(['java'] + flags + ['-Xverify:all', '-Dmoi3.oncar.modules=' + os.path.join(session, 'modules.properties'),
                              '-Dmoi3.oncar.modulesSha256=' + config,
                              '-Xbootclasspath/a:' + loader + ':' + classpath + ':' + ':'.join(jars), 'moi3.oncar.OnCarMain', '--self-test'],
                             capture_output=True, text=True)
        out += test.stdout + test.stderr
        return out + ('[HMI+ VALIDATED]\n' if test.returncode == 0 else '')


def snapshot(root):
    state = {}
    for base, dirs, names in os.walk(root):
        rel = os.path.relpath(base, root)
        if rel.startswith(('tmp', 'run', 'proc')):
            continue
        for name in names:
            path = os.path.join(base, name)
            if not os.path.islink(path):
                state[os.path.join(rel, name)] = digest(path)
    return state


def main():
    package, hp, nav, work = sys.argv[1:5]
    expect_reject = '--expect-reject' in sys.argv
    root, usb = build_root(work, package, hp, nav)
    spec = importlib.util.spec_from_file_location('engine', os.path.join(usb, 'installer/engine.py'))
    engine = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(engine)
    runner = Runner(root)
    runner.stop = engine.Stop
    device = lambda: engine.Device(root, runner)
    originals = dict((p, digest(os.path.join(root, p.lstrip('/')))) for p in (engine.ENTRY, engine.HOOK, engine.AUDIO))

    if expect_reject:
        print('== upstream package must be refused without changing the unit')
        before = snapshot(root)
        try:
            device().run('install', usb)
            check(False, 'install refused')
        except engine.Stop as error:
            check('requires verified H42.325.153' in str(error), 'refused: ' + str(error))
        check(snapshot(root) == before, 'no file outside /run, /tmp changed')
        return

    print('== install')
    record = device().run('install', usb)
    print('  installer said:', record['message'])
    check(record['state'] == 'complete', 'install completed')
    check(record.get('support') == 'experimental' and record.get('firmware') == 'H42.325.89', 'experimental mode on H42.325.89')
    package_json = json.load(open(os.path.join(usb, 'package.json')))
    unit_app = digest(os.path.join(root, 'lge/app_rw/smartlink/androidauto/androidauto'))
    cluster_expected = package_json['stock']['/lge/app_rw/smartlink/androidauto/androidauto'] == unit_app
    print('  (package expects cluster part %s)' % ('enabled' if cluster_expected else 'disabled'))
    check(record.get('cluster') == ('enabled' if cluster_expected else 'skipped: native binaries differ'), 'cluster state as built: ' + str(record.get('cluster')))
    home = os.path.join(root, 'vw/hmiplus')
    current = os.path.join(home, 'releases', open(os.path.join(home, 'current')).read().strip())
    installed = json.load(open(os.path.join(current, 'installed.json')))
    check(sorted(installed['module_ids']) == sorted(package_json['module_ids']), 'module set: ' + ','.join(installed['module_ids']))
    check(installed['audio_enabled'], 'audio patch applied')
    launcher = open(os.path.join(current, 'hmi/runHMI.modules.sh')).read()
    check('/vw/hmi/jar/MIBHMI-STD-H42.325.89-bin.jar' in launcher and 'H42.325.153' not in launcher, 'launcher targets the .89 HMI JAR')
    check('_moi3_guarded' in launcher and current in launcher, 'boot guard present and paths final')
    check('-Dmoi3.oncar.experimentalTargetSha256=' in launcher, 'experimental target flags present')
    check(os.path.isfile(os.path.join(current, 'cluster/COMPATIBLE')) == cluster_expected, 'cluster COMPATIBLE marker matches build')
    subprocess.run(['sh', '-n', os.path.join(current, 'hmi/runHMI.modules.sh')], check=True)
    hook = open(os.path.join(root, 'vw/hmiroot.sh')).read()
    check(hook.count(engine.BEGIN) == 1 and hook.count(engine.END) == 1, 'hmiroot.sh has one HMI+ block')
    check(digest(os.path.join(root, 'vw/hmi/runHMI.sh')) == digest(os.path.join(home, 'wrapper.sh')), 'runHMI.sh replaced by wrapper')
    check(digest(os.path.join(home, 'stock/runHMI.sh')) == originals[engine.ENTRY], 'stock runHMI.sh backed up')
    check(digest(os.path.join(root, engine.AUDIO.lstrip('/'))) != originals[engine.AUDIO], 'audio table patched')
    check(any(a[0].endswith('ksend') for a in runner.log), 'developer flag step attempted (simulated: pending)')

    print('== boot select')
    device().boot_select()
    check(open(os.path.join(root, 'run/hmiplus/release')).read().strip() == current, 'boot selects installed release')

    print('== reinstall same package')
    record = device().run('install', usb)
    check('up to date' in record['message'], 'idempotent: ' + record['message'])

    print('== restore stock')
    shutil.rmtree(os.path.join(root, 'run'))
    record = device().run('restore-stock', usb)
    check(record['state'] == 'complete', 'restore-stock completed')
    for path, value in originals.items():
        check(digest(os.path.join(root, path.lstrip('/'))) == value, 'restored byte-identical: ' + path)

    print('== install again after restore')
    record = device().run('install', usb)
    check(record['state'] == 'complete', 'reinstall completed')

    print('== uninstall (two phases)')
    put(root, '/data/hmiplus-bootguard', data='1\n')
    record = device().run('uninstall', usb)
    check('Reboot fully' in record['message'], 'phase 1 asks for reboot')
    for path, value in originals.items():
        check(digest(os.path.join(root, path.lstrip('/'))) == value, 'stock after phase 1: ' + path)
    put(root, '/proc/sys/kernel/random/boot_id', data='boot-2\n')
    shutil.rmtree(os.path.join(root, 'run'), ignore_errors=True)
    record = device().run('uninstall', usb)
    check('Uninstall complete' in record['message'], 'phase 2 complete')
    for path in ('vw/hmiplus', 'vw/moi3-aa-cluster', 'vw/moi3-hmi-trial', 'data/hmiplus-bootguard', 'vw/hmiplus-uninstall.json'):
        check(not os.path.exists(os.path.join(root, path)), 'removed: /' + path)
    for path, value in originals.items():
        check(digest(os.path.join(root, path.lstrip('/'))) == value, 'final byte-identical: ' + path)


if __name__ == '__main__':
    main()
    print('\nRESULT:', 'ALL PASSED' if not failures else '%d FAILED' % len(failures))
    sys.exit(1 if failures else 0)
