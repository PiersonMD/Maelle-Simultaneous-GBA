#!/bin/bash
# Builds build/hlebios-hw.gba for a real GBA: runs the test ROM in the JIT harness with the real BIOS, builds what it kept
# in as the expected results, then runs that ROM too, to check it still gives exactly those and to see its screen
# Usage: hardware.sh <folder with gba_bios.bin and the DS system files> [frames]
set -e
here=$(cd "$(dirname "$0")"; pwd); repo=$(cd "$here/../.."; pwd)
system=$(cd "$1"; pwd); frames=${2:-1700}
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-hlebios-hw.XXXXXX")
mkdir "$work/sys"; cp "$system"/*.bin "$work/sys/"
run() {
    cp "$1" "$work/$2.gba"
    JIT_TEST_GAME_BUILD="$work/build-$2" "$repo/tests/jit/game.sh" "$work/$2.gba" "$work/sys" "$frames" --modes interp \
        dump=203C000:4000:"$work/$2.bin" ppm="$work/$2.ppm" > "$work/$2.log" 2>&1
}
"$here/build.sh" > /dev/null
run "$here/build/hlebios.gba" plain
python3 -I - "$work/plain.bin" "$here/build/expected.bin" <<'PY'
import struct, sys
data = open(sys.argv[1], 'rb').read()
count = struct.unpack('<I', data[0x3FC8:0x3FCC])[0]
words = struct.unpack('<%dI' % count, data[:count * 4])
if 0x600DF00D not in words: sys.exit('the run with the real BIOS didn\'t finish')
open(sys.argv[2], 'wb').write(data[:count * 4])
print('%d expected results' % count)
PY
"$here/build.sh" "$here/build/expected.bin" > /dev/null
cp "$here/build/hlebios.gba" "$here/build/hlebios-hw.gba"
run "$here/build/hlebios-hw.gba" hw
python3 -I - "$work/hw.bin" "$here/build/expected.bin" <<'PY'
import struct, sys
data = open(sys.argv[1], 'rb').read()
count = struct.unpack('<I', data[0x3FC8:0x3FCC])[0]
expected = open(sys.argv[2], 'rb').read()
got, want = struct.unpack('<%dI' % count, data[:count * 4]), struct.unpack('<%dI' % (len(expected) // 4), expected)
section, start, same = None, 0, len(got) == len(want)
for i in range(min(len(got), len(want))):
    if want[i] >> 16 == 0x5EC7: section, start = want[i] & 0xFFFF, i
    if got[i] != want[i] and not (section == 15 and i > start): same = False # Times can move with the ROM's layout
if not same: sys.exit('the ROM with the results built in gives different ones')
print('the ROM with them built in gives the same results')
PY
"$here/build.sh" > /dev/null # Leave build/hlebios.gba without them, for compare.sh
echo "Built $here/build/hlebios-hw.gba; its screen in the harness: $work/hw.ppm"
