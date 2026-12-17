#!/usr/bin/env python3
"""Time the end of each UI frame on the GPU and what sits between it and a 3D render, from a --swap build's log."""
import bisect
from collections import defaultdict
from pathlib import Path
import struct
import sys

STAMP_HZ = 27_000_000
MASK = 0xffffffff
PRIOR, COPY_TV, COPY_PAD, SWAP = 109, 116, 118, 119
SLOW_MS = 21


def parse(data):
    if not data or len(data) % 16:
        raise ValueError('Truncated log')
    records = list(struct.iter_unpack('>4I', data))
    magic, hz = records[0][:2]
    if magic != 0x4e464c47 or not hz:
        raise ValueError('Invalid header')
    frames, renders, flips = [], [], {}
    pending = None
    render = {}
    for kind, a, b, c in records[1:]:
        if kind == 20:
            pending = {'session': a >> 24, 'fresh': c != MASK, 'raw': {}, 'cpu': {}}
        elif kind == 21 and pending:
            pending['mode'] = c & 1
        elif kind == 40 and pending:
            pending['raw'].setdefault(a, (b << 32) | c)  # The first sample of a slot, for slots lapped twice
        # UI and renderer rings drain independently, even halfway through a UI frame.
        elif kind == 49 and a in (0, 1):
            render[('clear', a)] = (b << 32) | c
        elif kind == 49 and pending:
            pending['cpu'].setdefault(a, b)
        elif kind == 13:
            if pending and 'mode' in pending and pending['raw']:
                pending['swap'] = b
                frames.append(pending)
            pending = None
        elif kind == 22:
            flips[c] = a
        elif kind == 41:
            render[('gpu', a)] = (b << 32) | c
        elif kind == 15:
            if ('gpu', 0) in render and ('gpu', 1) in render:
                renders.append({'start': render[('gpu', 0)], 'end': render[('gpu', 1)], 'cpu': a * 1000 / hz,
                                'clear': (render.get(('clear', 0)), render.get(('clear', 1)))})
            render = {}
    if not frames or not renders:
        raise ValueError('No UI or render stamps. Was this a --swap build?')
    session = max(f['session'] for f in frames)
    return [f for f in frames if f['session'] == session], renders, flips, hz


def spread(values):
    if not values:
        return 'no samples'
    v = sorted(values)
    q = lambda p: v[int(p * (len(v) - 1))]
    return f'n{len(v)} p10 {q(.1):.3f} median {q(.5):.3f} p90 {q(.9):.3f} ms'


def report(frames, renders, flips, hz):
    gpu = lambda a, b: (a - b) * 1000 / STAMP_HZ
    cpu = lambda a, b: (((a - b + 0x80000000) & MASK) - 0x80000000) * 1000 / hz
    steps = defaultdict(list)
    for f in frames:
        raw = f['raw']
        key = ('AB'[f['mode']], 'fresh' if f['fresh'] else 'repeat')
        if COPY_TV in raw and COPY_PAD in raw:
            steps[key + ('copy GamePad',)].append(gpu(raw[COPY_PAD], raw[COPY_TV]))
        if COPY_PAD in raw and SWAP in raw and raw[SWAP]:
            steps[key + ('swap',)].append(gpu(raw[SWAP], raw[COPY_PAD]))
            # When the swap passed the GPU's pipe, against when this swap was shown
            if f['cpu'].get(SWAP) and f['swap'] in flips:
                steps[key + ('swap done - its flip',)].append(cpu(f['cpu'][SWAP], flips[f['swap']]))
            if f['swap'] - 1 in flips and f['cpu'].get(SWAP):
                steps[key + ('swap done - previous flip',)].append(cpu(f['cpu'][SWAP], flips[f['swap'] - 1]))
    print('End of UI frames on the GPU:')
    for key in sorted(steps):
        print(f'  {" ".join(key[:2]):10} {key[2]:28} {spread(steps[key])}')

    # What sits between a render and the UI frame before it on the GPU
    # Slot 117 is after GX2Flush and can still be UINT64_MAX or a previous frame's stamp.
    spans = [(f['raw'][PRIOR], f['raw'][SWAP], f) for f in frames
             if 0 < f['raw'].get(PRIOR, 0) <= f['raw'].get(SWAP, 0) < (1 << 64) - 1]
    spans.sort(key=lambda s: s[0])
    starts = [s[0] for s in spans]
    groups = defaultdict(lambda: defaultdict(list))
    for index, r in enumerate(renders):
        i = bisect.bisect_right(starts, r['start']) - 1
        if i < 0 or r['start'] > spans[-1][1] + STAMP_HZ:
            continue
        _, ui_end, f = spans[i]
        g = groups[('AB'[f['mode']], 'slow' if r['cpu'] > SLOW_MS else 'fast')]
        g['UI end -> render start'].append(gpu(r['start'], ui_end))
        clear_start, clear_end = r['clear']
        between = clear_start and clear_end and ui_end <= clear_start <= clear_end <= r['start']
        if between:
            g['clear between: UI end -> clear'].append(gpu(clear_start, ui_end))
            g['clear between: clear time'].append(gpu(clear_end, clear_start))
            g['clear between: clear -> render'].append(gpu(r['start'], clear_end))
        g['early clear between UI and render (%)'].append(100.0 * bool(between))
        # Estimate room for a speculative clear. Count only the gap before the FIRST UI
        # submission on the GPU, including any repeats. Other unstamped work may occupy it.
        if index:
            end = renders[index - 1]['end']
            first = bisect.bisect_left(starts, end)
            if first <= i and end <= (clear_start or r['start']):
                gap = gpu(min(starts[first], clear_start or r['start']), end)
                g['gap after previous render'].append(gap)
                g['gap above 1.65 ms (%)'].append(100.0 * (gap > 1.65))
    print('Renders, by block mode and speed:')
    for key in sorted(groups):
        for name, values in groups[key].items():
            text = f'{sum(values) / len(values):.1f}% of {len(values)}' if name.endswith('(%)') else spread(values)
            print(f'  {" ".join(key):10} {name:38} {text}')
    return steps, groups


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: swap.py swap.bin')
    try:
        report(*parse(Path(sys.argv[1]).read_bytes()))
    except ValueError as exc:
        sys.exit(str(exc))
