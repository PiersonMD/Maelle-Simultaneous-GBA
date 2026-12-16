#!/bin/bash
# Makes the profiles in pgo/ that console builds use (see the Makefile): runs games.sh's games with the core built for the
# console in the JIT harness, counting how often each part of it runs, then keeps the core files' counts
# Usage: generate.sh <ROM folder> <folder with the system files>
# About 3.5 minutes on 16 cores; check.sh then checks that the profiles don't change what the games do
set -e
roms=$(cd "$1"; pwd); system=$(cd "$2"; pwd)
. "$(dirname "$0")/games.sh"
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-pgo.XXXXXX")
mkdir "$work/raw" "$work/pgo"

# One build counting, cut into stretches (see games.sh) that add their counts to the same files, writing them in turn
# (see game.cpp); the build's own run of nothing counts too, so its counts go
echo "Building"
JIT_GUEST_CFLAGS="-DPGO_GEN -DPGO_LOCK=\"$work/lock\" -fprofile-generate=$work/raw -fprofile-update=single" \
    JIT_TEST_LDFLAGS=-fprofile-generate build "$work/build"
rm -rf "$work/raw"; mkdir "$work/raw"
echo "Writing the states"
states "$work/build" "$work/states" "dsi fast worker3d threads"
echo "Profiling ${#games[@]} runs in stretches of $stretch frames"
if ! stretches "$work/states" "dsi fast worker3d threads" "$work/build"; then
    for d in "$work"/build/runs/*; do grep -q '^ram' "$d/out.txt" || { tail -5 "$d/err.txt"; echo "a run failed, see $d"; }; done
    exit 1
fi

# Only games.sh's files, named after their source
for f in "$work/raw/$prefix#"*.gcda; do
    base=$(basename "${f##*#}" .gcda)
    [[ " ${keep[*]} " != *" $base "* ]] || cp "$f" "$work/pgo/$base.gcda"
done
[ -n "$(ls "$work/pgo")" ] || { echo "no profiles were written"; exit 1; }
${DEVKITPPC:-${DEVKITPRO:-/opt/devkitpro}/devkitPPC}/bin/powerpc-eabi-g++ -dumpfullversion > "$work/pgo/compiler.txt"
rm -rf "$repo/pgo"
mv "$work/pgo" "$repo/pgo"
rm -rf "$work"
echo "$(ls "$repo/pgo" | grep -c gcda) profiles in pgo/, made with GCC $(cat "$repo/pgo/compiler.txt")"
