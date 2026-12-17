#!/usr/bin/env python3
"""Summarize complete overdraw phases from a Maelle Overdraw log."""
import itertools
from pathlib import Path
import statistics
import struct
import sys

CASES = [('Opaque', 2)] + [(f'{kind} x{n}', n + 2) for kind in ('Flat', 'A5I3') for n in (1, 2, 4, 8)]
CASES += [('Half hidden x4', 6), ('Shadow x4', 10)]


def phases(rows):
    # Process the renderer and emulator rings independently. Never infer a scene from elapsed time.
    groups = itertools.groupby(rows, key=lambda row: row[0])
    pending = None
    for count, group in groups:
        samples = list(group)
        if pending is not None and count == CASES[pending][1] and len(samples) >= 110:
            yield pending, samples[10:110]
        pending = count - 20 if 20 <= count < 20 + len(CASES) and 4 <= len(samples) <= 7 else None


def report(path):
    data = Path(path).read_bytes()
    if len(data) < 16 or len(data) % 16:
        sys.exit('Incomplete frame log')
    records = struct.iter_unpack('>4I', data)
    magic, hz, _, _ = next(records)
    if magic != 0x4E464C47 or not hz:
        sys.exit('Invalid frame log header')
    emulator, renderer = [], []
    previous = None
    for kind, tick, value, count in records:
        if kind == 1:
            previous = None
            emulator.append((-1, 0, 0))
        elif kind == 2:
            if previous is not None:
                work, period = ((tick - t) & 0xFFFFFFFF for t in previous)
                emulator.append((count, work * 1000 / hz, period * 1000 / hz))
            previous = value, tick
        elif kind == 15:
            renderer.append((count, tick * 1000 / hz, value))

    frames, renders = [[] for _ in CASES], [[] for _ in CASES]
    for index, samples in phases(emulator):
        frames[index].extend(samples)
    scale = None
    for index, samples in phases(renderer):
        if scale is None:
            scale = samples[0][2] & 0xFF
        if scale not in (2, 3, 4) or any(mode != (0x100 | scale) for _, _, mode in samples):
            sys.exit('Expected one consistent scale (2x, 3x or 4x) with Multisample throughout.')
        renders[index].extend(s[1] for s in samples)
    if scale is not None:
        print(f'{scale}x Multisample')
    print('Milliseconds per frame. Delta compares renderer medians with opaque.')
    print('Scene            F/R    Render   Delta    Work  P99 work  Over 16.68 ms    FPS')
    missing = []
    for i, (name, _) in enumerate(CASES):
        if not frames[i] or not renders[i]:
            missing.append(name)
            continue
        work = sorted(s[1] for s in frames[i])
        render = statistics.median(renders[i])
        delta = render - statistics.median(renders[0]) if renders[0] else float('nan')
        fps = 1000 / statistics.mean(s[2] for s in frames[i])
        slow = sum(t > 16.683 for t in work) * 100 / len(work)
        print(f'{name:16} {len(work)//100:2}/{len(renders[i])//100:<2} {render:7.2f} {delta:+7.2f} {statistics.median(work):7.2f}'
              f' {work[len(work)*99//100-1]:9.2f} {slow:12.1f}% {fps:7.2f}')
    if missing:
        sys.exit('Missing phases: ' + ', '.join(missing))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: overdraw.py overdraw.bin')
    report(sys.argv[1])
