#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Does skipping a cutscene leave the game as watching it does? (docs/cutscene-skip.md)

Plays the same start twice, hidden and silent: once watched (A turns the pages), once with + held at HOLD so the rest is
skipped. Then compares, once both are back in play: the save data by field, Link, the stage and the next stage, the
music, the number of events that ended, and the sounds started. Exit status 0: nothing differs but the clocks.

    cutscene_skip_scenario.py WWHD GAME SAVE WORK --state start.wwstate --hold 6 --end 60
                              [--warp 60:sea:44:0:3] [--press 1-1.1:8000] [--talk 3-40] [--env VAR=value ...]

SAVE is copied for each run. Times are seconds of game time from the origin (--origin, a TV frame). WORK/watch and
WORK/skip keep the traces and logs; they hold save data and stay out of git.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "savegame"))
import wwsave  # noqa: E402

PLUS, A = 0x0008, 0x8000
STAGE, SOUND = "104741E4", "101FFC78"  # game info + 0x5134; JAIZelBasic, its main track at +0x88
IDLE = {"4", "5"}  # Link stands: with or without one of his idle gestures
# The clocks run on with the number of steps; a page is turned at another moment than the watching player turns it.
CLOCKS = {"status_b.date_ipl", "status_b.time", "status_b.date"}


def launch(a, name, extra):
    out = a.work / name
    out.mkdir(parents=True)
    shutil.copytree(a.save, out / "save")
    env = dict(os.environ)
    env.pop("WAYLAND_DISPLAY", None)
    env.update({
        "WWHD_HIDDEN_WINDOWS": "1", "WWHD_NO_AUDIO": "1", "WWHD_NO_HOST_INPUT": "1", "WWHD_INTERP": "0",
        "WWHD_TEST_ORIGIN": str(a.origin), "WWHD_TEST_END": str(a.end), "WWHD_TEST_FIXED_SEED": "1",
        "WWHD_MOD_CUTSCENE_SKIP": "1", "WWHD_EVENT_TIMELINE": "events.txt", "WWHD_LINK_TRACE": "link.txt", "WWHD_SE_TRACE": "se.txt",
        "WWHD_SAVEINFO_DUMP": "end.bin", "WWHD_PLAYCTX_LOG": "1",
        "WWHD_MEM_DUMP": f"stage.bin:{STAGE}:20,music.bin:*{SOUND}+88:4",
    })
    if a.state:
        env["WWHD_PORTABLE_LOAD"] = str(a.state)
    if a.warp:
        env["WWHD_TEST_WARP_AT"] = a.warp
        env["WWHD_TEST_WARP_FORCE"] = "1"
    env.update(extra)
    env.update(v.split("=", 1) for v in a.env)
    with open(out / "log", "w") as log:
        return out, time.monotonic(), subprocess.Popen(
            [str(a.binary), "--game", str(a.game), "--save", "save"], cwd=out, env=env, stdout=log, stderr=log)


def finish(out, start, proc, limit):
    while proc.poll() is None and not (out / "test_done").exists():
        if time.monotonic() - start > limit:
            print(f"{out.name}: stopped after {limit} s without finishing")
            break
        time.sleep(0.2)
    else:
        time.sleep(0.5)
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
    return time.monotonic() - start


def last_record(path):
    data = path.read_bytes() if path.exists() else b""
    at, last = 0, b""
    while at + 28 <= len(data):
        size = struct.unpack_from("<I", data, at + 24)[0]
        if at + 28 + size > len(data):
            break
        last = data[at + 28:at + 28 + size]
        at += 28 + size
    return last


def field_name(offset):
    for name, (off, size) in wwsave.HD_FIELDS.items():
        if off <= offset < off + size:
            return name
    return f"beyond the file +{offset:X}"


def read(out):
    r = {}
    events = [line.split() for line in (out / "events.txt").read_text().splitlines()] if (out / "events.txt").exists() else []
    modes = [int(e[1]) != 0 for e in events if len(e) == 8]
    r["events ended"] = sum(1 for x, y in zip(modes, modes[1:]) if x and not y)
    r["in an event at the end"] = bool(modes and modes[-1])
    ends = [i for i in range(1, len(modes)) if modes[i - 1] and not modes[i]]
    r["steps"] = (len(modes), ends)
    link = [line.split() for line in (out / "link.txt").read_text().splitlines()] if (out / "link.txt").exists() else []
    link = [p for p in link if len(p) >= 18]
    r["Link"] = link[-1][5:9] + link[-1][13:15] if link else None  # procedure, position, facing
    stage = last_record(out / "stage.bin")
    r["stage"], r["next stage"] = stage[:12].hex(), stage[12:25].hex()
    r["stage name"] = stage[:8].split(b"\0")[0].decode("ascii", "replace")
    r["music"] = last_record(out / "music.bin").hex()
    r["save"] = (out / "end.bin").read_bytes() if (out / "end.bin").exists() else b""
    sounds = [line.split() for line in (out / "se.txt").read_text().splitlines()] if (out / "se.txt").exists() else []
    r["sounds"] = [(p[2], p[3]) for p in sounds if len(p) == 5]
    r["skips"] = re.findall(r"\[skip\] cutscene skip ends.*", (out / "log").read_text(errors="replace"))
    return r


def compare(w, s):
    bad = []
    for key in ("stage", "next stage", "music", "events ended", "in an event at the end"):
        if w[key] != s[key]:
            bad.append(f"{key}: watched {w[key]}, skipped {s[key]}")
    if not w["save"] or len(w["save"]) != len(s["save"]):
        bad.append("save data: missing in one of the runs")
    fields = {}
    for i, (x, y) in enumerate(zip(w["save"], s["save"])):
        if x != y:
            fields.setdefault(field_name(i), []).append(f"+{i:X} {x:02X}/{y:02X}")
    for name, where in fields.items():
        line = f"save {name}: {', '.join(where[:8])}{' ...' if len(where) > 8 else ''}"
        if name in CLOCKS:
            print("  clock, " + line)
        else:
            bad.append(line)
    if not w["Link"] or not s["Link"]:
        bad.append("Link: no trace in one of the runs")
    else:
        far = max(abs(float(x) - float(y)) for x, y in zip(w["Link"][1:4], s["Link"][1:4]))
        turn = abs((int(w["Link"][4]) - int(s["Link"][4]) + 0x8000) % 0x10000 - 0x8000)
        if far > 1 or turn > 0x100 or (w["Link"][0] != s["Link"][0] and not {w["Link"][0], s["Link"][0]} <= IDLE):
            bad.append(f"Link: watched {w['Link']}, skipped {s['Link']}")
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("binary", "game", "save", "work"):
        ap.add_argument(name, type=Path)
    ap.add_argument("--state", type=Path, help="portable state to start from")
    ap.add_argument("--warp", help="WWHD_TEST_WARP_AT: TV frame:stage:room:point[:layer]")
    ap.add_argument("--origin", type=int, default=300, help="TV frame at which the scenario's clock starts (default 300)")
    ap.add_argument("--hold", type=float, required=True, help="when + is held in the skipped run")
    ap.add_argument("--end", type=float, required=True, help="when both runs end; both must be back in play by then")
    ap.add_argument("--press", default="", help="presses both runs make (WWHD_TEST_PRESS)")
    ap.add_argument("--talk", help="FROM-TO: A twice a second in the watched run")
    ap.add_argument("--env", action="append", default=[], help="another VAR=value for both runs")
    ap.add_argument("--limit", type=float, default=0, help="host seconds before a run is stopped (default: end * 2 + 60)")
    a = ap.parse_args()
    for name in ("binary", "game", "save", "work", "state"):
        if getattr(a, name):
            setattr(a, name, getattr(a, name).resolve())
    if a.work.exists():
        ap.error("WORK exists already")
    taps = []
    if a.talk:
        lo, hi = map(float, a.talk.split("-"))
        taps = [f"{lo + i / 2:.2f}-{lo + i / 2 + 0.1:.2f}:{A:x}" for i in range(int((hi - lo) * 2))]
    shared = [a.press] if a.press else []
    hold = f"{a.hold}-{a.hold + 1.5}:{PLUS:x}"
    runs = [launch(a, "watch", {"WWHD_MOD_CUTSCENE_SKIP": "0", "WWHD_TEST_PRESS": ",".join(shared + taps)}),
            launch(a, "skip", {"WWHD_MOD_CUTSCENE_SKIP": "1", "WWHD_TEST_PRESS": ",".join(shared + [hold])})]
    limit = a.limit or a.end * 2 + 60
    with ThreadPoolExecutor(2) as pool:
        seconds = list(pool.map(lambda r: finish(*r, limit), runs))
    watched, skipped = (read(r[0]) for r in runs)
    for name, r, sec in (("watched", watched, seconds[0]), ("skipped", skipped, seconds[1])):
        steps, ends = r["steps"]
        print(f"{name}: {sec:.0f} s, {steps} steps, events ended at steps {ends}, stage {r['stage name']}, "
              f"{len(r['sounds'])} sounds, last {r['sounds'][-3:]}")
    for line in skipped["skips"]:
        print("  " + line)
    bad = compare(watched, skipped)
    if not skipped["skips"]:
        bad.append("no skip took place")
    for line in bad:
        print("DIFFERS " + line)
    print("same state" if not bad else f"{len(bad)} differences")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
