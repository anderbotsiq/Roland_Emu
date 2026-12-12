#!/bin/bash
# Instala (ou remove) o plugin SoundCarcass XV-3080 no seu usuário do Mac.
#
#   bash install-macos.sh            instala CLAP, VST3, AU (e o scgui.app em ~/Applications), e tira os plugins
#                                    XV-5080 e Fantom das versões até a 0.3.0, se estiverem instalados
#   bash install-macos.sh --remove   remove tudo o que este script instala (e o que as versões antigas instalavam)
#
# Roda NO MAC, a partir da pasta Roland_Emu que veio no zip. Não precisa de senha de administrador:
# tudo vai para ~/Library/Audio/Plug-Ins e ~/Applications. Não instala ROMs.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
plugins="$HOME/Library/Audio/Plug-Ins"
apps="$HOME/Applications"
names=("SoundCarcass XV-3080" "SoundCarcass XV-5080" "SoundCarcass Fantom FA-76")
# os que o pacote trazia até a v0.3.0 e não traz mais
old=("SoundCarcass XV-5080" "SoundCarcass Fantom FA-76")

say() { printf '%s\n' "$*"; }

if [ "$(uname -s)" != "Darwin" ]; then
	say "Este script é para macOS."
	exit 1
fi

if [ "${1:-}" = "--remove" ]; then
	for n in "${names[@]}"; do
		rm -rf "$plugins/CLAP/$n.clap" "$plugins/VST3/$n.vst3" "$plugins/Components/$n.component"
	done
	rm -rf "$apps/scgui.app"
	killall -9 AudioComponentRegistrar 2>/dev/null || true
	say "Removido. (Suas ROMs e configurações em ~/.mame/roms e ~/.config/scemu ficaram onde estavam.)"
	exit 0
fi

# copia um bundle, tira a quarentena do download e refaz a assinatura ad-hoc (sem ela o macOS recusa carregar)
put() {
	local src="$1" dir="$2" name
	name="$(basename "$src")"
	mkdir -p "$dir"
	rm -rf "$dir/$name"
	cp -R "$src" "$dir/"
	xattr -dr com.apple.quarantine "$dir/$name" 2>/dev/null || true
	codesign --force --deep --sign - "$dir/$name" >/dev/null 2>&1 || say "  (aviso: não consegui reassinar $name)"
	say "  ok  $dir/$name"
}

found=0
say "Instalando os plugins..."
shopt -s nullglob
for b in "$here"/CLAP/*.clap; do put "$b" "$plugins/CLAP"; found=1; done
for b in "$here"/VST3/*.vst3; do put "$b" "$plugins/VST3"; found=1; done
for b in "$here"/Components/*.component; do put "$b" "$plugins/Components"; found=1; done
if [ -d "$here/Apps/scgui.app" ]; then
	put "$here/Apps/scgui.app" "$apps"
fi
if [ "$found" = 0 ]; then
	say "Não achei os plugins ao lado deste script. Rode-o de dentro da pasta Roland_Emu do zip."
	exit 1
fi

# os plugins das versões antigas que este pacote não traz mais
removed=0
for n in "${old[@]}"; do
	for b in "$plugins/CLAP/$n.clap" "$plugins/VST3/$n.vst3" "$plugins/Components/$n.component"; do
		[ -e "$b" ] || continue
		# se o pacote o traz (uma compilação com mais modelos), ele acabou de ser instalado
		[ -e "$here/$(basename "$(dirname "$b")")/$(basename "$b")" ] && continue
		[ "$removed" = 0 ] && say "" && say "Removendo os plugins antigos que não fazem mais parte do pacote..."
		rm -rf "$b"
		removed=$((removed + 1))
		say "  removido  $b"
	done
done
[ "$removed" = 0 ] && say "" && say "Nenhum plugin antigo (XV-5080, Fantom) para remover."

# o macOS guarda uma lista de AUs; isto o obriga a ler os novos
killall -9 AudioComponentRegistrar 2>/dev/null || true

mkdir -p "$HOME/.mame/roms"

say ""
say "Pronto. Agora:"
say "  1. Coloque as ROMs em ~/.mame/roms (veja LEIA-ME.md, seção ROMs)."
say "     Para abrir a pasta:  open ~/.mame/roms"
say "  2. Abra o seu DAW e procure por 'SoundCarcass XV-3080' (fabricante 'SoundCarcass Mac')."
say "     Logic/GarageBand usam o AU; Reaper usa CLAP, VST3 ou AU; Ableton usa VST3 ou AU."
say "  3. Se o DAW não mostrar o plugin, peça a ele para reescanear (no Logic: reabrir;"
say "     o Gerenciador de Plug-ins pode precisar de 'Reset & Rescan')."
