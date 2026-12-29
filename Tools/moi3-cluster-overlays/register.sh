#!/bin/sh
# Called by boot-register.sh after release, recovery and cluster checksum gates.
# Never start or restart simplenav: its factory failure policy reboots the unit.
set -eu
cluster=${0%/*}
unit=simplenav.service
receiver=/lge/app_rw/smartlink/simplenav/simplenav
library=$cluster/cluster-overlays.so
[ -f "$library" ] && [ ! -L "$library" ] && [ ! -L "$receiver" ] || exit 0
[ "$(systemctl show -p ActiveState "$unit")" = ActiveState=inactive ] || exit 0
environment=$(systemctl show -p Environment "$unit")
case "$environment" in *LD_PRELOAD=*) exit 0;; esac

# Same service and read/dispatch ABI on MU1940, MU1988 and MU1989.
# Accept stock and the sealed v1.3/v1.31 empty-route fixes only.
service=$(sha256sum "/lib/systemd/system/$unit")
[ "${service%% *}" = 79522413e01fa7bf7507d4fe970193a43e39fdd39547929ecb73ac686e9f7b5c ] || exit 0
digest=$(sha256sum "$receiver")
case "${digest%% *}" in
    925fe647edd907f6efda22a3920f46857e2cdfc114386ec9afc76b6074742db6|\
    e4af71cc97aee5167be6afde83d93bb2c34a10eb49232ece3bf9a7fa6cf12c64|\
    1965ee420c69ea0d251950b274de76183c38faf170af6f01af170ff229d065c7|\
    f75f8f1926d88e5945e25556a3af661367e31bbb07d6c2611b8ccb773b5cb1cd|\
    834fba2efd5e8e93e68414447518d1291ec4cc848fb404453f4b230ab5414425|\
    b30a3180126b618a23ee2069d681b5f1b957ca1d95824ef7ec63d39c7f89795a|\
    8804a66fb365e6a8fbc8672cc3b99905f6d5edfb6260d3f98b2085746d385ff8) ;;
    *) echo 'Cluster overlays: unknown SimpleNav, keeping factory guidance'; exit 0;;
esac

dir=/run/systemd/system/$unit.d
mkdir -p "$dir"
[ ! -L "$dir" ] || exit 0
file=$dir/87-hmiplus-cluster-overlays.conf
tmp=$(mktemp "$dir/.overlays.XXXXXX")
trap 'rm -f "$tmp"' EXIT
printf '%s\n' '[Service]' 'RuntimeDirectory=hmiplus-cluster-overlays' \
    "Environment=LD_PRELOAD=$library" >"$tmp"
chmod 644 "$tmp"
ln "$tmp" "$file" || exit 0
systemctl daemon-reload || { rm -f "$file"; exit 1; }
