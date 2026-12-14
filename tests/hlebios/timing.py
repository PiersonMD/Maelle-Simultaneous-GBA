# Copyright 2026 michyprima
# What each result of the timing group (section 15) times, for compare.sh and results.py
TIMING = (['CpuSet 16-bit copy x1', 'CpuSet 16-bit copy x16', 'CpuSet 16-bit copy x256', 'CpuSet 32-bit copy x1',
    'CpuSet 32-bit copy x16', 'CpuSet 32-bit copy x256', 'CpuSet 16-bit fill x256', 'CpuSet 32-bit fill x256',
    'CpuFastSet copy x8', 'CpuFastSet copy x64', 'CpuFastSet copy x256', 'CpuFastSet fill x256']
    + ['Div %s' % d for d in ('100/7', '7FFFFFFF/1', '1/7FFFFFFF', '-87654321/3')]
    + ['DivArm %s' % d for d in ('100/7', '7FFFFFFF/1', '1/7FFFFFFF', '-87654321/3')]
    + ['Sqrt %s' % v for v in ('0', '16', '65536', '123456789', 'FFFFFFFF')]
    + ['ArcTan %s' % v for v in ('0', '2000', '-4000')]
    + ['ArcTan2 %s' % v for v in ('100,100', '-100,50', '0,100', '100,0', '-30,-200')]
    + ['BgAffineSet x1', 'BgAffineSet x5', 'ObjAffineSet x1', 'ObjAffineSet x5', 'BitUnPack 1->4 x16', 'BitUnPack 8->32 x64',
    'BitUnPack 2->8 x32', 'BitUnPack 4->16 x32']
    + ['%s %d/4' % (job, part) for job in ['LZ77 WRAM 0', 'LZ77 WRAM 1', 'LZ77 WRAM 2', 'LZ77 VRAM 0', 'LZ77 VRAM 1',
        'LZ77 VRAM 2', 'Huffman 0', 'Huffman 1', 'Huffman 2', 'RL WRAM 0', 'RL WRAM 1', 'RL VRAM 0', 'RL VRAM 1',
        'Diff8 WRAM', 'Diff8 VRAM', 'Diff16'] for part in (4, 3, 2, 1)]
    + ['MidiKey2Freq', 'GetBiosChecksum', 'SoundBias 200->0', 'SoundBias 0->200',
    'SoundBias at 200'])
TIMING_SECTION = 15

def timing_table(a, b, titles):
    # Rows of what each BIOS took and the ratio
    rows = ['%-24s %10s %10s  ratio' % ('', titles[0], titles[1])]
    for i, name in enumerate(TIMING):
        if i < len(a) and i < len(b):
            rows.append('%-24s %10d %10d  %.2f' % (name, a[i], b[i], b[i] / a[i] if a[i] else 0))
    return rows
