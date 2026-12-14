#!/bin/bash
# Runs the DS BIOS test ROM with the real DS BIOSes and with the HLE BIOS in the JIT harness, then compares what each
# CPU kept
# Usage: compare.sh <folder with bios7.bin, bios9.bin and firmware.bin> [frames]
set -e
here=$(cd "$(dirname "$0")"; pwd); repo=$(cd "$here/../../.."; pwd)
system=$(cd "$1"; pwd); frames=${2:-120}
work=$(mktemp -d "${TMPDIR:-/tmp}/maelle-hlebios-ds.XXXXXX")
"$here/build.sh" > /dev/null
mkdir "$work/real" "$work/hle"
cp "$system/bios7.bin" "$system/bios9.bin" "$system/firmware.bin" "$work/real/"
cp "$system/firmware.bin" "$work/hle/"
for kind in real hle; do
    cp "$here/build/hlebios-ds.nds" "$work/$kind.nds"
    JIT_TEST_GAME_BUILD="$work/build-$kind" "$repo/tests/jit/game.sh" "$work/$kind.nds" "$work/$kind" "$frames" \
        --modes interp dump9=2200000:2000:"$work/$kind-9.bin" dump9=2300000:2000:"$work/$kind-7.bin" \
        > "$work/$kind.log" 2>&1 &
done
wait
python3 -I - "$work" <<'PY'
import struct, sys, os
work = sys.argv[1]; bad = 0
for cpu in ('9', '7'):
    real, hle = (struct.unpack('<2048I', open(os.path.join(work, '%s-%s.bin' % (k, cpu)), 'rb').read()) for k in ('real', 'hle'))
    count = real[0]
    done = 0 < count < 2048 and real[count - 1] == 0x600DF00D
    diff = [i for i in range(max(count, 1)) if real[i] != hle[i]]
    print('ARM%s: real BIOS kept %d words%s, %d differ' % (cpu, count, '' if done else ' (NOT FINISHED)', len(diff)))
    for i in diff[:40]:
        print('  word %4d (case %d variant %d field %d): real %08X  hle %08X' % (i, (i - 1) // 12 // 4, (i - 1) // 12 % 4, (i - 1) % 12, real[i], hle[i]))
    bad += len(diff) + (not done)
sys.exit(1 if bad else 0)
PY
