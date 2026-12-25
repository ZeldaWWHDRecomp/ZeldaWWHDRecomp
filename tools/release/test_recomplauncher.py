#!/usr/bin/env python3
"""recomplauncher.json (docs/recomplauncher.md): the rules of its format that it relies on, and that what it names is
what setup, the game's launcher and the release packaging really have. No network, no game.

python3 tools/release/test_recomplauncher.py
"""
import json
import os
import re
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.dont_write_bytecode = True
sys.path[:0] = [HERE, os.path.join(ROOT, "tools", "installer")]
import guard  # noqa: E402
import package  # noqa: E402
import setup  # noqa: E402

with open(os.path.join(ROOT, "recomplauncher.json"), encoding="utf-8") as f:
    TEXT = f.read()
M = json.loads(TEXT)


def read(*parts):
    with open(os.path.join(ROOT, *parts), encoding="utf-8") as f:
        return f.read()


class Format(unittest.TestCase):
    def test_top_level(self):
        self.assertEqual(M["format"], 1)
        self.assertLess(len(TEXT.encode()), 1 << 20)  # the limit for one inside an AppImage
        # the schema refuses other keys, and a file that does not fit is skipped whole
        self.assertLessEqual(set(M), {"$schema", "format", "repo", "inputs", "start", "prepare", "settings", "saves"})
        self.assertLessEqual(set(M["start"]), {"program", "args", "env"})
        self.assertLessEqual(set(M["prepare"]), {"program", "args", "label", "done", "env", "keeps_copy", "options"})

    def test_inputs(self):
        ids = [i["id"] for i in M["inputs"]]
        self.assertEqual(len(ids), len(set(ids)))
        # Easy Setup needs "start" and the player's copy
        self.assertEqual(M["inputs"][0]["id"], "game")
        self.assertEqual(M["inputs"][0].get("role", "game"), "game")
        for i in M["inputs"]:
            self.assertRegex(i["id"], r"^[A-Za-z0-9_-]{1,64}$")
            self.assertTrue(i["label"])
            self.assertLessEqual(set(i), {"id", "label", "help", "role", "optional", "shared", "formats", "check"})
            if "shared" in i:  # a shared key: role key, not optional, no formats
                self.assertEqual((i["shared"], i["role"], i.get("optional", False)), ("wiiu.common-key", "key", False))
                self.assertNotIn("formats", i)
                continue
            self.assertTrue(i["formats"])
            for f in i["formats"]:
                self.assertIn(f["type"], ("file", "folder"))
                for e in f.get("extensions", []):
                    self.assertRegex(e, r"^[A-Za-z0-9]+$")
                for r in f.get("requires", []):
                    self.assertIn(r, ids[1:])

    def test_placeholders_and_saves(self):
        ids = {i["id"] for i in M["inputs"]}
        for a in M["prepare"]["args"]:
            for name in re.findall(r"\{([^}]*)\}", a):
                self.assertIn(name.partition("input:")[2], ids)
                # flag and file in one argument, so an input that is not asked for leaves no flag behind
                self.assertRegex(a, r"^--[a-z-]+=\{input:[a-z-]+\}$")
        for p in M["saves"]:
            self.assertTrue(p.startswith("{install}/"), p)
            self.assertNotIn("..", p)

    def test_settings(self):
        for s in M["settings"]:
            self.assertEqual(s["in"], "args")
            self.assertTrue(s["id"] and s["label"])
            self.assertGreaterEqual(len(s["choices"]), 2)
            for c in s["choices"]:
                self.assertEqual(set(c), {"label", "args"})

    def test_no_keys(self):
        self.assertIsNone(re.search(r"(?<![0-9a-fA-F])[0-9a-fA-F]{32}(?![0-9a-fA-F])", TEXT))


class MatchesThePort(unittest.TestCase):
    def test_programs_are_the_ones_releases_have(self):
        made = {package.SETUP_APP + ".exe", package.SETUP_APP + ".app", "wind-waker-hd", "WindWakerHD.AppImage",
                "tools/Setup in Terminal.command", "tools/setup-in-terminal.sh"}
        for p in M["start"]["program"] + M["prepare"]["program"]:
            self.assertIn(p, made)
        source = read("tools", "release", "package.py")
        for p in ("Setup in Terminal.command", "setup-in-terminal.sh"):
            self.assertIn('"tools", "%s"' % p, source)

    def test_setup_takes_the_arguments(self):
        with tempfile.TemporaryDirectory() as d:
            image, key = os.path.join(d, "a game.wux"), os.path.join(d, "a.key")
            open(image, "w").close()
            for source, want in ((image, "image"), (d, "game_dir")):
                values = {"game": source, "disc-key": key, "common-key": key}
                argv = ["setup.py"] + [re.sub(r"\{input:([a-z-]+)\}", lambda m: values[m[1]], a)
                                       for a in M["prepare"]["args"]]
                seen = {}
                with mock.patch.object(sys, "argv", argv), mock.patch.object(setup, "run",
                                                                            lambda args, ui: seen.update(a=args) or 0):
                    self.assertEqual(setup.main(), 0)
                a = seen["a"]
                self.assertEqual(getattr(a, want), source)
                self.assertEqual((a.disc_key, a.common_key, a.yes, a.no_launch), (key, key, True, True))

    def test_settings_arguments_reach_the_game(self):
        header, main = read("tools", "installer", "gui", "game_args.h"), read("runtime", "src", "main.cpp")
        for s in M["settings"]:
            for c in s["choices"]:
                for a in c["args"]:
                    self.assertIn(a, setup.GAME_FLAGS)
                    self.assertIn('"%s"' % a, header)
                    self.assertIn('"%s"' % a, main)

    def test_progress_lines(self):
        lines = []
        with mock.patch.dict(os.environ, {"RECOMPLAUNCHER": "1"}), mock.patch.object(setup, "say", lines.append):
            setup.step(3, 4, "Compiling")
        self.assertIn("progress 0.50 Compiling", lines)

    def test_unpacked_appimage_is_portable(self):
        with tempfile.TemporaryDirectory() as d:
            pkg, per_user = os.path.join(d, "pkg"), os.path.join(d, "per-user")
            os.makedirs(os.path.join(pkg, "sdk"))
            open(os.path.join(pkg, "sdk", "manifest.json"), "w").close()
            env = {"RECOMPLAUNCHER": "1"}
            with mock.patch.object(setup, "legacy_data_dir", lambda: per_user):
                self.assertTrue(setup.launcher_portable(pkg, env))
                self.assertFalse(setup.launcher_portable(pkg, {}))
                self.assertFalse(setup.launcher_portable(pkg, dict(env, APPIMAGE="x.AppImage")))
                os.makedirs(per_user)
                open(os.path.join(per_user, "install.json"), "w").close()
                self.assertFalse(setup.launcher_portable(pkg, env))  # an earlier installation keeps its save
                os.makedirs(os.path.join(pkg, "data"))
                open(os.path.join(pkg, "data", "install.json"), "w").close()
                self.assertTrue(setup.launcher_portable(pkg, env))

    def test_packaged_and_accepted_by_the_guard(self):
        with tempfile.TemporaryDirectory() as d:
            pkg = os.path.join(d, "WindWakerHD-test")
            package.copy_launcher_manifest(ROOT, pkg)
            package.make_zip(pkg, pkg + ".zip")
            with __import__("zipfile").ZipFile(pkg + ".zip") as z:
                self.assertIn("WindWakerHD-test/recomplauncher.json", z.namelist())
            run = __import__("subprocess").run([sys.executable, guard.__file__, pkg, pkg + ".zip"],
                                               capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("copy_launcher_manifest(ROOT, pkg)", read("tools", "release", "package.py"))


if __name__ == "__main__":
    unittest.main()
