#!/usr/bin/env python3
"""Read Maelle Benchmark race.bin. Compare close frames with similar polygon counts and coverage."""
from collections import namedtuple
from pathlib import Path
from statistics import median
import struct
import sys

Frame = namedtuple('Frame', 'seq ms polys area mode clear shadows paths check eligible')


def load(data):
    entries = struct.iter_unpack('>4I', data)
    magic, hz, _, _ = next(entries)
    if magic != 0x4E464C47 or not hz:
        raise ValueError('Invalid frame log')
    pending = None
    for kind, a, b, c in entries:
        if kind == 16:
            if pending:
                raise ValueError('Missing renderer timing')
            pending = a, b / 1000, tuple((c >> shift) & 1023 for shift in (0, 10, 20))
        elif kind == 15:
            if not pending:
                raise ValueError('Missing race counters')
            seq, area, paths = pending
            pending = None
            if seq % 16 != (b >> 25) & 15:
                raise ValueError('Renderer sequence mismatch')
            yield Frame(seq, a * 1000 / hz, c, area, (b >> 12) & 1, (b >> 13) & 1,
                        (b >> 14) & 1, paths, (b >> 20) & 15, (b >> 24) & 1)


def report(rows):
    if not rows:
        sys.exit('No race frames')
    failed = [r for r in rows if r.check > 1]
    good = [r for r in rows if r.check == 1]
    active = [r for r in rows if r.eligible and r.mode]
    print(f'{len(rows)} frames, {len(active)} trial frames, {len(good)} matching replays, {len(failed)} failed')
    for i, label in enumerate(('Independent layers', 'Clear marks', 'Shadow ID rejects')):
        used = [r for r in active if r.paths[i]]
        print(f'{label}: {len(used)} frames, {sum(r.paths[i] for r in used)} skips, '
              f'{sum(r.check == 1 for r in used)} verified frames')
    print(f'{sum(r.clear for r in active)} transparent clears, {sum(r.shadows for r in active)} with shadows')
    if failed:
        for r in failed[:6]:
            print(r)
        sys.exit('Comparison failure (2 full, 4 native, 8 unavailable). Reject this run.')
    if not any(any(r.paths) for r in good):
        sys.exit('No changed frame verified')
    # Replay copies and cache maintenance disturb adjacent frames. Use one-to-one
    # pairs in the same scene class. Similar counters cannot guarantee identical images.
    used = set()
    pairs = []
    for i, r in enumerate(rows):
        if r.check:
            used.update((i, i+1, i+2))
    for i, r in enumerate(rows):
        if i in used or not r.mode or not r.polys:
            continue
        options = []
        for j in range(max(0, i-8), min(len(rows), i+9)):
            s = rows[j]
            if j in used or s.mode or not s.eligible or s.seq-r.seq != j-i:
                continue
            if s.shadows != r.shadows or s.clear != r.clear:
                continue
            if abs(s.polys-r.polys) > .02*r.polys or abs(s.area-r.area) > max(.02, .05*r.area):
                continue
            options.append((abs(j-i), abs(s.polys-r.polys), abs(s.area-r.area), j))
        if options:
            j = min(options)[-1]
            used.add(j)
            pairs.append((rows[j], r))
    for label, group in [('All', pairs), ('Changed', [(s,r) for s,r in pairs if any(r.paths)]),
                         ('High coverage', [(s,r) for s,r in pairs if r.area >= 1])]:
        if group:
            print(f'{label}: {len(group)} pairs, median renderer ms '
                  f'{median(s.ms for s,r in group):.3f} to {median(r.ms for s,r in group):.3f}, '
                  f'median paired saving {median(s.ms-r.ms for s,r in group):+.3f} ms')
    print('Highest translucent coverage in trial frames')
    for r in sorted(active, key=lambda x: -x.area)[:5]:
        print(r)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: race.py race.bin')
    report(list(load(Path(sys.argv[1]).read_bytes())))
