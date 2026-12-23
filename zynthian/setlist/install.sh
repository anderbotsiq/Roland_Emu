#!/bin/bash
# Puts the Setlist on a Zynthian (zynthian/install.sh runs this too).  No file of the Zynthian's is edited: its UI
# imports what is in the user's folder of drivers as it starts, and a systemd drop-in keeps that folder linked where the
# UI looks for it, also after an update.  Leaves 10 in $? where the UI must start again to see the change.
#
#   zynthian/setlist/install.sh [--remove]
set -e -o pipefail
HERE=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
TO=/usr/local/lib/roland-setlist
DRIVERS=/zynthian/zynthian-my-data/ctrldev
LINK=/zynthian/zynthian-ui/zyngine/ctrldev_user
DROP=/etc/systemd/system/zynthian.service.d/roland-setlist.conf
DATA=/zynthian/zynthian-my-data/setlists
say() { echo "==> Setlist: $*"; }

if [ "$1" = --remove ]; then
	[ -e "$TO" ] || [ -e "$DRIVERS/roland_setlist.py" ] || exit 0
	rm -rf "$TO" "$DRIVERS/roland_setlist.py" "$DROP"
	rmdir "$(dirname "$DROP")" 2>/dev/null || true
	systemctl daemon-reload
	say "removido; os setlists ficaram em $DATA"
	exit 10
fi

if ! python3 "$HERE/fits.py"; then
	say "AVISO: este Zynthian mudou e o Setlist não encaixa mais nele. Nada foi forçado: o Zynthian abre normalmente, sem o Setlist."
	exit 0
fi
[ -d "$DRIVERS" ] || { mkdir -p "$DRIVERS"; touch "$DRIVERS/__init__.py"; }

new=$(mktemp -d)
trap 'rm -rf "$new"' EXIT
cp -r "$HERE/rsetlist" "$HERE/fits.py" "$HERE/link.sh" "$new/"
find "$new" -name __pycache__ -prune -exec rm -rf {} +
gcc -std=gnu11 -O2 -Wall -shared -fPIC -o "$new/rsetlist/libsetlist.so" "$HERE/setlist.c" -ljack
chmod 755 "$new" "$new/link.sh"

drop="[Service]
ExecStartPre=-$TO/link.sh"
changed=no
if ! diff -rq -x __pycache__ "$new" "$TO" > /dev/null 2>&1; then
	rm -rf "$TO.old"
	[ ! -d "$TO" ] || mv "$TO" "$TO.old"
	cp -r "$new" "$TO"
	rm -rf "$TO.old"
	changed=yes
fi
cmp -s "$HERE/roland_setlist.py" "$DRIVERS/roland_setlist.py" || { cp "$HERE/roland_setlist.py" "$DRIVERS/"; changed=yes; }
if [ "$(cat "$DROP" 2>/dev/null)" != "$drop" ]; then
	mkdir -p "$(dirname "$DROP")"
	echo "$drop" > "$DROP"
	systemctl daemon-reload
	changed=yes
fi
[ -e "$LINK/roland_setlist.py" ] || changed=yes
"$TO/link.sh"
[ -e "$LINK/roland_setlist.py" ] || say "AVISO: $LINK é outra pasta, e não a do usuário: o Setlist não vai aparecer"
[ -e "$DATA/setlists.json" ] || ( cd "$TO" && python3 -m rsetlist.first )
if [ $changed = yes ]; then
	say "instalado (Main Menu > Setlist)"
	exit 10
fi
say "em dia"
