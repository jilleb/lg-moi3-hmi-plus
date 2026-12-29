#!/bin/sh
# Called after boot health, recovery and cluster checksum verification.
# SimpleNav pulls in the companion, never the reverse.
set -eu
cluster=${0%/*}
dir=/run/systemd/system
unit=hmiplus-cluster-overlays.service
for file in activate.py activate_overlays.py cluster-overlays.so; do
    [ -f "$cluster/$file" ] && [ ! -L "$cluster/$file" ] || exit 1
done
mkdir -p "$dir/simplenav.service.wants"
tmp=$(mktemp "$dir/.overlays.XXXXXX")
trap 'rm -f "$tmp"' EXIT
cat >"$tmp" <<EOF
[Unit]
Description=HMI+ phone cluster guidance filter
After=simplenav.service
Requisite=simplenav.service
PartOf=simplenav.service
[Service]
Type=simple
RuntimeDirectory=hmiplus-cluster-overlays
ExecStart=/usr/bin/python2.7 -E -s -B $cluster/activate_overlays.py
TimeoutStopSec=20s
EOF
chmod 644 "$tmp"
mv "$tmp" "$dir/$unit"
ln -sf "../$unit" "$dir/simplenav.service.wants/$unit"
systemctl daemon-reload
# A running or already queued receiver need not wait for another boot.
case $(systemctl show -p ActiveState simplenav.service) in
    ActiveState=active|ActiveState=activating) systemctl start --no-block "$unit" ;;
esac
