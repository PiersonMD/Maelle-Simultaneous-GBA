#!/usr/bin/env python3
# Copyright 2026 michyprima
# Lists how the results a real GBA saved (the flashcart's .sav of build/hlebios-hw.gba) differ from the ones built in
# Usage: results.py <save file> [expected results, build/expected.bin by default] [all]
import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from timing import TIMING_SECTION, timing_table

names = ['boot', 'MidiKey2Freq', 'GetBiosChecksum', 'Halt and waits', 'math', 'CpuSet/CpuFastSet', 'affine',
    'BitUnPack', 'decompression', 'SoundBias', 'RegisterRamReset', 'sound', 'SoftReset to ROM', 'SoftReset to RAM', 'serial', 'timing']
args = [a for a in sys.argv[1:] if a != 'all']
show_all = 'all' in sys.argv[1:]
save = open(args[0], 'rb').read()
if save[:4] != b'MBIO':
    sys.exit('not a save from the test ROM (no MBIO header)')
count = struct.unpack('<I', save[4:8])[0]
real = struct.unpack('<%dI' % count, save[8:8 + count * 4])
expected_path = args[1] if len(args) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'build', 'expected.bin')
data = open(expected_path, 'rb').read()
expected = struct.unpack('<%dI' % (len(data) // 4), data)
print('%d results from the GBA, %d expected' % (count, len(expected)))

section, start, differ = None, 0, 0
timing_gba, timing_expected = [], []
for i in range(max(count, len(expected))):
    r = real[i] if i < count else None
    e = expected[i] if i < len(expected) else None
    if e is not None and e >> 16 == 0x5EC7:
        section, start = e & 0xFFFF, i
    if section == TIMING_SECTION and i > start and r is not None and e is not None:
        # Times aren't expected to match: they're listed after the differences
        timing_gba.append(r), timing_expected.append(e)
        continue
    if r == e and not show_all:
        continue
    differ += r != e
    name = names[section] if section is not None and section < len(names) else '?'
    print('%s %4d  %s +%d: GBA %s  expected %s' % ('!' if r != e else ' ', i, name, i - start,
        '--------' if r is None else '%08X' % r, '--------' if e is None else '%08X' % e))
if timing_gba:
    print('\n'.join(timing_table(timing_expected, timing_gba, ('Maelle', 'GBA'))))
print('%d differ' % differ)
if differ:
    print('GetBiosChecksum +1 is expected to differ on a GBA or GBA SP: BAAE187F there, BAAE1880 from a DS\'s GBA BIOS')
