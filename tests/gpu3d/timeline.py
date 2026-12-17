#!/usr/bin/env python3
"""Report GPU time per UI step and how 3D renders line up with UI work, from a --timeline build's timeline.bin."""
import bisect
from collections import defaultdict
from pathlib import Path
from statistics import mean, median
import struct
import sys

MASK = 0xffffffff
# GX2GetGPUSystemClock gives the GPU's core clock (550 MHz). The stamps count at 27 MHz, which matches the
# CPU's own pickup intervals on the console.
STAMP_HZ = 27_000_000
START, BLOCK, COUNT, EDGE = 120, 450, 8, 10
# Heartbeat slots used as lap points, in the order a UI frame reaches them
# (HB_UI_GPU_PRIOR_US = 109 in src/core/heartbeat.h; check with a host build of the enum if it moves)
SLOTS = dict(zip(range(109, 118), ('prior', 'clear', 'compose', 'frames', 'screens TV', 'screens GamePad', 'rest',
                                   'copy TV', 'copy GamePad + swap')))


def swap64(value):
    return int.from_bytes(value.to_bytes(8, 'big'), 'little')


def parse(data, slots=None):
    if not data or len(data) % 16:
        raise ValueError('Truncated log')
    records = list(struct.iter_unpack('>4I', data))
    magic, hz = records[0][:2]
    if magic != 0x4e464c47 or not hz:
        raise ValueError('Invalid header')
    frames, renders, times = [], [], []
    clock = 0
    pending = stamps = None
    render = {}
    for kind, a, b, c in records[1:]:
        if kind == 20:
            pending, stamps = [a, c], []
        elif kind == 21 and pending:
            pending.append(c)
        elif kind == 40 and stamps is not None:
            stamps.append((a, (b << 32) | c))
        elif kind == 13:
            if pending and len(pending) == 3 and stamps:
                ticket, frame, flags = pending
                frames.append({'session': ticket >> 24, 'index': ticket & 0xffffff, 'fresh': frame != MASK,
                               'mode': flags & 1, 'stamps': stamps})
            pending = stamps = None
        elif kind == 41:
            render[a] = (b << 32) | c
        elif kind == 15:
            times.append(a * 1000 / hz)
            if len(render) == 2:
                renders.append((render[0], render[1], a * 1000 / hz))
            render = {}
        elif kind == 42:
            clock = a
    if not frames or not renders or not clock:
        raise ValueError('No GPU timestamps. Was this a --timeline build?')
    session = max(f['session'] for f in frames)
    frames = [f for f in frames if f['session'] == session]
    return frames, renders, clock


def pick_order(renders, clock):
    # The GPU writes 64-bit stamps in its own byte order; take the order whose render spans fit the CPU's times
    best = None
    for name, conv in (('as read', lambda v: v), ('swapped', swap64)):
        spans = [(conv(e) - conv(s)) * 1000 / clock for s, e, _ in renders]
        ok = sum(0 < span <= cpu + 0.5 for span, (_, _, cpu) in zip(spans, renders))
        if best is None or ok > best[0]:
            best = (ok, name, conv)
    if best[0] < len(renders) // 2:
        raise ValueError('GPU stamps do not fit the render times in either byte order')
    return best[1], best[2]


def in_blocks(index):
    if not START <= index < START + COUNT * BLOCK:
        return False
    return EDGE <= (index - START) % BLOCK < BLOCK - EDGE


def report(frames, renders, clock):
    print(f'GPU core clock {clock} Hz; stamps counted at {STAMP_HZ} Hz')
    clock = STAMP_HZ
    order, conv = pick_order(renders, clock)
    ms = lambda a, b: (conv(a) - conv(b)) * 1000 / clock
    print(f'Stamps {order}')
    for f in frames:
        # The last lap comes after the UI's final flush, so it may not be written yet when the frame is read
        st = f['stamps']
        while len(st) > 1 and not 0 <= ms(st[-1][1], st[-2][1]) < 50:
            st.pop()
    frames = [f for f in frames if in_blocks(f['index']) and all(s for _, s in f['stamps'])]
    if not frames:
        raise ValueError('No UI frames inside the timing blocks')

    # Cost of each UI step: the time from the previous lap point to this one
    steps = defaultdict(list)
    spans = []
    for f in frames:
        cost = defaultdict(float)
        st = f['stamps']
        for (_, a), (slot, b) in zip(st, st[1:]):
            cost[SLOTS.get(slot, str(slot))] += ms(b, a)
        for name, value in cost.items():
            steps[(f['mode'], f['fresh'], name)].append(value)
        total = ms(st[-1][1], st[0][1])
        steps[(f['mode'], f['fresh'], 'total')].append(total)
        spans.append((conv(st[0][1]), conv(st[-1][1]), f))
    names = [n for n in list(SLOTS.values())[1:] + ['total'] if any(k[2] == n for k in steps)]
    print('UI GPU ms per frame (mean), by block mode and frame kind:')
    print(f'  {"step":22}' + ''.join(f'{label:>16}' for label in ('A fresh', 'A repeat', 'B fresh', 'B repeat')))
    for name in names:
        row = []
        for mode in (0, 1):
            for fresh in (True, False):
                v = steps.get((mode, fresh, name))
                row.append(f'{mean(v):9.3f} n{len(v):<5}' if v else f'{"-":>16}')
        print(f'  {name:22}' + ''.join(f'{cell:>16}' for cell in row))

    # Renders against the UI work before them on the GPU: a render whose GPU start is right at the end of a UI
    # frame's work was queued behind it
    spans.sort(key=lambda s: s[0])
    first, last = spans[0][0], spans[-1][1]
    rows = []
    starts = [s[0] for s in spans]
    for s, e, cpu in renders:
        s, e = conv(s), conv(e)
        if not first <= s <= last:
            continue
        i = bisect.bisect_right(starts, s) - 1
        if i < 0:
            continue
        us, ue, f = spans[i]
        gap = (s - ue) * 1000 / clock
        rows.append((f['mode'], (e - s) * 1000 / clock, cpu, gap, f['fresh'], (ue - us) * 1000 / clock))
    print('3D renders (GPU span, CPU time, and whether the GPU was still on UI work when the render started):')
    for mode in (0, 1):
        r = [x for x in rows if x[0] == mode]
        if not r:
            continue
        behind = [x for x in r if x[3] < 0.05]
        slow = [x for x in r if x[2] > 21]
        print(f'  {"AB"[mode]}: n{len(r)}, GPU span mean {mean(x[1] for x in r):.3f} ms median {median(x[1] for x in r):.3f}, '
              f'CPU mean {mean(x[2] for x in r):.3f} ms, slow (>21 ms CPU) {100*len(slow)/len(r):.1f}%')
        print(f'     right after UI work {100*len(behind)/len(r):.1f}%'
              + (f', of those slow {100*sum(x[2] > 21 for x in behind)/len(behind):.1f}%, '
                 f'after fresh UI {100*sum(x[4] for x in behind)/len(behind):.1f}%' if behind else ''))
        if slow:
            print(f'     slow renders right after UI work {100*sum(x[3] < 0.05 for x in slow)/len(slow):.1f}%, '
                  f'GPU span of slow {mean(x[1] for x in slow):.3f} ms')
    return steps, rows


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: timeline.py timeline.bin')
    try:
        report(*parse(Path(sys.argv[1]).read_bytes()))
    except ValueError as exc:
        sys.exit(str(exc))
