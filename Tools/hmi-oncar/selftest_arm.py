"""Run only the candidate's linkage self-test under the dumped ARM Java runtime."""
import argparse
import hashlib
import json
import os
import shutil
from pathlib import Path
import subprocess
from module_tools import validate_release

HERE=Path(__file__).resolve().parent


def run(root, dump, release=None):
    root=Path(root).resolve();dump=Path(dump).resolve()
    output=Path(release).resolve() if release else HERE/'build';candidate=output/'loader.jar'
    manifest=validate_release(output)
    main=dump/'vw/hmi/jar/MIBHMI-STD-H42.325.153-bin.jar'
    if hashlib.sha256(main.read_bytes()).hexdigest()!=manifest['main_jar_sha256']:
        raise ValueError('Supplier main JAR differs from the audited build')
    runtime_hashes={}
    for relative in ('lge/hmi/jvm/bin/java','lge/hmi/jvm/lib/rt.jar','lge/hmi/jvm/lib/aarch64/server/libjvm.so'):
        actual=hashlib.sha256((root/relative).read_bytes()).hexdigest()
        if actual!=hashlib.sha256((dump/relative).read_bytes()).hexdigest():
            raise ValueError('Prepared runtime differs from dump: '+relative)
        runtime_hashes[relative]=actual
    vendor=[*sorted((dump/'vw/hmi/jar').glob('*.jar')),
               *sorted((dump/'lge/hmi/jar').glob('*.jar')),*sorted((dump/'vw/hmi/lib').glob('*.jar'))]
    libraries=['lge/hmi/jvm/lib/aarch64/server','lge/hmi/jvm/lib/aarch64','lge/hmi/jvm/lib/aarch64/jli',
               'lib/aarch64-linux-gnu','usr/lib/aarch64-linux-gnu','lib64','lge/hmi/libs']
    emulator=shutil.which('qemu-aarch64-static') or shutil.which('qemu-aarch64')
    if not emulator:raise FileNotFoundError('QEMU aarch64 emulator required')
    command=[emulator,'-L',str(root),'-E','LD_LIBRARY_PATH='+':'.join(str(root/p) for p in libraries),
             str(root/'lge/hmi/jvm/bin/java'),'-Xms128m','-Xmx256m','-XX:ActiveProcessorCount=4',
             '-XX:TieredStopAtLevel=1','-XX:+UnlockDiagnosticVMOptions','-XX:-CompressedSharedSpaces',
             '-XX:-EnableSharedLookupCache','-XX:-PrecompilePreloadedClasses','-Xshare:off','-Xverify:all']
    env=dict(os.environ);env.pop('LD_PRELOAD',None);env.pop('LD_LIBRARY_PATH',None)
    session=output/'boot-session'
    discovery=subprocess.run(command+['-Xbootclasspath/a:'+os.pathsep.join(map(str,[candidate,*vendor])),
        'moi3.oncar.OnCarMain','--discover',str(output/'modules'),str(session),str(main)],env=env,capture_output=True,text=True,timeout=180)
    print(discovery.stdout);print(discovery.stderr)
    if discovery.returncode:raise RuntimeError('ARM boot discovery failed')
    discovered=(session/'classpath').read_text().strip()
    if not discovered:raise RuntimeError('No modules accepted by ARM boot discovery')
    config_hash=(session/'config.sha256').read_text().strip()
    classpath=[str(candidate),discovered,*map(str,vendor)]
    result=subprocess.run(command+['-Dmoi3.oncar.modules='+str(session/'modules.properties'),
        '-Dmoi3.oncar.modulesSha256='+config_hash,'-Xbootclasspath/a:'+os.pathsep.join(classpath),
        'moi3.oncar.OnCarMain','--self-test'],env=env,capture_output=True,text=True,timeout=180)
    report={'scope':'Linkage only; no supplier main, DSI subscription, graphics or vehicle access',
            'loader_sha256':manifest['loader_sha256'],'config_sha256':manifest['config_sha256'],
            'modules':manifest['modules'],'runtime_sha256':runtime_hashes,'exit_code':result.returncode,
            'discovery_exit_code':discovery.returncode,'discovery_report':(session/'discovery-report.txt').read_text(),
            'runtime_config_sha256':config_hash,
            'stdout':result.stdout,'stderr':result.stderr}
    (output/'arm-selftest.json').write_text(json.dumps(report,indent=2)+'\n')
    print(result.stdout);print(result.stderr)
    if result.returncode:raise SystemExit(result.returncode)
    if '[ONCAR SELFTEST]' not in result.stdout or 'arch=aarch64' not in result.stdout:
        raise RuntimeError('Self-test did not confirm the ARM JVM')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root',default='/tmp/moi3-hmi-probe/root',help='Existing prepared simulator runtime, read-only')
    parser.add_argument('--dump',default='/mnt/c/Cupra Dump')
    parser.add_argument('--release',help='Validate an isolated split release without changing the default build')
    args=parser.parse_args();run(args.root,args.dump,args.release)
