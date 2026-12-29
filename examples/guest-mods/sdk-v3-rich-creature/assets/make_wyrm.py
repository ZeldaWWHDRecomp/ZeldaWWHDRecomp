#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Original moor wyrm: a long skinned creature with many clips, and the plain hall it lives in.

The body is one chain of spine bones from the neck (`spine00`, the root, at the model's origin) to the tail, `STEP` metres
apart along -Z; `head` sits in front of the neck and carries the jaw, two eyelids and the brow gem. Every bind rotation is
identity (+Z ahead, +Y up). Units are metres. The clips are made from a direction for every spine bone (`Pose`), which the
script turns into local rotations, so the body always lies on the floor however the neck is raised.

Nothing is taken from a game. Pure Python; run it to write wyrm.glb and hall.glb next to it.
"""
import json
import math
import pathlib
import struct
import zlib

SPINE = 22          # spine bones
STEP = .5           # metres between them
GROUND = .42        # the resting body's axis above the floor
SIDES = 12          # corners of the body's cross-section
TEXTURE = 1024      # side of the hide pictures, and width of the crest's
HEAD, JAW, LID_L, LID_R = SPINE, SPINE + 1, SPINE + 2, SPINE + 3

JOINTS = [('spine%02d' % i, i - 1, (0., 0., -STEP * i)) for i in range(SPINE)]
JOINTS += [('head', 0, (0., .05, .55)), ('jaw', HEAD, (0., -.12, .75)), ('lid_l', HEAD, (.27, .2, 1.05)), ('lid_r', HEAD, (-.27, .2, 1.05))]


# ---- small maths ---------------------------------------------------------------------------------------------

def qmul(a, b):
    ax, ay, az, aw = a; bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def axis(k, degrees):
    q = [0., 0., 0., math.cos(math.radians(degrees) / 2)]
    q[k] = math.sin(math.radians(degrees) / 2)
    return tuple(q)


def turn(pitch, yaw, roll=0.):
    """yaw about Y, then pitch about X (negative: nose up), then roll about Z"""
    return qmul(qmul(axis(1, yaw), axis(0, pitch)), axis(2, roll))


def smooth(t):
    t = min(1., max(0., t))
    return t * t * (3 - 2 * t)


def key(points, t):
    """a value from [(time, value)], eased between the points"""
    if t <= points[0][0]:
        return points[0][1]
    for (t0, v0), (t1, v1) in zip(points, points[1:]):
        if t <= t1:
            return v0 + (v1 - v0) * smooth((t - t0) / (t1 - t0))
    return points[-1][1]


# ---- pictures --------------------------------------------------------------------------------------------------

def png(size, pixel):
    """RGBA where something is clear, else RGB; colours in steps of 4 and rows stored as differences, to keep the files small"""
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body) & 0xffffffff)
    w, h = size
    rows = [[min(255, max(0, int(v / 4) * 4)) if k < 3 else int(v) for x in range(w) for k, v in enumerate(pixel((x + .5) / w, (y + .5) / h))] for y in range(h)]
    wide = any(v < 255 for row in rows for v in row[3::4])
    if not wide:
        rows = [[v for k, v in enumerate(row) if k % 4 != 3] for row in rows]
    data, before = bytearray(), [0] * (w * (4 if wide else 3))
    for row in rows:
        data += b'\2' + bytes((v - u) & 255 for v, u in zip(row, before))  # filter 2: the difference to the row above
        before = row
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6 if wide else 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(bytes(data), 9)) + chunk(b'IEND', b''))


def mix(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def noise(x, y):
    n = math.sin(x * 127.1 + y * 311.7) * 43758.5453
    return n - math.floor(n)


def hide(u, v):
    """scales in rows: u round the body (0 and 1 the belly, .5 the back), v along it"""
    back = smooth((.5 - abs(u - .5)) / .5 * 1.6 - .3)
    columns, rows = 24, 32
    row = math.floor(v * rows)
    cu = u * columns + (.5 if row % 2 else 0)
    fu, fv = cu - math.floor(cu) - .5, v * rows - row
    edge = math.hypot(fu * 1.9, (fv - .35) * 1.25)
    tone = .82 + .3 * noise(math.floor(cu) % columns, row)
    colour = mix((196, 182, 140), mix((58, 104, 96), (34, 62, 78), noise(row, 3) * .6), back)
    if back > .75 and abs(fu) < .25 and row % 4 == 0:
        colour = mix(colour, (226, 164, 60), .7)
    shade = tone * (1.12 - .55 * smooth((edge - .35) / .5))
    return tuple(c * shade for c in colour) + (255,)


def scarred(u, v):
    """the hide after a fight: three long open cuts across the back"""
    r, g, b, a = hide(u, v)
    for centre, lean, width in ((.22, .5, .012), (.5, -.35, .016), (.74, .6, .01)):
        d = abs(v - centre - (u - .5) * lean * .3 - .006 * math.sin(u * 90)) / width
        if d < 1.8 and .28 < u < .72:
            r, g, b = mix((150, 24, 30), (24, 8, 12), 1 - d) if d < 1 else mix((r, g, b), (52, 26, 30), 1 - (d - 1) / .8)
    return (r, g, b, a)


def crest(u, v):
    """a torn fin with rays; transparent outside"""
    ray = abs(math.sin(u * math.pi * 5))
    top = .12 + .3 * abs(u - .5) + .1 * ray
    if v < top:
        return (0, 0, 0, 0)
    colour = mix((232, 138, 52), (120, 40, 44), v)
    return tuple(c * (.75 + .35 * ray) for c in colour) + (255,)


def eye(u, v):
    r = math.hypot(u - .5, v - .5)
    if abs(u - .5) < .07 and r < .34:
        return (14, 12, 20, 255)
    return (mix((250, 214, 70), (214, 92, 24), r * 2.6) if r < .38 else (44, 30, 34)) + ((255,))


def gem(u, v):
    return mix((120, 226, 255), (36, 96, 206), abs(u - .5) + abs(v - .5)) + (255,)


# ---- shapes -------------------------------------------------------------------------------------------------------

class Mesh:
    def __init__(self):
        self.pos, self.nrm, self.uv, self.joints, self.weights, self.indices = [], [], [], [], [], []

    def vertex(self, p, n, t, influence):
        length = math.sqrt(sum(v * v for v in n)) or 1.
        (a, b), w = influence
        self.pos.append(p); self.nrm.append(tuple(v / length for v in n)); self.uv.append(t)
        self.joints.append((a, b, 0, 0)); self.weights.append((w, 1. - w, 0., 0.))
        return len(self.pos) - 1

    def grid(self, rows, flip=False):
        """rows of equally many vertex indices"""
        for r0, r1 in zip(rows, rows[1:]):
            for a, b, c, d in zip(r0, r0[1:], r1[1:], r1):
                self.indices += [a, c, b, a, d, c] if flip else [a, b, c, a, c, d]


def only(joint):
    return (joint, joint), 1.


def spine_at(z):
    """the two spine bones a point at z follows"""
    at = min(SPINE - 1., max(0., -z / STEP - .5))
    k = min(SPINE - 2, int(at))
    return (k, k + 1), 1. - smooth(at - k)


def radius(z):
    """the body's half width: a neck, the thick part behind it, a long taper"""
    s = -z / (STEP * (SPINE - 1))
    return .05 + .36 * (1 - smooth((s - .15) / .95)) * (.72 + .28 * smooth(s / .12)) if s < 1 else .04


def body(mesh):
    rows = []
    count = 2 * (SPINE - 1) + 3
    for i in range(count):
        z = .5 - i * STEP / 2
        r, slope = radius(min(z, 0)), (radius(min(z - .05, 0)) - radius(min(z + .05, 0))) / .1
        row = []
        for s in range(SIDES + 1):
            a = 2 * math.pi * s / SIDES
            x, y = -math.sin(a), -math.cos(a)
            row.append(mesh.vertex((x * r, y * r * .92, z), (x, y, slope), (s / SIDES, i / 8), spine_at(z) if z < -.25 else only(0)))
        rows.append(row)
    mesh.grid(rows)


def shell(mesh, joint, profile, lower):
    """half of the head, from the neck to the snout: profile is (z, half width, height)"""
    rows = []
    for i, (z, w, h) in enumerate(profile):
        row = []
        for s in range(SIDES // 2 + 1):
            a = math.pi * s / (SIDES // 2)
            x, y = math.cos(a) * w, math.sin(a) * h * (-1 if lower else 1)
            row.append(mesh.vertex((x, y - .02 * lower, z), (math.cos(a), math.sin(a) * (-1 if lower else 1), .35 if i > 2 else 0.),
                                   (.5 + (s / (SIDES // 2) - .5) * .7, i / 8), only(joint)))
        rows.append(row)
    mesh.grid(rows, flip=lower)
    # the mouth's inside: a flat lid over the half
    flat = []
    for z, w, _ in profile:
        flat.append([mesh.vertex((x, -.02 * lower, z), (0, 1 if lower else -1, 0), (.02 + .04 * (x > 0), .3), only(joint)) for x in (w, -w)])
    mesh.grid(flat, flip=not lower)


def ball(mesh, centre, r, joint, half=None):
    """a small ball (half: only its upper half, an eyelid)"""
    cx, cy, cz = centre
    rows = []
    for i in range(5 if half else 7):
        p = math.pi * i / (8 if half else 6)
        row = []
        for s in range(9):
            a = 2 * math.pi * s / 8
            n = (math.sin(p) * math.cos(a), math.cos(p), math.sin(p) * math.sin(a))
            row.append(mesh.vertex((cx + n[0] * r, cy + n[1] * r, cz + n[2] * r), n, (s / 8, i / 6) if half else (.5 + n[2] * .5, .5 - n[1] * .5), only(joint)))
        rows.append(row)
    mesh.grid(rows, flip=True)


def geometry():
    skin, fin, eyes, stone = Mesh(), Mesh(), Mesh(), Mesh()
    body(skin)
    top = [(.35, .3, .3), (.6, .42, .36), (.9, .44, .34), (1.2, .36, .25), (1.5, .28, .17), (1.72, .16, .07)]
    shell(skin, HEAD, top, False)
    shell(skin, JAW, [(.45, .28, .24), (.7, .36, .24), (.95, .36, .2), (1.2, .3, .16), (1.45, .23, .11), (1.64, .13, .04)], True)
    for side, lid in ((1, LID_L), (-1, LID_R)):
        ball(eyes, (side * .3, .2, 1.05), .13, HEAD)
        ball(skin, (side * .3, .2, 1.05), .145, lid, half=True)
    # the brow gem: an octahedron
    for q in range(4):
        a0, a1 = math.pi / 2 * q, math.pi / 2 * (q + 1)
        ring = [(.09 * math.cos(a), .36, .95 + .16 * math.sin(a)) for a in (a0, a1)]
        for tip, up in (((0, .5, .95), 1), ((0, .26, .95), -1)):
            n = (math.cos((a0 + a1) / 2), up * .8, math.sin((a0 + a1) / 2))
            at = [stone.vertex(p, n, t, only(HEAD)) for p, t in ((ring[0], (0, 1)), (ring[1], (1, 1)), (tip, (.5, 0)))]
            stone.indices += at if up < 0 else [at[0], at[2], at[1]]
    # the crest: cards standing on the back, one per spine bone
    for k in range(1, SPINE - 2):
        z, r = -STEP * k, radius(-STEP * k) * .88
        h = .16 + .34 * math.sin(math.pi * min(1, (k + 1) / (SPINE * .55))) if k < SPINE * .5 else .16
        corners = [((0, r, z + .24), (0, 1)), ((0, r, z - .24), (1, 1)), ((0, r + h, z - .3), (1, 0)), ((0, r + h, z + .18), (0, 0))]
        at = [fin.vertex(p, (1, 0, 0), t, only(k)) for p, t in corners]
        fin.indices += [at[0], at[1], at[2], at[0], at[2], at[3]]
    return [('hide', skin), ('crest', fin), ('eye', eyes), ('gem', stone)]


MATERIALS = {'hide': ((TEXTURE, TEXTURE), hide, {}), 'crest': ((TEXTURE, TEXTURE // 2), crest, {'alphaMode': 'MASK', 'alphaCutoff': .5, 'doubleSided': True}),
             'eye': ((64, 64), eye, {}), 'gem': ((64, 64), gem, {})}


# ---- clips ----------------------------------------------------------------------------------------------------------

class Pose:
    """One moment: how high the neck is raised (degrees), a bend to the side (degrees per metre, with a wave running down the
    body), and the head's own turn, mouth and eyelids. 0 everywhere is the body straight on the floor."""
    def __init__(self, rise=0., lean=0., sway=0., phase=0., curl=0., head=(0., 0., 0.), mouth=0., lids=0., arch=0.):
        self.rise, self.lean, self.sway, self.phase, self.curl, self.head, self.mouth, self.lids, self.arch = rise, lean, sway, phase, curl, head, mouth, lids, arch

    def joints(self):
        """(local rotation per joint, the root's place)"""
        directions, height = [], GROUND
        for k in range(SPINE):
            s = k * STEP
            pitch = -self.rise * (1 - smooth(s / 3.2)) + self.arch * math.sin(s * 1.5) * smooth(s) * (1 - smooth(s / 9))
            yaw = self.lean * smooth(1 - s / 4) + self.curl * s + self.sway * math.sin(s * 1.1 - self.phase) * smooth(s / 2 + .15)
            directions.append((pitch, yaw))
            height += STEP * math.sin(math.radians(-pitch)) if k < 8 else 0
        world = [turn(p, y) for p, y in directions]
        local = [world[0]]
        for a, b in zip(world, world[1:]):
            local.append(qmul((-a[0], -a[1], -a[2], a[3]), b))
        pitch, yaw, roll = self.head
        neck = world[0]
        aim = turn(pitch, directions[0][1] * .4 + yaw, roll)  # the head keeps level whatever the neck does
        local.append(qmul((-neck[0], -neck[1], -neck[2], neck[3]), aim))
        local += [axis(0, self.mouth), axis(0, 100 * self.lids), axis(0, 100 * self.lids)]
        return local, (0., height, 0.)


TAU = 2 * math.pi
CLIPS = {
    # name: (seconds, pose at t of 0..1); the first and last pose of a looping clip are the same
    'rest': (3.0, lambda t: Pose(rise=14 + 4 * math.sin(TAU * t), sway=10, phase=0, head=(4 * math.sin(TAU * t), 0, 0), lids=key([(.44, 0), (.47, 1), (.5, 0)], t))),
    'doze': (4.0, lambda t: Pose(rise=2, curl=24, sway=6, head=(8 + 2 * math.sin(TAU * t), 10, 4), lids=1)),
    'look': (4.0, lambda t: Pose(rise=30, sway=10, head=(0, key([(0, 0), (.15, 50), (.4, 50), (.6, -50), (.85, -50), (1, 0)], t), 0))),
    'crawl': (1.6, lambda t: Pose(rise=10, sway=26, phase=TAU * t, head=(2, 8 * math.sin(TAU * t + 1), 0))),
    'rear': (1.2, lambda t: Pose(rise=key([(0, 14), (1, 78)], t), sway=10, head=(key([(0, 0), (.5, 14), (1, -4)], t), 0, 0))),
    'hold': (2.4, lambda t: Pose(rise=78 + 3 * math.sin(TAU * t), lean=8 * math.sin(TAU * t), sway=10, head=(-4, -6 * math.sin(TAU * t), 0))),
    'roar': (2.0, lambda t: Pose(rise=key([(0, 78), (.25, 84), (1, 78)], t), sway=10, head=(key([(0, -4), (.22, 10), (.35, -34), (.8, -30), (1, -4)], t), 0, 6 * math.sin(t * 40) * key([(.3, 0), (.4, 1), (.75, 1), (.9, 0)], t)),
                                  mouth=key([(0, 0), (.25, 6), (.36, 46), (.8, 40), (1, 0)], t), lids=key([(.2, 0), (.35, .5), (.8, .5), (1, 0)], t))),
    'strike': (1.2, lambda t: Pose(rise=key([(0, 78), (.42, 92), (.56, 12), (.75, 12), (1, 78)], t), sway=10, head=(key([(0, -4), (.42, -16), (.56, 16), (1, -4)], t), 0, 0), mouth=key([(0, 0), (.4, 44), (.55, 44), (.6, 4), (1, 0)], t))),
    'stuck': (1.5, lambda t: Pose(rise=12, sway=10 + 4 * math.sin(TAU * 2 * t), head=(16, 12 * math.sin(TAU * 2 * t), 10 * math.sin(TAU * t)), mouth=8, lids=.4)),
    'hurt': (.8, lambda t: Pose(rise=key([(0, 30), (.2, 66), (1, 30)], t), lean=key([(0, 0), (.2, 34), (.5, -20), (1, 0)], t), sway=10, arch=key([(0, 0), (.25, 22), (1, 0)], t), head=(key([(0, 0), (.2, -30), (1, 0)], t), key([(0, 0), (.2, -30), (1, 0)], t), 0), mouth=key([(0, 0), (.15, 38), (1, 0)], t), lids=key([(0, 1), (.4, 1), (.8, 0)], t))),
    'shake': (1.2, lambda t: Pose(rise=34, sway=10 + 16 * math.sin(math.pi * t), phase=TAU * 2 * t, arch=10 * math.sin(math.pi * t), head=(0, 26 * math.sin(TAU * 3 * t) * math.sin(math.pi * t), 18 * math.sin(TAU * 3 * t) * math.sin(math.pi * t)), lids=math.sin(math.pi * t))),
    'coil': (2.0, lambda t: Pose(rise=key([(0, 14), (1, 2)], t), curl=key([(0, 0), (1, 24)], t), sway=key([(0, 10), (1, 6)], t), head=(key([(0, 0), (1, 8)], t), key([(0, 0), (1, 10)], t), key([(0, 0), (1, 4)], t)), lids=key([(0, 0), (.8, 1)], t))),
}


# ---- the files ---------------------------------------------------------------------------------------------------------

def rounded(values):
    return [round(float(v), 6) + 0. for v in values]


class Glb:
    def __init__(self):
        self.binary, self.views, self.accessors = bytearray(), [], []

    def view(self, body):
        self.binary.extend(b'\0' * (-len(self.binary) % 4))
        self.views.append({'buffer': 0, 'byteOffset': len(self.binary), 'byteLength': len(body)})
        self.binary.extend(body)
        return len(self.views) - 1

    def accessor(self, rows, kind, component=5126):
        flat = [v for row in rows for v in row] if isinstance(rows[0], (list, tuple)) else list(rows)
        flat = rounded(flat) if component == 5126 else flat
        entry = {'bufferView': self.view(struct.pack('<%d%s' % (len(flat), {5126: 'f', 5125: 'I', 5123: 'H', 5121: 'B'}[component]), *flat)),
                 'componentType': component, 'count': len(rows), 'type': kind}
        if kind == 'VEC3':
            entry['min'], entry['max'] = ([f(r[k] for r in rows) for k in range(3)] for f in (min, max))
            entry['min'], entry['max'] = rounded(entry['min']), rounded(entry['max'])
        self.accessors.append(entry)
        return len(self.accessors) - 1

    def pack(self, doc):
        doc.update(asset={'version': '2.0', 'generator': 'make_wyrm.py'}, buffers=[{'byteLength': len(self.binary)}], bufferViews=self.views, accessors=self.accessors)
        text = json.dumps(doc, separators=(',', ':'), sort_keys=True).encode()
        text += b' ' * (-len(text) % 4)
        data = bytes(self.binary) + b'\0' * (-len(self.binary) % 4)
        return (b'glTF' + struct.pack('<II', 2, 28 + len(text) + len(data)) + struct.pack('<I4s', len(text), b'JSON') + text +
                struct.pack('<I4s', len(data), b'BIN\0') + data)


def make():
    out = Glb()
    parts = geometry()
    primitives = []
    for index, (_, mesh) in enumerate(parts):
        primitives.append({'attributes': {'POSITION': out.accessor(mesh.pos, 'VEC3'), 'NORMAL': out.accessor(mesh.nrm, 'VEC3'), 'TEXCOORD_0': out.accessor(mesh.uv, 'VEC2'),
                                          'JOINTS_0': out.accessor(mesh.joints, 'VEC4', 5121), 'WEIGHTS_0': out.accessor(mesh.weights, 'VEC4')},
                           'indices': out.accessor(mesh.indices, 'SCALAR', 5123), 'material': index})
    binds = out.accessor([[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -z, 1] for _, _, (x, y, z) in JOINTS], 'MAT4')
    animations = []
    for name, (seconds, pose) in CLIPS.items():
        keys = round(seconds * 15)
        poses = [pose(i / keys).joints() for i in range(keys + 1)]
        times = out.accessor([seconds * i / keys for i in range(keys + 1)], 'SCALAR')
        samplers = [{'input': times, 'output': out.accessor([p[1] for p in poses], 'VEC3'), 'interpolation': 'LINEAR'}]
        channels = [{'sampler': 0, 'target': {'node': 1, 'path': 'translation'}}]
        for joint in range(len(JOINTS)):
            samplers.append({'input': times, 'output': out.accessor([p[0][joint] for p in poses], 'VEC4'), 'interpolation': 'LINEAR'})
            channels.append({'sampler': len(samplers) - 1, 'target': {'node': joint + 1, 'path': 'rotation'}})
        animations.append({'name': name, 'samplers': samplers, 'channels': channels})
    nodes = [{'name': 'wyrm', 'mesh': 0, 'skin': 0}]
    for name, parent, (x, y, z) in JOINTS:
        px, py, pz = JOINTS[parent][2] if parent >= 0 else (0., 0., 0.)
        nodes.append({'name': name, 'translation': rounded((x - px, y - py, z - pz))})
    for i, (_, parent, _) in enumerate(JOINTS):
        if parent >= 0:
            nodes[parent + 1].setdefault('children', []).append(i + 1)
    images, materials = [], []
    for name, _ in parts:
        size, pixel, extra = MATERIALS[name]
        images.append({'bufferView': out.view(png(size, pixel)), 'mimeType': 'image/png', 'name': name})
        materials.append(dict({'name': name, 'pbrMetallicRoughness': {'baseColorTexture': {'index': len(images) - 1}, 'metallicFactor': 0}}, **extra))
    return out.pack({'scene': 0, 'scenes': [{'nodes': [0, 1]}], 'nodes': nodes, 'meshes': [{'primitives': primitives}], 'materials': materials, 'images': images,
                     'textures': [{'source': i} for i in range(len(images))],
                     'skins': [{'joints': list(range(1, len(JOINTS) + 1)), 'inverseBindMatrices': binds, 'skeleton': 1}], 'animations': animations})


HALL = 16.  # half of the hall's side


def hall():
    """the hall: a square floor, four walls and a ceiling; its materials take the kit's by name, `hall_col` is its collision"""
    out = Glb()
    r, top = HALL, 9.
    faces = {'floor': [((-r, 0, r), (r, 0, r), (r, 0, -r), (-r, 0, -r))], 'ceiling': [((-r, top, -r), (r, top, -r), (r, top, r), (-r, top, r))],
             'wall': [((-r, 0, -r), (r, 0, -r), (r, top, -r), (-r, top, -r)), ((r, 0, r), (-r, 0, r), (-r, top, r), (r, top, r)),
                      ((-r, 0, r), (-r, 0, -r), (-r, top, -r), (-r, top, r)), ((r, 0, -r), (r, 0, r), (r, top, r), (r, top, -r))]}
    names, meshes = [], []
    for mesh, kinds in (('hall', ('floor', 'wall', 'ceiling')), ('hall_col', ('floor', 'wall'))):
        primitives = []
        for kind in kinds:
            pos, nrm, uv, idx = [], [], [], []
            for a, b, c, d in faces[kind]:
                u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, d)]
                n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                length = math.sqrt(sum(x * x for x in n))
                first = len(pos)
                width, height = math.dist(a, b) / 4, math.dist(a, d) / 4
                pos += [a, b, c, d]; nrm += [tuple(x / length for x in n)] * 4; uv += [(0, height), (width, height), (width, 0), (0, 0)]
                idx += [first, first + 1, first + 2, first, first + 2, first + 3]
            material = kind if mesh == 'hall' else {'floor': 'col_stone', 'wall': 'col_wall'}[kind]
            names.append(material)
            primitives.append({'attributes': {'POSITION': out.accessor(pos, 'VEC3'), 'NORMAL': out.accessor(nrm, 'VEC3'), 'TEXCOORD_0': out.accessor(uv, 'VEC2')},
                               'indices': out.accessor(idx, 'SCALAR', 5123), 'material': len(names) - 1})
        meshes.append({'name': mesh, 'primitives': primitives})
    return out.pack({'scene': 0, 'scenes': [{'nodes': [0, 1]}], 'nodes': [{'name': m['name'], 'mesh': i} for i, m in enumerate(meshes)], 'meshes': meshes,
                     'materials': [{'name': n} for n in names]})


if __name__ == '__main__':
    here = pathlib.Path(__file__).resolve().parent
    for name, data in (('wyrm.glb', make()), ('hall.glb', hall()), ('hide_scarred.png', png((TEXTURE // 2, TEXTURE // 2), scarred))):
        (here / name).write_bytes(data)
        print(name, len(data), 'bytes')
