# Building HMI+

This checkout builds Java classes and standalone modules. A complete USB installer also needs a matching reference package, supplier files and a separate release builder. The source archive alone cannot produce a ready-to-install USB package.

Match the checkout to the [release package](https://github.com/jilleb/lg-moi3-hmi-plus/releases) before you start. Use the same build for the installer, native components and Java dependencies. For development changes ahead of a public release, obtain the matching reference from the maintainer.

## Set up a local build

- Use Python 3.11 or later and a full JDK with Java 8 targeting support (for example, JDK 17). The shell examples use Linux or WSL Ubuntu.
- Keep a checksum-verified HMI+ reference ZIP and a user-supplied firmware dump outside the checkout. The stock JARs are read-only inputs.
- Native linkage checks need QEMU and a prepared ARM Java runtime from the matching firmware. Builds that regenerate supplier-class overrides need the ASM version selected by that release's packaging tools.

From the checkout root, set paths for the release you are working on. Use the SHA-256 from the release notes or its checksum file.

```sh
set -e
for tool in python3 java javac jar sha256sum; do command -v "$tool"; done
export MOI3_DUMP=/path/to/firmware-dump
REFERENCE_ZIP=/path/to/HMIPlus-full.zip
REFERENCE_SHA256=replace-with-the-release-sha256
MAIN_JAR_NAME=MIBHMI-STD-H42.325.153-bin.jar

printf '%s  %s\n' "$REFERENCE_SHA256" "$REFERENCE_ZIP" | sha256sum --check || exit 1
mkdir -p build
WORK=$(mktemp -d "$PWD/build/development.XXXXXX")
python3 -m zipfile -e "$REFERENCE_ZIP" "$WORK/reference" || exit 1

HMI="$WORK/reference/HMI+/system/hmi"
MAIN="$MOI3_DUMP/vw/hmi/jar/$MAIN_JAR_NAME"
DSI="$MOI3_DUMP/lge/hmi/jar/MIBHMI-DSI.jar"
OSGI="$MOI3_DUMP/vw/hmi/lib/osgi.jar"

PYTHONPATH="$PWD/Tools/hmi-oncar" python3 -B - "$HMI" "$MAIN" <<'PY'
import sys
from module_tools import sha, validate_release

release = validate_release(sys.argv[1])
if sha(sys.argv[2]) != release["main_jar_sha256"]:
    raise SystemExit("The supplier main JAR does not match the reference package")
print("Verified reference module set and supplier main JAR")
PY
```

## Compile the Java sources

Continue in the same shell after the reference check succeeds. The reference JARs provide the interfaces and inherited classes used by the exported source.

```sh
CP="$HMI/loader.jar"
for module in "$HMI/modules/"*.jar; do
  CP="$CP:$module"
done
CP="$CP:$MAIN:$DSI:$OSGI"

find Tools -type f -path '*/src/*' -name '*.java' -print | sort > "$WORK/sources.txt"
mkdir -p "$WORK/classes"
javac --release 8 -encoding UTF-8 -proc:none \
  -cp "$CP" -d "$WORK/classes" @"$WORK/sources.txt"
```

The output in `$WORK/classes` contains compiled classes only. Keep the module resources, translations and app manifests with their owning JARs when packaging. See the [extension guide](docs/EXTENDING.md) to create a tile, bind an RSI value or package an independent Java module.

## Check translations

Run this from the checkout root after changing labels. The five localized modules each require 12 UTF-8 catalogues. Match English keys and numbered placeholders in every language, including Danish and Russian.

```sh
PYTHONPATH="$PWD/Tools/hmi-oncar" python3 -B - <<'PY'
from pathlib import Path
from i18n_tools import translations

for path in sorted(Path("Tools").glob("**/i18n/en.properties")):
    module = path.parents[1].name
    files = translations(path.parents[4], module)
    print(module, len(files), "catalogues")
PY
```

## Optional CarPlay cluster worker

Build `Tools/moi3-carplay-cluster` with an AArch64 Linux toolchain targeting glibc 2.23 or older. Use curl 7.61.0 and json-c 0.12 development headers and point the linker at the firmware's `/usr/lib64` and `/lib64` in the SDK. Only `carplay-supervisor` links `libcurl.so.4` and `libjson-c.so.2`. Both are already installed on MU1940 and MU1988; do not package copies. For a development system with unversioned linker names, override `RSI_LIBS='-lcurl -ljson-c'`.

The installed activation script uses the unit's `python`. Before the release builder generates manifests, run `make stage CLUSTER=/absolute/path/to/staged/system/cluster` once against a writable copy of the complete Android Auto payload. Keep the executables labeled `common::bin` and the receiver `common::lib`. Regenerate `cluster/SHA256SUMS` and the release manifest. Do not stage directly onto an installed release.

The worker checks the entire MU1940, MU1988 or MU1989 receiver set, not just the displayed software version. Only selecting CarPlay permits live activation. This changes `FailureAction` for `carplay.service` alone until reboot; it neither replaces the executable nor restarts a factory service. Bonjour and iAP2d retain their factory reboot policies. Check registration, SMACK, phone negotiation, navigation recovery and source switching on a parked unit before distribution.

### CarPlay worker attribution

- [aslaniar/mib3-carplay-cluster](https://github.com/aslaniar/mib3-carplay-cluster): secondary display receiver and RTP sender (`942df81`), steering wheel input and renderer polling (`591d954`, `f5d69a2`).
- [blc1996/mib3-carplay-cluster](https://github.com/blc1996/mib3-carplay-cluster): video pacing and MQB Evo cluster handover (`e46434af`).
- MU1940 AltScreen and HMI+ contributors: receiver activation, native route validation and recovery, and UDP source port discovery.

## Verify and package

1. Run focused tests for the changed code. For a release rebuild, compare the affected JAR entries and module inventory with the reference package. Use the release-specific verifier when one is available.
2. Package an offline candidate with a separately supplied release builder for the matching release. The builder owns module order, dependency declarations, hashes and the package manifest. A full USB distribution also requires the factory carrier, native Android Auto components, supplier artwork and resources, and any inherited inputs identified in the release notes.
3. Check discovery and linkage on the target ARM Java runtime. Set `CANDIDATE_HMI` to the writable local candidate directory containing `loader.jar`, `manifest.json`, `modules.properties` and `modules/`.

   ```sh
   python3 Tools/hmi-oncar/selftest_arm.py \
     --release "$CANDIDATE_HMI" --dump "$MOI3_DUMP" --root /path/to/prepared-arm-runtime
   ```

4. Exercise the candidate in a separately prepared simulator for the matching HMI. Record simulator, ARM linkage and parked-vehicle results separately. The ARM check verifies discovery and linkage without starting the factory HMI or requesting vehicle data.

## Licensing

The [source-available licence](LICENSE.MD) applies alongside retained component notices, including the [Local HMI MIT notice](Tools/hmi-local/LICENSE). Firmware and factory resources remain the property of their respective owners.
