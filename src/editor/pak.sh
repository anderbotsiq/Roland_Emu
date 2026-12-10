#!/bin/sh
# The editor's files in one file, for a macOS plugin's bundle (Contents/Resources/editor.pak): each file's bytes and
# a NUL after them, in the order bundle.cmake -DPAK=1 numbered them.
#   sh pak.sh <out> <file>...
out=$1
shift
: > "$out.tmp" || exit 1
for f in "$@"; do
	cat "$f" >> "$out.tmp" || exit 1
	printf '\000' >> "$out.tmp" || exit 1
done
mv -f "$out.tmp" "$out"
