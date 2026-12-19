#!/usr/bin/env python3
# Compares the frame rate with ARM9 Speed set to Auto and to Full, from the framelog.bin that a
# `./build-wiiu-debug.sh framelog` build of Maelle writes to its folder on the SD card. For each game:
#   1. At the scene to measure, open the menu and make a quick save
#   2. Quick load it and leave the game alone, or play the same way each time, for about a minute
#   3. Open the menu, switch Settings > Emulation > ARM9 Speed, quick load from the menu and do the same again
# Every time the game resumes starts a new run; only the first frames that all of a game's compared runs have are used
# The file starts over each time Maelle is launched, but one launch can hold many games, and several files can be given
# Usage: arm9speed.py <framelog.bin>... [--min seconds]
import statistics, struct, sys

args = sys.argv[1:]
least = 20
if '--min' in args:
    at = args.index('--min')
    least = float(args[at + 1])
    del args[at:at + 2]
if not args:
    sys.exit('Usage: arm9speed.py <framelog.bin>... [--min seconds]')

def load(path):
    # Entries are four big-endian words; type 1 starts a run, with the game code and the ARM9's speed, and type 2 is a
    # frame, with when it was done, when its wait for the display ended, and its polygons
    data = open(path, 'rb').read()
    entries = [struct.unpack('>4I', data[i:i + 16]) for i in range(0, len(data) - 15, 16)]
    if not entries or entries[0][0] != 0x4E464C47:
        sys.exit(f'{path} is not a frame log')
    ms = lambda ticks: (ticks & 0xFFFFFFFF) * 1000.0 / entries[0][1]
    runs = []
    for kind, time, value, extra in entries[1:]:
        if kind == 1:
            runs.append((value, extra, []))
        elif kind == 2 and runs:
            runs[-1][2].append((time, value, extra))

    # Each frame gets its work, from the end of the last wait to being done, and the time since the last frame
    return [(code, speed, [(ms(f1 - w0), ms(f1 - f0)) for (f0, w0, _), (f1, _, _) in zip(run, run[1:])])
        for code, speed, run in runs]

def measure(frames):
    work = sorted(f[0] for f in frames)
    period = [f[1] for f in frames]
    fps = len(period) * 1000 / sum(period)
    worst = min(60000 / sum(period[i:i + 60]) for i in range(0, len(period) - 59))
    return (fps, worst, statistics.mean(work), work[int(len(work) * .99)], sum(w > 16.7 for w in work) * 100 / len(work))

games = {}
for path in args:
    for code, speed, frames in load(path):
        games.setdefault(code, []).append((speed, frames))

summary = []
for code, runs in games.items():
    name = ''.join(chr(c) if 32 < c < 127 else '?' for c in struct.pack('<I', code))
    kept = [(speed, frames) for speed, frames in runs
        if len(frames) >= 60 and sum(f[1] for f in frames) >= least * 1000]
    print(f'{name}: {len(kept)} runs, {len(runs) - len(kept)} shorter than {least:g} s left out')
    if not kept:
        continue
    if any(speed & 2 and not speed & 1 for speed, _ in kept):
        print('  Its ARM9 already runs at full speed on Auto, so the two should be the same')
    count = min(len(frames) for _, frames in kept)
    print(f'  Over the first {count} frames of each:')
    print('  speed      fps  worst 1 s   work ms  99% under  over 16.7 ms')
    results = {0: [], 1: []}
    for speed, frames in kept:
        m = measure(frames[:count])
        results[speed & 1].append(m)
        print(f'  {"full" if speed & 1 else 'auto':6} {m[0]:7.2f} {m[1]:10.2f} {m[2]:9.2f} {m[3]:10.2f} {m[4]:12.1f}%')
    if results[0] and results[1]:
        summary.append((name, [[statistics.mean(c) for c in zip(*results[s])] for s in (0, 1)]))
    else:
        print('  Only one of the speeds was measured, so there is nothing to compare')

if summary:
    print('\nAverages, auto -> full, biggest frame rate loss first:')
    for name, (a, b) in sorted(summary, key=lambda s: s[1][1][0] - s[1][0][0]):
        print(f'  {name}: {a[0]:.2f} -> {b[0]:.2f} fps ({b[0] - a[0]:+.2f}), worst second {a[1]:.1f} -> {b[1]:.1f}, '
            f'work {a[2]:.2f} -> {b[2]:.2f} ms ({(b[2] / a[2] - 1) * 100:+.0f}%)')
