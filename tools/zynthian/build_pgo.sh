#!/bin/bash
# Builds on the Zynthian with a profile of the machine at work (PGO): first a build that counts, which plays the
# benchmark's songs, then the one to use, optimized by the counts.  The profile comes from the ROMs' own programs at
# play, so it is made on the device, for the device, and stays there, in the build folder.
#
#   tools/zynthian/build_pgo.sh ROMDIR [BUILDDIR [TARGET...]]
#
# BUILDDIR is build-pgo in the checkout, the targets scemu-bench, unless given.  About 10 minutes.
set -e -o pipefail
cd "$(dirname "$0")/../.."
roms=${1:?the folder with the XV-3080 ROMs}
build=${2:-build-pgo}
shift; [ $# -gt 0 ] && shift
targets=("${@:-scemu-bench}")
flags="-O3 -mcpu=native -DNDEBUG"

rm -rf "$build"
# the linker of Debian 12 (Oram) falls over the counting build; gold does not.  Debian 13 (Vangelis) has no gold, and its
# own linker builds it
linker=""
command -v ld.gold > /dev/null && linker="-fuse-ld=gold"
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_C_FLAGS_RELEASE="$flags -fprofile-generate -fprofile-update=atomic" \
	-DCMAKE_EXE_LINKER_FLAGS="$linker -fprofile-generate" > /dev/null
cmake --build "$build" --target scemu-bench -j4 > "$build/counting.log" 2>&1 || { tail -20 "$build/counting.log"; exit 1; }

songs=$(mktemp -d)
trap 'rm -rf "$songs"' EXIT
python3 tools/zynthian/make_bench_midi.py "$songs" > /dev/null
for song in heavy0 heavy1 heavy2 heavy3; do
	"$build/scemu-bench" "$roms" "$songs/$song.mid" --perform --parallel --seconds 12 > /dev/null
done
for song in light changes; do
	"$build/scemu-bench" "$roms" "$songs/$song.mid" --parallel --seconds 12 > /dev/null
done
echo "profiles: $(find "$build" -name '*.gcda' | wc -l)"

cmake -S . -B "$build" \
	-DCMAKE_C_FLAGS_RELEASE="$flags -fprofile-use -fprofile-correction -fprofile-partial-training -Wno-missing-profile -Wno-coverage-mismatch" \
	-DCMAKE_EXE_LINKER_FLAGS="" > /dev/null
# the bench again too, though not asked for: the counting one left there runs five times slower, and looks like the real one
[[ " ${targets[*]} " == *" scemu-bench "* ]] || targets+=(scemu-bench)
cmake --build "$build" --target "${targets[@]}" -j4 > "$build/build.log" 2>&1 || { tail -20 "$build/build.log"; exit 1; }
echo "built in $build: ${targets[*]}"
