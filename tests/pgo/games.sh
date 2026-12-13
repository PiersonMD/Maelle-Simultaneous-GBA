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
