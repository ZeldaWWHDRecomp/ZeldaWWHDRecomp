# SPDX-License-Identifier: MPL-2.0
"""game_clips.py: a clips GLB bound by joint name to a game skeleton; a clip on a joint the model lacks is refused."""
import json
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_clips as gc  # noqa: E402
import actor_animation  # noqa: E402

BONES = [dict(name='center', parent=-1, translation=[0, 36.8, 0], rotation=[0, 0, 0, 1], scale=[1, 1, 1]),
         dict(name='backbone', parent=0, translation=[0, 0, 0], rotation=[0, 0, 0, 1], scale=[1, 1, 1]),
         dict(name='shoulderL', parent=1, translation=[4, 44, 2], rotation=[0, 0, 0, 1], scale=[1, 1, 1])]


def glb(names, channels_on, extra=None, clip='wave'):
    """nodes named `names`; one clip `clip` turning the nodes `channels_on` over a second"""
    binary = bytearray()
    accessors, views = [], []

    def add(values, kind):
        offset = len(binary)
        flat = [x for v in values for x in (v if isinstance(v, (list, tuple)) else [v])]
        binary.extend(struct.pack('<%df' % len(flat), *flat))
        views.append(dict(buffer=0, byteOffset=offset, byteLength=4 * len(flat)))
        entry = dict(bufferView=len(views) - 1, componentType=5126, count=len(values), type=kind)
        if kind == 'SCALAR':
            entry.update(min=[min(values)], max=[max(values)])
        accessors.append(entry)
        return len(accessors) - 1
    t = add([0.0, 1.0], 'SCALAR')
    samplers, channels = [], []
    for n in channels_on:
        samplers.append(dict(input=t, output=add([[0, 0, 0, 1], [0, 0, 0.7071, 0.7071]], 'VEC4')))
        channels.append(dict(sampler=len(samplers) - 1, target=dict(node=names.index(n), path='rotation')))
    doc = dict(asset=dict(version='2.0'), nodes=[dict(name=n) for n in names], animations=[dict(name=clip, samplers=samplers, channels=channels)],
               accessors=accessors, bufferViews=views, buffers=[dict(byteLength=len(binary))])
    if extra:
        doc.update(extra)
    body = json.dumps(doc).encode()
    body += b' ' * (-len(body) % 4)
    return struct.pack('<III', 0x46546C67, 2, 28 + len(body) + len(binary)) + struct.pack('<II', len(body), 0x4E4F534A) + body + \
        struct.pack('<II', len(binary), 0x004E4942) + bytes(binary)


class GameClipsTest(unittest.TestCase):
    def test_bound_by_name(self):
        doc, binary = gc.read_glb(glb(['shoulderL', 'center'], ['shoulderL']))
        bound = gc.bind(doc, BONES)
        self.assertEqual(bound['skins'][0]['joints'], [0, 1, 2])
        self.assertEqual(bound['animations'][0]['channels'][0]['target']['node'], 2)  # the game skeleton's shoulderL
        # a joint the clips file leaves out keeps the model's bind pose (metres)
        self.assertAlmostEqual(bound['nodes'][1]['translation'][1], 0.0)
        clips = actor_animation.clips(dict(document=bound, binary=binary, bones=[dict(name=b['name']) for b in BONES]))
        self.assertEqual([c['name'] for c in clips], ['wave'])
        self.assertEqual([r['name'] for r in clips[0]['bones']], ['center', 'backbone', 'shoulderL'])
        self.assertIn('rotation', clips[0]['bones'][2]['samples'])

    def test_unknown_joint_refused(self):
        doc, _ = gc.read_glb(glb(['shoulderL', 'tail'], ['tail']))
        with self.assertRaisesRegex(gc.ClipError, 'moves the joint tail, which .* does not have \\(its joints: center, backbone, shoulderL\\)'):
            gc.bind(doc, BONES)

    def test_no_animations_refused(self):
        doc, _ = gc.read_glb(glb(['center'], []))
        doc['animations'] = []
        with self.assertRaisesRegex(gc.ClipError, 'no animations'):
            gc.bind(doc, BONES)

    def test_copy_name(self):
        self.assertEqual(gc.copy_name('Ah'), 'AhM')
        with self.assertRaisesRegex(gc.ClipError, 'too long'):
            gc.copy_name('Abcdefghijk')

    def test_name_taken_refused(self):
        # the game has an archive of the copy's name: refused, so the copy never stands in for a game archive
        import tempfile
        import notebook_model as base
        with tempfile.TemporaryDirectory() as d:
            obj = os.path.join(d, 'content', 'Common', 'Object')
            os.makedirs(obj)
            for n in ('Ah', 'AhM'):
                with open(os.path.join(obj, n + '.szs'), 'wb') as f:
                    f.write(base.yaz0_stored(base.sarc({'x.bfres': b'FRES' + b'\0' * 60})))
            clips = os.path.join(d, 'c.glb')
            with open(clips, 'wb') as f:
                f.write(glb(['center'], ['center']))
            with self.assertRaisesRegex(gc.ClipError, 'archive named AhM already'):
                gc.build(d, 'Ah', 'ah', clips, os.path.join(d, 'out.szs'))

    @unittest.skipUnless(os.environ.get('WWHD_TEST_GAME'), 'set WWHD_TEST_GAME to a game folder to copy Ho Ho\'s archive')
    def test_same_name_new_content_rebuilt(self):
        # an updated package keeps its id, model id and clips file name: the copy is made again from the new clips
        # every time, never taken over from the last one
        import tempfile
        game = os.environ['WWHD_TEST_GAME']
        with tempfile.TemporaryDirectory() as d:
            clips, out = os.path.join(d, 'clips.glb'), os.path.join(d, 'copies', 'AhM.szs')
            with open(clips, 'wb') as f:
                f.write(glb(['center', 'backbone'], ['backbone'], clip='startle'))
            old = gc.build(game, 'Ah', 'ah', clips, out)
            with open(clips, 'wb') as f:
                f.write(glb(['center', 'backbone'], ['backbone'], clip='startle_new'))
            new = gc.build(game, 'Ah', 'ah', clips, out)
            self.assertEqual((old['own_clips'], new['own_clips']), (['startle'], ['startle_new']))
            self.assertNotEqual(old['archive_sha256'], new['archive_sha256'])
            with open(out, 'rb') as f:
                import hashlib
                self.assertEqual(hashlib.sha256(f.read()).hexdigest(), new['archive_sha256'])
            self.assertEqual(os.listdir(os.path.dirname(out)), ['AhM.szs'])  # no temporary file left behind

    @unittest.skipUnless(os.environ.get('WWHD_TEST_GAME'), 'set WWHD_TEST_GAME to a game folder to check against Ho Ho\'s model')
    def test_check_writes_nothing(self):
        # the editor's check (--check, out None): every check against the game's model, no copy written
        import tempfile
        game = os.environ['WWHD_TEST_GAME']
        with tempfile.TemporaryDirectory() as d:
            clips = os.path.join(d, 'clips.glb')
            with open(clips, 'wb') as f:
                f.write(glb(['center', 'backbone'], ['backbone'], clip='startle'))
            info = gc.build(game, 'Ah', 'ah', clips, None)
            self.assertTrue(info['checked'])
            self.assertEqual(info['own_clips'], ['startle'])
            self.assertIn('backbone', info['joints'])
            self.assertEqual(sorted(os.listdir(d)), ['clips.glb'])
            with open(clips, 'wb') as f:
                f.write(glb(['center', 'tail'], ['tail']))
            with self.assertRaisesRegex(gc.ClipError, 'joint tail'):
                gc.build(game, 'Ah', 'ah', clips, None)

    def test_not_a_glb(self):
        with self.assertRaisesRegex(gc.ClipError, 'not a GLB'):
            gc.read_glb(b'nope' * 8)


if __name__ == '__main__':
    unittest.main()
