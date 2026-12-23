#!/bin/bash
# Puts the XV-3080 on a Zynthian: the checkout brought up to date, the plugin built there with its profile, its bundle
# its preset list and its place in the Zynthian's catalogue.  Run again it does only what is missing.  Nothing of the Zynthian's own is
# edited: the bundle goes to the plugins' folder, and the catalogue is written by the functions webconf itself uses
# (zynthian/catalogue.py).  What is replaced is kept in /root/backup-roland-xv/DATE first.
#
#   zynthian/install.sh [--no-update] [--rebuild] [--presets] [--no-restart] [--remove]
#
# --no-update   the checkout as it is, no git pull
# --rebuild     built again though nothing changed
# --presets     the list of patches made again though neither the ROMs nor the boards changed (after USER patches were)
#
# The SRX boards in $ROMS/srx (docs/zynthian.md, "Expansões") are read one at a time, each alone in slot E, for the list;
# a file that is not one, or whose patches the machine does not show, is left out and said so.
# --no-restart  the Zynthian's UI left running even where it must start again to see the change
# --remove      the bundle and the catalogue's entry taken away; the ROMs and nvram.bin stay
set -e -o pipefail

URI="https://github.com/anderbotsiq/roland-emu#xv3080"
BUNDLE=roland-xv3080.lv2
PLUGINS=/zynthian/zynthian-plugins/lv2
CONFIG=/zynthian/config
PRESETS=roland-xv3080-presets.lv2
DATA=/zynthian/zynthian-my-data/files/roland-xv
ROMS=$DATA/xv3080

say() { echo "==> $*"; }
fail() { echo "ERRO: $*" >&2; exit 1; }

# one line for all that the build is made of
sources() { { git ls-files -s -- src thirdparty CMakeLists.txt cmake tools/zynthian; git diff -- src CMakeLists.txt cmake tools/zynthian; } | sha1sum | cut -d' ' -f1; }

# one line for all that the list of patches is made of: the ROMs, the boards (config.ini) and what reads them
names_of() {
	{ find "$DATA" -type f ! -name "nvram.bin*" ! -name "painel.conf*" ! -name "placas.conf*" -printf '%P %s %T@\n' | sort; cat "$DATA/config.ini" 2>/dev/null || true
	  cat tools/zynthian/xv_names.c src/plugin/lv2/profile.c zynthian/gen_presets.py; } | sha1sum | cut -d' ' -f1
}

keep() {
	local to
	to=/root/backup-roland-xv/$(date +%F)/$(date +%H%M%S)
	mkdir -p "$to"
	cp -a "$CONFIG/engine_config.json" "$to/"
	cp -a /zynthian/zynthian-my-data/snapshots/last_state.zss "$to/" 2>/dev/null || true
	cp -a "$ROMS/nvram.bin" "$to/" 2>/dev/null || true
	[ -d "$PLUGINS/$BUNDLE" ] && cp -a "$PLUGINS/$BUNDLE" "$to/"
	[ -d "$PLUGINS/$PRESETS" ] && cp -a "$PLUGINS/$PRESETS" "$to/"
	say "Backup em $to"
}

catalogue() {
	# the UI's own environment: LV2_PATH, the folders, its Python
	( set +e; . "$CONFIG/zynthian_envars.sh" > /dev/null 2>&1; export ZYNTHIAN_CONFIG_DIR=$CONFIG
	  set -o pipefail
	  PYTHONPATH=/zynthian/zynthian-ui /zynthian/venv/bin/python3 zynthian/catalogue.py "$1" "$URI" 2>&1 |
		{ grep -v "libzynaudioplayer\|ZYNTHIAN_HOTPLUG_AUDIO" || true; } )
}

# the UI puts away what is open (last_state.zss) and starts again, by its own command
restart_ui() {
	if [ "$restart" = no ]; then
		say "A interface do Zynthian precisa reiniciar para ver a mudança (Admin > Restart UI)"
		return
	fi
	say "Reiniciando a interface do Zynthian (o que está aberto volta sozinho)"
	/zynthian/venv/bin/python3 - <<-'P'
		import socket
		s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
		path = b'/CUIA/RESTART_UI'
		s.sendto(path + b'\0' * (4 - len(path) % 4) + b',\0\0\0', ('127.0.0.1', 1370))
	P
}

# the Setlist's screen in the Main Menu (setlist/install.sh); it says 10 where the UI must start again to have it
setlist() {
	local r=0
	zynthian/setlist/install.sh "$@" || r=$?
	[ $r = 10 ] && { changed=yes; return 0; }
	[ $r = 0 ] || say "AVISO: o Setlist não foi instalado (erro $r); o resto segue"
}

main() {
	local update=yes rebuild=no remove=no changed=no presets=no
	restart=yes
	for a in "$@"; do
		case $a in
			--no-update) update=no ;;
			--rebuild) rebuild=yes ;;
			--presets) presets=yes ;;
			--no-restart) restart=no ;;
			--remove) remove=yes ;;
			*) fail "opção desconhecida: $a" ;;
		esac
	done
	local self
	self=$(readlink -f "$0")
	cd "$(dirname "$self")/.."
	[ "$(id -u)" = 0 ] || fail "rode como root"
	[ -d "$PLUGINS" ] && [ -f "$CONFIG/engine_config.json" ] || fail "isto não parece um Zynthian"

	if [ $remove = yes ]; then
		keep
		rm -rf "${PLUGINS:?}/$BUNDLE" "${PLUGINS:?}/$PRESETS"
		catalogue remove
		setlist --remove
		systemctl restart zynthian-webconf
		restart_ui
		say "Removido. As ROMs e a memória do XV-3080 ficaram em $ROMS"
		return
	fi

	if [ $update = yes ]; then
		say "Atualizando o código"
		local was
		was=$(git rev-parse HEAD)
		git pull -q --ff-only || fail "o git pull falhou: há mudanças locais ou não há internet (--no-update segue sem ele)"
		if [ "$(git rev-parse HEAD)" != "$was" ]; then
			git submodule update -q --init --recursive
			# this script may be another now
			exec "$self" "$@" --no-update
		fi
	fi

	# a fresh clone has the submodules' own submodules missing (quickdom's): a no-op where they are there
	git submodule update -q --init --recursive > /dev/null 2>&1 || fail "faltam submódulos e o git não conseguiu baixá-los"

	[ -n "$(find "$ROMS" -type f ! -name "nvram.bin*" 2>/dev/null | head -1)" ] || fail "as ROMs do XV-3080 não estão em $ROMS"
	local of=build-pgo/built-of
	if [ $rebuild = yes ] || [ ! -f "build-pgo/lv2/$BUNDLE/roland-xv3080.so" ] || [ "$(cat $of 2>/dev/null)" != "$(sources)" ]; then
		say "Compilando com o perfil de uso (uns 5 minutos; melhor não tocar enquanto isso)"
		local log
		log=$(mktemp)
		tools/zynthian/build_pgo.sh "$ROMS" build-pgo scemu_lv2 xv-names > "$log" 2>&1 || { tail -30 "$log"; fail "a compilação falhou: $log"; }
		rm -f "$log"
		sources > $of
	else
		say "Compilação em dia"
	fi

	[ "$(cat "$PLUGINS/$PRESETS/made-of" 2>/dev/null)" = "$(names_of)" ] || presets=yes
	if [ $presets = no ] && diff -rq "build-pgo/lv2/$BUNDLE" "$PLUGINS/$BUNDLE" > /dev/null 2>&1 && catalogue check; then
		say "XV-3080 já instalado e em dia"
		setlist
		[ $changed = yes ] && restart_ui
		return 0
	fi
	keep
	# the UI reads the ports once, as it starts: a new library alone needs no restart, the next chain takes it
	diff -q "build-pgo/lv2/$BUNDLE/roland-xv3080.ttl" "$PLUGINS/$BUNDLE/roland-xv3080.ttl" > /dev/null 2>&1 || changed=yes
	# whole or not at all, and a chain that plays keeps the library it has open
	rm -rf "$PLUGINS/../.$BUNDLE.new" "$PLUGINS/../.$BUNDLE.old"
	cp -r "build-pgo/lv2/$BUNDLE" "$PLUGINS/../.$BUNDLE.new"
	[ -d "$PLUGINS/$BUNDLE" ] && mv "$PLUGINS/$BUNDLE" "$PLUGINS/../.$BUNDLE.old"
	mv "$PLUGINS/../.$BUNDLE.new" "$PLUGINS/$BUNDLE"
	rm -rf "$PLUGINS/../.$BUNDLE.old"
	say "Plugin em $PLUGINS/$BUNDLE"
	if [ $presets = yes ]; then
		say "Lendo os nomes dos timbres na máquina (uns 2 minutos, e mais um pouco por placa SRX)"
		local names one number seen=" "
		names=$(mktemp)
		one=$(mktemp)
		nice build-pgo/xv-names "$DATA" > "$names" 2> "$names.log" || { tail -5 "$names.log"; fail "a leitura dos timbres falhou"; }
		for f in "$ROMS"/srx/*; do
			[ -f "$f" ] || continue
			if nice build-pgo/xv-names "$DATA" --placa "$f" > "$one" 2>> "$names.log"; then
				number=$(head -1 "$one" | cut -f2)
				if [[ "$seen" == *" $number "* ]]; then
					say "  $(basename "$f"): $number, que já está em outro arquivo: fica de fora"
				else
					seen="$seen$number "
					cat "$one" >> "$names"
					say "  $(basename "$f"): $number, $(grep -c . "$one") timbres"
				fi
			else
				say "  $(basename "$f"): não é uma placa SRX que o XV-3080 mostre por inteiro: fica de fora"
			fi
		done
		rm -f "$one"
		python3 zynthian/gen_presets.py "$names" "$PLUGINS/../.$PRESETS"
		rm -f "$names" "$names.log"
		names_of > "$PLUGINS/../.$PRESETS/made-of"
		rm -rf "${PLUGINS:?}/$PRESETS"
		mv "$PLUGINS/../.$PRESETS" "$PLUGINS/$PRESETS"
		changed=yes
	fi
	if ! catalogue check; then
		changed=yes
		catalogue add
		# webconf keeps the catalogue in memory, and would write its old one back
		systemctl restart zynthian-webconf
	else
		catalogue presets
	fi
	setlist                       # after the list of patches, which its first bank is made of
	if [ $changed = yes ]; then restart_ui; fi
	say "Pronto: Roland XV-3080, em MIDI Synth > Synth"
}

main "$@"
exit
