"""Exercise repeated scale visits, menu pauses and interleaved timing rings."""
import contextlib
import io
import struct
import unittest

import switches


class SwitchTest(unittest.TestCase):
    def test_return_to_same_scale(self):
        rows = [(0x4e464c47, 1000000, 0, 0)]
        swap = 0
        for session, scale in enumerate((2, 3, 4, 2, 2), 1):
            rows.append((1, 0, 0, 0))
            for i in range(100):
                ticket = (session << 24) | i
                swap += 1
                t = (0xffff0000 + swap*16683) & 0xffffffff
                miss = session == 4 and i == 80
                rows.extend([(2,t,t,100), (60,ticket,scale | (miss << 4),t),
                             (20,ticket,t,0xffffffff if miss else i), (21,ticket,t,scale),
                             (61,ticket,scale | 24,5000), (15,8000,scale | 256,100),
                             (13,t,swap,swap), (22,t,swap,swap)])
            swap += 60
        data = b''.join(struct.pack('>4I', *r) for r in rows)
        with contextlib.redirect_stdout(io.StringIO()):
            result = switches.analyze(data)
        steady = [r for r in result if r[2] == 65]
        self.assertEqual([r[1] for r in steady], [2,3,4,2,2])
        self.assertEqual([r[3] for r in steady], [0,0,0,1,0])
        self.assertEqual(max(steady[3][4]), 33.366)
        self.assertEqual(steady[3][5], 1)
        self.assertEqual(len(steady[-1][6]), 35)
