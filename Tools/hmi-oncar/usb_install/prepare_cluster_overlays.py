"""Build a development overlay package without changing either sealed release recipe."""
import argparse
from copy import copy
from io import BytesIO
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from build_v1_31 import CONFIG, HMI_MANIFEST, MANIFEST, PACKAGE, RUNTIME, TOOLS, verify_archive
from prepare_mu1940 import PERFORMANCE, replace_once
from prepare_smartlink_update import BASE_SHA, CLUSTER, json_bytes, sha

sys.path.insert(0, str(TOOLS / 'hmi-oncar'))
from i18n_tools import translations
from module_tools import add, validate_release

OVERLAYS = TOOLS / 'moi3-cluster-overlays'
HMI = 'HMI+/system/hmi/'


def runtime(archive, work, main):
    for name in archive.namelist():
        if name.startswith(HMI):
            archive.extract(name, work)
    hmi = work / HMI
    validate_release(hmi)
    source = PERFORMANCE / 'src/moi3/performance'
    classes = work / 'classes'
    classes.mkdir()
    cp = os.pathsep.join(map(str, (hmi / 'modules/*', hmi / 'loader.jar', main)))
    subprocess.run(['javac', '--release', '8', '-encoding', 'UTF-8', '-proc:none', '-cp', cp, '-d', classes,
                    source / 'ClusterMapSettings.java', source / 'TileSettingsPanel.java'], check=True)
    replacements = translations(PERFORMANCE, 'tile-runtime')
    replacements.update((p.relative_to(classes).as_posix(), p.read_bytes()) for p in classes.rglob('*.class'))
    result = BytesIO()
    with ZipFile(work / RUNTIME) as old, ZipFile(result, 'w') as new:
        for item in old.infolist():
            data = replacements.pop(item.filename, None)
            new.writestr(copy(item), old.read(item) if data is None else data)
        for name, data in sorted(replacements.items()):
            add(new, name, data)
    return result.getvalue()


def assemble(archive, work, main, library):
    binary = library.read_bytes()
    if (binary[:6] != b'\x7fELF\x02\x01' or binary[16:20] != b'\x03\x00\xb7\x00' or
            set(re.findall(rb'GLIBC_[0-9.]+', binary)) != {b'GLIBC_2.17'}):
        raise ValueError('Expected an AArch64 shared library built for the factory glibc ABI')
    boot = CLUSTER + 'boot-register.sh'
    anchor = '/bin/sh "$cluster/smartlink-fixes/boot.sh" register'
    register = '/bin/sh "$cluster/register-overlays.sh" || echo "Cluster overlays registration skipped"'
    changes = {
        CLUSTER + 'cluster-overlays.so': binary,
        CLUSTER + 'register-overlays.sh': (OVERLAYS / 'register.sh').read_bytes(),
        CLUSTER + 'activate_overlays.py': (OVERLAYS / 'activate_overlays.py').read_bytes(),
        boot: replace_once(archive.read(boot).decode(), anchor, register + '\n' + anchor).encode(),
    }
    checksum = CLUSTER + 'SHA256SUMS'
    inventory = {name: digest for digest, name in
                 (line.split() for line in archive.read(checksum).decode().splitlines())}
    inventory.update((name[len(CLUSTER):], sha(data)) for name, data in changes.items())
    changes[checksum] = ''.join(f'{digest}  {name}\n' for name, digest in sorted(inventory.items())).encode()

    package = json.loads(archive.read(PACKAGE))
    manifest = json.loads(archive.read(HMI_MANIFEST))
    module = next(m for m in manifest['modules'] if m['id'] == 'tile-runtime')
    changes[RUNTIME] = runtime(archive, work, main)
    digest = sha(changes[RUNTIME])
    changes[CONFIG] = replace_once(archive.read(CONFIG).decode(), 'tile-runtime.sha256=' + module['sha256'],
                                    'tile-runtime.sha256=' + digest).encode()
    module['sha256'] = digest
    identity = sha(changes[RUNTIME] + changes[checksum])
    package.update(base=package['release'], release='cluster-overlays-' + identity[:12], sequence=package['sequence'] + 1)
    manifest.update(release=package['release'], config_sha256=sha(changes[CONFIG]))
    changes[HMI_MANIFEST] = json_bytes(manifest)
    for member in (RUNTIME, CONFIG, HMI_MANIFEST):
        (work / member).write_bytes(changes[member])
    validate_release(work / HMI)
    package['files'].update((name[len('HMI+/'):], sha(data)) for name, data in changes.items())
    changes[PACKAGE] = json_bytes(package)
    return changes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True, help='Sealed v1.3 beta or v1.31 USB ZIP')
    parser.add_argument('--main', type=Path, required=True, help='Stock MIBHMI-STD main JAR')
    parser.add_argument('--library', type=Path, required=True, help='ARM64 cluster-overlays.so')
    parser.add_argument('--out', type=Path, required=True, help='New development ZIP path')
    args = parser.parse_args()
    if args.out.exists():
        parser.error('Choose a new output filename')
    if sha(args.base.read_bytes()) != BASE_SHA:
        verify_archive(args.base, json.loads(MANIFEST.read_text()))
    with TemporaryDirectory(dir=args.out.parent) as directory, ZipFile(args.base) as base:
        work = Path(directory)
        changes = assemble(base, work, args.main, args.library)
        candidate = work / 'candidate.zip'
        with ZipFile(candidate, 'w') as result:
            for item in base.infolist():
                name = item.filename
                result.writestr(copy(item), changes[name] if name in changes else base.read(item))
            for name in sorted(changes.keys() - set(base.namelist())):
                add(result, name, changes[name])
        with ZipFile(candidate) as result:
            if result.testzip() or any(result.read(name) != data for name, data in changes.items()):
                raise ValueError('Overlay package readback failed')
        candidate.replace(args.out)
    print(args.out)


if __name__ == '__main__':
    main()
