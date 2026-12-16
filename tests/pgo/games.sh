# The runs generate.sh profiles and check.sh compares, sourced by both: the ROM's file name, how many frames, and the
# options for game.sh. Golden Sun's title screen, a Mario Kart DS race and Black 2's intro in DSi mode cover the JIT,
# the 3D geometry, DMA and the interpreter the way games use them on the console; the last run boots the DSi menu from
# the NAND in the system files folder and launches Black 2 from it (the cursor moves to the card with Left, then A),
# for the menu and the launch's map changes and card reads
games=(
    "Golden Sun - Dark Dawn (USA, Australia) (En,Es).nds|1000|press=60"
    "Mario Kart DS (USA, Australia) (En,Fr,De,Es,It).nds|2600|press=40"
    "Pokemon - Versione Nera 2 (Italy) (NDSi Enhanced).nds|1200|press=60"
    "Pokemon - Versione Nera 2 (Italy) (NDSi Enhanced).nds|2600|firmware keys=1250:0,1400:5,1440:5,1480:5,1520:5,1560:5,1600:5,1640:5,1680:5,1720:5,1760:5,1800:5,1840:5,1880:5,1920:5,1980:4,2100:0"
)

# The files built with profiles: the ones the runs spend nearly all their time in (99.5% of the counts on 2026-12-13).
# Profiles of files that barely ran have GCC build every path the runs missed for size, which only risks slowing other
# games down. Left out on purpose: the software 3D renderer, which the console only uses when the GPU renderer is off,
# so the harness's runs make it look hot; the sound mixer and 2D drawers, which ran slower with profiles; the JIT's
# PowerPC emitter; and ROM loading, which keeps ROMs where only the console can put them, so the harness builds
# different code for it
keep=(gpu interpreter cp15 gpu_3d jit memory core dma interpreter_transfer interpreter_alu ndma aes interpreter_branch
    hle_bios)

# Both scripts build the core against wut's own headers, as the console does, without the sound hook and frame log
# counters the console's normal builds don't have, so the profiles fit those builds, see tests/jit/guest/build.sh
export JIT_GUEST_WUT=1 JIT_GUEST_NOAUDIO=1
unset JIT_TEST_CFLAGS JIT_TEST_LDFLAGS JIT_GUEST_CFLAGS

# The name GCC gives the profile of each core file the harness builds, which it builds from tests/ (see build.sh)
here=$(cd "$(dirname "${BASH_SOURCE[0]}")"; pwd)
repo=$(cd "$here/../.."; pwd)
prefix=$(echo "$repo/tests" | tr / '#')

# Each run is cut into stretches of this many frames, run all at once: the Mac's build, running the JIT's code in Unicorn
# as game.sh's native mode does, which matches the console's build frame for frame, writes the states the stretches after
# the first start from, in a fraction of the time. Each of those starts lead frames early and only counts from its own
# first frame (game.cpp's countfrom=), leaving out loading the state and compiling the game's code again, which a whole
# run does once. The stretches then run the same frames as the whole runs, but for the DSi menu's, whose ARM9 timing
# drifts by a few cycles after a state loads there, from the code compiled again, launching Black 2 a little later; the
# profiles stay within 0.1% of the whole runs' in the console build's instructions (2026-12-16)
stretch=200 lead=30
cores=$(sysctl -n hw.ncpu 2>/dev/null || nproc)

# Builds the core for the console into $1/gcc and for the Mac into $1/mac, running nothing
build() {
    JIT_TEST_GAME_BUILD="$1/mac" JIT_TEST_GCC_BUILD="$1/gcc" "$repo/tests/jit/game.sh" - "$system" 0 \
        --modes "native gcc-native" > "$1.log" 2>&1 || { tail -20 "$1.log"; echo "the build failed, see $1.log"; return 1; }
}

# The frames run n's stretches start at
starts() { local s; for ((s = 0; s < $1; s += stretch)); do echo $s; done; }

# A folder to run a game in, as game.sh makes them, with a copy of the DSi's NAND that the run can write to
folder() {
    mkdir -p "$1"
    [ ! -e "$system/nand.bin" ] || cp -c "$system/nand.bin" "$1/nand.bin" 2>/dev/null || cp "$system/nand.bin" "$1/nand.bin"
}

# Writes the states the stretches after the first start from, lead frames before each, to $2/<n>.<frame> for run n of
# games, with the Mac's build in $1 and $3's options added
states() {
    local n=0 pids=() game rom frames options at
    mkdir -p "$2"
    for game in "${games[@]}"; do
        IFS='|' read -r rom frames options <<< "$game"
        at=$(starts "$frames" | tail -n +2 | while read s; do echo $((s - lead)); done | tr '\n' , | sed 's/,$//')
        if [ -n "$at" ]; then
            folder "$2/run$n"
            (cd "$2/run$n"; exec "$1/mac/game" "$system" "$roms/$rom" native $((${at##*,} + 1)) $options $3 \
                bestates="$2/$n:$at" > out.txt 2> err.txt) & pids+=($!)
        fi
        n=$((n + 1))
    done
    for p in "${pids[@]}"; do wait "$p" || { echo "writing the states failed, see $2/run*/err.txt"; return 1; }; done
}

# Runs every stretch of every run from the states in $1, with $2's options added, with the console's build in each
# folder given after them, in <folder>/runs/<n>-<frame>; as many at once as there are cores, the latest frames first,
# which are the heaviest (Mario Kart's race), so the last ones to finish are short
stretches() {
    local states=$1 extra=$2 n status=0 game rom frames options s to from b pids=() list=()
    shift 2
    for ((n = 0; n < ${#games[@]}; n++)); do
        IFS='|' read -r rom frames options <<< "${games[$n]}"
        for s in $(starts "$frames"); do list+=("$s $n"); done
    done
    while read -r s n; do
        IFS='|' read -r rom frames options <<< "${games[$n]}"
        to=$((s + stretch)); [ $to -le "$frames" ] || to=$frames
        from=(); [ "$s" = 0 ] || from=(from=$((s - lead)) statefile="$states/$n.$((s - lead))" countfrom=$s)
        for b in "$@"; do
            folder "$b/runs/$n-$s"
            (cd "$b/runs/$n-$s"; exec "$b/gcc/host" "$b/gcc/guest.elf" "$system" "$roms/$rom" native $to $options $extra \
                "${from[@]}" > out.txt 2> err.txt) & pids+=($!)
            while [ "$(jobs -rp | wc -l)" -ge "$cores" ]; do sleep 0.2; done
        done
    done < <(printf '%s\n' "${list[@]}" | sort -k1,1nr -k2,2n)
    for b in "${pids[@]}"; do wait "$b" || status=1; done
    return $status
}
