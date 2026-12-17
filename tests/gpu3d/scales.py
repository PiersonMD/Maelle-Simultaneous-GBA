#!/usr/bin/env python3
"""Compare the two paths in a Maelle Benchmark scales.bin log."""
from collections import defaultdict
from pathlib import Path
from statistics import median, mean
import struct
import sys

PHASE, BLOCK, START = 1536, 32, 128
END = 6 * PHASE
MASK = 0xffffffff


def candidate(n):
    return n >= END or 32 <= n % PHASE < 64 or n // BLOCK % 4 in (1, 2)


def load(data):
    if not data or len(data) % 16:
        raise ValueError('Truncated log')
    records = struct.iter_unpack('>4I', data)
    magic, hz, _, _ = next(records)
    if magic != 0x4e464c47 or not hz:
        raise ValueError('Invalid header')
    sessions = defaultdict(lambda: defaultdict(list))
    for kind, ticket, b, c in records:
        if kind in (15, 16, 17, 18, 19) and ticket >> 24:
            sessions[ticket >> 24][kind].append((ticket & 0xffffff, b, c))
    if not sessions:
        raise ValueError('No scale benchmark records')
    return sessions, hz


def summarize(emu, gpu, ui):
    work = sorted(x for _, x, _ in emu)
    if not work or not gpu or not ui:
        return 'insufficient data'
    return (f'{len(work):5} {len(gpu):5} {median(x for _, x, _ in gpu):7.3f} {mean(work):7.3f} '
            f'{work[(99 * len(work) - 1) // 100]:7.3f} {sum(x > 1000/59.94 for x in work):5} '
            f'{sum(repeat for _, repeat, _ in ui):5} {sum(skip for _, _, skip in ui):5} '
            f'{1000 / mean(x for _, _, x in emu):6.2f}')


def report(rows, hz):
    ms = lambda ticks: (ticks & MASK) * 1000 / hz
    emu, ui, gpu = [], [], []
    last = None
    for n, finished, waited in rows[19]:
        if last is not None:
            if last[0] + 1 != n:
                raise ValueError(f'Emulator sequence gap at {n}')
            emu.append((n, ms(finished - last[2]), ms(finished - last[1])))
        last = n, finished, waited
    if not emu:
        raise ValueError('Missing emulator frames')
    prev = None
    for n, _, frame in rows[17]:
        repeat = frame == MASK
        skip = 0
        if not repeat:
            if prev is not None and frame > prev:
                skip = frame - prev - 1
            prev = frame
        ui.append((n, repeat, skip))
    for n, ticks, info in rows[15]:
        config = min(n // PHASE, 5)
        if n % PHASE >= 2 and (info & 3 != 2 + config % 2 or bool(info & 4) != candidate(n)):
            raise ValueError(f'Unexpected scale or path at frame {n}')
        if info & 24 != ([0, 8, 16][config // 2] if info & 16384 else 0):
            raise ValueError(f'AA mode unavailable at frame {n}')
        gpu.append((n, ms(ticks), info))
    failures = [(n, '3D full/native', a, b) for n, a, b in rows[16] if a or b]
    failures += [(n, 'screen flags/bad', a, b) for n, a, b in rows[18] if b]
    if failures:
        print(f'{len(failures)} failed checks (0xffffffff means unavailable). First failures:')
        for row in sorted(failures)[:8]:
            print(*row)
    print('Times in ms. Render median, work mean, late = work > 16.68 ms.')
    print('Mode          Emu   GPU  Render    Work     P99  Late   Rep  Skip    FPS')
    complete = emu[-1][0] >= END - 1
    for config in range(6):
        lo = config * PHASE
        name = f'{2 + config%2}x {("Off", "DS", "MSAA")[config//2]}'
        checks = [n for n, _, _ in rows[16] if lo <= n < lo + PHASE]
        screens = [f for n, f, _ in rows[18] if lo <= n < lo + PHASE]
        renders = [(n, x, f) for n, x, f in gpu if lo <= n < lo + PHASE and f >> 16]
        active = {n for n, _, f in renders if not config // 2 or f & 24}
        verified = len(active.intersection(checks))
        print(f'{name}   3D checks {len(checks)} ({verified} active), screens {len(screens)} '
              f'(live {sum(bool(f&2) for f in screens)}, capture {sum(bool(f&4) for f in screens)})')
        if not verified or {f & 1 for f in screens} != {0, 1} or not any(f & 6 for f in screens):
            complete = False
        groups = []
        for mode in (False, True):
            def select(seq):
                return [r for r in seq if lo + START <= r[0] < lo + PHASE and
                        3 <= r[0] % BLOCK < BLOCK - 1 and candidate(r[0]) == mode]
            e, g, u = select(emu), select(renders), select(ui)
            groups.append(g)
            if not e or not u or not any(n in active for n, _, _ in g):
                complete = False
            print(f'  {("new" if mode else "baseline"):10} {summarize(e, g, u)}')
        # Match only nearby renders of the same AA, edge, fog and bitmap state.
        # Pair without replacement inside each ABBA group, using equal polygon counts.
        buckets = defaultdict(list)
        for n, x, f in groups[0]:
            if n in active:
                buckets[n // (4*BLOCK), f & 0xfffff018].append((n, x))
        deltas = []
        for n, x, f in groups[1]:
            options = buckets[n // (4*BLOCK), f & 0xfffff018]
            if n not in active or not options:
                continue
            j = min(range(len(options)), key=lambda j: abs(options[j][0] - n))
            deltas.append(x - options.pop(j)[1])
        paths = ('tiled', 'stream', 'early', 'split', 'depth', 'solid', 'reordered')
        counts = ' '.join(f'{name}={sum(bool(f & (1 << bit)) for _, _, f in groups[1])}'
                          for bit, name in enumerate(paths, 5))
        delta = f'{median(deltas):+.3f} ms' if deltas else 'unavailable'
        print(f'  matched render delta {delta} ({len(deltas)} pairs)   {counts}')
    for lo in range(END + 360, emu[-1][0] + 1, 1800):
        windows = [[r for r in seq if lo <= r[0] < lo + 1800] for seq in (emu, gpu, ui)]
        print(f'3x at {lo-END:5}  {summarize(*windows)}')
    if not complete:
        print('Incomplete coverage. Check duration, active 3D, AA and screen counts.')
    return complete and not failures


def main(path):
    sessions, hz = load(Path(path).read_bytes())
    # Menus and state loads start new runs. Avoid combining different scenes.
    session = max(sessions, key=lambda k: (len(sessions[k][19]), k))
    print(f'Using longest session {session} of {len(sessions)}')
    return report(sessions[session], hz)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: scales.py scales.bin')
    try:
        sys.exit(0 if main(sys.argv[1]) else 1)
    except ValueError as exc:
        sys.exit(str(exc))
