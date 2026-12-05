# SPDX-License-Identifier: MPL-2.0
"""A game character's skeleton from the player's own game files, as a local glTF for authoring clips.

  python3 tools/story_mods/game_skeleton.py --game GAME --archive Ah [--model ah] [--pose ah_wait01] -o PRIVATE_ah.glb

Writes the model's joints (names, hierarchy, bind pose) as glTF nodes, in the units mod models use (metres: game
units / 100), and the first frame of each --pose clip as a one-key glTF animation of that name. No mesh, no textures.
The file is for authoring on this computer: its name must contain PRIVATE, and it is never written into a mod
package (a folder with a manifest.json). A demo model actor plays clips authored against it (docs/mod-sdk-v3.md,
"Own clips on a game model"); a package ships only those clips, never the skeleton.
"""
import argparse
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notebook_model as base  # noqa: E402
from game_piece_model import PACKS  # noqa: E402

UNITS = 0.01  # game units -> metres, as mod models are authored (skinned_actor_model.py scales by 100)


def f32(src, o):
    return struct.unpack_from('>f', src.b, o)[0]


class SkeletonError(Exception):
    pass


def require(ok, message):
    if not ok:
        raise SkeletonError(message)


def archive_files(game, archive):
    """name -> bytes of an object archive (Common/Object/<archive>.szs or a permanent pack member)."""
    common = os.path.join(game, 'content', 'Common')
    name = archive + '.szs'
    loose = os.path.join(common, 'Object', name)
    raw = None
    if os.path.isfile(loose):
        with open(loose, 'rb') as f:
            raw = f.read()
    else:
        for pack in PACKS:
            path = os.path.join(common, 'Pack', pack)
            if os.path.isfile(path):
                with open(path, 'rb') as f:
                    members = dict(base.shaderprep.sarc(f.read()))
                if name in members:
                    raw = members[name]
                    break
    require(raw is not None, 'the archive %s is not in your game files' % archive)
    return dict(base.shaderprep.sarc(base.shaderprep.yaz0(raw)))


def euler_quaternion(x, y, z):
    """The game's Euler XYZ (R = Rz * Ry * Rx, game_piece_model.bone_matrices) as a glTF quaternion (x, y, z, w)."""
    cx, sx, cy, sy, cz, sz = math.cos(x / 2), math.sin(x / 2), math.cos(y / 2), math.sin(y / 2), math.cos(z / 2), math.sin(z / 2)
    return [sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz]


def read_skeleton(src, model):
    """[{name, parent, scale, rotation (quaternion), translation (game units)}] of an FMDL's skeleton, parents first."""
    skeleton = src.rel(model + 0xC)
    euler = (src.u32(skeleton + 4) >> 12) & 7 == 1
    bones, at = [], src.rel(skeleton + 0x14)
    for i in range(src.u16(skeleton + 8)):
        b = at + 0x40 * i
        parent = src.u16(b + 6)
        rot = struct.unpack_from('>4f', src.b, b + 0x20)
        bones.append(dict(name=src.cstr(src.rel(b)), parent=-1 if parent == 0xFFFF else parent,
                          scale=list(struct.unpack_from('>3f', src.b, b + 0x14)),
                          rotation=euler_quaternion(*rot[:3]) if euler else list(rot),
                          translation=list(struct.unpack_from('>3f', src.b, b + 0x30))))
        require(bones[-1]['parent'] < i, 'the skeleton is not stored parents first')
    return bones


def first_frame(src, anim, bones):
    """A clip's first frame: bone name -> (rotation quaternion, translation) where the clip sets them."""
    euler = (src.u32(anim + 12) >> 12) & 1 == 1  # the clip's rotation mode: Euler XYZ or quaternions
    count = src.u16(anim + 0x14)
    array = src.rel(anim + 0x20)
    pose = {}
    for i in range(count):
        at = array + 0x18 * i
        flags = src.u32(at)
        name = src.cstr(src.rel(at + 4))
        # the base values (the transform at frame 0 where no curve sets it): scale, rotation, translation, as flagged
        values = {}
        p = src.rel(at + 0x14)
        if p:
            if flags & 0x8:
                values.update({0x04: f32(src, p), 0x08: f32(src, p + 4), 0x0C: f32(src, p + 8)}); p += 12
            if flags & 0x10:
                values.update({0x20: f32(src, p), 0x24: f32(src, p + 4), 0x28: f32(src, p + 8), 0x2C: f32(src, p + 12)}); p += 16
            if flags & 0x20:
                values.update({0x10: f32(src, p), 0x14: f32(src, p + 4), 0x18: f32(src, p + 8)})
        curves = src.rel(at + 0x10)
        for j in range(src.b[at + 10]):
            c = curves + 0x24 * j
            kind = src.u16(c)
            target = src.u32(c + 4)
            scale, offset = f32(src, c + 0x10), f32(src, c + 0x14)
            keys = src.rel(c + 0x20)
            width = (kind >> 2) & 3  # the key type: float, int16 or int8
            raw = f32(src, keys) if width == 0 else struct.unpack_from('>h' if width == 1 else '>b', src.b, keys)[0]
            values[target] = offset + scale * raw  # the first key's value (a cubic's first coefficient)
        rotation = None
        if 0x20 in values:
            rotation = euler_quaternion(values[0x20], values[0x24], values[0x28]) if euler else [values[k] for k in (0x20, 0x24, 0x28, 0x2C)]
        translation = [values[k] for k in (0x10, 0x14, 0x18)] if 0x10 in values else None
        pose[name] = (rotation, translation)
    return pose


def gltf(bones, poses):
    """The skeleton as glTF nodes (metres), each pose a one-key animation."""
    nodes = []
    for b in bones:
        nodes.append(dict(name=b['name'], translation=[v * UNITS for v in b['translation']], rotation=b['rotation'], scale=b['scale']))
    for i, b in enumerate(bones):
        if b['parent'] >= 0:
            nodes[b['parent']].setdefault('children', []).append(i)
    binary = bytearray()
    accessors, views, animations = [], [], []

    def accessor(values, kind):
        offset = len(binary)
        flat = [x for v in values for x in (v if isinstance(v, (list, tuple)) else [v])]
        binary.extend(struct.pack('<%df' % len(flat), *flat))
        views.append(dict(buffer=0, byteOffset=offset, byteLength=4 * len(flat)))
        entry = dict(bufferView=len(views) - 1, componentType=5126, count=len(values), type=kind)
        if kind == 'SCALAR':
            entry.update(min=[min(values)], max=[max(values)])
        accessors.append(entry)
        return len(accessors) - 1

    index = {b['name']: i for i, b in enumerate(bones)}
    for name, pose in poses:
        samplers, channels = [], []
        time = accessor([0.0], 'SCALAR')
        for joint, (rotation, translation) in pose.items():
            if joint not in index:
                continue
            for path, value in (('rotation', rotation), ('translation', translation)):
                if value is None:
                    continue
                samplers.append(dict(input=time, output=accessor([value if path == 'rotation' else [v * UNITS for v in value]], 'VEC4' if path == 'rotation' else 'VEC3'), interpolation='STEP'))
                channels.append(dict(sampler=len(samplers) - 1, target=dict(node=index[joint], path=path)))
        animations.append(dict(name=name, samplers=samplers, channels=channels))
    roots = [i for i, b in enumerate(bones) if b['parent'] < 0]
    doc = dict(asset=dict(version='2.0', generator='game_skeleton.py (player-local; do not share)'), scene=0, scenes=[dict(nodes=roots)], nodes=nodes)
    if animations:
        doc.update(animations=animations, accessors=accessors, bufferViews=views, buffers=[dict(byteLength=len(binary))])
    while len(binary) % 4:
        binary.append(0)
    body = json.dumps(doc, separators=(',', ':')).encode()
    body += b' ' * (-len(body) % 4)
    chunks = struct.pack('<II', len(body), 0x4E4F534A) + body
    if animations:
        chunks += struct.pack('<II', len(binary), 0x004E4942) + bytes(binary)
    return struct.pack('<III', 0x46546C67, 2, 12 + len(chunks)) + chunks


def check_output(out):
    require('PRIVATE' in os.path.basename(out), 'the output name must contain PRIVATE (it holds the game\'s skeleton: keep it on this computer)')
    folder = os.path.dirname(os.path.abspath(out))
    while True:
        require(not os.path.isfile(os.path.join(folder, 'manifest.json')), 'not inside a mod package (%s has a manifest.json): a package ships only your own clips' % folder)
        parent = os.path.dirname(folder)
        if parent == folder:
            break
        folder = parent


def export(game, archive, model_name, pose_names, out):
    check_output(out)
    files = archive_files(game, archive)
    resources = [name for name in files if name.endswith('.bfres')]
    require(len(resources) == 1, 'the archive %s has no single BFRES' % archive)
    src = base.Bfres(files[resources[0]])
    models = dict(src.dict(src.rel(0x20)))
    if model_name is None:
        require(len(models) == 1, 'the archive has several models: name one with --model (%s)' % ', '.join(sorted(models)))
        model_name = next(iter(models))
    require(model_name in models, 'the archive has no model %s (it has %s)' % (model_name, ', '.join(sorted(models))))
    bones = read_skeleton(src, models[model_name])
    clips = dict(src.dict(src.rel(0x28))) if src.s32(0x28) else {}
    poses = []
    for name in pose_names:
        require(name in clips, 'the archive has no clip %s (it has %s)' % (name, ', '.join(sorted(clips)) or 'none'))
        poses.append((name, first_frame(src, clips[name], bones)))
    body = gltf(bones, poses)
    with open(out, 'wb') as f:
        f.write(body)
    return dict(model=model_name, joints=[dict(name=b['name'], parent=bones[b['parent']]['name'] if b['parent'] >= 0 else None) for b in bones],
                poses=[name for name, _ in poses], clips=sorted(clips))


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--game', required=True, help='your extracted game folder (with content/Common)')
    a.add_argument('--archive', required=True, help='the object archive, as a demo model names it (Ah)')
    a.add_argument('--model', help='the model in it (ah); needed when the archive has several')
    a.add_argument('--pose', action='append', default=[], help='a clip whose first frame to add as a pose (ah_wait01)')
    a.add_argument('-o', '--out', required=True, help='the .glb to write; its name must contain PRIVATE')
    args = a.parse_args()
    try:
        summary = export(args.game, args.archive, args.model, args.pose, args.out)
    except (SkeletonError, base.BuildError) as e:
        print('game_skeleton: %s' % e, file=sys.stderr)
        return 1
    print(json.dumps(summary, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
