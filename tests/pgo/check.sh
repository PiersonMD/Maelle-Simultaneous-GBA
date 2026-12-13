#!/bin/bash
# Checks that the profiles in pgo/ don't change what games.sh's games do: runs each with the core built for the console
# in the JIT harness without the profiles and with them, and compares the frames, sound and state each run prints
# Usage: check.sh <ROM folder> <folder with the system files>
set -e
roms=$(cd "$1"; pwd); system=$(cd "$2"; pwd)
. "$(dirname "$0")/games.sh"
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-pgo-check.XXXXXX")

# The profiles under the names GCC looks for them by in the harness's build, as the Makefile does for console builds
mkdir "$work/use"
for f in "$repo"/pgo/*.gcda; do cp "$f" "$work/use/$prefix#$(basename "$f")"; done

# Both builds of each game at once, each in its own folder
run() {
    local rom=$1 frames=$2 options=$3 kind=$4 n=$5
    [ "$kind" = plain ] && unset JIT_GUEST_CFLAGS ||
        export JIT_GUEST_CFLAGS="-fprofile-use=$work/use -fprofile-partial-training -Wno-missing-profile -Wno-error=coverage-mismatch"
    JIT_TEST_GAME_BUILD="$work/$kind$n" JIT_TEST_GCC_BUILD="$work/$kind$n-gcc" "$repo/tests/jit/game.sh" "$roms/$rom" \
        "$system" "$frames" --modes gcc-native dsi fast $options > "$work/$kind$n.log" 2>&1
}
n=0; pids=()
for game in "${games[@]}"; do
    IFS='|' read -r rom frames options <<< "$game"
    for kind in plain pgo; do run "$rom" "$frames" "$options" $kind $n & pids+=($!); done
    n=$((n + 1))
done
for p in "${pids[@]}"; do wait "$p" || true; done

n=0; same=1
for game in "${games[@]}"; do
    IFS='|' read -r rom frames options <<< "$game"
    a="$work/plain$n/run-gcc-native/out.txt"; b="$work/pgo$n/run-gcc-native/out.txt"
    if [ ! -s "$a" ] || [ ! -s "$b" ]; then echo "$rom: a run failed, see $work/plain$n.log and $work/pgo$n.log"; same=0
    elif cmp -s "$a" "$b"; then echo "$rom: same ($(wc -l < "$a" | tr -d ' ') frames)"
    else echo "$rom: DIFFERENT, see $a and $b"; same=0; fi
    n=$((n + 1))
done
[ $same = 1 ] && rm -rf "$work"
[ $same = 1 ]
