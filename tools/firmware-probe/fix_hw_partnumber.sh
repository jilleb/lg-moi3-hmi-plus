#!/bin/sh
# HMI+ FIRMWARE PROBE - READ-ONLY.
# Collects firmware information for HMI+ compatibility analysis.
# It never writes to the head unit: every output goes to the USB stick
# (HMIPROBE/out). It installs nothing and changes no startup files.
PATH=/usr/bin:/bin:/usr/sbin:/sbin:/lge/app_ro/bin
export PATH

USB=
for root in /tmp/USB/PORT*/PART*; do
 if [ -f "$root/HMIPROBE/probe.marker" ]; then USB=$root; break; fi
done
[ -n "$USB" ] || exit 0

OUT="$USB/HMIPROBE/out"
mkdir -p "$OUT/files" || exit 0
printf 'Probe started; completion has not been confirmed.\n' >"$USB/HMIPROBE/result.txt"
exec >"$OUT/probe.log" 2>&1

sec() { printf '\n===== %s\n' "$*"; }

sec identity
id; uname -a; cat /etc/os-release; date

sec mounts
cat /proc/mounts; df -h

sec tools
for t in python python3 chsmack sha256sum xmllint systemctl sh curl flock; do
 printf '%s: ' "$t"; command -v "$t" || echo MISSING
done
python --version

sec listings
for d in /vw /vw/hmi /vw/hmi/jar /vw/hmi/Resources/skin2 /lge/app_rw/smartlink/androidauto \
         /lge/app_rw/lib64 /etc/gem/esd /lge/app_ro/audiomgnt/audiotable /data/lge/audiomgnt/audiotable; do
 echo "--- $d"; ls -la "$d"
done

sec previous-modifications
ls -la /vw/hmiplus /vw/moi3-hmi-persistent /vw/moi3-aa-cluster /vw/moi3-hmi-trial
grep -n -E 'MOI3|HMI\+' /vw/hmiroot.sh

sec hashes
sha256sum /vw/hmi/jar/MIBHMI-STD-*-bin.jar /vw/hmi/Resources/skin2/viewhandler.jar \
 /lib/systemd/system/vw-hmi.service /vw/hmi/runHMI.sh /vw/hmiroot.sh \
 /lge/app_rw/smartlink/androidauto/androidauto /lge/app_rw/lib64/libreceiver-lib.so \
 /lge/app_ro/audiomgnt/audiotable/MIB3_Audiotable_MQB37w.xml \
 /data/lge/audiomgnt/audiotable/MIB3_Audiotable_MQB37w.xml \
 /lge/app_ro/audiomgnt/audiotable/MIB3_Audiotable17.xsd

sec jar-inventory
find /vw/hmi -name '*.jar' -exec ls -la {} \;
du -sk /vw/hmi/jar /vw/hmi

sec copy-small-files
for f in /vw/hmi/runHMI.sh /vw/hmiroot.sh /lib/systemd/system/vw-hmi.service \
         /lge/app_ro/audiomgnt/audiotable/MIB3_Audiotable_MQB37w.xml \
         /data/lge/audiomgnt/audiotable/MIB3_Audiotable_MQB37w.xml \
         /lge/app_ro/audiomgnt/audiotable/MIB3_Audiotable17.xsd; do
 [ -f "$f" ] && cp "$f" "$OUT/files/$(echo "$f" | sed 's#^/##; s#/#_#g')"
done

sec copy-hmi-jars
# Needed offline to check module linkage. Skipped if unexpectedly large.
size=$(du -sk /vw/hmi/jar | cut -f1)
if [ -n "$size" ] && [ "$size" -lt 3000000 ]; then
 mkdir -p "$OUT/jar"
 for f in /vw/hmi/jar/*.jar; do cp -L "$f" "$OUT/jar/"; done
 cp -L /vw/hmi/Resources/skin2/viewhandler.jar "$OUT/jar/"
else
 echo "jar directory too large or unreadable: $size KB"
fi

sec done
sync
printf 'Probe complete. Nothing was installed or changed on the unit.\nSee HMIPROBE/out/probe.log\n' >"$USB/HMIPROBE/result.txt"
sync
exit 0
