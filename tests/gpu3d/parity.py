#!/usr/bin/env python3
"""Compare stock and hold with speculative clears at 2x, 3x and 4x MSAA."""
from pathlib import Path
import struct
import sys

import pacing
from parity_build import WARM, BLOCK, COUNT, PHASE, END


def analyze(data):
    session, polls, emu, flips, hz = pacing.parse(data, parity=True)
    if len(emu) < END or polls[-1].index < END - 10:
        raise ValueError(f'Incomplete session {session}: {len(emu)}/{END} frames')
    print(f'Session {session}, {len(emu)} frames')
    renders = [(ticket & 0xffffff, mode, flags)
               for kind, ticket, mode, flags in struct.iter_unpack('>4I', data)
               if kind == 51 and ticket >> 24 == session]
    results = {}
    for scale in (2, 3, 4):
        start = (scale - 2) * PHASE + WARM
        print(f'\n{scale}x MSAA')
        for block in range(COUNT):
            lo = start + block * BLOCK
            rows = [(mode, flags) for i, mode, flags in renders if lo + 10 <= i < lo + BLOCK - 10]
            trial = block in (1, 2)
            if not rows or any((mode & 255) != scale or (flags & 1) != trial for mode, flags in rows):
                raise ValueError(f'Wrong scale, trial or missing render data in block {block}')
            active = sum(mode == scale + 256 for mode, _ in rows)
            if not active:
                raise ValueError(f'No active MSAA in block {block}')
            issued = sum(bool(flags & 4) for _, flags in rows)
            reused = sum(bool(flags & 2) for _, flags in rows)
            if not trial and (issued or reused):
                raise ValueError('Preclear active in control')
            print(f'  {"ABBA"[block]} MSAA {active}/{len(rows)}, issued {issued}, reused {reused}')
        groups = pacing.report(polls, emu, flips, hz, start=start, length=BLOCK, count=COUNT,
                               trial_name='Hold + preclear')
        for label, group in zip(('Control', 'Trial'), groups):
            times = group['flip']
            if not times:
                raise ValueError('No matched flips')
            # At 2x a missed refresh matters even if it stays below 41.7 ms.
            bins = [sum(t <= limit for t in times) for limit in (25, 41.7, 58.4)]
            print(f'  {label} refresh intervals 1/2/3/4+: '
                  f'{bins[0]}/{bins[1]-bins[0]}/{bins[2]-bins[1]}/{len(times)-bins[2]}')
        results[scale] = groups
    return results


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: parity.py parity.bin')
    try:
        analyze(Path(sys.argv[1]).read_bytes())
    except ValueError as exc:
        sys.exit(str(exc))
