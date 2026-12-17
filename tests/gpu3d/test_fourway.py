"""Synthetic balanced trial, including CPU wrap and delayed speculative timestamps."""
import contextlib
import io
import struct
import unittest

import fourway as fw


def fixture(bad=False):
    rows = [(0x4e464c47, 1000000, 0, 0), (1, 0, 0, 0)]
    previous = None
    for i in range(fw.END):
        mode = 0 if i < fw.START else 'ABCD'.index(fw.ORDER[(i-fw.START)//fw.BLOCK])
        tick = (0xffff0000 + 33360*i) & 0xffffffff
        stamp = (1 << 35) + i*33360*27
        ticket = (1 << 24) | i
        flags = mode | 8 | (i%3 << 4)
        if mode & 1 and i%3 == 0:
            flags |= 4
        def point(kind, t, key=ticket):
            return kind, key, t >> 32, t & 0xffffffff
        rows.extend([(2, tick, tick, 128), (20, ticket, tick, i), (21, ticket, tick, flags),
                     (52, stamp >> 32, stamp & 0xffffffff, 0), (13, tick, i, i), (22, tick, i, i),
                     point(54, stamp+10000), point(55, stamp+31360*27)])
        if previous:
            rows.append(previous)
        previous = point(56, stamp+32360*27) if mode & 2 else None
        rows.append((53, ticket, 0x104, mode | (12 if mode & 2 or bad else 0)))
    return b''.join(struct.pack('>4I', *r) for r in rows)


class FourWayTest(unittest.TestCase):
    def test_balance(self):
        rounds = [fw.ORDER[i:i+4] for i in range(0,16,4)]
        self.assertTrue(all(set(r) == set('ABCD') for r in rounds + list(zip(*rounds))))
        self.assertEqual(len({(a,b) for r in rounds for a,b in zip(r,r[1:])}), 12)

    def test_report(self):
        with contextlib.redirect_stdout(io.StringIO()):
            groups = fw.analyze(fixture())
        for group in groups:
            for label, row in group.items():
                self.assertEqual(row['gaps'], [1 if label in 'CD' else 2]*340)
                self.assertEqual(row['skips'], 0)
                self.assertEqual(row['issued'], 340 if label in 'CD' else 0)
                self.assertEqual(row['held'] > 0, label in 'BD')
                self.assertEqual(sum(row['depths'].values()), 340)

    def test_reject(self):
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(ValueError, 'Unexpected treatment'):
                fw.analyze(fixture(True))
            with self.assertRaisesRegex(ValueError, 'Incomplete session'):
                fw.analyze(fixture()[:160000])
