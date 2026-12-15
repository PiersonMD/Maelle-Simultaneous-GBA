#!/usr/bin/env python3
# Explains the maelle-cliprows.bin the clipped rows test saves, or finds its block in a RAM dump from tests/jit/game.sh.
# For each step it gives the screen rows the quad covers and the texture row on each, 1 to 16; with a second file, such as
# Maelle's, it lists only the steps where the two differ
# In the color sweeps, each row drawn is given as red/green/blue, 0 to 31, at the left column, and at the right one after
# a | if it differs there
# Usage: cliprows.py <maelle-cliprows.bin or RAM dump> [another to compare] [--all]
import re, struct, sys

h = open(__file__.replace('cliprows.py', 'cliprows.h')).read()
D = {k: int(v, 0) for k, v in re.findall(r'#define (\w+) (-?(?:0x)?[0-9A-Fa-f]+)\b', h)}
SWEEPS, STEPS, COLUMNS, ROWS = D['SWEEPS'], D['STEPS'], D['COLUMNS'], D['R_ROWS']
TOTAL = ROWS + SWEEPS * STEPS * 192 * COLUMNS
NAMES = ['A, W 0x400000 as in the game', 'B, W 0x8000', 'C, red at the top to green at the bottom',
         'D, C with the vertices in the opposite order', 'E, green to red', 'F, yellow to black', 'G, blue to red',
         'H, black to white']
COLORS = [False, False] + [True] * 6

args = [a for a in sys.argv[1:] if a != '--all']
everything = '--all' in sys.argv

def load(path):
    data = open(path, 'rb').read()
    # The magic words are also in the ROM's code, so take the copy whose status and step make sense
    magic = struct.pack('<2I', D['CLIP_MAGIC0'], D['CLIP_MAGIC1'])
    at = data.find(magic)
    while at >= 0:
        if at % 4 == 0 and at + TOTAL <= len(data):
            status, step = struct.unpack_from('<2I', data, at + D['R_STATUS'])
            if status in (0, D['STATUS_DONE']) and step < SWEEPS * STEPS: return data[at:at + TOTAL], status == D['STATUS_DONE']
        at = data.find(magic, at + 1)
    sys.exit(f"{path} doesn't have the test's results")

def rows(block, sweep, step, column=0):
    at = ROWS + (sweep * STEPS + step) * 192 * COLUMNS
    return [block[at + y * COLUMNS + column] for y in range(192)]

def pixels(block, sweep, step):
    # The captured pixels at the two columns on each row, as (red, green, blue), or None for the clear color
    at = ROWS + (sweep * STEPS + step) * 192 * COLUMNS
    def pixel(y, c):
        p = block[at + y * COLUMNS + c * 2] | block[at + y * COLUMNS + c * 2 + 1] << 8
        return None if p == D['CLEAR_MAGENTA'] else (p & 31, p >> 5 & 31, p >> 10 & 31)
    return [(pixel(y, 0), pixel(y, 1)) for y in range(192)]

def describeColors(block, sweep, step):
    # Each row drawn as red/green/blue, at the left column, then at the right one where it differs
    px = pixels(block, sweep, step)
    ys = [y for y in range(192) if px[y] != (None, None)]
    if not ys: return 'nothing drawn'
    color = lambda p: '/'.join(map(str, p)) if p else '-'
    return f"rows {ys[0]:3d}-{ys[-1]:3d}: " + ' '.join(color(px[y][0]) + ('' if px[y][1] == px[y][0] else '|' + color(px[y][1]))
                                                    for y in ys)

def describe(r):
    # The first screen row drawn, then the texture row on each screen row from there
    ys = [y for y in range(192) if r[y]]
    if not ys: return 'nothing drawn'
    return f"rows {ys[0]:3d}-{ys[-1]:3d}: " + ''.join('0123456789ABCDEFG'[v] if v < 17 else '?' for v in r[ys[0]:ys[-1] + 1])

a, doneA = load(args[0])
b, doneB = load(args[1]) if len(args) > 1 else (None, True)
print(f"status: {'done' if doneA else 'not finished'}" + ('' if b is None else f", other {'done' if doneB else 'not finished'}"))
print("Texture rows are shown 1-9 then A-G for 10-16, colors as red/green/blue; each step moves the quad up a game step")
for s in range(SWEEPS):
    print(f"Sweep {NAMES[s]}:")
    same = 0
    for i in range(STEPS):
        if COLORS[s]:
            ca = describeColors(a, s, i)
            if b is None:
                if everything or (ca.startswith('rows   0') or '-191:' in ca) and ca.count('/') < 12: print(f"  step {i:3d}  {ca}")
                continue
            cb = describeColors(b, s, i)
            if ca == cb: same += 1
            else: print(f"  step {i:3d}  this:  {ca}\n            other: {cb}")
            continue
        ra = rows(a, s, i)
        if rows(a, s, i, 1) != ra: print(f"  step {i:3d}: the two columns differ")
        if b is None:
            if everything or any(ra[:20]) or any(ra[172:]): print(f"  step {i:3d}  {describe(ra)}")
            continue
        rb = rows(b, s, i)
        if ra == rb: same += 1
        else: print(f"  step {i:3d}  this:  {describe(ra)}\n            other: {describe(rb)}")
    if b is not None: print(f"  {same} of {STEPS} steps match")
