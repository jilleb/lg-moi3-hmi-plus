#!/bin/sh
# HMI+ SKIN / SCREEN-LAYOUT PROBE - READ-ONLY.
# Answers: how does the HMI skin lay out the Android Auto screen (video area,
# left climate bar) and how are the display layers stacked?
# Only ls/find/grep/cat/cp and HTTP GET to the local display manager.
# Every output goes to the USB stick (SKINPROBE/out). Nothing is installed.
# BusyBox-compatible (no head -c, no grep -I).
PATH=/usr/bin:/bin:/usr/sbin:/sbin:/lge/app_ro/bin
export PATH

USB=
for root in /tmp/USB/PORT*/PART*; do
 if [ -f "$root/SKINPROBE/probe.marker" ]; then USB=$root; break; fi
done
[ -n "$USB" ] || exit 0

OUT="$USB/SKINPROBE/out"
mkdir -p "$OUT/skin" "$OUT/display" "$OUT/files" || exit 0
printf 'Probe started; completion has not been confirmed.\n' >"$USB/SKINPROBE/result.txt"
sync
exec >"$OUT/probe.log" 2>&1

sec() { printf '\n===== %s\n' "$*"; }
flat() { echo "$1" | sed 's#^/##; s#/#_#g'; }
SKIN=/vw/hmi/Resources/skin2

sec identity
id; date; cat /vw/hmi/hmi_version
df -k "$USB"

sec screen
for f in /sys/class/drm/*/modes /sys/class/drm/*/status /sys/class/graphics/fb*/virtual_size; do
 [ -f "$f" ] && echo "$f: $(cat "$f" 2>/dev/null | tr '\n' ' ')"
done

sec resources-overview
ls -la /vw/hmi/Resources "$SKIN"
du -sk /vw/hmi/Resources/* 2>/dev/null
find "$SKIN" -maxdepth 2 -type d 2>/dev/null | sed -n '1,200p'

sec skin-file-list
# Every skin file with its size; images, fonts and sounds are listed but not copied.
find "$SKIN" -xdev -type f -exec ls -l {} \; 2>/dev/null >"$OUT/skin-files.txt"
wc -l "$OUT/skin-files.txt"
find "$SKIN" -xdev -type f 2>/dev/null | sed 's#.*\.##' | sort | uniq -c | sort -rn | sed -n '1,40p'

sec copy-skin
# Copy non-media skin files (layout/view definitions, configs, jars) up to 20 MB
# each and 1.5 GB in total, keeping the folder structure.
total=0
find "$SKIN" -xdev -type f 2>/dev/null \
 | grep -v -i -E '\.(png|jpg|jpeg|bmp|ttf|otf|wav|mp3|ogg|mp4)$' \
 | while read -r f; do
  size=$(wc -c <"$f" 2>/dev/null)
  [ -n "$size" ] || continue
  [ "$size" -lt 20971520 ] || { echo "skip large $f $size"; continue; }
  total=$((total + size))
  [ "$total" -lt 1610612736 ] || { echo "total cap reached at $f"; break; }
  rel=${f#$SKIN/}
  mkdir -p "$OUT/skin/$(dirname "$rel")"
  cp -L "$f" "$OUT/skin/$rel" || echo "copy failed $f"
 done
du -sk "$OUT/skin"

sec aa-climate-mentions
# Files anywhere in the HMI resources/config that name the AA screen or climate bar.
find /vw/hmi/Resources /vw/hmi/config -xdev -type f -size -20480k 2>/dev/null \
 | grep -v -i -E '\.(png|jpg|jpeg|bmp|ttf|otf|wav|mp3|ogg|mp4)$' \
 | while read -r f; do
  if grep -q -i -e androidauto -e android_auto -e climatebar -e climate_bar "$f" 2>/dev/null; then
   echo "$f"
  fi
 done >"$OUT/mentions.txt"
cat "$OUT/mentions.txt"

sec hmi-config
ls -la /vw/hmi/config
find /vw/hmi/config -xdev -type f -size -2048k 2>/dev/null | while read -r f; do
 cp -L "$f" "$OUT/files/$(flat "$f")"
done

sec compositor-config
for f in /etc/xdg/weston/weston.ini /etc/weston.ini; do [ -f "$f" ] && { echo "--- $f"; cat "$f"; cp "$f" "$OUT/files/$(flat "$f")"; }; done
find /etc /lge/app_ro /lge/app_rw -xdev \( -iname '*layer*' -o -iname '*ivi*' -o -iname '*weston*' -o -iname '*compositor*' \) -type f -size -2048k 2>/dev/null \
 | while read -r f; do ls -la "$f"; cp "$f" "$OUT/files/$(flat "$f")"; done

sec display-manager
# Same read-only GET requests as the navigation probe. Wait up to 60 s.
i=0
while [ "$i" -lt 60 ]; do
 if curl -g -sS -m2 'http://[::1]:49600/displaymanagement/renderingSurfaces' >"$OUT/display/renderingSurfaces.json"; then
  [ -s "$OUT/display/renderingSurfaces.json" ] && break
 fi
 i=$((i+1)); sleep 1
done
echo "attempts=$i"
for ep in displays displayables layers renderingSurfaces; do
 curl -g -sS -m2 "http://[::1]:49600/displaymanagement/$ep" >"$OUT/display/$ep.json"
 echo "--- $ep rc=$? bytes=$(wc -c <"$OUT/display/$ep.json")"
done

sec done
sync
printf 'Probe complete. Nothing was installed or changed on the unit.\nSee SKINPROBE/out/probe.log\n' >"$USB/SKINPROBE/result.txt"
sync
sleep 2
sync
exit 0
