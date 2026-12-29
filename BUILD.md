# Building HMI+

Use this guide to compile HMI+ from source. For installation, download the complete USB package from [HMI+ Releases](https://github.com/jilleb/lg-moi3-hmi-plus/releases).

The v1.31 USB build for all five supported firmware versions uses one command. See [Rebuilding HMI+ v1.31](docs/V1.31-SOURCE.md).

For the original v1.3 MU1940 build, use the historical source checkout and its pinned recipe. [Rebuilding the MU1940 release](https://github.com/jilleb/lg-moi3-hmi-plus/blob/fce8360d732ceced883173eb3c83774d127f5ed6/docs/MU1940-SOURCE.md)

Use a reference package that matches the source checkout and the supplier files for the supported firmware.

## Set up a local build

- Use Python 3.11 or later and a full JDK with Java 8 targeting support (for example, JDK 17). The shell examples use Linux or WSL Ubuntu.
- Keep a checksum-verified HMI+ reference ZIP and a user-supplied firmware dump outside the checkout. The stock JARs are read-only inputs.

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

Run this from the checkout root after changing labels to check translation keys and numbered placeholders against English.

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

## Native components

See the native source guides for toolchain and library requirements. [Android Auto cluster renderer](Tools/moi3-aa-cluster/README.md) · [Apple CarPlay maps](Tools/moi3-carplay-cluster/README.md)

### Cluster navigation overlays

For a development build, use a sealed v1.3 beta or v1.31 ZIP and an AArch64 Linux compiler targeting the factory glibc ABI (GLIBC_2.17 symbols). Run the socket tests on ARM64 Linux. The original release recipes stay pinned.

```sh
make -C Tools/moi3-cluster-overlays test all
export HMI_OVERLAY_ZIP="$WORK/cluster-overlays.zip"
python3 -B Tools/hmi-oncar/usb_install/prepare_cluster_overlays.py \
  --base "$REFERENCE_ZIP" --main "$MAIN" \
  --library Tools/moi3-cluster-overlays/cluster-overlays.so --out "$HMI_OVERLAY_ZIP"
python3 -B Tools/hmi-local/tests/test_cluster_overlay_settings.py
```

On normal boot the companion waits for a running, known MU1940, MU1988 or MU1989 SimpleNav. It uses the packaged CarPlay loader to attach once, without starting or restarting the receiver. As with CarPlay, `FailureAction=none` applies for the rest of that boot after attachment. Do not restart `simplenav.service` to test this: its factory failure policy can reboot the unit. The setting becomes available only after the live read binding is verified. Stopping the companion restores factory guidance without unloading code from the running receiver.

## Packaging

A complete USB installer requires the release packaging tools and the matching supplier files. Keep module resources, translations and manifests with their owning JARs.

## Licensing

The [source-available licence](LICENSE.MD) applies alongside retained component notices, including the [Local HMI MIT notice](Tools/hmi-local/LICENSE). Firmware and factory resources remain the property of their respective owners.
