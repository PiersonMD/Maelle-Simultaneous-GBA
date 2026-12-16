#!/bin/bash
# Checks that the profiles in pgo/ don't change what games.sh's games do: runs each with the core built for the console
# in the JIT harness without the profiles and with them, and compares the frames, sound and state each run prints
# Usage: check.sh <ROM folder> <folder with the system files>
# About 2.5 minutes on 16 cores
set -e
roms=$(cd "$1"; pwd); system=$(cd "$2"; pwd)
. "$(dirname "$0")/games.sh"
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-pgo-check.XXXXXX")

# The profiles under the names GCC looks for them by in the harness's build, as the Makefile does for console builds
mkdir "$work/use"
for f in "$repo"/pgo/*.gcda; do cp "$f" "$work/use/$prefix#$(basename "$f")"; done

# Both builds at once, then the stretches of both (see games.sh) from the same states, all at once
echo "Building"
build "$work/plain" & plain=$!
JIT_GUEST_CFLAGS="-fprofile-use=$work/use -fprofile-partial-training -Wno-missing-profile -Wno-error=coverage-mismatch" \
    build "$work/pgo" & pgo=$!
wait $plain; wait $pgo
echo "Writing the states"
states "$work/plain" "$work/states" "dsi fast"
echo "Running ${#games[@]} runs in stretches of $stretch frames, without the profiles and with them"
stretches "$work/states" "dsi fast" "$work/plain" "$work/pgo" || true

n=0; same=1
for game in "${games[@]}"; do
    IFS='|' read -r rom frames options <<< "$game"
    result=same; count=0
    for s in $(starts "$frames"); do
        a="$work/plain/runs/$n-$s/out.txt"; b="$work/pgo/runs/$n-$s/out.txt"
        if ! grep -q '^ram' "$a" || ! grep -q '^ram' "$b"; then
            result="a run failed, see $work/plain/runs/$n-$s and $work/pgo/runs/$n-$s"; break
        elif ! cmp -s "$a" "$b"; then result="DIFFERENT, see $a and $b"; break; fi
        count=$((count + $(awk -v s=$s '$1 == "frame" && $2 >= s' "$a" | wc -l)))
    done
    if [ "$result" = same ]; then echo "$rom: same ($count frames)"; else echo "$rom: $result"; same=0; fi
    n=$((n + 1))
done
[ $same = 1 ] && rm -rf "$work"
[ $same = 1 ]
