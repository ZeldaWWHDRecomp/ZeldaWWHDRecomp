# SPDX-License-Identifier: MPL-2.0
"""The install folder the game works with (runtime/src/mods/code_mods.cpp startup, WWHD_INSTALL_DIR), for every layout
setup makes: fake installs in a temporary folder, started the way setup's launchers start them, with
install_folder_probe as the game. Usage: test_install_folder.py <install_folder_probe>"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "installer"))
import setup  # noqa: E402

PROBE = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else ""
EXE = "wwhd.exe" if os.name == "nt" else "wwhd"
NORMAL, SEED = "a" * 64, "b" * 64


class InstallFolder(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="wwhd install ")).resolve()
        self.addCleanup(shutil.rmtree, self.root, True)
        self.data = self.root / "Wind Waker data"
        (self.data / "randomizer").mkdir(parents=True)
        (self.data / "install.json").write_text("{}")
        (self.data / "guest-sdk.json").write_text("{}")
        (self.data / "randomizer" / "seeds.json").write_text(json.dumps(
            {"format": 1, "seeds": [{"id": "0123456789abcdef", "builds": {"plain": SEED}}]}))
        files = self.data / "randomizer" / "seeds" / "0123456789abcdef" / "out" / "code"
        files.mkdir(parents=True)
        (files / "cking.rpx").write_text("randomized")

    def exe(self, folder):
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copy2(PROBE, folder / EXE)
        return folder / EXE

    def run_game(self, command, cwd, **env):
        clean = {k: v for k, v in os.environ.items() if not k.startswith("WWHD_")}
        p = subprocess.run([str(c) for c in command], cwd=cwd, env=dict(clean, **env), stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, text=True, timeout=60)
        self.assertEqual(p.returncode, 0, p.stderr)
        return p.stdout.strip()

    def check(self, command, cwd, **env):
        r = json.loads(self.run_game(command, cwd, **env))
        self.assertEqual(Path(r["install"]).resolve(), self.data, r)
        self.assertEqual(Path(r["config"]).resolve(), self.data / "guest-sdk.json", r)
        self.assertEqual(r["seeds"], 1, r)
        return r

    def select(self, fingerprint, exe_text=None, copy=None):
        """a build in code-builds, chosen as setup's code_mods.rebuild does"""
        cache = self.data / "code-builds" / fingerprint[:16]
        (cache / "bin").mkdir(parents=True)
        exe = cache / "bin" / EXE
        if copy:
            shutil.copy2(copy, exe)
        else:
            exe.write_text(exe_text)
            exe.chmod(0o755)
        (cache / "ready.json").write_text(json.dumps({"fingerprint": fingerprint, "hooks": False}))
        (self.data / "code-mods-active.json").write_text(json.dumps(
            {"state": "ready", "hooks": False, "fingerprint": fingerprint, "exe": str(exe), "user_dir": ""}))
        return exe

    def app(self):
        """setup's own app (mac_app): the game binary is in the app, everything else in the data folder"""
        exe = self.exe(self.root / "built")
        app = self.root / "Applications" / "Wind Waker HD.app"
        with mock.patch.object(setup, "game_icon_png", return_value=None):
            setup.mac_app(str(app), str(exe), str(self.data), "v0.6.0")
        return app / "Contents" / "MacOS"

    def test_bin(self):
        # a portable release, and the non-portable installs on Windows and Linux
        exe = self.exe(self.data / "bin")
        self.check([exe, "--game", "game", "--save", "save"], self.data)
        self.check([exe], self.root)

    def test_decomp(self):
        # outside a portable release the decomp version is in DATA/decomp/bin; alone in an install it can be in DATA/bin
        self.check([self.exe(self.data / "decomp" / "bin")], self.data, WWHD_PROBE_DECOMP="1")
        self.check([self.exe(self.data / "bin")], self.data, WWHD_PROBE_DECOMP="1")

    @unittest.skipIf(os.name == "nt", "a shell script")
    def test_linux_launcher(self):
        with mock.patch.object(setup, "desktop_entry_path", return_value=str(self.root / "none.desktop")):
            play = setup.linux_launchers(str(self.data), str(self.exe(self.data / "bin")), desktop_entry=False)
        self.check([play], self.root)

    @unittest.skipUnless(sys.platform == "darwin", "the macOS app")
    def test_mac_app(self):
        macos = self.app()
        for command in ([macos / "launch"], [macos / "wwhd"]):
            r = self.check(command, self.root)
            self.assertEqual(Path(r["app"]).resolve(), macos.parents[1])
            self.check(command, self.root, WWHD_PROBE_DECOMP="1")  # (an install with only the decomp version)

    @unittest.skipUnless(sys.platform == "darwin", "the macOS app")
    def test_mac_app_starts_the_selected_game(self):
        macos = self.app()
        # the app's own build is chosen (setup keeps a copy of it in code-builds): the app itself plays it
        self.select(NORMAL, copy=macos / "wwhd")
        r = self.check([macos / "launch"], self.root)
        self.assertEqual(Path(r["exe_dir"]).resolve(), macos)
        # a randomized game is chosen: its build plays, and knows the install and the app (its settings)
        self.select(SEED, '#!/bin/sh\necho "seed|$WWHD_INSTALL_DIR|$WWHD_APP_BUNDLE|$*"\n')
        out = self.run_game([macos / "launch"], self.root)
        self.assertEqual(out, "seed|%s|%s|--game game --save save" % (self.data, macos.parents[1]))
        # its files are gone: the app's own build again (randomizer_fallback.h)
        shutil.rmtree(self.data / "randomizer" / "seeds")
        r = self.check([macos / "launch"], self.root)
        self.assertEqual(Path(r["exe_dir"]).resolve(), macos)
        self.assertFalse((self.data / "code-mods-active.json").exists())

    @unittest.skipUnless(sys.platform == "darwin", "the macOS app")
    def test_mac_app_without_its_data_folder(self):
        macos = self.app()
        (self.data / "install.json").unlink()
        r = json.loads(self.run_game([macos / "wwhd"], self.root))
        self.assertEqual(Path(r["install"]).resolve(), macos.parent)

    @unittest.skipIf(os.name == "nt", "the game ends when it starts the other build there")
    def test_selected_game_from_bin(self):
        exe = self.exe(self.data / "bin")
        self.select(SEED, '#!/bin/sh\necho "seed|$WWHD_INSTALL_DIR"\n')
        self.assertEqual(self.run_game([exe], self.data), "seed|%s" % self.data)

    def test_a_hidden_job_keeps_its_build(self):
        # #1101: setup's warm and models step start the game they prepare for (WWHD_KEEP_BUILD=1): it plays itself,
        # not the selected build (which would run outside setup, hidden, and keep running)
        exe = self.exe(self.data / "bin")
        self.select(SEED, '#!/bin/sh\necho "seed|$WWHD_INSTALL_DIR"\n')
        r = self.check([exe], self.data, WWHD_KEEP_BUILD="1")
        self.assertEqual(Path(r["exe_dir"]).resolve(), self.data / "bin")


if __name__ == "__main__":
    unittest.main()
