#!/usr/bin/env python3
"""Build an HMI+ USB package adapted to MOI3 HMI H42.325.89 (experimental).

Starts from the verified upstream HMI+ 1.0 Beta 1 ZIP and applies only:
  1. package.json: allow non-reference firmware (experimental mode), new
     release/sequence, reduced module set, .89 Android Auto stock hashes.
  2. Module set: cluster maps + ambient-rgb + HMI+ menu (expert-settings and
     its dependencies). Tiles, monitors and lifecycle sounds are removed.
  3. Cluster boot-runtime: accept the .89 Android Auto stock hashes.
  4. Launcher template: boot guard (2 short-lived launches -> factory HMI once).
  5. Installer: uninstall also removes the boot-guard counter.
The audio-table patch is kept (AA/CarPlay media use the BT gain/EQ profile).

Variant h89b (--no-cluster): skips changes 3 and the .89 AA stock hashes, so
the installer marks the cluster part incompatible and Android Auto is never
delayed or touched. Confirmed necessary on the target car: the cluster map
surface (internalIdentifier 33) does not exist without factory navigation.

Variant h89c13 (--aa-wide --hmi-jar MIBHMI-STD-H42.325.89-bin.jar): h89b plus
the "aa-wide" test module (tools/hmi89/aa-wide): while Android Auto is shown,
its video canvas covers screen x SHIFT..1560 (y 4, 696 high; SHIFT is a user
setting, default 8), the left climate bar, menu bar, status bar and App Connect
tab bar are moved off-screen, and the phone is asked for a (1560-SHIFT)x696
picture (the unit requests 1344x696 by default) through a declared override of
the .89 StartupHandler.
tile-runtime's DrivingProfileBackend also registers its listener with
DSIProxy.addResponseListener (on .89 the driving profile (Charisma) updates only
reach listeners registered that way) and treats the profile as stale after
ignition on until the car sends a fresh one. The HMI+ main menu hides Display &
tiles and Navigation & maps (features not shipped). "Vehicle preferences" gets
an "Android Auto full screen" switch (VehicleRows). "Updates & information"
gets two extra rows (ExtraRows): "Android Auto position" (SHIFT) and
"Restart unit" (factory DSIPowerManagement.rebootSystem, double tap).
tile-runtime gets one extra, fail-safe call in its view factory so the module
can see the views. Needs a JDK (javac/jar).

Usage: build.py UPSTREAM_ZIP OUTPUT_DIR [--no-cluster] [--aa-wide --hmi-jar JAR]
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

UPSTREAM_SHA256 = 'edf4babc7789734dcb2fb01bc3c1d2ccfff0ce89803c4bb65d27e92614b08b34'
VARIANTS = {
    'h89a': ('20261204-usb19-h89a', 2026120450),   # cluster maps attempted
    'h89b': ('20261204-usb19-h89b', 2026120451),   # cluster part disabled
    'h89c1': ('20261204-usb19-h89c1', 2026120452),  # h89b + aa-wide test 1 (tested on car)
    'h89c2': ('20261204-usb19-h89c2', 2026120453),  # h89b + aa-wide test 2 (tested on car)
    'h89c3': ('20261204-usb19-h89c3', 2026120454),  # h89b + aa-wide test 3 (tested on car)
    'h89c4': ('20261204-usb19-h89c4', 2026120455),  # h89b + aa-wide test 4 (tested on car)
    'h89c5': ('20261205-usb19-h89c5', 2026120556),  # h89b + aa-wide test 5 (tested on car)
    'h89c6': ('20261205-usb19-h89c6', 2026120557),  # h89b + aa-wide test 6 + driving profile fix
    'h89c7': ('20261205-usb19-h89c7', 2026120558),  # c6 with the Android Auto picture centred (x=-3)
    'h89c8': ('20261205-usb19-h89c8', 2026120559),  # c7 + HMI+ menu without uninstalled features
    'h89c9': ('20261205-usb19-h89c9', 2026120560),  # c8 + view dump + profile listener re-registration (tested on car)
    'h89c10': ('20261205-usb19-h89c10', 2026120561),  # bars parked off-screen, desktop tab bar, x=-2, profile stale fix (tested on car)
    'h89c11': ('20261205-usb19-h89c11', 2026120562),  # 1560 wide AA, restart + wallpaper rows, diagnostics removed (tested on car)
    'h89c12': ('20261205-usb19-h89c12', 2026120563),  # AA position setting (default 12 px), restart row, skin probe (tested on car)
    'h89c13': ('20261205-usb19-h89c13', 2026120564),  # clean build: AA position default 8 px, no skin probe, full screen switch
}
AA_WIDE_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'aa-wide')
AA_WIDE_LOG = '/tmp/moi3-aa-wide.log'
BACKEND = 'moi3/performance/DrivingProfileBackend.class'
CLAMP = 'moi3/performance/DrivingProfileBackend$2.class'
PROFILE_HOOK = 'moi3/performance/DrivingProfileHook.class'
MENU = 'moi3/performance/HmiPlusSettings.class'
MENU_FILTER = 'moi3/performance/MenuFilter.class'
EXTRA_ROWS = 'moi3/performance/ExtraRows.class'
PANEL_CLASSES = ['moi3/performance/TileSettingsPanel.class', 'moi3/performance/TileSettingsPanel$Row.class',
                 'moi3/performance/TileSettingsPanel$Row$1.class', 'moi3/performance/TileSettingsPanel$State.class']
STARTUP = 'de/vw/mib/asl/internal/androidauto/handler/StartupHandler.class'
ASM_EXPORTS = ['--add-exports', 'java.base/jdk.internal.org.objectweb.asm=ALL-UNNAMED',
               '--add-exports', 'java.base/jdk.internal.org.objectweb.asm.tree=ALL-UNNAMED']

# Measured on the target unit by the read-only probes (HMIPROBE / NAVPROBE).
UNIT_AA_APP = 'f0a14537d90f9393e6d9dd02968bdaaf94bace86e4031e22d6a5bfdc4e8b60a0'
UNIT_AA_LIB = '706238c90540ef14a90615fe3027f0ae0b88d820ddfe09b16a15d46e5ea8103b'
REF_AA_APP = 'c39c81dc48c70d064e1597c09a4646e12847863716fc37e4dbfc0bbc034a8bec'
REF_AA_LIB = '30a209b8b6236556c07a5dfb20a0759e4b40600ffe25376c11947561fdbb9a1b'
APP = '/lge/app_rw/smartlink/androidauto/androidauto'
LIB = '/lge/app_rw/lib64/libreceiver-lib.so'

KEEP = ['hmi-i18n', 'tile-runtime', 'datamonitor', 'ambient-rgb', 'expert-settings']

GUARD_FILE = '/data/hmiplus-bootguard'
GUARD = '''_moi3_active=false
# HMI+ boot guard (H89 build). Two consecutive launches that do not stay up
# for 90 s start the factory HMI once. Any guard failure keeps normal startup.
_moi3_guard=%(file)s
_moi3_count=0
if [ -f "$_moi3_guard" ] && [ ! -L "$_moi3_guard" ]; then
    read -r _moi3_count <"$_moi3_guard" || _moi3_count=0
    case "$_moi3_count" in ''|*[!0-9]*) _moi3_count=0 ;; esac
fi
_moi3_guarded=false
if [ "$_moi3_count" -ge 2 ]; then
    _moi3_guarded=true
    echo "[HMI+ GUARD] $_moi3_count short-lived launches; starting factory HMI once" >&2
    (echo 0 >"$_moi3_guard") 2>/dev/null || true
    sync
fi
if [ "$_moi3_guarded" = false ]; then
    _moi3_next=$((_moi3_count + 1))
    if (echo "$_moi3_next" >"$_moi3_guard") 2>/dev/null; then
        sync
        ( sleep 90
          [ "$(cat "$_moi3_guard" 2>/dev/null)" = "$_moi3_next" ] && echo 0 >"$_moi3_guard"
          sync ) </dev/null >/dev/null 2>&1 &
    fi
fi
''' % {'file': GUARD_FILE}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def sha_file(path):
    with open(path, 'rb') as stream:
        return sha(stream.read())


def replace_once(text, old, new, what):
    if text.count(old) != 1:
        raise SystemExit('Patch anchor not found exactly once: ' + what)
    return text.replace(old, new, 1)


def edit(path, function):
    with open(path) as stream:
        value = stream.read()
    with open(path, 'w', newline='\n') as stream:
        stream.write(function(value))


def run(*command):
    subprocess.check_call(list(command))


def build_aa_wide(hmi, hmi_jar):
    """Create modules/aa-wide.jar and add the view hook to modules/tile-runtime.jar."""
    modules = os.path.join(hmi, 'system/hmi/modules')
    tile = os.path.join(modules, 'tile-runtime.jar')
    factory = 'de/vw/mib/view/internal/LocalViewHandlerFactory.class'
    hook = 'moi3/performance/AaWideHook.class'
    work = tempfile.mkdtemp(prefix='aa-wide-')
    try:
        for name in ('mod', 'hook', 'patcher'):
            os.mkdir(os.path.join(work, name))
        javac = ['javac', '--release', '8', '-Xlint:-options']
        run(*(javac + ['-cp', hmi_jar, '-d', os.path.join(work, 'mod'),
                       os.path.join(AA_WIDE_DIR, 'src/moi3/aawide/AaWide.java'),
                       os.path.join(AA_WIDE_DIR, 'src/moi3/aawide/ProfileProbe.java')]))
        run(*(javac + ['-cp', hmi_jar + os.pathsep + tile, '-d', os.path.join(work, 'hook'),
                       os.path.join(AA_WIDE_DIR, 'hook/moi3/performance/AaWideHook.java'),
                       os.path.join(AA_WIDE_DIR, 'hook/moi3/performance/DrivingProfileHook.java'),
                       os.path.join(AA_WIDE_DIR, 'hook/moi3/performance/MenuFilter.java'),
                       os.path.join(AA_WIDE_DIR, 'hook/moi3/performance/ExtraRows.java'),
                       os.path.join(AA_WIDE_DIR, 'hook/moi3/performance/VehicleRows.java')]))
        run(*(['javac'] + ASM_EXPORTS + ['-d', os.path.join(work, 'patcher'),
                                        os.path.join(AA_WIDE_DIR, 'patcher/PatchFactory.java'),
                                        os.path.join(AA_WIDE_DIR, 'patcher/PatchStartup.java'),
                                        os.path.join(AA_WIDE_DIR, 'patcher/PatchBackend.java'),
                                        os.path.join(AA_WIDE_DIR, 'patcher/PatchMenu.java'),
                                        os.path.join(AA_WIDE_DIR, 'patcher/PatchRows.java')]))
        with zipfile.ZipFile(hmi_jar) as archive:
            with open(os.path.join(work, 'startup.orig'), 'wb') as stream:
                stream.write(archive.read(STARTUP))
        os.makedirs(os.path.join(work, 'mod', os.path.dirname(STARTUP)))
        run(*(['java'] + ASM_EXPORTS + ['-cp', os.path.join(work, 'patcher'), 'PatchStartup',
                                       os.path.join(work, 'startup.orig'), os.path.join(work, 'mod', STARTUP)]))
        with zipfile.ZipFile(tile) as archive:
            original = archive.read(factory)
            backend_original = archive.read(BACKEND)
            clamp_original = archive.read(CLAMP)
            menu_original = archive.read(MENU)
            panel_original = [archive.read(name) for name in PANEL_CLASSES]
            entries = [(info, archive.read(info.filename)) for info in archive.infolist()]
        if hook.encode() in b''.join(data for _, data in entries if _.filename.endswith('.class')):
            raise SystemExit('tile-runtime already contains the aa-wide hook')
        with open(os.path.join(work, 'factory.orig'), 'wb') as stream:
            stream.write(original)
        run(*(['java'] + ASM_EXPORTS + ['-cp', os.path.join(work, 'patcher'), 'PatchFactory',
                                       os.path.join(work, 'factory.orig'), os.path.join(work, 'factory.new')]))
        with open(os.path.join(work, 'factory.new'), 'rb') as stream:
            patched = stream.read()
        with open(os.path.join(work, 'backend.orig'), 'wb') as stream:
            stream.write(backend_original)
        with open(os.path.join(work, 'clamp.orig'), 'wb') as stream:
            stream.write(clamp_original)
        run(*(['java'] + ASM_EXPORTS + ['-cp', os.path.join(work, 'patcher'), 'PatchBackend',
                                       os.path.join(work, 'backend.orig'), os.path.join(work, 'backend.new'),
                                       os.path.join(work, 'clamp.orig'), os.path.join(work, 'clamp.new')]))
        with open(os.path.join(work, 'clamp.new'), 'rb') as stream:
            clamp_patched = stream.read()
        with open(os.path.join(work, 'backend.new'), 'rb') as stream:
            backend_patched = stream.read()
        with open(os.path.join(work, 'hook', PROFILE_HOOK), 'rb') as stream:
            profile_hook_class = stream.read()
        with open(os.path.join(work, 'menu.orig'), 'wb') as stream:
            stream.write(menu_original)
        run(*(['java'] + ASM_EXPORTS + ['-cp', os.path.join(work, 'patcher'), 'PatchMenu',
                                       os.path.join(work, 'menu.orig'), os.path.join(work, 'menu.new')]))
        with open(os.path.join(work, 'menu.new'), 'rb') as stream:
            menu_patched = stream.read()
        with open(os.path.join(work, 'hook', MENU_FILTER), 'rb') as stream:
            menu_filter_class = stream.read()
        rows_args = []
        for index, data in enumerate(panel_original):
            with open(os.path.join(work, 'panel%d.orig' % index), 'wb') as stream:
                stream.write(data)
            rows_args += [os.path.join(work, 'panel%d.orig' % index), os.path.join(work, 'panel%d.new' % index)]
        run(*(['java'] + ASM_EXPORTS + ['-cp', os.path.join(work, 'patcher'), 'PatchRows'] + rows_args))
        replaced = {factory: patched, BACKEND: backend_patched, CLAMP: clamp_patched, MENU: menu_patched}
        for index, name in enumerate(PANEL_CLASSES):
            with open(os.path.join(work, 'panel%d.new' % index), 'rb') as stream:
                replaced[name] = stream.read()
        extra_rows = {}
        hook_dir = os.path.join(work, 'hook', os.path.dirname(EXTRA_ROWS))
        for name in sorted(os.listdir(hook_dir)):
            if name.split('$')[0].split('.')[0] in ('ExtraRows', 'VehicleRows'):
                with open(os.path.join(hook_dir, name), 'rb') as stream:
                    extra_rows[os.path.dirname(EXTRA_ROWS) + '/' + name] = stream.read()
        for name in os.listdir(hook_dir):
            if '$' in name and name.split('$')[0] not in ('ExtraRows', 'VehicleRows'):
                raise SystemExit('hook inner class would not be packaged: ' + name)
        with open(os.path.join(work, 'hook', hook), 'rb') as stream:
            hook_class = stream.read()
        with zipfile.ZipFile(tile, 'w', zipfile.ZIP_DEFLATED) as archive:
            for info, data in entries:
                archive.writestr(info, replaced.get(info.filename, data))
            archive.writestr(zipfile.ZipInfo(hook, date_time=(1980, 1, 1, 0, 0, 0)), hook_class,
                             zipfile.ZIP_DEFLATED)
            archive.writestr(zipfile.ZipInfo(PROFILE_HOOK, date_time=(1980, 1, 1, 0, 0, 0)), profile_hook_class,
                             zipfile.ZIP_DEFLATED)
            archive.writestr(zipfile.ZipInfo(MENU_FILTER, date_time=(1980, 1, 1, 0, 0, 0)), menu_filter_class,
                             zipfile.ZIP_DEFLATED)
            for name, data in extra_rows.items():
                archive.writestr(zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)
        with zipfile.ZipFile(os.path.join(modules, 'ambient-rgb.jar')) as archive:
            target = [line for line in archive.read('META-INF/MANIFEST.MF').decode().replace('\r\n', '\n')
                      .replace('\n ', '').splitlines() if line.startswith('Moi3-Target-Main-SHA256: ')][0]
        with open(os.path.join(work, 'MANIFEST.MF'), 'w') as stream:
            stream.write('Moi3-Module-Id: aa-wide\nMoi3-Module-Api: 1\n'
                         'Moi3-Module-Class: moi3.aawide.AaWide\n' + target + '\n'
                         'Moi3-Module-Overrides: ' + STARTUP + '\n')
        run('jar', '--create', '--file', os.path.join(modules, 'aa-wide.jar'), '--date', '1980-01-01T00:00:02Z',
            '--manifest', os.path.join(work, 'MANIFEST.MF'), '-C', os.path.join(work, 'mod'), 'moi3',
            '-C', os.path.join(work, 'mod'), 'de')
    finally:
        shutil.rmtree(work)

    def properties(value):
        lines = []
        for line in value.splitlines():
            if line.startswith('modules='):
                current = line.split('=', 1)[1].split(',')
                current.insert(current.index('tile-runtime') + 1, 'aa-wide')
                line = 'modules=' + ','.join(current)
            elif line.startswith('tile-runtime.sha256='):
                line = 'tile-runtime.sha256=' + sha_file(tile)
            lines.append(line)
        lines += ['aa-wide.jar=modules/aa-wide.jar', 'aa-wide.sha256=' + sha_file(os.path.join(modules, 'aa-wide.jar'))]
        return '\n'.join(lines) + '\n'
    edit(os.path.join(hmi, 'system/hmi/modules.properties'), properties)

    def manifest(value):
        data = json.loads(value)
        for module in data['modules']:
            if module['id'] == 'tile-runtime':
                module['sha256'] = sha_file(tile)
        data['modules'].append(dict(entry='moi3.aawide.AaWide', id='aa-wide', jar='modules/aa-wide.jar',
                                    overrides=[STARTUP], requires=[],
                                    sha256=sha_file(os.path.join(modules, 'aa-wide.jar'))))
        data['config_sha256'] = sha_file(os.path.join(hmi, 'system/hmi/modules.properties'))
        return json.dumps(data, indent=2, sort_keys=True) + '\n'
    edit(os.path.join(hmi, 'system/hmi/manifest.json'), manifest)

    def engine(value):
        old = "self.p(HOME+'/logs/boot.log'), self.p(HOME+'/logs/result.txt')]"
        return replace_once(value, old, old[:-1] + ", self.p('%s')]" % AA_WIDE_LOG, 'diagnostics aa-wide log')
    edit(os.path.join(hmi, 'installer/engine.py'), engine)


def main():
    upstream, output = sys.argv[1], sys.argv[2]
    options = sys.argv[3:]
    aa_wide = '--aa-wide' in options
    cluster_enabled = '--no-cluster' not in options and not aa_wide
    hmi_jar = options[options.index('--hmi-jar') + 1] if '--hmi-jar' in options else None
    if aa_wide and not (hmi_jar and os.path.isfile(hmi_jar)):
        raise SystemExit('--aa-wide needs --hmi-jar MIBHMI-STD-H42.325.89-bin.jar')
    RELEASE, SEQUENCE = VARIANTS['h89c13' if aa_wide else 'h89a' if cluster_enabled else 'h89b']
    if sha_file(upstream) != UPSTREAM_SHA256:
        raise SystemExit('Unexpected upstream ZIP checksum')
    if os.path.exists(output):
        shutil.rmtree(output)
    with zipfile.ZipFile(upstream) as archive:
        archive.extractall(output)
    hmi = os.path.join(output, 'HMI+')

    # 2. Module set.
    for name in os.listdir(os.path.join(hmi, 'system/hmi/modules')):
        if name[:-4] not in KEEP:
            os.unlink(os.path.join(hmi, 'system/hmi/modules', name))

    def properties(value):
        lines = []
        for line in value.splitlines():
            if line.startswith('modules='):
                current = line.split('=', 1)[1].split(',')
                line = 'modules=' + ','.join(m for m in current if m in KEEP)
            elif '.' in line.split('=', 1)[0] and line.split('.', 1)[0] not in KEEP:
                continue
            lines.append(line)
        return '\n'.join(lines) + '\n'
    edit(os.path.join(hmi, 'system/hmi/modules.properties'), properties)

    def manifest(value):
        data = json.loads(value)
        data['modules'] = [m for m in data['modules'] if m['id'] in KEEP]
        data['config_sha256'] = sha_file(os.path.join(hmi, 'system/hmi/modules.properties'))
        return json.dumps(data, indent=2, sort_keys=True) + '\n'
    edit(os.path.join(hmi, 'system/hmi/manifest.json'), manifest)

    # 3. Cluster: accept the unit's Android Auto stock binaries.
    def runtime(value):
        value = replace_once(value, 'stock_app=' + REF_AA_APP, 'stock_app=' + UNIT_AA_APP, 'stock_app')
        return replace_once(value, 'stock_lib=' + REF_AA_LIB, 'stock_lib=' + UNIT_AA_LIB, 'stock_lib')
    if cluster_enabled:
        edit(os.path.join(hmi, 'system/cluster/boot-runtime.sh'), runtime)
        cluster = os.path.join(hmi, 'system/cluster')
        sums = ''.join('%s  %s\n' % (sha_file(os.path.join(cluster, n)), n)
                       for n in sorted(os.listdir(cluster)) if n != 'SHA256SUMS')
        with open(os.path.join(cluster, 'SHA256SUMS'), 'w', newline='\n') as stream:
            stream.write(sums)

    # 4. Boot guard in the launcher template (no bare "else" lines: adapt()
    #    locates the module block by the first "\nelse\n" after its marker).
    def launcher(value):
        marker = '# Discover the module folder on EVERY launch; never interpolate module names into shell code.\n'
        value = replace_once(value, marker + '_moi3_active=false\n', marker + GUARD, 'guard')
        return replace_once(value, 'if [ ! -e @HOME@/hmi/DISABLED ] &&',
                            'if [ "$_moi3_guarded" = false ] && [ ! -e @HOME@/hmi/DISABLED ] &&', 'guard condition')
    edit(os.path.join(hmi, 'system/hmi/runHMI.modules.sh'), launcher)

    # 5. Installer: remove the guard counter during the final uninstall phase.
    def engine(value):
        old = "        sync_directory(self.p('/vw'))\n        os.unlink(marker)\n"
        new = ("        guard = self.p('%s')\n"
               "        if os.path.isfile(guard) and not os.path.islink(guard):\n"
               "            os.unlink(guard)\n" % GUARD_FILE) + old
        return replace_once(value, old, new, 'uninstall guard cleanup')
    edit(os.path.join(hmi, 'installer/engine.py'), engine)

    # 6. Optional aa-wide test module (variant h89c13).
    if aa_wide:
        build_aa_wide(hmi, hmi_jar)

    # 1. package.json, with a fresh inventory of every listed file.
    path = os.path.join(hmi, 'package.json')
    with open(path) as stream:
        package = json.load(stream)
    package['base'] = package['release']
    package['release'] = RELEASE
    package['sequence'] = SEQUENCE
    package['other_firmware'] = 'experimental'
    package['requires_native_aa'] = False
    package['module_ids'] = [m for m in package['module_ids'] if m in KEEP]
    if aa_wide:
        package['module_ids'].insert(package['module_ids'].index('tile-runtime') + 1, 'aa-wide')
        package['files']['system/hmi/modules/aa-wide.jar'] = ''
    keep = KEEP + (['aa-wide'] if aa_wide else [])
    if cluster_enabled:
        package['stock'][APP] = UNIT_AA_APP
        package['stock'][LIB] = UNIT_AA_LIB
    inventory = {}
    for name in sorted(package['files']):
        if name.startswith('system/hmi/modules/') and name.rsplit('/', 1)[1][:-4] not in keep:
            continue
        inventory[name] = sha_file(os.path.join(hmi, name))
    package['files'] = inventory
    with open(path, 'w', newline='\n') as stream:
        json.dump(package, stream, indent=2, sort_keys=True)
        stream.write('\n')

    with open(os.path.join(hmi, 'result.txt'), 'w', newline='\n') as stream:
        stream.write('This HMI+ USB package (H89 experimental build) has not been installed.\n')
    with open(os.path.join(hmi, 'action.txt'), 'w', newline='\n') as stream:
        stream.write('install\n')
    print('Built %s (cluster %s) in %s with modules: %s' % (
        RELEASE, 'enabled' if cluster_enabled else 'disabled', output, ', '.join(package['module_ids'])))


if __name__ == '__main__':
    main()
