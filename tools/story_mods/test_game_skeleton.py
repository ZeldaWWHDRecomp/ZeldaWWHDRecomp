# SPDX-License-Identifier: MPL-2.0
"""game_skeleton.py: a skeleton and a clip's first frame from synthetic BFRES data, the glTF, and where it may go."""
import json
import math
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_skeleton as gs  # noqa: E402
import game_piece_model as piece  # noqa: E402
import notebook_model as base  # noqa: E402


class Blob:
    """A big-endian BFRES-like buffer with relative offsets, as the game's files store them."""
    def __init__(self):
        self.b = bytearray(b'FRES' + struct.pack('>I', 0x03040001) + b'\0' * 0x68)

    def add(self, data, align=4):
        while len(self.b) % align:
            self.b.append(0)
        at = len(self.b)
        self.b += data
        return at

    def put(self, fmt, at, *v):
        struct.pack_into('>' + fmt, self.b, at, *v)

    def rel(self, at, target):
        self.put('i', at, target - at)

    def string(self, s):
        return self.add(s.encode() + b'\0')


def skeleton_blob(euler=True):
    """center > arm (turned 90 degrees about z, 0.5 m out) and a clip turning arm by 45 degrees about x."""
    f = Blob()
    model = f.add(b'\0' * 0x20)
    skeleton = f.add(b'\0' * 0x20)
    f.rel(model + 0xC, skeleton)
    f.put('I', skeleton + 4, 0x1000 if euler else 0)
    f.put('H', skeleton + 8, 2)
    bones = f.add(b'\0' * 0x80)
    f.rel(skeleton + 0x14, bones)
    for i, (name, parent, rot, tr) in enumerate([('center', 0xFFFF, (0, 0, 0, 1), (0, 36.8, 0)), ('arm', 0, (0, 0, math.pi / 2, 1), (50, 0, 0))]):
        b = bones + 0x40 * i
        f.rel(b, f.string(name))
        f.put('H', b + 6, parent)
        f.put('3f', b + 0x14, 1, 1, 1)
        f.put('4f', b + 0x20, *rot)
        f.put('3f', b + 0x30, *tr)
    anim = f.add(b'\0' * 0x30)
    f.put('I', anim + 12, 0x1105)
    f.put('H', anim + 0x14, 1)
    array = f.add(b'\0' * 0x18)
    f.rel(anim + 0x20, array)
    f.put('I', array, 0x38 | (1 << 9))  # base scale, rotation, translation; a curve for rotation x
    f.rel(array + 4, f.string('arm'))
    f.put('B', array + 10, 1)
    f.rel(array + 0x14, f.add(struct.pack('>10f', 1, 1, 1, 0, 0, math.pi / 2, 1, 50, 0, 0)))
    curve = f.add(b'\0' * 0x24)
    f.rel(array + 0x10, curve)
    f.put('HHI4f', curve, 0x20 | (1 << 2), 2, 0x20, 0., 10., math.pi / 4 / 1000, 0.)  # int16 keys: 1000 = 45 degrees
    f.rel(curve + 0x20, f.add(struct.pack('>hh', 1000, 2000)))
    return base.Bfres(bytes(f.b)), model, anim


class GameSkeletonTest(unittest.TestCase):
    def test_euler_matches_the_game(self):
        # the quaternion turns as game_piece_model.bone_matrices' matrix (R = Rz Ry Rx)
        for angles in [(0.3, -0.7, 1.1), (math.pi / 2, 0, 0), (0.1, 0.2, -2.9)]:
            x, y, z, w = gs.euler_quaternion(*angles)
            q = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                 [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                 [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]

            class Src:
                pass
            f = Blob()
            sk = f.add(b'\0' * 0x20)
            f.put('I', sk + 4, 0x1000)
            f.put('H', sk + 8, 1)
            bones = f.add(b'\0' * 0x40)
            f.rel(sk + 0x14, bones)
            f.put('H', bones + 6, 0xFFFF)
            f.put('3f', bones + 0x14, 1, 1, 1)
            f.put('4f', bones + 0x20, *angles, 1)
            m, _ = piece.bone_matrices(base.Bfres(bytes(f.b)), sk)[0]
            for r in range(3):
                for c in range(3):
                    self.assertAlmostEqual(q[r][c], m[r][c], places=5)

    def test_skeleton_and_first_frame(self):
        src, model, anim = skeleton_blob()
        bones = gs.read_skeleton(src, model)
        self.assertEqual([(b['name'], b['parent']) for b in bones], [('center', -1), ('arm', 0)])
        self.assertEqual(bones[1]['translation'], [50, 0, 0])
        for got, want in zip(bones[1]['rotation'], gs.euler_quaternion(0, 0, math.pi / 2)):
            self.assertAlmostEqual(got, want, places=6)
        pose = gs.first_frame(src, anim, bones)
        rotation, translation = pose['arm']
        self.assertEqual(translation, [50, 0, 0])
        for got, want in zip(rotation, gs.euler_quaternion(math.pi / 4, 0, math.pi / 2)):  # the curve's first key
            self.assertAlmostEqual(got, want, places=5)

    def test_gltf(self):
        src, model, anim = skeleton_blob()
        bones = gs.read_skeleton(src, model)
        body = gs.gltf(bones, [('rest', gs.first_frame(src, anim, bones))])
        self.assertEqual(body[:4], b'glTF')
        length = struct.unpack_from('<I', body, 12)[0]
        doc = json.loads(body[20:20 + length])
        self.assertEqual([n['name'] for n in doc['nodes']], ['center', 'arm'])
        self.assertEqual(doc['nodes'][0]['children'], [1])
        self.assertAlmostEqual(doc['nodes'][0]['translation'][1], 0.368, places=6)  # metres
        self.assertEqual(doc['scenes'][0]['nodes'], [0])
        self.assertNotIn('meshes', doc)
        animation = doc['animations'][0]
        self.assertEqual(animation['name'], 'rest')
        self.assertEqual(sorted(c['target']['path'] for c in animation['channels']), ['rotation', 'translation'])

    def test_where_it_may_go(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaisesRegex(gs.SkeletonError, 'must contain PRIVATE'):
                gs.check_output(os.path.join(d, 'ah.glb'))
            package = os.path.join(d, 'pkg', 'assets')
            os.makedirs(package)
            with open(os.path.join(d, 'pkg', 'manifest.json'), 'w') as f:
                f.write('{}')
            with self.assertRaisesRegex(gs.SkeletonError, 'not inside a mod package'):
                gs.check_output(os.path.join(package, 'PRIVATE_ah.glb'))
            gs.check_output(os.path.join(d, 'PRIVATE_ah.glb'))

    def test_missing_archive(self):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, 'content', 'Common', 'Object'))
            with self.assertRaisesRegex(gs.SkeletonError, 'is not in your game files'):
                gs.export(d, 'Nope', None, [], os.path.join(d, 'PRIVATE_x.glb'))


if __name__ == '__main__':
    unittest.main()
