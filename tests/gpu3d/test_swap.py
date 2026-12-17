"""Host checks for the swap timing report. Run with python3 -B tests/gpu3d/test_swap.py."""
from contextlib import redirect_stdout
import io
import struct
import unittest

import swap

HZ = 1_000_000  # CPU ticks of one microsecond keep the fixture readable


def fixture():
    us = lambda t: int(t * swap.STAMP_HZ / 1e6)
    recs = [(0x4e464c47, HZ, 0, 0)]
    for i in range(400):
        base = 10**9 + us(25000 * i)
        mode = i % 2
        cpu0 = 5_000_000 + 25000 * i  # CPU time of the GPU's base stamp
        recs += [(20, (2 << 24) + i, 0, i), (21, (2 << 24) + i, 0, mode)]
        # copy TV at 3 ms, copy GamePad 0.25 ms later, swap 1.45 ms after that
        for slot, t in ((109, 0), (116, 3000), (118, 3250), (119, 4700)):
            v = base + us(t)
            recs.append((40, slot, v >> 32, v & 0xffffffff))
            recs.append((49, slot, cpu0 + t, 0))
        recs.append((13, 0, 100 + i, 100 + i))
        recs.append((22, cpu0 + 4600, 100 + i, 100 + i))  # The flip 0.1 ms before the swap passes
        start = base + us(4700 + (1450 if mode else 6000))
        clear = base + us(4700 + 200)
        for which, v in ((0, start), (1, start + us(17400))):
            recs.append((41, which, v >> 32, v & 0xffffffff))
        if mode:
            for which, v in ((0, clear), (1, clear + us(1000))):
                recs.append((49, which, v >> 32, v & 0xffffffff))
        recs.append((15, 22000 if mode else 19300, 0x103, 100))
    return b''.join(struct.pack('>4I', *r) for r in recs)


class SwapTest(unittest.TestCase):
    def test_renderer_drain_during_ui_pickup(self):
        rows = list(struct.iter_unpack('>4I', fixture()))
        # Drain the renderer's ring between pickup and UI stamps, as on hardware.
        start = next(i for i, row in enumerate(rows) if row[0:2] == (49, 0))
        pair = rows[start:start + 2]
        del rows[start:start + 2]
        pickup = next(i for i, row in enumerate(rows) if row[0] == 21 and row[3] == 1)
        rows[pickup + 1:pickup + 1] = pair + [(40, 117, 0xffffffff, 0xffffffff)]
        data = b''.join(struct.pack('>4I', *r) for r in rows)
        frames, renders, flips, hz = swap.parse(data)
        self.assertNotIn(0, frames[1]['cpu'])
        self.assertEqual(renders[1]['clear'], tuple((b << 32) | c for _, _, b, c in pair))
        with redirect_stdout(io.StringIO()):
            _, groups = swap.report(frames, renders, flips, hz)
        self.assertEqual(groups[('B', 'slow')]['early clear between UI and render (%)'][0], 100)

    def test_report(self):
        with redirect_stdout(io.StringIO()):
            steps, groups = swap.report(*swap.parse(fixture()))
        med = lambda v: sorted(v)[len(v) // 2]
        self.assertAlmostEqual(med(steps[('B', 'fresh', 'swap')]), 1.45, places=2)
        self.assertAlmostEqual(med(steps[('A', 'fresh', 'copy GamePad')]), 0.25, places=2)
        self.assertAlmostEqual(med(steps[('A', 'fresh', 'swap done - its flip')]), 0.1, places=2)
        slow = groups[('B', 'slow')]
        self.assertAlmostEqual(med(slow['UI end -> render start']), 1.45, places=2)
        self.assertAlmostEqual(med(slow['clear between: clear time']), 1.0, places=2)
        # A's render ends 3.1 ms into B's UI frame, so that UI was not queued after A.
        self.assertFalse(slow.get('gap after previous render'))
        self.assertAlmostEqual(med(groups[('A', 'fast')]['gap after previous render']), 1.45, places=2)
        self.assertEqual(sum(groups[('A', 'fast')]['early clear between UI and render (%)']), 0)


if __name__ == '__main__':
    unittest.main()
