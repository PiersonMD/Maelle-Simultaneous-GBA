#!/usr/bin/env python3
"""Split each 3D render's CPU time into stages and list the threads that ran during it, from a --probe build's log."""
from collections import defaultdict
from pathlib import Path
from statistics import mean
import struct
import sys

START, BLOCK, COUNT, EDGE = 120, 450, 8, 60  # Renders are tagged by frames drained so far, so keep wide edges
SLOW_MS = 21
STAGES = ('build', 'lock', 'submit', 'GPU wait', 'tail')


def parse(data):
    if not data or len(data) % 16:
        raise ValueError('Truncated log')
    records = list(struct.iter_unpack('>4I', data))
    magic, hz = records[0][:2]
    if magic != 0x4e464c47 or not hz:
        raise ValueError('Invalid header')
    renders, threads, names = [], defaultdict(dict), defaultdict(bytes)
    session = frame = 0
    current = None
    for kind, a, b, c in records[1:]:
        if kind == 1:
            session, frame = session + 1, 0
        elif kind == 2:
            frame += 1
        elif kind == 15:
            current = {'session': session, 'frame': frame, 'cpu': a * 1000 / hz, 'threads': {}}
            renders.append(current)
        elif kind == 43 and current:
            current['ticks'] = [a, b, c]
        elif kind == 44 and current and len(current.get('ticks', ())) == 3:
            current['ticks'] += [a, b, c]
        elif kind == 45 and current:
            current['threads'][a] = (b, c)
        elif kind == 46:
            threads[a] = {'priority': b, 'cores': c & 7, 'renderer': bool(c >> 8)}
        elif kind in (47, 48):
            names[a] += b.to_bytes(4, 'big') + c.to_bytes(4, 'big')
    for thread, info in threads.items():
        info['name'] = names[thread].split(b'\0')[0].decode('latin-1') or f'{thread:08X}'
    renders = [r for r in renders if len(r.get('ticks', ())) == 6]
    if not renders:
        raise ValueError('No render probes. Was this a --probe build?')
    last = max(r['session'] for r in renders)
    return [r for r in renders if r['session'] == last], threads, hz


def mode_of(frame):
    if not START <= frame < START + COUNT * BLOCK or not EDGE <= (frame - START) % BLOCK < BLOCK - EDGE:
        return None
    return int((frame - START) // BLOCK % 4 in (1, 2))


def label(threads, thread):
    info = threads.get(thread, {})
    cores = ''.join(str(i) for i in range(3) if info.get('cores', 0) >> i & 1) or '?'
    return f'{info.get("name", f"{thread:08X}")} (prio {info.get("priority", "?")}, core {cores})'


def report(renders, threads, hz):
    ms = lambda a, b: ((a - b) & 0xffffffff) * 1000 / hz
    groups = defaultdict(list)
    for r in renders:
        mode = mode_of(r['frame'])
        if mode is not None:
            groups[(mode, r['cpu'] > SLOW_MS)].append(r)
    if not any(groups.values()):
        raise ValueError('No renders inside the timing blocks')
    renderer = next((t for t, i in threads.items() if i['renderer']), None)
    if renderer is not None:
        print('Renderer thread:', label(threads, renderer))
    print('Render CPU stages, mean ms:')
    print(f'  {"":14}{"n":>6}{"total":>8}' + ''.join(f'{s:>10}' for s in STAGES))
    for key in sorted(groups):
        rows = groups[key]
        stages = [mean(ms(r['ticks'][i + 1], r['ticks'][i]) for r in rows) for i in range(5)]
        name = f'{"AB"[key[0]]} {"slow" if key[1] else "fast"}'
        print(f'  {name:14}{len(rows):>6}{mean(r["cpu"] for r in rows):>8.2f}' + ''.join(f'{v:>10.2f}' for v in stages))

    # Threads by how much more CPU they used during slow renders than fast ones, over all blocks
    use = defaultdict(lambda: defaultdict(list))
    for (mode, slow), rows in groups.items():
        for r in rows:
            for thread in set(r['threads']) | {t for t in threads}:
                use[thread][slow].append(r['threads'].get(thread, (0, 0)))
    diffs = []
    for thread, by in use.items():
        if by[True] and by[False]:
            slow = mean(u for u, _ in by[True]) / 1000
            fast = mean(u for u, _ in by[False]) / 1000
            wakes = (mean(w for _, w in by[True]), mean(w for _, w in by[False]))
            diffs.append((slow - fast, thread, slow, fast, wakes))
    diffs.sort(reverse=True)
    print('Thread CPU during a render, mean ms (slow vs fast renders), most extra in slow first:')
    for extra, thread, slow, fast, wakes in diffs[:10]:
        if slow < 0.01 and fast < 0.01:
            continue
        print(f'  {label(threads, thread):46} slow {slow:6.3f}  fast {fast:6.3f}  extra {extra:+6.3f}  '
              f'wakes {wakes[0]:.1f}/{wakes[1]:.1f}')
    return groups, diffs


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: probe.py probe.bin')
    try:
        report(*parse(Path(sys.argv[1]).read_bytes()))
    except ValueError as exc:
        sys.exit(str(exc))
