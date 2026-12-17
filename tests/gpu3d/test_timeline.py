"""Host checks for the GPU timeline report. Run with python3 -B tests/gpu3d/test_timeline.py."""
from contextlib import redirect_stdout
import io
import struct
import unittest

import timeline

CLOCK = timeline.STAMP_HZ


def fixture(swap=False):
    # Frames 23 ms apart at the GPU clock, each with a UI frame of 1 ms clear + 2 ms compose and a render after it
    us = lambda t: int(t * CLOCK / 1e6)
    enc = (lambda v: timeline.swap64(v)) if swap else (lambda v: v)
    recs = [(0x4e464c47, 1000000, 0, 0), (42, CLOCK, 0, 0)]
    for i in range(3730):
        base = 10**9 + us(23000 * i)
        mode = int(120 <= i < 3720 and (i - 120) // 450 % 4 in (1, 2))
        fresh = i % 3 != 0
        recs.append((20, (2 << 24) + i, 0, i if fresh else 0xffffffff))
        recs.append((21, (2 << 24) + i, 0, mode))
        for slot, t in ((109, 0), (110, 1000), (111, 3000 if fresh else 1000)):
            v = enc(base + us(t))
            recs.append((40, slot, v >> 32, v & 0xffffffff))
        recs.append((13, 0, i, i))
        # Behind the UI in B, 5 ms later in A
        start = base + us(3000 if mode else 8000)
        for which, v in ((0, start), (1, start + us(19000))):
            v = enc(v)
            recs.append((41, which, v >> 32, v & 0xffffffff))
        recs.append((15, 22000 if mode else 19500, 0x103, 100))
    return b''.join(struct.pack('>4I', *r) for r in recs)


class TimelineTest(unittest.TestCase):
    def check(self, swap):
        with redirect_stdout(io.StringIO()) as out:
            steps, rows = timeline.report(*timeline.parse(fixture(swap)))
        self.assertAlmostEqual(sum(steps[(0, True, 'compose')]) / len(steps[(0, True, 'compose')]), 2.0, places=2)
        self.assertAlmostEqual(sum(steps[(1, False, 'clear')]) / len(steps[(1, False, 'clear')]), 1.0, places=2)
        behind = [r for r in rows if r[3] < 0.05]
        self.assertTrue(behind and all(r[0] == 1 for r in behind))
        self.assertIn('swapped' if swap else 'as read', out.getvalue())

    def test_order_as_read(self):
        self.check(False)

    def test_order_swapped(self):
        self.check(True)


if __name__ == '__main__':
    unittest.main()
