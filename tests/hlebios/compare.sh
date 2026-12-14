#!/bin/bash
# Runs the GBA BIOS test ROM with the real BIOS and with the HLE BIOS in the JIT harness, then compares what each kept
# Usage: compare.sh <folder with gba_bios.bin and the DS system files> [frames]
set -e
here=$(cd "$(dirname "$0")"; pwd); repo=$(cd "$here/../.."; pwd)
system=$(cd "$1"; pwd); frames=${2:-600}
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-hlebios.XXXXXX")
"$here/build.sh" > /dev/null
mkdir "$work/real" "$work/hle"
cp "$system"/*.bin "$work/real/"
for f in "$system"/*.bin; do [ "$(basename "$f")" = gba_bios.bin ] || cp "$f" "$work/hle/"; done
for kind in real hle; do
    cp "$here/build/hlebios.gba" "$work/$kind.gba"
    JIT_TEST_GAME_BUILD="$work/build-$kind" "$repo/tests/jit/game.sh" "$work/$kind.gba" "$work/$kind" "$frames" \
        --modes interp dump=203C000:4000:"$work/$kind.bin" > "$work/$kind.log" 2>&1 &
done
wait
python3 -I - "$work/real.bin" "$work/hle.bin" "$here" <<'PY'
import struct, sys
sys.path.insert(0, sys.argv[3])
from timing import TIMING_SECTION, timing_table
real, hle = (struct.unpack('<4096I', open(f, 'rb').read()) for f in sys.argv[1:3])
count = struct.unpack('<I', open(sys.argv[1], 'rb').read()[0x3FC8:0x3FCC])[0]
done = 0x600DF00D in real[:count]
print('real BIOS kept %d words%s' % (count, '' if done else ', NOT FINISHED'))
names = ['boot', 'MidiKey2Freq', 'GetBiosChecksum', 'Halt', 'math', 'CpuSet/CpuFastSet', 'affine', 'BitUnPack',
    'decompression', 'SoundBias', 'RegisterRamReset', 'sound', 'SoftReset to ROM', 'SoftReset to RAM', 'serial', 'timing']
section, start, where = None, 0, []
for i in range(count):
    if real[i] >> 16 == 0x5EC7: section, start = real[i] & 0xFFFF, i
    where.append((section, i - start))
timing = [i for i in range(count) if where[i][0] == TIMING_SECTION and where[i][1] > 0]
print('\n'.join(timing_table([real[i] for i in timing], [hle[i] for i in timing], ('real', 'HLE'))))
diff = [i for i in range(count) if real[i] != hle[i] and i not in timing]
for i in diff[:80]:
    s, o = where[i]
    print('word %4d, %s +%d: real %08X  hle %08X' % (i, names[s] if s is not None and s < len(names) else '?', o, real[i], hle[i]))
print('%d words differ' % len(diff))
sys.exit(1 if diff or not done else 0)
PY
