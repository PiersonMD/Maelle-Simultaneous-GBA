#!/usr/bin/env python3
"""Compare manual resume sessions using the production renderer and pacing settings."""
from collections import Counter, defaultdict
from pathlib import Path
from statistics import mean
import struct
import sys

import pacing


def analyze(data):
    sessions, emu, flips, hz = pacing.parse(data, all_sessions=True)
    metadata, renders = defaultdict(dict), defaultdict(list)
    ms = lambda a, b: ((a-b) & pacing.MASK) * 1000 / hz
    render = None
    for kind, a, b, c in struct.iter_unpack('>4I', data):
        if kind == 60:
            metadata[a >> 24][a & 0xffffff] = (b, c)
        elif kind == 61:
            render = (a, b, c)
        elif kind == 15 and render:
            ticket, flags, wait = render
            renders[ticket >> 24].append((ticket & 0xffffff, flags, wait*1000/hz, a*1000/hz, c))
            render = None
    if not metadata:
        raise ValueError('No switch records yet')
    reports = []
    for s, frames in enumerate(emu, 1):
        m = metadata[s]
        if not m or not sessions[s]:
            continue
        mode = m[min(m)][0]
        scale = mode & 15
        print(f'Session {s} requested {scale}x, {len(frames)} frames, AA {mode >> 8}, '
              f'sync {mode>>5&1}, limiter {mode>>6&1}, hold {mode>>7&1}')
        # Skip the handoff and any partial final record. Keep the start and steady state separate.
        for lo, hi in ((5, 65), (65, min(len(frames), max(m)+1))):
            hi = min(hi, len(frames), max(m)+1)
            if hi-lo < 20:
                continue
            if any(i not in m or m[i][1] != frames[i][0] for i in range(lo, hi)):
                raise ValueError(f'Emulator records out of sync in session {s}')
            polls = [p for p in sessions[s] if lo <= p.index < hi]
            fresh = [p for p in polls if p.frame != pacing.MASK]
            if len(fresh) < 2:
                continue
            ids = sum(max(0,b.frame-a.frame-1) for a,b in zip(fresh,fresh[1:]))
            matched = [(a, b, ms(flips[b.swap], flips[a.swap])) for a,b in zip(fresh,fresh[1:])
                       if a.swap in flips and b.swap in flips]
            times = [t for _,_,t in matched]
            periods = [ms(frames[i][0], frames[i-1][0]) for i in range(lo,hi)]
            work = [ms(frames[i][0], frames[i-1][1]) for i in range(lo,hi)]
            depth = Counter((p.flags>>4)&3 for p in polls)
            catch = sum(bool(m[i][0] & 16) for i in range(lo,hi))
            waits = [ms(p.last,p.first) for p in polls if p.flags & 8]
            r = [row for row in renders[s] if lo <= row[0] < hi]
            print(f'  {lo}-{hi-1}: {1000/mean(periods):.2f} emu FPS, work {mean(work):.2f} ms, '
                  f'audio catch-up {catch}/{len(work)}, >16.7 ms work {sum(v>16.7 for v in work)}')
            print(f'    {pacing.intervals(times)}, >25 ms {sum(t>25 for t in times)}, missing {len(fresh)-1-len(times)}')
            misses = [(a,b) for a,b,t in matched if t > 25]
            if misses:
                first, last = misses[0][0], misses[-1][1]
                # Pickup indices can lag the core. Use the actual flip clock, relative to session start.
                seconds = lambda p: ms(flips[p.swap], frames[0][0])/1000
                print(f'    First/last missed refresh near {seconds(first):.2f}/{seconds(last):.2f} s, '
                      f'pickup indices {first.index}/{last.index}')
            print(f'    UI scales {dict(Counter(p.flags&7 for p in polls))}, depth 0/1/2 '
                  f'{depth[0]}/{depth[1]}/{depth[2]}, waits {len(waits)} max {max(waits,default=0):.2f} ms, '
                  f'empty {len(polls)-len(fresh)}, skipped {ids}')
            if r:
                print(f'    {len(r)} renders, scales {dict(Counter(x[1]&7 for x in r))}, '
                      f'MSAA/tiled/early/reused', *(sum(bool(x[1]&bit) for x in r) for bit in (8,16,32,64)),
                      f'polys {mean(x[4] for x in r):.0f}, render {mean(x[3] for x in r):.2f} ms, '
                      f'GPU wait {mean(x[2] for x in r):.2f} ms')
            reports.append((s,scale,lo,ids,times,catch,r))
    return reports


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: switches.py switches.bin')
    try:
        analyze(Path(sys.argv[1]).read_bytes())
    except ValueError as exc:
        sys.exit(str(exc))
