#!/bin/sh
# HMI+ CLUSTER-MAP / NAVIGATION PROBE - READ-ONLY.
# Answers: does this unit expose the cluster map surface (navi-kombi-display)
# that HMI+ re-routes to Android Auto, and which AA binaries does it run?
# Only HTTP GET requests to the local display manager, listings and copies.
# Every output goes to the USB stick (NAVPROBE/out). Nothing is installed.
PATH=/usr/bin:/bin:/usr/sbin:/sbin:/lge/app_ro/bin
export PATH

USB=
for root in /tmp/USB/PORT*/PART*; do
 if [ -f "$root/NAVPROBE/probe.marker" ]; then USB=$root; break; fi
done
[ -n "$USB" ] || exit 0

OUT="$USB/NAVPROBE/out"
mkdir -p "$OUT/aa" "$OUT/display" || exit 0
printf 'Probe started; completion has not been confirmed.\n' >"$USB/NAVPROBE/result.txt"
sync
exec >"$OUT/probe.log" 2>&1

sec() { printf '\n===== %s\n' "$*"; }

sec identity
id; uname -a; date; cat /vw/hmi/hmi_version

sec display-manager-surfaces
# Same read-only query HMI+ uses (boot-runtime.sh). Wait up to 60s for it.
i=0
while [ "$i" -lt 60 ]; do
 if curl -g -sS -m2 'http://[::1]:49600/displaymanagement/renderingSurfaces' >"$OUT/display/renderingSurfaces.json"; then
  [ -s "$OUT/display/renderingSurfaces.json" ] && break
 fi
 i=$((i+1)); sleep 1
done
echo "attempts=$i"
cat "$OUT/display/renderingSurfaces.json"; echo
for ep in displays displayables layers; do
 curl -g -sS -m2 "http://[::1]:49600/displaymanagement/$ep" >"$OUT/display/$ep.json"
 echo "--- $ep rc=$?"; head -c 4000 "$OUT/display/$ep.json"; echo
done
echo "--- navi-kombi / internalIdentifier 33 present?"
grep -o '"internalIdentifier":"33"' "$OUT/display/renderingSurfaces.json" && echo SURFACE33_FOUND || echo SURFACE33_NOT_FOUND
grep -o 'navi-kombi[a-z-]*' "$OUT/display/"*.json | sort -u
grep -o 'surfaceid://7005' "$OUT/display/"*.json | sort -u

sec services
systemctl list-units --all --no-pager --no-legend | grep -i -E 'nav|androidauto|carplay|kombi|cluster|display|weston|carif'
systemctl show androidauto.service -p ActiveState -p MainPID -p WatchdogUSec -p FailureAction -p ExecStart -p FragmentPath
cat /lib/systemd/system/androidauto.service

sec processes
ps | grep -i -E 'nav|androidauto|kombi|cluster|carif' | grep -v grep

sec navigation-data
ls -la /var/lib/nav
du -sk /var/lib/nav/* 2>/dev/null | sort -n | tail -15

sec aa-files
ls -la /lge/app_rw/smartlink /lge/app_rw/smartlink/androidauto
cat /lge/app_rw/smartlink/androidauto/androidauto_boot.sh
sha256sum /lge/app_rw/smartlink/androidauto/androidauto /lge/app_rw/lib64/*.so

sec copy-aa-binaries
cp -L /lge/app_rw/smartlink/androidauto/androidauto "$OUT/aa/"
cp -L /lge/app_rw/smartlink/androidauto/androidauto_boot.sh "$OUT/aa/"
mkdir -p "$OUT/aa/lib64"
for f in /lge/app_rw/lib64/*.so*; do cp -L "$f" "$OUT/aa/lib64/"; done

sec done
sync
printf 'Probe complete. Nothing was installed or changed on the unit.\nSee NAVPROBE/out/probe.log\n' >"$USB/NAVPROBE/result.txt"
sync
sleep 2
sync
exit 0
