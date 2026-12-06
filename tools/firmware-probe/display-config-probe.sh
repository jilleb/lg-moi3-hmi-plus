#!/bin/sh
# HMI+ DISPLAY-CONFIGURATION PROBE - READ-ONLY.
# In update mode the display manager is not running, so this probe reads its
# STATIC configuration instead: does the unit define the cluster map surface
# (navi-kombi-display / internalIdentifier 33) that HMI+ re-routes to AA?
# Only find/grep/cat/strings/cp. Every output goes to the USB (DISPPROBE/out).
# BusyBox-compatible (no head -c, no grep -I).
PATH=/usr/bin:/bin:/usr/sbin:/sbin:/lge/app_ro/bin
export PATH

USB=
for root in /tmp/USB/PORT*/PART*; do
 if [ -f "$root/DISPPROBE/probe.marker" ]; then USB=$root; break; fi
done
[ -n "$USB" ] || exit 0

OUT="$USB/DISPPROBE/out"
mkdir -p "$OUT/files" || exit 0
printf 'Probe started; completion has not been confirmed.\n' >"$USB/DISPPROBE/result.txt"
sync
exec >"$OUT/probe.log" 2>&1

sec() { printf '\n===== %s\n' "$*"; }
flat() { echo "$1" | sed 's#^/##; s#/#_#g'; }

sec identity
id; date; cat /vw/hmi/hmi_version

sec service-units
for name in displaymgr navi-al navsd carifservice weston androidauto; do
 for dir in /lib/systemd/system /etc/systemd/system; do
  f="$dir/$name.service"
  if [ -f "$f" ]; then echo "--- $f"; cat "$f"; cp "$f" "$OUT/files/$(flat "$f")"; fi
 done
 ls -la /etc/systemd/system/$name.service.d /lib/systemd/system/$name.service.d 2>/dev/null
done
ls /lib/systemd/system /etc/systemd/system | grep -i -E 'nav|display|kombi|cluster|carif|weston'

sec executables
for name in displaymgr navi-al navsd carifservice; do
 f=/lib/systemd/system/$name.service
 [ -f "$f" ] && grep -E '^(ExecStart|ExecStartPre)=' "$f"
done

sec file-list
# Candidate files: skip big media, map data, speech data and pseudo filesystems.
LIST="$OUT/candidates.txt"
find /etc /lib/systemd /lge /vw/hmi/config /usr/bin /usr/sbin /usr/share /usr/lib \
     -xdev -type f -size -20480k 2>/dev/null \
 | grep -v -E '^/lge/(speech|webengine|log|user_storage|bt|secure)/|/Resources/|\.(png|jpg|mcf|ttf|otf|wav|mp3|ogg)$' >"$LIST"
wc -l "$LIST"

sec matches
# Files that mention the cluster map surface (text or binary).
MATCH="$OUT/matches.txt"
: >"$MATCH"
while read -r f; do
 if grep -q -e 'navi-kombi' -e 'renderingsurface' -e 'renderingSurface' -e 'surfaceid://7005' -e 'kombi-display' "$f" 2>/dev/null; then
  echo "$f" >>"$MATCH"
 fi
done <"$LIST"
cat "$MATCH"

sec match-details
while read -r f; do
 echo "--- $f"
 ls -la "$f"
 # Text-ish lines around the keywords (works for binaries too via strings).
 strings "$f" 2>/dev/null | grep -i -E 'navi-kombi|kombi-display|renderingsurface|surfaceid|internalIdentifier|1280|480' | sort -u | sed -n '1,80p'
 size=$(wc -c <"$f")
 if [ "$size" -lt 2097152 ]; then cp "$f" "$OUT/files/$(flat "$f")"; fi
done <"$MATCH"

sec display-named-files
find /etc /lge/app_ro /lge/app_rw /vw/hmi/config -xdev \( -iname '*display*' -o -iname '*surface*' -o -iname '*layer*' -o -iname '*screen*' -o -iname '*kombi*' \) 2>/dev/null \
 | while read -r f; do
  ls -la "$f"
  if [ -f "$f" ] && [ "$(wc -c <"$f")" -lt 2097152 ]; then cp "$f" "$OUT/files/$(flat "$f")"; fi
 done

sec summary
if grep -q . "$MATCH"; then
 if grep -l 'navi-kombi' $(cat "$MATCH") >/dev/null 2>&1; then echo NAVI_KOMBI_CONFIGURED; else echo NAVI_KOMBI_NOT_FOUND; fi
else
 echo NO_MATCHES
fi

sec done
sync
printf 'Probe complete. Nothing was installed or changed on the unit.\nSee DISPPROBE/out/probe.log\n' >"$USB/DISPPROBE/result.txt"
sync
sleep 2
sync
exit 0
