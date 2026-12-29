#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Tests of the mod stage builder (stage_builder.py): the chunk files, the room table, the collision's group
levels and exits, the ground model reader and the recipe checks, on generated data. With WWHD_TEST_GAME=<game
folder> it also builds a one-room and a two-room stage from the player's files and reads the archives back."""
import json
import math
import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import stage_builder as sb  # noqa: E402
import stage_events as se  # noqa: E402
import notebook_model as base  # noqa: E402
import game_piece_model as gp  # noqa: E402


def archive(path):
    with open(path, 'rb') as f:
        return dict(base.shaderprep.sarc(base.shaderprep.yaz0(f.read())))


def write_glb(path, meshes, materials):
    """meshes: [(name, material index, positions in metres, triangles)] -> a GLB with one node per mesh"""
    binary = bytearray()
    views, accessors, gl_meshes, nodes = [], [], [], []

    def part(body):
        binary.extend(b'\0' * (-len(binary) % 4))
        views.append({'buffer': 0, 'byteOffset': len(binary), 'byteLength': len(body)})
        binary.extend(body)
        return len(views) - 1
    for name, material, pos, tris in meshes:
        pv = part(struct.pack('<%df' % (3 * len(pos)), *[x for p in pos for x in p]))
        accessors.append({'bufferView': pv, 'componentType': 5126, 'count': len(pos), 'type': 'VEC3'})
        pa = len(accessors) - 1
        iv = part(struct.pack('<%dH' % (3 * len(tris)), *[i for t in tris for i in t]))
        accessors.append({'bufferView': iv, 'componentType': 5123, 'count': 3 * len(tris), 'type': 'SCALAR'})
        gl_meshes.append({'name': name, 'primitives': [{'attributes': {'POSITION': pa}, 'indices': len(accessors) - 1, 'material': material}]})
        nodes.append({'mesh': len(gl_meshes) - 1, 'name': name})
    doc = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': list(range(len(nodes)))}], 'nodes': nodes, 'meshes': gl_meshes,
           'materials': [{'name': m} for m in materials], 'buffers': [{'byteLength': len(binary)}], 'bufferViews': views, 'accessors': accessors}
    text = json.dumps(doc).encode()
    text += b' ' * (-len(text) % 4)
    binary.extend(b'\0' * (-len(binary) % 4))
    body = struct.pack('<I4s', len(text), b'JSON') + text + struct.pack('<I4s', len(binary), b'BIN\0') + bytes(binary)
    with open(path, 'wb') as f:
        f.write(b'glTF' + struct.pack('<II', 2, 12 + len(body)) + body)


def box_room(x0, x1):
    """a floor (two strips) and four walls facing inwards, metres; floor at y 0"""
    pos, tris = [], []

    def quad(a, b, c, d):
        k = len(pos)
        pos.extend((a, b, c, d))
        tris.extend(((k, k + 1, k + 2), (k, k + 2, k + 3)))
    mid = x1 - 3
    quad((x0, 0, -5), (x0, 0, 5), (mid, 0, 5), (mid, 0, -5))     # floor, up
    quad((mid, 0, -5), (mid, 0, 5), (x1, 0, 5), (x1, 0, -5))     # the far strip (the exit)
    quad((x0, 0, -5), (x1, 0, -5), (x1, 4, -5), (x0, 4, -5))     # walls
    quad((x0, 0, 5), (x0, 4, 5), (x1, 4, 5), (x1, 0, 5))
    quad((x0, 0, -5), (x0, 4, -5), (x0, 4, 5), (x0, 0, 5))
    quad((x1, 0, -5), (x1, 0, 5), (x1, 4, 5), (x1, 4, -5))
    return pos, tris


def template_dzs():
    rows = [(0x28, 0, 0, [0xC0, 1]), (0x50, 0, 0, [0xC1, 0])]
    return sb.write_dz([
        ('STAG', 1, struct.pack('>ffBBHI4x', 1.0, 10000.0, 3, (12 << 1), 0x8002, 0x00040000)),
        ('RTBL', 2, sb.rtbl(rows)),
        ('EnvR', 2, bytes(8) + bytes([1] * 8)),
        ('Pale', 1, b'P' * 0x2C),
        ('TRES', 1, b'T' * 0x20),
        ('SCLS', 1, sb.scls_entry('sea', 1, 34)),
        ('RCAM', 1, b'C' * 0x14),
    ])


def kit_dzr():
    return sb.write_dz([('SCLS', 1, sb.scls_entry('sea', 1, 34)), ('FILI', 1, bytes.fromhex('5fec5f0200000000')), ('LBNK', 12, b'\xff' * 12),
                        ('PLYR', 1, bytes(0x20)), ('ACTR', 1, bytes(0x20)), ('LGTV', 1, b'L' * 0x1C)])


def recipe(rooms=1, doors=False):
    r = {'format': 1, 'name': 'Zabc123', 'template': 'Cave01', 'kind': 'cave', 'entrance': {'stage': 'sea', 'room': 34, 'point': 1}, 'rooms': [], 'doors': []}
    for k in range(rooms):
        r['rooms'].append({'room': k, 'kit': {'stage': 'Cave01', 'room': k}, 'ground': '/x.glb', 'spawns': [{'point': k, 'position': [0, 0, 0], 'angle': 90}],
                           'exits': [{'min': [100, -100, -500], 'max': [400, 100, 500], 'to': {'stage': 'sea', 'room': 34, 'point': 1}}]})
    if doors:
        r['doors'] = [{'position': [-1000, -200, 0], 'angle': 270, 'rooms': [0, 1]}]
    return r


class ChunkFiles(unittest.TestCase):
    def test_round_trip_and_room_table(self):
        d = template_dzs()
        chunks = sb.read_dz(d)
        self.assertEqual([c[0] for c in chunks], ['STAG', 'RTBL', 'EnvR', 'Pale', 'TRES', 'SCLS', 'RCAM'])
        t = sb.chunk(chunks, 'RTBL')
        self.assertEqual(sb.read_rtbl(d, t[3], t[1]), [(0x28, 0, 0, [0xC0, 1]), (0x50, 0, 0, [0xC1, 0])])
        for tag, count, data, at in chunks:
            self.assertEqual(at % 4, 0)

    def test_stage_file(self):
        r = recipe(2, doors=True)
        d = sb.build_dzs(template_dzs(), r)
        chunks = sb.read_dz(d)
        tags = [c[0] for c in chunks]
        self.assertNotIn('TRES', tags)          # the template's treasure is its own rooms'
        for kept in ('Pale', 'RCAM'):
            self.assertIn(kept, tags)
        stag = sb.chunk(chunks, 'STAG')[2]
        self.assertEqual(stag[9] >> 1, 15)      # save slot 15
        self.assertEqual(struct.unpack_from('>H', stag, 0xA)[0] & 3, 0)  # map mode 0
        self.assertEqual((struct.unpack_from('>I', stag, 0xC)[0] >> 16) & 7, 4)  # a cave
        scls = sb.chunk(chunks, 'SCLS')
        self.assertEqual(scls[1], 1)            # the stage-level exit list: the entrance
        self.assertEqual(scls[2][:12], sb.scls_entry('sea', 1, 34))
        envr = sb.chunk(chunks, 'EnvR')
        self.assertEqual((envr[1], envr[2][8:16]), (2, bytes([1] * 8)))
        door = sb.chunk(chunks, 'TGDR')[2]
        self.assertEqual(door[:6], b'door10')
        ax, = struct.unpack_from('>H', door, 0x18)
        self.assertEqual((ax & 0x3F, (ax >> 6) & 0x3F), (0, 1))
        sb.check_room_table(d, r['doors'])
        t = sb.chunk(chunks, 'RTBL')
        self.assertEqual(sb.read_rtbl(d, t[3], t[1]), [(0x28, 0, 0, [0xC0, 1]), (0x50, 0, 0, [0xC1, 0])])

    def lit_template(self):
        """a template with a light of its own: 3 rows (EnvR), 2 colour sets, 3 palettes, 2 sky colours (HD sizes)"""
        def pale(k):
            p = bytearray(bytes([0x10 * k + 1]) * sb.PALE_SIZE)
            p[0x21] = k % 2
            struct.pack_into('>ff', p, 0x24, 100.0 * k, 5000.0)
            return bytes(p)
        colo = bytes([0, 0, 0, 1, 1, 0, 0, 0]) + struct.pack('>f', 0.5) + bytes([2] * 6 + [0, 0]) + struct.pack('>f', 0.5)
        chunks = [c[:3] for c in sb.read_dz(template_dzs()) if c[0] not in ('Pale', 'EnvR')]
        return sb.write_dz(chunks[:2] + [('EnvR', 3, bytes(8) + bytes([1] * 8) + bytes([0] * 4 + [1] * 4)), ('Colo', 2, colo),
                                         ('Pale', 3, b''.join(pale(k) for k in range(3))), ('Virt', 2, b'v' * sb.VIRT_SIZE + b'w' * sb.VIRT_SIZE)] + chunks[2:])

    def test_room_light(self):
        tmpl = self.lit_template()
        r = recipe(3, doors=True)
        r['joins'] = [[1, 2]]
        # without a room light the output is the old one, byte for byte
        plain = sb.build_dzs(tmpl, r)
        r['lights'] = {'warm': {'ambient': '#402010', 'light_colour': '#ffc080', 'fog_colour': '#301808', 'fog_near': 2, 'fog_far': 40},
                       'pick': {'room': 1}}
        self.assertEqual(sb.build_dzs(tmpl, r), plain)  # (named lights no room uses change nothing)
        r['rooms'][0]['light'] = 'warm'
        r['rooms'][1]['light'] = 'warm'
        r['rooms'][2]['light'] = {'actor_ambient': '#000000', 'fog_far': 8}
        sb.check_recipe(r)
        got = {c[0]: (c[1], c[2]) for c in sb.read_dz(sb.build_dzs(tmpl, r))}
        envr = got['EnvR'][1]
        rows = [envr[8 * k:8 * k + 8] for k in range(3)]
        colo = [got['Colo'][1][12 * k:12 * k + 12] for k in range(got['Colo'][0])]
        pale = [got['Pale'][1][sb.PALE_SIZE * k:sb.PALE_SIZE * (k + 1)] for k in range(got['Pale'][0])]
        # the template's entries stay first, unchanged; the lights' are appended
        old = {c[0]: (c[1], c[2]) for c in sb.read_dz(tmpl)}
        self.assertEqual(got['Colo'][1][:24], old['Colo'][1][:24])
        self.assertEqual(got['Pale'][1][:3 * sb.PALE_SIZE], old['Pale'][1][:3 * sb.PALE_SIZE])
        self.assertEqual(got['Virt'], old['Virt'])  # (rows of the stage's own light keep its sky colours)
        # rooms 0 and 1 share the named light (their kit rooms' own rows 0 and 1 differ) ...
        for k in (0, 1):
            for ci in rows[k]:
                self.assertGreaterEqual(ci, 2)
                for pi in colo[ci][:6]:
                    p = pale[pi]
                    self.assertGreaterEqual(pi, 3)
                    self.assertEqual((p[0x09:0x0C], p[0x06:0x09], p[0x1E:0x21]), (bytes.fromhex('ffc080'), bytes.fromhex('402010'), bytes.fromhex('301808')))
                    self.assertEqual(struct.unpack_from('>ff', p, 0x24), (200.0, 4000.0))
        # room 2: only its fields change; everything else is the base palette's
        for ci in rows[2]:
            for pi in colo[ci][:6]:
                p = pale[pi]
                self.assertEqual(p[0:3], bytes(3))
                self.assertEqual(struct.unpack_from('>f', p, 0x28)[0], 800.0)
                self.assertIn(p[3:0x24], [q[3:0x24] for q in pale[:3]])
        # one named light is one row for all its rooms (the first room's base): rooms 0 and 1 have the same entry
        self.assertEqual(rows[0], rows[1])
        # a row of the stage's light by number, without fields: the old entries
        r['rooms'][2]['light'] = 'pick'
        got = {c[0]: (c[1], c[2]) for c in sb.read_dz(sb.build_dzs(tmpl, r))}
        self.assertEqual(got['EnvR'][1][16:24], bytes([1] * 8))

    def test_water_colour(self):
        # only the base colour of the room's model 1 changes (PaletteHD mBG1_C0, 0x0C), in every palette of the room's row
        tmpl = self.lit_template()
        r = recipe(2, doors=True)
        plain = {c[0]: (c[1], c[2]) for c in sb.read_dz(sb.build_dzs(tmpl, r))}
        r['rooms'][1]['light'] = {'water_colour': '#123c8c'}
        sb.check_recipe(r)
        got = {c[0]: (c[1], c[2]) for c in sb.read_dz(sb.build_dzs(tmpl, r))}
        self.assertEqual(got['EnvR'][1][:8], plain['EnvR'][1][:8])  # the other room's light stays
        self.assertEqual(got['Pale'][1][:len(plain['Pale'][1])], plain['Pale'][1])
        old = [plain['Pale'][1][sb.PALE_SIZE * k:sb.PALE_SIZE * (k + 1)] for k in range(plain['Pale'][0])]
        for ci in got['EnvR'][1][8:16]:
            for pi in got['Colo'][1][12 * ci:12 * ci + 6]:
                p = got['Pale'][1][sb.PALE_SIZE * pi:sb.PALE_SIZE * (pi + 1)]
                self.assertEqual(p[0x0C:0x0F], bytes.fromhex('123c8c'))
                self.assertIn(p[:0x0C] + p[0x0F:], [q[:0x0C] + q[0x0F:] for q in old])
        r['rooms'][1]['light'] = {'water_colour': 'blue'}
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)

    def test_room_light_from_another_stage(self):
        tmpl = self.lit_template()
        other = sb.write_dz([('EnvR', 5, bytes(32) + bytes([1] * 8)), ('Colo', 2, bytes(12) + bytes([1] * 6 + [0, 0]) + struct.pack('>f', 0.7)),
                             ('Pale', 2, bytes(sb.PALE_SIZE) + bytes([0x77] * 0x21) + b'\x01' + bytes(sb.PALE_SIZE - 0x22)),
                             ('Virt', 2, b'a' * sb.VIRT_SIZE + b'b' * sb.VIRT_SIZE)])
        r = recipe(2, doors=True)
        r['rooms'][1]['light'] = {'stage': 'M_NewD2', 'room': 4, 'fog_colour': '#000000'}
        sb.check_recipe(r)
        got = {c[0]: (c[1], c[2]) for c in sb.read_dz(sb.build_dzs(tmpl, r, None, {'M_NewD2': other}))}
        self.assertEqual(got['EnvR'][1][:8], bytes(8))  # room 0 keeps its row
        ci = got['EnvR'][1][8]
        self.assertTrue(all(c == ci for c in got['EnvR'][1][8:16]) and ci == 2)
        pi = got['Colo'][1][12 * ci]
        p = got['Pale'][1][sb.PALE_SIZE * pi:sb.PALE_SIZE * (pi + 1)]
        self.assertEqual((p[0], p[0x1E:0x21]), (0x77, bytes(3)))
        # its sky colour entry came along, renumbered
        self.assertEqual(got['Virt'][0], 3)
        self.assertEqual(got['Virt'][1][sb.VIRT_SIZE * p[0x21]:sb.VIRT_SIZE * (p[0x21] + 1)], b'b' * sb.VIRT_SIZE)
        self.assertEqual(struct.unpack_from('>f', got['Colo'][1], 12 * ci + 8)[0], struct.unpack('>f', struct.pack('>f', 0.7))[0])

    def test_scroll_curves(self):
        """an extra material's own scroll: whole repeats over the loop, Hermite segments through the keys, a wobble on top"""
        self.assertEqual([gp.scroll_shift(v, 600) for v in (0, 0.5, -0.25, 0.01, -0.01)], [0, 10, -5, 1, -1])
        curves = gp.scroll_curves({'u': 0.5}, 600)
        self.assertEqual(list(curves), [0x10])
        frames, coeffs = curves[0x10]
        self.assertEqual(frames, [0.0, 599.0])
        self.assertAlmostEqual(sum(coeffs[0]), 10.0, places=5)  # the end of the segment: ten repeats on
        curves = gp.scroll_curves({'v': -1, 'wobble': {'u': 0.1, 'seconds': 2}}, 600)
        frames, coeffs = curves[0x10]
        self.assertEqual(len(frames), 8 * 10 + 1)  # ten wobbles of 2 s, eight keys each
        for (f0, c), f1 in zip(zip(frames, coeffs), frames[1:]):
            here = lambda f: 0.1 * math.sin(2 * math.pi * 10 * f / 599)
            self.assertAlmostEqual(c[0], here(f0), places=5)
            self.assertAlmostEqual(sum(c), here(f1), places=5)  # each segment ends where the next begins
        self.assertAlmostEqual(sum(curves[0x14][1][0]), -20.0, places=4)  # 1 repeat a second for 20 s
        for good in ({'u': 1}, {'v': -0.2, 'wobble': {'u': 0.05, 'seconds': 3}}, {'wobble': {'v': 1, 'seconds': 0.5}}):
            self.assertTrue(sb.check_scroll(good), good)
        for bad in ({}, {'u': 0}, {'u': 11}, {'w': 1}, {'u': True}, {'u': 1, 'wobble': {'u': 0.1}}, {'wobble': {'seconds': 2}},
                    {'u': 1, 'wobble': {'u': 2, 'seconds': 2}}, {'u': 1, 'wobble': {'u': 0.1, 'seconds': 30}}):
            self.assertFalse(sb.check_scroll(bad), bad)
    def test_room_light_vector(self):
        """a light's light_* fields make the room's light vector (LGTV): the kit's entry with them changed, or the default"""
        kit = struct.pack('>4f2f3BB', 1410.0, 1469.0, -823.0, 1.0, 1.0, 1.0, 255, 255, 255, 0)
        self.assertEqual(sb.light_vector(kit, {}), kit)
        got = struct.unpack('>4f2f3BB', sb.light_vector(kit, {'light_from': {'x': -6000, 'y': 300, 'z': 50}, 'light_power': 3, 'light_hd': [2, 0.5],
                                                               'light_tint': '#ff3000', 'light_flicker': 200}))
        self.assertEqual(got, (-6000.0, 300.0, 50.0, 3.0, 2.0, 0.5, 255, 0x30, 0, 200))
        self.assertEqual(struct.unpack('>4f', sb.light_vector(None, {'light_power': 0.5})[:16]), (0.0, 20000.0, 0.0, 0.5))
        for good in ({'light_from': {'x': 0, 'y': 1, 'z': 2}}, {'light_power': 0.8}, {'light_hd': [1, 1]}, {'light_tint': '#ffffff'}, {'light_flicker': 0}):
            self.assertTrue(sb.check_light(good), good)
        for bad in ({'light_from': {'x': 0, 'y': 1}}, {'light_power': 11}, {'light_power': True}, {'light_hd': [1]}, {'light_hd': [1, 20]},
                    {'light_tint': 'red'}, {'light_flicker': 256}, {'light_flicker': 1.5}, {'fog_near': 10, 'fog_far': 5}):
            self.assertFalse(sb.check_light(bad), bad)

    def test_room_light_checks(self):
        ok = recipe(2, doors=True)
        ok['lights'] = {'cold': {'light_colour': '#4060ff'}}
        ok['rooms'][0]['light'] = 'cold'
        sb.check_recipe(ok)
        for path, value in [(('rooms', 0, 'light'), 'warm'), (('rooms', 0, 'light'), {'fog_far': 0}), (('rooms', 0, 'light'), {'fog_near': 9, 'fog_far': 8}),
                            (('rooms', 0, 'light'), {'ambient': 'red'}), (('rooms', 0, 'light'), {'hour': 3}), (('rooms', 0, 'light'), {'room': 64}),
                            (('lights',), {'Cold': {}}), (('lights',), {'n%d' % k: {} for k in range(17)}), (('light',), {'room': 2}),
                            (('lights',), {k: {'stage': k} for k in ('sea', 'kindan', 'Siren', 'M_NewD2', 'M_Dai')})]:
            r = json.loads(json.dumps(ok))
            at = r
            for k in path[:-1]:
                at = at[k]
            at[path[-1]] = value
            with self.assertRaises(sb.BuildError, msg=repr((path, value))):
                sb.check_recipe(r)
        # the tables' indices are bytes
        t = sb.LightTables([])
        t.colo = [bytes([k]) for k in range(255)]
        with self.assertRaises(sb.BuildError):
            t._add(t.colo, b'new', 'colour set')

    def test_light_from_another_stage(self):
        r = recipe(2, doors=True)
        r['light'] = {'stage': 'sea', 'room': 2}
        sb.check_recipe(r)
        base_chunks = [c[:3] for c in sb.read_dz(template_dzs()) if c[0] != 'Pale']
        tmpl = sb.write_dz(base_chunks[:3] + [('Colo', 1, b'c' * 0xC), ('Pale', 1, b'p' * 0x2C), ('Virt', 1, b'v' * 0x24)] + base_chunks[3:])
        light = sb.write_dz([('EnvR', 3, bytes(8) + bytes([1] * 8) + bytes([7] * 8)), ('Colo', 2, b'C' * 0x18), ('Pale', 2, b'P' * 0x58),
                             ('Virt', 2, b'V' * 0x48), ('LGHT', 1, b'L' * 0x1C)])
        chunks = sb.read_dz(sb.build_dzs(tmpl, r, light))
        got = {c[0]: (c[1], c[2]) for c in chunks}
        # the light stage's colour sets, palettes, sky colours and lights replace the template's ...
        self.assertEqual(got['Colo'], (2, b'C' * 0x18))
        self.assertEqual(got['Pale'], (2, b'P' * 0x58))
        self.assertEqual(got['Virt'], (2, b'V' * 0x48))
        self.assertEqual(got['LGHT'], (1, b'L' * 0x1C))
        # ... and every room takes the light stage room's environment entry
        self.assertEqual(got['EnvR'], (2, bytes([7] * 16)))
        # the rest of the template stays
        self.assertIn('RCAM', got)
        # without "light": the template's own light
        chunks = sb.read_dz(sb.build_dzs(tmpl, recipe(2, doors=True)))
        self.assertEqual({c[0]: c[2] for c in chunks}['Pale'], b'p' * 0x2C)
        for bad in ({'stage': 'sea', 'room': 64}, {'stage': ''}, 'sea'):
            r['light'] = bad
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(r)

    def test_room_table_check_finds_a_missing_neighbour(self):
        d = sb.write_dz([('RTBL', 2, sb.rtbl([(0, 0, 0, [0xC0, 1]), (0, 0, 0, [0xC1])]))])
        with self.assertRaises(sb.BuildError):
            sb.check_room_table(d, [{'rooms': [0, 1]}])

    def test_room_triangle_limits(self):
        """a room's visible model may have Nintendo's most (40,000; Hyrule Castle 34,584), its collision stays at 20,000;
        a room past that with no _col mesh is told to give it one"""
        self.assertEqual((sb.MAX_VISIBLE_TRIANGLES, sb.MAX_TRIANGLES), (40000, 20000))
        n = 20001
        verts = [(float(i % 200) * 10, 0.0, float(i // 200) * 10) for i in range(202 * 2)]
        tris = [(i % 200, i % 200 + 1, i % 200 + 200, 0) for i in range(n)]
        with self.assertRaisesRegex(sb.BuildError, 'collision exceeds 20000 triangles.*_col mesh'):
            sb.build_dzb(verts, tris, 0)

    def test_room_file(self):
        r = recipe(1)['rooms'][0]
        r['spawns'].append({'point': 5, 'position': [1, 2, 3], 'angle': 180, 'start': 'fall'})
        d = sb.build_dzr(kit_dzr(), 0, r)
        chunks = sb.read_dz(d)
        self.assertEqual([c[0] for c in chunks], ['FILI', 'LBNK', 'PLYR', 'SCLS', 'LGTV'])
        plyr = sb.chunk(chunks, 'PLYR')
        self.assertEqual(plyr[1], 2)
        e = plyr[2][0x20:0x40]
        self.assertEqual(e[:4], b'Link')
        self.assertEqual(struct.unpack_from('>I', e, 8)[0], 0xFFFFF000)  # start mode 15 (fall), room 0
        self.assertEqual(e[0x1D], 5)
        self.assertEqual(struct.unpack_from('>h', e, 0x1A)[0], -32768)
        scls = sb.chunk(chunks, 'SCLS')
        self.assertEqual(scls[2][:12], sb.scls_entry('sea', 1, 34))
        # a door spawn: start mode 6, the game's SHUTTER_START (the door opens, Link dashes in from its doorway)
        r['spawns'].append({'point': 6, 'position': [4, 5, 6], 'angle': -90, 'start': 'door', 'door': 0})
        plyr = sb.chunk(sb.read_dz(sb.build_dzr(kit_dzr(), 0, r)), 'PLYR')
        self.assertEqual(plyr[1], 3)
        self.assertEqual(struct.unpack_from('>I', plyr[2][0x40:0x60], 8)[0], 0xFFFF6000)

    def test_door_spawn_keeps_its_doorway(self):
        """a door spawn with no floor under its doorway stays there (the game finds the door within 10 units)"""
        room = {'room': 0, 'spawns': [{'point': 0, 'position': [5000, 0, 5000], 'start': 'door', 'door': 0}]}
        notes = sb.snap_spawns(room, [((0, 0, 0), (100, 0, 0), (0, 0, 100))])
        self.assertEqual(room['spawns'][0]['position'], [5000, 0, 5000])
        self.assertIn('stays there', notes[0])


class Phase2(unittest.TestCase):
    def test_actors_doors_joins(self):
        r = recipe(3, doors=True)
        r['doors'][0].update(name='door10', params=0x0FFFF47F)
        r['joins'] = [[1, 2]]
        r['keys'] = True
        r['rooms'][0]['actors'] = [{'tag': 'TRES', 'name': 'takara2', 'params': 0xFF000080, 'position': [1, 2, 3], 'angle': 90, 'angle_z': 0x15FF},
                                   {'tag': 'ACTR', 'name': 'Bk', 'params': 0xFFFFFF04, 'position': [4, 5, 6], 'angle': 0, 'angle_x': 0, 'angle_z': 0xFF},
                                   {'tag': 'SCOB', 'name': 'magma', 'params': 0xFFFFFF00, 'position': [0, -50, 400], 'angle': 90, 'angle_x': 0, 'angle_z': 0,
                                    'scale': [20, 10, 12]}]
        sb.check_recipe(r)
        d = sb.build_dzs(template_dzs(), r)
        sb.check_room_table(d, r['doors'], r['joins'])
        chunks = sb.read_dz(d)
        self.assertEqual(sb.chunk(chunks, 'STAG')[2][9] & 1, 1)  # the key counter
        door = sb.chunk(chunks, 'TGDR')[2]
        self.assertEqual(struct.unpack_from('>I', door, 8)[0], 0x0FFFF47F)
        t = sb.chunk(chunks, 'RTBL')
        rows = sb.read_rtbl(d, t[3], t[1])
        self.assertEqual([[e & 0x3F for e in row[3]] for row in rows], [[0, 1], [1, 0, 2], [2, 1]])
        # a room behind a door is loaded (no flag); a room joined by an open passage is drawn too (0x80)
        self.assertEqual([row[3] for row in rows], [[0xC0, 1], [0xC1, 0, 0x82], [0xC2, 0x81]])
        dzr = sb.build_dzr(kit_dzr(), 2, r['rooms'][0])
        rc = sb.read_dz(dzr)
        tres = sb.chunk(rc, 'TRES')[2]
        self.assertEqual(tres[:7], b'takara2')
        self.assertEqual(struct.unpack_from('>HhH', tres, 0x18), (2, 16384, 0x15FF))  # x: the room, y: the heading, z: the item
        actr = sb.chunk(rc, 'ACTR')[2]
        self.assertEqual((actr[:2], struct.unpack_from('>I', actr, 8)[0]), (b'Bk', 0xFFFFFF04))
        # the game's lava floor: a scaled SCOB entry (0x24 bytes) with its scale bytes, as the game's lava rooms have it
        scob = sb.chunk(rc, 'SCOB')
        self.assertEqual((scob[1], len(scob[2]) >= 0x24, scob[2][:5]), (1, True, b'magma'))
        self.assertEqual(struct.unpack_from('>I3fHhH', scob[2], 8), (0xFFFFFF00, 0.0, -50.0, 400.0, 0, 16384, 0))
        self.assertEqual(scob[2][0x20:0x24], bytes([20, 10, 12, 0xFF]))
        bad = dict(r['rooms'][0]['actors'][2], scale=[0, 10, 10])
        r2 = recipe(3, doors=True)
        r2['rooms'][0]['actors'] = [bad]
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r2)
        with self.assertRaises(sb.BuildError):
            sb.check_room_table(d, [], [[0, 2]])  # 0 and 2 aren't joined

    def test_layer_actors(self):
        # actors of one layer: the game's ACT0/ACT1 (and SCO0, TRE1) beside the plain ACTR, which every layer loads
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'Bk', 'params': 0xFFFFFF04, 'position': [4, 5, 6], 'angle': 0},
                                   {'tag': 'ACTR', 'name': 'Bk', 'params': 0xFFFFFF05, 'position': [7, 8, 9], 'angle': 0, 'layer': 0},
                                   {'tag': 'ACTR', 'name': 'keeth', 'params': 0xFFFFFF06, 'position': [1, 2, 3], 'angle': 0, 'layer': 1},
                                   {'tag': 'ACTR', 'name': 'ALLdie', 'params': 0xFF4709FF, 'position': [1, 12, 3], 'angle': 0, 'layer': 1},
                                   {'tag': 'SCOB', 'name': 'lwood', 'params': 0xFFFFFFFF, 'position': [1, 2, 3], 'angle': 90, 'scale': 1.3, 'layer': 0}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        self.assertEqual(sb.chunk(rc, 'ACTR')[1], 1)
        self.assertEqual((sb.chunk(rc, 'ACT0')[1], struct.unpack_from('>I', sb.chunk(rc, 'ACT0')[2], 8)[0]), (1, 0xFFFFFF05))
        self.assertEqual((sb.chunk(rc, 'ACT1')[1], sb.chunk(rc, 'ACT1')[2][:5], sb.chunk(rc, 'ACT1')[2][0x20:0x26]), (2, b'keeth', b'ALLdie'))
        self.assertEqual((sb.chunk(rc, 'SCO0')[1], sb.chunk(rc, 'SCO0')[2][:5]), (1, b'lwood'))
        self.assertIsNone(sb.chunk(rc, 'SCOB'))
        for bad in (12, -1, 'night', True):
            r2 = recipe(1)
            r2['rooms'][0]['actors'] = [dict(r['rooms'][0]['actors'][0], layer=bad)]
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(r2)

    def test_scaled_actor(self):
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'SCOB', 'name': 'lwood', 'params': 0xFFFFFFFF, 'position': [1, 2, 3], 'angle': 90, 'scale': 1.3},
                                   {'tag': 'ACTR', 'name': 'swood', 'params': 0x13, 'position': [4, 5, 6], 'angle': 0}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        scob = sb.chunk(rc, 'SCOB')
        self.assertEqual((scob[1], len(scob[2])), (1, 0x24))
        self.assertEqual(scob[2][:5], b'lwood')
        self.assertEqual(struct.unpack_from('>h', scob[2], 0x1A)[0], 16384)  # the heading
        self.assertEqual(scob[2][0x20:], bytes((13, 13, 13, 0xFF)))       # its size in tenths
        actr = sb.chunk(rc, 'ACTR')
        self.assertEqual((actr[1], actr[2][:5], len(actr[2])), (1, b'swood', 0x20))

    def test_sized_push_block(self):
        # a sized push block (mod_stages_decor.h): the scaled-actor table with its width on x and z and its height on y,
        # in tenths, the movebox words as the runtime gives them
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'SCOB', 'name': 'Ecube', 'params': 0x8C7FFF3F, 'position': [100, 0, 0], 'angle': 0, 'angle_x': 0,
                                    'angle_z': 0xFFFF, 'scale': [7, 4, 7]}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        scob = sb.chunk(rc, 'SCOB')
        self.assertEqual((scob[1], len(scob[2])), (1, 0x24))
        self.assertEqual(scob[2][:5], b'Ecube')
        self.assertEqual(struct.unpack_from('>I', scob[2], 8)[0], 0x8C7FFF3F)
        self.assertEqual(struct.unpack_from('>H', scob[2], 0x1C)[0], 0xFFFF)  # no path
        self.assertEqual(scob[2][0x20:], bytes((7, 4, 7, 0xFF)))

    def test_kit_collision(self):
        pos, tris = box_room(-10, 10)
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris}]
        verts, ctris, _ = sb.collision_from(prims, [{'min': [-1000, -10, -500], 'max': [690, 10, 500]}])  # a game exit in the kit
        kit = sb.build_dzb(verts, ctris, 0)
        groups0, out0 = sb.read_dzb_summary(kit)
        self.assertIn(0, [e for _, e in out0])
        dzb, taken, cam_taken = sb.kit_collision(kit, 5, [{'min': [700, -10, -500], 'max': [1000, 10, 500]}])
        groups, out = sb.read_dzb_summary(dzb)
        self.assertEqual((taken, cam_taken), ([2], []))
        self.assertEqual(groups[0][3], 5)            # the room
        self.assertEqual(groups[2][4] & 0xFF, 5)     # the room table row
        self.assertEqual(sorted(e for _, e in out if e != sb.NO_EXIT), [0, 0])  # the kit's own exit is gone
        self.assertEqual([g[0] for g in groups], [g[0] for g in groups0])


def room_cameras(d):
    """per triangle of a room.dzb: its room camera (info word 2 bits 8-15) and whether it faces up"""
    nv, ov, nt, ot, nb, ob, nn, on, ng, og, ni, oi = struct.unpack_from('>12I', d, 0)
    verts = [struct.unpack_from('>3f', d, ov + 12 * i) for i in range(nv)]
    infos = [struct.unpack_from('>4I', d, oi + 16 * i) for i in range(ni)]
    out = []
    for i in range(nt):
        a, b, c, inf, grp = struct.unpack_from('>5H', d, ot + 10 * i)
        pa, pb, pc = verts[a], verts[b], verts[c]
        up = (pb[2] - pa[2]) * (pc[0] - pa[0]) - (pb[0] - pa[0]) * (pc[2] - pa[2]) > 0
        out.append(((infos[inf][2] >> 8) & 0xFF, up, (infos[inf][0] >> 13) & 0x3F))
    return out


class Cameras(unittest.TestCase):
    """camera zones: the room's camera list (RCAM) and arrows (RARO), and the floor triangles that name an entry"""
    FIXED = {'min': [-1000, -100, -500], 'max': [690, 100, 500], 'shots': [{'type': 'FixdFrm', 'eye': [0, 500, -400], 'angle': [30, 180], 'fov': 50}]}
    PATH = {'min': [700, -100, -500], 'max': [1000, 100, 500],
            'shots': [{'type': 'FixdPos', 'eye': [850, 400, -600], 'at': [850, 0, -300]}, {'type': 'FixdPos', 'eye': [850, 400, 600], 'at': [850, 0, 300]}]}

    def test_floor_takes_its_zone(self):
        pos, tris = box_room(-10, 10)
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris}]
        exits = [{'min': [700, -10, -500], 'max': [1000, 10, 500]}]
        verts, ctris, _ = sb.collision_from(prims, exits)
        zones = [self.FIXED, self.PATH, {'min': [-1000, -100, -500], 'max': [1000, 100, 500], 'shots': [{'type': 'Corridor'}]}]
        cams, taken = sb.camera_ids(verts, ctris, zones)
        self.assertEqual(taken, [2, 2, 0])  # each floor strip in its zone; the third zone overlaps both and comes last
        d = sb.build_dzb(verts, ctris, 3, cams)
        rows = room_cameras(d)
        floor = [(c, e) for c, up, e in rows if up]
        # the near strip: entry 0 (the fixed shot); the far strip, an exit too: entries 1 and 2 by the nearest "at"
        self.assertEqual(sorted(floor), [(0, sb.NO_EXIT), (0, sb.NO_EXIT), (1, 0), (2, 0)])
        self.assertTrue(all(c == sb.NO_CAMERA for c, up, _ in rows if not up))  # walls keep the game's camera
        # without zones every triangle keeps info word 2 as before (0xFFFFFFFF)
        plain = sb.build_dzb(verts, ctris, 3)
        self.assertTrue(all(c == sb.NO_CAMERA for c, _, _ in room_cameras(plain)))

    def test_water_and_lava_keep_the_game_camera(self):
        verts = [(0, 0, 0), (100, 0, 0), (0, 0, 100)]
        for surface in (sb.WATER, sb.LAVA):
            cams, taken = sb.camera_ids(verts, [(0, 2, 1, surface, sb.NO_EXIT)], [self.FIXED])
            self.assertEqual((cams, taken), ([sb.NO_CAMERA], [0]))
        cams, taken = sb.camera_ids(verts, [(0, 2, 1, 0, sb.NO_EXIT)], [self.FIXED])
        self.assertEqual((cams, taken), ([0], [1]))
        cams, taken = sb.camera_ids(verts, [(0, 1, 2, 0, sb.NO_EXIT)], [self.FIXED])  # facing down: a ceiling
        self.assertEqual((cams, taken), ([sb.NO_CAMERA], [0]))

    def test_room_file_chunks(self):
        r = recipe()
        r['rooms'][0]['cameras'] = [self.FIXED, self.PATH, {'min': [-1, -1, -1], 'max': [1, 1, 1], 'shots': [{'type': 'Tower', 'eye': [5, 6, 7]}]},
                                    {'min': [-1, -1, -1], 'max': [1, 1, 1], 'shots': [{'type': 'DStairs'}]}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        rcam, raro = sb.chunk(rc, 'RCAM'), sb.chunk(rc, 'RARO')
        self.assertEqual((rcam[1], raro[1]), (5, 4))
        entries = [struct.unpack_from('>16s4B', rcam[2], 0x14 * i) for i in range(5)]
        self.assertEqual([(e[0].rstrip(b'\0'), e[1], e[3], e[4]) for e in entries],
                         [(b'FixdFrm', 0, 50, 0xFF), (b'FixdPos', 1, 0xFF, 0xFF), (b'FixdPos', 2, 0xFF, 0xFF), (b'Tower', 3, 0xFF, 0xFF), (b'DStairs', 0xFF, 0xFF, 0xFF)])
        self.assertTrue(all(e[2] == 0xFF for e in entries))
        arrows = [struct.unpack_from('>3f3hh', raro[2], 0x14 * i) for i in range(4)]
        self.assertEqual(arrows[0], (0.0, 500.0, -400.0, sb.angle16(30), -32768, 0, -1))  # 180 degrees: towards -z
        self.assertEqual(arrows[3][:3], (5.0, 6.0, 7.0))
        # a room without zones has neither chunk
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, recipe()['rooms'][0]))
        self.assertIsNone(sb.chunk(rc, 'RCAM'))
        self.assertIsNone(sb.chunk(rc, 'RARO'))

    def test_kit_collision_cameras(self):
        pos, tris = box_room(-10, 10)
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris}]
        verts, ctris, _ = sb.collision_from(prims, [])
        kit = sb.build_dzb(verts, ctris, 0, sb.camera_ids(verts, ctris, [self.FIXED])[0])  # a kit room with a camera of its own
        exits = [{'min': [700, -10, -500], 'max': [1000, 10, 500]}]
        dzb, taken, cam_taken = sb.kit_collision(kit, 5, exits, [self.PATH])
        self.assertEqual((taken, cam_taken), ([2], [2]))
        floor = sorted((c, e) for c, up, e in room_cameras(dzb) if up)
        self.assertEqual(floor, [(0, 0), (1, 0), (sb.NO_CAMERA, sb.NO_EXIT), (sb.NO_CAMERA, sb.NO_EXIT)])  # the kit's own camera is gone

    def test_recipe_checks(self):
        def bad(zone, why):
            r = recipe()
            r['rooms'][0]['cameras'] = [zone]
            with self.assertRaises(sb.BuildError, msg=why):
                sb.check_recipe(r)
        bad({'min': [0, 0, 0], 'max': [0, 1, 1], 'shots': [{'type': 'Corridor'}]}, 'an empty box')
        bad({'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': []}, 'no shots')
        bad({'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': [{'type': 'Plain'}]}, 'a type not offered')
        bad({'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': [{'type': 'FixdFrm'}]}, 'a fixed shot without its eye')
        bad({'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': [{'type': 'Corridor', 'eye': [0, 0, 0]}]}, 'a follow camera with an eye')
        bad({'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': [{'type': 'FixdPos', 'eye': [0, 0, 0], 'fov': 255}]}, 'a fov out of range')
        bad({'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': [{'type': 'FixdPos', 'eye': [0, 0, 0]}, {'type': 'FixdPos', 'eye': [0, 0, 0]}]}, 'two shots without "at"')
        r = recipe()
        r['rooms'][0]['cameras'] = [{'min': [0, 0, 0], 'max': [1, 1, 1], 'shots': [{'type': 'Corridor'}]}] * (sb.MAX_CAMERA_ZONES + 1)
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)

    def test_type_names_fit(self):
        self.assertTrue(set(sb.CAMERA_ARROW) <= set(sb.CAMERA_TYPES))
        self.assertTrue(all(len(t) < 16 for t in sb.CAMERA_TYPES))  # RCAM's name is 16 bytes with its end

    @unittest.skipUnless(os.environ.get('WWHD_TEST_GAME'), 'set WWHD_TEST_GAME to a game folder to read its camera types')
    def test_game_types(self):
        """the offered types are camera types of the game (dCamera_c::types: 0x40 each, the name first; type_num), and
        those that take an arrow are the fixed-position, fixed-frame and tower algorithms (dCamParam_c styles)"""
        sys.path.insert(0, os.path.join(HERE, '..'))
        from rpx import Rpx
        rpx = Rpx(os.path.join(os.environ['WWHD_TEST_GAME'], 'code', 'cking.rpx'))

        def read(addr, n):
            sec = next(x for x in rpx.sections if x.addr and x.addr <= addr < x.addr + x.size and x.data)
            return sec.data[addr - sec.addr:addr - sec.addr + n]
        count, = struct.unpack('>i', read(0x10049348, 4))
        types = {}
        for i in range(count):
            row = read(0x10049350 + 0x40 * i, 0x40)
            style, = struct.unpack_from('>h', row, 24)
            types[row[:24].split(b'\0')[0].decode()] = struct.unpack_from('>I', read(0x1004487C + 0x84 * style + 4, 4))[0] if style >= 0 else None
        for t in sb.CAMERA_TYPES:
            self.assertIn(t, types)
            self.assertEqual(types[t] in (5, 6, 7), t in sb.CAMERA_ARROW, t)  # FIXED_POSITION, FIXED_FRAME, TOWER


class Map(unittest.TestCase):
    def test_room_picture(self):
        pos, tris = box_room(-10, 10)
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris}]
        verts, ctris, _ = sb.collision_from(prims, [])
        floors = sb.floor_triangles(sb.build_dzb(verts, ctris, 0))
        self.assertEqual(len(floors), 4)  # the floor's two strips, not the walls
        x0, z0, w, h, rows = sb.room_map(floors, 20.0)
        self.assertEqual((w, h), (102, 52))
        px = lambda x, y: rows[y * (4 * w + 1) + 1 + 4 * x:y * (4 * w + 1) + 5 + 4 * x]
        self.assertEqual(px(0, 0)[3], 0)               # outside the floor: clear
        self.assertEqual(px(1, 25), b'\x60\x60\x60\xff')  # its edge: dark
        self.assertEqual(px(50, 25)[3], 0xFF)          # inside
        self.assertGreater(px(50, 25)[0], 0x60)
        self.assertEqual(sb.png(w, h, rows)[:8], b'\x89PNG\r\n\x1a\n')
        # a room whose collision has only walls (or floor triangles edge-on from above, as stray walls classed as floor):
        # no map, never a crash ("min() arg is an empty sequence")
        edge_on = [((0, 0, 0), (0, 100, 0), (0, 0, 100)), ((50, 0, 0), (50, 80, 0), (50, 0, 200))]
        self.assertIsNone(sb.room_map(edge_on, 20.0))
        self.assertIsNone(sb.room_map([], 20.0))


def depth_two(d):
    """the room's children (depth two: where dBgW::ChkGrpThrough filters water, lava and ordinary ground) and their
    group info"""
    groups, _ = sb.read_dzb_summary(d)
    return {g[0]: g[4] for g in groups if g[1] == 0}


class Collision(unittest.TestCase):
    def test_groups_exits_water(self):
        pos, tris = box_room(-10, 10)
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris,
                  'normals': None, 'uvs': None, 'colors': None},
                 {'collision': False, 'material': 'col_water', 'positions': [(0, -50, 0), (100, -50, 0), (0, -50, 100)],
                  'triangles': [(0, 2, 1)], 'normals': None, 'uvs': None, 'colors': None}]
        exits = [{'min': [700, -10, -500], 'max': [1000, 10, 500]}]
        verts, ctris, taken = sb.collision_from(prims, exits)
        self.assertEqual(taken, [2])            # the far floor strip, not the walls beside it
        d = sb.build_dzb(verts, ctris, 3)
        groups, out = sb.read_dzb_summary(d)
        self.assertEqual([g[0] for g in groups], ['R03_check', 'ground', 'floor', 'Water', 'water'])
        # a triangle's room is its group's grandparent's
        for grp, _ in out:
            self.assertEqual(groups[groups[groups[grp][1]][1]][3], 3)
        self.assertEqual(groups[2][4], 3)            # the room table row
        # the water's group is the room's child (depth two, where the game's water filter looks) with the water bit
        self.assertEqual((groups[3][1], groups[3][4]), (0, 3 | 0x100))
        self.assertEqual((groups[4][1], groups[4][4]), (3, 3 | 0x100))
        self.assertEqual(sorted(e for _, e in out if e != sb.NO_EXIT), [0, 0])
        self.assertEqual(sum(1 for g, _ in out if g == 4), 1)
        self.assertEqual(depth_two(d), {'ground': 0, 'Water': 3 | 0x100})

    def test_surfaces(self):
        # a room's "surfaces": the game's collision attributes for a material's triangles (d_bg_s.cpp info words)
        pos, tris = box_room(-10, 10)
        roof = [(0, 300, 0), (100, 300, 0), (0, 300, 100)]
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris,
                  'normals': None, 'uvs': None, 'colors': None},
                 {'collision': False, 'material': 'roof', 'positions': roof, 'triangles': [(0, 2, 1)], 'normals': None, 'uvs': None, 'colors': None},
                 {'collision': False, 'material': 'col_climb', 'positions': [(0, 0, 300), (100, 0, 300), (0, 100, 300)], 'triangles': [(0, 1, 2)],
                  'normals': None, 'uvs': None, 'colors': None}]
        surfaces = {'roof': {'wall': 'no_grab', 'pass': ['camera', 'arrows'], 'shadows': False, 'sound': 5},
                    'col_climb': {'ground': 'abyss', 'special': 3}}
        verts, ctris, _ = sb.collision_from(prims, [], surfaces)
        d = sb.build_dzb(verts, ctris, 0)
        nv, ov, nt, ot, nb, ob, nn, on, ng, og, ni, oi = struct.unpack_from('>12I', d, 0)
        infos = [struct.unpack_from('>4I', d, oi + 16 * i) for i in range(ni)]
        tri_info = [struct.unpack_from('>5H', d, ot + 10 * i)[3] for i in range(nt)]
        plain = sb.surface_info(0, sb.NO_EXIT)
        no_grab = [i for i in infos if (i[1] >> 8) & 0xF == 2]
        self.assertEqual(len(no_grab), 1)                             # the roof's: wall code 2 (no ledge grab)
        w0, w1, w2, w3 = no_grab[0]
        self.assertEqual((w0 >> 8) & 0x1F, 5)                         # the material sound (GetMtrlSndId)
        self.assertTrue(w0 & (1 << 27))                               # shadows pass through (GetShdwThrough)
        self.assertEqual(w3, 0x01 | 0x08)                             # GetPolyCamThrough, GetPolyArrowThrough
        self.assertEqual(w1 & ~0xF00, plain[1] & ~0xF00)              # the rest as stone's
        climb = [i for i in infos if (i[1] >> 8) & 0xF == 1]
        self.assertEqual(len(climb), 1)                               # col_climb keeps its wall code 1, with
        self.assertEqual(((climb[0][1] >> 21) & 0x1F, (climb[0][1] >> 12) & 0xF), (4, 3))  # ground 4 (abyss), special 3
        self.assertIn(plain, infos)                                   # the rock without attributes
        self.assertEqual(sum(1 for t in tri_info if (infos[t][1] >> 8) & 0xF == 2), 1)
        # a name the collision doesn't have, water, and bad values are refused
        with self.assertRaises(sb.BuildError):
            sb.collision_from(prims, [], {'tile': {'wall': 'no_grab'}})
        for bad in [{}, {'wall': 'sticky'}, {'wall': 16}, {'ground': 32}, {'pass': ['hookshot']}, {'shadows': 0}, {'colour': 1}, {'wall': True}]:
            self.assertFalse(sb.check_surface(bad), bad)
        self.assertTrue(sb.check_surface({'wall': 7, 'ground': 'normal', 'pass': []}))
        water = [{'collision': False, 'material': 'col_water', 'positions': roof, 'triangles': [(0, 2, 1)]}]
        with self.assertRaises(sb.BuildError):
            sb.collision_from(water, [], {'col_water': {'wall': 'no_grab'}})

    def test_surface_codes(self):
        codes = sb.surface_codes()
        self.assertEqual(len(codes), len(sb.SURFACES))
        for code, cls in zip(codes, sb.SURFACE_CLASS):
            self.assertEqual(gp.ATTRIBUTE_CLASS[code], cls)

    def test_unknown_collision_material(self):
        prims = [{'collision': True, 'material': 'col_magma', 'positions': [(0, 0, 0), (1, 0, 0), (0, 0, 1)], 'triangles': [(0, 2, 1)]},
                 {'collision': False, 'material': 'rock', 'positions': [], 'triangles': []}]
        with self.assertRaises(sb.BuildError):
            sb.collision_from(prims, [])

    def test_lava(self):
        # a floor with water and a lava pool: the lava's surface in its own group with the game's lava bit, its bottom
        # 100 units lower in the ground group, both with the game's lava info words (attribute code 6, material
        # sound 23, no exit), as Dragon Roost Cavern's lava floors are
        pos, tris = box_room(-10, 10)
        prims = [{'collision': False, 'material': 'rock', 'positions': [tuple(100 * x for x in p) for p in pos], 'triangles': tris},
                 {'collision': True, 'material': 'col_water', 'positions': [(0, -50, 0), (100, -50, 0), (0, -50, 100)], 'triangles': [(0, 2, 1)]},
                 {'collision': True, 'material': 'col_lava', 'positions': [(200, -30, 0), (300, -30, 0), (200, -30, 100), (300, -30, 100)],
                  'triangles': [(0, 2, 1), (1, 2, 3)]}]
        exits = [{'min': [-2000, -100, -2000], 'max': [2000, 100, 2000]}]  # covers the lava too: lava takes no exit
        verts, ctris, taken = sb.collision_from(prims, exits)
        self.assertEqual(sum(1 for t in ctris if t[3] == sb.LAVA), 2)
        self.assertTrue(all(t[4] == sb.NO_EXIT for t in ctris if t[3] in (sb.LAVA, sb.WATER)))
        d = sb.build_dzb(verts, ctris, 3)
        groups, out = sb.read_dzb_summary(d)
        self.assertEqual([g[0] for g in groups], ['R03_check', 'ground', 'floor', 'Water', 'water', 'Yogan', 'lava'])
        self.assertEqual(groups[4][4], 3 | 0x100)
        self.assertEqual(groups[6][4], 3 | 0x200)    # the lava bit
        for grp, _ in out:
            self.assertEqual(groups[groups[groups[grp][1]][1]][3], 3)
        # what the game's special-group filters look at (the room's children): the lava bit on the lava's group, as
        # Dragon Roost Cavern's Yogan_07 has it; ordinary ground and wall checks pass through it
        self.assertEqual(depth_two(d), {'ground': 0, 'Water': 3 | 0x100, 'Yogan': 3 | 0x200})
        verts2, tris2, names, infos, ginfo = gp.read_dzb(d)
        lava_surface = [t for t in tris2 if t[4] == 6]
        self.assertEqual(len(lava_surface), 2)
        for t in lava_surface:
            self.assertEqual(infos[t[3]], (0x07FFF7FF, 0x000600FF, 0xFFFFFF00, 0))   # the game's lava words
            self.assertEqual(gp.ATTRIBUTE_CLASS[(infos[t[3]][1] >> 16) & 0x1F], 6)
            self.assertTrue(all(verts2[v][1] == -30 for v in t[:3]))
        bottom = [t for t in tris2 if t[4] == 2 and infos[t[3]][1] == 0x000600FF]
        self.assertEqual(len(bottom), 2)
        self.assertTrue(all(verts2[v][1] == -130 for t in bottom for v in t[:3]))   # 100 units below
        # the room's children: ground -> water -> lava
        nv, ov, nt, ot, nb, ob, nn, on, ng, og, ni, oi = struct.unpack_from('>12I', d, 0)
        siblings = [struct.unpack_from('>H', d, og + 52 * i + 0x26)[0] for i in range(ng)]
        self.assertEqual(siblings[1:], [3, 0xFFFF, 5, 0xFFFF, 0xFFFF, 0xFFFF])
        # the lava's surface is not a floor (the map, the spawns), its bottom is
        floors = sb.floor_triangles(d)
        self.assertFalse(any(p[1] == -30 for t in floors for p in t))
        self.assertTrue(any(p[1] == -130 for t in floors for p in t))
        # lava alone: floor -> lava
        d = sb.build_dzb(verts, [t for t in ctris if t[3] != sb.WATER], 0)
        groups, _ = sb.read_dzb_summary(d)
        self.assertEqual([g[0] for g in groups], ['R00_check', 'ground', 'floor', 'Yogan', 'lava'])
        self.assertEqual(depth_two(d), {'ground': 0, 'Yogan': 0x200})
        # without lava there is no lava group
        d = sb.build_dzb(verts, [t for t in ctris if t[3] != sb.LAVA], 0)
        self.assertEqual([g[0] for g in sb.read_dzb_summary(d)[0]], ['R00_check', 'ground', 'floor', 'Water', 'water'])

    def test_game_lava_classified(self):
        # the game's lava (its group's lava bit) and its bottom (attribute class 6) export as col_lava
        flat = [(0, 0, 0), (0, 0, 1), (1, 0, 0)]
        self.assertEqual(gp.triangle_surface(flat, 3, 0, False, 0x200), 'col_lava')
        self.assertEqual(gp.triangle_surface(flat, 6, 0), 'col_lava')
        self.assertEqual(gp.triangle_surface([(0, 0, 0), (0, 1, 0), (1, 0, 0)], 6, 0), 'col_wall')


class Ground(unittest.TestCase):
    def test_glb(self):
        with tempfile.TemporaryDirectory() as d:
            pos, tris = box_room(-10, 10)
            path = os.path.join(d, 'room.glb')
            write_glb(path, [('room', 0, pos, tris), ('room_col', 1, pos, tris)], ['rock', 'col_grass'])
            prims = sb.read_glb(path)
            self.assertEqual([p['collision'] for p in prims], [False, True])
            self.assertEqual(prims[0]['positions'][0], (-1000.0, 0.0, -500.0))  # metres x 100
            self.assertAlmostEqual(prims[0]['normals'][0][1], 1.0)
            verts, ctris, taken = sb.collision_from(prims, [])
            self.assertTrue(all(t[3] == sb.SURFACES.index('col_grass') for t in ctris))


class Recipe(unittest.TestCase):
    def test_checks(self):
        sb.check_recipe(recipe(2, doors=True))
        bad = []
        r = recipe(2)
        r['rooms'][1]['room'] = 3
        bad.append(r)
        r = recipe(2)
        r['rooms'][1]['spawns'][0]['point'] = 0
        bad.append(r)
        r = recipe(1)
        r['rooms'][0]['exits'][0]['to'] = {'stage': 'Zabc123', 'room': 0, 'point': 9}
        bad.append(r)
        r = recipe(2, doors=True)
        r['doors'][0]['rooms'] = [1, 5]  # a room the stage doesn't have (a door in one room, [1, 1], is a door out)
        bad.append(r)
        r = recipe(1)
        r['name'] = 'Cave01'
        bad.append(r)
        r = recipe(1)
        r['entrance']['stage'] = 'Zabc123'
        bad.append(r)
        for textures in ({'Txy koori': '/a.png'}, {'Txy_koori8': ''}, {'T%d' % k: '/a.png' for k in range(sb.MAX_TEXTURES + 1)}, ['Txy_koori8']):
            r = recipe(1)
            r['rooms'][0]['textures'] = textures
            bad.append(r)
        r = recipe(1)
        r['rooms'][0]['textures'] = {'Txy_koori8': '/a.png', 'Txq_toudo.': '/b.png'}
        sb.check_recipe(r)
        # extra materials: a new name, a kit material to copy and 1..4 of its textures with pictures; up to 8 per room,
        # up to 8 distinct pictures; not on a kit room used as it is
        good = {'wall_lower': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}},
                'pillar': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}}}
        r = recipe(1)
        r['rooms'][0]['extra_materials'] = good
        sb.check_recipe(r)
        for extras in ({'bad name': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}}},
                       {'x': {'from': '', 'textures': {'Txy_koori6': '/w.png'}}},
                       {'x': {'from': 'lambert5_v', 'textures': {}}},
                       {'x': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}, 'shader': 'other'}},
                       {'x': {'from': 'lambert5_v', 'textures': {'T%d' % k: '/w.png' for k in range(sb.MAX_EXTRA_TEXTURES + 1)}}},
                       {'x%d' % k: {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}} for k in range(sb.MAX_EXTRA_MATERIALS + 1)},
                       {'x%d' % k: {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w%d.png' % k}} for k in range(sb.MAX_EXTRA_PICTURES)} |
                       {'y': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w9.png'}}},
                       {'x': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}, 'blend': 'glow'}},
                       {'x': {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}, 'moves_like': ''}},
                       {'x%d' % k: {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}, 'blend': 'add'} for k in range(sb.MAX_BLENDED + 1)},
                       {'x%d' % k: {'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w.png'}, 'moves_like': 'lambert5_v'} for k in range(sb.MAX_MOVING + 1)},
                       ['wall_lower']):
            r = recipe(1)
            r['rooms'][0]['extra_materials'] = extras
            bad.append(r)
        # Nintendo's most: 57 materials, 30 blended and 8 moving in a room
        self.assertEqual((sb.MAX_EXTRA_MATERIALS, sb.MAX_EXTRA_PICTURES, sb.MAX_BLENDED, sb.MAX_MOVING), (64, 64, 30, 8))
        r = recipe(1)
        r['rooms'][0]['extra_materials'] = {'x%d' % k: dict({'from': 'lambert5_v', 'textures': {'Txy_koori6': '/w%d.png' % k}},
                                                            **({'blend': 'alpha'} if k < 30 else {}), **({'moves_like': 'lambert5_v'} if k >= 56 else {})) for k in range(64)}
        sb.check_recipe(r)
        r = recipe(2)
        r['rooms'][1]['kit_ground'] = True
        r['rooms'][1]['extra_materials'] = good
        bad.append(r)
        for r in bad:
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(r)



class Water(unittest.TestCase):
    """water that drains and fills on a switch (docs/mod-stages.md "Water that drains and fills"): its col_water triangles
    get vertices of their own (the port moves them), its modelled height and travel are checked"""

    def test_separate_and_facts(self):
        # a floor quad and a water triangle sharing two of its corners: the water's become copies, the floor's stay
        verts = [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0), (100.0, 0.0, 100.0), (0.0, 0.0, 100.0), (50.0, 0.0, 300.0)]
        tris = [(0, 1, 2, 0, sb.NO_EXIT), (0, 2, 3, 0, sb.NO_EXIT), (1, 4, 2, sb.WATER, sb.NO_EXIT)]
        v2, t2 = sb.separate_water(verts, tris)
        self.assertEqual(t2[:2], tris[:2])
        a, b, c = t2[2][:3]
        self.assertEqual((a, b, c), (5, 4, 6))  # 1 and 2 copied; 4 was the water's alone
        self.assertEqual((v2[5], v2[6]), (verts[1], verts[2]))
        others = {i for t in t2 if t[3] != sb.WATER for i in t[:3]}
        self.assertFalse(others & set(t2[2][:3]))
        facts = sb.water_facts(v2, t2, 2, -150.0)
        self.assertEqual((facts['height'], facts['travel'], facts['triangles'], facts['vertices']), (0.0, -150.0, 1, 3))
        with self.assertRaises(sb.BuildError):
            sb.water_facts(v2, t2, 2, 5.0)      # less than 10 units: it would not move
        with self.assertRaises(sb.BuildError):
            sb.water_facts(v2, t2, 2, 6000.0)   # more than 50 m
        with self.assertRaises(sb.BuildError):
            sb.water_facts(verts, tris[:2], 2, -150.0)  # no col_water
        # the dzb keeps the water's triangles in their group with the water bit, on their own vertices
        d = sb.build_dzb(v2, t2, 2)
        groups, out = sb.read_dzb_summary(d)
        self.assertEqual([g for g, _ in out].count(4), 1)
        self.assertEqual(groups[4][4], 2 | 0x100)

    def test_recipe_checks(self):
        r = recipe(1)
        r['rooms'][0]['water'] = {'level': -150}
        sb.check_recipe(r)
        for water in ({'level': 'low'}, {'level': -150, 'switch': 3}, {}, [], {'level': 1e9}):
            r = recipe(1)
            r['rooms'][0]['water'] = water
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(r)
        r = recipe(2)
        r['rooms'][1]['kit_ground'] = True
        r['rooms'][1]['water'] = {'level': -150}
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)
        # an extra material marked with_water: only in a room whose water moves, and true or false
        r = recipe(1)
        r['rooms'][0]['extra_materials'] = {'light': {'from': 'lambert103_v', 'textures': {'R_02water18': '/l.png'}, 'blend': 'add', 'with_water': True}}
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)
        r['rooms'][0]['water'] = {'level': -150}
        sb.check_recipe(r)
        r['rooms'][0]['extra_materials']['light']['with_water'] = 'yes'
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)


def gate_spec(name='HYSDOOROPEN', **kw):
    e = {'name': name, 'center': [0, 150, 0], 'eye': [200, 250, 700], 'move': 30, 'hold': 40, 'staff': {'name': 'Htobi1', 'actions': ['OPEN']},
         'priority': 240, 'jingle': 1}
    e.update(kw)
    return e


class GateEvents(unittest.TestCase):
    """the gates' camera events (stage_events.py): the event list written and read back, the map events (EVNT) and the
    actors' event bytes, the recipe checks"""

    def small_list(self):
        lst = se.EventList()
        flags = iter(range(10, 100))
        lst.add('DEFAULT_TALK', [{'name': 'CAMERA', 'type': 2, 'cuts': [{'name': 'WATCHACTOR', 'set': 1, 'props': [('Timer', [5])]}]}], [1], flags=flags)
        lst.add('HYSDOOROPEN', [{'name': 'CAMERA', 'type': 2, 'cuts': [{'name': 'FIXEDFRM', 'set': 2, 'props': [('Eye', [(1.0, 2.0, 3.0)])]}]}], [2],
                flags=flags)
        return lst.serialize()

    def test_round_trip_and_merge(self):
        base_list = self.small_list()
        self.assertEqual(se.EventList(base_list).serialize(), base_list)
        specs = [gate_spec(), gate_spec('MOD_STAIRS0', staff=None, dummies=['MsdanSb'], map=True, priority=0, jingle=0, hold=90)]
        merged, idx = se.merge_events(base_list, specs)
        lst = se.EventList(merged)
        self.assertEqual(lst.serialize(), merged)
        # the template's HYSDOOROPEN is replaced: the game finds the new one (by name, first match)
        self.assertEqual(lst.names(), ['DEFAULT_TALK', 'HYSDOOROPEN', 'MOD_STAIRS0'])
        self.assertEqual(idx, {'HYSDOOROPEN': 1, 'MOD_STAIRS0': 2})
        ev = lst.describe('HYSDOOROPEN')
        self.assertEqual((ev['priority'], ev['jingle']), (240, 1))
        self.assertEqual([s['name'] for s in ev['staff']], ['CAMERA', 'TIMEKEEPER', 'Link', 'Htobi1'])
        cam = ev['staff'][0]['cuts'][0]
        self.assertEqual(cam['name'], 'UNITRANS')
        self.assertEqual((cam['props']['RelActor'], cam['props']['RelUseMask']), ('@STARTER', '--oo'))
        self.assertEqual((cam['props']['Center'], cam['props']['Eye'], cam['props']['Timer']), ([(0.0, 150.0, 0.0)], [(200.0, 250.0, 700.0)], [30]))
        self.assertEqual(ev['staff'][1]['cuts'][0]['name'], 'WAIT')  # (a staff's first cut starts at once: the count waits in the second)
        keeper = ev['staff'][1]['cuts'][1]
        gate = ev['staff'][3]['cuts']
        self.assertEqual([c['name'] for c in gate], ['WAIT', 'OPEN', 'WAIT'])
        # the hold counts from the shutter's OPEN end (fire_off_cam's shape): the shot never cuts the opening short
        self.assertEqual((keeper['wait'], keeper['props']['Timer']), ([gate[1]['set']], [40]))
        self.assertEqual((gate[1]['wait'], gate[2]['wait']), ([cam['set']], [keeper['set']]))
        self.assertEqual(ev['end'][0], gate[2]['set'])  # the event ends with the shutter's last cut
        stairs = lst.describe('MOD_STAIRS0')
        self.assertEqual([(s['name'], s['type']) for s in stairs['staff']], [('CAMERA', 2), ('TIMEKEEPER', 4), ('Link', 0), ('MsdanSb', 1)])
        self.assertEqual(stairs['end'][0], stairs['staff'][1]['cuts'][1]['set'])
        self.assertEqual(stairs['staff'][1]['cuts'][1]['wait'], [stairs['staff'][0]['cuts'][0]['set']])  # from the camera's arrival
        # the new flags are the list's own (none reused)
        old = se.EventList(base_list).used_flags()
        new = lst.used_flags() - old
        self.assertTrue(new and not (new & old))

    def test_crystal_shot(self):
        """a crystal switch's shot (d_a_swhit0.cpp): the crystal starts its event and reads the staff SWITCH itself (type 10, as
        the game's DEFAULT_SWITCH has it): its CHANGE turns the switch on when the camera has arrived, then the hold, then the
        event ends; the crystal's event byte is (p >> 8) & 0xFF"""
        spec = gate_spec('MODCRYSTAL00', staff={'name': 'SWITCH', 'type': 10, 'actions': ['CHANGE']}, map=True, priority=0, jingle=0, hold=75)
        merged, _ = se.merge_events(self.small_list(), [spec])
        ev = se.EventList(merged).describe('MODCRYSTAL00')
        self.assertEqual([(s['name'], s['type']) for s in ev['staff']], [('CAMERA', 2), ('TIMEKEEPER', 4), ('Link', 0), ('SWITCH', 10)])
        cam, keeper, cuts = ev['staff'][0]['cuts'][0], ev['staff'][1]['cuts'][1], ev['staff'][3]['cuts']
        self.assertEqual([c['name'] for c in cuts], ['WAIT', 'CHANGE', 'WAIT'])
        self.assertEqual((cuts[1]['wait'], keeper['wait'], keeper['props']['Timer']), ([cam['set']], [cuts[1]['set']], [75]))
        self.assertEqual((cuts[2]['wait'], ev['end'][0]), ([keeper['set']], cuts[2]['set']))
        r = recipe(1)
        r['events'] = [spec]
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'SW_HIT0', 'params': 12 << 20 | 1 << 16 | 0xFF07, 'position': [0, 0, 0],
                                    'evnt': 'MODCRYSTAL00', 'evnt_shift': 8}]
        sb.check_recipe(r)
        dzs = sb.write_dz([('EVNT', 2, se.evnt_entry('moro_warp') + se.evnt_entry('SirenR11'))])
        self.assertEqual(sb.apply_map_events(r, dzs), {'map': {'MODCRYSTAL00': 2}})
        self.assertEqual(r['rooms'][0]['actors'][0]['params'], 12 << 20 | 1 << 16 | 0x0207)
        spec['staff']['type'] = 3
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)

    def test_door_events_survive_gates(self):
        """a stage with gates keeps every door event working: the doors look their events up by name when they are
        made (dDoor_info_c::makeEventId: DEFAULT_KNOB_DOOR_F_OPEN, DEFAULT_SHUTTER_DOOR_10, the boss door's
        DEFAULT_BS_SHUTTER_F, DEFAULT_STOP_OPEN ...); after the gates' events are merged (the template's HYSDOOROPEN
        between them replaced) each is still there once, with the same staff, cuts, properties and flags, and the gates'
        events use flags of their own; read back, the merged list is the same bytes"""
        doors = ['DEFAULT_KNOB_DOOR_F_OPEN', 'DEFAULT_SHUTTER_DOOR_10', 'HYSDOOROPEN', 'DEFAULT_BS_SHUTTER_F', 'DEFAULT_STOP_OPEN',
                 'DEFAULT_SHUTTER_DOOR_F_STOP']
        lst = se.EventList()
        flags = iter(range(10, 400))
        for k, name in enumerate(doors):
            lst.add(name, [{'name': 'SHUTTER_DOOR', 'type': 10, 'cuts': [{'name': 'UNLOCK', 'set': next(flags)}, {'name': 'OPEN', 'set': next(flags)},
                                                                         {'name': 'SETGOAL', 'set': next(flags)}]},
                           {'name': 'Link', 'type': 0, 'cuts': [{'name': '003n_dash', 'set': next(flags), 'props': [('prm0', [k])]}]},
                           {'name': 'CAMERA', 'type': 2, 'cuts': [{'name': 'UNITRANS', 'set': next(flags), 'props': [('RelActor', '@PARTNER'),
                                                                                                            ('Eye', [(100.0, 30.0, 500.0)])]}]}],
                    [lst.cuts[-1]['set'] if lst.cuts else 0], flags=flags)
        base_list = lst.serialize()
        before = se.EventList(base_list)
        specs = [gate_spec(), gate_spec('htetu1_open', staff=None, priority=50, jingle=0),
                 gate_spec('MODGATE00', staff=None, map=True, priority=0, jingle=0), gate_spec('MODGATE01', staff=None, dummies=['MsdanSb'], map=True)]
        merged, idx = se.merge_events(base_list, specs)
        after = se.EventList(merged)
        self.assertEqual(after.serialize(), merged)
        for name in doors:
            if name == 'HYSDOOROPEN':
                continue
            self.assertEqual(after.names().count(name), 1, name)
            self.assertEqual(after.describe(name), before.describe(name), name)
        self.assertEqual(after.names().count('HYSDOOROPEN'), 1)
        self.assertEqual(sorted(idx), sorted(s['name'] for s in specs))
        for name, i in idx.items():
            self.assertEqual(after.find(name), i)
        door_flags = set()
        for name in doors:
            if name != 'HYSDOOROPEN':
                ev = after.events[after.find(name)]
                door_flags.update(f for f in ev['start'] + ev['end'] if f >= 0)
                for si in ev['staff']:
                    door_flags.add(after.staff[si]['set'])
        new_flags = after.used_flags() - before.used_flags()
        self.assertTrue(new_flags and not (new_flags & door_flags))
        # merged again (the gates' events replaced by name): the door events still found, each once, unchanged
        again = se.EventList(se.merge_events(merged, specs)[0])
        self.assertEqual(again.names(), after.names())
        for name in doors:
            if name != 'HYSDOOROPEN':
                self.assertEqual(again.describe(name), before.describe(name), name)

    def test_map_events_and_actor_bytes(self):
        r = recipe(1)
        r['events'] = [gate_spec('MOD_LADDER0', staff=None, map=True), gate_spec()]
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'Mhsg', 'params': 0xFFFF0C01, 'position': [0, 0, 0], 'evnt': 'MOD_LADDER0', 'evnt_shift': 16},
                                   {'tag': 'ACTR', 'name': 'Htobi1', 'params': 0x05, 'position': [0, 0, 0]}]
        sb.check_recipe(r)
        tmpl = template_dzs()
        meta = sb.apply_map_events(r, tmpl)
        self.assertEqual(meta, {'map': {'MOD_LADDER0': 0}})  # the template has no EVNT: the first entry
        self.assertEqual(r['rooms'][0]['actors'][0]['params'], 0xFF000C01)
        evnt = sb.chunk(sb.read_dz(sb.build_dzs(tmpl, r)), 'EVNT')
        self.assertEqual((evnt[1], se.read_evnt(evnt[2], evnt[1])), (1, ['MOD_LADDER0']))
        self.assertEqual(evnt[2][:24], se.evnt_entry('MOD_LADDER0'))
        # after a template's own entries
        with_evnt = sb.write_dz([(t, c, d) for t, c, d, _ in sb.read_dz(tmpl)] + [('EVNT', 2, se.evnt_entry('moro_warp') + se.evnt_entry('SirenR11'))])
        r['rooms'][0]['actors'][0]['params'] = 0xFFFF0C01
        self.assertEqual(sb.apply_map_events(r, with_evnt), {'map': {'MOD_LADDER0': 2}})
        self.assertEqual(r['rooms'][0]['actors'][0]['params'], 0xFF020C01)
        evnt = sb.chunk(sb.read_dz(sb.build_dzs(with_evnt, r)), 'EVNT')
        self.assertEqual(se.read_evnt(evnt[2], evnt[1]), ['moro_warp', 'SirenR11', 'MOD_LADDER0'])

    def test_checks(self):
        bad = []
        for e in (gate_spec(name='bad name'), gate_spec(center=[1, 2]), gate_spec(move=0), gate_spec(staff={'name': 'Htobi1', 'actions': ['DANCE']}),
                  gate_spec(name='A_VERY_LONG_MAP_EVENT', map=True)):
            r = recipe(1)
            r['events'] = [e]
            bad.append(r)
        r = recipe(1)
        r['events'] = [gate_spec(), gate_spec()]
        bad.append(r)
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'Mhsg', 'params': 0, 'position': [0, 0, 0], 'evnt': 'NOPE'}]
        bad.append(r)
        for r in bad:
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(r)


class PuzzleKit(unittest.TestCase):
    """the puzzle kit's actors (their words come from the port's manifest, mod_stages_puzzle.h) as the builder writes
    them, the lava's glow path and the doors' models"""

    def test_lava_path(self):
        r = recipe(1)
        path = [[-500.0, -315.0, 100.0, 1], [500.0, -315.0, 100.0, 3], [-500.0, -315.0, 100.0, 1]]
        r['rooms'][0]['actors'] = [{'tag': 'SCOB', 'name': 'magma', 'params': 0, 'position': [0, -315, 100], 'angle': 0, 'angle_z': 0,
                                    'scale': [10, 10, 10], 'path': path},
                                   {'tag': 'SCOB', 'name': 'magma', 'params': 0, 'position': [0, -315, 900], 'angle': 0, 'angle_z': 0,
                                    'scale': [5, 10, 5], 'path': path[:2]},
                                   {'tag': 'SCOB', 'name': 'bonbori', 'params': 0x05FFFFC3, 'position': [1, 2, 3], 'angle': 0, 'angle_z': 0,
                                    'scale': [10, 10, 10]}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        rpat, rppn = sb.chunk(rc, 'RPAT'), sb.chunk(rc, 'RPPN')
        self.assertEqual((rpat[1], rppn[1]), (2, 5))
        # the paths: point count, no next path, no switch, not a loop, the first point's offset in RPPN's data
        self.assertEqual(struct.unpack_from('>HHBBHI', rpat[2], 0), (3, 0xFFFF, 0xFF, 0, 0xFFFF, 0))
        self.assertEqual(struct.unpack_from('>HHBBHI', rpat[2], 12), (2, 0xFFFF, 0xFF, 0, 0xFFFF, 3 * 16))
        self.assertEqual(struct.unpack_from('>4B3f', rppn[2], 16), (0xFF, 0xFF, 0xFF, 3, 500.0, -315.0, 100.0))
        # each magma floor reads its own path (its number in the low 16 bits), the torch reads none
        scob = sb.chunk(rc, 'SCOB')[2]
        self.assertEqual([struct.unpack_from('>I', scob, 0x24 * i + 8)[0] for i in range(3)], [0, 1, 0x05FFFFC3])
        # the same as the game's own room: Dragon Roost Cavern room 12's path 0 reads the same way (sb.read_dz)
        self.assertEqual(sb.path_chunks([[[0, 0, 0, 2]]])[1][2], struct.pack('>4B3f', 0xFF, 0xFF, 0xFF, 2, 0.0, 0.0, 0.0))
        bad = recipe(1)
        bad['rooms'][0]['actors'] = [dict(r['rooms'][0]['actors'][0], path=[[1, 2, 3]])]
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(bad)

    def test_puzzle_actors_pass_through(self):
        # the words are the port's; the builder keeps them and the rotation words exactly (a crystal switch's hold switch
        # in angle z, an AND's event in angle x), and writes an area switch's three scale bytes
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'SW_HIT0', 'params': 0x00A0FF09, 'position': [0, 0, 0], 'angle': 0, 'angle_x': 0, 'angle_z': 0x0008},
                                   {'tag': 'ACTR', 'name': 'AND_SW0', 'params': 0x08090002, 'position': [0, 0, 0], 'angle': 0, 'angle_x': 0xFF, 'angle_z': 0xFFFF},
                                   {'tag': 'SCOB', 'name': 'SW_C00', 'params': 0x0003FF0C, 'position': [0, 0, 0], 'angle': 0, 'angle_z': 0, 'scale': [30, 40, 30]},
                                   {'tag': 'TRES', 'name': 'takara3', 'params': 0xFF208001, 'position': [0, 0, 0], 'angle': 0, 'angle_z': 0x2FFF}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        actr = sb.chunk(rc, 'ACTR')[2]
        self.assertEqual(struct.unpack_from('>I', actr, 8)[0], 0x00A0FF09)
        self.assertEqual(struct.unpack_from('>HhH', actr, 0x18), (0, 0, 0x0008))
        self.assertEqual(struct.unpack_from('>IxxxxxxxxxxxxHhH', actr, 0x20 + 8), (0x08090002, 0xFF, 0, 0xFFFF))
        scob = sb.chunk(rc, 'SCOB')[2]
        self.assertEqual((scob[:6], scob[0x20:0x24]), (b'SW_C00', bytes((30, 40, 30, 0xFF))))
        tres = sb.chunk(rc, 'TRES')[2]
        self.assertEqual((struct.unpack_from('>I', tres, 8)[0], struct.unpack_from('>H', tres, 0x1C)[0]), (0xFF208001, 0x2FFF))

    def test_decorations_and_ambient(self):
        # a room's actors and decorations (how many is the runtime's check, room_actor_budget.h); the weather tag's
        # word, its mode in angle z, its switch in angle x and its three scale bytes are written as the runtime gives them
        r = recipe(1)
        weather = {'tag': 'SCOB', 'name': 'ky_tag0', 'params': 0x011802FF, 'position': [0, 0, 0], 'angle': 0, 'angle_x': 0x00FF,
                   'angle_z': 0x0001, 'scale': [24, 2, 24]}
        jar = {'tag': 'ACTR', 'name': 'Kmtub', 'params': 0x727FFF3F, 'position': [100, 0, 0], 'angle': 90, 'angle_z': 0x00FF}
        r['rooms'][0]['actors'] = [weather] + [dict(jar) for _ in range(39)]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        scob = sb.chunk(rc, 'SCOB')
        self.assertEqual((scob[1], scob[2][:7], struct.unpack_from('>I', scob[2], 8)[0]), (1, b'ky_tag0', 0x011802FF))
        self.assertEqual(struct.unpack_from('>HhH', scob[2], 0x18), (0x00FF, 0, 0x0001))
        self.assertEqual(scob[2][0x20:], bytes((24, 2, 24, 0xFF)))
        actr = sb.chunk(rc, 'ACTR')
        self.assertEqual((actr[1], actr[2][:5]), (39, b'Kmtub'))
        r['rooms'][0]['actors'] += [dict(jar) for _ in range(48)]
        sb.check_recipe(r)  # a full room (64 points and 24 decorations): the builder has no limit of its own
        self.assertEqual(sb.chunk(sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0])), 'ACTR')[1], 87)

    def test_door_models_and_sealed(self):
        # the template's models each door needs (d_a_door10.cpp chkMakeKey / chkMakeStop)
        self.assertEqual(sb.door_models({'name': 'door10', 'params': 0x0FFFF0FF}), ['door10'])          # plain
        self.assertEqual(sb.door_models({'name': 'door10', 'params': 0x0FFFF47F}), ['door10', 'key10'])  # small key
        self.assertEqual(sb.door_models({'name': 'door20', 'params': 0x0FFFF17E}), ['door20'])          # boss
        self.assertEqual(sb.door_models({'name': 'door10', 'params': 0x0FFFF005}), ['door10', 'stop10'])  # shutter
        self.assertEqual(sb.door_models({'name': 'door10', 'params': 0x0FFFF27D}), ['door10', 'stop10'])  # enemies
        self.assertEqual(sb.door_models({'name': 'door10', 'params': 0x00CFF0FF}), ['door10', 'stop10'])  # back bars (switch 12)
        self.assertEqual(sb.door_models({'name': 'door10', 'params': 0x00CFF47F}), ['door10', 'key10', 'stop10'])
        # a door in one room (both its rooms the same: a door out of the stage, or a sealed one), as the game's own doors
        # out of a stage are (Dragon Roost Cavern's door to the Grappling Hook's room: front and back room 10)
        r = recipe(1)
        r['doors'] = [{'position': [0, 0, 0], 'angle': 0, 'rooms': [0, 0], 'name': 'door10', 'params': 0x0FFFF0BF}]
        sb.check_recipe(r)
        d = sb.build_dzs(template_dzs(), r)
        sb.check_room_table(d, r['doors'])
        door = sb.chunk(sb.read_dz(d), 'TGDR')[2]
        self.assertEqual((struct.unpack_from('>I', door, 8)[0], struct.unpack_from('>h', door, 0x18)[0]), (0x0FFFF0BF, 0))  # front and back room 0
        r['doors'][0]['rooms'] = [0, 1]
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(r)  # a room the stage doesn't have


class Moving(unittest.TestCase):
    """the moving platforms and traps (mod_stages_moving.h): a moving platform's path number in byte 1 (d_a_hmlif) and its
    loop flag, a blade trap's in byte 0 (d_a_obj_trap), the rest of each word kept"""

    def test_path_bytes_and_loop(self):
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'Hmlif', 'params': 0x8005FFFF, 'position': [0, 0, 0], 'angle': 0,
                                    'path': [[0, 0, 0, 0], [1000, 0, 0, 0], [1000, 500, 800, 0]], 'path_byte': 1, 'path_loop': True},
                                   {'tag': 'ACTR', 'name': 'Trap', 'params': 0x000001FF, 'position': [-1200, 0, -300], 'angle': 0,
                                    'path': [[-1200, 0, -300, 0], [1200, 0, -300, 0]], 'path_byte': 0},
                                   {'tag': 'ACTR', 'name': 'Hbrf1', 'params': 0x00FF0103, 'position': [0, 0, 0], 'angle': 90},
                                   {'tag': 'ACTR', 'name': 'Bk', 'params': 0xFFFF5040, 'position': [0, 0, 300], 'angle': 0,
                                    'path': [[0, 0, 300, 0], [700, 0, 300, 0], [700, 0, 900, 0]], 'path_byte': 2, 'path_loop': True}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        actr = sb.chunk(rc, 'ACTR')[2]
        # path 0 in the platform's byte 1 (its speed, smooth bit and path switch kept), path 1 in the trap's byte 0 (its
        # speed type kept), the elevator's word as given, path 2 in the patrolling Bokoblin's byte 2 (its sight and type kept)
        self.assertEqual([struct.unpack_from('>I', actr, 0x20 * i + 8)[0] for i in range(4)], [0x800500FF, 0x00000101, 0x00FF0103, 0xFF025040])
        rpat = sb.chunk(rc, 'RPAT')
        self.assertEqual(rpat[1], 3)
        self.assertEqual(struct.unpack_from('>HHBBHI', rpat[2], 24), (3, 0xFFFF, 0xFF, 1, 0xFFFF, 5 * 16))  # the Bokoblin's goes round
        # the platform's path closes (byte 5 of its entry), the trap's doesn't
        self.assertEqual(struct.unpack_from('>HHBBHI', rpat[2], 0), (3, 0xFFFF, 0xFF, 1, 0xFFFF, 0))
        self.assertEqual(struct.unpack_from('>HHBBHI', rpat[2], 12), (2, 0xFFFF, 0xFF, 0, 0xFFFF, 3 * 16))
        for bad_field in ({'path_byte': 4}, {'path_loop': 'yes'}):
            bad = recipe(1)
            bad['rooms'][0]['actors'] = [dict(r['rooms'][0]['actors'][0], **bad_field)]
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(bad)
        bad = recipe(1)
        bad['rooms'][0]['actors'] = [dict(r['rooms'][0]['actors'][2], path_loop=True)]  # a loop without a path
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(bad)

    def test_platform_rest_in_point_bytes(self):
        """a moving platform's rest (dwell_s, mod_stages_moving.h): tenths of a second in the fourth argument byte of each
        of its path's points, the other three 0xFF; the port's hook on daHmlif_c::lift_normal_move reads it"""
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'Hmlif', 'params': 0x0003FFFF, 'position': [0, 0, 0], 'angle': 0,
                                    'path': [[0, 0, 0, 20], [0, 900, 0, 20]], 'path_byte': 1},
                                   {'tag': 'ACTR', 'name': 'Hmlif', 'params': 0x0003FFFF, 'position': [500, 0, 0], 'angle': 0,
                                    'path': [[500, 0, 0, 0], [500, 0, 900, 0]], 'path_byte': 1}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        rppn = sb.chunk(rc, 'RPPN')
        self.assertEqual(rppn[1], 4)
        points = [struct.unpack_from('>4B3f', rppn[2], 16 * i) for i in range(4)]
        self.assertEqual([p[:4] for p in points], [(0xFF, 0xFF, 0xFF, 20)] * 2 + [(0xFF, 0xFF, 0xFF, 0)] * 2)
        self.assertEqual(points[1][4:], (0.0, 900.0, 0.0))
        bad = recipe(1)
        bad['rooms'][0]['actors'] = [dict(r['rooms'][0]['actors'][0], path=[[0, 0, 0, 20], [0, 900, 0, 'x']])]
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(bad)


class Enemies(unittest.TestCase):
    """the enemies' words come from the port's manifest (mod_stages_actors.h); a Wizzrobe's room path goes into its
    word's byte 3 (d_a_wz), a sealed door gets a wall the bars can't let a fast Link past"""

    def test_wizzrobe_path_byte(self):
        r = recipe(1)
        r['rooms'][0]['actors'] = [{'tag': 'ACTR', 'name': 'wiz_r', 'params': 0xFF2AFF00, 'position': [0, 0, 0], 'angle': 0,
                                    'path': [[-500, 0, 0, 0], [500, 100, 300, 0]], 'path_byte': 3},
                                   {'tag': 'ACTR', 'name': 'amos2', 'params': 0xFF00FF00, 'position': [100, 0, 0], 'angle': 90},
                                   {'tag': 'ACTR', 'name': 'wiz_r', 'params': 0xFFFFFF00, 'position': [0, 0, 0], 'angle': 0,
                                    'path': [[-500, 0, 0, 0], [500, 100, 300, 0]], 'path_byte': 3}]
        sb.check_recipe(r)
        rc = sb.read_dz(sb.build_dzr(kit_dzr(), 0, r['rooms'][0]))
        actr = sb.chunk(rc, 'ACTR')[2]
        # paths 0 and 1 in byte 3, the rest of each word kept (its appearing switch 0x2A); the Armos' word as given
        self.assertEqual([struct.unpack_from('>I', actr, 0x20 * i + 8)[0] for i in range(3)], [0x002AFF00, 0xFF00FF00, 0x01FFFF00])
        self.assertEqual(sb.chunk(rc, 'RPAT')[1], 2)
        self.assertEqual(struct.unpack_from('>4B3f', sb.chunk(rc, 'RPPN')[2], 16), (0xFF, 0xFF, 0xFF, 0, 500.0, 100.0, 300.0))
        bad = recipe(1)
        bad['rooms'][0]['actors'] = [dict(r['rooms'][0]['actors'][0], path_byte=5)]  # no such byte
        with self.assertRaises(sb.BuildError):
            sb.check_recipe(bad)

    def test_sealed_door_wall(self):
        sealed = {'position': [100, 0, -200], 'angle': 90, 'rooms': [0, 0], 'name': 'door10', 'params': 0x0FFFF0BF}
        shutter = {'position': [0, 0, 0], 'angle': 0, 'rooms': [0, 1], 'name': 'door10', 'params': 0x0FFFF005}
        self.assertTrue(sb.sealed(sealed))
        self.assertFalse(sb.sealed(shutter))
        self.assertFalse(sb.sealed(dict(sealed, params=0x00CFF0BF)))  # back bars on a switch: it can open
        vertices, triangles = [(0.0, 0.0, 0.0)], []
        self.assertEqual(sb.door_walls(vertices, triangles, [sealed, shutter], 0), 1)
        self.assertEqual(sb.door_walls(vertices, triangles, [sealed], 1), 0)  # not this room's door
        self.assertEqual((len(vertices), len(triangles)), (5, 4))
        # in the door's plane (facing +x at 90 degrees: the wall runs along z), 3.2 m wide and both faces of col_wall
        xs = {round(v[0]) for v in vertices[1:]}
        zs = sorted({round(v[2]) for v in vertices[1:]})
        self.assertEqual((xs, zs), ({100}, [-360, -40]))
        self.assertEqual({t[3] for t in triangles}, {sb.SURFACES.index('col_wall')})
        normals = []
        for a, b, c, _, e in triangles:
            pa, pb, pc = vertices[a], vertices[b], vertices[c]
            u = [pb[k] - pa[k] for k in range(3)]
            v = [pc[k] - pa[k] for k in range(3)]
            normals.append(round(u[1] * v[2] - u[2] * v[1]))
            self.assertEqual(e, sb.NO_EXIT)
        self.assertEqual(sorted(n > 0 for n in normals), [False, False, True, True])

    def test_door_jambs(self):
        # the game's door collision has no sides: every door of the room gets two, at the doorway's edges, both faces
        door = {'position': [0, 0, 1000], 'angle': 0, 'rooms': [0, 1], 'name': 'door10', 'params': 0x0FFFF005}
        vertices, triangles = [], []
        self.assertEqual(sb.door_jambs(vertices, triangles, [door], 1), 1)
        self.assertEqual(sb.door_jambs(vertices, triangles, [door], 2), 0)
        self.assertEqual((len(vertices), len(triangles)), (8, 8))
        self.assertEqual(sorted({round(v[0]) for v in vertices}), [-150, 150])         # facing +z: the sides at x = +-1.5 m
        self.assertEqual(sorted({round(v[2]) for v in vertices}), [940, 1060])         # deeper than the slab (z +-50)
        self.assertEqual(sorted({round(v[1]) for v in vertices}), [-20, 300])
        # turned 90 degrees (facing +x): the sides at z = +-1.5 m round the door
        vertices, triangles = [], []
        sb.door_jambs(vertices, triangles, [dict(door, angle=90, position=[500, 0, 0])], 0)
        self.assertEqual(sorted({round(v[2]) for v in vertices}), [-150, 150])
        self.assertEqual(sorted({round(v[0]) for v in vertices}), [440, 560])
        # the passage between them stays free: nothing between the jambs
        self.assertTrue(all(abs(round(v[2])) == 150 for v in vertices))
        # the boss door is 5 m wide and 5 m high: its jambs stand at its own edges
        vertices, triangles = [], []
        sb.door_jambs(vertices, triangles, [dict(door, name='door20', params=0x0FFFF17E)], 0)
        self.assertEqual((sorted({round(v[0]) for v in vertices}), max(v[1] for v in vertices)), ([-250, 250], 500))


class Memory(unittest.TestCase):
    def test_loaded_rows(self):
        # the rooms the game holds with each room: its room table row; a note where they pass the budget
        dzs = template_dzs()
        rows = sb.loaded_rows(dzs, {0: 40 << 20, 1: 50 << 20})
        self.assertEqual(rows, [(0, [0, 1], 90 << 20), (1, [1, 0], 90 << 20)])
        self.assertEqual(sb.memory_notes(rows, 4 << 20), [])
        notes = sb.memory_notes(rows, 8 << 20)
        self.assertEqual(len(notes), 2)
        self.assertIn('room 0: the rooms loaded with it (0, 1) take 98.0 MiB', notes[0])
        self.assertEqual(sb.loaded_rows(dzs, {1: 1}), [(1, [1, 0], 1)])


def packed_file(w, h, srgb=True, alpha=False, visible=0, fill=b'\x21\x43\x65\x07\x1b\x1b\x1b\x1b'):
    """a packed picture as the port writes it (picture_packer::file): every block `fill`, the surface's numbers made up"""
    block = 16 if alpha else 8
    image, mips = fill * (w * h // 16 * block // 8), fill * 64
    fmt = (0x33 if alpha else 0x31) | (0x400 if srgb else 0)
    return sb.Packed.HEADER.pack(b'WMPX', 1, w, h, fmt, max(w, h).bit_length(), 4, 0x10000, 0x1000, w // 4, len(image), *range(0x100, 0x10C),
                                 len(image), len(mips), 41.5, 5.25 if visible else 2.0, 0.5, visible) + image + mips


class PackedPictures(unittest.TestCase):
    def test_file(self):
        with tempfile.TemporaryDirectory() as d:
            body = sb.png(64, 8, b''.join(b'\0' + bytes(256) for _ in range(8)))
            self.assertEqual(sb.png_size(body), (64, 8))
            self.assertIsNone(sb.png_size(b'GIF89a' + body[6:]))
            self.assertIsNone(sb.read_packed(d, body, True))
            path = os.path.join(d, sb.packed_name(body, True))
            for bad in (b'', packed_file(64, 8)[:-1], b'X' + packed_file(64, 8)[1:], packed_file(96, 8)):
                with open(path, 'wb') as f:
                    f.write(bad)
                self.assertIsNone(sb.read_packed(d, body, True))
            with open(path, 'wb') as f:
                f.write(packed_file(64, 8))
            p = sb.read_packed(d, body, True)
            self.assertEqual((p.width, p.height, p.format, p.levels, len(p.image), len(p.mips), p.psnr, p.visible), (64, 8, 0x431, 7, 256, 512, 41.5, False))
            self.assertIsNone(sb.read_packed(d, body, False))  # for the eye and as plain numbers are two files

    def test_notes(self):
        ok = {'file': 'a.png', 'visible': False, 'texel': 1, 'block': 1}
        line = {'file': 'b.png', 'visible': True, 'texel': 7.25, 'block': 1}
        soft = {'file': 'c.png', 'visible': True, 'texel': 2, 'block': 1.75}
        notes = sb.packed_notes([{'room': 0, 'pictures': [ok, line]}, {'room': 3, 'pictures': [line, soft]}, {'room': 4}])
        self.assertEqual(len(notes), 2)
        self.assertIn('b.png loses visibly when packed (room 0, 3)', notes[0])
        self.assertIn('fine lines', notes[0])
        self.assertIn('soft shades', notes[1])

    def test_recipe(self):
        r = recipe(1)
        r['rooms'][0]['textures'] = {'T': '/p/a.png'}
        for packed in ({'version': 1, 'pictures': True}, {'version': 1, 'pictures': ['/p/a.png']}):
            r['rooms'][0]['packed_textures'] = packed
            sb.check_recipe(r)
        for packed in (True, {'version': 2, 'pictures': True}, {'version': 1, 'pictures': []}, {'version': 1, 'pictures': ['/p/b.png']}, {'pictures': True}):
            r['rooms'][0]['packed_textures'] = packed
            with self.assertRaises(sb.BuildError):
                sb.check_recipe(r)

    def test_sizes(self):
        for w, h in ((64, 8), (768, 1024), (192, 40)):
            chain = sb.mip_chain(w, h, bytes(w * h * 4), True)
            self.assertEqual(sb.unpacked_bytes(w, h), w * h * 4 + len(sb.pack_mips(w, h, chain)[0]))


class Mips(unittest.TestCase):
    def test_mip_chain_layout(self):
        # the mip blocks the texture swap writes, against GX2CalcSurfaceSizeAndAlignment (LatteAddrLib) for linear
        # aligned RGBA8: levels above 0 padded to powers of two, pitch 64 texels, 256-byte aligned
        for (w, h), (levels, size, offsets) in (
                ((768, 1024), (11, 1408768, [3145728, 1048576, 1310720, 1376256, 1392640, 1400832, 1404928, 1406976, 1408000, 1408512])),
                ((1024, 64), (11, 88832, [262144, 65536, 81920, 86016, 87040, 87552, 87808, 88064, 88320, 88576])),
                ((192, 40), (8, 23808, [30720, 16384, 20480, 22528, 23040, 23296, 23552])),
                ((64, 8), (7, 2560, [2048, 1024, 1536, 1792, 2048, 2304]))):
            chain = sb.mip_chain(w, h, bytes(range(256)) * (w * h // 64), True)
            self.assertEqual(len(chain) + 1, levels)
            self.assertEqual(chain[-1][:2], (1, 1))
            blob, offs = sb.pack_mips(w, h, chain)
            self.assertEqual((len(blob), offs[:len(offsets)]), (size, offsets))
            self.assertEqual(set(offs[len(offsets):]), {0})
        # 3 x 1 down to 1 x 1 averages all three texels; a flat picture stays flat at every level (sRGB round trip)
        chain = sb.mip_chain(192, 8, bytes([200, 100, 50, 255]) * (192 * 8), True)
        for lw, lh, texels in chain:
            self.assertEqual(texels, bytes([200, 100, 50, 255]) * (lw * lh))
        lin = sb.mip_chain(64, 8, bytes([0, 0, 0, 0, 255, 255, 255, 255]) * 256, False)
        self.assertEqual(lin[0][2][:8], bytes([128, 128, 128, 128]) * 2)  # linear textures average the stored values


@unittest.skipUnless(os.environ.get('WWHD_TEST_GAME'), 'set WWHD_TEST_GAME to a game folder to build from the player\'s files')
class FromGameFiles(unittest.TestCase):
    def test_room_light_on_game_tables(self):
        """Dragon Roost's light tables with three room lights (one borrowed from the Forbidden Woods): every row names
        entries the tables have, the template's entries stay, and shared lights share entries"""
        game = os.environ['WWHD_TEST_GAME']

        def dzs(stage):
            f = gp.room_files(game, '%s_Stage.szs' % stage)
            return sb.embedded_files(base.Bfres(f[[n for n in f if n.endswith('.bfres')][0]]))['stage.dzs']
        tmpl, woods = dzs('M_NewD2'), dzs('kindan')
        r = recipe(4, doors=True)
        r['template'] = 'M_NewD2'
        for k, room in enumerate(r['rooms']):
            room['kit'] = {'stage': 'M_NewD2', 'room': [2, 4, 6, 7][k]}
        r['lights'] = {'warm': {'ambient': '#603018', 'light_colour': '#ffb060', 'fog_colour': '#803c10', 'fog_near': 5, 'fog_far': 40},
                       'woods': {'stage': 'kindan', 'room': 2}}
        r['rooms'][0]['light'] = 'warm'
        r['rooms'][1]['light'] = 'warm'
        r['rooms'][2]['light'] = 'woods'
        sb.check_recipe(r)
        old = {c[0]: c for c in sb.read_dz(tmpl)}
        got = {c[0]: c for c in sb.read_dz(sb.build_dzs(tmpl, r, None, {'kindan': woods}))}
        envr, colo, pale, virt = (got[t][2] for t in ('EnvR', 'Colo', 'Pale', 'Virt'))
        nc, np_, nv = got['Colo'][1], got['Pale'][1], got['Virt'][1]
        self.assertEqual(colo[:old['Colo'][1] * 12], old['Colo'][2][:old['Colo'][1] * 12])
        self.assertEqual(pale[:old['Pale'][1] * sb.PALE_SIZE], old['Pale'][2][:old['Pale'][1] * sb.PALE_SIZE])
        for k in range(4):
            for ci in envr[8 * k:8 * k + 8]:
                self.assertLess(ci, nc)
                for pi in colo[12 * ci:12 * ci + 6]:
                    self.assertLess(pi, np_)
                    self.assertLess(pale[sb.PALE_SIZE * pi + 0x21], nv)
        self.assertEqual(envr[24:32], old['EnvR'][2][8 * 7:8 * 7 + 8])  # no light: the kit room's row
        self.assertEqual(envr[0:8], envr[8:16])  # one named light, one row (room 0's base), although the kit rooms' rows differ
        self.assertNotEqual(old['EnvR'][2][16:24], old['EnvR'][2][32:40])
        p = pale[sb.PALE_SIZE * colo[12 * envr[0]]:][:sb.PALE_SIZE]
        self.assertEqual((p[9:12].hex(), p[6:9].hex(), p[0x1E:0x21].hex()), ('ffb060', '603018', '803c10'))

    def test_gate_events_on_game_lists(self):
        """every dungeon's event_list.dat reads back byte for byte; with the gates' events added to Cave01's, the
        template's generic events (the fire's fire_off_cam) keep their place and the new ones are found by name"""
        game = os.environ['WWHD_TEST_GAME']

        def lists(stage):
            f = gp.room_files(game, '%s_Stage.szs' % stage)
            return sb.embedded_files(base.Bfres(f[[n for n in f if n.endswith('.bfres')][0]]))
        for st in ('Cave01', 'M_NewD2', 'kaze', 'Siren', 'M_Dai', 'kindan'):
            d = lists(st)['event_list.dat']
            self.assertEqual(se.EventList(d).serialize(), d, st)
        # the game's own shutter event (Siren's HYSDOOROPEN): its camera relative to the shutter, its Htobi1 staff's OPEN
        hys = se.EventList(lists('Siren')['event_list.dat']).describe('HYSDOOROPEN')
        self.assertEqual([c['name'] for c in hys['staff'][0]['cuts']], ['WAIT', 'OPEN', 'WAIT'])
        self.assertEqual(hys['staff'][1]['cuts'][0]['props']['RelActor'], '@STARTER')
        cave = lists('Cave01')['event_list.dat']
        before = se.EventList(cave).names()
        merged, idx = se.merge_events(cave, [gate_spec(), gate_spec('R04DOORCLOSE', staff={'name': 'Htobi3', 'actions': ['CLOSE']})])
        after = se.EventList(merged).names()
        self.assertEqual(after[:len(before)], before)
        self.assertEqual(after.index('fire_off_cam'), before.index('fire_off_cam'))
        self.assertEqual(idx, {'HYSDOOROPEN': len(before), 'R04DOORCLOSE': len(before) + 1})
        # Siren (the Rime Observatory's template) with every kind of gate: each door event the doors look up by name
        # (d_door_info.cpp's table, the boss door's DEFAULT_BS_SHUTTER_F, the shutters' DEFAULT_SHUTTER_DOOR_10 / _12)
        # is there once, as the template's
        siren = lists('Siren')['event_list.dat']
        old = se.EventList(siren)
        merged, idx = se.merge_events(siren, [gate_spec(), gate_spec('R03DOOROPEN', staff={'name': 'Htobi2', 'actions': ['OPEN']}),
                                              gate_spec('htetu1_open', staff=None), gate_spec('EFFAPPEAR', staff=None),
                                              gate_spec('MODGATE00', staff=None, map=True)])
        new = se.EventList(merged)
        for name in ('DEFAULT_STOP_OPEN', 'DEFAULT_SHUTTER_DOOR_F', 'DEFAULT_SHUTTER_DOOR_F_STOP', 'DEFAULT_BS_SHUTTER_F', 'DEFAULT_KNOB_DOOR_F_OPEN',
                     'DEFAULT_KNOB_DOOR_B_OPEN', 'DEFAULT_KNOB_TALK', 'HKYO_DOOR', 'SHUTTER_DROP_CARRY', 'DEFAULT_SHUTTER_DOOR_10', 'DEFAULT_SHUTTER_DOOR_12'):
            self.assertEqual(new.names().count(name), 1, name)
            self.assertEqual(new.describe(name), old.describe(name), name)

    def test_searchlight_events_as_the_fortress(self):
        """the searchlight's catch events added to a template's list are the fortress's own (MajyuE's event_list.dat):
        the same staff, cuts in the same order and the same properties; only the event flags differ"""
        game = os.environ['WWHD_TEST_GAME']

        def lists(stage):
            f = gp.room_files(game, '%s_Stage.szs' % stage)
            return sb.embedded_files(base.Bfres(f[[n for n in f if n.endswith('.bfres')][0]]))

        def shape(d):  # without the flags (each list numbers its own)
            return [(s['name'], s['type'], [(c['name'], len(c['wait']), c['props']) for c in s['cuts']]) for s in d['staff']]
        fortress = se.EventList(lists('MajyuE')['event_list.dat'])
        siren = lists('Siren')['event_list.dat']
        specs = [{'name': name, 'search': kind} for kind, (name, _, _) in se.SEARCH_EVENTS.items()]
        merged, idx = se.merge_events(siren, specs)
        new = se.EventList(merged)
        for kind, (name, _, _) in se.SEARCH_EVENTS.items():
            mine, theirs = new.describe(name), fortress.describe(name)
            self.assertEqual(sorted(shape(mine)), sorted(shape(theirs)), name)
            self.assertEqual((mine['priority'], mine['jingle']), (theirs['priority'], theirs['jingle']), name)
            # the event ends with the TIMEKEEPER's last count, as the fortress's
            keeper = [st for st in mine['staff'] if st['name'] == 'TIMEKEEPER'][0]
            self.assertEqual(mine['end'][0], keeper['cuts'][-1]['set'], name)
        self.assertEqual(sorted(idx), sorted(n for n, _, _ in se.SEARCH_EVENTS.values()))
        self.assertEqual(new.names()[:len(se.EventList(siren).names())], se.EventList(siren).names())
        with self.assertRaises(se.EventError):  # the light looks its events up by these names only
            se.merge_events(siren, [{'name': 'Search_Light_Find', 'search': 'wall'}])

    def test_build(self):
        game = os.environ['WWHD_TEST_GAME']
        with tempfile.TemporaryDirectory() as d:
            for rooms, x in ((1, (-36, -10)), (2, None)):
                r = recipe(rooms, doors=rooms == 2)
                if rooms == 2:  # the second room: the template's own room 1 as it is, with a chest and an enemy
                    r['rooms'][1]['kit_ground'] = True
                    r['rooms'][1]['actors'] = [{'tag': 'TRES', 'name': 'takara2', 'params': 0xFF000000, 'position': [0, 0, 0], 'angle_z': 0x15FF}]
                for k, room in enumerate(r['rooms']):
                    x0, x1 = x or ((-36, -10) if k == 0 else (-10, 16))
                    pos, tris = box_room(x0, x1)
                    room['ground'] = os.path.join(d, 'room%d.glb' % k)
                    write_glb(room['ground'], [('room', 0, pos, tris)], ['rock'])
                    if room.get('kit_ground'):  # an exit on the kit's floor near its spawn
                        room['ground'] = ''
                        room['exits'][0]['min'], room['exits'][0]['max'] = [-1100, -300, -300], [-500, -100, 300]
                        room['spawns'][0]['position'] = [-800, -200, 0]
                        continue
                    room['spawns'][0]['position'] = [100 * (x0 + 2), 0, 0]
                    room['exits'][0]['min'] = [100 * (x1 - 3), -10, -500]
                    room['exits'][0]['max'] = [100 * x1, 10, 500]
                path = os.path.join(d, 'recipe.json')
                with open(path, 'w') as f:
                    json.dump(r, f)
                out = os.path.join(d, 'out%d' % rooms)
                meta = sb.build(game, path, out)
                self.assertFalse(meta['cached'])
                self.assertEqual(sorted(meta['files']), ['Zabc123_Room%d.szs' % k for k in range(rooms)] + ['Zabc123_Stage.szs'])
                for k in range(rooms):
                    files = archive(os.path.join(out, 'Zabc123_Room%d.szs' % k))
                    self.assertIn('Room%d.bfres' % k, files)
                    self.assertIn('model.sharcfb', files)
                    src = base.Bfres(files['Room%d.bfres' % k])
                    if not r['rooms'][k].get('kit_ground'):
                        self.assertEqual([n for n, _ in src.dict(src.rel(0x20))], ['model'])
                        # the graft has the textures its material samples and the kit's embedded files
                        kit = base.Bfres(gp.room_files(game, 'Cave01_Room%d.szs' % k)['Room%d.bfres' % k])
                        sampled = sb.km.texture_names(kit, sb.kit_materials(kit), [sb.main_material(kit)])
                        self.assertEqual(sorted(n for n, _ in src.dict(src.rel(0x24))), sorted(sampled))
                        self.assertEqual(sorted(sb.embedded_files(src)), sorted(sb.embedded_files(kit)))
                        self.assertLess(len(src.b), len(kit.b))
                    emb = sb.embedded_files(src)
                    groups, tris = sb.read_dzb_summary(emb['room.dzb'])
                    self.assertEqual(groups[0][3], k)
                    self.assertEqual(sb.chunk(sb.read_dz(emb['room.dzr']), 'PLYR')[1], 1)
                stage = archive(os.path.join(out, 'Zabc123_Stage.szs'))
                bf = [n for n in stage if n.endswith('.bfres')][0]
                dzs = sb.embedded_files(base.Bfres(stage[bf]))['stage.dzs']
                sb.check_room_table(dzs, r['doors'])
                self.assertTrue(sb.build(game, path, out)['cached'])  # unchanged inputs: the cache

    def test_texture_override(self):
        # Ice Ring Isle's cave (MiniHyo room 0) as the kit, its main ice texture replaced by a generated picture: the
        # room's copy holds the picture as one linear RGBA8 sRGB level, the ground's material samples it; a texture
        # the kit doesn't have, a picture of the wrong size and a non-colour texture are build errors
        game = os.environ['WWHD_TEST_GAME']
        w, h = 128, 256
        rows = b''.join(b'\0' + bytes(v for x in range(w) for v in ((x * 2) & 255, y & 255, (x ^ y) & 255, 255)) for y in range(h))
        rgba = b''.join(bytes(v for x in range(w) for v in ((x * 2) & 255, y & 255, (x ^ y) & 255, 255)) for y in range(h))
        with tempfile.TemporaryDirectory() as d:
            pic = os.path.join(d, 'ice.png')
            with open(pic, 'wb') as f:
                f.write(sb.png(w, h, rows))
            r = recipe(1)
            r['template'] = 'MiniHyo'  # its stage archive has no models: a template without doors is fine
            room = r['rooms'][0]
            room['kit'] = {'stage': 'MiniHyo', 'room': 0}
            room['ground'] = os.path.join(d, 'room.glb')
            pos, tris = box_room(-36, -10)
            write_glb(room['ground'], [('room', 0, pos, tris)], ['ice'])
            room['materials'] = {'ice': 'Y_keyitem_boots_dragon3_lambert108_v'}
            room['textures'] = {'Txy_koori8': pic}
            room['spawns'][0]['position'] = [-3400, 0, 0]
            room['exits'][0]['min'], room['exits'][0]['max'] = [-1300, -10, -500], [-1000, 10, 500]
            path = os.path.join(d, 'recipe.json')
            with open(path, 'w') as f:
                json.dump(r, f)
            out = os.path.join(d, 'out')
            sb.build(game, path, out)
            src = base.Bfres(archive(os.path.join(out, 'Zabc123_Room0.szs'))['Room0.bfres'])
            textures = dict(src.dict(src.rel(0x24)))
            t = textures['Txy_koori8']
            surf = t + 4
            self.assertEqual((src.u32(surf + 4), src.u32(surf + 8), src.u32(surf + 0x10), src.u32(surf + 0x14), src.u32(surf + 0x30)),
                             (w, h, 9, base.FMT_RGBA8_SRGB, base.TILE_LINEAR_ALIGNED))
            at = src.rel(t + 0xB0)
            self.assertEqual(bytes(src.b[at:at + len(rgba)]), rgba)
            # the full mip chain (9 levels down to 1 x 1), laid out as GX2 computes it (LatteAddrLib): level 1 at the
            # mip pointer, 64 x 128 with a 64-texel pitch; the view shows every level
            self.assertEqual(src.u32(t + 0x7C), 9)
            self.assertEqual((src.u32(surf + 0x28), [src.u32(surf + 0x40 + 4 * k) for k in range(9)]),
                             (65280, [131072, 32768, 49152, 57344, 61440, 63488, 64512, 65024, 0]))
            mip = src.rel(t + 0xB4)
            self.assertEqual(mip % 0x100, 0)
            # level 1 texel (x 5, y 7): the mean, in linear light, of source texels x 10..11, y 14..15
            lin = [((v / 255 + 0.055) / 1.055) ** 2.4 if v > 10 else v / 255 / 12.92 for v in range(256)]
            want = []
            for c in range(3):
                m = sum(lin[rgba[(y * w + x) * 4 + c]] for y in (14, 15) for x in (10, 11)) / 4
                want.append(round(255 * (1.055 * m ** (1 / 2.4) - 0.055 if m > 0.0031308 else 12.92 * m)))
            got = list(src.b[mip + (7 * 64 + 5) * 4:mip + (7 * 64 + 5) * 4 + 4])
            for g, e in zip(got[:3], want):
                self.assertLessEqual(abs(g - e), 1)
            self.assertEqual(got[3], 255)
            # only what the room draws: the textures its material samples (the kit's others, Txy_koori6 among them, are
            # left out), the kit's own pictures for the ones not overridden; no kit model, no unused picture
            kit = base.Bfres(gp.room_files(game, 'MiniHyo_Room0.szs')['Room0.bfres'])
            sampled = sb.km.texture_names(kit, sb.kit_materials(kit), ['Y_keyitem_boots_dragon3_lambert108_v'])
            self.assertEqual(sorted(textures), sorted(sampled))
            self.assertNotIn('Txy_koori6', textures)
            for n in sampled:
                if n != 'Txy_koori8':
                    k = dict(kit.dict(kit.rel(0x24)))[n]
                    self.assertEqual(bytes(src.b[src.rel(textures[n] + 0xB0):src.rel(textures[n] + 0xB0) + kit.u32(k + 0x24)]),
                                     bytes(kit.b[kit.rel(k + 0xB0):kit.rel(k + 0xB0) + kit.u32(k + 0x24)]))
            pictures = sum(src.u32(t + 0x24) + src.u32(t + 0x2C) for t in textures.values())
            self.assertLess(len(src.b), pictures + (256 << 10))  # the pictures and little else (the box room's model, the dzb, the dzr)
            with open(os.path.join(out, 'stage.json')) as f:
                meta = json.load(f)
            with open(os.path.join(out, 'Zabc123_Room0.szs'), 'rb') as f:
                self.assertEqual(meta['rooms'][0]['archive_bytes'], sb.archive_size(f.read()))
            self.assertEqual(meta['rooms'][0]['textures'], sampled)
            self.assertEqual(meta['rooms'][0]['loaded_rooms'], [0])
            self.assertEqual(meta['notes'], [])
            # the ground's material samples the replaced texture
            model = dict(src.dict(src.rel(0x20)))['model']
            refs = []
            for _, mat in src.dict(src.rel(model + 0x18)):
                for k in range(src.b[mat + 0x10]):
                    refs.append(src.rel(src.rel(mat + 0x28) + 8 * k + 4))
            self.assertIn(t, refs)
            # changing the picture changes the cache key
            with open(pic, 'wb') as f:
                f.write(sb.png(w, h, rows[:-1] + b'\x01'))
            self.assertFalse(sb.build(game, path, out)['cached'])
            for textures, size in (({'Txy_nothing': pic}, (w, h)), ({'Txy_koori8': pic}, (100, 64))):
                with open(pic, 'wb') as f:
                    f.write(sb.png(size[0], size[1], b''.join(b'\0' + bytes(4 * size[0]) for _ in range(size[1]))))
                room['textures'] = textures
                with open(path, 'w') as f:
                    json.dump(r, f)
                with self.assertRaises(sb.BuildError):
                    sb.build(game, path, os.path.join(d, 'bad'))
            # a format the builder doesn't take (a depth or packed-float picture) stays refused; a grey one is taken
            with self.assertRaises(sb.BuildError):
                sb.override_picture('x', 0x816, sb.png(w, h, b''.join(b'\0' + bytes(4 * w) for _ in range(h))))
            self.assertEqual(sb.override_picture('x', 0x34, sb.png(w, h, b''.join(b'\0' + bytes(4 * w) for _ in range(h))))[:2], (w, h))

    def test_extra_materials(self):
        # Ice Ring Isle's cave as the kit: the ground's "wall_lower" and "pillar" are copies of the kit's wall material
        # (lambert5_v, which samples Txy_koori6) with new pictures, "border" a copy of the floor's with one; pillar and
        # wall_lower share a picture (one texture); the kit's own wall material is not used, so the kit's Txy_koori6 is
        # left out; an unused copy is reported; a name the kit has, a texture the material doesn't sample, a wrong size
        # and too many models are build errors
        game = os.environ['WWHD_TEST_GAME']

        def picture(path, w, h, seed):
            with open(path, 'wb') as f:
                f.write(sb.png(w, h, b''.join(b'\0' + bytes(v for x in range(w) for v in ((x + seed) & 255, y & 255, seed, 255)) for y in range(h))))
        with tempfile.TemporaryDirectory() as d:
            lower, border = os.path.join(d, 'lower.png'), os.path.join(d, 'border.png')
            picture(lower, 128, 64, 7)
            picture(border, 64, 64, 99)
            r = recipe(1)
            r['template'] = 'MiniHyo'
            room = r['rooms'][0]
            room['kit'] = {'stage': 'MiniHyo', 'room': 0}
            room['ground'] = os.path.join(d, 'room.glb')
            pos, tris = box_room(-36, -10)
            # floor strips: "ice" and "border"; walls: "wall_lower", "pillar", "wall_lower", "upper"
            write_glb(room['ground'], [('floor', 0, pos[:4], tris[:2]), ('edge', 1, pos[4:8], [(0, 1, 2), (0, 2, 3)]),
                                       ('w0', 2, pos[8:12], [(0, 1, 2), (0, 2, 3)]), ('w1', 3, pos[12:16], [(0, 1, 2), (0, 2, 3)]),
                                       ('w2', 2, pos[16:20], [(0, 1, 2), (0, 2, 3)]), ('w3', 4, pos[20:24], [(0, 1, 2), (0, 2, 3)])],
                      ['ice', 'border', 'wall_lower', 'pillar', 'upper'])
            room['materials'] = {'ice': 'Y_keyitem_boots_dragon3_lambert108_v', 'border': 'floor_border', 'upper': 'Y_keyitem_boots_dragon3_lambert110_v'}
            room['extra_materials'] = {'wall_lower': {'from': 'lambert5_v', 'textures': {'Txy_koori6': lower}},
                                       'pillar': {'from': 'lambert5_v', 'textures': {'Txy_koori6': lower}},
                                       'floor_border': {'from': 'Y_keyitem_boots_dragon3_lambert108_v', 'textures': {'Txy_koori8': border}},
                                       'spare': {'from': 'lambert104_v', 'textures': {'R_02arukutoko': border}}}
            room['spawns'][0]['position'] = [-3400, 0, 0]
            room['exits'][0]['min'], room['exits'][0]['max'] = [-1300, -10, -500], [-1000, 10, 500]
            path = os.path.join(d, 'recipe.json')
            with open(path, 'w') as f:
                json.dump(r, f)
            out = os.path.join(d, 'out')
            meta = sb.build(game, path, out)
            m = meta['rooms'][0]
            self.assertEqual(m['extra_materials'], ['floor_border', 'pillar', 'wall_lower'])
            self.assertEqual(m['unused_extra_materials'], ['spare'])
            src = base.Bfres(archive(os.path.join(out, 'Zabc123_Room0.szs'))['Room0.bfres'])
            textures = dict(src.dict(src.rel(0x24)))
            # the kit's floor and brass textures, one new texture per distinct picture; not the kit's wall texture
            self.assertEqual(sorted(textures), sorted(['Txy_koori8', 'Txq_toudo', 'Txy_koori6_x1', 'Txy_koori8_x0']))
            self.assertEqual(sorted(textures), sorted(m['textures']))
            for name, (w, h) in (('Txy_koori6_x1', (128, 64)), ('Txy_koori8_x0', (64, 64))):
                t = textures[name]
                self.assertEqual(src.cstr(src.rel(t + 0xA8)), name)
                self.assertEqual((src.u32(t + 4 + 4), src.u32(t + 4 + 8), src.u32(t + 4 + 0x14)), (w, h, base.FMT_RGBA8_SRGB))
            # the kit's floor texture keeps its own picture
            kit = base.Bfres(gp.room_files(game, 'MiniHyo_Room0.szs')['Room0.bfres'])
            k = dict(kit.dict(kit.rel(0x24)))['Txy_koori8']
            self.assertEqual(src.u32(textures['Txy_koori8'] + 4 + 0x14), kit.u32(k + 4 + 0x14))
            # each material samples what it should; the copies keep their kit material's shader and samplers
            model = dict(src.dict(src.rel(0x20)))['model']
            mats = dict(src.dict(src.rel(model + 0x18)))
            self.assertEqual(sorted(mats), sorted(['Y_keyitem_boots_dragon3_lambert108_v', 'Y_keyitem_boots_dragon3_lambert110_v', 'floor_border', 'pillar', 'wall_lower']))

            def refs(mat):
                return [(src.cstr(src.rel(src.rel(mat + 0x28) + 8 * i)), src.rel(src.rel(mat + 0x28) + 8 * i + 4)) for i in range(src.b[mat + 0x10])]
            self.assertEqual(refs(mats['wall_lower']), [('Txy_koori6_x1', textures['Txy_koori6_x1'])])
            self.assertEqual(refs(mats['pillar']), refs(mats['wall_lower']))
            self.assertEqual(refs(mats['floor_border']), [('Txy_koori8_x0', textures['Txy_koori8_x0'])])
            self.assertEqual(refs(mats['Y_keyitem_boots_dragon3_lambert108_v']), [('Txy_koori8', textures['Txy_koori8'])])
            kmats = dict(gp.read_model(kit, sb.kit_materials(kit)['lambert5_v'][0])[2])
            shader = lambda b, mat: (b.cstr(b.rel(b.rel(mat + 0x24))), b.cstr(b.rel(b.rel(mat + 0x24) + 4)), bytes(b.b[b.rel(mat + 0x20):b.rel(mat + 0x20) + 48]))
            self.assertEqual(shader(src, mats['wall_lower']), shader(kit, kmats['lambert5_v']))
            # the archive grows by the two pictures (stored once each), not by a copy per material
            with open(os.path.join(out, 'stage.json')) as f:
                self.assertEqual(json.load(f)['rooms'][0]['archive_bytes'], m['archive_bytes'])
            pictures = sum(src.u32(textures[n] + 0x24) + src.u32(textures[n] + 0x2C) for n in ('Txy_koori6_x1', 'Txy_koori8_x0'))
            expect = sum(w * h * 4 + len(sb.pack_mips(w, h, sb.mip_chain(w, h, bytes(w * h * 4), True))[0]) for w, h in ((128, 64), (64, 64)))
            self.assertEqual(pictures, expect)
            self.assertGreater(m['archive_bytes'], pictures)
            # "blend": the copy is drawn translucent, blending on, no depth write, no alpha test; the others keep their state
            import multi_material as mm
            room['extra_materials']['wall_lower']['blend'] = 'add'
            room['extra_materials']['pillar']['blend'] = 'alpha'
            with open(path, 'w') as f:
                json.dump(r, f)
            sb.build(game, path, os.path.join(d, 'blend'))
            blended = base.Bfres(archive(os.path.join(d, 'blend', 'Zabc123_Room0.szs'))['Room0.bfres'])
            bm = dict(blended.dict(blended.rel(dict(blended.dict(blended.rel(0x20)))['model'] + 0x18)))
            state = lambda b, mat: struct.unpack_from('>12I', b.b, b.rel(mat + 0x20))
            for name, value in (('wall_lower', mm.BLEND_ADD), ('pillar', mm.BLEND_ALPHA)):
                words = state(blended, bm[name])
                self.assertEqual((words[mm.RS_FLAGS] & 3, words[mm.RS_DEPTH] & mm.DEPTH_WRITE, words[mm.RS_ALPHA], words[mm.RS_BLEND]), (mm.MODE_TRANSLUCENT, 0, 3, value))
            self.assertEqual(state(blended, bm['floor_border']), state(src, mats['floor_border']))
            # the blended copies come first in their model (a model's translucent materials are drawn in the reverse of
            # their order: these lie over its other surfaces); the others keep the ground model's order
            order = [n for n, _ in blended.dict(blended.rel(dict(blended.dict(blended.rel(0x20)))['model'] + 0x18))]
            self.assertEqual(sorted(order[:2]), ['pillar', 'wall_lower'])
            # "moves_like" a kit material without a texture animation is refused
            room['extra_materials']['pillar']['moves_like'] = 'lambert5_v'
            with open(path, 'w') as f:
                json.dump(r, f)
            with self.assertRaisesRegex(sb.BuildError, 'no texture animation'):
                sb.build(game, path, os.path.join(d, 'moving'))
            del room['extra_materials']['pillar']['moves_like'], room['extra_materials']['pillar']['blend'], room['extra_materials']['wall_lower']['blend']
            # "scroll": the copy gets a texture SRT row of its own (texmtx0, its translation curves), the kit's rows stay
            room['extra_materials']['pillar']['scroll'] = {'u': 0.5, 'wobble': {'v': 0.05, 'seconds': 2}}
            with open(path, 'w') as f:
                json.dump(r, f)
            sb.build(game, path, os.path.join(d, 'scroll'))
            moving = base.Bfres(archive(os.path.join(d, 'scroll', 'Zabc123_Room0.szs'))['Room0.bfres'])
            anims = dict(moving.dict(moving.rel(0x34)))
            self.assertIn('model', anims)
            an = anims['model']
            rows = {moving.cstr(moving.rel(moving.rel(an + 0x2C) + 32 * i + 0x10)): moving.rel(an + 0x2C) + 32 * i for i in range(moving.u16(an + 0x14))}
            row = rows['pillar']
            self.assertEqual(struct.unpack_from('>HHH', moving.b, row), (1, 2, 4))
            self.assertEqual(moving.cstr(moving.rel(moving.rel(row + 0x14) + 12)), 'texmtx0')
            frames = moving.u32(an + 0x10)
            curve = moving.rel(row + 0x18)
            self.assertEqual(struct.unpack_from('>I', moving.b, curve + 4)[0], 0x10)
            self.assertEqual(struct.unpack_from('>f', moving.b, curve + 12)[0], frames - 1)
            self.assertEqual(moving.u32(an + 0x1C), sum(moving.u16(r + 2) for r in rows.values()))
            del room['extra_materials']['pillar']['scroll']
            with open(path, 'w') as f:
                json.dump(r, f)
            # a changed extra picture changes the cache key
            self.assertTrue(sb.build(game, path, out)['cached'])
            picture(lower, 128, 64, 8)
            self.assertFalse(sb.build(game, path, out)['cached'])
            for change in ({'wall_lower': {'from': 'lambert5_v', 'textures': {'Txy_koori6': lower}}, 'lambert104_v': {'from': 'lambert5_v', 'textures': {'Txy_koori6': lower}}},
                           {'wall_lower': {'from': 'lambert5_v', 'textures': {'Txy_koori8': lower}}},
                           {'wall_lower': {'from': 'no_such_v', 'textures': {'Txy_koori6': lower}}},
                           {'wall_lower': {'from': 'R00_1021_tunagi_Y_keyitem_boots_dragon3_sonotahasi1_v', 'textures': {'R_02toudo_down': os.path.join(d, 'odd.png')}}}):
                picture(os.path.join(d, 'odd.png'), 100, 64, 1)
                room['extra_materials'] = change
                with open(path, 'w') as f:
                    json.dump(r, f)
                with self.assertRaises(sb.BuildError):
                    sb.build(game, path, os.path.join(d, 'bad'))

    def test_moving_water(self):
        """Ice Ring Isle's cave (the Rime Observatory's kit) with a pool: the surface drawn with the kit's sea materials
        (its model1) becomes the room's model 1 and only that; the col_water triangles have vertices of their own; a pool
        drawn without the kit's water materials is refused"""
        game = os.environ['WWHD_TEST_GAME']
        with tempfile.TemporaryDirectory() as d:
            r = recipe(1)
            r['template'] = 'MiniHyo'
            room = r['rooms'][0]
            room['kit'] = {'stage': 'MiniHyo', 'room': 0}
            room['ground'] = os.path.join(d, 'room.glb')
            room['materials'] = {'floor': 'lambert104_v', 'wall': 'lambert5_v', 'water_shade': 'SC_00_v_2_', 'water_edge': 'SC_00_v'}
            room['water'] = {'level': -180}
            pos, tris = box_room(-36, -10)
            pool = [(-30, -0.2, -3), (-20, -0.2, -3), (-20, -0.2, 3), (-30, -0.2, 3)]
            write_glb(room['ground'], [('floor', 0, pos[:8], tris[:4]), ('walls', 1, pos[8:], [(a - 8, b - 8, c - 8) for a, b, c in tris[4:]]),
                                       ('shade', 2, pool, [(0, 2, 1), (0, 3, 2)]), ('edge', 3, pool, [(0, 2, 1), (0, 3, 2)]),
                                       ('room_col', 4, pos, tris), ('water_col', 5, pool, [(0, 2, 1), (0, 3, 2)])],
                      ['floor', 'wall', 'water_shade', 'water_edge', 'col_stone', 'col_water'])
            room['spawns'][0]['position'] = [-3400, 0, 0]
            room['exits'][0]['min'], room['exits'][0]['max'] = [-1300, -10, -500], [-1000, 10, 500]
            path = os.path.join(d, 'recipe.json')
            with open(path, 'w') as f:
                json.dump(r, f)
            meta = sb.build(game, path, os.path.join(d, 'out'))
            self.assertEqual(meta['rooms'][0]['water'], {'height': -20.0, 'level': -180.0, 'travel': -160.0, 'triangles': 2, 'vertices': 4,
                                                         'surface_triangles': 4})
            src = base.Bfres(archive(os.path.join(d, 'out', 'Zabc123_Room0.szs'))['Room0.bfres'])
            self.assertEqual([n for n, _ in src.dict(src.rel(0x20))], ['model', 'model1'])
            kinds = {n: sorted({sh.material for sh in gp.read_model(src, n)[1]}) for n, _ in src.dict(src.rel(0x20))}
            self.assertEqual(kinds['model1'], ['SC_00_v', 'SC_00_v_2_'])
            emb = sb.embedded_files(src)
            dzb = emb['room.dzb']
            nv, ov, nt, ot = struct.unpack_from('>4I', dzb, 0)
            groups, _ = sb.read_dzb_summary(dzb)
            water, other = set(), set()
            for i in range(nt):
                a, b, c, _, grp = struct.unpack_from('>5H', dzb, ot + 10 * i)
                (water if groups[grp][4] & 0x100 else other).update((a, b, c))
            self.assertEqual(len(water), 4)
            self.assertFalse(water & other)
            # a light layer on the water (a copy of the kit's lit pool material, lambert103_v of the kit's model): marked
            # with_water it is drawn by model 2, of its own, which the port moves with model 1
            light = os.path.join(d, 'light.png')
            with open(light, 'wb') as f:
                f.write(sb.png(64, 64, b''.join(b'\0' + bytes([255, 255, 255, 255]) * 64 for _ in range(64))))
            room['extra_materials'] = {'water_light': {'from': 'lambert103_v', 'textures': {'R_02water18': light}, 'blend': 'add', 'with_water': True}}
            lit = [(x, y + 0.004, z) for x, y, z in pool]
            write_glb(room['ground'], [('floor', 0, pos[:8], tris[:4]), ('walls', 1, pos[8:], [(a - 8, b - 8, c - 8) for a, b, c in tris[4:]]),
                                       ('shade', 2, pool, [(0, 2, 1), (0, 3, 2)]), ('edge', 3, pool, [(0, 2, 1), (0, 3, 2)]),
                                       ('light', 4, lit, [(0, 2, 1), (0, 3, 2)]),
                                       ('room_col', 5, pos, tris), ('water_col', 6, pool, [(0, 2, 1), (0, 3, 2)])],
                      ['floor', 'wall', 'water_shade', 'water_edge', 'water_light', 'col_stone', 'col_water'])
            with open(path, 'w') as f:
                json.dump(r, f)
            meta = sb.build(game, path, os.path.join(d, 'out_light'))
            self.assertEqual(meta['rooms'][0]['water']['with_water_triangles'], 2)
            src = base.Bfres(archive(os.path.join(d, 'out_light', 'Zabc123_Room0.szs'))['Room0.bfres'])
            self.assertEqual([n for n, _ in src.dict(src.rel(0x20))], ['model', 'model1', 'model2'])
            kinds = {n: sorted({sh.material for sh in gp.read_model(src, n)[1]}) for n, _ in src.dict(src.rel(0x20))}
            self.assertEqual((kinds['model1'], kinds['model2']), (['SC_00_v', 'SC_00_v_2_'], ['water_light']))
            self.assertNotIn('water_light', kinds['model'])
            # a with_water copy of the water layer's own material is refused (it moves with it already)
            room['extra_materials'] = {'water_light': {'from': 'SC_00_v', 'textures': {'R_02water18': light}, 'with_water': True}}
            with open(path, 'w') as f:
                json.dump(r, f)
            with self.assertRaises(sb.BuildError):
                sb.build(game, path, os.path.join(d, 'out_light2'))
            del room['extra_materials']
            # without the kit's water materials (the pool drawn with the floor's): refused, naming them
            write_glb(room['ground'], [('floor', 0, pos[:8], tris[:4]), ('walls', 1, pos[8:], [(a - 8, b - 8, c - 8) for a, b, c in tris[4:]]),
                                       ('shade', 2, pool, [(0, 2, 1), (0, 3, 2)]), ('edge', 3, pool, [(0, 2, 1), (0, 3, 2)]),
                                       ('room_col', 4, pos, tris), ('water_col', 5, pool, [(0, 2, 1), (0, 3, 2)])],
                      ['floor', 'wall', 'water_shade', 'water_edge', 'col_stone', 'col_water'])
            room['materials'] = {'floor': 'lambert104_v', 'wall': 'lambert5_v', 'water_shade': 'lambert104_v', 'water_edge': 'lambert104_v'}
            with open(path, 'w') as f:
                json.dump(r, f)
            with self.assertRaises(sb.BuildError) as e:
                sb.build(game, path, os.path.join(d, 'out2'))
            self.assertIn('SC_00_v', str(e.exception))

    def test_parallel_rooms_and_room_cache(self):
        # three rooms of Ice Ring Isle's cave kit with texture overrides that rooms share: built in worker processes and
        # in this process the archives are the same bytes; a change of one room's recipe rebuilds only that room, and
        # the stage cache answers --cached-only
        game = os.environ['WWHD_TEST_GAME']
        w, h = 64, 64
        with tempfile.TemporaryDirectory() as d:
            pics = []
            for k in range(2):
                rows = b''.join(bytes([y % 5]) + bytes(v for x in range(w) for v in ((x * 3 + k * 40) & 255, (y * 7) & 255, (x ^ y) & 255, 255)) for y in range(h))
                pics.append(os.path.join(d, 'pic%d.png' % k))
                with open(pics[-1], 'wb') as f:
                    f.write(sb.png(w, h, rows))
            r = recipe(3)
            r['template'] = 'MiniHyo'
            for k, room in enumerate(r['rooms']):
                room['kit'] = {'stage': 'MiniHyo', 'room': 0}
                room['ground'] = os.path.join(d, 'room%d.glb' % k)
                pos, tris = box_room(-36, -10)
                write_glb(room['ground'], [('room', 0, pos, tris)], ['ice'])
                room['materials'] = {'ice': 'Y_keyitem_boots_dragon3_lambert108_v'}
                room['textures'] = {'Txy_koori8': pics[k % 2]}
                room['spawns'][0]['position'] = [-3400, 0, 0]
                room['exits'][0]['min'], room['exits'][0]['max'] = [-1300, -10, -500], [-1000, 10, 500]
            path = os.path.join(d, 'recipe.json')
            with open(path, 'w') as f:
                json.dump(r, f)
            old = os.environ.get('WWHD_STAGE_JOBS')
            built = []
            original = sb.build_rooms

            def counting(kits, todo, doors, progress=None, folder=None):
                built.append(sorted(room['room'] for room in todo))
                return original(kits, todo, doors, progress, folder)
            sb.build_rooms = counting
            try:
                self.assertIsNone(sb.build(game, path, os.path.join(d, 'none'), cached_only=True))  # nothing cached yet
                os.environ['WWHD_STAGE_JOBS'] = '3'
                progress = os.path.join(d, 'progress.json')
                many = sb.build(game, path, os.path.join(d, 'many'), progress)
                with open(progress) as f:
                    self.assertEqual(json.load(f), {'name': 'Zabc123', 'rooms': 3, 'done': 3, 'building': 3})
                os.environ['WWHD_STAGE_JOBS'] = '1'
                one = sb.build(game, path, os.path.join(d, 'one'))
                self.assertEqual(many['files'], one['files'])
                self.assertEqual(many['rooms'], one['rooms'])
                for name in many['files']:
                    with open(os.path.join(d, 'many', name), 'rb') as a, open(os.path.join(d, 'one', name), 'rb') as b:
                        self.assertEqual(a.read(), b.read(), name)
                self.assertTrue(sb.build(game, path, os.path.join(d, 'many'), cached_only=True)['cached'])
                # one room changed: only it builds again, the others come from the room cache
                os.environ['WWHD_STAGE_JOBS'] = '3'
                r['rooms'][1]['spawns'][0]['angle'] = 45
                with open(path, 'w') as f:
                    json.dump(r, f)
                built.clear()
                again = sb.build(game, path, os.path.join(d, 'many'))
                self.assertEqual(built, [[1]])
                self.assertFalse(again['cached'])
                for k in (0, 2):
                    self.assertEqual(again['files']['Zabc123_Room%d.szs' % k], many['files']['Zabc123_Room%d.szs' % k])
                self.assertNotEqual(again['files']['Zabc123_Room1.szs'], many['files']['Zabc123_Room1.szs'])
                fresh = sb.build(game, path, os.path.join(d, 'fresh'))  # the same as a build from nothing
                self.assertEqual(again['files'], fresh['files'])
                self.assertEqual(again['rooms'], fresh['rooms'])
                # a room archive changed on disk is not trusted: that room builds again
                with open(os.path.join(d, 'many', 'Zabc123_Room2.szs'), 'ab') as f:
                    f.write(b'x')
                os.remove(os.path.join(d, 'many', 'stage.json'))
                built.clear()
                self.assertEqual(sb.build(game, path, os.path.join(d, 'many'))['files'], fresh['files'])
                self.assertEqual(built, [[2]])
                # an updated package keeps its file names: a picture and a room's ground with the same paths and new
                # content build their rooms again, never the old archives from the cache
                rows = b''.join(bytes([0]) + bytes(v for x in range(w) for v in (x & 255, 200, y & 255, 255)) for y in range(h))
                with open(pics[0], 'wb') as f:
                    f.write(sb.png(w, h, rows))
                built.clear()
                pictured = sb.build(game, path, os.path.join(d, 'many'))
                self.assertFalse(pictured['cached'])
                self.assertEqual(built, [[0, 2]])
                for k in (0, 2):
                    self.assertNotEqual(pictured['files']['Zabc123_Room%d.szs' % k], fresh['files']['Zabc123_Room%d.szs' % k])
                pos, tris = box_room(-40, -10)
                write_glb(r['rooms'][1]['ground'], [('room', 0, pos, tris)], ['ice'])
                built.clear()
                grounded = sb.build(game, path, os.path.join(d, 'many'))
                self.assertEqual(built, [[1]])
                self.assertNotEqual(grounded['files']['Zabc123_Room1.szs'], pictured['files']['Zabc123_Room1.szs'])
                self.assertEqual(grounded['files'], sb.build(game, path, os.path.join(d, 'fresh2'))['files'])
            finally:
                sb.build_rooms = original
                if old is None:
                    os.environ.pop('WWHD_STAGE_JOBS', None)
                else:
                    os.environ['WWHD_STAGE_JOBS'] = old

    def test_packed_textures(self):
        # a room with two pictures: the port is asked for the packed ones once, then the room's copy holds them as they
        # were made; the picture that isn't packed, and a room without the setting, are the same bytes as ever
        game = os.environ['WWHD_TEST_GAME']
        with tempfile.TemporaryDirectory() as d:
            pics = []
            for k in range(2):
                pics.append(os.path.join(d, 'pic%d.png' % k))
                with open(pics[-1], 'wb') as f:
                    f.write(sb.png(128, 64, b''.join(b'\0' + bytes(v for x in range(128) for v in (x, y, k * 99, 255)) for y in range(64))))
            r = recipe(1)
            r['template'] = 'MiniHyo'
            room = r['rooms'][0]
            room['kit'] = {'stage': 'MiniHyo', 'room': 0}
            room['ground'] = os.path.join(d, 'room.glb')
            pos, tris = box_room(-36, -10)
            write_glb(room['ground'], [('room', 0, pos, tris)], ['ice'])
            kit = 'Y_keyitem_boots_dragon3_lambert108_v'
            room['materials'] = {'ice': 'mine'}
            room['extra_materials'] = {'mine': {'from': kit, 'textures': {'Txy_koori8': pics[0]}}}
            room['textures'] = {'Txy_koori8': pics[1]}
            room['spawns'][0]['position'] = [-3400, 0, 0]
            room['exits'][0]['min'], room['exits'][0]['max'] = [-1300, -10, -500], [-1000, 10, 500]
            path, out = os.path.join(d, 'recipe.json'), os.path.join(d, 'out')

            def build():
                with open(path, 'w') as f:
                    json.dump(r, f)
                return sb.build(game, path, out)

            def textures(number=0):
                src = base.Bfres(archive(os.path.join(out, 'Zabc123_Room%d.szs' % number))['Room%d.bfres' % number])
                return src, dict(src.dict(src.rel(0x24)))
            plain = build()
            self.assertNotIn('pictures', plain['rooms'][0])
            self.assertNotIn('loaded_unpacked_bytes', plain['rooms'][0])
            room['packed_textures'] = {'version': 1, 'pictures': True}
            asked = build()
            self.assertEqual((asked['ok'], [(p['picture'], p['srgb']) for p in asked['pack']]), (False, [(p['picture'], True) for p in asked['pack']]))
            self.assertIn(pics[0], [p['picture'] for p in asked['pack']])
            folder = os.path.join(out, '.pictures')
            os.makedirs(folder)
            for p in asked['pack']:
                with open(os.path.join(folder, p['file']), 'wb') as f:
                    f.write(packed_file(128, 64, visible=1))
            built = build()
            self.assertTrue(built['ok'])
            src, t = textures()
            mine = [n for n in t if n.startswith('Txy_koori8_x')]
            self.assertEqual(len(mine), 1)
            surf = t[mine[0]] + 4
            want = sb.Packed(packed_file(128, 64))
            self.assertEqual([src.u32(surf + o) for o in (4, 8, 0x10, 0x14, 0x20, 0x28, 0x30, 0x34, 0x38, 0x3C)],
                             [128, 64, 8, 0x431, len(want.image), len(want.mips), 4, 0x10000, 0x1000, 32])
            self.assertEqual([src.u32(surf + 0x40 + 4 * k) for k in range(13)], list(want.mip_offsets))
            at = src.rel(t[mine[0]] + 0xB0)
            self.assertEqual((at % 0x2000, bytes(src.b[at:at + len(want.image)])), (0, want.image))
            at = src.rel(t[mine[0]] + 0xB4)
            self.assertEqual(bytes(src.b[at:at + len(want.mips)]), want.mips)
            facts = built['rooms'][0]['pictures']
            self.assertEqual([(p['file'], p['format'], p['bytes'], p['unpacked_bytes']) for p in facts if p['name'] == mine[0]],
                             [('pic0.png', 'BC1 sRGB', len(want.image) + len(want.mips), sb.unpacked_bytes(128, 64))])
            self.assertEqual(built['rooms'][0]['loaded_unpacked_bytes'] - built['rooms'][0]['loaded_bytes'], sum(p['unpacked_bytes'] - p['bytes'] for p in facts))
            self.assertTrue(any('pic0.png loses visibly' in n for n in built['notes']))
            self.assertEqual(sorted(os.listdir(folder)), sorted(p['file'] for p in asked['pack']))
            # only the other picture packed: this one is stored as it is, its packed copy goes
            room['packed_textures'] = {'version': 1, 'pictures': [pics[1]]}
            self.assertTrue(build()['ok'])
            src, t = textures()
            self.assertEqual(src.u32(t[mine[0]] + 4 + 0x14), 0x41A)
            self.assertNotIn(sb.packed_name(open(pics[0], 'rb').read(), True), os.listdir(folder))
            # without the setting: the first build's bytes
            del room['packed_textures']
            self.assertEqual(build()['files'], plain['files'])
            self.assertEqual(os.listdir(folder), [])

    def test_grey_texture_override(self):
        # Fairy01 room 0 as the kit: its BC5 snow (R_13_snow02, sampled by lambert1_v) given a picture, and its water layer's SC_01,
        # a material without any texture, drawn too. The picture is stored as plain numbers (RGBA8, not sRGB) with the channel
        # selection red, green, blue, alpha; its packed form is BC3 without sRGB; the kit's other textures are copied as they are
        game = os.environ['WWHD_TEST_GAME']
        w, h = 64, 64
        rows = b''.join(b'\0' + bytes(v for x in range(w) for v in (255, 255, 255, (x * 4) & 255)) for y in range(h))
        with tempfile.TemporaryDirectory() as d:
            pic = os.path.join(d, 'mist.png')
            with open(pic, 'wb') as f:
                f.write(sb.png(w, h, rows))
            r = recipe(1)
            r['template'] = 'MiniHyo'
            room = r['rooms'][0]
            room['kit'] = {'stage': 'Fairy01', 'room': 0}
            room['ground'] = os.path.join(d, 'room.glb')
            pos, tris = box_room(-36, -10)
            sea = [(-30, 0.5, -3), (-30, 0.5, 3), (-20, 0.5, 3), (-20, 0.5, -3)]
            write_glb(room['ground'], [('room', 0, pos, tris), ('sea', 1, sea, [(0, 1, 2), (0, 2, 3)])], ['snow', 'sea'])
            room['materials'] = {'snow': 'lambert1_v', 'sea': 'SC_01'}
            room['textures'] = {'R_13_snow02': pic}
            room['spawns'][0]['position'] = [-3400, 0, 0]
            room['exits'][0]['min'], room['exits'][0]['max'] = [-1300, -10, -500], [-1000, 10, 500]
            path, out = os.path.join(d, 'recipe.json'), os.path.join(d, 'out')

            def build():
                with open(path, 'w') as f:
                    json.dump(r, f)
                return sb.build(game, path, out)

            def texture(name):
                src = base.Bfres(archive(os.path.join(out, 'Zabc123_Room0.szs'))['Room0.bfres'])
                t = dict(src.dict(src.rel(0x24)))[name]
                return src, t
            self.assertTrue(build()['ok'])
            src, t = texture('R_13_snow02')
            self.assertEqual((src.u32(t + 4 + 0x14), src.u32(t + 0x88), src.u32(t + 4 + 0x04)), (0x1A, sb.CHANNELS_AS_THEY_ARE, w))
            import kit_materials as km
            src2 = base.Bfres(archive(os.path.join(out, 'Zabc123_Room0.szs'))['Room0.bfres'])
            mats = km.kit_materials(src2)
            self.assertIn('SC_01', mats)
            self.assertEqual(km.texture_names(src2, mats, ['SC_01']), [])  # the material without textures, copied
            # packed: BC3 (its alpha varies), not sRGB, from a file for numbers
            r['rooms'][0]['packed_textures'] = {'version': 1, 'pictures': True}
            asked = build()
            self.assertEqual([(p['srgb'], p['file'].endswith('-data.wmpx')) for p in asked['pack']], [(False, True)])

    def test_kit_materials(self):
        # Outset's room: names, textures, triangle counts and the texture coordinates of its own models; its ground
        # texture is an atlas (u repeats, v stays inside 0..1); the default is the material most triangles use
        game = os.environ['WWHD_TEST_GAME']
        kit = sb.kit_room_materials(game, 'sea', 44)
        mats = {m['material']: m for m in kit['materials']}
        self.assertEqual(mats['A_jimen_a_v']['textures'], ['Txa_jimen_a'])
        lo, hi = mats['A_jimen_a_v']['uv_min'], mats['A_jimen_a_v']['uv_max']
        self.assertTrue(hi[0] - lo[0] > 1 and 0 <= lo[1] and hi[1] <= 1)
        self.assertEqual(kit['main'], max(kit['materials'], key=lambda m: m['triangles'])['material'])
        # the Tower of the Gods' outside room: its main material is the paving, not the alphabetically first backdrop
        self.assertEqual(sb.kit_room_materials(game, 'GTower', 0)['main'], 'lambert5_v')


def slow_yaz0_stored(data):
    """the builder's first Yaz0 writer (a flag byte before every eight literals), the reference for the fast one"""
    out = bytearray(b'Yaz0' + struct.pack('>I', len(data)) + b'\0' * 8)
    for i in range(0, len(data), 8):
        out.append(0xFF)
        out += data[i:i + 8]
    return bytes(out)


def slow_unfilter(raw, w, h, bpp):
    """PNG unfiltering byte by byte (the builder's first decoder), the reference for the fast one"""
    stride, out, prev = w * bpp, bytearray(), bytearray(w * bpp)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + prev[i]) & 255
            elif f == 3: line[i] = (line[i] + ((a + prev[i]) >> 1)) & 255
            elif f == 4:
                p = a + prev[i] - c
                pa, pb, pc = abs(p - a), abs(p - prev[i]), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else prev[i] if pb <= pc else c)) & 255
        out += line
        prev = line
    return bytes(out)


class Speed(unittest.TestCase):
    """the faster writers and readers give the bytes the first ones gave; the room cache's keys"""
    def test_yaz0_stored(self):
        import random
        rnd = random.Random(7)
        for n in list(range(0, 40)) + [4096, 4099, 100003]:
            data = bytes(rnd.randrange(256) for _ in range(n))
            self.assertEqual(base.yaz0_stored(data), slow_yaz0_stored(data))

    def test_unfilter_and_decode(self):
        import random
        import zlib
        rnd = random.Random(11)
        for bpp, ctype in ((3, 2), (4, 6)):
            for _ in range(12):
                w, h = rnd.randint(1, 37), rnd.randint(1, 23)
                raw = b''.join(bytes([rnd.randint(0, 4)]) + bytes(rnd.randrange(256) for _ in range(w * bpp)) for _ in range(h))
                self.assertEqual(bytes(base.unfilter_png(raw, w, h, bpp)), slow_unfilter(raw, w, h, bpp))

                def chunk(kind, body):
                    return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
                png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, ctype, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) +
                       chunk(b'IEND', b''))
                lines = slow_unfilter(raw, w, h, bpp)
                rgba = lines if bpp == 4 else b''.join(lines[i:i + 3] + b'\xff' for i in range(0, len(lines), 3))
                self.assertEqual(base.decode_png(png), (w, h, rgba))
        with self.assertRaises(ValueError):  # image data shorter than its rows
            base.decode_png(sb.png(64, 8, b'\0' * (64 * 4 + 1)))

    def test_room_keys(self):
        # a room's key changes with its own recipe entry, ground and pictures, the stage's doors and the kit;
        # never with another room's
        r = recipe(3, doors=True)
        code, kit = b'code', b'kit'

        def keys(r, grounds=(b'g0', b'g1', b'g2'), pictures=({}, {}, {}), kit=kit, code=code):
            return [sb.room_key(code, kit, room, r['doors'], r['name'], grounds[k], pictures[k], {}) for k, room in enumerate(r['rooms'])]
        base_keys = keys(r)
        self.assertEqual(len(set(base_keys)), 3)
        changed = json.loads(json.dumps(r))
        changed['rooms'][1]['spawns'][0]['angle'] = 180
        self.assertEqual([a == b for a, b in zip(base_keys, keys(changed))], [True, False, True])
        self.assertEqual([a == b for a, b in zip(base_keys, keys(r, grounds=(b'g0', b'g1', b'other')))], [True, True, False])
        self.assertEqual([a == b for a, b in zip(base_keys, keys(r, pictures=({'Tx': b'png'}, {}, {})))], [False, True, True])
        changed = json.loads(json.dumps(r))
        changed['doors'][0]['angle'] = 90  # a door changes the rooms' collision (door walls)
        self.assertFalse(any(a == b for a, b in zip(base_keys, keys(changed))))
        self.assertFalse(any(a == b for a, b in zip(base_keys, keys(r, kit=b'other kit'))))
        self.assertFalse(any(a == b for a, b in zip(base_keys, keys(r, code=b'other builder'))))
        changed = json.loads(json.dumps(r))
        changed['events'] = [gate_spec()]  # the stage's own parts (events, lights) are no room's input
        self.assertEqual(base_keys, keys(changed))

    def test_jobs_and_progress(self):
        old = os.environ.get('WWHD_STAGE_JOBS')
        try:
            os.environ['WWHD_STAGE_JOBS'] = '1'
            self.assertEqual(sb.build_jobs(14), 1)
            os.environ['WWHD_STAGE_JOBS'] = '3'
            self.assertEqual((sb.build_jobs(14), sb.build_jobs(2), sb.build_jobs(0)), (3, 2, 1))
            del os.environ['WWHD_STAGE_JOBS']
            self.assertEqual(sb.build_jobs(14), min(8, os.cpu_count() or 1))
        finally:
            if old is None:
                os.environ.pop('WWHD_STAGE_JOBS', None)
            else:
                os.environ['WWHD_STAGE_JOBS'] = old
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'progress.json')
            sb.write_progress(path, {'name': 'Zabc123', 'rooms': 3, 'done': 1, 'building': 2})
            with open(path) as f:
                self.assertEqual(json.load(f)['done'], 1)
            sb.write_progress(None, {})  # no file asked: nothing
            sb.write_progress(os.path.join(d, 'missing', 'progress.json'), {})  # a folder that isn't there: no error


if __name__ == '__main__':
    unittest.main()
