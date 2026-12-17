"""Host checks for the pacing trial. Run with python3 -B tests/gpu3d/test_pacing.py."""
from contextlib import redirect_stdout
import io
import struct
import unittest

import pacing


def fixture(hold=0):
    records = [(0x4e464c47, 1000000, 0, 0), (1, 0, 0, 0), (15, 18000, 0x103, 128)]
    for i in range(3730):
        tick = (0xffff0000 + 24000*i) & pacing.MASK
        mode = int(120 <= i < 3720 and (i-120)//450 % 4 in (1,2))
        slot = (i-120) % 450
        retry = slot == 52 and mode
        empty = slot == 51 or (slot == 52 and not mode)
        ticket = (1<<24) + i
        swap = 100+i
        records.extend([(2, tick, tick, 128), (20, ticket, tick, pacing.MASK if empty else i),
                        (21, ticket, (tick+200*retry) & pacing.MASK, mode | (retry<<2) | (hold<<3)),
                        (13, tick, swap, swap), (22, tick, swap, swap)])
    return b''.join(struct.pack('>4I', *r) for r in records)


class PacingTest(unittest.TestCase):
    def test_flip_gaps_and_retries(self):
        with redirect_stdout(io.StringIO()):
            polls, emu, flips, hz = pacing.parse(fixture())
            del flips[250]
            control, retry = pacing.report(polls, emu, flips, hz)
        self.assertEqual(len(control['pickup'])-len(control['flip']), 2)
        self.assertEqual(max(control['flip']), 72)
        self.assertEqual(max(retry['flip']), 48)
        self.assertEqual(sum(bool(p.flags & 4) for p in retry['polls']), 4)
        self.assertEqual(sum(retry['skip']), 4)

    def test_preclear_counts(self):
        data = fixture(hold=1) + b''.join(struct.pack('>4I', 50, *row)
                                          for row in [(1, 0, 1), (1, 1, 1), (0, 0, 0)])
        with redirect_stdout(io.StringIO()) as out:
            pacing.parse(data)
        self.assertIn('2 renders, 2 issued, 1 reused', out.getvalue())

    def test_hold_label(self):
        out = io.StringIO()
        with redirect_stdout(out):
            pacing.report(*pacing.parse(fixture(hold=1)))
        self.assertIn('Hold:', out.getvalue())
        self.assertIn('Held 4/4', out.getvalue())

    def test_torn_flip_dropped(self):
        data = fixture() + struct.pack('>4I', 22, 12345, 250, 250)
        with redirect_stdout(io.StringIO()):
            polls, emu, flips, hz = pacing.parse(data)
        self.assertNotIn(250, flips)

    def test_incomplete(self):
        with self.assertRaises(ValueError):
            pacing.parse(fixture()[:-1])
        with redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(ValueError, 'Incomplete'):
                pacing.report(*pacing.parse(fixture()[:160000]))


if __name__ == '__main__':
    unittest.main()
