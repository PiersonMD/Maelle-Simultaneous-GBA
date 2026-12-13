#!/bin/bash
# Makes the profiles in pgo/ that console builds use (see the Makefile): runs games.sh's games with the core built for the
# console in the JIT harness, counting how often each part of it runs, then keeps the core files' counts
# Usage: generate.sh <ROM folder> <folder with the system files>
# About 8-10 minutes; check.sh then checks that the profiles don't change what the games do
set -e
roms=$(cd "$1"; pwd); system=$(cd "$2"; pwd)
. "$(dirname "$0")/games.sh"
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-pgo.XXXXXX")
mkdir "$work/raw" "$work/pgo"

# Each game in its own build, all at once; they add their counts to the same files, writing them in turn (see game.cpp)
run() {
    local n=$1 rom=$2 frames=$3 options=$4
    JIT_GUEST_CFLAGS="-DPGO_GEN -DPGO_LOCK=\"$work/lock\" -fprofile-generate=$work/raw -fprofile-update=single" \
        JIT_TEST_LDFLAGS=-fprofile-generate JIT_TEST_GAME_BUILD="$work/game$n" JIT_TEST_GCC_BUILD="$work/gcc$n" \
        "$repo/tests/jit/game.sh" "$roms/$rom" "$system" "$frames" --modes gcc-native dsi fast worker3d threads $options \
        > "$work/run$n.log" 2>&1
}
n=0; pids=()
for game in "${games[@]}"; do
    IFS='|' read -r rom frames options <<< "$game"
    echo "Profiling $rom"
    run $n "$rom" "$frames" "$options" & pids+=($!)
    n=$((n + 1))
done
failed=()
for i in "${!pids[@]}"; do wait "${pids[$i]}" || failed+=($i); done
for i in "${failed[@]}"; do tail -20 "$work/run$i.log"; echo "the run of ${games[$i]%%|*} failed, see $work/run$i.log"; done
[ ${#failed[@]} = 0 ] || exit 1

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
