#!/bin/bash
# Copyright 2026 michyprima
# Runs every ROM in a folder with the interpreter and generated code, with fast timing and every instruction checked as
# the console's JIT self-test does, in DS and in DSi mode, and lists the ones where they part, see README.md
# Usage: selftest.sh <folder of .nds ROMs> <folder with the system files> [frames] [workers]
here=$(cd "$(dirname "$0")"; pwd)
roms=$(cd "$1"; pwd); cfg=$(cd "$2"; pwd); frames=${3:-1500}; workers=${4:-8}
base=${JIT_TEST_BUILD:-${TMPDIR:-/tmp}/maelle-jit-test}
out=$base-selftest
rm -rf "$out"; mkdir -p "$out/logs"
[ -e "$cfg/nand.bin" ] || echo "no nand.bin in $cfg, so DSi mode won't start"

# One job per ROM and mode, taken from a shared queue by each worker, which has its own build folder for game.sh
for mode in ds dsi; do
    for rom in "$roms"/*.nds; do echo "$mode|$rom"; done
done > "$out/queue"
echo "$(wc -l < "$out/queue" | tr -d ' ') runs of $frames frames on $workers workers"
worker() {
    while true; do
        until mkdir "$out/lock" 2> /dev/null; do sleep 0.1; done
        job=$(head -1 "$out/queue"); [ -z "$job" ] || sed -i '' 1d "$out/queue"
        rmdir "$out/lock"
        [ -n "$job" ] || break
        mode=${job%%|*}; rom=${job#*|}
        name=$(basename "$rom" .nds | tr -c 'A-Za-z0-9\n' _)
        log="$out/logs/$mode-$name.log"
        opts=(fast selftest frameskip=5 press=60); [ "$mode" = ds ] || opts+=(dsi)
        JIT_TEST_GAME_BUILD=$base-selftest-$1 "$here/game.sh" "$rom" "$cfg" "$frames" --modes "interp native" "${opts[@]}" \
            > "$log" 2>&1
        if grep -q "^native matches interp over $frames frames" "$log"; then result=matches
        elif grep -q "^native differs" "$log"; then result="differs: $(grep -A2 '^native differs' "$log" | sed -n 3p | cut -f1)"
        else result="didn't finish"; fi
        echo "$mode $(basename "$rom"): $result" | tee -a "$out/results.txt"
    done
}
for w in $(seq 1 "$workers"); do worker "$w" & done
wait
bad=$(grep -vc ': matches$' "$out/results.txt")
echo "$(grep -c ': matches$' "$out/results.txt") match, $bad don't; logs are in $out/logs"
[ "$bad" = 0 ]
