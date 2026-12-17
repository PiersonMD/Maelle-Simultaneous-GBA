"""Host checks for the render probe report. Run with python3 -B tests/gpu3d/test_probe.py."""
from contextlib import redirect_stdout
import io
import struct
import unittest

import probe

HZ = 1_000_000  # One tick per microsecond keeps the fixture readable


def fixture():
    recs = [(0x4e464c47, HZ, 0, 0), (1, 0, 0, 0)]
    renderer, ui = 0x10000000, 0x10001000
    for thread, prio, cores, me, name in ((renderer, 15, 4, 1, b'GPU 3D'), (ui, 16, 4, 0, b'UI')):
        name = name.ljust(16, b'\0')
        recs += [(46, thread, prio, cores | (me << 8)),
                 (47, thread, int.from_bytes(name[:4], 'big'), int.from_bytes(name[4:8], 'big')),
                 (48, thread, int.from_bytes(name[8:12], 'big'), int.from_bytes(name[12:], 'big'))]
    for i in range(3730):
        recs.append((2, 0, 0, 0))
        slow = i % 4 == 0
        build = 4500 if slow else 1500
        t = 0xfffff000 + 30000 * i  # Wraps the 32-bit tick counter part way through
        ticks = [t, t + build, t + build + 5, t + build + 500, t + build + 17900, t + build + 18000]
        ticks = [x & 0xffffffff for x in ticks]
        recs.append((15, build + 18000, 0x103, 100))
        recs += [(43, *ticks[:3]), (44, *ticks[3:])]
        recs.append((45, ui, 3000 if slow else 0, 1))
        recs.append((45, renderer, 18000, 3))
    return b''.join(struct.pack('>4I', *r) for r in recs)


class ProbeTest(unittest.TestCase):
    def test_stages_and_threads(self):
        with redirect_stdout(io.StringIO()) as out:
            groups, diffs = probe.report(*probe.parse(fixture()))
        slow = groups[(0, True)]
        self.assertTrue(slow and all(r['cpu'] > probe.SLOW_MS for r in slow))
        self.assertIn('Renderer thread: GPU 3D (prio 15, core 2)', out.getvalue())
        top = diffs[0]
        self.assertEqual(top[1], 0x10001000)
        self.assertAlmostEqual(top[0], 3.0)
        text = out.getvalue().splitlines()
        row = next(line for line in text if line.strip().startswith('A slow'))
        self.assertAlmostEqual(float(row.split()[4]), 4.5, places=2)  # build stage


if __name__ == '__main__':
    unittest.main()
