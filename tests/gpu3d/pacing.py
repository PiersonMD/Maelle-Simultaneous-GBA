#!/usr/bin/env python3
"""Measure second-miss retries or held repeats, fresh UI pickups and observed GX2 flips in pacing.bin."""
from collections import defaultdict, namedtuple
from pathlib import Path
from statistics import median, mean
import struct
import sys

MASK = 0xffffffff
START, BLOCK, COUNT = 120, 450, 8
Poll = namedtuple('Poll', 'index first frame last flags swap')


def parse(data, *, parity=False, all_sessions=False):
    if not data or len(data) % 16:
        raise ValueError('Truncated log')
    records = struct.iter_unpack('>4I', data)
    magic, hz, _, _ = next(records)
    if magic != 0x4e464c47 or not hz:
        raise ValueError('Invalid header')
    flips, sessions, emu, torn = {}, defaultdict(list), [], set()
    preclears = defaultdict(list)
    pending = None
    msaa = renders = 0
    # Renders and their lock waits are tagged with the emulator frames drained so far, which is only approximate
    timed, waits = [], []
    for kind, a, b, c in records:
        if kind == 1:
            emu.append([])
        elif kind == 2 and emu:
            emu[-1].append((a, b))
        elif kind == 15:
            msaa += b == 0x103
            renders += 1
            timed.append((len(emu), len(emu[-1]) if emu else 0, a))
        elif kind == 50 and a:
            preclears[len(emu)].append((b, c))
        elif kind == 18:
            waits.append((len(emu), len(emu[-1]) if emu else 0, a))
        elif kind == 20:
            if pending:
                raise ValueError('Missing UI swap')
            pending = (a, b, c)
        elif kind == 21:
            if not pending or len(pending) != 3 or pending[0] != a:
                raise ValueError('Missing initial poll')
            pending += (b, c)
        elif kind in (13, 22):
            # GX2GetSwapStatus can rarely pair a flip count with the next flip's time. Drop such counts.
            if c in flips and flips[c] != a:
                torn.add(c)
            flips[c] = a
            if kind == 13 and pending:
                if len(pending) != 5:
                    raise ValueError('Missing pickup result')
                ticket, first, frame, last, flags = pending
                sessions[ticket >> 24].append(Poll(ticket & 0xffffff, first, frame, last, flags, b))
                pending = None
    if all_sessions:
        return sessions, emu, {k:v for k,v in flips.items() if k not in torn}, hz
    if parity and not sessions:
        raise ValueError('No gameplay sessions recorded yet')
    if not sessions or (not parity and not msaa):
        raise ValueError('No pacing data with active 3x MSAA')
    session = max(sessions, key=lambda s: (sessions[s][-1].index, s))
    if not 1 <= session <= len(emu):
        raise ValueError('Missing emulator session')
    if not parity:
        print(f'Session {session}, active 3x MSAA renders across log {msaa}/{renders}')
    for c in torn:
        del flips[c]
    if torn:
        print(f'Dropped {len(torn)} flip counts with conflicting timestamps')
    if parity:
        return session, sessions[session], emu[session-1], flips, hz
    if preclears[session]:
        reused, issued = zip(*preclears[session])
        print(f'Preclear trial: {len(issued)} renders, {sum(issued)} issued, {sum(reused)} reused')
    render_summary(session, timed, waits, hz)
    return sessions[session], emu[session-1], flips, hz


def render_summary(session, timed, waits, hz):
    # Keep renders well inside a block, since rings drain about once a second
    for label, rows in (('Render', timed), ('GX2 lock wait', waits)):
        groups = ([], [])
        for s, n, ticks in rows:
            if s != session or not START + 60 <= n < START + COUNT*BLOCK or not 60 <= (n-START) % BLOCK < BLOCK - 60:
                continue
            groups[int((n-START) // BLOCK % 4 in (1, 2))].append(ticks * 1000 / hz)
        if all(groups):
            print(f'{label}: ' + ', '.join(f'{name} mean {mean(g):.3f} ms, median {median(g):.3f}, '
                  f'P90 {sorted(g)[9*len(g)//10]:.3f}' for name, g in zip(('A', 'B'), groups)))


def intervals(values):
    if not values:
        return 'no samples'
    values = sorted(values)
    tail = sum(x > 41.7 for x in values)
    return (f'{1000/mean(values):.2f} Hz, median {median(values):.2f} ms, '
            f'P99 {values[(99*len(values)-1)//100]:.2f} ms, >41.7 ms {tail}/{len(values)} ({100*tail/len(values):.2f}%)')


def report(polls, emu, flips, hz, *, start=START, length=BLOCK, count=COUNT, trial_name=None):
    ms = lambda a, b: ((a-b) & MASK) * 1000 / hz
    if len(emu) < start + count*length or polls[-1].index < start + count*length - 10:
        raise ValueError('Incomplete run. Wait for the completion notice and the next SD write.')
    groups = [defaultdict(list), defaultdict(list)]
    for block in range(count):
        lo = start + block * length
        mode = int(block % 4 in (1, 2))
        # Discard transitions and only use intervals wholly within one block.
        rows = [p for p in polls if lo + 10 <= p.index < lo + length - 10]
        if not rows or any((p.flags & 1) != mode for p in rows):
            raise ValueError(f'Wrong mode or missing block {block}')
        if any(b.swap != ((a.swap+1) & MASK) for a,b in zip(rows, rows[1:])):
            raise ValueError(f'Nonconsecutive GX2 swaps in block {block}')
        g = groups[mode]
        g['polls'].extend(rows)
        fresh = [p for p in rows if p.frame != MASK]
        g['fresh'].extend(fresh)
        for a,b in zip(fresh, fresh[1:]):
            g['pickup'].append(ms(b.last, a.last))
            g['skip'].append(max(0, b.frame - a.frame - 1))
            # Match submitted swaps to observed flips only, never interpolate gaps.
            if a.swap in flips and b.swap in flips:
                g['flip'].append(ms(flips[b.swap], flips[a.swap]))
        for i in range(lo + 10, lo + length - 10):
            g['period'].append(ms(emu[i][0], emu[i-1][0]))
            g['work'].append(ms(emu[i][0], emu[i-1][1]))
    hold = any(p.flags & 8 for p in polls)
    for name,g in zip(('Control', trial_name or ('Hold' if hold else 'Retry')), groups):
        retries = [p for p in g['polls'] if p.flags & 4]
        recovered = [p for p in retries if p.frame != MASK]
        print(f'{name}: emulation {1000/mean(g["period"]):.2f} FPS, mean work {mean(g["work"]):.3f} ms')
        print(f'  Empty {len(g["polls"])-len(g["fresh"])}/{len(g["polls"])}, skipped IDs {sum(g["skip"])}')
        if retries:
            waits = sorted(ms(p.last, p.first) for p in retries)
            print(f'  {"Held" if hold else "Recovered"} {len(recovered)}/{len(retries)}, median wait {median(waits):.3f} ms, '
                  f'max {waits[-1]:.3f} ms')
        print('  Pickup', intervals(g['pickup']))
        print('  Flip  ', intervals(g['flip']))
        print('  Missing flip intervals', len(g['pickup']) - len(g['flip']))
    return groups


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Usage: pacing.py pacing.bin')
    try:
        report(*parse(Path(sys.argv[1]).read_bytes()))
    except ValueError as exc:
        sys.exit(str(exc))
