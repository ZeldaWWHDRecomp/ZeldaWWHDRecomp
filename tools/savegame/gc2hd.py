#!/usr/bin/env python3
"""Convert a GameCube Wind Waker memory-card save (.gci, GZLE01 USA, GZLJ01 Japan or GZLP01 Europe) into a
Wind Waker HD save (cking.sav, Wii U / Cemu `save/user/` layout).

usage: gc2hd.py SAVE.gci -o OUTDIR [--resolve done|replay] [--drop-tingle-tuner] [--name NAME] [--quiet]
       gc2hd.py --batch SRC_DIR -o OUT_ROOT       (every .gci below SRC_DIR, one folder each)

Writes OUTDIR/cking.sav, and the Picto Box album (cking_pic*.sav) of files that have pictures. The
play log is not written: HD creates it.

HD moved some rewards (gc_rules.py). When a file has already done such a place, nothing is written
until a choice is made: a terminal asks, otherwise the exit status is 3 and the places are listed.
--resolve done gives HD's reward now, --resolve replay resets the place so it is collected in HD;
--resolve PLACE=done|replay answers for one place.
See README.md for the field mapping.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gc_rules as R  # noqa: E402
import gcpicture  # noqa: E402
import wwsave as W  # noqa: E402

NEEDS_CHOICE = 3  # exit status


class NeedsChoice(Exception):
    """places that need `resolve`. .found: [(Quest Log 1..3, name, [gc_rules keys])]"""

    def __init__(self, found):
        super().__init__("some places need a choice")
        self.found = found

    def text(self):
        lines = ["HD moved some rewards. These places are already done in this save, and HD could no longer "
                 "give you what is there:"]
        for file, name, keys in self.found:
            lines.append("  Quest Log %d (%s):" % (file, name))
            lines += ["    %s: %s" % (k, R.describe(k)) for k in keys]
        lines.append("Choose how to resolve them (--resolve done or --resolve replay; --resolve PLACE=MODE for one):")
        lines += ["  %-7s %s" % (m, R.MODE_TEXT[m]) for m in R.MODES]
        return "\n".join(lines)


def parse_resolve(values):
    """--resolve arguments -> {place, or None for all: mode}"""
    out = {}
    for v in values or []:
        key, eq, mode = v.partition("=")
        if not eq:
            key, mode = None, key
        if mode not in R.MODES or (key is not None and key not in R.KEYS):
            raise W.GciError("--resolve takes done, replay or PLACE=done|replay (places: %s), not %r"
                             % (", ".join(R.KEYS), v))
        out[key] = mode
    return out


def resolve_places(buf, resolve, notes):
    """applies `resolve` to the places of one save block; returns those without an answer"""
    missing = []
    for key in R.find(buf):
        mode = resolve.get(key, resolve.get(None))
        if mode is None:
            missing.append(key)
        else:
            notes.append(R.resolve(buf, key, mode))
    return missing


def convert_slot(g, code, drop_tingle_tuner=False, name=None, resolve=None, rules=True):
    """one GameCube file (packed save data) -> (HD packed save data, HD extras, notes, places that
    still need a choice)"""
    notes = []
    hd = bytearray(W.GAMEDATA_SIZE)
    for f in W.FIELD_NAMES:                           # field by field through both layouts
        W.put(hd, W.HD_FIELDS, f, W.get(g, W.GC_FIELDS, f))
    new = W.gc_slot_is_new(g)

    # player names: GameCube keeps them in the info block (17 bytes, Shift-JIS on the Japanese
    # disc); HD shows the UTF-16 name of its own per-file area. Japanese bytes are cleared in
    # the info block (HD's own files leave these fields empty).
    if code[3:4] == b"J":
        for f in ("info.player_name", "info.name_25", "info.name_36"):
            v = W.get(hd, W.HD_FIELDS, f)
            if any(b >= 0x80 for b in v):
                W.put(hd, W.HD_FIELDS, f, bytes(len(v)))
    gc_name = W.decode_gc_name(W.get(g, W.GC_FIELDS, "info.player_name"), code)
    if name is not None:
        hd_name = name[:8]
    elif new or not gc_name:
        hd_name = "Link"                               # HD default (027265E0)
    else:
        hd_name, why = W.hd_safe_name(gc_name)
        if why:
            notes.append(why)

    # an unused GameCube file (no name) is copied as it is: starting a new game on it
    # re-initialises the data in both games
    if not new:
        # HD marks a used file by its save counter (info +0x10, u16, incremented by every save
        # in SaveMgr 02721A68, capped at 9999); 0 shows "New Game" in the HD file select.
        # GameCube leaves this field 0 and marks a used file by the player name instead.
        cnt = W.get(hd, W.HD_FIELDS, "info.save_count")
        if cnt == b"\0\0":
            W.put(hd, W.HD_FIELDS, "info.save_count", b"\0\x01")
            notes.append("save counter 0 -> 1")
        # Tingle Tuner (GameCube, item 0x21 in inventory slot 7): HD uses the same item number and
        # slot for the Tingle Bottle, handed out by the same Tingle Island event, so by default the
        # item becomes the Tingle Bottle. --drop-tingle-tuner removes it instead.
        if W.get(hd, W.HD_FIELDS, "item.slot07") == b"\x21":
            if drop_tingle_tuner:
                W.put(hd, W.HD_FIELDS, "item.slot07", b"\xff")
                W.put(hd, W.HD_FIELDS, "get_item.slot07", b"\x00")
                sel = bytearray(W.get(hd, W.HD_FIELDS, "status_a.select_item"))
                for i, v in enumerate(sel):
                    if v == 7:
                        sel[i] = 0xFF
                W.put(hd, W.HD_FIELDS, "status_a.select_item", bytes(sel))
                notes.append("Tingle Tuner removed")
            else:
                notes.append("Tingle Tuner -> Tingle Bottle (same item number 0x21)")
        # Lenzo's Picto Box test (#306, wwsave.lenzo_stage): HD gives the Deluxe Picto Box for the
        # third picto and has no Forest Firefly step, so a file saved while Lenzo waited for the
        # firefly gets the Deluxe Picto Box, as HD would have given it (the test stays passed).
        if W.picto_test_stuck(hd, W.HD_FIELDS):
            W.grant_deluxe_picto_box(hd, W.HD_FIELDS)
            notes.append("Lenzo's test passed, Forest Firefly not shown -> Deluxe Picto Box (as in HD)")

    missing = []
    # GameCube never counts saves: a card file with a counter was written from an HD save (hd2gc.py),
    # so its charts and chests already mean what they mean in HD
    if rules and not new and W.get(g, W.GC_FIELDS, "info.save_count") == b"\0\0":
        notes += R.prepare(hd)
        missing = resolve_places(hd, resolve or {}, notes)

    extras = W.hd_extra_defaults()
    extras["name"] = hd_name
    return bytes(hd), extras, notes, missing


def convert_gci(raw, drop_tingle_tuner=False, name=None, resolve=None, rules=True):
    """-> (game code, cking.sav bytes, [per-file report]). Raises NeedsChoice when a place needs an
    answer in `resolve` (parse_resolve). rules=False copies the data only (round-trip checks)."""
    code, slots = W.read_gci(raw)
    out_slots, out_extras, report, open_places = [], [], [], []
    for s, g in enumerate(slots):
        if g is None:
            raise W.GciError("file %d: both copies on the card have a bad checksum" % (s + 1))
        hd, extras, notes, missing = convert_slot(g, code, drop_tingle_tuner, name, resolve, rules)
        if missing:
            open_places.append((s + 1, extras["name"], missing))
        out_slots.append(hd)
        out_extras.append(extras)
        report.append((s, W.gc_slot_is_new(g), W.decode_gc_name(W.get(g, W.GC_FIELDS, "info.player_name"), code),
                       extras["name"], notes))
    if open_places:
        raise NeedsChoice(open_places)
    if code == b"GZLP01":
        language = W.gc_pal_language(raw)
        for extras in out_extras:
            player = bytearray(extras["player"])
            player[4] = language  # saved per-slot options, copied to runtime options on load
            extras["player"] = bytes(player)
        report[0][4].append("PAL language %s -> HD per-slot options (console language still selects text)" %
                            W.PAL_LANGUAGES[language])
    return code, W.write_hd(out_slots, out_extras), report


def album_files(raw):
    """({file name: bytes} for the Picto Box pictures on the card, {file index: note})"""
    _, slots = W.read_gci(raw)
    files, notes = {}, {}
    for s, g in enumerate(slots):
        if g is None or W.gc_slot_is_new(g):
            continue
        blocks = gcpicture.gc_pictures(raw, s, g)
        count = W.get(g, W.GC_FIELDS, "item_record.picture_num")[0]
        if blocks:
            files.update(gcpicture.album(s, blocks))
            notes[s] = "%d Picto Box picture(s) carried over" % len(blocks)
        if len(blocks) < count:
            notes[s] = "%d of %d pictures could not be read from the card and are left out" % (
                count - len(blocks), count)
    return files, notes


def ask_resolve(need, resolve):
    """asks in a terminal; None: cancelled"""
    print(need.text())
    while True:
        try:
            a = input("done, replay or cancel? ").strip().lower()
        except EOFError:
            return None
        if a in R.MODES:
            return {**resolve, None: a}
        if a == "cancel":
            return None


def convert_file(path, outdir, drop_tingle_tuner=False, name=None, quiet=False, resolve=None, ask=False):
    raw = open(path, "rb").read()
    try:
        code, sav, report = convert_gci(raw, drop_tingle_tuner, name, resolve)
    except NeedsChoice as need:
        resolve = ask_resolve(need, resolve or {}) if ask else None
        if resolve is None:
            raise
        code, sav, report = convert_gci(raw, drop_tingle_tuner, name, resolve)
    pictures, picture_notes = album_files(raw)
    for s, note in picture_notes.items():
        report[s][4].append(note)
    os.makedirs(outdir, exist_ok=True)
    for filename, data in pictures.items():
        with open(os.path.join(outdir, filename), "wb") as f:
            f.write(data)
    with open(os.path.join(outdir, "cking.sav"), "wb") as f:
        f.write(sav)
    if not quiet:
        print("%s (%s) -> %s/cking.sav" % (path, code.decode(), outdir))
        for s, new, gname, hname, notes in report:
            print("  file %d: %s%s" % (s + 1, "empty" if new else "%r -> %r" % (gname, hname),
                                       ("  [" + "; ".join(notes) + "]") if notes else ""))
    return code, report


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("gci", nargs="?")
    ap.add_argument("-o", "--out", required=True, help="output folder (batch: root folder)")
    ap.add_argument("--batch", metavar="SRC_DIR", help="convert every .gci below SRC_DIR")
    ap.add_argument("--drop-tingle-tuner", action="store_true",
                    help="remove the Tingle Tuner instead of turning it into the Tingle Bottle")
    ap.add_argument("--name", help="player name for all three files (default: the GameCube name)")
    ap.add_argument("--resolve", action="append", metavar="[PLACE=]done|replay",
                    help="what to do with done places whose HD reward differs")
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()
    try:
        resolve = parse_resolve(a.resolve)
    except W.GciError as e:
        ap.error(str(e))
    if a.batch:
        bad = 0
        for root, _, files in sorted(os.walk(a.batch)):
            for fn in sorted(files):
                if not fn.lower().endswith(".gci"):
                    continue
                rel = os.path.relpath(os.path.join(root, fn), a.batch)
                folder = rel[:-4].replace(os.sep, "-").replace(" ", "_")
                try:
                    convert_file(os.path.join(root, fn), os.path.join(a.out, folder, "user"),
                                 a.drop_tingle_tuner, a.name, a.quiet, resolve)
                except NeedsChoice as e:
                    bad += 1
                    print("%s: not converted.\n%s" % (rel, e.text()), file=sys.stderr)
                except (W.GciError, W.HdError) as e:
                    bad += 1
                    print("%s: %s" % (rel, e), file=sys.stderr)
        sys.exit(1 if bad else 0)
    if not a.gci:
        ap.error("give a .gci file or --batch DIR")
    try:
        convert_file(a.gci, a.out, a.drop_tingle_tuner, a.name, a.quiet, resolve,
                     ask=sys.stdin.isatty() and not a.quiet)
    except NeedsChoice as e:
        print(e.text())
        print("Nothing was written.")
        sys.exit(NEEDS_CHOICE)
    except (W.GciError, W.HdError, OSError) as e:
        sys.exit("%s: %s" % (a.gci, e))


if __name__ == "__main__":
    main()
