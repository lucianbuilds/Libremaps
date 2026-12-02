"""Small, explicit fixtures test the independent real-pack verifier itself."""
import struct
import tempfile
import unittest
from pathlib import Path

import verify_routing_region as verifier


def pack(bans=()):
    nodes = [(37000000, -122000000, 0, 2),
             (37000000, -121999900, 2, 1),
             (37000000, -121999800, 3, 0)]
    edges = [(1, 1.0, 0, 0), (2, 5.0, 0, 0), (2, 1.0, 0, 0)]
    body = b''.join(struct.pack('<iiII', *n) for n in nodes)
    body += b''.join(struct.pack('<IfII', *e) for e in edges)
    body += b''.join(struct.pack('<II', *b) for b in bans) + b'\0'
    digest = 2166136261
    for byte in body:
        digest = ((digest ^ byte) * 16777619) & 0xffffffff
    return struct.pack('<4s7I', b'RNG1', 1, 3, 3, len(bans), 1, 1, digest) + body


class VerifierTests(unittest.TestCase):
    def load(self, data, profile=1):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'fixture.rng'
            path.write_bytes(data)
            return verifier.load(path, profile)

    def test_independent_shortest_path_and_no_path(self):
        graph = self.load(pack())
        self.assertEqual(verifier.shortest(graph, 0, 2)[0], 2.0)
        self.assertIsNone(verifier.shortest(graph, 2, 0)[0])
        self.assertEqual(graph['bytes'], len(pack()))

    def test_forbidden_turn_changes_path(self):
        graph = self.load(pack(((0, 2),)))
        self.assertEqual(verifier.shortest(graph, 0, 2)[0], 5.0)
        with self.assertRaisesRegex(ValueError, 'Nonadjacent'):
            self.load(pack(((1, 0),)))

    def test_corruption_and_wrong_profile_are_rejected(self):
        damaged = bytearray(pack())
        damaged[-2] ^= 1
        with self.assertRaisesRegex(ValueError, 'Checksum'):
            self.load(damaged)
        with self.assertRaisesRegex(ValueError, 'profile'):
            self.load(pack(), 2)


if __name__ == '__main__':
    unittest.main()
