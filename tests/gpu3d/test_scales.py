"""Host tests for the scale trial's log format and coverage checks."""
from contextlib import redirect_stdout
import io
import struct
import unittest

import scales


def fixture():
    records = [(0x4e464c47, 1000000, 0, 0)]
    tick = 0xffff0000
    for n in range(scales.END + 720):
        ticket = (1 << 24) | n
        phase = min(n // 1536, 5)
        test = n >= scales.END or (n // 32) % 4 in (1, 2)
        flags = (phase % 2 + 2) | (test << 2) | (0, 8, 16)[phase // 2] | 16384 | (10 << 16)
        records.append((15, ticket, 8000 if test else 9000, flags))
        if n < scales.END and 32 <= n % 1536 < 64:
            records.extend([(16, ticket, 0, 0), (18, ticket, 2, 0), (18, ticket, 5, 0)])
        records.append((17, ticket, tick, 0xffffffff if n == 166 else n))
        records.append((19, ticket, tick, (tick + 4000) & 0xffffffff))
        tick = (tick + 16683) & 0xffffffff
    return b''.join(struct.pack('>4I', *r) for r in records)


class ScaleTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = fixture()

    def setUp(self):
        rows, self.hz = scales.load(self.raw)
        self.rows = rows[1]

    def check_report(self):
        out = io.StringIO()
        with redirect_stdout(out):
            result = scales.report(self.rows, self.hz)
        return result, out.getvalue()

    def test_complete(self):
        result, text = self.check_report()
        self.assertTrue(result)
        self.assertEqual(text.count('-1.000 ms'), 6)
        self.assertIn('12.683', text)
        self.assertIn('    1     1', text)
        self.assertIn('3x at', text)

    def test_failures(self):
        self.rows[16][0] = 32, 1, 0
        self.rows[18][0] = 32, 2, 0xffffffff
        ok, text = self.check_report()
        self.assertFalse(ok)
        self.assertIn('2 failed checks', text)

    def test_incomplete(self):
        self.rows[18].clear()
        self.assertFalse(self.check_report()[0])
        with self.assertRaises(ValueError):
            scales.load(self.raw[:-1])

    def test_wrong_mode(self):
        self.rows[15][100] = 100, 8000, 3
        with self.assertRaises(ValueError):
            self.check_report()


if __name__ == '__main__':
    unittest.main()
