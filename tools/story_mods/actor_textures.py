#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The mod-stage pieces' game textures, as PNGs to paint an "actor_textures" picture over.

A mod's actor_textures (docs/mod-sdk-v3.md, "Textures on the moving pieces and gates of mod stages") replace a game
texture as a whole, mapped with the game model's own texture coordinates, so a picture for an atlas follows the
game's layout. This writes each target's replaceable textures (the table of runtime/src/mods/guest_actor_texture_targets.h)
from the player's own game files to <out>/<target>__<texture>.png (the first mip, at most --max texels a side). Nothing
of the game is in this file; the PNGs stay on the player's machine.

    python3 tools/story_mods/actor_textures.py --game <game folder> --out <folder> [--target Hmlif ...] [--max 512]
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notebook_model as base  # noqa: E402
import export_glb as eg  # noqa: E402

# target -> (archive, textures), as guest_actor_texture_targets.h lists them
TARGETS = {
    'Hmlif': ('Hmlif', ['V_me_lift']),
    'Hbrf1': ('Hbrf1', ['h_kzsabi1']),
    'Hami1': ('Hami1', ['h_pb01', 'h_pb04']),
    'Htoge1': ('Htoge1', ['h_kkika01']),
    'Trap': ('Trap', ['h_torap01']),
    'SMtoge': ('Mtoge', ['0502_04']),
    'Hmos1': ('Hmos', ['h_bee1', 'h_bee3', 'h_bee_me2']),
    'Htobi1': ('Htobi1', ['os_body2']),
    'Htobi2': ('Htobi2', ['h_kkika04']),
    'Htobi3': ('Htobi3', ['h_pb01', 'h_pb04']),
    'Htetu1': ('Htetu1', ['Hsoko_tetu']),
    'Mhsg': ('Mhsg', ['Txm_Allhasigo1']),
    'Msdan': ('Msdan', ['Txm_GDSdan03']),
    'Gbrg00': ('Gbrg00', ['rainbow00']),
    'Kkiba': ('Kkiba_00', ['k_taru02']),
    'osiBLK0': ('Osiblk', ['Txm_mblk01']),
    'Hbox2': ('Hbox2', ['V_Kbox']),
    'Ecube': ('Ecube', ['Ecube']),
}


def archives(game, wanted):
    """archive name -> its members, from the permanent packs"""
    pack_dir = os.path.join(game, 'content', 'Common', 'Pack')
    out = {}
    for pack in sorted(os.listdir(pack_dir)) if os.path.isdir(pack_dir) else []:
        if not pack.endswith('.pack') or 'szs_permanent' not in pack:
            continue
        with open(os.path.join(pack_dir, pack), 'rb') as f:
            for name, data in base.shaderprep.sarc(f.read()):
                stem = name.rsplit('.', 1)[0]
                if stem in wanted and stem not in out:
                    out[stem] = dict(base.shaderprep.sarc(base.shaderprep.yaz0(data)))
    return out


def export(game, out, targets, limit):
    wanted = {TARGETS[t][0] for t in targets}
    found = archives(game, wanted)
    written = []
    os.makedirs(out, exist_ok=True)
    for t in targets:
        archive, names = TARGETS[t]
        files = found.get(archive)
        if files is None:
            raise SystemExit('the archive %s is not in your game files' % archive)
        bfres = [v for k, v in files.items() if k.endswith('.bfres')]
        src = base.Bfres(bfres[0])
        textures = dict(src.dict(src.rel(0x24)))
        for n in names:
            w, h, rgba = eg.read_texture(src, textures[n])
            w, h, rgba = eg.shrink(w, h, rgba, limit)
            path = os.path.join(out, '%s__%s.png' % (t, n))
            with open(path, 'wb') as f:
                f.write(eg.png(w, h, rgba))
            written.append({'target': t, 'texture': n, 'file': path, 'width': w, 'height': h})
    return written


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--game', required=True, help='the game folder (with content/ and code/)')
    ap.add_argument('--out', required=True)
    ap.add_argument('--target', action='append', choices=sorted(TARGETS), help='only these targets (default: all)')
    ap.add_argument('--max', type=int, default=512, help='at most this many texels a side (default 512, the picture limit)')
    a = ap.parse_args()
    for w in export(a.game, a.out, a.target or sorted(TARGETS), a.max):
        print('%(target)s %(texture)s %(width)dx%(height)d %(file)s' % w)


if __name__ == '__main__':
    main()
