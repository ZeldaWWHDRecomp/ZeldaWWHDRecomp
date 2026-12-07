# SPDX-License-Identifier: MPL-2.0
"""A renamed copy of a game character's archive with a mod's own clips, built from the player's own game files.

  python3 tools/story_mods/game_clips.py --game GAME --archive Ah --game-model ah --glb clips.glb --out AhM.szs
  python3 tools/story_mods/game_clips.py --game GAME --archive Ah --glb clips.glb --check   (all checks, nothing written)

The .glb holds only animations (and the joints they move, by name), authored against the character's skeleton as
game_skeleton.py exports it. The copy (<archive>M: AhM, its resource file named so) keeps the model, its materials,
shaders and textures as they are; the model gains the clips after the game's own. A demo's model actor plays them (runtime/src/mods/game_archive_copies.h). The
copy is player-local, never in a package, and the game's own archive is not touched. Refused: a clip on a joint the
model doesn't have, a clip named like one of the game's, and a game archive that already has the copy's name.
"""
import argparse
import hashlib
import json
import math
import os
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notebook_model as base  # noqa: E402
import actor_animation  # noqa: E402
import game_skeleton  # noqa: E402
from skinned_actor_model import append_string, append_dictionary  # noqa: E402

VERSION = 1
MAX_SOURCE = 8 * 1024 * 1024


class ClipError(Exception):
    pass


def require(ok, message):
    if not ok:
        raise ClipError(message)


def read_glb(data):
    """(document, binary) of a GLB 2.0."""
    require(len(data) >= 20 and data[:4] == b'glTF' and struct.unpack_from('<I', data, 4)[0] == 2, 'the clips file is not a GLB 2.0')
    length = struct.unpack_from('<I', data, 12)[0]
    require(struct.unpack_from('<I', data, 16)[0] == 0x4E4F534A and 20 + length <= len(data), 'invalid GLB JSON chunk')
    doc = json.loads(data[20:20 + length])
    binary = b''
    at = 20 + length
    if at + 8 <= len(data) and struct.unpack_from('<I', data, at + 4)[0] == 0x004E4942:
        binary = data[at + 8:at + 8 + struct.unpack_from('<I', data, at)[0]]
    return doc, binary


def bind(doc, bones):
    """The clips' document re-rooted on the game skeleton: a node per game joint, in its order (the clip's own node where
    it has one of that name, else the joint's bind pose), with the clips' channels pointing at them."""
    require(isinstance(doc.get('animations'), list) and doc['animations'], 'the clips file has no animations')
    nodes = doc.get('nodes', [])
    by_name = {}
    for i, n in enumerate(nodes):
        name = n.get('name')
        if isinstance(name, str):
            by_name.setdefault(name, i)
    names = [b['name'] for b in bones]
    joints = [None] * len(bones)
    synthetic = []
    remap = {}
    for k, b in enumerate(bones):
        if b['name'] in by_name:
            node = dict(nodes[by_name[b['name']]])
            remap[by_name[b['name']]] = k
        else:
            node = dict(translation=[v * game_skeleton.UNITS for v in b['translation']], rotation=b['rotation'])
        node.pop('children', None)
        synthetic.append(node)
        joints[k] = k
    animations = []
    for a in doc['animations']:
        channels = []
        for c in a.get('channels', []):
            node = c.get('target', {}).get('node')
            name = nodes[node].get('name') if type(node) is int and 0 <= node < len(nodes) else None
            require(name in names, 'clip %s moves the joint %s, which %s does not have (its joints: %s)' %
                    (a.get('name', '?'), name if name else '#%s' % node, MODEL_NAME[0], ', '.join(names)))
            c = dict(c)
            c['target'] = dict(c['target'], node=remap[node])
            channels.append(c)
        animations.append(dict(a, channels=channels))
    out = dict(doc, nodes=synthetic, animations=animations, skins=[dict(joints=joints)])
    return out


MODEL_NAME = ['the model']


def copy_name(archive):
    """the renamed copy's archive name: the game archive's with an M (Ah -> AhM); at most 11 characters"""
    name = archive + 'M'
    require(len(name) <= 11, 'the archive name %s is too long for a renamed copy (at most 10 characters)' % archive)
    return name


def append_own_clips(bfres, model):
    """the game's own skeletal animations kept, the authored ones after them (actor_animation writes only its own)"""
    original = base.Bfres(bfres)
    kept = original.dict(original.rel(0x28)) if original.s32(0x28) else []
    out = base.Bfres(actor_animation.append_clips(bfres, model))
    own = out.dict(out.rel(0x28))
    names = [n for n, _ in kept]
    for n, _ in own:
        require(n not in names, 'the clip %s has the name of one of the game\'s own clips of the model; rename it' % n)
    entries = kept + own
    out.set_rel(0x28, append_dictionary(out, entries))
    out.put('H', 0x54, len(entries))
    out.append(b'', 0x1000)
    out.put('I', 12, len(out.b))
    return bytes(out.b), [n for n, _ in entries]


def build(game, archive, model_name, glb_path, out):
    """a renamed player-local copy of the game archive (<archive>M.szs: its files under their own names) whose model
    gains the package's clips after its own; returns the metadata the port registers it with. out None: every check
    (the file, the archive, each clip's joints against the model's, the clip names) and nothing written (the editor's
    check_package)"""
    with open(glb_path, 'rb') as f:
        source = f.read(MAX_SOURCE + 1)
    require(len(source) <= MAX_SOURCE, 'the clips file exceeds 8 MiB')
    name = copy_name(archive)
    files = game_skeleton.archive_files(game, archive)
    try:
        game_skeleton.archive_files(game, name)
        taken = True
    except game_skeleton.SkeletonError:
        taken = False
    require(not taken, 'the game has an archive named %s already: the copy of %s can\'t take that name' % (name, archive))
    bfres_names = [n for n in files if n.endswith('.bfres')]
    require(len(bfres_names) == 1, 'the archive %s is not one model resource' % archive)
    template = files[bfres_names[0]]
    src = base.Bfres(template)
    models = dict(src.dict(src.rel(0x20)))
    if model_name is None:
        require(len(models) == 1, 'the archive has several models: name one (%s)' % ', '.join(sorted(models)))
        model_name = next(iter(models))
    require(model_name in models, 'the archive %s has no model %s (it has %s)' % (archive, model_name, ', '.join(sorted(models))))
    require(list(models)[0] == model_name, 'the model must be the archive\'s first')
    MODEL_NAME[0] = '%s (%s)' % (model_name, archive)
    bones = game_skeleton.read_skeleton(src, models[model_name])
    doc, binary = read_glb(source)
    model = dict(document=bind(doc, bones), binary=binary, bones=[dict(name=b['name']) for b in bones])
    own = actor_animation.clips(model)
    # the game's loader finds an archive's resource file by the archive's name (AhM.bfres) and a model's shaders by the
    # model's name (ah.sharcfb, as in the game's archive); the model, its materials and textures keep their names
    shader_names = [n for n in files if n.endswith('.sharcfb')]
    require(len(shader_names) == 1, 'the archive %s has not one shader file' % archive)
    bfres, clips = append_own_clips(template, model)
    if out is None:
        return dict(converter='game_clips', converter_version=VERSION, archive=archive, copy=name, game_model=model_name,
                    joints=[b['name'] for b in bones], clips=clips, own_clips=[c['name'] for c in own], checked=True)
    packed = base.yaz0_stored(base.sarc({name + '.bfres': bfres, shader_names[0]: files[shader_names[0]]}))
    textures = [n for n, _ in src.dict(src.rel(0x24))] if src.s32(0x24) else []
    btps = [n for n, _ in src.dict(src.rel(0x38))] if src.s32(0x38) else []  # its texture pattern animations (eyes)
    info = dict(converter='game_clips', converter_version=VERSION, archive=archive, copy=name, game_model=model_name,
                joints=[b['name'] for b in bones], clips=clips, own_clips=[c['name'] for c in own],
                frames={c['name']: c['frames'] for c in own}, textures=textures, btps=btps,
                archive_bytes=len(packed), archive_sha256=hashlib.sha256(packed).hexdigest())
    # a temporary file of this process's own beside the copy, then renamed over it: two ports preparing the same copy
    # never write into one file, and a reader gets the old copy or the new one whole
    folder = os.path.dirname(os.path.abspath(out))
    os.makedirs(folder, exist_ok=True)
    handle, temporary = tempfile.mkstemp(prefix=os.path.basename(out) + '.', suffix='.tmp', dir=folder)
    try:
        with os.fdopen(handle, 'wb') as target:
            target.write(packed)
        os.replace(temporary, out)
    except BaseException:
        if os.path.exists(temporary):
            os.remove(temporary)
        raise
    return info


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--game', required=True)
    a.add_argument('--archive', required=True)
    a.add_argument('--game-model')
    a.add_argument('--glb', required=True)
    a.add_argument('--out')
    a.add_argument('--check', action='store_true', help='every check, nothing written')
    args = a.parse_args()
    if not args.check and not args.out:
        a.error('--out is needed (or --check)')
    try:
        info = build(args.game, args.archive, args.game_model, args.glb, None if args.check else args.out)
    except (ClipError, game_skeleton.SkeletonError, base.BuildError, actor_animation.static.BuildError, OSError, ValueError, KeyError, IndexError, TypeError, struct.error) as e:
        a.exit(1, 'game_clips: %s\n' % e)
    print(json.dumps(info, sort_keys=True))


if __name__ == '__main__':
    main()
