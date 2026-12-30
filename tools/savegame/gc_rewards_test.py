#!/usr/bin/env python3
"""Rewards HD moved (#1151) and the Picto Box album: synthetic saves only."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gc2hd  # noqa: E402
import gc_rules as R  # noqa: E402
import gcpicture  # noqa: E402
import hd2gc  # noqa: E402
import wwsave as W  # noqa: E402

HERE = Path(__file__).resolve().parent
F = W.HD_FIELDS


def put(g, name, value):
    W.put(g, F, name, value.to_bytes(F[name][1], "big"))


def get(g, name):
    return int.from_bytes(W.get(g, F, name), "big")


def blank():
    g = bytearray(W.GAMEDATA_SIZE)
    W.put(g, F, "info.player_name", b"Test".ljust(17, b"\0"))
    W.put(g, F, "status_a.select_item", b"\xff" * 5)
    return g


def everything_done():
    """a GameCube file that did every place whose HD reward differs"""
    g = blank()
    boxes = {}
    for record, bits, _ in R.SHARD_CHESTS.values():
        boxes[record] = boxes.get(record, 0) | 1 << bits[-1]
    for record, bit, _, _ in R.CHART_CHESTS.values():
        boxes[record] = boxes.get(record, 0) | 1 << bit
    boxes[R.FLOOR50[0]] |= 1 << R.FLOOR50[1]
    for record, v in boxes.items():
        put(g, "memory%02d.tbox" % record, v)
    for k in R.SHARD_CHESTS:        # owns the GameCube Triforce Charts
        R._set_chart(g, k, "map.get_map", True)
    g[F["event.flags"][0] + 0x1C] |= 0x04
    g[F["event.flags"][0] + 0x88] |= 0x03
    g[F["collect.collect"][0] + 4] = 0
    put(g, "item.slot01", 0x78)
    put(g, "item.slot02", 0x22)
    W.put(g, F, "status_a.select_item", bytes([2, 1, 8, 0xFF, 0xFF]))
    return g


def gci(g, code=b"GZLE01"):
    return W.write_gci(code, [bytes(g), bytes(W.GAMEDATA_SIZE), bytes(W.GAMEDATA_SIZE)])


def convert(g, resolve=None):
    return W.read_hd(gc2hd.convert_gci(gci(g), resolve=resolve)[1])[0][0]


class RulesTest(unittest.TestCase):
    ALL = ["chart2", "chart4", "chart6", "chart7", "chart8", "horseshoe", "starbelt", "floor50", "marie"]

    def test_nothing_is_guessed(self):
        with self.assertRaises(gc2hd.NeedsChoice) as e:
            convert(everything_done())
        # the Pawprint chest needs no question once floor 50 was done (the heart piece is there in HD)
        self.assertEqual(e.exception.found, [(1, "Test", self.ALL)])
        self.assertIn("--resolve", e.exception.text())

    def test_done(self):
        out = convert(everything_done(), {None: "done"})
        self.assertEqual(get(out, "collect.triforce"), 0b11101010)
        for chart in (4, 6, 7):
            self.assertTrue(R._chart(out, chart))
            self.assertFalse(R._chart(out, chart, "map.complete_map"))
        self.assertTrue(R._chart(out, 8, "map.complete_map"))       # floor 50 heart piece
        self.assertFalse(R._chart(out, 2))                          # no shard chart left
        self.assertTrue(R._charm(out))
        self.assertEqual(R.find(out), [])
        self.assertEqual(R.broken(out), [])

    def test_replay(self):
        g = everything_done()
        out = convert(g, {None: "replay"})
        for record, bits, _ in R.SHARD_CHESTS.values():
            for bit in bits:
                self.assertFalse(R._chest(out, record, bit))
        self.assertFalse(R._chest(out, *R.FLOOR50))
        self.assertTrue(R._chest(out, 0xD, 2))                      # heart piece not twice
        self.assertFalse(R._event(out, R.MARIE_EVENT))
        self.assertEqual(out[F["event.flags"][0] + 0x88] & 3, 0)    # Ghost Ship is back
        self.assertEqual(get(out, "collect.triforce"), 0)
        self.assertEqual(R.find(out), [])

    def test_one_place(self):
        out = convert(everything_done(), gc2hd.parse_resolve(["done", "floor50=replay"]))
        self.assertFalse(R._chest(out, *R.FLOOR50))
        self.assertFalse(R._charm(out))
        for bad in ("yes", "floor50", "nowhere=done", "floor50=no"):
            with self.assertRaises(W.GciError):
                gc2hd.parse_resolve([bad])

    def test_pawprint_alone_and_held_shard(self):
        g = blank()
        put(g, "memory13.tbox", 1 << 2)
        put(g, "memory12.tbox", 1 << 10)        # Stone Watcher chart chest, shard already salvaged
        put(g, "collect.triforce", 1 << 6)
        R._set_chart(g, 7, "map.complete_map", True)
        with self.assertRaises(gc2hd.NeedsChoice) as e:
            convert(g)
        self.assertEqual(e.exception.found[0][2], ["pawprint"])
        out = convert(g, {None: "done"})
        self.assertTrue(R._chart(out, 8))
        self.assertFalse(R._chart(out, 7, "map.complete_map"))

    def test_buttons(self):
        out = convert(everything_done(), {None: "done"})
        self.assertEqual(W.get(out, F, "status_a.select_item"), bytes([0xFF, 0xFF, 8, 2, 1]))

    def test_hd_origin_is_left_alone(self):
        hd = gc2hd.convert_gci(gci(everything_done()), resolve={None: "done"})[1]
        back = W.write_gci(b"GZLE01", hd2gc.hd_to_gc_slots(hd))
        self.assertEqual(W.read_hd(gc2hd.convert_gci(back)[1])[0], W.read_hd(hd)[0])


def old_conversion(g, played=False):
    """what the converter before #1151 wrote"""
    hd = convert_without_rules(g)
    if played:
        slots, extras, _ = W.read_hd(hd)
        slot = bytearray(slots[0])
        slot[F["map.field_81"][0]] |= R.HD_DECIPHERED
        hd = W.write_hd([bytes(slot)] + slots[1:], extras)
    return hd


def convert_without_rules(g):
    return gc2hd.convert_gci(gci(g), rules=False)[1]


class RepairTest(unittest.TestCase):
    def test_detect_and_repair(self):
        raw = old_conversion(everything_done())
        slot = W.read_hd(raw)[0][0]
        self.assertEqual(R.broken(slot), RulesTest.ALL)
        same, notes, missing = W.repair_gc(raw, {})
        self.assertEqual(missing[0][2], RulesTest.ALL)
        fixed, notes, missing = W.repair_gc(raw, {None: "done"})
        self.assertFalse(missing)
        out = W.read_hd(fixed)[0][0]
        self.assertEqual(R.broken(out), [])
        self.assertEqual(out, convert(everything_done(), {None: "done"}))

    def test_played_save_keeps_hd_charts(self):
        g = blank()
        put(g, "memory13.tbox", 1 << 11)
        R._set_chart(g, 5, "map.get_map", True)
        R._set_chart(g, 8, "map.get_map", True)     # in a save HD wrote: Treasure Chart 46
        raw = old_conversion(g, played=True)
        fixed, _, _ = W.repair_gc(raw, {None: "done"})
        self.assertTrue(R._chart(W.read_hd(fixed)[0][0], 8))

    def test_healthy_and_cli(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            run = lambda *a: subprocess.run([sys.executable, str(HERE / "wwsave.py"), "repair-gc", *map(str, a)],
                                            capture_output=True, text=True)
            good = root / "good.sav"
            good.write_bytes(gc2hd.convert_gci(gci(blank()))[1])
            self.assertIn("nothing to repair", run(good).stdout)
            bad = root / "bad.sav"
            bad.write_bytes(old_conversion(everything_done()))
            self.assertEqual(run(bad, "-o", root / "out").returncode, gc2hd.NEEDS_CHOICE)
            self.assertFalse((root / "out").exists())
            self.assertEqual(run(bad, "--resolve", "done", "-o", root / "out").returncode, 0)
            self.assertEqual((root / "out/cking.sav.before-gc.bak").read_bytes(), bad.read_bytes())
            self.assertNotEqual(run(bad, "--resolve", "done", "-o", root / "out").returncode, 0)


def picture_block(detail=2, subject=103):
    block = bytearray(W.CARD_BLOCK)
    for i in range(0, 0x1EE0, 8):       # CMPR: red/blue blocks
        struct.pack_into(">HHI", block, i, 0xF800, 0x001F, 0x00005555 if i // 32 % 2 else 0)
    struct.pack_into(">IBB", block, 0x1EE0, subject, detail, 4)
    struct.pack_into(">H", block, 0x1FFE, sum(block[:0x1FFE]) & 0xFFFF)
    return bytes(block)


class CliTest(unittest.TestCase):
    def test_cli_exit_status_and_pictures(self):
        g = everything_done()
        put(g, "item_record.picture_num", 2)
        raw = bytearray(gci(g))
        for i in range(2):
            o = W.GCI_HEADER + (3 + i) * W.CARD_BLOCK
            raw[o:o + W.CARD_BLOCK] = picture_block()
        raw[W.GCI_HEADER + 4 * W.CARD_BLOCK] ^= 1       # second picture: bad checksum
        with tempfile.TemporaryDirectory() as tmp:
            src, out = Path(tmp) / "a.gci", Path(tmp) / "out"
            src.write_bytes(raw)
            cmd = [sys.executable, str(HERE / "gc2hd.py"), str(src), "-o", str(out)]
            r = subprocess.run(cmd, capture_output=True, text=True, stdin=subprocess.DEVNULL)
            self.assertEqual(r.returncode, gc2hd.NEEDS_CHOICE)
            self.assertIn("floor50", r.stdout)
            self.assertFalse(out.exists())
            r = subprocess.run(cmd + ["--resolve", "replay"], capture_output=True, text=True, check=True)
            self.assertIn("1 of 2 pictures could not be read", r.stdout)
            order = (out / "cking_pic_order0.sav").read_bytes()
            self.assertEqual(len(order), 205)
            self.assertEqual(order[192:], bytes([0]) + b"\xff" * 11 + bytes([1]))
            data = (out / "cking_pic0_0.sav").read_bytes()
            crc, zero, detail, used, colour, subject, size = struct.unpack(">IBBBBII", order[:16])
            self.assertEqual((zero, detail, used, colour, subject), (0, 2, 1, 1, 103))
            self.assertEqual(len(data), gcpicture.DATA_SIZE)
            self.assertEqual(crc, zlib.crc32(struct.pack(">I", size) + data))
            self.assertEqual((data[:2], data[size - 2:size]), (b"\xff\xd8", b"\xff\xd9"))
            empty = struct.unpack(">I", order[16:20])[0]
            self.assertEqual(empty, zlib.crc32(bytes(4 + gcpicture.DATA_SIZE)))


if __name__ == "__main__":
    unittest.main()
