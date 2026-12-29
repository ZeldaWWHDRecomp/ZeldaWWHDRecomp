# SPDX-License-Identifier: MPL-2.0 AND MIT
# SPDX-FileCopyrightText: 2026 Federico Trimboli (the parts that follow ww-gc2hd)
"""Places where HD moved a reward, and what a GameCube save needs there (#1151).

The list of places follows ww-gc2hd by Federico Trimboli (https://github.com/fedetrim/ww-gc2hd,
MIT: LICENSE.ww-gc2hd). Each was checked here against both discs (chest contents and save flags, the
sunken treasures) and the HD code (Mrs. Marie, the lookout chart, the sail and Wind Waker buttons).

Every function works on one packed 0x768-byte save block (wwsave.HD_FIELDS; the GameCube block has
the same layout). A "situation" is a place that is already done in the save and whose HD reward the
save does not have, which HD itself can then never give. Two ways to resolve one:

  done    what you did stays done: you get now what HD gives at that place
  replay  the place is reset: you collect HD's reward there yourself

Neither takes anything away from the player.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the release Python leaves this folder out (#280)
import wwsave as W

F = W.HD_FIELDS
MODES = ("done", "replay")
MODE_TEXT = {"done": "what you did stays done: you get HD's reward for those places now",
             "replay": "those places are reset (chests closed again): collect HD's reward there yourself"}

# GameCube Triforce Charts whose chest holds the shard itself in HD; their chart numbers are HD's
# Treasure Charts 42..46. chart: (stage record, chest bits, place). The GameCube Ghost Ship has three
# copies of its chest (bits 21-23), HD one (bit 23).
SHARD_CHESTS = {2: (0xC, (17,), "Private Oasis cabana labyrinth"), 4: (0xA, (23, 21, 22), "Ghost Ship"),
                6: (0xD, (11,), "Savage Labyrinth floor 30"), 7: (0xC, (10,), "Stone Watcher Island cave"),
                8: (0xC, (11,), "Overlook Island cave")}
# chests that hold one of those Treasure Charts in HD: key: (stage record, bit, chart, place)
CHART_CHESTS = {"horseshoe": (1, 26, 4, "Horseshoe Island lookout chest"),
                "starbelt": (1, 11, 6, "Star Belt Archipelago lookout chest"),
                "pawprint": (0xD, 2, 8, "Pawprint Isle Wizzrobe cave chest")}
FLOOR50 = (0xD, 12)     # Savage Labyrinth floor 50: GameCube Piece of Heart, HD Hero's Charm
MARIE_EVENT = 0x1C04    # Mrs. Marie's reward for 40 Joy Pendants: GameCube Hero's Charm, HD chart 45
GHOST_SHIP_REG = 0x8803  # 3 once the Ghost Ship's chest is taken: the ship never appears again
HD_DECIPHERED = 0xEA    # every HD file has these Triforce Chart bits (init 025B7E74, set again on load)

KEYS = ["chart%d" % k for k in SHARD_CHESTS] + list(CHART_CHESTS) + ["floor50", "marie"]


def _int(buf, name):
    return int.from_bytes(W.get(buf, F, name), "big")


def _set(buf, name, value):
    W.put(buf, F, name, value.to_bytes(F[name][1], "big"))


def _chest(buf, record, bit):
    return bool(_int(buf, "memory%02d.tbox" % record) >> bit & 1)


def _set_chest(buf, record, bit, on):
    name = "memory%02d.tbox" % record
    v = _int(buf, name)
    _set(buf, name, v | 1 << bit if on else v & ~(1 << bit))


def _chart(buf, n, field="map.get_map"):
    """chart (collect map) n, 1-based, in one of the 128-bit flag sets (big-endian words)"""
    off = F[field][0] + 4 * ((n - 1) >> 5)
    return bool(int.from_bytes(buf[off:off + 4], "big") >> ((n - 1) & 31) & 1)


def _set_chart(buf, n, field, on):
    off = F[field][0] + 4 * ((n - 1) >> 5)
    word = int.from_bytes(buf[off:off + 4], "big")
    mask = 1 << ((n - 1) & 31)
    buf[off:off + 4] = (word | mask if on else word & ~mask).to_bytes(4, "big")


def _give_chart(buf, n, salvaged=False):
    """item_func_collectmapNN: owned, not opened, not salvaged"""
    _set_chart(buf, n, "map.get_map", True)
    _set_chart(buf, n, "map.open_map", salvaged)
    _set_chart(buf, n, "map.complete_map", salvaged)


def _event(buf, bit):
    return bool(buf[F["event.flags"][0] + (bit >> 8)] & bit & 0xFF)


def _charm(buf):
    return bool(buf[F["collect.collect"][0] + 4] & 1)


def find(buf):
    """the situations of one save block (keys, in KEYS order)"""
    out = []
    shards = _int(buf, "collect.triforce")
    for k, (record, bits, _) in SHARD_CHESTS.items():
        if not shards >> (k - 1) & 1 and any(_chest(buf, record, b) for b in bits):
            out.append("chart%d" % k)
    for key, (record, bit, chart, _) in CHART_CHESTS.items():
        if _chest(buf, record, bit) and not _chart(buf, chart):
            out.append(key)
    if _chest(buf, *FLOOR50) and not _charm(buf):
        out.append("floor50")
    if _event(buf, MARIE_EVENT) and not _chart(buf, 7):
        out.append("marie")
    return out


def describe(key):
    if key.startswith("chart") and key[5:].isdigit():
        k = int(key[5:])
        return "%s chest opened, Triforce Shard %d not salvaged: in HD that chest holds the shard itself" % (
            SHARD_CHESTS[k][2], k)
    if key in CHART_CHESTS:
        _, _, chart, place = CHART_CHESTS[key]
        return "%s opened: in HD it holds Treasure Chart %d" % (place, {4: 43, 6: 44, 8: 46}[chart])
    if key == "floor50":
        return "Savage Labyrinth floor-50 chest opened: in HD it holds the Hero's Charm, which you do not have"
    return "Mrs. Marie's Joy Pendant reward received: in HD that reward is Treasure Chart 45"


def resolve(buf, key, mode):
    """apply `mode` to one situation; returns what was done, as text"""
    if mode not in MODES:
        raise ValueError("mode must be done or replay, not %r" % mode)
    done = mode == "done"
    if key.startswith("chart") and key[5:].isdigit():
        k = int(key[5:])
        record, bits, place = SHARD_CHESTS[k]
        if done:
            _set(buf, "collect.triforce", _int(buf, "collect.triforce") | 1 << (k - 1))
            return "Triforce Shard %d added" % k
        for b in bits:
            _set_chest(buf, record, b, False)
        if k == 4:
            buf[F["event.flags"][0] + (GHOST_SHIP_REG >> 8)] &= ~GHOST_SHIP_REG & 0xFF
        return "%s chest closed again: open it for Triforce Shard %d" % (place, k)
    if key in CHART_CHESTS:
        record, bit, chart, place = CHART_CHESTS[key]
        if done:
            _give_chart(buf, chart)
            return "%s: its HD Treasure Chart added" % place
        _set_chest(buf, record, bit, False)
        return "%s closed again" % place
    if key == "floor50":
        if done:
            buf[F["collect.collect"][0] + 4] |= 1
            return "Hero's Charm added"
        _set_chest(buf, *FLOOR50, False)
        return "floor-50 chest closed again: open it for the Hero's Charm"
    if done:
        _give_chart(buf, 7)
        return "Treasure Chart 45 added"
    buf[F["event.flags"][0] + (MARIE_EVENT >> 8)] &= ~MARIE_EVENT & 0xFF
    return "Mrs. Marie's reward is pending again: bring her one more Joy Pendant"


def _hd_buttons(buf, select, item):
    """HD has own buttons for the Wind Waker (select_item[3]) and the sail ([4]); X/Y/Z never hold them
    (item_func_wind_tact, item_func_normal_sail)"""
    sel = bytearray(W.get(buf, F, select))
    for i in range(3):
        if sel[i] in (1, 2):    # inventory slot of the sail, of the Wind Waker
            sel[i] = 0xFF
    sel[3] = 2 if buf[F[item % 2][0]] == 0x22 else 0xFF
    sel[4] = 1 if buf[F[item % 1][0]] in (0x77, 0x78) else 0xFF
    W.put(buf, F, select, bytes(sel))


def prepare(buf):
    """What needs no choice, for a block that still has GameCube meanings: a save being converted, or
    one an earlier converter wrote that HD has not saved since (never_saved_in_hd)."""
    notes = []
    floor50 = _chest(buf, *FLOOR50)
    shards = [k for k in SHARD_CHESTS if _chart(buf, k)]
    for k in SHARD_CHESTS:  # their numbers are HD's Treasure Charts 42..46
        for field in ("map.get_map", "map.open_map", "map.complete_map"):
            _set_chart(buf, k, field, False)
    if shards:
        notes.append("Triforce Chart(s) %s removed: HD has no chart for those shards" % ", ".join(map(str, shards)))
    if floor50:
        # the Piece of Heart from floor 50 is, in HD, the treasure of chart 46 from the Pawprint cave
        record, bit, chart, _ = CHART_CHESTS["pawprint"]
        _set_chest(buf, record, bit, True)
        _give_chart(buf, chart, salvaged=True)
        notes.append("Piece of Heart from Savage Labyrinth floor 50 kept; its HD place (Pawprint cave chest, "
                     "Treasure Chart 46) is marked as collected")
    buf[F["map.field_81"][0]] |= HD_DECIPHERED
    _hd_buttons(buf, "status_a.select_item", "item.slot%02d")
    for i in range(4):  # the inventory records of the boss rematches; an unused one is all zero
        block = "status_c%d." % i
        if any(W.get(buf, F, block + "a_select_item")):
            _hd_buttons(buf, block + "a_select_item", block + "item%02d")
    return notes


def never_saved_in_hd(buf):
    """a used block without the chart bits every HD file has: only an earlier converter writes that"""
    return _int(buf, "info.save_count") != 0 and buf[F["map.field_81"][0]] & HD_DECIPHERED != HD_DECIPHERED


def broken(slot):
    """the situations of one HD save block as it is now, without changing it (empty: nothing to repair,
    or a Quest Log that is not used). For a save HD has written these states cannot come from normal
    play; randomized games can have them, so do not use this on their saves."""
    if not _int(slot, "info.save_count"):
        return []
    buf = bytearray(slot)
    if never_saved_in_hd(buf):
        prepare(buf)
    return find(buf)
