#!/usr/bin/env python3
"""Compare interleaved MSAA trials. All timings below are renderer wall time."""
from pathlib import Path
import statistics
import struct
import sys

from overdraw import CASES, phases


def report(path):
    data = Path(path).read_bytes()
    if len(data) < 16 or len(data) % 16:
        sys.exit('Incomplete frame log')
    records = struct.iter_unpack('>4I', data)
    magic, hz, _, _ = next(records)
    if magic != 0x4E464C47 or not hz:
        sys.exit('Invalid frame log header')
    rows = [(count, ticks * 1000 / hz, flags) for kind, ticks, flags, count in records if kind == 15]
    # Check every replay, including transitions outside the measurement windows.
    checks = [(flags >> 20) & 15 for _, _, flags in rows]
    failed = any(c > 1 for c in checks)
    if failed:
        controls = sum(bool(flags & 0x600000) and not (flags & 0x70000) for _, _, flags in rows)
        print(f'{controls} mismatches with no optimization active')
        print(f'Failed replays: {sum(bool(c & 2) for c in checks)} full, '
                 f'{sum(bool(c & 4) for c in checks)} native, {checks.count(8)} unavailable')
    print(f'{checks.count(1)} matching replays at both resolutions')
    times = [[[] for _ in range(4)] for _ in CASES]
    verified = [set() for _ in CASES]
    rejected = [0 for _ in CASES]
    for i, samples in phases(rows):
        name = CASES[i][0]
        for _, ms, flags in samples:
            if flags & 0x1000FFF != 0x1000104:
                sys.exit('Expected Layers at tiled 4x MSAA with opaque clear and no fog')
            mode, used = (flags >> 12) & 3, (flags >> 16) & 7
            expected = 0
            if name.startswith(('Flat', 'Half')):
                expected = mode
            elif name.startswith('A5I3'):
                expected = mode & 2
            elif name.startswith('Shadow'):
                expected = (mode & 2) << 1
            if used != expected:
                sys.exit(f'{name} mode {mode} used flags {used}, expected {expected}')
            if flags & 0xE00000:
                rejected[i] += 1
            elif flags & (1 << 20):
                verified[i].add(mode)
            # Omit the replay slot, plus two frames after a mode change.
            if 2 <= (flags >> 25) & 7 <= 6:
                times[i][mode].append(ms)
    print('Median renderer ms   Stock   Alpha Stencil    Both   Saved   Samples per mode')
    missing = []
    for (name, _), groups, matched, bad in zip(CASES, times, verified, rejected):
        if bad:
            print(f'{name:18} rejected ({bad} failed checks in timing windows)')
            continue
        if not all(groups) or matched != {1, 2, 3}:
            missing.append(name)
            continue
        med = [statistics.median(g) for g in groups]
        print(f'{name:18}' + ''.join(f'{v:8.3f}' for v in med) + f'{med[0]-med[3]:+8.3f}   '
              + '/'.join(str(len(g)) for g in groups))
    if failed:
        sys.exit('Run failed pixel validation. Passing windows are diagnostic only.')
    if missing:
        sys.exit('Missing timings or replays: ' + ', '.join(missing))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: layers.py layers.bin')
    report(sys.argv[1])
