#!/usr/bin/env bash
# Aplica os patches de patches/<submodulo>/*.patch nos submódulos em thirdparty/<submodulo>.
# Idempotente: um patch que já está aplicado é pulado.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
shopt -s nullglob
for dir in patches/*/; do
	sub="${dir%/}"
	sub="${sub#patches/}"
	target="thirdparty/$sub"
	if [ ! -d "$target" ]; then
		echo "bootstrap: $target não existe (git submodule update --init --recursive)" >&2
		exit 1
	fi
	for p in "$dir"*.patch; do
		if git -C "$target" apply --reverse --check "$root/$p" 2>/dev/null; then
			echo "bootstrap: já aplicado  $p"
		elif git -C "$target" apply --check "$root/$p"; then
			git -C "$target" apply "$root/$p"
			echo "bootstrap: aplicado     $p"
		else
			echo "bootstrap: FALHOU       $p" >&2
			exit 1
		fi
	done
done
echo "bootstrap: ok"
