#!/usr/bin/env python3
"""tools/decomp_build/gen.py on a small synthetic decompilation (no game files, no submodule needed)."""
import json
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "recomp"))
import builds as game_builds  # noqa: E402
sys.path.insert(0, HERE)


def runtime_hook():
    """some function the runtime hooks (a non-site entry of tools/recomp/hooks*.txt)"""
    entries, _ = game_builds.read_hooks(game_builds.hook_files(os.path.join(ROOT, "tools", "recomp")),
                                        game_builds.canonical_build())
    return next(canon for site, canon, _, _ in entries if not site)

# a minimal stand-in for the decompilation's tools/verify/specfile.py (its gated_specs and expanded_lines)
SPECFILE_STUB = """import os
def gated_specs(units_dir):
    out = []
    for r, ds, fs in os.walk(units_dir):
        if r == units_dir:
            ds[:] = [d for d in ds if d != "shared" and not d.startswith("_")]
        out += [os.path.relpath(os.path.join(r, f), units_dir)[:-4] for f in fs if f.endswith(".txt")]
    return sorted(out)
def expanded_lines(path):
    out = []
    for line in open(path):
        f = line.split("#")[0].split()
        if f and f[0] == "include":
            out += expanded_lines(os.path.join(os.path.dirname(os.path.abspath(__file__)), "units", f[1]))
        else:
            out.append(line)
    return out
"""


class GenTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.src = os.path.join(self.tmp.name, "decomp")
        self.out = os.path.join(self.tmp.name, "out")
        for d in ("wwhd_src", "tools/verify/include", "tools/verify/units"):
            os.makedirs(os.path.join(self.src, d))
        open(os.path.join(self.src, "tools/verify/include/gabi.h"), "w").close()
        hooked = runtime_hook()

        def write(rel, text):
            with open(os.path.join(self.src, rel), "w") as f:
                f.write(text)

        # a.cpp shared by two verify units (one game unit "a"); b.cpp verifies 0x02000100 too
        write("wwhd_src/a.cpp", "VERIFY(0x02000100, f_one)\nVERIFY(0x02000200, Cls::two)\n"
                                "/* VERIFY(0x02000300, commented) */\n// VERIFY(0x02000400, gone)\n"
                                "VERIFY(0x%08X, hooked_by_runtime)\n" % hooked)
        write("wwhd_src/a2.cpp", "VERIFY(0x02000500, \"quoted\")\n")
        write("wwhd_src/b.cpp", "VERIFY(0x02000100, dup)\nVERIFY(0x02000600, b_fn)\n")
        write("tools/verify/units/a.txt", "src wwhd_src/a.cpp\n")
        write("tools/verify/units/a_more.txt", "src wwhd_src/a.cpp wwhd_src/a2.cpp  # comment\n")
        write("tools/verify/units/bunit.txt", "src wwhd_src/b.cpp\n")
        write("tools/verify/units/empty.txt", "# no sources\n")
        self.hooked = hooked

    def tearDown(self):
        self.tmp.cleanup()

    def run_gen(self, *extra):
        r = subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), self.src, self.out, *extra],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def read(self, name):
        with open(os.path.join(self.out, name)) as f:
            return f.read()

    def test_mouse_camera_hooks_stay_in_runtime(self):
        # Recompiled camera bodies must retain the mouse sites in decomp builds too.
        with open(os.path.join(self.src, "wwhd_src/a2.cpp"), "a") as f:
            for addr in (0x024FA9C8, 0x0250D4E8, 0x0250FDC8):
                f.write("VERIFY(0x%08X, camera_%08X)\n" % (addr, addr))
        self.run_gen()
        excluded = self.read("excluded.txt")
        listed = self.read("decomp_hooks.txt")
        for addr in ("024FA9C8", "0250D4E8", "0250FDC8"):
            self.assertIn(addr, excluded)
            self.assertNotIn(addr, listed)

    def test_lists(self):
        out = self.run_gen()
        self.assertIn("2 game units, 4 functions decompiled, 2 excluded", out)
        listed = [l.split()[0] for l in self.read("decomp_hooks.txt").splitlines() if not l.startswith("#")]
        self.assertEqual(listed, ["02000100", "02000200", "02000500", "02000600"])
        excluded = self.read("excluded.txt")
        self.assertIn("%08X" % self.hooked, excluded)
        self.assertIn("already a runtime hook", excluded)
        self.assertIn("also verified in a (kept there)", excluded)
        # recomp.py reads the list with the hooks parser
        entries, _ = game_builds.read_hooks([os.path.join(self.out, "decomp_hooks.txt")], game_builds.canonical_build())
        self.assertEqual([e[1] for e in entries], [0x02000100, 0x02000200, 0x02000500, 0x02000600])

    def test_glue(self):
        self.run_gen()
        hooks = self.read("hooks.cpp")
        self.assertIn('void hook_02000500(Cpu* c) { decomp::call(c, 2); }', hooks)
        self.assertIn('{0x02000500u, 0, "\\"quoted\\"", f_02000500_orig}', hooks)
        self.assertIn('{"a_more", 0}', hooks)
        self.assertIn("const unsigned kNumSlots = 4;", hooks)
        units = self.read("units.cmake")
        self.assertIn('set(WWHD_DECOMP_UNIT_COUNT 2)', units)
        self.assertIn('set(WWHD_DECOMP_UNIT_1_NAME "bunit")', units)
        self.assertIn('#define DECOMP_UNIT "a"', self.read("glue/0.cpp"))
        units = json.loads(self.read("units.json"))
        self.assertEqual(units["functions"], 4)
        self.assertEqual([u["name"] for u in units["units"]], ["a", "bunit"])
        self.assertEqual(sorted(os.path.basename(x["path"]) for x in units["units"][0]["sources"]), ["a.cpp", "a2.cpp"])
        self.assertTrue(units["units"][0]["glue"].endswith(os.path.join("glue", "0.cpp")))

    def test_hook_shards(self):
        # the same entry points, 3 per file after the tables; one file again removes the shards
        self.run_gen()
        whole = self.read("hooks.cpp")
        entries = [l for l in whole.splitlines() if l.startswith("void hook")]
        self.assertEqual(len(entries), 4)
        self.assertIn('"%s"' % os.path.join(self.out, "hooks.cpp").replace("\\", "/"), self.read("units.cmake"))
        self.run_gen("--hook-shard", "3")
        tables = self.read("hooks.cpp")
        self.assertEqual(tables, whole.replace("\n".join(entries) + "\n", ""))
        shards = [self.read("hooks_1.cpp"), self.read("hooks_2.cpp")]
        self.assertFalse(os.path.exists(os.path.join(self.out, "hooks_3.cpp")))
        got = [l for s in shards for l in s.splitlines() if l.startswith("void hook")]
        self.assertEqual(got, entries)
        self.assertEqual([len([l for l in s.splitlines() if l.startswith("void hook")]) for s in shards], [3, 1])
        for s in shards:
            self.assertIn('#include "decomp/decomp.h"', s)
            self.assertNotIn("g_slots[]", s)
        units = self.read("units.cmake")
        self.assertIn("set(WWHD_DECOMP_HOOK_SOURCES\n  \"%s\"\n  \"%s\"\n  \"%s\")" % tuple(
            os.path.join(self.out, f).replace("\\", "/") for f in ("hooks.cpp", "hooks_1.cpp", "hooks_2.cpp")), units)
        self.run_gen()
        self.assertEqual(self.read("hooks.cpp"), whole)
        self.assertFalse(os.path.exists(os.path.join(self.out, "hooks_1.cpp")))

    def test_frame_exact(self):
        # `framexact FUNC RET` lines of a unit spec: listed functions only (0x02000700 is not decompiled)
        with open(os.path.join(self.src, "tools/verify/units/bunit.txt"), "a") as f:
            f.write("framexact 02000600 02000650\nframexact 02000700 0BADC0DE  # not listed\n")
        self.run_gen()
        self.assertEqual([l.split()[0] for l in self.read("frame_exact.txt").splitlines()], ["02000600"])
        hooks = self.read("hooks.cpp")
        self.assertIn("const uint32_t kFrameExact[] = {0x02000600u};", hooks)
        self.assertIn("const unsigned kNumFrameExact = 1;", hooks)

    def test_no_frame_exact(self):
        self.run_gen()
        self.assertEqual(self.read("frame_exact.txt"), "")
        self.assertIn("const uint32_t kFrameExact[] = {0u};\nconst unsigned kNumFrameExact = 0;", self.read("hooks.cpp"))

    def test_unchanged_outputs_keep_their_time(self):
        self.run_gen()
        p = os.path.join(self.out, "hooks.cpp")
        os.utime(p, (1, 1))
        with open(os.path.join(self.src, "tools/verify/units/empty2.txt"), "w") as f:  # a new input: gen.py runs
            f.write("# no sources either\n")
        self.run_gen()
        self.assertEqual(os.path.getmtime(p), 1)

    def test_unchanged_inputs_skip_the_run(self):
        first = self.run_gen()
        self.assertTrue(os.path.isfile(os.path.join(self.out, "gen.inputs.sha256")))
        os.remove(os.path.join(self.out, "units.json"))  # (to see whether the second run writes it)
        os.remove(os.path.join(self.out, "functions.tsv"))
        with open(os.path.join(self.out, "functions.tsv"), "w") as f:
            f.write("")
        # an output missing: gen.py runs again
        self.assertEqual(self.run_gen(), first)
        self.assertTrue(os.path.isfile(os.path.join(self.out, "units.json")))
        # unchanged: nothing written, the first run's messages printed again
        os.utime(os.path.join(self.out, "functions.tsv"), (1, 1))
        with open(os.path.join(self.out, "functions.tsv"), "w") as f:
            f.write("marker")
        self.assertEqual(self.run_gen(), first)
        self.assertEqual(self.read("functions.tsv"), "marker")
        # a changed source or another argument: it runs
        with open(os.path.join(self.src, "wwhd_src/b.cpp"), "a") as f:
            f.write("VERIFY(0x02000700, b_two)\n")
        self.run_gen()
        self.assertIn("02000700", self.read("functions.tsv"))
        with open(os.path.join(self.out, "functions.tsv"), "w") as f:
            f.write("marker")
        self.run_gen("--jobs", "1")
        self.assertIn("02000700", self.read("functions.tsv"))

    def test_unmarked_shared_source_does_not_join(self):
        # c1/c2 share only c_pending.cpp (no VERIFY marks: support code): two game units, each with its copy
        with open(os.path.join(self.src, "wwhd_src/c_pending.cpp"), "w") as f:
            f.write("void stub() {}\n")
        for u, fn in (("c1", "0x02000800"), ("c2", "0x02000900")):
            with open(os.path.join(self.src, "wwhd_src/%s.cpp" % u), "w") as f:
                f.write("VERIFY(%s, f_%s)\n" % (fn, u))
            with open(os.path.join(self.src, "tools/verify/units/%s.txt" % u), "w") as f:
                f.write("src wwhd_src/%s.cpp wwhd_src/c_pending.cpp\n" % u)
        self.assertIn("4 game units", self.run_gen())
        units = self.read("units.cmake")
        self.assertIn('_NAME "c1")', units)
        self.assertIn('_NAME "c2")', units)
        self.assertEqual(units.count("wwhd_src/c_pending.cpp\""), 3)  # c1, c2 and the configure dependencies

    def test_specfile_specs(self):
        # a decompilation with tools/verify/specfile.py: specs in sub-folders and `include` lines are read as its
        # gates read them; units/shared/ (fragments) and units/_NAME/ (self-tests, diagnosis) are left out
        with open(os.path.join(self.src, "tools/verify/specfile.py"), "w") as f:
            f.write(SPECFILE_STUB)
        for d in ("tools/verify/units/shared", "tools/verify/units/dsub", "tools/verify/units/_diag"):
            os.makedirs(os.path.join(self.src, d))
        with open(os.path.join(self.src, "wwhd_src/d.cpp"), "w") as f:
            f.write("VERIFY(0x02000A00, f_d)\n")
        with open(os.path.join(self.src, "wwhd_src/diag.cpp"), "w") as f:
            f.write("VERIFY(0x02000B00, f_diag)\n")
        with open(os.path.join(self.src, "tools/verify/units/shared/d_src.txt"), "w") as f:
            f.write("src wwhd_src/d.cpp\n")
        with open(os.path.join(self.src, "tools/verify/units/dsub/case.txt"), "w") as f:
            f.write("include shared/d_src.txt\n")
        with open(os.path.join(self.src, "tools/verify/units/_diag/probe.txt"), "w") as f:
            f.write("src wwhd_src/diag.cpp\n")
        self.assertIn("3 game units, 5 functions decompiled", self.run_gen())
        self.assertIn("02000A00\tdsub__case\tf_d", self.read("functions.tsv"))
        self.assertNotIn("02000B00", self.read("decomp_hooks.txt"))
        units = self.read("units.cmake")
        self.assertIn('_NAME "dsub__case")', units)
        self.assertIn("units/shared/d_src.txt", units)   # include fragments are configure dependencies
        self.assertIn("tools/verify/specfile.py", units)

    def test_verify_only_and_missing_sources_are_skipped(self):
        # a harness control variant (its source under tools/verify/units/) defines a game function again, and a
        # spec of generated sources that are not in the tree: neither is game code
        os.makedirs(os.path.join(self.src, "tools/verify/units/ctl"))
        with open(os.path.join(self.src, "tools/verify/units/ctl/variant.cpp"), "w") as f:
            f.write("VERIFY(0x02000C00, f_variant)\n")
        with open(os.path.join(self.src, "tools/verify/units/ctl_variant.txt"), "w") as f:
            f.write("src tools/verify/units/ctl/variant.cpp wwhd_src/b.cpp\n")
        with open(os.path.join(self.src, "tools/verify/units/generated.txt"), "w") as f:
            f.write("src build/gen_variants/x.cpp\n")
        out = self.run_gen()
        self.assertIn("2 game units, 4 functions decompiled", out)
        self.assertIn("2 verify units skipped", out)
        self.assertNotIn("02000C00", self.read("decomp_hooks.txt"))
        skipped = self.read("skipped.txt")
        self.assertIn("ctl_variant", skipped)
        self.assertIn("verify-only source tools/verify/units/ctl/variant.cpp", skipped)
        self.assertIn("source not in the tree: build/gen_variants/x.cpp", skipped)
        self.assertEqual(self.read("skipped.txt"), skipped)

    def test_verify_named(self):
        with open(os.path.join(self.src, "wwhd_src/b.cpp"), "a") as f:
            f.write('VERIFY_NAMED(0x02000700, static_cast<void (C::*)(int)>(&C::set), "&C::set(int)");\n')
        self.run_gen()
        self.assertIn("02000700\tbunit\t&C::set(int)", self.read("functions.tsv"))

    def test_glued_source_needs_the_game(self):
        with open(os.path.join(self.src, "wwhd_src/b.cpp"), "a") as f:
            f.write("/* WWHD glue (tools/verify/autoglue.py)\n*/\n")
        r = subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), self.src, self.out], capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("WWHD_DECOMP_GAME", r.stderr)

    def test_glue_without_assets_py(self):
        # a decompilation without tools/verify/assets.py (no model data headers): its glued sources still build
        def write(rel, text):
            with open(os.path.join(self.src, rel), "w") as f:
                f.write(text)
        write("tools/verify/mkimage.py", "import sys\nopen(sys.argv[2], 'wb').close()\n")
        write("tools/verify/autoglue.py", "class GlueError(Exception): pass\n"
                                          "def transform(text, path): return text + '// glued\\n'\n"
                                          "def include_closure(text, path): return []\n")
        with open(os.path.join(self.src, "wwhd_src/b.cpp"), "a") as f:
            f.write("/* WWHD glue (tools/verify/autoglue.py)\n*/\n")
        rpx = os.path.join(self.tmp.name, "cking.rpx")
        open(rpx, "wb").close()
        r = subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), self.src, self.out, "--game", rpx, "--jobs", "1"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("1 of 3 sources glued, 0 model data headers", r.stdout)
        with open(os.path.join(self.out, "glued/wwhd_src/b.cpp")) as f:
            self.assertIn("// glued", f.read())
        self.assertNotIn("assets.py", self.read("units.cmake"))  # no configure dependency on a missing file

    def test_glue_bss_from_given_game(self):
        # autoglue's bss_ranges() reads the decompilation's own game/code/cking.rpx, which the decompilation as it
        # ships does not have: gen.py gives it the NOBITS sections of the --game RPX instead
        import struct
        def write(rel, text):
            with open(os.path.join(self.src, rel), "w") as f:
                f.write(text)
        write("tools/verify/mkimage.py", "import sys\nopen(sys.argv[2], 'wb').close()\n")
        write("tools/verify/autoglue.py", "import os\nclass GlueError(Exception): pass\n_bss = None\n"
                                          "def bss_ranges():\n    global _bss\n    if _bss is None:\n"
                                          "        open(os.path.join(os.path.dirname(__file__), '..', '..', 'game', 'code', "
                                          "'cking.rpx'), 'rb')\n    return _bss\n"
                                          "def transform(text, path): return text + '// bss %r\\n' % bss_ranges()\n"
                                          "def include_closure(text, path): return []\n")
        with open(os.path.join(self.src, "wwhd_src/b.cpp"), "a") as f:
            f.write("/* WWHD glue (tools/verify/autoglue.py)\n*/\n")
        # a minimal big-endian ELF: the null section, .bss (NOBITS at 0x10000000, 0x100 bytes), .shstrtab
        names = b"\0.bss\0.shstrtab\0"
        shoff = 0x34 + len(names)
        hdr = bytearray(0x34)
        hdr[:6] = b"\x7fELF\x01\x02"
        struct.pack_into(">I", hdr, 0x20, shoff)
        struct.pack_into(">HHH", hdr, 0x2E, 40, 3, 2)
        shdrs = bytes(40) + struct.pack(">10I", 1, 8, 3, 0x10000000, 0, 0x100, 0, 0, 4, 0) \
            + struct.pack(">10I", 6, 3, 0, 0, 0x34, len(names), 0, 0, 1, 0)
        rpx = os.path.join(self.tmp.name, "cking.rpx")
        with open(rpx, "wb") as f:
            f.write(bytes(hdr) + names + shdrs)
        r = subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), self.src, self.out, "--game", rpx, "--jobs", "1"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        with open(os.path.join(self.out, "glued/wwhd_src/b.cpp")) as f:
            self.assertIn("// bss [(268435456, 256)]", f.read())

    def test_port_sites_moved_in_game_build_only(self):
        """port_sites.py: a decompiled function whose source carries the port hook lists its instruction hook as moved
        (recomp.py then keeps no function for it), only with --game-build; without the marker, never"""
        import port_sites
        site = port_sites.SITES[0]
        os.makedirs(os.path.join(self.src, os.path.dirname(site["path"])), exist_ok=True)
        with open(os.path.join(self.src, site["path"]), "w") as f:
            f.write("VERIFY(0x%08X, procTactWait)\nif (x %s) {}\n" % (site["func"], site["marker"]))
        with open(os.path.join(self.src, "tools/verify/units/tact.txt"), "w") as f:
            f.write("src %s\n" % site["path"])
        moved = "# moved-site %08X" % site["site"]
        self.run_gen()
        self.assertIn("%08X" % site["func"], self.read("decomp_hooks.txt"))
        self.assertNotIn(moved, self.read("decomp_hooks.txt"))
        self.run_gen("--game-build")
        self.assertIn(moved, self.read("decomp_hooks.txt"))
        entries, _ = game_builds.read_hooks([os.path.join(self.out, "decomp_hooks.txt")], game_builds.canonical_build())
        self.assertNotIn(site["site"], {canon for _, canon, _, _ in entries})  # a comment for the hook reader
        with open(os.path.join(self.src, site["path"]), "w") as f:
            f.write("VERIFY(0x%08X, procTactWait)\n" % site["func"])
        self.run_gen("--game-build")
        self.assertNotIn(moved, self.read("decomp_hooks.txt"))

    def test_port_sites_option_moved_unwired(self):
        """port_sites.py OPTION sites (Invert camera left/right, #604): moved whenever the function is decompiled (game
        build), so they never keep it recompiled; without the marker hooks.cpp lists them in kUnwiredSites (the option is
        off), with it not"""
        import port_sites
        site = next(s for s in port_sites.SITES if s.get("option"))
        os.makedirs(os.path.join(self.src, os.path.dirname(site["path"])), exist_ok=True)
        with open(os.path.join(self.src, "tools/verify/units/opt.txt"), "w") as f:
            f.write("src %s\n" % site["path"])
        moved = "# moved-site %08X" % site["site"]
        unwired = "kUnwiredSites[] = {0x%08Xu" % site["site"]
        with open(os.path.join(self.src, site["path"]), "w") as f:
            f.write("VERIFY(0x%08X, updatePad)\n" % site["func"])
        self.run_gen()
        self.assertNotIn(moved, self.read("decomp_hooks.txt"))  # not a game build: as before
        self.assertIn("kNumUnwiredSites = 0;", self.read("hooks.cpp"))
        self.run_gen("--game-build")
        self.assertIn(moved, self.read("decomp_hooks.txt"))
        self.assertIn("unwired:", self.read("decomp_hooks.txt"))
        self.assertIn(unwired, self.read("hooks.cpp"))
        with open(os.path.join(self.src, site["path"]), "w") as f:
            f.write("VERIFY(0x%08X, updatePad)\nx = %s, this, y);\n" % (site["func"], site["marker"]))
        self.run_gen("--game-build")
        self.assertIn(moved, self.read("decomp_hooks.txt"))
        self.assertNotIn("unwired:", self.read("decomp_hooks.txt"))
        self.assertIn("kNumUnwiredSites = 0;", self.read("hooks.cpp"))

    def test_port_sites_empty_moved_with_function(self):
        """port_sites.EMPTY: a retired empty site moves whenever its function is decompiled (game build), marker or not"""
        import port_sites
        e = port_sites.EMPTY[0]
        path = "wwhd_src/d/actor/empty.cpp"
        os.makedirs(os.path.join(self.src, os.path.dirname(path)), exist_ok=True)
        with open(os.path.join(self.src, path), "w") as f:
            f.write("VERIFY(0x%08X, someFunction)\n" % e["func"])
        with open(os.path.join(self.src, "tools/verify/units/empty.txt"), "w") as f:
            f.write("src %s\n" % path)
        moved = "# moved-site %08X" % e["site"]
        self.run_gen()
        self.assertNotIn(moved, self.read("decomp_hooks.txt"))
        self.run_gen("--game-build")
        self.assertIn(moved, self.read("decomp_hooks.txt"))

    def test_port_sites_are_hooks_with_handlers(self):
        """every port_sites.py site is an instruction hook (tools/recomp/hooks*.txt); every site a point names
        (MACRO(0xSITE) has a row in the port's table for it; every EMPTY site's handler is the empty retired SITE()"""
        import glob
        import re
        import port_sites
        entries, _ = game_builds.read_hooks(game_builds.hook_files(os.path.join(ROOT, "tools", "recomp")),
                                            game_builds.canonical_build())
        sites = {canon for site, canon, _, _ in entries if site}
        runtime = {}
        for f in glob.glob(os.path.join(ROOT, "runtime", "src", "**", "*.cpp"), recursive=True):
            with open(f, encoding="utf-8", errors="replace") as fh:
                runtime[f] = fh.read()
        for s in port_sites.SITES + port_sites.EMPTY:
            self.assertIn(s["site"], sites, "%08X" % s["site"])
        for s in port_sites.SITES:
            if re.match(r"PORT_\w+\(0x%08X$" % s["site"], s["marker"]):
                # the port's table row: {0xSITE, site_SITE, ...} (or the handler chosen by its address)
                self.assertTrue(any(re.search(r"0x%08X\b" % s["site"], t) and "wwhd_" in t for t in runtime.values()),
                                "no port point for %08X" % s["site"])
        game_hooks = runtime[os.path.join(ROOT, "runtime", "src", "game_hooks.cpp")]
        retired = game_hooks[game_hooks.index('#define SITE(addr) extern "C" void site_##addr(Cpu*) {}'):
                             game_hooks.index("#undef SITE")]
        for e in port_sites.EMPTY:
            self.assertIn("SITE(%08X)" % e["site"], retired)
            defs = [f for f, t in runtime.items() if "site_%08X(" % e["site"] in t]
            self.assertEqual(defs, [], "%08X has a handler besides the empty one" % e["site"])

    def test_missing_tree(self):
        r = subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), os.path.join(self.tmp.name, "nothing"), self.out],
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("git submodule update --init decomp", r.stderr)


class FastRewriteTest(unittest.TestCase):
    def test_rewrites(self):
        sys.path.insert(0, HERE)
        import gen
        t = ("a = gabi::call<u8*>(0x02555D0C); b = gabi::call<be<u32>>(0x0273AD10, 4); c = gabi::call<void>(x, 1); "
             "call_ptr<u32>(t, h); gabi::call_ptr(f, s); o->call_ptr(1); p.tail_ptr(2); gabi::call_ptr_site<R>(1); "
             "!call_ptr<bool>(a); gabi::tail_ptr<void, u8*>(f, p); n::call_ptr<int>(x);")
        self.assertEqual(gen.fast_rewrite(t, False, False), (t, 0))
        got, n = gen.fast_rewrite(t, True, True)
        self.assertEqual(n, 6)
        self.assertEqual(got, (
            "a = gabi::hcall<0x02555D0C, u8*>(); b = gabi::hcall<0x0273AD10, be<u32>>(4); c = gabi::call<void>(x, 1); "
            "gabi::call_ptr_ic<decltype([]{}), u32>(t, h); gabi::call_ptr_ic<decltype([]{})>(f, s); o->call_ptr(1); "
            "p.tail_ptr(2); gabi::call_ptr_site<R>(1); !gabi::call_ptr_ic<decltype([]{}), bool>(a); "
            "gabi::tail_ptr_ic<decltype([]{}), void, u8*>(f, p); n::call_ptr<int>(x);"))
        self.assertEqual(gen.fast_rewrite(t, True, False)[1], 2)
        self.assertEqual(gen.fast_rewrite(t, False, True)[1], 4)


    def test_stackarg_call(self):
        # --stackarg: only the listed stack-argument callees' constant-address do_call sites become do_call_sa
        sys.path.insert(0, HERE)
        import gen
        t = ("    gabi::do_call(gabi::cpu, args, 0x02011D2C, 0);\n"
             "    gabi::do_call(gabi::cpu, p, 0x025580FC, 2);\n"
             "    gabi::do_call(gabi::cpu, args, 0x02011D30, 0);\n"
             "    gabi::do_call(c, args, 0x02011D2C, 0);\n")
        got, n = gen.SA_CALL.subn(gen.sa_call, t)
        self.assertEqual(n, 2)
        self.assertIn("gabi::do_call_sa<0x02011D2C>(gabi::cpu, args, 0);", got)
        self.assertIn("gabi::do_call_sa<0x025580FC>(gabi::cpu, p, 2);", got)
        self.assertIn("gabi::do_call(gabi::cpu, args, 0x02011D30, 0);", got)
        self.assertIn("gabi::do_call(c, args, 0x02011D2C, 0);", got)


class LongPathsTest(unittest.TestCase):
    """longpaths.longpath (Windows extended-length paths) and the decomp build's reads of the decompilation through it:
    the decompilation's deepest unit specs exceed MAX_PATH below a deep Windows folder (a release in Downloads)"""

    def test_rules(self):
        import longpaths
        lp = lambda p: longpaths.longpath(p, windows=True)  # noqa: E731
        P = "\\\\?\\"
        self.assertEqual(lp("C:\\Users\\u\\Downloads\\x.txt"), P + "C:\\Users\\u\\Downloads\\x.txt")
        self.assertEqual(lp("C:/Games/WindWakerHD/data"), P + "C:\\Games\\WindWakerHD\\data")
        self.assertEqual(lp("C:\\a\\.\\b\\\\c\\..\\d\\"), P + "C:\\a\\b\\d")
        self.assertEqual(lp("C:\\"), P + "C:\\")
        self.assertEqual(lp("\\\\server\\share\\wwhd\\x"), P + "UNC\\server\\share\\wwhd\\x")
        self.assertEqual(lp("//server/share/x"), P + "UNC\\server\\share\\x")
        self.assertEqual(lp("\\\\server\\share"), P + "UNC\\server\\share\\")
        # never a double prefix; a device path stays; a relative path cannot take the prefix
        for p in (P + "C:\\a\\b", P + "UNC\\server\\share\\x", "\\\\.\\pipe\\x", "units\\a.txt"):
            self.assertEqual(lp(p), p)
        self.assertEqual(lp(lp("C:\\a\\..\\b")), P + "C:\\b")
        self.assertEqual(longpaths.longpath("C:\\a", windows=False), "C:\\a")
        if not longpaths.native_windows():
            self.assertEqual(longpaths.longpath("/x/../y"), "/x/../y")

    def test_same_as_setup(self):
        # tools/installer/setup.py longpath, which setup's own file operations use, gives the same absolute paths
        import longpaths
        sys.path.insert(0, os.path.join(ROOT, "tools", "installer"))
        import setup
        for p in ("C:\\Users\\u\\Downloads\\W\\W\\data\\decomp-src\\0123456789ab\\tools\\verify\\units\\x.txt",
                  "D:/a/./b/../c", "C:\\", "\\\\server\\share\\d\\e", "\\\\server\\share", "\\\\?\\C:\\x"):
            self.assertEqual(longpaths.longpath(p, windows=True), setup.longpath(p, windows=True), p)

    def deep_tree(self, root):
        """a decompilation whose one unit spec has the deepest name of the real one (tools/verify/units/lib2_agl_18/...)
        -> that spec's path below root"""
        name = "nulltrap_witness_077_parameter_spatial_frame_camera_colors_tilted_modes_027CEB24_s1_i1_n1000"
        files = {"wwhd_src/a.cpp": "VERIFY(0x02000100, f_one)\n", "tools/verify/include/gabi.h": "",
                 "tools/verify/units/lib2_agl_18/%s.txt" % name: "src wwhd_src/a.cpp\n"}
        for rel, text in files.items():
            p = os.path.join(root, *rel.split("/"))  # (no "/" in a \\?\ path)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "w") as f:
                f.write(text)
        return os.path.join(root, *("tools/verify/units/lib2_agl_18/%s.txt" % name).split("/"))

    def test_reads_go_through_longpath(self):
        # simulated Windows: the decompilation is reached only through longpath (a mapping from a folder that does not
        # exist, standing for one deeper than MAX_PATH, to the real one). A unit spec's content then reaches gen.py's
        # inputs stamp and decl_table.py's / decl_cache.py's hashes (before: hashed as missing, so a changed spec did not
        # make gen.py run again)
        from unittest import mock
        import decl_cache
        import decl_table
        import gen
        with tempfile.TemporaryDirectory() as tmp:
            real, virt = os.path.join(tmp, "real"), os.path.join(tmp, "virtual-deeper-than-max-path")
            spec = self.deep_tree(real)

            def mapped(p, windows=None):
                p = os.fspath(p)
                return real + p[len(virt):] if p.startswith(virt) else p
            img, rpx, gdir = (os.path.join(tmp, n) for n in ("image.bin", "cking.rpx", "gen"))
            os.makedirs(gdir)
            for n in (img, rpx):
                open(n, "wb").close()

            def hashes():
                decl_cache._DIGESTS.clear()
                with mock.patch.object(gen, "longpath", mapped), mock.patch.object(decl_cache, "longpath", mapped), \
                        mock.patch.object(decl_table, "longpath", mapped):
                    units = os.path.join(virt, "tools", "verify", "units")
                    return (gen.inputs_stamp([], virt, os.path.join(tmp, "out"), None),
                            decl_table.inputs_hash(virt, gdir, img, rpx),
                            decl_cache.tree_files(units),
                            [os.path.relpath(p, virt) for p in decl_table.tree_files(units)],
                            decl_cache.file_digest(os.path.join(virt, os.path.relpath(spec, real))))
            first = hashes()
            rel = os.path.relpath(spec, os.path.join(real, "tools", "verify", "units"))
            self.assertEqual(first[2], [rel])  # (names below the root as given: no prefix, no mapping)
            self.assertEqual(first[3], [os.path.join("tools", "verify", "units", rel)])
            self.assertNotEqual(first[4], b"-")
            with open(spec, "a") as f:
                f.write("# changed\n")
            second = hashes()
            for k in (0, 1, 4):
                self.assertNotEqual(first[k], second[k], k)

    def test_gen_from_a_deep_folder(self):
        # natively, the reported case: a data folder of 150 characters (C:\\Users\\<user>\\Downloads\\<release>\\<release>\\data
        # is about 130), within what setup accepts for the decomp version (decomp_platform.DEEPEST_DECOMP_PATH), so the
        # sources stay within MAX_PATH while the deepest unit spec does not (on Windows without LongPathsEnabled gen.py
        # stopped there with "spec include not found"). The decompilation's specfile.py when the submodule has one that
        # opens the specs through its longpath, else (not on Windows) the stub
        import longpaths
        real = os.path.join(ROOT, "decomp", "tools", "verify", "specfile.py")
        stub = SPECFILE_STUB
        if os.path.isfile(real):
            with open(real) as f:
                stub = f.read()
        if longpaths.native_windows() and "def longpath" not in stub:
            self.skipTest("the decompilation's specfile.py has no longpath (an older pin)")
        with tempfile.TemporaryDirectory() as tmp:
            tmp = os.path.realpath(tmp)
            data = os.path.join(tmp, "x" * (150 - len(tmp) - 1 - len("\\WindWakerHD\\data")), "WindWakerHD", "data")
            self.assertEqual(len(data), 150)
            src = os.path.join(data, "decomp-src", "78fc1fc0043b")
            spec = self.deep_tree(longpaths.longpath(src))
            with open(os.path.join(longpaths.longpath(src), "tools", "verify", "specfile.py"), "w") as f:
                f.write(stub)
            spec = os.path.join(src, os.path.relpath(spec, longpaths.longpath(src)))
            self.assertGreater(len(spec), 259)
            self.assertLess(len(os.path.join(src, "wwhd_src", "a.cpp")), 259)
            out = os.path.join(tmp, "out")
            r = subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), src, out, "--no-game"],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            with open(os.path.join(out, "units.json")) as f:
                self.assertEqual([u["name"] for u in json.load(f)["units"]],
                                 ["lib2_agl_18__" + os.path.basename(spec)[:-4]])


if __name__ == "__main__":
    unittest.main()
