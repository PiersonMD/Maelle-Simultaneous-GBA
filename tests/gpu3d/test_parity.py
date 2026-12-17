"""Host tests for the automatic multi-scale MSAA comparison."""
from contextlib import redirect_stdout
import io
import struct
import unittest

import parity


def fixture(frames=4680, wrong=False, inactive=False):
    rows = [(0x4e464c47, 1000000, 0, 0), (1, 0, 0, 0)]
    tick = 0xffff0000
    for i in range(frames):
        stage, local = divmod(i, 1560)
        scale = stage + 2
        trial = int(480 <= local < 1200)
        mode = (3 if wrong else scale) | (0 if inactive else 256)
        tick = (tick + (16683, 23000, 33000)[stage]) & 0xffffffff
        ticket = (1 << 24) | i
        rows.extend([(2, tick, tick, 128), (20, ticket, tick, i), (21, ticket, tick, trial | 8),
                     (51, ticket, mode, trial * 7), (13, tick, i, i), (22, tick, i, i)])
    return b''.join(struct.pack('>4I', *r) for r in rows)


class ParityTest(unittest.TestCase):
    def test_windows(self):
        with redirect_stdout(io.StringIO()):
            groups = parity.analyze(fixture())
        for scale, period in ((2, 16.683), (3, 23), (4, 33)):
            for mode in groups[scale]:
                self.assertEqual(mode['flip'], [period] * 678)
                self.assertEqual(len(mode['period']), 680)

    def test_invalid_runs(self):
        for args, reason in ((dict(frames=4500), 'Incomplete'), (dict(wrong=True), 'Wrong scale'),
                             (dict(inactive=True), 'No active MSAA')):
            with self.subTest(reason=reason), redirect_stdout(io.StringIO()), self.assertRaisesRegex(ValueError, reason):
                parity.analyze(fixture(**args))
