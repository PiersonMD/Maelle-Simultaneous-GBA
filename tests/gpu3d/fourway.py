#!/usr/bin/env python3
"""Measure hold and speculative clear separately in the 4x MSAA trial."""
from bisect import bisect_left
from collections import Counter
from pathlib import Path
from statistics import mean, median
import struct
import sys

from fourway_build import ORDER, START, BLOCK, EDGE, END
import pacing

NAMES = ('stock', 'hold', 'preclear', 'both')
GPU_MS = 27000


def analyze(data):
    session, polls, emu, flips, hz = pacing.parse(data, parity=True)
    if len(emu) < END or polls[-1].index < END - EDGE:
        raise ValueError(f'Incomplete session {session}: {len(emu)}/{END} frames')
    print(f'Session {session}, {len(emu)} frames')
    starts, ends, stats = [], [], []
    for kind, a, b, c in struct.iter_unpack('>4I', data):
        if kind == 52:
            starts.append((a << 32) | b)
        elif kind in (53, 54, 55, 56) and a >> 24 == session:
            index = a & 0xffffff
            stamp = (b << 32) | c
            if kind == 53:
                stats.append((index, b, c))
            elif kind == 55:
                ends.append((index, stamp))
            else:
                starts.append(stamp)
    starts.sort()
    gaps = []
    for index, end in ends:
        j = bisect_left(starts, end)
        if j < len(starts) and 0 < end and starts[j] - end < 100 * GPU_MS:
            gaps.append((index, (starts[j] - end) / GPU_MS))

    ms = lambda a, b: ((a - b) & pacing.MASK) * 1000 / hz
    rounds = []
    print('Block  emuFPS freshHz skips 3+refresh missing depth0/1/2 held clears issued/reused gapMeanMs')
    for block, label in enumerate(ORDER):
        if block % 4 == 0:
            rounds.append({})
        mode = ord(label) - ord('A')
        lo = START + block * BLOCK + EDGE
        hi = lo + BLOCK - 2*EDGE
        rows = [p for p in polls if lo <= p.index < hi]
        r = [(config, flags) for i, config, flags in stats if lo <= i < hi]
        if not rows or rows[0].index > lo+5 or rows[-1].index < hi-6 or any(
                p.flags & 3 != mode or p.flags >> 4 > 2 or not (p.flags & 8) for p in rows):
            raise ValueError(f'Bad or incomplete pickup data in block {block+1}')
        if any((b.swap-a.swap) & pacing.MASK != 1 for a,b in zip(rows, rows[1:])):
            raise ValueError(f'Dropped swaps in block {block+1}')
        if not r or any(config != 0x104 or flags & 3 != mode for config, flags in r):
            raise ValueError(f'Wrong renderer mode or inactive 4x MSAA in block {block+1}')
        issued = sum(bool(flags & 8) for _, flags in r)
        reused = sum(bool(flags & 4) for _, flags in r)
        held = sum(bool(p.flags & 4) for p in rows)
        if (held and not mode & 1) or ((issued or reused) and not mode & 2):
            raise ValueError(f'Unexpected treatment in block {block+1}')
        depths = Counter(p.flags >> 4 for p in rows)
        fresh = [p for p in rows if p.frame != pacing.MASK]
        pairs = list(zip(fresh, fresh[1:]))
        if any(b.frame <= a.frame for a,b in pairs):
            raise ValueError('Non-monotonic frame IDs')
        skips = sum(b.frame-a.frame-1 for a,b in pairs)
        intervals = [ms(flips[b.swap], flips[a.swap]) for a,b in pairs if a.swap in flips and b.swap in flips]
        if not intervals or min(intervals) <= 0:
            raise ValueError('Invalid flip timestamps')
        missing = len(pairs) - len(intervals)
        idle = [gap for i,gap in gaps if lo <= i < hi]
        if not idle or len(idle) != len(r):
            raise ValueError(f'Incomplete GPU stamps in block {block+1}')
        period = ms(emu[hi-1][0], emu[lo-1][0]) / (hi-lo)
        work = mean(ms(emu[i][0], emu[i-1][1]) for i in range(lo,hi))
        tail = sum(t > 41.7 for t in intervals)
        rate = 1000/mean(intervals)
        print(f'{block+1:2} {label} {1000/period:8.2f} {rate:7.2f} {skips:5} {tail:9} {missing:7} '
              f'{depths[0]:3}/{depths[1]:3}/{depths[2]:3} {held:4} {issued:4}/{reused:4} {mean(idle):9.3f}')
        rounds[-1][label] = dict(period=period, emu=1000/period, work=work, fresh=rate, skips=skips,
            tail=100*tail/len(intervals), intervals=intervals, missing=missing, depths=depths, held=held,
            empty=len(rows)-len(fresh), issued=issued, reused=reused, gaps=idle)
    for label, name in zip('ABCD', NAMES):
        group = [row[label] for row in rounds]
        total = lambda key: sum(x[key] for x in group)
        times = [t for x in group for t in x['intervals']]
        idle = [t for x in group for t in x['gaps']]
        depth = sum((x['depths'] for x in group), Counter())
        bins = Counter(max(1, min(4, round(t/16.68))) for t in times)
        print(f'{label} {name}: {1000/mean(x["period"] for x in group):.2f} emu FPS, '
              f'{total("work")/len(group):.3f} ms work, {total("skips")} skips, {total("missing")} missing flips')
        print('  Fresh flips', pacing.intervals(times), '1/2/3/4+ refreshes', *(bins[i] for i in range(1,5)))
        print('  Depth 0/1/2', *(depth[i] for i in range(3)), 'held', total('held'), 'empty swaps', total('empty'))
        print(f'  Clears issued/reused {total("issued")}/{total("reused")}, GPU gap mean {mean(idle):.3f} ms, '
              f'median {median(idle):.3f}, >1 ms {sum(t>1 for t in idle)}/{len(idle)}')
    print('Paired changes per round (mean of four, range, positive count)')
    for a,b in ('AB','CD','AC','BD','AD'):
        print(f'{b}-{a}', end='')
        for key in ('emu','fresh','skips','tail'):
            v = [row[b][key]-row[a][key] for row in rounds]
            print(f'  {key} {mean(v):+.2f} [{min(v):+.2f},{max(v):+.2f}] {sum(t>0 for t in v)}/4', end='')
        print()
    return rounds


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: fourway.py fourway.bin')
    try:
        analyze(Path(sys.argv[1]).read_bytes())
    except ValueError as exc:
        sys.exit(str(exc))
