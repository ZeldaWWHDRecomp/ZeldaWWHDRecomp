#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Mod stages: a package's new stage, built on the player's machine from the player's own game files.

A mod stage is a stage of its own name (seven characters, given by the port) whose archives the game loads
through its own stage code: <name>_Stage.szs and one <name>_Room<n>.szs per room. This tool writes them
from a recipe (the port writes it from the package's manifest, docs/mod-stages.md) into the player's
stage cache; the port serves them to the game from there. Nothing from the game is in this file or in a
package: the stage's lighting, camera, door models and events, the rooms' materials, textures and shader
archives all come from the player's game files at build time.

  Stage archive: the template stage's archive (its Stage.bfres keeps the door and key models, the event
  list, the base light and any sky) with a new stage.dzs: the stage settings (STAG: save slot 15, which
  only the game's test stages use; the map off), the room table (RTBL: each room with itself and every
  room behind one of its doors, which the door event needs), the room offsets (MULT, all zero), the
  stage's exit list (SCLS: entry 0 is the game entrance the stage saves as), its doors (TGDR) and one
  environment entry per room (EnvR: the kit room's); the template's lighting and camera chunks are kept.

  Room archive (graft): a new room model of only what the room draws (the game loads a room and all the
  rooms of its room table row at once, so a room archive's size counts many times over): the package's
  ground model, drawn with the kit room's materials and shader archives, the kit textures those materials
  sample and their material animations, and the kit's embedded files with a new room.dzb (collision) and
  room.dzr (room data: the kit room's file info, layer banks and light vector; the spawns and the room's exit
  list). The kit's own models and its other textures are left out. The metadata gives each room's archive
  size and what it loads with its row; a note names a room whose row is over ROOM_ARCHIVE_BUDGET.

  Texture overrides ("textures"): a kit texture's picture replaced, in the room's own archive
  only, by a package PNG (8-bit RGB/RGBA, 64..1024 texels wide (a multiple of 64) and 8..1024 high (a multiple
  of 8)). The texture keeps its name, so every kit material that samples it (and its texture animations)
  shows the new picture; it is stored uncompressed with every smaller size (RGBA8, sRGB when the kit's texture is), the
  format the port's own model converters write. The game's own kit room is never changed.

  Packed pictures ("packed_textures": {"version": PACKER_VERSION, "pictures": true | ["/abs/picture.png", ...]}): the room's
  pictures (all, or those named) stored as the game's own are, BC1 or BC3 in its tiling. The port packs them
  (picture_packer.h): without them in <out>/.pictures the answer is {"ok": false, "pack": [{"picture", "srgb", "file"}]};
  the port writes the files and runs the builder again. The metadata of a room with packed pictures lists all its pictures
  ("pictures": their bytes, the bytes they would take unpacked, what packing cost) and each room's "loaded_unpacked_bytes".

  Extra materials ("extra_materials"): new materials of the room's own, each a copy of a kit material ("from": its
  shader, samplers, render state and material animations) that samples new pictures in place of some of its kit
  textures. The ground model's materials of that name (or mapped to it with "materials") are drawn with it, so a
  room has more surfaces than its kit room has texture slots (a lower wall course, a floor border, pillars). Each
  distinct picture is a texture of its own in the room's archive (named "<kit texture>_x<n>"), made as an override's.

  Collision (room.dzb): three group levels, as the game's rooms have them (the game takes a triangle's
  room from its group's grandparent): the room, its ground, and the triangles' groups (one for the
  ground, one for swimmable water with the game's water bit). An exit is a box: the floor triangles
  inside it take that exit (Link takes exits from the ground he stands on).

usage: stage_builder.py --game GAME --recipe RECIPE.json --out DIR      prints the metadata (one JSON line)
       [--cached-only]   only what the stage cache has: its metadata, or {"ok": false, "stale": true}
       [--progress FILE] the build's progress in FILE ({"name", "rooms", "done", "building"}) for the port's screen

  Speed: the rooms build in worker processes (WWHD_STAGE_JOBS: their number, 1 none; default one per core up to
  8), each package picture decoded and mip-chained once per build however many rooms use it, and each room's
  archive is kept with the key of its inputs (<out>/.rooms: room_key), so a changed recipe rebuilds only the
  rooms whose inputs changed. The archives are the same bytes whichever way they are built.

The recipe (format 1; positions in game units, angles in degrees):
  {"format": 1, "name": "Zab12cd", "template": "Cave01", "kind": "cave"|"dungeon",
   "entrance": {"stage": "sea", "room": 34, "point": 1},
   "light": {"stage": "sea", "room": 44, <light fields>}, "lights": {"<name>": {"stage"?, "room"?, <light fields>}},
   "rooms": [{"room": 0, "kit": 0, "light": "<name>" | {<light>}, "ground": "/abs/room.glb", "material": "<kit material>",
              "materials": {"<glb material>": "<kit material>"},
              "textures": {"<kit texture>": "/abs/picture.png"},
              "extra_materials": {"<new material>": {"from": "<kit material>", "textures": {"<kit texture>": "/abs/picture.png"}}},
              "packed_textures": {"version": 1, "pictures": true},
              "spawns": [{"point": 0, "position": [x, y, z], "angle": 90, "start": "stand"}],
              "exits": [{"min": [x, y, z], "max": [x, y, z], "to": {"stage": "sea", "room": 34, "point": 1}}],
              "water": {"level": y},
              "cameras": [{"min": [x, y, z], "max": [x, y, z], "shots": [{"type": "FixdFrm", "eye": [x, y, z], "angle": [down, heading],
                           "fov": 55, "frames": 20, "at": [x, y, z]}]}]}],
   "doors": [{"position": [x, y, z], "angle": 90, "rooms": [0, 1]}],
   "events": [{"name": "HYSDOOROPEN", "center": [x, y, z], "eye": [x, y, z], "move": 30, "hold": 40, "staff": {"name": "Htobi1", "actions": ["OPEN"]},
               "dummies": ["MsdanSb"], "map": false}]}
  "water": the room's water moves to that level on a switch (the port moves it, mod_stages_water.h): its col_water triangles
  get vertices of their own and what the room draws with the kit's water layer (the kit room's model1) is model 1.
  "cameras": camera zones (camera_chunks, camera_ids): the room's camera list and arrows, one entry per shot, and the floor
  triangles in each box naming the entry of their zone's shot (the one whose "at" is nearest); see CAMERA_TYPES.
  a room actor may name a map event: "evnt": "<event name>", "evnt_shift": 16 (its event byte gets the EVNT entry's number).
  events: the gates' camera events (stage_events.py), added to the template's event_list.dat; "map" ones also get an
  EVNT entry in stage.dzs. Centre and eye are in the gate's frame (+z the side its angle faces).
  light fields (all optional): "actor_ambient", "actor_light", "ambient", "light_colour", "fog_colour", "water_colour"
  ("#rrggbb"), "fog_near", "fog_far" (metres); they replace those fields in every palette of the light's row (see build_dzs)
"""
import argparse
import copy
import hashlib
import json
import math
import os
import re
import struct
import sys
import tempfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notebook_model as base  # noqa: E402  (Bfres, sarc, yaz0_stored, BuildError)
import game_piece_model as gp  # noqa: E402  (room_files, read_model, Writer, write_model, ATTRIBUTE_CLASS)
from skinned_actor_model import append_dictionary, append_string  # noqa: E402
import kit_materials as km  # noqa: E402  (the kit materials: shared with world objects, actor_model.py)
import stage_events  # noqa: E402  (the gates' camera events: event_list.dat and EVNT)
from kit_materials import kit_materials, main_material  # noqa: E402

VERSION = 14
FORMAT = 1
BuildError = base.BuildError
MAX_ROOMS = 16
MAX_SPAWNS = 8
MAX_EXITS = 8
MAX_CAMERA_ZONES = 8       # camera zones per room (docs/mod-stages.md "Camera zones")
MAX_CAMERA_SHOTS = 32      # the room's camera list (RCAM) and its arrows (RARO): the shots of all its zones
# The game's camera types a zone may switch to (dCamera_c::types, by name; the room's camera list names them). Those of
# CAMERA_ARROW need the shot's arrow (RARO): FixdFrm the eye and its view direction, the FixdPos ones the eye that turns to
# follow Link, the Tower ones the tower's middle; the rest are the game's follow cameras with other distances and heights.
CAMERA_ARROW = ('FixdFrm', 'FixdPos', 'SmoothFixdPos', 'SmoothFixdPosC', 'Tower', 'TowerUp', 'MajTower')
CAMERA_TYPES = CAMERA_ARROW + ('Corridor', 'DungeonPassage', 'SmallRoom', 'Room', 'Dungeon', 'DungeonWide', 'DungeonDown', 'DungeonUp', 'DStairs',
                               'OverLook')
NO_CAMERA = 0xFF
MAX_DOORS = 16
MAX_TRIANGLES = 20000      # per room, collision (four times Nintendo's most, Windfall's 5,159)
MAX_VISIBLE_TRIANGLES = 40000  # per room, the visible model (Nintendo's most: Hyrule Castle's 34,584)
MAX_VERTICES = 65535
MAX_GLB = 16 * 1024 * 1024
MAX_TEXTURES = 8           # texture overrides per room
MAX_EXTRA_MATERIALS = 64   # extra materials per room (kit materials cloned to sample new pictures; Nintendo's most: 57)
MAX_EXTRA_PICTURES = 64    # distinct new pictures the extra materials of a room sample
MAX_EXTRA_TEXTURES = 4     # textures one extra material gives new pictures
MAX_SCROLLING = 8          # extra materials with a scroll of their own ("scroll"; Nintendo's most: 8 scrolling materials a room)
SCROLL_SPEED = 10.0        # repeats a second
WOBBLE_SECONDS = (0.5, 20.0)


def check_scroll(v):
    """an extra material's "scroll": {"u", "v"} repeats of its picture a second (-10..10) and an optional "wobble":
    {"u", "v"} repeats (0..1) and "seconds" (0.5..20); something has to move"""
    fin = lambda x, lo, hi: isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(x) and lo <= x <= hi
    if not (isinstance(v, dict) and set(v) <= {'u', 'v', 'wobble'} and all(fin(v[k], -SCROLL_SPEED, SCROLL_SPEED) for k in 'uv' if k in v)):
        return False
    w = v.get('wobble')
    if w is not None and not (isinstance(w, dict) and set(w) <= {'u', 'v', 'seconds'} and fin(w.get('seconds'), *WOBBLE_SECONDS) and
                              all(fin(w[k], 0, 1) for k in 'uv' if k in w) and any(w.get(k) for k in 'uv')):
        return False
    return bool(v.get('u') or v.get('v') or w)
MAX_BLENDED = 30           # extra materials drawn blended ("blend"; Nintendo's most in a room: Windfall's 30)
MAX_MOVING = 8             # extra materials moving as another kit material's texture does ("moves_like"; Nintendo's most: 8)
BLENDS = ('alpha', 'add')
MAX_TEXTURE_SIDE = 1024    # a picture stored as it is (RGBA8 with its smaller sizes: 5.6 MiB at 1024)
MAX_PACKED_SIDE = 4096     # a packed picture (BC1/BC3: 10.7 MiB at 4096; the game's own room pictures reach 4096)
MAX_PACKED_BYTES = 16 << 20  # a room's packed pictures together (Nintendo's most in a room: Windfall's 14.2 MB)
MAX_PNG = 32 * 1024 * 1024
# the room archives the game holds at once (the stay room, the rooms of its room table row, the stage archive): above
# this a room's load can fail (d_s_room.cpp:637 "fileList != (0)"); docs/mod-stages.md "Memory"
ROOM_ARCHIVE_BUDGET = 96 << 20
# the kit formats a picture may replace and whether the picture is stored as sRGB: the colour formats (BC1, BC2, BC3, RGBA8;
# 0x4xx their sRGB forms), and the game's one- and two-channel pictures (BC4, BC5: the grey masks of blended and scrolling
# materials, mist, glows, falling snow). Those are plain numbers, so the new picture is stored as one too (not sRGB), and its
# channels are read as they are: the texture's channel selection becomes red, green, blue, alpha (override_textures), where the
# kit's gave its grey in every channel (BC4) or its first in the colours and its second as alpha (BC5)
COLOUR_FORMATS = {0x31: False, 0x431: True, 0x32: False, 0x432: True, 0x33: False, 0x433: True, 0x1A: False, 0x41A: True,
                  0x34: False, 0x35: False}
GREY_FORMATS = (0x34, 0x35)
CHANNELS_AS_THEY_ARE = 0x00010203  # GX2 component selection: red, green, blue, alpha
TEXTURE_NAME = re.compile(r'[A-Za-z0-9_.\-]{1,64}')
MAX_EXTENT = 100000.0      # game units from the room origin
SAVE_SLOT = 15             # the stage settings' save slot: only the game's test stages use it
KINDS = {'cave': 4, 'dungeon': 1}  # STAG stage type
# PLYR start mode (the player's parameter bits 12-15; daPy_lk_c::playerInit's start event): 0 stands (DEFAULT_START),
# 0xF falls in (FALL_START), 6 comes in through the door in the doorway (SHUTTER_START: the door opens, Link dashes a
# step into the room, it closes behind him; the dungeons' rooms, Cave08's key door, Ganon's Tower)
STARTS = {'stand': 0x0, 'fall': 0xF, 'door': 0x6}
NAME = re.compile(r'Z[a-z0-9]{6}')
STAGE = re.compile(r'[A-Za-z0-9_]{1,7}')
# The surfaces (world-object collision material names, collision_mesh.SEMANTICS) and the attribute class the
# game gives each (story_world_collision_mesh.h NativeResultIds; the raw code is found in the game's conversion).
SURFACES = ('col_stone', 'col_grass', 'col_wood', 'col_sand', 'col_metal', 'col_wall', 'col_objects', 'col_climb',
            'col_hookshot', 'col_water', 'col_shallow', 'col_waterfall', 'col_ice', 'col_void', 'col_lava')
SURFACE_CLASS = (3, 4, 2, 11, 20, 0, 0, 0, 2, 0, 19, 23, 15, 8, 6)
WATER, VOID, CLIMB, OBJECTS, HOOKSHOT, LAVA = 9, 13, 7, 6, 8, 14
# A room's "surfaces": the game's collision attributes for the triangles of a model material, in the info words the
# game's own rooms carry them in (d_bg_s.cpp: dBgS::GetWallCode, GetSpecialCode, GetGroundCode, GetMtrlSndId and
# dBgW's through bits). Info word 1: wall code bits 8-11, special code 12-15, ground code 21-25; word 0: the material
# sound 8-12 and the shadow-through bit 27; word 3: what passes through the triangle. Names for the codes the game's
# player code reads (d_a_player_main.cpp): wall 1 climbs like the vines (col_climb), 2 is a wall whose top edge Link
# doesn't grab nor hang from (his ledge grab and hang-fall skip it), 4 a ladder; ground 4 an abyss (falling onto it
# restarts the room, col_void); other values as numbers.
MAX_SURFACES = 64
SURFACE_FIELDS = {'wall', 'ground', 'special', 'sound', 'shadows', 'pass'}
WALL_CODES = {'normal': 0, 'climb': 1, 'no_grab': 2, 'ladder': 4}
GROUND_CODES = {'normal': 0, 'abyss': 4}
PASS_BITS = {'camera': 0x01, 'objects': 0x02, 'link': 0x04, 'arrows': 0x08, 'bombs': 0x20, 'boomerang': 0x40, 'rope': 0x80}
SHADOW_THROUGH = 1 << 27


def surface_code(v, names, top):
    """a surface field's code: one of its names or a number 0..top; None when it is neither"""
    if isinstance(v, str):
        return names.get(v)
    if isinstance(v, int) and not isinstance(v, bool) and 0 <= v <= top:
        return v
    return None


def check_surface(v):
    """a room's surfaces entry: {"wall", "ground", "special", "sound", "shadows", "pass"}, at least one"""
    return (isinstance(v, dict) and 0 < len(v) and set(v) <= SURFACE_FIELDS and
            ('wall' not in v or surface_code(v['wall'], WALL_CODES, 15) is not None) and
            ('ground' not in v or surface_code(v['ground'], GROUND_CODES, 31) is not None) and
            ('special' not in v or surface_code(v['special'], {}, 15) is not None) and
            ('sound' not in v or surface_code(v['sound'], {}, 31) is not None) and
            ('shadows' not in v or isinstance(v['shadows'], bool)) and
            ('pass' not in v or (isinstance(v['pass'], list) and len(v['pass']) == len(set(v['pass'])) and all(x in PASS_BITS for x in v['pass']))))


def surface_attrs(v):
    """a surfaces entry as a hashable key for the info words (None: none)"""
    if not v:
        return None
    return (surface_code(v['wall'], WALL_CODES, 15) if 'wall' in v else None,
            surface_code(v['ground'], GROUND_CODES, 31) if 'ground' in v else None,
            surface_code(v['special'], {}, 15) if 'special' in v else None,
            surface_code(v['sound'], {}, 31) if 'sound' in v else None,
            v.get('shadows', True), sum(PASS_BITS[x] for x in v.get('pass', [])))


def with_attrs(words, attrs):
    """a triangle's four info words with a surfaces entry's attributes over the surface's own"""
    if attrs is None:
        return words
    wall, ground, special, sound, shadows, passes = attrs
    w0, w1, w2, w3 = words
    if wall is not None:
        w1 = (w1 & ~0xF00) | (wall << 8)
    if special is not None:
        w1 = (w1 & ~0xF000) | (special << 12)
    if ground is not None:
        w1 = (w1 & ~(0x1F << 21)) | (ground << 21)
    if sound is not None:
        w0 = (w0 & ~0x1F00) | (sound << 8)
    if not shadows:
        w0 |= SHADOW_THROUGH
    return (w0, w1, w2, w3 | passes)


# Lava as every lava floor of the game is built (Dragon Roost Cavern, the inside of Fire Mountain, the lava caves,
# Ganon's Tower): its surface in a group of its own with the game's lava bit (only the game's lava checks see it:
# Link's, a bomb's, a dropped item's) and its bottom below it in the ground group (85 to 500 units down in the game's
# rooms; things sink to it), both with the info words of the game's lava: no exit, material sound 23, attribute
# class 6, camera word 0xFFFFFF00 (story_world_collision_mesh.h LavaInfo0, LavaInfo2).
LAVA_GROUP = 0x200
LAVA_DEPTH = 100.0
LAVA_INFO = (0x07FFF7FF, 0xFF | (6 << 16), 0xFFFFFF00, 0)
NO_EXIT = 0x3F
# a layer's chunk letter (ACT0..ACT9, ACTa, ACTb): the game's twelve layers
LAYER_CHARS = '0123456789ab'
DOOR_MODEL = 'door10'
# the template's Stage.bfres models a door needs: the knob door, the boss door, the small-key lock, the stop bars
DOOR_MODELS = {'door10': ['door10'], 'door20': ['door20']}
# stage.dzs chunks the builder writes itself, and template chunks it leaves out (actors, paths, treasure:
# they belong to the template's own rooms)
WRITTEN = {'STAG', 'RTBL', 'MULT', 'SCLS', 'TGDR', 'EnvR'}
DROPPED = {'TRES', 'ACTR', 'TGOB', 'SCOB', 'TGSC', 'DOOR', 'PLYR', 'RPAT', 'RPPN', 'PATH', 'PPNT', 'ACT0', 'ACT1', 'ACT2', 'ACT3',
           'ACT4', 'ACT5', 'ACT6', 'ACT7', 'ACT8', 'ACT9', 'ACTa', 'ACTb', 'TRE0', 'SCO0', 'Door', 'MECO', 'MEMA', 'SOND'}


def require(ok, message):
    if not ok:
        raise BuildError(message)


# ---- the dz chunk files (stage.dzs, room.dzr) -----------------------------------------------------------

def read_dz(d):
    """[(tag, count, bytes)] in table order; a chunk's bytes run to the next chunk (by offset)"""
    require(len(d) >= 4, 'chunk file too short')
    n, = struct.unpack_from('>I', d, 0)
    require(n <= 64 and 4 + 12 * n <= len(d), 'chunk table malformed')
    raw = [struct.unpack_from('>4sII', d, 4 + 12 * i) for i in range(n)]
    ends = sorted({o for _, _, o in raw} | {len(d)})
    out = []
    for tag, count, o in raw:
        require(o <= len(d), 'chunk outside the file')
        end = next(e for e in ends if e > o) if o < len(d) else o
        out.append((tag.decode('ascii', 'replace'), count, bytes(d[o:end]), o))
    return out


def write_dz(chunks):
    """chunks: [(tag, count, data)], data bytes or a function(offset) -> bytes for chunks holding file
    offsets (RTBL). 4-byte aligned, padded with 0xFF as the game's files are."""
    head = 4 + 12 * len(chunks)
    body, table = bytearray(), b''
    for tag, count, data in chunks:
        while (head + len(body)) % 4:
            body.append(0xFF)
        at = head + len(body)
        if callable(data):
            data = data(at)
        table += struct.pack('>4sII', tag.encode('ascii'), count, at)
        body += data
    return struct.pack('>I', len(chunks)) + table + bytes(body)


def chunk(chunks, tag):
    return next((c for c in chunks if c[0] == tag), None)


def scls_entry(stage, start, room, wipe=0):
    return struct.pack('>8sBbBB', stage.encode('ascii'), start & 0xFF, room, wipe, 0xFF)


def rtbl(rows):
    """rows: per room (0..n-1): (reverb, b2, b3, [entries]) -> a function(offset) -> chunk bytes"""
    def data(at):
        n = len(rows)
        row_at = at + 4 * n
        list_at = row_at + 8 * n
        out = bytearray()
        lists = bytearray()
        for k, (reverb, b2, b3, entries) in enumerate(rows):
            out += struct.pack('>I', row_at + 8 * k)
        for k, (reverb, b2, b3, entries) in enumerate(rows):
            out += struct.pack('>BBBBI', len(entries), reverb, b2, b3, list_at + len(lists))
            lists += bytes(entries)
        return bytes(out + lists)
    return data


def read_rtbl(dzs, chunk_offset, count):
    """the template's room table rows: [(reverb, b2, b3, entries)] (offsets in the file)"""
    rows = []
    for k in range(count):
        row, = struct.unpack_from('>I', dzs, chunk_offset + 4 * k)
        n, reverb, b2, b3, lst = struct.unpack_from('>BBBBI', dzs, row)
        rows.append((reverb, b2, b3, list(dzs[lst:lst + n])))
    return rows


def room_entries(room, neighbours, drawn=()):
    """a room's row: itself (drawn, 0xC0 as the game's rows have it), the rooms behind its doors (loaded) and the
    rooms joined to it by an open passage (loaded and drawn: 0x80, as the sea's rows list the squares round an
    island)"""
    return [0xC0 | room] + sorted((0x80 if n in drawn else 0) | n for n in set(neighbours) if n != room)


# ---- the stage file (stage.dzs) ----------------------------------------------------------------------------

LIGHT_CHUNKS = ('Colo', 'Pale', 'Virt', 'LGHT')  # the light: colour sets (one per time of day), palettes, sky colours, lights
# the light's table entries (HD sizes): EnvR a room's colour set per weather (8 Colo indices); Colo a palette per time
# of day (8 Pale indices, 6 used) and the blend rate; Pale a palette (the GC 0x2C layout and 0x40 bytes of HD floats);
# Virt the sky colours. The game takes a room's EnvR entry by the room's number and blends from the old palette to the
# new one when Link enters another room (d_kankyo: the colour-pattern blend).
ENVR_SIZE, COLO_SIZE, PALE_SIZE, VIRT_SIZE = 8, 0xC, 0x6C, 0x38
COLO_TIMES = 6  # the time-of-day slots of a colour set
MAX_LIGHT_ENTRIES = 255  # the tables' indices are bytes
MAX_LIGHTS = 16          # named palettes of a stage
MAX_LIGHT_STAGES = 4     # game stages the lights borrow rows from (the stage light's included)
# palette fields a light sets (Pale offsets, measured in the game with one field per room): the actors' ambient and
# light colour (0x00, 0x03), the room model's ambient and light colour (0x06, 0x09: the kit materials multiply the
# texture by it; 0x040804 is Dragon Roost's black dark room), the fog's colour and its start and end (floats, game units),
# and 0x0C the base colour of the room's model 1 (daBg_c lights model n with background pair n, mBG1_C0): the kit's water
# layer, whose solid material takes it as its colour. The game also takes it as the sea's: dKy_get_seacolor (splashes, rings
# on water, the sea itself) and the few actors lit as background 1 (the water pillars, the spring, the tornado)
PALE_COLOURS = {'actor_ambient': (0x00,), 'actor_light': (0x03,), 'ambient': (0x06,), 'light_colour': (0x09,), 'fog_colour': (0x1E,),
                'water_colour': (0x0C,)}
PALE_FOG = {'fog_near': 0x24, 'fog_far': 0x28}
# the room's light vector (the room file's LGTV, stage_lightvec_info_class): where the room's main light comes from (dKy
# SetBaseLight: the actors' and the room's light direction; without it the sun's or the moon's), its strength (the radius:
# power = radius x 200; Nintendo's rooms use 0.8 to 1), two more floats the game's rooms set to the same (light_hd), a colour
# (light_tint, 0x18..0x1A; white in all of Nintendo's) and a flicker (0x1B: dKy fluctuation). 239 of the game's 414 rooms
# have one; a mod room took its kit room's until now.
LGTV_KEYS = {'light_from', 'light_power', 'light_hd', 'light_tint', 'light_flicker'}
LIGHT_KEYS = {'stage', 'room'} | set(PALE_COLOURS) | set(PALE_FOG) | LGTV_KEYS
LIGHT_POWER = (0.0, 10.0)
LGTV_DEFAULT = struct.pack('>4f2f3BB', 0.0, 20000.0, 0.0, 1.0, 1.0, 1.0, 255, 255, 255, 0)
COLOUR = re.compile(r'#[0-9a-fA-F]{6}')
FOG_NEAR = (-500.0, 5000.0)  # metres
FOG_FAR = (1.0, 10000.0)


def light_overrides(spec):
    """True when a light spec changes palette fields (not only picks a row)"""
    return any(k in spec for k in list(PALE_COLOURS) + list(PALE_FOG))


def room_light(recipe, room):
    """the room's light spec ({} the stage's light as the stage gives it): its own, a named one, or the stage light's
    colour fields"""
    spec = room.get('light')
    if isinstance(spec, str):
        spec = recipe['lights'][spec]
    if spec is None:
        sl = recipe.get('light') or {}
        return {k: v for k, v in sl.items() if k not in ('stage', 'room')}
    return spec


def patch_palette(p, spec):
    p = bytearray(p)
    for k, offsets in PALE_COLOURS.items():
        if k in spec:
            for o in offsets:
                p[o:o + 3] = bytes.fromhex(spec[k][1:])
    for k, o in PALE_FOG.items():
        if k in spec:
            struct.pack_into('>f', p, o, float(spec[k]) * 100.0)
    return bytes(p)


class LightTables:
    """the stage's Colo / Pale / Virt entries, the base light's first; rows of other stages and patched rows are
    appended (an entry already in the table is shared)"""

    def __init__(self, chunks):
        def entries(tag, size):
            c = chunk(chunks, tag)
            if not c:
                return []
            require(len(c[2]) >= c[1] * size, 'the stage\'s %s table is shorter than its count' % tag)
            return [c[2][size * i:size * i + size] for i in range(c[1])]
        self.colo, self.pale, self.virt = entries('Colo', COLO_SIZE), entries('Pale', PALE_SIZE), entries('Virt', VIRT_SIZE)
        self.base_counts = (len(self.colo), len(self.pale), len(self.virt))

    @staticmethod
    def _add(table, entry, what):
        if entry in table:
            return table.index(entry)
        table.append(entry)
        require(len(table) <= MAX_LIGHT_ENTRIES, 'the stage\'s lights need more than %d %s entries (the game\'s indices are bytes): '
                'give fewer rooms lights of their own or let rooms share named palettes' % (MAX_LIGHT_ENTRIES, what))
        return len(table) - 1

    def row(self, envr_entry, source, spec):
        """an EnvR entry (8 Colo indices of `source`: None the stage's own tables, else (colo, pale, virt) lists of
        another stage) with `spec`'s palette fields -> the EnvR entry in this stage's tables"""
        if source is None and not light_overrides(spec):
            return envr_entry
        colo, pale, virt = source if source is not None else (self.colo, self.pale, self.virt)
        out = bytearray()
        for ci in envr_entry:
            require(ci < len(colo), 'a light row names a colour set the light stage has not')
            c = bytearray(colo[ci])
            for t in range(COLO_TIMES):  # (the last two bytes are unused: 0 in the game's tables)
                pi = c[t]
                if pi >= len(pale):
                    continue  # (an unused time slot)
                p = bytearray(pale[pi])
                if source is not None and p[0x21] < len(virt):
                    p[0x21] = self._add(self.virt, virt[p[0x21]], 'sky colour (Virt)')
                c[t] = self._add(self.pale, patch_palette(bytes(p), spec), 'palette (Pale)')
            out.append(self._add(self.colo, bytes(c), 'colour set (Colo)'))
        return bytes(out)

    def chunks(self):
        return [('Colo', len(self.colo), b''.join(self.colo)), ('Pale', len(self.pale), b''.join(self.pale)),
                ('Virt', len(self.virt), b''.join(self.virt))]


def build_dzs(template_dzs, recipe, light_dzs=None, light_stages=None):
    """the stage file. With light_dzs (recipe "light": another stage's stage.dzs) the stage's light comes from that stage:
    its colour sets, palettes and sky colours replace the template's, and every room takes the environment entry of the
    light stage's room (on the sea: the square's), so the stage is lit as that place, through the day as it is.
    A room's own light (recipe room "light": a spec or the name of one of recipe "lights") gives the room an environment
    entry of its own: a row of the base light or of a stage of light_stages ({stage: stage.dzs}), its palettes' colour
    and fog fields replaced by the spec's. Rooms with the same light share the colour sets and palettes."""
    chunks = read_dz(template_dzs)
    light_env = None
    if light_dzs is not None:
        lchunks = read_dz(light_dzs)
        le = chunk(lchunks, 'EnvR')
        require(le and chunk(lchunks, 'Colo') and chunk(lchunks, 'Pale') and chunk(lchunks, 'Virt'), 'the light stage has no light of its own')
        lroom = recipe['light'].get('room', 0)
        light_env = le[2][8 * lroom:8 * lroom + 8] if lroom < le[1] else le[2][:8]
        chunks = [c for c in chunks if c[0] not in LIGHT_CHUNKS] + [c for c in lchunks if c[0] in LIGHT_CHUNKS]
    stag = chunk(chunks, 'STAG')
    require(stag and stag[1] == 1 and len(stag[2]) >= 0x14, 'the template stage has no stage settings')
    s = bytearray(stag[2][:0x14])
    s[9] = (SAVE_SLOT << 1) | (1 if recipe.get('keys') else 0)  # the key counter
    mm, = struct.unpack_from('>H', s, 0xA)
    struct.pack_into('>H', s, 0xA, (mm & ~3) | (1 if recipe.get('map_mode') == 1 else 0))  # 0 the sea chart, 1 the dungeon view
    t, = struct.unpack_from('>I', s, 0xC)
    struct.pack_into('>I', s, 0xC, (t & ~(7 << 16)) | (KINDS[recipe['kind']] << 16))
    rooms = recipe['rooms']
    n = len(rooms)
    old_rtbl = chunk(chunks, 'RTBL')
    template_rows = read_rtbl(template_dzs, old_rtbl[3], old_rtbl[1]) if old_rtbl else []
    neighbours = {r['room']: [] for r in rooms}
    joined = {r['room']: set() for r in rooms}
    for a, b in [d['rooms'] for d in recipe.get('doors', [])] + [tuple(j) for j in recipe.get('joins', [])]:
        neighbours[a].append(b)
        neighbours[b].append(a)
    for a, b in [tuple(j) for j in recipe.get('joins', [])]:
        joined[a].add(b)
        joined[b].add(a)
    rows = []
    for r in rooms:
        kit = r['kit']['room'] if r['kit']['stage'] == recipe['template'] else -1
        reverb, b2, b3 = template_rows[kit][:3] if 0 <= kit < len(template_rows) else template_rows[0][:3] if template_rows else (0, 0, 0)
        rows.append((reverb, b2, b3, room_entries(r['room'], neighbours[r['room']], joined[r['room']])))
    mult = b''.join(struct.pack('>ffhBB', 0.0, 0.0, 0, r['room'], 0) for r in rooms)
    envr_old = chunk(chunks, 'EnvR')
    specs = [room_light(recipe, r) for r in rooms]
    tables = LightTables(chunks) if any(specs) else None
    sources = {}
    named_base = {}
    envr = b''
    for r, spec in zip(rooms, specs):  # a kit room of another stage is lit by the template's first environment
        kit = r['kit']['room'] if r['kit']['stage'] == recipe['template'] else 0
        e = envr_old[2][8 * kit:8 * kit + 8] if envr_old and kit < envr_old[1] else b''
        if light_env is not None:
            e = light_env
        e = e if len(e) == 8 else bytes(8)
        if isinstance(r.get('light'), str):  # a named light: one row for all its rooms (the first room's, without stage or room)
            e = named_base.setdefault(r['light'], e)
        if spec:
            source = None
            if spec.get('stage'):  # a row of another stage of the game
                st = spec['stage']
                if st not in sources:
                    sc = read_dz((light_stages or {})[st])
                    se = chunk(sc, 'EnvR')
                    require(se and chunk(sc, 'Colo') and chunk(sc, 'Pale'), 'the light stage %s has no light of its own' % st)
                    t = LightTables(sc)
                    sources[st] = (se, (t.colo, t.pale, t.virt))
                se, source = sources[st]
                lr = spec.get('room', 0)
                e = se[2][8 * lr:8 * lr + 8] if lr < se[1] else se[2][:8]
            elif 'room' in spec:  # a row of the stage's own light
                base_envr = chunk(chunks, 'EnvR') if light_dzs is None else le
                lr = spec['room']
                require(base_envr and lr < base_envr[1], 'a light names room %d, which the stage\'s light has no row for' % lr)
                e = base_envr[2][8 * lr:8 * lr + 8]
            e = tables.row(e, source, spec)
        envr += e
    if tables is not None:
        new = {c[0]: c + (0,) for c in tables.chunks() if c[1]}
        chunks = [new.pop(c[0], c) if c[0] in ('Colo', 'Pale', 'Virt') else c for c in chunks] + list(new.values())
    e = recipe['entrance']
    scls = scls_entry(e['stage'], e['point'], e['room'])
    doors = b''
    for d in recipe.get('doors', []):
        a, b = d['rooms']
        x, y, z = d['position']
        doors += struct.pack('>8sI3fhhhH4B', d.get('name', DOOR_MODEL).encode(), d.get('params', 0x0FFFF0FF), x, y, z, a | (b << 6), angle16(d['angle']), -193, 0x00FF,
                             10, 10, 10, 0xFF)  # z -193 = 0xFF3F: no view room, as the game's knob doors
    out = [('STAG', 1, bytes(s)), ('RTBL', n, rtbl(rows)), ('MULT', n, mult), ('EnvR', n, envr), ('SCLS', 1, scls)]
    if doors:
        out.append(('TGDR', len(recipe['doors']), doors))
    map_events = [e['name'] for e in recipe.get('events', []) if e.get('map')]
    for tag, count, data, _ in chunks:
        if tag in WRITTEN or tag in DROPPED:
            continue
        if tag == 'EVNT' and map_events:  # the gates' map events after the template's (an actor's event byte indexes them)
            data = data[:count * stage_events.EVNT_ENTRY] + b''.join(stage_events.evnt_entry(n) for n in map_events)
            count += len(map_events)
            map_events = []
        out.append((tag, count, data))
    if map_events:
        out.append(('EVNT', len(map_events), b''.join(stage_events.evnt_entry(n) for n in map_events)))
    return write_dz(out)


def angle16(degrees):
    v = int(round(degrees * 65536.0 / 360.0)) & 0xFFFF
    return v - 0x10000 if v >= 0x8000 else v


# ---- the room file (room.dzr) -------------------------------------------------------------------------------

def build_dzr(kit_dzr, room, recipe_room):
    kit = read_dz(kit_dzr)
    fili = chunk(kit, 'FILI')
    require(fili and fili[1] >= 1, 'the kit room has no file info (FILI)')
    out = [('FILI', 1, fili[2][:8])]
    lbnk = chunk(kit, 'LBNK')
    if lbnk:
        out.append(('LBNK', lbnk[1], lbnk[2][:lbnk[1]]))
    spawns = b''
    for s in recipe_room['spawns']:
        x, y, z = s['position']
        param = 0xFFFF0000 | (STARTS[s.get('start', 'stand')] << 12) | room
        spawns += struct.pack('>8sI3fhhBBH', b'Link', param, x, y, z, 0, angle16(s.get('angle', 0)), 0xFF, s['point'], 0xFFFF)
    out.append(('PLYR', len(recipe_room['spawns']), spawns))
    exits = recipe_room.get('exits', [])
    if exits:
        out.append(('SCLS', len(exits), b''.join(scls_entry(x['to']['stage'], x['to']['point'], x['to']['room'], x.get('wipe', 0)) for x in exits)))
    lgtv = chunk(kit, 'LGTV')
    vector = recipe_room.get('light_vector') or {}  # the room's light spec's light_* fields (set by build from room_light)
    if vector:
        out.append(('LGTV', 1, light_vector(lgtv[2][:0x1C] if lgtv else None, vector)))
    elif lgtv:
        out.append(('LGTV', lgtv[1], lgtv[2][:0x1C * lgtv[1]]))
    if recipe_room.get('cameras'):  # the camera zones' list and arrows (camera_chunks)
        out += camera_chunks(recipe_room['cameras'])
    actors, paths = actor_paths(recipe_room.get('actors', []))
    if paths:
        out += path_chunks(paths)
    for tag in ('ACTR', 'SCOB', 'TRES'):
        entries = [a for a in actors if a['tag'] == tag and a.get('layer') is None]
        if entries:
            out.append((tag, len(entries), b''.join(actor_entry(a, room) for a in entries)))
    # actors of one layer only (the game's ACT0..ACTb, SCO0..SCOb, TRE0..TREb): the game loads the room's layer chunks of
    # the layer it picks as the stage loads (dComIfG_play_c::getLayerNo: 0 by day, 6:00 to 18:00, 1 by night), and the
    # plain ones always
    for layer in sorted({a['layer'] for a in actors if a.get('layer') is not None}):
        for tag, base in (('ACTR', 'ACT'), ('SCOB', 'SCO'), ('TRES', 'TRE')):
            entries = [a for a in actors if a['tag'] == tag and a.get('layer') == layer]
            if entries:
                out.append((base + LAYER_CHARS[layer], len(entries), b''.join(actor_entry(a, room) for a in entries)))
    return write_dz(out)


# ---- room paths (RPAT, RPPN) ------------------------------------------------------------------------------------

def actor_paths(actors):
    """an actor with a `path` ([[x, y, z, arg3], ...]: the lava's glow, which the game's magma floor reads; a Wizzrobe's
    points; a moving platform's or blade trap's line) gets the room path of its own: its number goes into the parameter
    word's low 16 bits, or into the byte `path_byte` names (3: a Wizzrobe's, d_a_wz; 2: a patrolling Bokoblin's, d_a_bk; 1: a moving platform's, d_a_hmlif;
    0: a blade trap's, d_a_obj_trap). `path_loop` closes the path (the moving platform goes round). Returns the actors
    (copies where changed) and the paths in order, each (points, loop)"""
    out, paths = [], []
    for a in actors:
        if a.get('path'):
            a = dict(a)
            if 'path_byte' in a:  # the number in one parameter byte (a Wizzrobe's byte 3)
                shift = 8 * int(a['path_byte'])
                a['params'] = (int(a['params']) & ~(0xFF << shift) & 0xFFFFFFFF) | (len(paths) << shift)
            else:
                a['params'] = (int(a['params']) & 0xFFFF0000) | len(paths)
            paths.append((a['path'], bool(a.get('path_loop'))))
        out.append(a)
    return out, paths


def path_chunks(paths):
    """the room's path table: RPAT entries (point count, no next path, no switch, its loop flag, the first point's offset
    in RPPN's data) and RPPN points (three argument bytes 0xFF, the fourth, x, y, z), as the game's rooms have them.
    `paths` holds point lists, or (points, loop) pairs"""
    rpat, rppn, n = b'', b'', 0
    for path in paths:
        path, loop = path if isinstance(path, tuple) else (path, False)
        rpat += struct.pack('>HHBBHI', len(path), 0xFFFF, 0xFF, 1 if loop else 0, 0xFFFF, n * 16)
        for x, y, z, arg in path:
            rppn += struct.pack('>4B3f', 0xFF, 0xFF, 0xFF, max(0, min(255, int(arg))), x, y, z)
        n += len(path)
    return [('RPAT', len(paths), rpat), ('RPPN', n, rppn)]


def actor_entry(a, room):
    """an ACTR or TRES entry (0x20 bytes): name, parameters, position, rotation words; a chest's x word is its room.
    A SCOB entry (0x24 bytes) is an ACTR entry and its size: x, y, z in tenths, and a pad byte. Its `scale` is one
    number for all three (a large tree: 1.0 is 10 tenths) or three tenths of its own (the game's lava floor, magma, is
    100 units wide per step)"""
    x, y, z = a['position']
    ax = (a.get('angle_x', 0) & ~0x3F | room) if a['tag'] == 'TRES' else a.get('angle_x', 0)
    body = struct.pack('>8sI3fHhHH', a['name'].encode('ascii'), int(a['params']) & 0xFFFFFFFF, x, y, z, ax & 0xFFFF, angle16(a.get('angle', 0)),
                       a.get('angle_z', 0xFF) & 0xFFFF, 0xFFFF)
    if a['tag'] == 'SCOB':
        sc = a.get('scale', 1.0)
        if isinstance(sc, list):
            body += bytes(sc) + b'\xff'
        else:
            v = max(1, min(255, int(round(sc * 10))))
            body += bytes((v, v, v, 0xFF))
    return body


# ---- collision (room.dzb) ------------------------------------------------------------------------------------

def surface_codes():
    """the raw attribute code per surface: the code that is its own class when there is one, else the first
    code of that class (as the runtime's native_attributes)"""
    conv = gp.ATTRIBUTE_CLASS
    out = []
    for want in SURFACE_CLASS:
        code = want if want < 32 and conv[want] == want else next((c for c in range(32) if conv[c] == want), -1)
        require(code >= 0, 'no attribute code for a surface')
        out.append(code)
    return out


def surface_info(surface, exit_id, camera=NO_CAMERA, attrs=None):
    """the four info words of a triangle: as the port's world-object collision writes them, with the exit and the
    room camera (info word 2 bits 8-15: the entry of the room's camera list, dBgS::GetRoomCamId), and the attributes
    of its material's "surfaces" entry (surface_attrs)"""
    return with_attrs(surface_words(surface, exit_id, camera), attrs)


def surface_words(surface, exit_id, camera):
    code = surface_codes()[surface]
    if surface == LAVA:
        return (LAVA_INFO[0], (LAVA_INFO[1] & ~(0x1F << 16)) | (code << 16), LAVA_INFO[2], LAVA_INFO[3])
    w0 = (0x07FFE0FF & ~0x7E000) | ((exit_id & 0x3F) << 13)
    w1 = 0xFF | (0x100 if surface == CLIMB else 0) | (code << 16) | ((4 << 21) if surface == VOID else 0)
    w3 = 0xED if surface == OBJECTS else 0x10 if surface == HOOKSHOT else 0
    return (w0, w1, with_camera(0xFFFFFFFF, camera), w3)


def with_camera(w2, camera):
    return (w2 & ~0xFF00) | ((camera & 0xFF) << 8)


LEAF = 32


def build_dzb(vertices, triangles, room, cameras=None):
    """vertices [(x,y,z)], triangles [(a, b, c, surface, exit)] -> room.dzb. Groups, as the game's rooms have them:
    0 the room (its number), 1 the ground (child of 0), 2 the ground triangles (child of 1; group info: the room table
    row); then, as the ground's siblings, the swimmable water (3, with the game's water bit, and its triangles, 4) and
    the lava (with the game's lava bit, and its surface's triangles; its bottom, LAVA_DEPTH lower, is ground). The
    game's special-group filters look at the room's children (depth two: dBgW::ChkGrpThrough): there the water and
    lava groups carry their bits, so only water and lava checks see them and ordinary ground checks pass through.
    Each triangle group has its own tree; a triangle's room is its group's grandparent's. cameras: per triangle, the
    entry of the room's camera list its floor switches to (camera_ids; None: none)"""
    lava_tris = [t for t in triangles if t[3] == LAVA]
    lava_points = sorted({v for t in lava_tris for v in t[:3]})
    require(0 < len(triangles) + len(lava_tris) <= MAX_TRIANGLES, 'collision exceeds %d triangles (lava counts twice); a ground model with more visible triangles needs a _col mesh of its own' % MAX_TRIANGLES)
    require(len(vertices) + len(lava_points) <= MAX_VERTICES, 'collision exceeds %d vertices (lava counts twice)' % MAX_VERTICES)
    vertices = list(vertices)
    bottom = {}
    for v in lava_points:
        bottom[v] = len(vertices)
        x, y, z = vertices[v]
        vertices.append(struct.unpack('>3f', struct.pack('>3f', x, y - LAVA_DEPTH, z)))
    has_water = any(t[3] == WATER for t in triangles)
    # the triangle groups: the ground's 2, the water's 4 (under its group 3), the lava's last (under the one before)
    WATER_G, LAVA_G = 4, 6 if has_water else 4
    infos, info_of = [], {}
    tris = []
    for i, t in enumerate(triangles):
        a, b, c, surface, exit_id = t[:5]
        attrs = t[5] if len(t) > 5 and surface not in (WATER, LAVA) else None
        key = (surface, exit_id if surface != LAVA else NO_EXIT, cameras[i] if cameras and surface not in (WATER, LAVA) else NO_CAMERA, attrs)
        if key not in info_of:
            info_of[key] = len(infos)
            infos.append(surface_info(*key))
        tris.append((a, b, c, info_of[key], WATER_G if surface == WATER else LAVA_G if surface == LAVA else 2))
        if surface == LAVA:  # the lava's bottom: ground below the surface
            tris.append((bottom[a], bottom[b], bottom[c], info_of[key], 2))
    ordered = [t for t in tris if t[4] == 2] + ([t for t in tris if t[4] == WATER_G] if has_water else []) + ([t for t in tris if t[4] == LAVA_G] if lava_tris else [])
    normal = sum(1 for t in tris if t[4] == 2)
    water_count = sum(1 for t in tris if has_water and t[4] == WATER_G)
    nodes, blocks = [], []

    def split(first, end, parent):
        nid = len(nodes)
        nodes.append({'parent': parent, 'block': None, 'children': [0xFFFF] * 8})
        if end - first <= LEAF:
            nodes[nid]['block'] = len(blocks)
            blocks.append(first)
            return nid
        pts = [vertices[v] for t in ordered[first:end] for v in t[:3]]
        lo = [min(p[k] for p in pts) for k in range(3)]
        hi = [max(p[k] for p in pts) for k in range(3)]
        axis = max(range(3), key=lambda k: hi[k] - lo[k])
        ordered[first:end] = sorted(ordered[first:end], key=lambda t: sum(vertices[v][axis] for v in t[:3]))
        mid = first + (end - first) // 2
        left = split(first, mid, nid)
        right = split(mid, end, nid)
        nodes[nid]['children'][0] = left
        nodes[nid]['children'][1] = right
        return nid
    ground_tree = split(0, normal, 0xFFFF) if normal else 0xFFFF
    water_tree = split(normal, normal + water_count, 0xFFFF) if water_count else 0xFFFF
    lava_tree = split(normal + water_count, len(ordered), 0xFFFF) if lava_tris else 0xFFFF
    ngroups = 3 + (2 if has_water else 0) + (2 if lava_tris else 0)
    vertex = 0x34
    tri = vertex + len(vertices) * 12
    block = tri + len(ordered) * 10
    node = (block + len(blocks) * 2 + 3) & ~3
    group = node + len(nodes) * 20
    info = group + 52 * ngroups
    name = info + 16 * len(infos)
    names = [b'R%02d_check\0' % room, b'ground\0', b'floor\0'] + ([b'Water\0', b'water\0'] if has_water else []) + \
        ([b'Yogan\0', b'lava\0'] if lava_tris else [])
    out = bytearray(name + sum(len(x) for x in names))
    out += bytes(-len(out) % 4)
    counts = [len(vertices), len(ordered), len(blocks), len(nodes), ngroups, len(infos)]
    offs = [vertex, tri, block, node, group, info]
    for i in range(6):
        struct.pack_into('>II', out, i * 8, counts[i], offs[i])
    for i, p in enumerate(vertices):
        struct.pack_into('>3f', out, vertex + 12 * i, *p)
    for i, t in enumerate(ordered):
        struct.pack_into('>5H', out, tri + 10 * i, *t)
    for i, b in enumerate(blocks):
        struct.pack_into('>H', out, block + 2 * i, b)
    for i, n in enumerate(nodes):
        leaf = n['block'] is not None
        struct.pack_into('>HH', out, node + 20 * i, 1 if leaf else 0, n['parent'])
        kids = [n['block']] + [0xFFFF] * 7 if leaf else n['children']
        struct.pack_into('>8H', out, node + 20 * i + 4, *kids)
    at = name
    for gi in range(ngroups):
        g = group + 52 * gi
        struct.pack_into('>I', out, g, at)
        out[at:at + len(names[gi])] = names[gi]
        at += len(names[gi])
        struct.pack_into('>3f', out, g + 4, 1.0, 1.0, 1.0)
        struct.pack_into('>H', out, g + 0x16, 0xFFFF)
        top_water, top_lava = (3 if has_water else None), (LAVA_G - 1 if lava_tris else None)
        if gi == 0:    # the room: no parent, child 1, the room number
            struct.pack_into('>HHHHHHI', out, g + 0x24, 0xFFFF, 0xFFFF, 1, room, 0, 0xFFFF, 0)
        elif gi == 1:  # the ground: parent 0, child 2, sibling the water's group (or the lava's)
            nxt = top_water if top_water is not None else top_lava if top_lava is not None else 0xFFFF
            struct.pack_into('>HHHHHHI', out, g + 0x24, 0, nxt, 2, 0xFFFF, 0, 0xFFFF, 0)
        elif gi == 2:  # the ground triangles: parent 1, the tree, the room table row
            struct.pack_into('>HHHHHHI', out, g + 0x24, 1, 0xFFFF, 0xFFFF, 0xFFFF, 0, ground_tree, room)
        elif gi == top_water:  # the water: parent 0 (depth two), the game's water bit; sibling the lava's group
            struct.pack_into('>HHHHHHI', out, g + 0x24, 0, top_lava if top_lava is not None else 0xFFFF, gi + 1, 0xFFFF, 0, 0xFFFF, room | 0x100)
        elif gi == WATER_G and has_water:  # the swimmable water's triangles
            struct.pack_into('>HHHHHHI', out, g + 0x24, gi - 1, 0xFFFF, 0xFFFF, 0xFFFF, 0, water_tree, room | 0x100)
        elif gi == top_lava:   # the lava: parent 0 (depth two), the game's lava bit
            struct.pack_into('>HHHHHHI', out, g + 0x24, 0, 0xFFFF, gi + 1, 0xFFFF, 0, 0xFFFF, room | LAVA_GROUP)
        else:          # the lava's surface
            struct.pack_into('>HHHHHHI', out, g + 0x24, gi - 1, 0xFFFF, 0xFFFF, 0xFFFF, 0, lava_tree, room | LAVA_GROUP)
    for i, inf in enumerate(infos):
        struct.pack_into('>4I', out, info + 16 * i, *inf)
    return bytes(out)


def read_dzb_summary(d):
    """(groups [(name, parent, child, room, info)], triangles [(group, exit)]) of a room.dzb (tests, checks)"""
    nv, ov, nt, ot, nb, ob, nn, on, ng, og, ni, oi = struct.unpack_from('>12I', d, 0)
    groups = []
    for i in range(ng):
        g = og + 52 * i
        no, = struct.unpack_from('>I', d, g)
        parent, sibling, child, room, _, tree, inf = struct.unpack_from('>HHHHHHI', d, g + 0x24)
        groups.append((d[no:d.index(b'\0', no)].decode(), parent, child, room, inf))
    infos = [struct.unpack_from('>4I', d, oi + 16 * i) for i in range(ni)]
    tris = []
    for i in range(nt):
        a, b, c, inf, grp = struct.unpack_from('>5H', d, ot + 10 * i)
        tris.append((grp, (infos[inf][0] >> 13) & 0x3F))
    return groups, tris


# ---- the package's ground model (GLB) -------------------------------------------------------------------------

def _matrix(node):
    if 'matrix' in node:
        m = node['matrix']
        require(len(m) == 16 and all(isinstance(v, (int, float)) and math.isfinite(v) for v in m), 'invalid node matrix')
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = node.get('translation', [0, 0, 0])
    q = node.get('rotation', [0, 0, 0, 1])
    s = node.get('scale', [1, 1, 1])
    require(all(isinstance(v, (int, float)) and math.isfinite(v) for v in list(t) + list(q) + list(s)), 'invalid node transform')
    x, y, z, w = q
    r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[r[i][0] * s[0], r[i][1] * s[1], r[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]


def _mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def read_glb(path):
    """the GLB's triangle primitives in game units (GLB metres x 100, node transforms applied):
    [{'collision': bool, 'material': name, 'positions', 'normals', 'uvs', 'colors', 'triangles'}]. A mesh or
    node whose name ends in _col is collision only; the others are drawn (and are the collision when the
    file has no _col mesh)."""
    require(os.path.getsize(path) <= MAX_GLB, 'the ground model is larger than 16 MiB')
    with open(path, 'rb') as f:
        b = f.read()
    require(len(b) >= 28 and b[:4] == b'glTF' and struct.unpack_from('<I', b, 4)[0] == 2, 'the ground model is not a GLB (glTF 2.0) file')
    jlen, kind = struct.unpack_from('<I4s', b, 12)
    require(kind == b'JSON' and 20 + jlen <= len(b), 'invalid GLB JSON chunk')
    doc = json.loads(b[20:20 + jlen])
    binary = b''
    if 20 + jlen + 8 <= len(b):
        blen, kind = struct.unpack_from('<I4s', b, 20 + jlen)
        require(kind == b'BIN\0' and 28 + jlen + blen <= len(b), 'invalid GLB BIN chunk')
        binary = b[28 + jlen:28 + jlen + blen]
    require(not doc.get('extensionsRequired') and not doc.get('skins'), 'the ground model may not use skinning or required extensions')
    materials = [m.get('name', '') for m in doc.get('materials', [])]

    def acc(i, kinds):
        a = doc['accessors'][i]
        require('sparse' not in a and a['type'] in kinds, 'unsupported GLB accessor')
        v = doc['bufferViews'][a['bufferView']]
        n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        fmt = {5126: 'f', 5125: 'I', 5123: 'H', 5121: 'B'}[a['componentType']]
        size = struct.calcsize('<' + fmt)
        stride = v.get('byteStride', n * size)
        o = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        count = a['count']
        require(count <= 4 * MAX_TRIANGLES * 3 and o + (count - 1) * stride + n * size <= len(binary), 'GLB accessor outside the file')
        scale = {'f': 1.0, 'I': 1.0, 'H': 65535.0 if a.get('normalized') else 1.0, 'B': 255.0 if a.get('normalized') else 1.0}[fmt]
        item = struct.Struct('<%d%s' % (n, fmt))
        if stride == item.size:  # tightly packed (the usual): one pass over the bytes
            values = list(item.iter_unpack(binary[o:o + count * stride]))
        else:
            values = [item.unpack_from(binary, o + k * stride) for k in range(count)]
        if fmt == 'f':
            total = sum(map(sum, values))
            if not math.isfinite(total):  # (a sum this large of finite values can't be: one of them isn't)
                require(all(math.isfinite(x) for t in values for x in t), 'non-finite GLB value')
        if scale != 1.0:
            return [tuple(x / scale for x in t) for t in values]
        return values if n > 1 else [t[0] for t in values]
    nodes = doc.get('nodes', [])
    out = []
    seen = set()

    def visit(index, parent, depth):
        require(depth < 32 and index not in seen and index < len(nodes), 'invalid GLB node tree')
        seen.add(index)
        node = nodes[index]
        m = _mul(parent, _matrix(node))
        if 'mesh' in node:
            mesh = doc['meshes'][node['mesh']]
            col = str(node.get('name', '')).endswith('_col') or str(mesh.get('name', '')).endswith('_col')
            normal_m = [[m[i][j] for j in range(3)] for i in range(3)]
            for p in mesh['primitives']:
                require(p.get('mode', 4) == 4, 'the ground model has primitives that are not triangles')
                at = p['attributes']
                pos = acc(at['POSITION'], ('VEC3',))
                nrm = acc(at['NORMAL'], ('VEC3',)) if 'NORMAL' in at else None
                uv = acc(at['TEXCOORD_0'], ('VEC2',)) if 'TEXCOORD_0' in at else [(0.0, 0.0)] * len(pos)
                col0 = acc(at['COLOR_0'], ('VEC3', 'VEC4')) if 'COLOR_0' in at else None
                idx = acc(p['indices'], ('SCALAR',)) if 'indices' in p else list(range(len(pos)))
                require(len(idx) % 3 == 0 and all(i < len(pos) for i in idx), 'invalid GLB triangle indices')
                # (written out: the same sums in the same order as sum(), "0.0 +" first as sum's int 0, so the same bits)
                (a0, a1, a2, a3), (b0, b1, b2, b3), (c0, c1, c2, c3) = m[0], m[1], m[2]
                placed = [(100.0 * (0.0 + a0 * x + a1 * y + a2 * z + a3), 100.0 * (0.0 + b0 * x + b1 * y + b2 * z + b3),
                           100.0 * (0.0 + c0 * x + c1 * y + c2 * z + c3)) for x, y, z in pos]
                if nrm:
                    nn = []
                    (n00, n01, n02), (n10, n11, n12), (n20, n21, n22) = normal_m
                    for x, y, z in nrm:
                        w0, w1, w2 = 0.0 + n00 * x + n01 * y + n02 * z, 0.0 + n10 * x + n11 * y + n12 * z, 0.0 + n20 * x + n21 * y + n22 * z
                        ln = math.sqrt(0.0 + w0 * w0 + w1 * w1 + w2 * w2) or 1.0
                        nn.append((w0 / ln, w1 / ln, w2 / ln))
                else:
                    nn = None
                tris = [tuple(idx[k:k + 3]) for k in range(0, len(idx), 3)]
                det = (normal_m[0][0] * (normal_m[1][1] * normal_m[2][2] - normal_m[1][2] * normal_m[2][1]) -
                       normal_m[0][1] * (normal_m[1][0] * normal_m[2][2] - normal_m[1][2] * normal_m[2][0]) +
                       normal_m[0][2] * (normal_m[1][0] * normal_m[2][1] - normal_m[1][1] * normal_m[2][0]))
                if det < 0:
                    tris = [(a, c, b) for a, b, c in tris]
                if nn is None:
                    nn = face_normals(placed, tris)
                mi = p.get('material')
                out.append({'collision': col, 'material': materials[mi] if mi is not None and mi < len(materials) else '',
                            'positions': placed, 'normals': nn, 'uvs': [tuple(u) for u in uv],
                            'colors': [tuple(c) + (1.0,) * (4 - len(c)) for c in col0] if col0 else None, 'triangles': tris})
        for child in node.get('children', []):
            visit(child, m, depth + 1)
    scene = doc.get('scenes', [{}])[doc.get('scene', 0)] if doc.get('scenes') else {'nodes': list(range(len(nodes)))}
    identity = [[1 if i == j else 0 for j in range(4)] for i in range(4)]
    for root in scene.get('nodes', []):
        visit(root, identity, 0)
    require(any(not p['collision'] for p in out), 'the ground model has no visible mesh')
    for p in out:
        reach = max((max(map(abs, v)) for v in p['positions']), default=0.0)
        require(reach <= MAX_EXTENT, 'the ground model reaches farther than %d units from the room origin' % MAX_EXTENT)
    return out


def face_normals(pos, tris):
    acc = [[0.0, 0.0, 0.0] for _ in pos]
    for a, b, c in tris:
        u = [pos[b][k] - pos[a][k] for k in range(3)]
        v = [pos[c][k] - pos[a][k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        for i in (a, b, c):
            for k in range(3):
                acc[i][k] += n[k]
    out = []
    for n in acc:
        ln = math.sqrt(sum(x * x for x in n)) or 1.0
        out.append(tuple(x / ln for x in n) if any(n) else (0.0, 1.0, 0.0))
    return out


def collision_from(prims, exits, surfaces=None):
    """welded collision vertices and triangles (a, b, c, surface, exit, attributes) of the GLB, and how many floor
    triangles each exit box took. surfaces: the room's "surfaces", the game's collision attributes per material name"""
    surfaces = surfaces or {}
    sources = [p for p in prims if p['collision']] or [p for p in prims if not p['collision']]
    named = {p['material'] for p in sources}
    for k in surfaces:
        require(k in named, 'surfaces names "%s", a material the ground model\'s collision doesn\'t have (%s)' % (k, ', '.join(sorted(n for n in named if n)) or 'none'))
    vertices, welded, triangles = [], {}, []
    taken = [0] * len(exits)
    for p in sources:
        name = p['material']
        if p['collision'] or name.startswith('col_'):
            require(name in SURFACES, 'unknown collision material "%s" (col_stone, col_grass, ...)' % name)
        surface = SURFACES.index(name) if name in SURFACES else 0
        require(name not in surfaces or surface not in (WATER, LAVA), 'surfaces: "%s" is water or lava, which has the game\'s own attributes' % name)
        attrs = surface_attrs(surfaces.get(name))
        remap = []
        for v in p['positions']:
            v = struct.unpack('>3f', struct.pack('>3f', *v))
            if v not in welded:
                welded[v] = len(vertices)
                vertices.append(v)
            remap.append(welded[v])
        for a, b, c in p['triangles']:
            a, b, c = remap[a], remap[b], remap[c]
            if len({a, b, c}) < 3:
                continue
            pa, pb, pc = vertices[a], vertices[b], vertices[c]
            u = [pb[k] - pa[k] for k in range(3)]
            v = [pc[k] - pa[k] for k in range(3)]
            n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            ln = math.sqrt(sum(x * x for x in n))
            if ln < 1e-6:
                continue
            exit_id = NO_EXIT
            if n[1] / ln > 0.5 and surface not in (WATER, LAVA):  # a floor: the exit boxes it lies in
                centre = [(pa[k] + pb[k] + pc[k]) / 3 for k in range(3)]
                for k, x in enumerate(exits):
                    if all(x['min'][j] <= centre[j] <= x['max'][j] for j in range(3)):
                        exit_id = k
                        taken[k] += 1
                        break
            triangles.append((a, b, c, surface, exit_id, attrs))
    require(len(vertices) <= MAX_VERTICES, 'the ground collision has more than %d vertices' % MAX_VERTICES)
    return vertices, triangles, taken


# ---- camera zones (docs/mod-stages.md "Camera zones") ---------------------------------------------------------------
# The game's own camera areas: a room's camera list (RCAM: a camera type by name, the arrow it uses, a field of view and a
# blend time) and its arrows (RARO: a position and angles), and floor triangles whose info word 2 names an entry of the
# list (bits 8-15). While the ground under Link is such a triangle, the camera takes that entry's type and arrow
# (dCamera_c::GetCameraTypeFromMapToolID, d_camera_bg.cpp mRoomMapToolCameraIdx); off it, the stage's own camera again.

def camera_shots(zones):
    """the room's camera list in order: [(zone index, shot)]"""
    return [(k, shot) for k, z in enumerate(zones) for shot in z['shots']]


def camera_of(centre, zones, first):
    """the camera list entry of a floor triangle with this centre: the first zone whose box holds it, and of its shots
    the one whose "at" (where Link stands for it) is nearest; (entry, zone) or (NO_CAMERA, None)"""
    for k, z in enumerate(zones):
        if all(z['min'][j] <= centre[j] <= z['max'][j] for j in range(3)):
            shots = z['shots']
            best = 0
            if len(shots) > 1:
                best = min(range(len(shots)), key=lambda i: sum((shots[i]['at'][j] - centre[j]) ** 2 for j in range(3)))
            return first[k] + best, k
    return NO_CAMERA, None


def camera_ids(vertices, triangles, zones):
    """per triangle the camera list entry its floor switches to (NO_CAMERA none), and how many triangles each zone took.
    Upward-facing triangles count (the camera reads the ground under Link's head, steep stair ramps included); water
    and lava keep the game's camera (the swim camera reads another word)"""
    first, n = [], 0
    for z in zones:
        first.append(n)
        n += len(z['shots'])
    out, taken = [], [0] * len(zones)
    for t in triangles:
        cam = NO_CAMERA
        if zones and t[3] not in (WATER, LAVA):
            pa, pb, pc = (vertices[i] for i in t[:3])
            u = [pb[k] - pa[k] for k in range(3)]
            v = [pc[k] - pa[k] for k in range(3)]
            if u[2] * v[0] - u[0] * v[2] > 1e-6:  # the normal's y: upward
                cam, k = camera_of([(pa[j] + pb[j] + pc[j]) / 3 for j in range(3)], zones, first)
                if k is not None:
                    taken[k] += 1
        out.append(cam)
    return out, taken


def camera_chunks(zones):
    """the room's RCAM and RARO chunks: one camera list entry per shot (type name, its arrow or 0xFF, field of view in
    degrees or 0xFF the type's own, blend frames or 0xFF the type's own) and an arrow per shot that has an eye or a
    middle (position, angles x (down) and y (towards +z 0, +x 90) in the game's 16-bit units)"""
    rcam, raro, arrows = b'', b'', 0
    for _, shot in camera_shots(zones):
        arrow = NO_CAMERA
        if 'eye' in shot:
            ax, ay = shot.get('angle', [0, 0])
            raro += struct.pack('>3f3hh', *shot['eye'], angle16(ax), angle16(ay), 0, -1)
            arrow = arrows
            arrows += 1
        rcam += struct.pack('>16s4B', shot['type'].encode('ascii'), arrow, 0xFF, int(shot.get('fov', 0xFF)), int(shot.get('frames', 0xFF)))
    out = [('RCAM', len(camera_shots(zones)), rcam)]
    if arrows:
        out.append(('RARO', arrows, raro))
    return out


# ---- water that moves (docs/mod-stages.md "Water that drains and fills") ------------------------------------------

WATER_MODEL = 'model1'   # the kit's water layer (the sea materials): the room's BG model 1, which the port moves
WATER_SLOT = 1           # daBg_c's model 1 (d_a_bg.cpp): the port moves this model with the water's level
WATER_WITH_SLOT = 2      # the extra materials marked "with_water" (a light layer on the water): their own model 2, moved too
WATER_TRAVEL = (10.0, 5000.0)  # mod_stages_water.h kWaterTravelMin, kWaterTravelMax


def separate_water(vertices, triangles):
    """the col_water triangles with vertices of their own: the port moves the water's vertices with its level (a vertex a
    wall or floor shares would drag that along). Returns (vertices, triangles); the others keep theirs"""
    others = {i for t in triangles if t[3] != WATER for i in t[:3]}
    vertices, own, out = list(vertices), {}, []
    for t in triangles:
        if t[3] == WATER:
            new = []
            for i in t[:3]:
                if i in others:
                    if i not in own:
                        own[i] = len(vertices)
                        vertices.append(vertices[i])
                    i = own[i]
                new.append(i)
            t = (new[0], new[1], new[2]) + tuple(t[3:])
        out.append(t)
    return vertices, out


def water_facts(vertices, triangles, room, level):
    """a room's moving water: its modelled height (the col_water faces' top), where it goes and how far; the checks"""
    points = {i for t in triangles if t[3] == WATER for i in t[:3]}
    require(points, 'room %d: "water" moves the room\'s col_water faces, and its ground model has none' % room)
    top = max(vertices[i][1] for i in points)
    travel = level - top
    require(WATER_TRAVEL[0] <= abs(travel) <= WATER_TRAVEL[1], 'room %d: the water\'s level %g is %g units from its modelled height %g (its col_water): '
            'it moves %g to %g units' % (room, level, abs(travel), round(top, 1), WATER_TRAVEL[0], WATER_TRAVEL[1]))
    return {'height': round(top, 1), 'level': level, 'travel': round(travel, 1), 'triangles': sum(1 for t in triangles if t[3] == WATER),
            'vertices': len(points)}


# ---- the walls behind sealed doors --------------------------------------------------------------------------

SEALED_SWITCH = 0xBF  # mod_stages_puzzle.h kNeverSwitch: the switch of a sealed door's bars (never on)
DOOR_WALL = (320.0, 320.0)  # the invisible wall's width and height: the game's 3 x 3 m door and a margin


def sealed(d):
    """a sealed door: the knob door with stop bars on a switch that never comes on and no back bars"""
    params = d.get('params', 0x0FFFF0FF)
    return d.get('name', DOOR_MODEL) == 'door10' and (params >> 8) & 0xF == 0 and params & 0xFF == SEALED_SWITCH and (params >> 20) & 0xFF == 0xFF


# The game's door collision (the template's door10.dzb and door20.dzb; Cave01, M_NewD2, kindan, Siren and GTower have
# the same shapes): a slab round the door's plane, the knob door 3 m wide and 3 m high (local x -150..150, y 0..300, z
# -50..50; GTower's z -30..30), the boss door 5 x 5 m (x -250..250, z -30..30), with a front face (+z), a back face
# (-z) and a bottom, but no sides. Link sliding along the wall into a closed door's end enters the slab from its open
# side, where neither face stops him, and leaves it through the back face's back: past the bars (dungeon-design slice
# A: c1, c2, f1, f2). The builder gives every door the two missing sides (the jambs), both faces, a little deeper than
# the slab; they stand at the doorway's edges, so an open door's passage between them stays free.
DOOR_SIZE = {'door10': (150.0, 300.0), 'door20': (250.0, 500.0)}  # half width, height
JAMB_DEPTH = 60.0


def door_jambs(vertices, triangles, doors, room):
    """the two side faces of each door of the room (its front or back room), as collision: returns how many doors"""
    added = 0
    wall = SURFACES.index('col_wall')
    for d in doors:
        if room not in d['rooms']:
            continue
        x, y, z = d['position']
        half, height = DOOR_SIZE[d.get('name', DOOR_MODEL)]
        a = math.radians(d.get('angle', 0))
        rx, rz = math.cos(a), -math.sin(a)  # the door's local x
        fx, fz = math.sin(a), math.cos(a)   # its local z (its facing)
        for side in (-half, half):
            cx, cz = x + rx * side, z + rz * side
            corners = [(cx - fx * JAMB_DEPTH, y - 20, cz - fz * JAMB_DEPTH), (cx + fx * JAMB_DEPTH, y - 20, cz + fz * JAMB_DEPTH),
                       (cx + fx * JAMB_DEPTH, y + height, cz + fz * JAMB_DEPTH), (cx - fx * JAMB_DEPTH, y + height, cz - fz * JAMB_DEPTH)]
            base = len(vertices)
            vertices.extend(struct.unpack('>3f', struct.pack('>3f', *c)) for c in corners)
            for t in ((0, 1, 2), (0, 2, 3), (0, 2, 1), (0, 3, 2)):
                triangles.append((base + t[0], base + t[1], base + t[2], wall, NO_EXIT))
        added += 1
    return added


def door_walls(vertices, triangles, doors, room):
    """an invisible wall, both faces collidable, in the plane of each sealed door of the room: Link at speed (sliding on
    ice, running along the wall) slipped past the bars of a sealed door in play (dungeon-design slice A: c1, c2, f1,
    f2); the wall stops him as the bars of a shutter or a key door stop a walk. Returns how many walls it added"""
    added = 0
    for d in doors:
        if room not in d['rooms'] or not sealed(d):
            continue
        x, y, z = d['position']
        a = math.radians(d.get('angle', 0))
        rx, rz = math.cos(a), -math.sin(a)  # along the door (its facing is (sin a, cos a))
        w, h = DOOR_WALL[0] / 2, DOOR_WALL[1]
        corners = [(x - rx * w, y - 20, z - rz * w), (x + rx * w, y - 20, z + rz * w), (x + rx * w, y + h, z + rz * w), (x - rx * w, y + h, z - rz * w)]
        base = len(vertices)
        vertices.extend(struct.unpack('>3f', struct.pack('>3f', *c)) for c in corners)
        wall = SURFACES.index('col_wall')
        for t in ((0, 1, 2), (0, 2, 3), (0, 2, 1), (0, 3, 2)):  # both faces
            triangles.append((base + t[0], base + t[1], base + t[2], wall, NO_EXIT))
        added += 1
    return added


# ---- a kit room's own collision ------------------------------------------------------------------------------

def kit_collision(dzb, room, exits, cameras=()):
    """the kit room's room.dzb for room `room` of the new stage: every group's room number and room table row
    are the new room's, the game's exits and room cameras are gone (they lead to the game's places and name the kit
    room's camera list), the floor triangles in the exit boxes take the stage's exits and those in the camera zones
    the zones' cameras (camera_ids). Returns (dzb, triangles each exit took, triangles each camera zone took)."""
    nv, ov, nt, ot, nb, ob, nn, on, ng, og, ni, oi = struct.unpack_from('>12I', dzb, 0)
    verts = [struct.unpack_from('>3f', dzb, ov + 12 * i) for i in range(nv)]
    tris = [list(struct.unpack_from('>5H', dzb, ot + 10 * i)) for i in range(nt)]
    infos = [list(struct.unpack_from('>4I', dzb, oi + 16 * i)) for i in range(ni)]
    for inf in infos:
        inf[0] = (inf[0] & ~0x7E000) | (NO_EXIT << 13)
        inf[2] = with_camera(inf[2], NO_CAMERA)
    groups = []
    for i in range(ng):
        g = bytearray(dzb[og + 52 * i:og + 52 * i + 52])
        no, = struct.unpack_from('>I', g, 0)
        name = dzb[no:dzb.index(b'\0', no) + 1]
        rm, = struct.unpack_from('>H', g, 0x2A)
        if rm != 0xFFFF:
            struct.pack_into('>H', g, 0x2A, room)
        inf, = struct.unpack_from('>I', g, 0x30)
        struct.pack_into('>I', g, 0x30, (inf & ~0xFF) | room)
        groups.append((g, name))
    taken = [0] * len(exits)
    extra = {}
    cams, cam_taken = camera_ids(verts, [(a, b, c, 0) for a, b, c, *_ in tris], list(cameras))
    for t, cam in zip(tris, cams):
        pa, pb, pc = verts[t[0]], verts[t[1]], verts[t[2]]
        u = [pb[k] - pa[k] for k in range(3)]
        v = [pc[k] - pa[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        ln = math.sqrt(sum(x * x for x in n))
        exit_id = NO_EXIT
        if ln >= 1e-6 and n[1] / ln > 0.5:
            centre = [(pa[k] + pb[k] + pc[k]) / 3 for k in range(3)]
            for k, x in enumerate(exits):
                if all(x['min'][j] <= centre[j] <= x['max'][j] for j in range(3)):
                    exit_id = k
                    taken[k] += 1
                    break
        if exit_id == NO_EXIT and cam == NO_CAMERA:
            continue
        key = (t[3], exit_id, cam)
        if key not in extra:
            extra[key] = len(infos)
            w = list(infos[t[3]])
            w[0] = (w[0] & ~0x7E000) | (exit_id << 13)
            w[2] = with_camera(w[2], cam)
            infos.append(w)
        t[3] = extra[key]
    # the same layout, the info table grown and the names after it
    head = bytearray(dzb[:og])
    body = bytearray(head)
    for i, t in enumerate(tris):
        struct.pack_into('>5H', body, ot + 10 * i, *t)
    group_at = len(body)
    body += bytes(52 * ng)
    info_at = len(body)
    for inf in infos:
        body += struct.pack('>4I', *inf)
    for i, (g, name) in enumerate(groups):
        struct.pack_into('>I', g, 0, len(body))
        body[group_at + 52 * i:group_at + 52 * i + 52] = g
        body += name
    body += bytes(-len(body) % 4)
    struct.pack_into('>12I', body, 0, nv, ov, nt, ot, nb, ob, nn, on, ng, group_at, len(infos), info_at)
    return bytes(body), taken, cam_taken


# ---- the map (the port draws a stage's dungeon map from these; nothing of it goes to the game) -------------

MAP_MAX = 512  # pixels per side of a room's picture


def floor_triangles(dzb):
    """the floors of a room.dzb: [(a, b, c) positions] of the triangles facing up (not swimmable water)"""
    nv, ov, nt, ot, nb, ob, nn, on, ng, og, ni, oi = struct.unpack_from('>12I', dzb, 0)
    verts = [struct.unpack_from('>3f', dzb, ov + 12 * i) for i in range(nv)]
    water = set()
    for i in range(ng):
        inf, = struct.unpack_from('>I', dzb, og + 52 * i + 0x30)
        if inf & (0x100 | LAVA_GROUP):  # swimmable water and the lava's surface are no floor
            water.add(i)
    out = []
    for i in range(nt):
        a, b, c, inf, grp = struct.unpack_from('>5H', dzb, ot + 10 * i)
        if grp in water:
            continue
        pa, pb, pc = verts[a], verts[b], verts[c]
        u = [pb[k] - pa[k] for k in range(3)]
        v = [pc[k] - pa[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        ln = math.sqrt(sum(x * x for x in n))
        if ln > 1e-6 and n[1] / ln > 0.5:
            out.append((pa, pb, pc))
    return out


def floor_below(tris, x, y, z):
    """the height of the floor at (x, z) closest below y + 150 (a spawn a little above or in the floor stands on
    it), or None"""
    best = None
    for pa, pb, pc in tris:
        area = (pb[0] - pa[0]) * (pc[2] - pa[2]) - (pb[2] - pa[2]) * (pc[0] - pa[0])
        if abs(area) < 1e-9:
            continue
        w0 = (pb[0] - pa[0]) * (z - pa[2]) - (pb[2] - pa[2]) * (x - pa[0])
        w1 = (pc[0] - pb[0]) * (z - pb[2]) - (pc[2] - pb[2]) * (x - pb[0])
        w2 = (pa[0] - pc[0]) * (z - pc[2]) - (pa[2] - pc[2]) * (x - pc[0])
        if not ((w0 >= 0 and w1 >= 0 and w2 >= 0) or (w0 <= 0 and w1 <= 0 and w2 <= 0)):
            continue
        h = (w1 * pa[1] + w2 * pb[1] + w0 * pc[1]) / area
        if h <= y + 150 and (best is None or h > best):
            best = h
    return best


def snap_spawns(room, floors):
    """each spawn stands on the floor below it (the recipe's spawns are changed in place); notes for the ones moved
    or standing on nothing"""
    notes = []
    for s in room['spawns']:
        x, y, z = s['position']
        h = floor_below(floors, x, y, z)
        if h is None and s.get('start') == 'door':
            # in the doorway: the game finds the door within 10 units of the spawn, so it stays there
            notes.append('spawn %d of room %d: no floor under its doorway (the door\'s place): it stays there' % (s['point'], room['room']))
            continue
        if h is None:
            # the nearest floor instead (the middle of the floor triangle nearest in the plan)
            best = None
            for t in floors:
                cx, cy, cz = [sum(p[k] for p in t) / 3 for k in range(3)]
                d = (cx - x) ** 2 + (cz - z) ** 2
                if best is None or d < best[0]:
                    best = (d, cx, cy, cz)
            if best is None:
                notes.append('spawn %d of room %d: the room has no floor' % (s['point'], room['room']))
                continue
            s['position'] = [best[1], best[2], best[3]]
            notes.append('spawn %d of room %d had no floor below it: moved to the nearest floor (%.0f, %.0f, %.0f)' % (s['point'], room['room'], best[1], best[2], best[3]))
        elif abs(h - y) > 1:
            notes.append('spawn %d of room %d moved onto the floor (y %.0f -> %.0f)' % (s['point'], room['room'], y, h))
            s['position'] = [x, h, z]
    return notes


def room_map(tris, units):
    """a room's floor seen from above: (x0, z0, width, height, RGBA rows) at `units` game units per pixel, north
    (-z) up. Grey, lighter the higher the floor (a pit or a lava basin shows darker than the walkways), with a
    dark edge where the floor ends or steps by more than 60 units; the port tints it."""
    if not tris:
        return None
    xs = [p[0] for t in tris for p in t]
    zs = [p[2] for t in tris for p in t]
    x0, z0 = min(xs) - units, min(zs) - units
    w = min(MAP_MAX, int(math.ceil((max(xs) + units - x0) / units)))
    h = min(MAP_MAX, int(math.ceil((max(zs) + units - z0) / units)))
    top = [None] * (w * h)
    for pa, pb, pc in tris:
        ax, az = (pa[0] - x0) / units, (pa[2] - z0) / units
        bx, bz = (pb[0] - x0) / units, (pb[2] - z0) / units
        cx, cz = (pc[0] - x0) / units, (pc[2] - z0) / units
        area = (bx - ax) * (cz - az) - (bz - az) * (cx - ax)
        if abs(area) < 1e-9:
            continue
        for py in range(max(0, int(min(az, bz, cz))), min(h, int(max(az, bz, cz)) + 1)):
            for px in range(max(0, int(min(ax, bx, cx))), min(w, int(max(ax, bx, cx)) + 1)):
                qx, qz = px + 0.5, py + 0.5
                w0 = (bx - ax) * (qz - az) - (bz - az) * (qx - ax)
                w1 = (cx - bx) * (qz - bz) - (cz - bz) * (qx - bx)
                w2 = (ax - cx) * (qz - cz) - (az - cz) * (qx - cx)
                if (w0 >= 0 and w1 >= 0 and w2 >= 0) or (w0 <= 0 and w1 <= 0 and w2 <= 0):
                    # the floor's height there (barycentric)
                    y = (w1 * pa[1] + w2 * pb[1] + w0 * pc[1]) / area  # w1, w2, w0: the weights of a, b, c
                    k = py * w + px
                    if top[k] is None or y > top[k]:
                        top[k] = y
    heights = [v for v in top if v is not None]
    if not heights:  # no floor to see from above (a room whose collision holds only walls, or edge-on triangles)
        return None
    lo, hi = min(heights), max(heights)
    rows = bytearray()
    for y in range(h):
        rows.append(0)  # PNG filter: none
        for x in range(w):
            v = top[y * w + x]
            if v is None:
                rows += b'\0\0\0\0'
                continue
            edge = False
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                n = top[(y + dy) * w + x + dx] if 0 <= x + dx < w and 0 <= y + dy < h else None
                if n is None or n < v - 60:
                    edge = True
            g = 0x60 if edge else int(0x90 + 0x6F * ((v - lo) / (hi - lo) if hi > lo else 1.0))
            rows += bytes((g, g, g, 0xFF))
    return x0, z0, w, h, bytes(rows)


def png(width, height, rows):
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body) & 0xFFFFFFFF)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


# ---- the room archive (graft) --------------------------------------------------------------------------------

def replace_embedded(bfres, name, body):
    f = base.Bfres(bfres)
    group = f.rel(0x20 + 4 * 11)
    for n, at in f.dict(group):
        if n == name:
            f.set_rel(at, f.append(body, 0x20))
            f.put('I', at + 4, len(body))
            f.append(b'', 0x1000)
            f.put('I', 0xC, len(f.b))
            return bytes(f.b)
    raise BuildError('the kit room has no embedded ' + name)


def embedded_files(src):
    group = src.rel(0x20 + 4 * 11)
    out = {}
    for n, at in src.dict(group) if group else []:
        out[n] = bytes(src.b[src.rel(at):src.rel(at) + src.u32(at + 4)])
    return out


# ---- packed pictures ---------------------------------------------------------------------------------------
# A room's "packed_textures" are stored as the game stores its own: BC1 (BC3 with transparent parts), every smaller size,
# in the game's tiling, about an eighth (a quarter) of the uncompressed picture. The port does the packing
# (runtime/src/mods/picture_packer.h): build() answers {"ok": false, "pack": [...]} with the pictures it misses in
# <out>/.pictures, the port writes them there and runs the builder again.

PACKER_VERSION = 1
PACKED_FORMATS = {0x31: 'BC1', 0x33: 'BC3', 0x431: 'BC1 sRGB', 0x433: 'BC3 sRGB'}


class Packed:
    """one packed picture (picture_packer::file): the surface's numbers, its data and what packing cost it"""
    HEADER = struct.Struct('<4s9I13I2I3fI')

    def __init__(self, data):
        require(len(data) >= self.HEADER.size, 'a packed picture is cut short')
        v = self.HEADER.unpack_from(data)
        self.version, self.width, self.height, self.format, self.levels, self.tile_mode, self.swizzle, self.alignment, self.pitch = v[1:10]
        self.mip_offsets = v[10:23]
        image, mips = v[23:25]
        self.psnr, self.texel, self.block, visible = v[25:]
        self.visible = bool(visible)
        require(v[0] == b'WMPX' and self.version == PACKER_VERSION and self.format in PACKED_FORMATS and picture_size_ok(self.width, self.height, True) and
                1 <= self.levels <= 13 and self.tile_mode == 4 and len(data) == self.HEADER.size + image + mips, 'a packed picture is damaged')
        self.image = data[self.HEADER.size:self.HEADER.size + image]
        self.mips = data[self.HEADER.size + image:]


def packed_name(body, srgb):
    return '%s-%d-%s.wmpx' % (hashlib.sha256(body).hexdigest(), PACKER_VERSION, 'colour' if srgb else 'data')


def read_packed(folder, body, srgb):
    """the packed picture of a PNG's bytes, or None when the port has not made it yet"""
    try:
        with open(os.path.join(folder, packed_name(body, srgb)), 'rb') as f:
            return Packed(f.read(24 << 20))  # a 4096 x 4096 one with transparent parts: 21.3 MiB
    except (FileNotFoundError, BuildError):
        return None


def png_size(body):
    """(width, height) of an 8-bit RGB or RGBA PNG without interlacing, from its header; else None"""
    if len(body) < 33 or body[:8] != b'\x89PNG\r\n\x1a\n' or body[12:16] != b'IHDR':
        return None
    w, h, depth, colour, _, _, interlace = struct.unpack_from('>IIBBBBB', body, 16)
    return (w, h) if depth == 8 and colour in (2, 6) and not interlace else None


def packed_bodies(recipe_room):
    """the PNG bytes of the room's packed pictures"""
    wanted = recipe_room.get('packed_textures')
    if not wanted:
        return frozenset()
    paths = set(recipe_room.get('textures', {}).values()) | {p for x in recipe_room.get('extra_materials', {}).values() for p in x['textures'].values()}
    out = set()
    for path in paths if wanted['pictures'] is True else wanted['pictures']:
        with open(path, 'rb') as f:
            out.add(f.read(MAX_PNG + 1))
    return frozenset(out)


def missing_packed(folder, kits, rooms):
    """[{"picture": path, "srgb": flag, "file": name}] the rooms need packed and <out>/.pictures lacks"""
    out = {}
    for r in rooms:
        packed = packed_bodies(r)
        if not packed:
            continue
        paths = {}
        for path in list(r.get('textures', {}).values()) + [p for x in r.get('extra_materials', {}).values() for p in x['textures'].values()]:
            with open(path, 'rb') as f:
                paths[f.read(MAX_PNG + 1)] = path
        for body, flags in room_pictures(kits[(r['kit']['stage'], r['kit']['room'])], r).items():
            size = png_size(body)
            if body not in packed or size is None or not picture_size_ok(*size, True):
                continue  # (a picture of the wrong kind or size: build_room says so)
            for srgb in flags:
                name = packed_name(body, srgb)
                if name not in out and read_packed(folder, body, srgb) is None:
                    out[name] = {'picture': paths[body], 'srgb': srgb, 'file': name}
    return [out[n] for n in sorted(out)]


def packed_notes(rooms_meta):
    """a note for every picture that packing changes visibly, once however many rooms use it"""
    notes, told = [], {}
    for m in rooms_meta:
        for p in m.get('pictures', []):
            if p.get('visible'):
                told.setdefault(p['file'], (p, []))[1].append(m['room'])
    for name, (p, rooms) in sorted(told.items()):
        notes.append('%s loses visibly when packed (room %s): %s. Look at it in the game, and leave it out of "packed_textures" if it shows'
                     % (name, ', '.join(map(str, rooms)), 'one block of 4 x 4 texels in a hundred is off by more than %.1f in its average colour, soft shades can show steps' % p['block']
                        if p['block'] > 1.5 else 'one texel in a hundred is off by more than %.1f, fine lines can lose their edges' % p['texel']))
    return notes


# ---- mip chains for the replaced pictures (pure Python) ----------------------------------------------------

_SRGB_TO_LINEAR = [round(65535 * ((v / 255) / 12.92 if v <= 10 else ((v / 255 + 0.055) / 1.055) ** 2.4)) for v in range(256)]
_LINEAR_TO_SRGB = None


def _linear_to_srgb():
    global _LINEAR_TO_SRGB
    if _LINEAR_TO_SRGB is None:
        out = bytearray(65536)
        for v in range(65536):
            x = v / 65535
            out[v] = min(255, round(255 * (12.92 * x if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055)))
        _LINEAR_TO_SRGB = bytes(out)
    return _LINEAR_TO_SRGB


def mip_count(w, h):
    """A full chain down to 1 x 1, as GX2 counts it (and as the kit's own textures have it)."""
    return max(w, h).bit_length()


def _half(cur, sw, sh):
    """One box-filtered level (each output texel the mean of the source texels it covers; 2 x 2 for even sides)."""
    dw, dh = max(1, sw >> 1), max(1, sh >> 1)
    out = []
    if sw == 2 * dw and sh == 2 * dh:
        stride = 4 * sw
        for y in range(dh):
            sums = list(map(int.__add__, cur[2 * y * stride:(2 * y + 1) * stride], cur[(2 * y + 1) * stride:(2 * y + 2) * stride]))
            row = [0] * (4 * dw)
            for c in range(4):
                row[c::4] = [(a + b + 2) >> 2 for a, b in zip(sums[c::8], sums[4 + c::8])]
            out += row
        return out, dw, dh
    for y in range(dh):
        y0, y1 = y * sh // dh, (y + 1) * sh // dh
        for x in range(dw):
            x0, x1 = x * sw // dw, (x + 1) * sw // dw
            n = (y1 - y0) * (x1 - x0)
            for c in range(4):
                t = sum(cur[(yy * sw + xx) * 4 + c] for yy in range(y0, y1) for xx in range(x0, x1))
                out.append((t + n // 2) // n)
    return out, dw, dh


def mip_chain(w, h, rgba, srgb):
    """[(width, height, RGBA8 bytes)] for levels 1.. of a w x h picture: box-filtered in linear light when the
    texture is sRGB (16-bit working values, so the small levels don't drift), alpha linear."""
    lut = _SRGB_TO_LINEAR if srgb else [v * 257 for v in range(256)]
    cur = list(map(lut.__getitem__, rgba))
    cur[3::4] = [v * 257 for v in rgba[3::4]]
    back = _linear_to_srgb() if srgb else bytes((v + 128) // 257 for v in range(65536))
    alpha = bytes((v + 128) // 257 for v in range(65536))
    levels = []
    sw, sh = w, h
    for _ in range(1, mip_count(w, h)):
        cur, sw, sh = _half(cur, sw, sh)
        texels = bytearray(map(back.__getitem__, cur))
        texels[3::4] = bytes(map(alpha.__getitem__, cur[3::4]))
        levels.append((sw, sh, bytes(texels)))
    return levels


def linear_aligned_level(w, h, level):
    """(pitch, rows, size) of a level of a w x h linear-aligned RGBA8 surface (LatteAddrLib _ComputeSurfaceInfoLinear:
    levels above 0 are padded to powers of two, the pitch to 64 texels; the base align is 256 bytes)."""
    lw, lh = max(1, w >> level), max(1, h >> level)
    if level:
        lw, lh = 1 << (lw - 1).bit_length(), 1 << (lh - 1).bit_length()
    pitch = -(-lw // 64) * 64
    return pitch, lh, pitch * lh * 4


def unpacked_bytes(w, h):
    """the bytes of a w x h picture and its smaller sizes as override_textures stores them unpacked"""
    total = 0
    for k in range(1, mip_count(w, h)):
        total += -total % 256 + linear_aligned_level(w, h, k)[2]
    return linear_aligned_level(w, h, 0)[2] + total


def pack_mips(w, h, levels):
    """The mip data block (level 1 first, every level padded to its pitch and rows, 256-aligned) and the GX2
    mipOffset table (mipOffset[0]: level 1's offset from the image as GX2CalcSurfaceSizeAndAlignment gives it,
    mipOffset[k]: level k + 1 from the mip pointer)."""
    blob = bytearray()
    offsets = [0] * 13
    offsets[0] = linear_aligned_level(w, h, 0)[2]
    for k, (lw, lh, texels) in enumerate(levels, start=1):
        pitch, rows, size = linear_aligned_level(w, h, k)
        blob += bytes(-len(blob) % 256)
        if k >= 2:
            offsets[k - 1] = len(blob)
        level = bytearray(size)
        for y in range(lh):
            level[y * pitch * 4:y * pitch * 4 + lw * 4] = texels[y * lw * 4:(y + 1) * lw * 4]
        blob += level
    return bytes(blob), offsets


def override_picture(name, fmt, body, packed=frozenset()):
    """(width, height, RGBA8) of the picture replacing kit texture `name` (of GX2 format `fmt`), or a BuildError; a
    packed one is not decoded (RGBA8 None)"""
    require(fmt in COLOUR_FORMATS, 'texture "%s" is not a picture this builder can replace (format 0x%X): its picture stays the kit\'s' % (name, fmt))
    if body in packed:
        size = png_size(body)
        got = None if size is None else size + (None,)
    else:
        got = decoded_picture(body)
    require(got is not None, 'the picture for texture "%s" is not an 8-bit RGB or RGBA PNG' % name)
    w, h, rgba = got
    side = MAX_PACKED_SIDE if body in packed else MAX_TEXTURE_SIDE
    require(picture_size_ok(w, h, body in packed),
            'the picture for texture "%s" is %d x %d: it must be 64..%d wide (a multiple of 64) and 8..%d high (a multiple of 8)%s'
            % (name, w, h, side, side, '' if body in packed else '; a packed picture may be up to %d' % MAX_PACKED_SIDE))
    return w, h, rgba


def packed_budget(pictures):
    """the room's packed pictures together are at most MAX_PACKED_BYTES"""
    total = sum(p['bytes'] for p in pictures if 'unpacked_bytes' in p)
    require(total <= MAX_PACKED_BYTES, 'the room\'s packed pictures take %.1f MiB; a room may have %d MiB of them (a 4096 x 4096 one takes 10.7 MiB, '
            'a 2048 x 2048 one 2.7)' % (total / 1048576, MAX_PACKED_BYTES >> 20))
    return pictures


def override_textures(out, overrides, packed=frozenset(), folder=None):
    """Replace the pictures of kit textures in `out` (the room's copy of the kit BFRES) with PNGs: the FTEX header
    is rewritten in place for a linear RGBA8 picture with a full box-filtered mip chain, both appended at the end
    (the base level as notebook_model does for its model's texture), so the material texture references, the
    texture dictionary and the SRT animations stay valid.
    overrides: {kit texture name: PNG bytes}; packed: the PNG bytes of those stored packed, made by the port in
    `folder` (read_packed). Returns [{name, width, height, format, levels, bytes; unpacked bytes and loss of a packed one}]."""
    textures = dict(out.dict(out.rel(0x24))) if out.rel(0x24) else {}
    done = []
    for name in sorted(overrides):
        require(name in textures, 'the kit room has no texture "%s" (it has: %s)' % (name, ', '.join(sorted(textures))))
        t = textures[name]
        surf = t + 4
        fmt = out.u32(surf + 0x14)
        w, h, image = override_picture(name, fmt, overrides[name], packed)
        srgb = COLOUR_FORMATS[fmt]
        if overrides[name] in packed:
            p = read_packed(folder, overrides[name], srgb) if folder else None
            require(p is not None and (p.width, p.height) == (w, h), 'the packed picture for texture "%s" is missing (the port makes it)' % name)
            image, mips, offsets, count = p.image, p.mips, p.mip_offsets, p.levels
            stored, mode, swizzle, alignment, pitch = p.format, p.tile_mode, p.swizzle, p.alignment, p.pitch
            facts = {'format': PACKED_FORMATS[stored], 'unpacked_bytes': unpacked_bytes(w, h), 'psnr': round(p.psnr, 1),
                     'texel': round(p.texel, 2), 'block': round(p.block, 2), 'visible': p.visible}
        else:
            mips, offsets, count = prepared_mips(overrides[name], w, h, image, srgb)
            stored, mode, swizzle, alignment, pitch = base.FMT_RGBA8_SRGB if srgb else 0x1A, base.TILE_LINEAR_ALIGNED, 0, 0x100, w
            facts = {'format': 'RGBA8 sRGB' if srgb else 'RGBA8'}
        at = out.append(image, 0x2000)
        mip_at = out.append(mips, 0x2000)
        out.put('I', surf + 0x04, w)
        out.put('I', surf + 0x08, h)
        out.put('I', surf + 0x10, count)                               # mip levels
        out.put('I', surf + 0x14, stored)
        out.put('I', surf + 0x20, len(image))                          # image size
        out.put('I', surf + 0x28, len(mips))                           # mip size
        out.put('I', surf + 0x30, mode)
        out.put('I', surf + 0x34, swizzle)
        out.put('I', surf + 0x38, alignment)
        out.put('I', surf + 0x3C, pitch)                               # in texels, or blocks
        for k in range(13):
            out.put('I', surf + 0x40 + 4 * k, offsets[k])              # mip offsets
        out.put('I', t + 0x78, 0)                                      # view: first mip
        out.put('I', t + 0x7C, count)                                  # view: mip levels
        if fmt in GREY_FORMATS:
            out.put('I', t + 0x88, CHANNELS_AS_THEY_ARE)                # channel selection: the picture's own
        for k in range(5):
            out.put('I', t + 0x8C + 4 * k, 0)                          # registers: the game initialises them
        out.set_rel(t + 0xB0, at)
        out.set_rel(t + 0xB4, mip_at)
        done.append(dict(facts, name=name, width=w, height=h, levels=count, bytes=len(image) + len(mips)))
    return done


def read_overrides(recipe_room):
    out = {}
    for name, path in sorted(recipe_room.get('textures', {}).items()):
        with open(path, 'rb') as f:
            body = f.read(MAX_PNG + 1)
        require(len(body) <= MAX_PNG, 'the picture for texture "%s" is larger than 32 MiB' % name)
        out[name] = body
    return out


def read_extra_pictures(recipe_room):
    """{picture path: PNG bytes} of the room's extra materials (each distinct picture once)"""
    out = {}
    for xname, x in sorted(recipe_room.get('extra_materials', {}).items()):
        for name, path in sorted(x['textures'].items()):
            if path not in out:
                with open(path, 'rb') as f:
                    body = f.read(MAX_PNG + 1)
                require(len(body) <= MAX_PNG, 'extra material "%s": the picture for texture "%s" is larger than 32 MiB' % (xname, name))
                out[path] = body
    return out


def extra_materials(src, mats, kit_textures, extras, pictures, packed=frozenset()):
    """The room's extra materials (recipe "extra_materials"), checked against the kit room: (materials, sources,
    retexture, new textures). materials: {name: (kit model, template shape)} as kit_materials gives them, for the copies;
    sources: {copy: kit material}; retexture: {copy: {kit texture: new texture}}; new textures: {new texture: (kit
    texture, PNG bytes)}. A picture several copies give the same kit texture is one new texture."""
    out, sources, retexture, new = {}, {}, {}, {}
    by_picture = {}
    for xname in sorted(extras):
        x = extras[xname]
        require(xname not in mats, 'extra material "%s": the kit room has a material of that name (give the new one a name of its own)' % xname)
        kit_name = x['from']
        require(kit_name in mats, 'extra material "%s": the kit room has no material "%s" (it has: %s)' % (xname, kit_name, ', '.join(sorted(mats))))
        sampled = km.texture_names(src, mats, [kit_name])
        renames = {}
        for t, path in sorted(x['textures'].items()):
            require(t in sampled, 'extra material "%s": the kit material "%s" samples no texture "%s" (it samples: %s)' % (xname, kit_name, t, ', '.join(sampled)))
            require(t in kit_textures, 'a kit material names a missing texture')
            key = (t, path)
            if key not in by_picture:
                override_picture('%s" of extra material "%s' % (t, xname), src.u32(kit_textures[t] + 4 + 0x14), pictures[path], packed)
                n = len(by_picture)
                while '%s_x%d' % (t, n) in kit_textures:
                    n += 1
                by_picture[key] = '%s_x%d' % (t, n)
                new[by_picture[key]] = (t, pictures[path])
            renames[t] = by_picture[key]
        kit_model, template = mats[kit_name]
        clone = copy.copy(template)
        clone.material = xname
        out[xname] = (kit_model, clone)
        sources[xname] = kit_name
        retexture[xname] = renames
        if 'moves_like' in x:
            like = x['moves_like']
            require(like in mats and mats[like][0] == kit_model,
                    'extra material "%s": moves_like is a material of the kit model its "from" is of (%s)' % (xname, kit_model))
            require(km.animated(src, kit_model, [like]),
                    'extra material "%s": the kit material "%s" has no texture animation to move like' % (xname, like))
    require(len({p for _, p in by_picture}) <= MAX_EXTRA_PICTURES, 'the extra materials give more than %d distinct pictures' % MAX_EXTRA_PICTURES)
    return out, sources, retexture, new


def blend_materials(out, model, blends):
    """An extra material's "blend" in the output model `model`: the render state the game's glows and beams have
    (multi_material.blend_state: translucent, blending on, no depth write, no alpha test) and the translucent draw
    pass. "alpha" blends the picture by its alpha (choose a "from" whose shader passes the texture's alpha, a cut-out or
    see-through kit material); "add" adds its light."""
    import multi_material as mm
    for material_name, at in out.dict(out.rel(model + 0x18)):
        kind = blends.get(material_name)
        if kind is None:
            continue
        state = out.rel(at + 0x20)
        words = list(struct.unpack_from('>12I', out.b, state))
        mm.blend_state(words, 'add' if kind == 'add' else 'blend')
        struct.pack_into('>12I', out.b, state, *words)
        if mm.draw_buffer(out, at) is not None:  # a room material without one is sorted by its render state alone
            mm.set_draw_buffer(out, at, mm.DRAW_BUFFER_TRANSLUCENT)


def texture_header(w, texture):
    """a copy of a kit texture's FTEX header and names without its pictures (a texture override gives it new ones)"""
    src, out = w.src, w.out
    dst = w.block(texture, 0xC0)
    for offset in (0xA8, 0xAC):
        target = src.rel(texture + offset)
        out.set_rel(dst + offset, w.text(target)) if target else out.put('i', dst + offset, 0)
    for offset in (0xB0, 0xB4, 0xB8, 0xBC):
        out.put('i', dst + offset, 0)
    return dst


def append_embedded(out, files):
    """the BFRES embedded files group (index 11): [(name, bytes)] in this order"""
    entries = []
    for name, body in files:
        at = out.append(body, 0x20)
        entry = out.append(bytes(8), 4)
        out.set_rel(entry, at)
        out.put('I', entry + 4, len(body))
        entries.append((name, entry))
    out.set_rel(0x20 + 4 * 11, append_dictionary(out, entries))
    out.put('H', 0x50 + 2 * 11, len(entries))


# the material animation groups a room's BG model has, by the name the game looks them up with (daBg_c::createHeap:
# model.btk, model.brk ...): 0x34 texture SRT, 0x30 colour
ANIMATION_GROUPS = ((0x30, 0x58), (0x34, 0x5A))


def archive_size(archive):
    """the bytes a room archive takes once the game has read it (its SARC, the size the Yaz0 header gives)"""
    return struct.unpack_from('>I', archive, 4)[0]


def build_room_archive(kit_files, kit_room, room, prims, recipe_room, dzb, dzr, overrides=None, extra_pictures=None, folder=None):
    """the room archive: (Yaz0 bytes, visible triangles, facts). The graft's BFRES has only what the room draws:
    its models (one per kit model its materials come from), the kit materials they use, the textures those sample
    (overridden ones with the package's pictures only), the material animations of those materials and the kit's
    embedded files (room.dzb and room.dzr new); a shader archive per model. extra_pictures: {path: PNG bytes} of
    the room's extra materials (read_extra_pictures). folder: where the port put the packed pictures (read_packed)."""
    bname = 'Room%d.bfres' % kit_room
    require(bname in kit_files, 'the kit room archive has no ' + bname)
    data = kit_files[bname]
    src = base.Bfres(data)
    overrides = overrides or {}
    packed = packed_bodies(recipe_room)
    kit_textures = dict(src.dict(src.rel(0x24))) if src.rel(0x24) else {}
    for name in sorted(overrides):
        require(name in kit_textures, 'the kit room has no texture "%s" (it has: %s)' % (name, ', '.join(sorted(kit_textures))))
        if not recipe_room.get('kit_ground'):  # (the kit ground's are checked as they are applied)
            override_picture(name, src.u32(kit_textures[name] + 4 + 0x14), overrides[name], packed)
    require(not (recipe_room.get('kit_ground') and recipe_room.get('extra_materials')), 'a kit room used as it is has no extra materials')
    if recipe_room.get('kit_ground'):
        # the kit room as it is: its models, their shader archives, its own collision (rewritten)
        out = base.Bfres(data)
        pictures = packed_budget(override_textures(out, overrides, packed, folder))
        out.set_rel(0x14, append_string(out, 'Room%d' % room))
        out.append(b'', 0x1000)
        out.put('I', 0xC, len(out.b))
        body = bytes(out.b)
        for name, b in (('room.dzb', dzb), ('room.dzr', dzr)):
            body = replace_embedded(body, name, b)
        members = {n: b for n, b in kit_files.items() if n.endswith('.sharcfb')}
        members['Room%d.bfres' % room] = body
        tris = sum(len(sh.tris) for m, _ in src.dict(src.rel(0x20)) for sh in gp.read_model(src, m)[1])
        archive = base.yaz0_stored(base.sarc(members))
        return archive, tris, {'textures': sorted(kit_textures), 'unused_textures': [], 'pictures': picture_facts(recipe_room, pictures, {}),
                               'archive_bytes': archive_size(archive)}
    mats = kit_materials(src)
    require(mats, 'the kit room has no background model')
    default = recipe_room.get('material') or main_material(src)
    require(default in mats, 'the kit room has no material "%s" (it has: %s)' % (default, ', '.join(sorted(mats))))
    extra, sources, retexture, new_textures = extra_materials(src, mats, kit_textures, recipe_room.get('extra_materials', {}), extra_pictures or {}, packed)
    kit_mats = mats
    mats = dict(mats, **extra)  # the copies are the room's materials too
    mapping = recipe_room.get('materials', {})
    for glb_name, kit_name in mapping.items():
        require(kit_name in mats, 'the kit room has no material "%s" (it has: %s)' % (kit_name, ', '.join(sorted(mats))))
    # visible primitives grouped by the kit model their material comes from: one output model each (the
    # game looks a model's shader archive up by the model's name)
    by_model, tris = km.kit_shapes(src, mats, [p for p in prims if not p['collision']],
                                   lambda p: mapping.get(p['material']) or (p['material'] if p['material'] in mats else default))
    require(0 < tris <= MAX_VISIBLE_TRIANGLES, 'the ground model has more than %d visible triangles' % MAX_VISIBLE_TRIANGLES)
    require(len(by_model) <= 4, 'the ground model uses materials of more than four kit models')
    order = sorted(by_model)
    if recipe_room.get('water'):
        # moving water: what the room draws with the kit's water layer (its model1: the sea materials) is the room's model 1,
        # the model the port moves with the level (daBg_c draws model 1 as the game's water layer)
        require(WATER_MODEL in by_model, 'room %d: the moving water needs its surface drawn with the kit\'s water materials (the kit room\'s %s: %s)' % (
            room, WATER_MODEL, ', '.join(sorted(m for m, (km_, _) in kit_mats.items() if km_ == WATER_MODEL)) or 'this kit room has none'))
        require(len(order) >= 2, 'room %d: the moving water needs the room\'s ground drawn with other kit materials than its water\'s' % room)
        order.remove(WATER_MODEL)
        order.insert(WATER_SLOT, WATER_MODEL)
    # (kit model, its shapes) for each output model, in the order of the room's BG models
    entries = [(k, by_model[k]) for k in order]
    with_water = sorted(x for x, e in recipe_room.get('extra_materials', {}).items() if e.get('with_water'))
    if with_water:
        # extra materials marked "with_water" (a light layer on the water, copies of other kit models' materials): drawn
        # by a model of their own after the water's, model 2, which the port moves with the water as it moves model 1 (a
        # model takes its shaders from one kit model, so they can't join the kit's water layer)
        require(recipe_room.get('water'), 'room %d: with_water extra materials need the room\'s "water"' % room)
        for x in with_water:
            require(x in mats and mats[x][0] != WATER_MODEL, 'room %d: extra material "%s": with_water is for a copy of another kit model\'s material '
                    '(a copy of the water layer\'s own (%s) moves with it already)' % (room, x, WATER_MODEL))
            require(any(sh.material == x for _, shapes in entries for sh in shapes), 'room %d: extra material "%s" is marked with_water but the ground model doesn\'t draw it' % (room, x))
        kits = sorted({mats[x][0] for x in with_water})
        require(len(kits) == 1, 'room %d: the with_water extra materials are copies of one kit model\'s materials (they are of %s)' % (room, ', '.join(kits)))
        moved = [sh for k, shapes in entries if k == kits[0] for sh in shapes if sh.material in with_water]
        entries = [(k, [sh for sh in shapes if sh.material not in with_water] if k == kits[0] else shapes) for k, shapes in entries]
        require(all(shapes for _, shapes in entries), 'room %d: the room\'s ground needs other materials of kit model %s than its with_water ones' % (room, kits[0]))
        entries.insert(WATER_WITH_SLOT, (kits[0], moved))
        require(len(entries) <= 4, 'room %d: the ground model, the water and its with_water materials use more than four models' % room)
    old = embedded_files(src)
    for name in ('room.dzb', 'room.dzr'):
        require(name in old, 'the kit room has no embedded ' + name)
    # a new BFRES (the kit's header, its groups empty), as kit_model.py writes a kit model's
    out = base.Bfres(data[:0x70])
    out.b[0x18:0x68] = bytes(0x50)
    w = gp.Writer(data, out)
    used_kit = sorted({sh.material for shapes in by_model.values() for sh in shapes})
    # the textures the used materials sample (a copy: its kit material's, the renamed ones its new pictures)
    names = []
    for m in used_kit:
        for t in km.texture_names(src, kit_mats, [sources.get(m, m)]):
            t = retexture.get(m, {}).get(t, t)
            if t not in names:
                names.append(t)
    textures = {}
    for t in names:
        if t in new_textures:
            textures[t] = texture_header(w, kit_textures[new_textures[t][0]])
            out.set_rel(textures[t] + 0xA8, append_string(out, t))  # the new texture's own name
            continue
        require(t in kit_textures, 'a kit material names a missing texture')
        textures[t] = texture_header(w, kit_textures[t]) if t in overrides else gp.copy_texture(w, kit_textures[t])[0]
    out.set_rel(0x24, append_dictionary(out, [(t, textures[t]) for t in names]))
    out.put('H', 0x52, len(names))
    pictures = packed_budget(override_textures(out, dict({t: overrides[t] for t in overrides if t in textures}, **{t: new_textures[t][1] for t in new_textures if t in textures}),
                                               packed, folder))
    # a copy moves as its kit material does, or as the one its "moves_like" names
    moving = dict(sources, **{x: e['moves_like'] for x, e in recipe_room.get('extra_materials', {}).items() if 'moves_like' in e})
    scrolls = {x: e['scroll'] for x, e in recipe_room.get('extra_materials', {}).items() if 'scroll' in e}  # their own SRT rows
    models = []
    animations = {group: [] for group, _ in ANIMATION_GROUPS}
    members = {}
    # a model's translucent materials are drawn in the reverse of their order (the game's draw buffers put each packet at the
    # head of its depth slot): the blended extra materials (a light layer on a kit surface, the water) come first, drawn last
    blended = {x for x, e in recipe_room.get('extra_materials', {}).items() if 'blend' in e}
    for i, (kit_model, shapes) in enumerate(entries):
        name = gp.model_name(i)
        if os.environ.get('WWHD_STAGE_BLENDED_FIRST') != '0':  # (test aid: 0 keeps the ground model's order, for before/after captures)
            shapes = [sh for sh in shapes if sh.material in blended] + [sh for sh in shapes if sh.material not in blended]
        dst, used = km.write_kit_model(w, src, kit_model, name, shapes, textures, sources, retexture)
        models.append((name, dst))
        blend_materials(out, dst, {x: e['blend'] for x, e in recipe_room.get('extra_materials', {}).items() if 'blend' in e})
        archive = kit_model + '.sharcfb'
        require(archive in kit_files, 'the kit room has no shader archive ' + archive)
        members[name + '.sharcfb'] = kit_files[archive]
        # the kit model's material animations (falling water, foam, a glow), their rows for the used materials only
        for group, _ in ANIMATION_GROUPS:
            if (src.rel(group) and kit_model in dict(src.dict(src.rel(group)))) or (group == 0x34 and any(m in scrolls for m in used)):
                animation = gp.copy_animation(w, kit_model, used, name, dst, group, moving, scrolls)
                if animation is not None:
                    animations[group].append((name, animation))
    out.set_rel(0x20, append_dictionary(out, models))
    out.put('H', 0x50, len(models))
    for group, count in ANIMATION_GROUPS:
        if animations[group]:
            out.set_rel(group, append_dictionary(out, animations[group]))
            out.put('H', count, len(animations[group]))
    append_embedded(out, [(n, {'room.dzb': dzb, 'room.dzr': dzr}.get(n, b)) for n, b in old.items()])
    out.set_rel(0x14, append_string(out, 'Room%d' % room))
    out.append(b'', 0x1000)
    out.put('I', 0xC, len(out.b))
    members['Room%d.bfres' % room] = bytes(out.b)
    archive = base.yaz0_stored(base.sarc(members))
    return archive, tris, {'textures': names, 'unused_textures': sorted(t for t in overrides if t not in textures),
                           'water_triangles': sum(len(sh.tris) for sh in by_model.get(WATER_MODEL, [])) if recipe_room.get('water') else 0,
                           'with_water_triangles': sum(len(sh.tris) for sh in entries[WATER_WITH_SLOT][1]) if with_water else 0,
                           'extra_materials': sorted(m for m in used_kit if m in sources),
                           'unused_extra_materials': sorted(m for m in sources if m not in used_kit),
                           'pictures': picture_facts(recipe_room, pictures, {t: body for t, (_, body) in new_textures.items()}, extra_pictures),
                           'archive_bytes': archive_size(archive)}


def picture_facts(recipe_room, pictures, new, extra_pictures=None):
    """the room's pictures for the report of a room with packed ones ([] for one without): override_textures' facts with
    the package file each comes from"""
    if not recipe_room.get('packed_textures'):
        return []
    names = {body: path for path, body in (extra_pictures or {}).items()}
    out = []
    for p in pictures:
        path = names.get(new[p['name']]) if p['name'] in new else recipe_room['textures'][p['name']]
        out.append(dict(p, file=os.path.basename(path or p['name'])))
    return out


def source_digest():
    """the builder's own code (this file and the modules whose output is in the archives): part of every cache key"""
    digest = hashlib.sha256()
    for path in (__file__, gp.__file__, stage_events.__file__):
        with open(path, 'rb') as f:
            digest.update(f.read())
    return digest


def build_room(kit_files, r, doors, folder=None):
    """one room of the recipe: (room archive, the room's metadata, its room.dzb). Each room's archive comes from its
    kit room, its recipe entry, the stage's doors and its package files only (room_key gives the same inputs), so
    the rooms build in any order and in other processes. The room's pictures: read_overrides, read_extra_pictures."""
    kb = [n for n in kit_files if n.endswith('.bfres')]
    require(len(kb) == 1, 'the kit room archive has no room model file')
    kit_embedded = embedded_files(base.Bfres(kit_files[kb[0]]))
    require('room.dzr' in kit_embedded and 'room.dzb' in kit_embedded, 'the kit room has no room.dzr or room.dzb')
    walls = jambs = 0
    water = None
    if r.get('kit_ground'):
        prims = []
        dzb, taken, cam_taken = kit_collision(kit_embedded['room.dzb'], r['room'], r.get('exits', []), r.get('cameras', []))
        triangles = range(struct.unpack_from('>I', dzb, 8)[0])
    else:
        prims = read_glb(r['ground'])
        vertices, triangles, taken = collision_from(prims, r.get('exits', []), r.get('surfaces'))
        walls = door_walls(vertices, triangles, doors, r['room'])
        jambs = door_jambs(vertices, triangles, doors, r['room'])
        if r.get('water'):  # moving water: its triangles' vertices its own (the port moves them)
            vertices, triangles = separate_water(vertices, triangles)
            water = water_facts(vertices, triangles, r['room'], float(r['water']['level']))
        require(len(vertices) <= MAX_VERTICES, 'the ground collision has more than %d vertices' % MAX_VERTICES)
        cams, cam_taken = camera_ids(vertices, triangles, r.get('cameras', []))
        dzb = build_dzb(vertices, triangles, r['room'], cams)
    for k, n in enumerate(taken):
        require(n > 0, 'room %d: exit %d covers no floor of the ground model' % (r['room'], k))
    for k, n in enumerate(cam_taken):
        require(n > 0, 'room %d: camera zone %d covers no floor of the ground model' % (r['room'], k))
    snapped = snap_spawns(r, floor_triangles(dzb))
    dzr = build_dzr(kit_embedded['room.dzr'], r['room'], r)
    archive, tris, facts = build_room_archive(kit_files, int(kb[0][4:-6]), r['room'], prims, r, dzb, dzr, read_overrides(r), read_extra_pictures(r), folder)
    meta = {'room': r['room'], 'visible_triangles': tris, 'collision_triangles': len(triangles),
            'exit_triangles': taken, 'camera_triangles': cam_taken, 'spawns': [{'point': s['point'], 'position': s['position'], 'angle': s.get('angle', 0)} for s in r['spawns']],
            'spawn_notes': snapped, 'door_walls': walls, 'door_jambs': jambs, 'archive_bytes': facts['archive_bytes'],
            'textures': facts['textures'], 'unused_textures': facts['unused_textures'],
            'extra_materials': facts.get('extra_materials', []), 'unused_extra_materials': facts.get('unused_extra_materials', [])}
    if facts.get('pictures'):
        meta['pictures'] = facts['pictures']
    if water:
        water['surface_triangles'] = facts.get('water_triangles', 0)
        if facts.get('with_water_triangles'):
            water['with_water_triangles'] = facts['with_water_triangles']  # the light layer on it (model 2), moved too
        meta['water'] = water
    return archive, meta, dzb


# ---- rooms in parallel -----------------------------------------------------------------------------------------
# A stage's rooms are independent (build_room), so the ones the room cache can't give build in worker processes,
# each picture decoded and mip-chained once for the whole build first (most rooms share the package's pictures).

_DECODED = {}    # PNG bytes -> (width, height, RGBA8) or None (not an 8-bit RGB/RGBA PNG): each picture decoded once
_PREPARED = {}   # (PNG bytes, sRGB) -> (mip data, mip offsets, mip levels) of override_textures
_KITS = {}       # a worker's kit rooms: (stage, room) -> {name: bytes}


def decoded_picture(body):
    got = _DECODED.get(body, False)
    if got is False:
        try:
            got = base.decode_png(body)
        except (BuildError, struct.error, zlib.error, ValueError, IndexError, UnboundLocalError):
            got = None
        _DECODED[body] = got
    return got


def prepared_mips(body, w, h, rgba, srgb):
    got = _PREPARED.get((body, srgb))
    if got is None:
        levels = mip_chain(w, h, rgba, srgb)
        mips, offsets = pack_mips(w, h, levels)
        got = _PREPARED[(body, srgb)] = (mips, offsets, 1 + len(levels))
    return got


def picture_size_ok(w, h, packed=False):
    side = MAX_PACKED_SIDE if packed else MAX_TEXTURE_SIDE
    return 64 <= w <= side and w % 64 == 0 and 8 <= h <= side and h % 8 == 0


def _prepare_picture(body, srgbs):
    """a worker's job: one picture decoded and given the mip chains of the colour spaces it is used in"""
    got = decoded_picture(body)
    chains = {}
    if got is not None and picture_size_ok(got[0], got[1]):
        for srgb in srgbs:
            chains[srgb] = prepared_mips(body, got[0], got[1], got[2], srgb)
    return got, chains


def _start_worker(kits):
    _KITS.update(kits)


def _room_job(kit, r, doors, pictures, folder=None):
    """a worker's job: one room (build_room) with the pictures _prepare_picture made for it"""
    for body, (got, chains) in pictures.items():
        _DECODED[body] = got
        for srgb, chain in chains.items():
            _PREPARED[(body, srgb)] = chain
    try:
        return build_room(_KITS[kit], r, doors, folder)
    finally:
        _DECODED.clear()
        _PREPARED.clear()


def room_pictures(kit_files, r):
    """{PNG bytes: {sRGB flags}} of a room's pictures: the colour space each is used in (its kit texture's format;
    a picture of a texture the kit room lacks is left to build_room's checks)"""
    kb = [n for n in kit_files if n.endswith('.bfres')]
    out = {}
    if len(kb) != 1:
        return out
    src = base.Bfres(kit_files[kb[0]])
    kit_textures = dict(src.dict(src.rel(0x24))) if src.rel(0x24) else {}
    uses = list(read_overrides(r).items())
    pictures = read_extra_pictures(r)
    for x in r.get('extra_materials', {}).values():
        uses += [(t, pictures[path]) for t, path in x['textures'].items()]
    for t, body in uses:
        if t in kit_textures:
            fmt = src.u32(kit_textures[t] + 4 + 0x14)
            if fmt in COLOUR_FORMATS:
                out.setdefault(body, set()).add(COLOUR_FORMATS[fmt])
    return out


def build_jobs(count):
    """the worker processes for `count` jobs: WWHD_STAGE_JOBS (1: none, all in this process), else one per core up to 8"""
    try:
        jobs = int(os.environ.get('WWHD_STAGE_JOBS', '0'))
    except ValueError:
        jobs = 0
    if jobs <= 0:
        jobs = min(8, os.cpu_count() or 1)
    return max(1, min(jobs, count))


def build_rooms(kits, todo, doors, progress=None, folder=None):
    """{room: (archive, metadata, room.dzb)} of the recipe rooms `todo`, in worker processes when there are cores to
    spare (the same bytes as in this process: build_room); a room that fails raises the first error in recipe order.
    progress(room) after each room."""
    results = {}
    pictures = {}
    for r in todo:  # the packed ones are made already (missing_packed)
        packed = packed_bodies(r)
        pictures[r['room']] = {body: flags for body, flags in room_pictures(kits[(r['kit']['stage'], r['kit']['room'])], r).items() if body not in packed}
    uses = {}
    for r in todo:
        for body, flags in pictures[r['room']].items():
            uses.setdefault(body, set()).update(flags)
    jobs = build_jobs(max(len(todo), len(uses)) if todo else 0)
    pool = None
    if jobs > 1:
        try:
            import concurrent.futures
            import multiprocessing
            used = {(r['kit']['stage'], r['kit']['room']) for r in todo}
            pool = concurrent.futures.ProcessPoolExecutor(jobs, mp_context=multiprocessing.get_context('spawn'), initializer=_start_worker,
                                                          initargs=({k: kits[k] for k in used},))
        except (ImportError, OSError, NotImplementedError, ValueError):
            pool = None  # no processes here (a sandbox, a platform without them): the rooms one after another
    if pool is None:
        for r in todo:
            results[r['room']] = build_room(kits[(r['kit']['stage'], r['kit']['room'])], r, doors, folder)
            if progress:
                progress(r['room'])
        return results
    with pool:
        # every picture decoded and mip-chained once (most rooms share them), then the rooms with theirs
        prepared = {body: pool.submit(_prepare_picture, body, sorted(flags)) for body, flags in uses.items()}
        prepared = {body: f.result() for body, f in prepared.items()}
        futures = []
        for r in todo:
            kit = (r['kit']['stage'], r['kit']['room'])
            futures.append((r['room'], pool.submit(_room_job, kit, r, doors, {body: prepared[body] for body in pictures[r['room']]}, folder)))
        if progress:
            rooms = {f: room for room, f in futures}
            for f in concurrent.futures.as_completed(rooms):
                if f.exception() is None:
                    progress(rooms[f])
        for room, f in futures:
            results[room] = f.result()
    return results


# ---- the room cache --------------------------------------------------------------------------------------------
# Each room's archive is kept with the key of its inputs (room_key), so a changed recipe rebuilds only the rooms
# whose inputs changed: <out>/.rooms/room<n>.json (the key, the archive's and room.dzb's SHA-256, the room's
# metadata) and room<n>.dzb (the map and the stage archive's notes need every room's floors).

def room_key(code, kit, r, doors, name, ground, overrides, extras):
    digest = hashlib.sha256(b'room\0%d\0' % VERSION)
    digest.update(code)
    digest.update(kit)
    digest.update(json.dumps({'room': r, 'doors': doors, 'name': name}, sort_keys=True).encode())
    digest.update(b'ground\0' + (ground or b''))
    for n in sorted(overrides):
        digest.update(b'texture/' + n.encode() + b'\0' + hashlib.sha256(overrides[n]).digest())
    for n in sorted(extras):
        digest.update(b'extra/' + n.encode() + b'\0' + hashlib.sha256(extras[n]).digest())
    return digest.hexdigest()


def cached_room(out_dir, name, room, key):
    """(metadata, room.dzb, archive SHA-256) of the room's earlier build when its key is the same and its files are unchanged, else None"""
    folder = os.path.join(out_dir, '.rooms')
    try:
        path = os.path.join(folder, 'room%d.json' % room)
        if os.path.getsize(path) > 256 * 1024:
            return None
        with open(path) as f:
            entry = json.load(f)
        if entry.get('key') != key or entry.get('builder_version') != VERSION:
            return None
        with open(os.path.join(folder, 'room%d.dzb' % room), 'rb') as f:
            dzb = f.read()
        if hashlib.sha256(dzb).hexdigest() != entry['dzb']:
            return None
        with open(os.path.join(out_dir, '%s_Room%d.szs' % (name, room)), 'rb') as f:
            if hashlib.sha256(f.read()).hexdigest() != entry['archive']:
                return None
        meta = entry['meta']
        if not isinstance(meta, dict) or meta.get('room') != room:
            return None
        return meta, dzb, entry['archive']
    except (OSError, ValueError, TypeError, AttributeError, KeyError):
        return None


def keep_room(out_dir, room, key, archive_sha, meta, dzb):
    folder = os.path.join(out_dir, '.rooms')
    os.makedirs(folder, exist_ok=True)
    publish(folder, os.path.join(folder, 'room%d.dzb' % room), dzb)
    entry = {'key': key, 'builder_version': VERSION, 'archive': archive_sha, 'dzb': hashlib.sha256(dzb).hexdigest(), 'meta': meta}
    publish(folder, os.path.join(folder, 'room%d.json' % room), (json.dumps(entry, sort_keys=True) + '\n').encode())


def write_progress(path, state):
    """the build's progress for the port's screen (one JSON object, replaced as a whole): stage name, rooms, done"""
    if not path:
        return
    try:
        directory = os.path.dirname(os.path.abspath(path))
        publish(directory, path, json.dumps(state, sort_keys=True).encode())
    except OSError:
        pass  # the progress is only a courtesy


# ---- the recipe --------------------------------------------------------------------------------------------

def _point(v):
    return isinstance(v, list) and len(v) == 3 and all(isinstance(x, (int, float)) and math.isfinite(x) and abs(x) <= MAX_EXTENT for x in v)


def _place(v, stage_name):
    return (isinstance(v, dict) and set(v) == {'stage', 'room', 'point'} and isinstance(v['stage'], str) and STAGE.fullmatch(v['stage'])
            and isinstance(v['room'], int) and 0 <= v['room'] <= 63 and isinstance(v['point'], int) and 0 <= v['point'] <= 255)


LIGHT_NAME = re.compile(r'[a-z0-9_.\-]{1,32}')
LIGHT_RULE = ('a light has "stage" (a stage of the game) and "room" (0..63), colours "#rrggbb" (actor_ambient, actor_light, ambient, '
              'light_colour, fog_colour, water_colour) and fog_near (%g..%g m) below fog_far (%g..%g m)' % (FOG_NEAR + FOG_FAR))


def check_light(v):
    if not set(v) <= LIGHT_KEYS:
        return False
    if 'stage' in v and not (isinstance(v['stage'], str) and STAGE.fullmatch(v['stage'])):
        return False
    if 'room' in v and not (isinstance(v['room'], int) and not isinstance(v['room'], bool) and 0 <= v['room'] <= 63):
        return False
    if not all(isinstance(v[k], str) and COLOUR.fullmatch(v[k]) for k in PALE_COLOURS if k in v):
        return False
    for k, (lo, hi) in (('fog_near', FOG_NEAR), ('fog_far', FOG_FAR)):
        if k in v and not (isinstance(v[k], (int, float)) and not isinstance(v[k], bool) and math.isfinite(v[k]) and lo <= v[k] <= hi):
            return False
    if 'fog_near' in v and 'fog_far' in v and v['fog_near'] >= v['fog_far']:
        return False
    fin = lambda x, lo, hi: isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(x) and lo <= x <= hi
    if 'light_from' in v and not (isinstance(v['light_from'], dict) and set(v['light_from']) == {'x', 'y', 'z'} and
                                  all(fin(v['light_from'][k], -1e6, 1e6) for k in 'xyz')):
        return False
    if 'light_power' in v and not fin(v['light_power'], *LIGHT_POWER):
        return False
    if 'light_hd' in v and not (isinstance(v['light_hd'], list) and len(v['light_hd']) == 2 and all(fin(x, 0, 10) for x in v['light_hd'])):
        return False
    if 'light_tint' in v and not (isinstance(v['light_tint'], str) and COLOUR.fullmatch(v['light_tint'])):
        return False
    return 'light_flicker' not in v or (isinstance(v['light_flicker'], int) and not isinstance(v['light_flicker'], bool) and 0 <= v['light_flicker'] <= 255)


def light_vector(kit_entry, spec):
    """the room's LGTV entry: the kit room's (or LGTV_DEFAULT) with the light spec's light_* fields"""
    x, y, z, radius, a, b, r, g, bl, flicker = struct.unpack('>4f2f3BB', kit_entry or LGTV_DEFAULT)
    if 'light_from' in spec:
        x, y, z = (float(spec['light_from'][k]) for k in 'xyz')
    radius = float(spec.get('light_power', radius))
    a, b = (float(v) for v in spec.get('light_hd', (a, b)))
    if 'light_tint' in spec:
        r, g, bl = bytes.fromhex(spec['light_tint'][1:])
    flicker = spec.get('light_flicker', flicker)
    return struct.pack('>4f2f3BB', x, y, z, radius, a, b, r, g, bl, flicker)


def check_recipe(r):
    require(isinstance(r, dict) and r.get('format') == FORMAT, 'unsupported recipe format')
    require(isinstance(r.get('name'), str) and NAME.fullmatch(r['name']), 'invalid stage name')
    require(isinstance(r.get('template'), str) and STAGE.fullmatch(r['template']), 'invalid template stage')
    require(r.get('kind') in KINDS, 'kind is cave or dungeon')
    light = r.get('light')
    require(light is None or (isinstance(light, dict) and (light_overrides(light) or 'stage' in light) and ('room' not in light or 'stage' in light) and
                              check_light(light)), 'light is a stage of the game and its room, and/or colour and fog fields')
    lights = r.get('lights', {})
    require(isinstance(lights, dict) and len(lights) <= MAX_LIGHTS and all(isinstance(k, str) and LIGHT_NAME.fullmatch(k) for k in lights),
            'lights maps up to %d names to lights' % MAX_LIGHTS)
    for k, v in lights.items():
        require(isinstance(v, dict) and check_light(v), 'light "%s": %s' % (k, LIGHT_RULE))
    require(_place(r.get('entrance'), r['name']) and r['entrance']['stage'] != r['name'], 'the entrance is a stage, room and point of the game')
    rooms = r.get('rooms')
    require(isinstance(rooms, list) and 0 < len(rooms) <= MAX_ROOMS, 'a stage has 1 to %d rooms' % MAX_ROOMS)
    require([x.get('room') for x in rooms] == list(range(len(rooms))), 'rooms are numbered 0, 1, ... in order')
    points = set()
    for x in rooms:
        kit = x.get('kit')
        require(isinstance(kit, dict) and isinstance(kit.get('stage'), str) and STAGE.fullmatch(kit['stage']) and isinstance(kit.get('room'), int) and
                0 <= kit['room'] <= 63, 'room %d: invalid kit room' % x['room'])
        require(x.get('kit_ground') or (isinstance(x.get('ground'), str) and x['ground']), 'room %d: no ground model' % x['room'])
        lt = x.get('light')
        require(not isinstance(lt, str) or lt in lights, 'room %d: light names one of the stage\'s lights (%s)' % (x['room'], ', '.join(sorted(lights)) or 'it has none'))
        require(lt is None or isinstance(lt, str) or (isinstance(lt, dict) and check_light(lt)), 'room %d: light: %s' % (x['room'], LIGHT_RULE))
        tex = x.get('textures', {})
        require(isinstance(tex, dict) and len(tex) <= MAX_TEXTURES and all(isinstance(k, str) and TEXTURE_NAME.fullmatch(k) and isinstance(v, str) and v
                                                                          for k, v in tex.items()),
                'room %d: textures maps up to %d kit texture names to PNG files' % (x['room'], MAX_TEXTURES))
        surfaces = x.get('surfaces', {})
        require(isinstance(surfaces, dict) and len(surfaces) <= MAX_SURFACES and all(isinstance(k, str) and 0 < len(k) <= 64 for k in surfaces),
                'room %d: surfaces maps up to %d material names to collision attributes' % (x['room'], MAX_SURFACES))
        require(not (surfaces and x.get('kit_ground')), 'room %d: a kit room used as it is keeps its own collision (no surfaces)' % x['room'])
        for k, v in surfaces.items():
            require(check_surface(v), 'room %d: surfaces "%s": {"wall": normal, climb, no_grab, ladder or 0..15, "ground": normal, abyss or 0..31, '
                    '"special": 0..15, "sound": 0..31, "shadows": false, "pass": [camera, objects, link, arrows, bombs, boomerang, rope]}' % (x['room'], k))
        extras = x.get('extra_materials', {})
        require(isinstance(extras, dict) and len(extras) <= MAX_EXTRA_MATERIALS, 'room %d: up to %d extra materials' % (x['room'], MAX_EXTRA_MATERIALS))
        require(not (extras and x.get('kit_ground')), 'room %d: a kit room used as it is has no extra materials' % x['room'])
        for xname, e in extras.items():
            require(isinstance(xname, str) and TEXTURE_NAME.fullmatch(xname) and isinstance(e, dict) and set(e) <= {'from', 'textures', 'blend', 'moves_like', 'scroll', 'with_water'} and
                    isinstance(e.get('with_water', False), bool) and
                    e.get('blend', 'alpha') in BLENDS and (e.get('moves_like') is None or (isinstance(e['moves_like'], str) and 0 < len(e['moves_like']) <= 64)) and
                    ('scroll' not in e or check_scroll(e['scroll'])) and
                    isinstance(e.get('from'), str) and 0 < len(e['from']) <= 64 and isinstance(e.get('textures'), dict) and
                    0 < len(e['textures']) <= MAX_EXTRA_TEXTURES and
                    all(isinstance(k, str) and TEXTURE_NAME.fullmatch(k) and isinstance(v, str) and v for k, v in e['textures'].items()),
                    'room %d: an extra material is {"from": "<kit material>", "textures": {"<kit texture>": "<png>"}} (1 to %d textures)' % (x['room'], MAX_EXTRA_TEXTURES))
        require(len({v for e in extras.values() for v in e['textures'].values()}) <= MAX_EXTRA_PICTURES,
                'room %d: the extra materials give up to %d distinct pictures' % (x['room'], MAX_EXTRA_PICTURES))
        require(sum('blend' in e for e in extras.values()) <= MAX_BLENDED, 'room %d: up to %d blended extra materials' % (x['room'], MAX_BLENDED))
        require(sum('moves_like' in e for e in extras.values()) <= MAX_MOVING, 'room %d: up to %d moving extra materials' % (x['room'], MAX_MOVING))
        require(sum('scroll' in e for e in extras.values()) <= MAX_SCROLLING, 'room %d: up to %d scrolling extra materials' % (x['room'], MAX_SCROLLING))
        water = x.get('water')
        require(water is None or (isinstance(water, dict) and set(water) == {'level'} and isinstance(water['level'], (int, float)) and
                                  abs(water['level']) <= MAX_EXTENT), 'room %d: water is {"level": <height>}' % x['room'])
        require(water is None or not x.get('kit_ground'), 'room %d: a kit room used as it is has no moving water' % x['room'])
        require(water is not None or not any(e.get('with_water') for e in extras.values()),
                'room %d: an extra material marked with_water needs the room\'s "water" (water that moves on a switch)' % x['room'])
        packed = x.get('packed_textures')
        if packed is not None:
            used = set(tex.values()) | {v for e in extras.values() for v in e['textures'].values()}
            require(isinstance(packed, dict) and set(packed) == {'version', 'pictures'} and packed['version'] == PACKER_VERSION and
                    (packed['pictures'] is True or (isinstance(packed['pictures'], list) and packed['pictures'] and
                                                    all(isinstance(v, str) and v in used for v in packed['pictures']))),
                    'room %d: packed_textures names pictures of the room' % x['room'])
        actors = x.get('actors', [])
        # (how many a room holds is the runtime's check, with a reason: runtime/src/mods/room_actor_budget.h)
        require(isinstance(actors, list), 'room %d: actors is a list' % x['room'])
        for a in actors:
            require(a.get('tag') in ('ACTR', 'SCOB', 'TRES') and isinstance(a.get('name'), str) and 0 < len(a['name']) <= 8 and isinstance(a.get('params'), (int, float))
                    and _point(a.get('position')), 'room %d: invalid actor' % x['room'])
            sc = a.get('scale', 1.0)
            require(a['tag'] != 'SCOB' or (isinstance(sc, list) and len(sc) == 3 and all(isinstance(v, int) and 1 <= v <= 255 for v in sc)) or
                    (isinstance(sc, (int, float)) and 0.1 <= sc <= 25.5), 'room %d: invalid actor scale' % x['room'])
            path = a.get('path')
            require(path is None or (isinstance(path, list) and 2 <= len(path) <= 255 and
                                     all(isinstance(q, list) and len(q) == 4 and all(isinstance(v, (int, float)) for v in q) for q in path)),
                    'room %d: invalid actor path' % x['room'])
            require(a.get('path_byte') in (None, 0, 1, 2, 3) and (a.get('path_byte') is None or path), 'room %d: invalid actor path byte' % x['room'])
            require(a.get('path_loop') in (None, True, False) and (not a.get('path_loop') or path), 'room %d: invalid actor path loop' % x['room'])
            require(a.get('layer') is None or (isinstance(a['layer'], int) and not isinstance(a['layer'], bool) and 0 <= a['layer'] < len(LAYER_CHARS)),
                    'room %d: invalid actor layer' % x['room'])
        spawns = x.get('spawns')
        require(isinstance(spawns, list) and 0 < len(spawns) <= MAX_SPAWNS, 'room %d: 1 to %d spawns' % (x['room'], MAX_SPAWNS))
        for s in spawns:
            require(isinstance(s.get('point'), int) and 0 <= s['point'] <= 99 and s['point'] not in points, 'room %d: spawn points are 0..99 and unique in the stage' % x['room'])
            points.add(s['point'])
            require(_point(s.get('position')) and isinstance(s.get('angle', 0), (int, float)) and s.get('start', 'stand') in STARTS, 'room %d: invalid spawn' % x['room'])
        exits = x.get('exits', [])
        require(isinstance(exits, list) and len(exits) <= MAX_EXITS, 'room %d: at most %d exits' % (x['room'], MAX_EXITS))
        for e in exits:
            require(_point(e.get('min')) and _point(e.get('max')) and all(e['min'][k] < e['max'][k] for k in range(3)), 'room %d: an exit box needs min < max' % x['room'])
            require(_place(e.get('to'), r['name']), 'room %d: an exit leads to a stage, room and point' % x['room'])
        check_cameras(x)
    light_stages = {v.get('stage') for v in [light or {}] + list(lights.values()) + [x.get('light') for x in rooms if isinstance(x.get('light'), dict)]} - {None}
    require(len(light_stages) <= MAX_LIGHT_STAGES, 'the lights borrow from more than %d stages of the game' % MAX_LIGHT_STAGES)
    for e in (e for x in rooms for e in x.get('exits', [])):
        if e['to']['stage'] == r['name']:
            require(e['to']['room'] < len(rooms) and any(s['point'] == e['to']['point'] for s in rooms[e['to']['room']]['spawns']),
                    'an exit leads to a spawn the stage does not have')
    doors = r.get('doors', [])
    require(isinstance(doors, list) and len(doors) <= MAX_DOORS, 'at most %d doors' % MAX_DOORS)
    for d in doors:
        require(_point(d.get('position')) and isinstance(d.get('angle', 0), (int, float)), 'invalid door')
        rr = d.get('rooms')
        require(isinstance(rr, list) and len(rr) == 2 and all(isinstance(v, int) and 0 <= v < len(rooms) for v in rr),
                'a door joins two different rooms of the stage')
        require(d.get('name', DOOR_MODEL) in DOOR_MODELS, 'a door is one of the game\'s knob doors')
    check_events(r)
    for j in r.get('joins', []):
        require(isinstance(j, list) and len(j) == 2 and all(isinstance(v, int) and 0 <= v < len(rooms) for v in j) and j[0] != j[1],
                'a join is two different rooms of the stage')


def check_cameras(x):
    """a room's camera zones: {"min", "max", "shots": [{"type", "eye"?, "angle"? [x, y] degrees, "fov"?, "frames"?, "at"?}]}"""
    zones = x.get('cameras', [])
    room = x['room']
    require(isinstance(zones, list) and len(zones) <= MAX_CAMERA_ZONES, 'room %d: at most %d camera zones' % (room, MAX_CAMERA_ZONES))
    for z in zones:
        require(isinstance(z, dict) and set(z) <= {'min', 'max', 'shots'} and _point(z.get('min')) and _point(z.get('max')) and
                all(z['min'][k] < z['max'][k] for k in range(3)), 'room %d: a camera zone is a box (min < max) and its shots' % room)
        shots = z.get('shots')
        require(isinstance(shots, list) and 0 < len(shots), 'room %d: a camera zone has shots' % room)
        for shot in shots:
            require(isinstance(shot, dict) and set(shot) <= {'type', 'eye', 'angle', 'fov', 'frames', 'at'} and shot.get('type') in CAMERA_TYPES,
                    'room %d: a camera shot is one of the game\'s camera types (%s)' % (room, ', '.join(CAMERA_TYPES)))
            require((shot['type'] in CAMERA_ARROW) == ('eye' in shot) and ('eye' not in shot or _point(shot['eye'])),
                    'room %d: camera %s %s' % (room, shot['type'], 'needs its eye (the arrow)' if shot['type'] in CAMERA_ARROW else 'has no eye'))
            ang = shot.get('angle', [0, 0])
            require(isinstance(ang, list) and len(ang) == 2 and all(isinstance(v, (int, float)) and abs(v) <= 360 for v in ang), 'room %d: a camera angle is [x, y] in degrees' % room)
            require(all(isinstance(shot.get(k, 1), int) and 1 <= shot.get(k, 1) <= 254 for k in ('fov', 'frames')), 'room %d: a camera fov and frames are 1..254' % room)
            require(len(shots) == 1 or _point(shot.get('at')), 'room %d: the shots of a zone with several each have an "at"' % room)
    require(sum(len(z['shots']) for z in zones) <= MAX_CAMERA_SHOTS, 'room %d: at most %d camera shots' % (room, MAX_CAMERA_SHOTS))


EVENT_NAME = re.compile(r'[A-Za-z0-9_]{1,31}')
GATE_ACTIONS = ('OPEN', 'CLOSE', 'CHANGE')  # a shutter's, a crystal switch's (d_a_swhit0.cpp)
MAX_EVENTS = 32


def check_events(r):
    """the recipe's gate events (stage_events.gate_event) and the actors' map event names"""
    events = r.get('events', [])
    require(isinstance(events, list) and len(events) <= MAX_EVENTS, 'at most %d gate events' % MAX_EVENTS)
    names = set()
    for e in events:
        require(isinstance(e, dict) and isinstance(e.get('name'), str) and EVENT_NAME.fullmatch(e['name']) and e['name'] not in names,
                'a gate event has a name of its own (letters, digits, _; up to 31)')
        names.add(e['name'])
        if 'search' in e:  # a searchlight's catch (stage_events.search_event): Nintendo's shape, nothing else to give
            require(e['search'] in stage_events.SEARCH_EVENTS and e['name'] == stage_events.SEARCH_EVENTS[e['search']][0] and set(e) == {'name', 'search'},
                    'event %s: a searchlight event is {"name", "search": find, barrel or wall}' % e['name'])
            continue
        require(not e.get('map') or len(e['name']) <= 14, 'a map event\'s name is up to 14 characters')
        require(_point(e.get('center')) and _point(e.get('eye')), 'event %s: center and eye are points' % e['name'])
        for k, lo, hi in (('move', 1, 900), ('hold', 1, 900), ('fovy', 10, 120), ('priority', 0, 255), ('jingle', 0, 1)):
            v = e.get(k, lo)
            require(isinstance(v, (int, float)) and lo <= v <= hi, 'event %s: %s is %d to %d' % (e['name'], k, lo, hi))
        gs = e.get('staff')
        require(gs is None or (isinstance(gs, dict) and isinstance(gs.get('name'), str) and 0 < len(gs['name']) <= 31 and isinstance(gs.get('actions'), list) and
                               0 < len(gs['actions']) <= 4 and all(x in GATE_ACTIONS for x in gs['actions']) and gs.get('type', 0) in (0, 10)), 'event %s: invalid gate staff' % e['name'])
        d = e.get('dummies', [])
        require(isinstance(d, list) and len(d) <= 4 and all(isinstance(x, str) and 0 < len(x) <= 31 for x in d), 'event %s: invalid dummies' % e['name'])
    maps = {e['name'] for e in events if e.get('map')}
    for x in r.get('rooms', []):
        for a in x.get('actors', []):
            if a.get('evnt') is not None:
                require(a['evnt'] in maps and a.get('evnt_shift', 16) in (0, 8, 16, 24), 'room %d: an actor\'s map event is one of the recipe\'s' % x['room'])


def door_models(d):
    """the template's models a door needs (d_a_door10.cpp): the knob door (door10) or the boss door (door20); the
    small-key lock (key10) for a key door (type 4 or 5); the stop bars (stop10) when it has back bars ((p >> 20) &
    0xFF) or, as a normal, enemies or shutter door (type 0, 2, 3), a switch (p & 0xFF)"""
    name, params = d.get('name', DOOR_MODEL), d.get('params', 0x0FFFF0FF)
    need = list(DOOR_MODELS[name])
    if name == 'door10':
        kind, sw, back = (params >> 8) & 0xF, params & 0xFF, (params >> 20) & 0xFF
        if kind in (4, 5):
            need.append('key10')
        if back != 0xFF or (kind in (0, 2, 3) and sw != 0xFF):
            need.append('stop10')
    return need


def check_room_table(dzs, doors, joins=()):
    """every door's and join's rooms list each other in the room table (else the door event never ends, and a
    room behind an open passage is not loaded)"""
    chunks = read_dz(dzs)
    t = chunk(chunks, 'RTBL')
    rows = read_rtbl(dzs, t[3], t[1])
    for d in list(doors) + [{'rooms': list(j)} for j in joins]:
        a, b = d['rooms']
        require(b in [e & 0x3F for e in rows[a][3]] and a in [e & 0x3F for e in rows[b][3]],
                'the room table does not list the rooms of a door (%d, %d)' % (a, b))


def loaded_rows(dzs, sizes):
    """what the game holds while Link is in each room: the room and every room its room table row lists (the game
    loads them all, d_s_room.cpp) with the stage archive. sizes: {room: archive bytes}. -> [(room, [rooms], bytes)]"""
    t = chunk(read_dz(dzs), 'RTBL')
    out = []
    for k, (_, _, _, entries) in enumerate(read_rtbl(dzs, t[3], t[1])):
        if k not in sizes:
            continue
        rooms = [e & 0x3F for e in entries]
        out.append((k, rooms, sum(sizes.get(r, 0) for r in rooms)))
    return out


def memory_notes(rows, stage_bytes):
    """a note for each room whose loaded rooms take more than ROOM_ARCHIVE_BUDGET together with the stage archive"""
    notes = []
    for room, rooms, total in rows:
        if total + stage_bytes > ROOM_ARCHIVE_BUDGET:
            notes.append('room %d: the rooms loaded with it (%s) take %.1f MiB with the stage archive; more than %d MiB can '
                         'exhaust the game\'s memory for room archives (the game halts in d_s_room.cpp). Give it fewer '
                         'neighbours (doors and joins) or its rooms fewer or smaller texture overrides'
                         % (room, ', '.join(str(r) for r in rooms), (total + stage_bytes) / 1048576.0, ROOM_ARCHIVE_BUDGET >> 20))
    return notes


def apply_map_events(recipe, template_dzs):
    """the gates' map events (recipe events with "map": true) go after the template's EVNT entries (build_dzs): each actor
    that names one ("evnt": its name) gets that entry's number in its parameter byte at "evnt_shift" (a drop ladder's
    and the rising stairs' event number, (p >> 16) & 0xFF). Changes the recipe's actors; returns {"map": {name: number}}"""
    names = [e['name'] for e in recipe.get('events', []) if e.get('map')]
    if not names:
        return {}
    ev = chunk(read_dz(template_dzs), 'EVNT')
    first = ev[1] if ev else 0
    numbers = {n: first + k for k, n in enumerate(names)}
    require(first + len(names) < 0xFF, 'too many map events (the template has %d)' % first)
    for r in recipe['rooms']:
        for a in r.get('actors', []):
            if a.get('evnt'):
                require(a['evnt'] in numbers, 'room %d: actor names map event %s, which the recipe lacks' % (r['room'], a['evnt']))
                shift = int(a.get('evnt_shift', 16))
                a['params'] = (int(a['params']) & ~(0xFF << shift) & 0xFFFFFFFF) | (numbers[a['evnt']] << shift)
    return {'map': numbers}


def build(game, recipe_path, out_dir, progress_path=None, cached_only=False):
    with open(recipe_path, 'rb') as f:
        recipe_bytes = f.read(256 * 1024 + 1)
    require(len(recipe_bytes) <= 256 * 1024, 'recipe too large')
    try:
        recipe = json.loads(recipe_bytes)
    except ValueError as exc:
        raise BuildError('the recipe is not JSON') from exc
    check_recipe(recipe)
    name = recipe['name']
    digest = source_digest()
    code = digest.digest()
    digest.update(recipe_bytes)
    stage_files = gp.room_files(game, '%s_Stage.szs' % recipe['template'])
    light_files = gp.room_files(game, '%s_Stage.szs' % recipe['light']['stage']) if (recipe.get('light') or {}).get('stage') else {}
    room_light_stages = sorted({room_light(recipe, r).get('stage') for r in recipe['rooms']} - {None, ''})
    room_light_files = {st: gp.room_files(game, '%s_Stage.szs' % st) for st in room_light_stages}
    kits = {}
    for r in recipe['rooms']:
        k = (r['kit']['stage'], r['kit']['room'])
        if k not in kits:
            kits[k] = gp.room_files(game, '%s_Room%d.szs' % k)
    kit_digests = {}
    for label, files in ([('stage', stage_files), ('light', light_files)] + [('light/' + st, room_light_files[st]) for st in room_light_stages] +
                         [('kit/%s/%d' % k, v) for k, v in sorted(kits.items())]):
        part = hashlib.sha256()
        for n in sorted(files):
            line = label.encode() + b'/' + n.encode() + b'\0' + hashlib.sha256(files[n]).digest()
            digest.update(line)
            part.update(line)
        kit_digests[label] = part.digest()
    room_keys = {}
    for r in recipe['rooms']:
        # the room's light vector fields, from its own, named or the stage light (they are the room file's, so its cache key's)
        vector = {k: v for k, v in room_light(recipe, r).items() if k in LGTV_KEYS}
        if vector:
            r['light_vector'] = vector
        ground = None
        if not r.get('kit_ground'):
            with open(r['ground'], 'rb') as f:
                ground = hashlib.sha256(f.read()).digest()
            digest.update(ground)
        overrides = read_overrides(r)
        for n in sorted(overrides):
            digest.update(b'texture/' + n.encode() + b'\0' + hashlib.sha256(overrides[n]).digest())
        extras = read_extra_pictures(r)
        for n in sorted(extras):
            digest.update(b'extra/' + n.encode() + b'\0' + hashlib.sha256(extras[n]).digest())
        room_keys[r['room']] = room_key(code, kit_digests['kit/%s/%d' % (r['kit']['stage'], r['kit']['room'])], r, recipe.get('doors', []),
                                        name, ground, overrides, extras)
    key = digest.hexdigest()
    meta_path = os.path.join(out_dir, 'stage.json')
    cached = cached_meta(out_dir, meta_path, key)
    if cached:
        cached['cached'] = True
        return cached
    if cached_only:
        return None
    stage_bfres = [n for n in stage_files if n.endswith('.bfres')]
    require(len(stage_bfres) == 1, 'the template stage archive has no stage model file')
    sb = base.Bfres(stage_files[stage_bfres[0]])
    stage_embedded = embedded_files(sb)
    require('stage.dzs' in stage_embedded, 'the template stage has no stage.dzs')
    stage_models = dict(sb.dict(sb.rel(0x20))) if sb.rel(0x20) else {}  # a stage archive may have no models (Ice Ring Isle's cave)
    for d in recipe.get('doors', []):
        for m in door_models(d):
            require(m in stage_models, 'the template %s has no %s model (%s): pick a template with that kind of door' % (
                recipe['template'], m, {'door10': 'the knob door', 'door20': 'the boss door', 'key10': 'the small-key lock', 'stop10': 'the shutter bars'}[m]))
    light_dzs = None
    if light_files:
        lb = [n for n in light_files if n.endswith('.bfres')]
        require(len(lb) == 1, 'the light stage archive has no stage model file')
        light_dzs = embedded_files(base.Bfres(light_files[lb[0]])).get('stage.dzs')
        require(light_dzs is not None, 'the light stage has no stage.dzs')
    light_stages = {}
    for st in room_light_stages:
        lb = [n for n in room_light_files[st] if n.endswith('.bfres')]
        require(len(lb) == 1, 'the light stage %s archive has no stage model file' % st)
        light_stages[st] = embedded_files(base.Bfres(room_light_files[st][lb[0]])).get('stage.dzs')
        require(light_stages[st] is not None, 'the light stage %s has no stage.dzs' % st)
    events_meta = apply_map_events(recipe, stage_embedded['stage.dzs'])
    dzs = build_dzs(stage_embedded['stage.dzs'], recipe, light_dzs, light_stages)
    check_room_table(dzs, recipe.get('doors', []), recipe.get('joins', []))
    stage_members = dict(stage_files)
    stage_bfres_body = replace_embedded(stage_files[stage_bfres[0]], 'stage.dzs', dzs)
    if recipe.get('events'):
        require('event_list.dat' in stage_embedded, 'the template stage has no event list')
        try:
            merged, indices = stage_events.merge_events(stage_embedded['event_list.dat'], recipe['events'])
        except stage_events.EventError as exc:
            raise BuildError(str(exc)) from exc
        stage_bfres_body = replace_embedded(stage_bfres_body, 'event_list.dat', merged)
        events_meta['events'] = indices
    stage_members[stage_bfres[0]] = stage_bfres_body
    outputs = {'%s_Stage.szs' % name: base.yaz0_stored(base.sarc(stage_members))}
    rooms_meta = []
    floors = {}
    # the rooms: from the room cache when their inputs are unchanged (room_key), the others built (in parallel)
    reused, todo = {}, []
    for r in recipe['rooms']:
        got = cached_room(out_dir, name, r['room'], room_keys[r['room']])
        if got:
            reused[r['room']] = got
        else:
            todo.append(r)
    folder = os.path.join(out_dir, '.pictures')
    missing = missing_packed(folder, kits, todo)
    if missing:
        return {'ok': False, 'pack': missing}
    state = {'name': name, 'rooms': len(recipe['rooms']), 'done': len(reused), 'building': len(todo)}
    write_progress(progress_path, state)

    def room_done(room):
        state['done'] += 1
        write_progress(progress_path, state)
    built = build_rooms(kits, todo, recipe.get('doors', []), room_done, folder)
    kept = {}
    for r in recipe['rooms']:
        if r['room'] in built:
            archive, meta_room, dzb = built[r['room']]
            outputs['%s_Room%d.szs' % (name, r['room'])] = archive
            kept[r['room']] = (copy.deepcopy(meta_room), dzb)
        else:
            meta_room, dzb = reused[r['room']][:2]
        rooms_meta.append(meta_room)
        floors[r['room']] = floor_triangles(dzb)
    # the map: one picture per room, every room at the same scale (the stage's floors fit 400 pixels)
    if recipe.get('map_mode') == 1:
        pts = [p for tris_ in floors.values() for t in tris_ for p in t]
        if pts:
            span = max(max(p[0] for p in pts) - min(p[0] for p in pts), max(p[2] for p in pts) - min(p[2] for p in pts))
            units = max(10.0, min(200.0, span / 400.0))
            for meta_room, r in zip(rooms_meta, recipe['rooms']):
                pic = room_map(floors[r['room']], units)
                if not pic:
                    continue
                x0, z0, w, h, rows = pic
                fname = '%s_map%d.png' % (name, r['room'])
                outputs[fname] = png(w, h, rows)
                meta_room['map'] = {'file': fname, 'x': x0, 'z': z0, 'units': units, 'width': w, 'height': h, 'floor': r.get('floor', 1)}
    os.makedirs(out_dir, exist_ok=True)
    files = {}
    for fname, body in sorted(outputs.items()):
        publish(out_dir, os.path.join(out_dir, fname), body)
        files[fname] = hashlib.sha256(body).hexdigest()
    for room, (meta_room, dzb) in sorted(kept.items()):
        keep_room(out_dir, room, room_keys[room], files['%s_Room%d.szs' % (name, room)], meta_room, dzb)
    for room, (_, _, archive_sha) in reused.items():
        files['%s_Room%d.szs' % (name, room)] = archive_sha
    files = dict(sorted(files.items()))
    stage_bytes = archive_size(outputs['%s_Stage.szs' % name])
    rows = loaded_rows(dzs, {m['room']: m['archive_bytes'] for m in rooms_meta})
    for meta_room, (_, rooms, total) in zip(sorted(rooms_meta, key=lambda m: m['room']), rows):
        meta_room['loaded_rooms'], meta_room['loaded_bytes'] = rooms, total + stage_bytes
        saved = sum(p['unpacked_bytes'] - p['bytes'] for m in rooms_meta if m['room'] in rooms for p in m.get('pictures', []) if 'unpacked_bytes' in p)
        if saved:
            meta_room['loaded_unpacked_bytes'] = total + stage_bytes + saved  # with every picture as it is
    meta = {'ok': True, 'builder_version': VERSION, 'cache_key': key, 'name': name, 'files': files, 'rooms': rooms_meta, 'cached': False,
            'stage_bytes': stage_bytes, 'notes': memory_notes(rows, stage_bytes) + packed_notes(rooms_meta)}
    if recipe.get('events'):
        meta['events'] = events_meta
    # the metadata commits the generation last
    publish(out_dir, meta_path, (json.dumps(meta, sort_keys=True) + '\n').encode())
    prune_packed(folder, kits, recipe['rooms'])
    return meta


def prune_packed(folder, kits, rooms):
    """the packed pictures no room of the recipe uses any more go"""
    if not os.path.isdir(folder):
        return
    used = set()
    for r in rooms:
        packed = packed_bodies(r)
        if packed:
            used |= {packed_name(body, srgb) for body, flags in room_pictures(kits[(r['kit']['stage'], r['kit']['room'])], r).items() if body in packed for srgb in flags}
    for name in os.listdir(folder):
        if name.endswith('.wmpx') and name not in used:
            os.unlink(os.path.join(folder, name))


def publish(directory, path, body):
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=directory, prefix='.stage-', delete=False) as target:
            temporary = target.name
            target.write(body)
        os.replace(temporary, path)
        temporary = None
    finally:
        if temporary is not None:
            os.unlink(temporary)


def cached_meta(out_dir, meta_path, key):
    """the previous build's metadata when every output is there and unchanged; otherwise None (rebuild)"""
    try:
        if os.path.getsize(meta_path) > 256 * 1024:
            return None
        with open(meta_path) as f:
            meta = json.load(f)
        if meta.get('cache_key') != key or meta.get('builder_version') != VERSION:
            return None
        for fname, sha in meta['files'].items():
            with open(os.path.join(out_dir, fname), 'rb') as f:
                if hashlib.sha256(f.read()).hexdigest() != sha:
                    return None
        return meta
    except (OSError, ValueError, TypeError, AttributeError, KeyError):
        return None


DOOR_KINDS = {'door10': 'knob', 'door20': 'boss', 'key10': 'small_key', 'stop10': 'shutter'}
SKY_MODELS = ('vr_sky', 'vr_back_cloud', 'vr_kasumi_mae', 'vr_uso_umi')


def templates(game):
    """the player's stages a mod stage can take as its template: their rooms, whether the stage archive has the
    sky dome, and which kinds of door it has the models of (names and facts only, nothing of the files)"""
    folder = os.path.join(game, 'content', 'Common', 'Stage')
    names = sorted(os.listdir(folder))
    out = []
    for fname in names:
        m = re.fullmatch(r'([A-Za-z0-9_]{1,8})_Stage\.szs', fname)
        if not m:
            continue
        stage = m.group(1)
        rooms = sorted(int(r.group(1)) for r in (re.fullmatch(re.escape(stage) + r'_Room(\d+)\.szs', n) for n in names) if r)
        entry = {'stage': stage, 'rooms': rooms, 'sky': False, 'doors': []}
        try:
            files = gp.room_files(game, fname)
            bf = [n for n in files if n.endswith('.bfres')]
            if len(bf) != 1:
                continue
            b = base.Bfres(files[bf[0]])
            try:
                models = set(dict(b.dict(b.rel(0x20))))
            except (UnicodeDecodeError, ValueError, IndexError, struct.error):
                models = set()  # a stage archive without models of its own
            if 'stage.dzs' not in embedded_files(b):
                continue
        except (BuildError, OSError, KeyError, IndexError, struct.error, ValueError):
            continue
        entry['sky'] = all(n in models for n in SKY_MODELS)
        entry['doors'] = sorted(kind for model, kind in DOOR_KINDS.items() if model in models)
        out.append(entry)
    return out


def kit_room_materials(game, stage, room):
    """a kit room's materials (kit_materials.list_materials): names and numbers only"""
    return km.list_materials(game, stage, room)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--game', required=True)
    parser.add_argument('--templates', action='store_true', help='list the stages a mod stage can take as its template')
    parser.add_argument('--kit-materials', metavar='STAGE:ROOM', help='list a kit room\'s materials')
    parser.add_argument('--recipe')
    parser.add_argument('--out')
    parser.add_argument('--cached-only', action='store_true',
                        help='only the stage cache\'s build: its metadata, or {"ok": false, "stale": true} when the stage must be built')
    parser.add_argument('--progress', metavar='FILE', help='keep the build\'s progress in FILE (JSON: name, rooms, done, building)')
    args = parser.parse_args()
    if args.templates:
        try:
            print(json.dumps({'ok': True, 'templates': templates(args.game)}, sort_keys=True))
        except OSError as exc:
            print(json.dumps({'ok': False, 'error': str(exc)}))
            sys.exit(1)
        return
    if args.kit_materials:
        try:
            stage, room = args.kit_materials.rsplit(':', 1)
            print(json.dumps(dict(ok=True, **kit_room_materials(args.game, stage, int(room))), sort_keys=True))
        except (BuildError, OSError, KeyError, IndexError, struct.error, ValueError) as exc:
            print(json.dumps({'ok': False, 'error': str(exc)}))
            sys.exit(1)
        return
    if not args.recipe or not args.out:
        parser.error('--recipe and --out (or --templates)')
    try:
        meta = build(args.game, args.recipe, args.out, args.progress, args.cached_only)
    except (BuildError, OSError, KeyError, IndexError, struct.error, ValueError, TypeError) as exc:
        print(json.dumps({'ok': False, 'error': str(exc)}))
        sys.exit(1)
    print(json.dumps(meta if meta is not None else {'ok': False, 'stale': True}, sort_keys=True))


if __name__ == '__main__':
    main()
