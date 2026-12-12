"""The hub room's generator (pc/tools/hub/build_hub.py, docs/HUB.md 6.3-6.5): budgets, clear entries, reachable
triggers, camera coverage, the shared hall bounds; disc-free. With RECVX_ISO: the donors resolve to own-CLUT pictures
and none of their bytes is in the shipped file."""
import os
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'hub'))
import build_hub   # noqa: E402
import rdx         # noqa: E402


class HubRoom(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data, cls.info = build_hub.compile_room()

    def test_checks(self):
        rep, err = build_hub.check(self.data, self.info)
        self.assertEqual(err, [])
        self.assertLessEqual(rep['triangles'], 12000)
        self.assertEqual(rep['walk_points'], rep['walk_points_seen'])

    def test_no_textures(self):
        self.assertNotIn(b'TIM2', self.data)
        h4 = rdx.u32(self.data, 0x20)
        self.assertEqual(self.data[h4:h4 + 8], b'\0\0\0\0' + build_hub.DONOR_MAGIC)
        n = rdx.u32(self.data, h4 + 8)
        self.assertEqual(len(self.data), h4 + 12 + 8 * n)
        for i in range(n):
            r, l, k, g = struct.unpack_from('<HBBI', self.data, h4 + 12 + 8 * i)
            self.assertEqual((r, l, k, g), tuple(build_hub.TEXTURES[i][1:]) + (build_hub.GINDEX + i,))

    def test_deterministic(self):
        self.assertEqual(build_hub.compile_room()[0], self.data)

    def test_hall_header(self):
        rev, boxes, spawns = build_hub.read_hall()
        self.assertGreaterEqual(rev, 1)
        self.assertLessEqual(len(boxes), 16)
        self.assertEqual(len(spawns), 8)
        pos = self.info['json']['positions']
        self.assertEqual([(p['px'], p['pz'], p['ay']) for p in pos], [tuple(map(float, s[:2])) + (s[2],) for s in spawns])

    def test_triggers(self):
        t = self.info['json']['triggers']
        self.assertEqual([r['type'] for r in t], [3, 3, 1, 1])
        self.assertEqual((t[2]['prm0'], t[3]['prm0'], t[2]['prm2']), (0, 1, build_hub.STEPS))

    @unittest.skipUnless(os.environ.get('RECVX_ISO'), 'needs the disc (RECVX_ISO)')
    def test_donors(self):
        full = build_hub.with_textures(self.data)
        self.assertGreater(len(full), len(self.data))
        self.assertLessEqual(len(full), 3 << 20)
        self.assertEqual(build_hub.donor_bytes_present(self.data), [])


if __name__ == '__main__':
    unittest.main()
