#!/usr/bin/env python3
"""Unit tests for the build registry and the address maps: python3 test_builds.py

No game files: the maps (tools/recomp/builds/*.json) are plain numbers, derived and checked from two
executables by tools/recomp/mkbuildmap.py (run that with both rpx files to check them against the
real binaries).
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import builds  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))


class Registry(unittest.TestCase):
    def test_canonical_is_usa_and_identity(self):
        usa = builds.canonical_build()
        self.assertEqual(usa.name, "USA")
        self.assertTrue(usa.canonical)
        for a in (0x02000020, 0x025F172C, 0x028F8250, 0x101F4BAC, 0x1046F0B0):
            self.assertEqual(usa.code(a), a)
            self.assertEqual(usa.data(a), a)
            self.assertFalse(usa.body_differs(a))

    def test_known_builds(self):
        names = {b.name for b in builds.all_builds()}
        self.assertIn("USA", names)
        self.assertIn("EU", names)
        self.assertIn("JP", names)
        self.assertEqual(builds.by_title("0005000010143600").name, "EU")
        self.assertEqual(builds.by_title("0005000010143400").name, "JP")
        self.assertEqual(builds.by_name("eu").title_id, "0005000010143600")
        self.assertIsNone(builds.by_name("nonesuch"))

    def test_titles_and_hashes_are_distinct(self):
        all_builds = builds.all_builds()
        self.assertEqual(len({b.title_id for b in all_builds}), len(all_builds))
        self.assertEqual(len({b.sha256 for b in all_builds}), len(all_builds))
        for b in all_builds:
            self.assertRegex(b.sha256, r"^[0-9a-f]{64}$")
            self.assertRegex(b.title_id, r"^00050000[0-9a-f]{8}$")


class Identify(unittest.TestCase):
    def test_a_file_that_is_no_build(self):
        with open(__file__, "rb"):
            self.assertIsNone(builds.identify(__file__))

    def test_by_sha256(self):
        usa = builds.canonical_build()
        self.assertEqual(builds.by_sha256(usa.sha256).name, "USA")
        self.assertIsNone(builds.by_sha256("0" * 64))


class Maps(unittest.TestCase):
    def setUp(self):
        self.eu = builds.by_name("EU")

    def test_bounds_refuse_unverified_addresses(self):
        for kind in ("code", "data"):
            lo, hi = self.eu.bounds[kind]
            translate = getattr(self.eu, kind)
            for address in (lo - 1, hi, 0xFFFFFFFF):
                with self.assertRaises(ValueError):
                    translate(address)
        with self.assertRaises(ValueError):
            self.eu.data(0x145AC92C)  # an allocation is not a mapped global

    def test_noncanonical_map_requires_bounds(self):
        with self.assertRaisesRegex(ValueError, "bounds"):
            builds.Build({"name": "EU", "title_id": "0005000010143600", "rpx_sha256": "0" * 64})

    def test_invalid_shift_tables_are_refused(self):
        for steps in (([8, 0], [4, 0]), ([4, 0], [4, 1]), ([4, -8],), ([4, 0x80000000],)):
            with self.assertRaises(ValueError):
                builds._Shift(steps)

    def test_steps_are_sorted_and_start_at_the_section(self):
        for shift in (self.eu._code, self.eu._data):
            self.assertEqual(shift.starts, sorted(shift.starts))
            self.assertEqual(len(set(shift.starts)), len(shift.starts))
        self.assertEqual(self.eu._code.starts[0], 0x02000020)   # .text of the USA build
        self.assertEqual(self.eu._data.starts[0], 0x10000000)   # .rodata

    def test_inverse_round_trip(self):
        probe = list(self.eu._code.starts) + [a + 4 for a in self.eu._code.starts] + \
                [a - 4 for a in self.eu._code.starts[1:]] + [0x02000020, 0x025F172C, 0x028F8250] + \
                [a for a, _, _, _ in self.eu.differing] + [b for _, _, b, _ in self.eu.differing]
        for a in probe:
            if self.eu.body_differs(a):
                continue   # see test_inside_a_differing_function_has_no_inverse
            self.assertEqual(self.eu.canon_code(self.eu.code(a)), a, "%08X" % a)

    def test_differing_function_entries_round_trip(self):
        """Their entry is still a one-to-one correspondence: only what is inside them is not."""
        for canon, _, addr, _ in self.eu.differing:
            self.assertEqual(self.eu.code(canon), addr, "%08X" % canon)
            self.assertEqual(self.eu.canon_code(addr), canon, "%08X" % addr)

    def test_inside_a_differing_function_has_no_inverse(self):
        """A function the build compiled shorter leaves canonical addresses past its end with no
        address of their own there (the next function's run already starts), so code() is only
        meaningful for a differing function's entry. Nothing may use those: body_differs() is what
        the recompiler and the hooks checks go by."""
        canon, canon_size, addr, size = next(d for d in self.eu.differing if d[3] < d[1])
        tail = canon + size + 4   # inside the canonical body, past the end of the build's
        self.assertTrue(self.eu.body_differs(tail))
        with self.assertRaises(ValueError):
            self.eu.code(tail)

    def test_known_addresses(self):
        # from the derivation (docs/builds.md): the first run is unshifted, the last is +0x8C0
        self.assertEqual(self.eu.code(0x02000020), 0x02000020)
        self.assertEqual(self.eu.code(0x028F8250), 0x028F8B10)
        self.assertEqual(self.eu.data(0x101F4BAC), 0x101F4BAC)
        self.assertEqual(self.eu.data(0x1048DBF8), 0x1048DC10)

    def test_body_differs_covers_the_regional_code(self):
        # the European language code the USA build does not have, and its neighbours
        self.assertTrue(self.eu.body_differs(0x025F8618))      # the player name for a message tag
        self.assertTrue(self.eu.body_differs(0x025F9448))      # SysSetting::update (the language reader)
        self.assertTrue(self.eu.body_differs(0x025FC3D0 + 4))  # inside putPlayerName
        self.assertFalse(self.eu.body_differs(0x025F9448 - 4))
        self.assertFalse(self.eu.body_differs(0x024FFC40))     # camera_draw: the same code in both
        self.assertEqual(len(self.eu.differing), 18)


class JapaneseMap(unittest.TestCase):
    """The Japanese build (tools/recomp/builds/jp.json): six more functions than the USA build, and members of
    g_dComIfG_gameInfo's dComIfG_play_c moved (mkbuildmap.py --layout; docs/builds.md)."""

    GAME_INFO = 0x1046F0B0

    def setUp(self):
        self.jp = builds.by_name("JP")

    def test_map_bridge_functions_are_the_same_code(self):
        # runtime/src/mods/map_hud.cpp installs the map/compass bridge only when every function it names is
        # unchanged in the build (guest_code_unchanged); the Japanese build keeps all of them
        import re
        with open(os.path.join(HERE, "..", "..", "runtime", "src", "mods", "map_hud.cpp"), encoding="utf-8") as f:
            names = {int(a, 16) for a in re.findall(r"CANONICAL_CODE_ID\(0x([0-9A-Fa-f]{8})\)", f.read())}
        self.assertGreaterEqual(len(names), 12)
        for a in sorted(names):
            self.assertFalse(self.jp.removed_function(a), "%08X" % a)
            self.assertFalse(any(s <= a < s + n for s, n, _, _ in self.jp.differing), "%08X" % a)

    def test_scene_choice_refuses_differing_message_constructors_on_jp(self):
        # runtime/src/mods/story_scene_choice.cpp requires guest_code_unchanged on the message-control
        # constructors (025F65F4, 025F7424, 025F7500): unchanged on EU, differing on JP.
        import re
        eu = builds.by_name("EU")
        with open(os.path.join(HERE, "..", "..", "runtime", "src", "mods", "story_scene_choice.cpp"), encoding="utf-8") as f:
            guarded = {int(a, 16) for a in re.findall(r"guest_code_unchanged\(0x([0-9A-Fa-f]{8})\)", f.read())}
        self.assertEqual(guarded, {0x025F65F4, 0x025F7424, 0x025F7500})
        for a in sorted(guarded):
            self.assertFalse(eu.body_differs(a), "%08X" % a)
            self.assertTrue(self.jp.body_differs(a), "%08X" % a)

    def test_known_addresses(self):
        self.assertEqual(self.jp.code(0x02000020), 0x02000020)
        self.assertEqual(self.jp.code(0x025200D4), 0x025200D8)    # dComIfGp_get
        self.assertEqual(self.jp.canon_code(0x025200D8), 0x025200D4)
        self.assertEqual(self.jp.data(self.GAME_INFO), self.GAME_INFO)

    def test_game_info_members_moved(self):
        gi = self.GAME_INFO
        self.assertEqual(self.jp.data(gi + 0x5134), gi + 0x5134)          # the stage name: before the shift
        self.assertEqual(self.jp.data(gi + 0x5AAC), gi + 0x5AAC)
        self.assertEqual(self.jp.data(gi + 0x5AB0), gi + 0x5AAC)          # from here 4 bytes earlier
        self.assertEqual(self.jp.data(gi + 0x5B34), gi + 0x5B30)          # mpPlayerPtr[0]: Link
        self.assertEqual(self.jp.data(gi + 0x5BEF), gi + 0x5BEA)          # the one member 5 bytes earlier
        self.assertEqual(self.jp.data(gi + 0x5BF0), gi + 0x5BEC)
        self.assertEqual(self.jp.data(gi + 0x62F4), gi + 0x62F0)          # its last word
        self.assertEqual(self.jp.data(gi + 0x62F8), gi + 0x62F0)          # the next global: 8 bytes earlier
        (layout,) = self.jp.layouts
        self.assertEqual(layout["name"], "g_dComIfG_gameInfo")

    def test_functions_only_one_build_has(self):
        self.assertEqual(len(self.jp.removed), 6)
        self.assertEqual(len(self.jp.inserted), 12)
        # two static initializers rewritten past pairing by code, paired by the initializer table
        self.assertEqual(self.jp.code(0x0202EABC), 0x0202EABC)
        self.assertEqual(self.jp.code(0x0264E754), 0x0264F2E4)
        self.assertTrue(self.jp.body_differs(0x0264E754))
        # the recompiler's name of an entry inside a function the build compiled differently maps back too
        inside = 0x0264F2E4 + 0x40
        self.assertEqual(self.jp.code(builds.BUILD_ONLY | inside), inside)
        with self.assertRaises(ValueError):
            self.jp.code(builds.BUILD_ONLY | 0x02000020)   # an address with a canonical counterpart
        removed, size = self.jp.removed[0]
        self.assertTrue(self.jp.removed_function(removed + size - 4))
        with self.assertRaisesRegex(ValueError, "does not have"):
            self.jp.code(removed)
        for addr, size in self.jp.inserted:
            for a in (addr, addr + size - 4):
                tag = self.jp.canon_code(a)
                self.assertTrue(builds.Build.build_only(tag))     # never a canonical address (f_8XXXXXXX)
                self.assertEqual(self.jp.code(tag), a)

    def test_inverse_round_trip(self):
        for a in list(self.jp._code.starts) + [a + 4 for a in self.jp._code.starts]:
            if self.jp.body_differs(a) or self.jp.removed_function(a) or not self.jp.bounds["code"][0] <= a < self.jp.bounds["code"][1]:
                continue
            self.assertEqual(self.jp.canon_code(self.jp.code(a)), a, "%08X" % a)

    def test_hooks_for_code_the_japanese_build_changed_are_skipped(self):
        entries, skipped = builds.read_hooks(builds.hook_files(), self.jp)
        self.assertIn(("hooks_language.txt", "USA"), skipped)
        self.assertIn(("hooks_options_order.txt", "USA, EU"), skipped)
        for site, canon, addr, where in entries:
            self.assertFalse(self.jp.removed_function(canon), where)


class Hooks(unittest.TestCase):
    """What the recompiler checks when it reads tools/recomp/hooks*.txt for a build."""

    def test_every_file_is_read_for_the_canonical_build(self):
        entries, skipped = builds.read_hooks(builds.hook_files(), builds.canonical_build())
        self.assertEqual(skipped, [])
        self.assertGreater(len(entries), 200)
        for site, canon, addr, where in entries:
            self.assertEqual(canon, addr)  # the canonical build is the identity
            self.assertTrue(0x02000000 <= canon < 0x02900000, where)

    def test_build_directive_skips_a_file(self):
        entries, skipped = builds.read_hooks(builds.hook_files(), builds.by_name("EU"))
        self.assertIn(("hooks_language.txt", "USA"), skipped)
        self.assertFalse(any(where.startswith("hooks_language.txt") for _, _, _, where in entries))

    def test_pirate_password_sites_apply_to_every_build(self):
        """The two d_a_knob00 sites (hooks_rtl.txt) are in the normal list, so every build gets them: the
        door functions (chkPassward 021A45C8, actionPassward2 021A4808) are the same code in EU and JP."""
        expected = {"USA": (0x021A4924, 0x021A4784), "EU": (0x021A4924, 0x021A4784),
                    "JP": (0x021A4928, 0x021A4788)}
        for build in builds.all_builds():
            entries, _ = builds.read_hooks(builds.hook_files(), build)
            sites = {canon: addr for site, canon, addr, where in entries
                     if site and where.startswith("hooks_rtl.txt") and 0x021A45C8 <= canon < 0x021A4A30}
            self.assertEqual(sites, dict(zip((0x021A4924, 0x021A4784), expected[build.name])), build.name)
            for func in (0x021A45C8, 0x021A4808):
                self.assertFalse(build.body_differs(func), build.name)
                self.assertFalse(build.removed_function(func), build.name)
                self.assertEqual(build.code(func) - func, build.code(0x021A4924) - 0x021A4924, build.name)

    def test_decomp_only_hooks_stay_out_of_the_normal_list(self):
        """decomp_only_hooks_*.txt (the scalable font stand-in) apply to every build, but only the decomp
        build reads them (recomp.py --decomp-hooks): the normal build runs the game's own code."""
        normal = builds.hook_files()
        decomp_only = builds.decomp_only_hook_files()
        self.assertIn("decomp_only_hooks_font.txt", [os.path.basename(p) for p in decomp_only])
        self.assertFalse(set(normal) & set(decomp_only))
        normal_addrs = {canon for _, canon, _, _ in builds.read_hooks(normal, builds.canonical_build())[0]}
        for build in builds.all_builds():
            entries, skipped = builds.read_hooks(decomp_only, build)
            self.assertEqual(skipped, [])
            self.assertEqual(len([e for e in entries if e[3].startswith("decomp_only_hooks_font.txt")]), 23)
            for site, canon, addr, where in entries:
                self.assertFalse(site, where)
                self.assertNotIn(canon, normal_addrs, where)
                self.assertTrue(0x028B2204 <= canon < 0x028E81E4, where)

    def test_no_instruction_site_patches_code_a_build_compiled_differently(self):
        """The invariant the recompiler enforces (recomp.py _check_hooks): an "@ADDR" hook patches
        one exact instruction, so its function must be the same code in that build. A new hook that
        breaks this for a build fails here, without needing the game."""
        for build in builds.all_builds():
            entries, _ = builds.read_hooks(builds.hook_files(), build)
            for site, canon, addr, where in entries:
                if site:
                    self.assertFalse(build.body_differs(canon),
                                     "%s: %08X is inside a function the %s build compiled differently"
                                     % (where, canon, build.name))


class NativeBoundaries(unittest.TestCase):
    def test_randomized_build_cannot_override_seed_code_with_decomp(self):
        from types import SimpleNamespace
        from unittest.mock import patch
        from recomp import Recompiler
        with patch('recomp.Program') as program:
            with self.assertRaisesRegex(ValueError, 'decompiled function replacements'):
                Recompiler('unused.rpx', SimpleNamespace(randomizer=True), decomp_hooks='decomp.txt')
            program.assert_not_called()

    def test_generated_identity_keeps_exact_rpx_hash_for_runtime_seed_check(self):
        from io import StringIO
        from recomp import Recompiler
        compiler = Recompiler.__new__(Recompiler)
        for identity in ('a'*64, 'b'*64):
            compiler.build = builds.Build(dict(name='USA', title_id='0005000010143599', rpx_sha256=identity))
            output = StringIO()
            compiler.write_build_map(output)
            self.assertIn('const char g_guest_build_rpx_sha256[] = "%s";' % identity, output.getvalue())

    def test_generated_map_lists_removed_functions(self):
        from io import StringIO
        from recomp import Recompiler
        compiler = Recompiler.__new__(Recompiler)
        for name, count in (('EU', 0), ('JP', 6)):
            compiler.build = builds.by_name(name)
            output = StringIO()
            compiler.write_build_map(output)
            text = output.getvalue()
            self.assertIn('const unsigned g_guest_removed_code_count = %d;' % count, text)
            self.assertIn('const GuestChanged g_guest_removed_code[] = {', text)
        a, size = builds.by_name('JP').removed[0]
        self.assertIn('{0x%08Xu, 0x%08Xu}' % (a, a + size), text)

    def test_hooks_and_sites_use_guarded_calls_in_each_symbol_map(self):
        from types import SimpleNamespace
        from recomp import Recompiler
        for address in (0x1000, 0x2000):
            compiler = Recompiler.__new__(Recompiler)
            compiler.p = SimpleNamespace(text_hi=address + 4, word=lambda _: 0x60000000)  # nop
            compiler.func_end = lambda _: address + 4
            compiler.hooks = {address}
            compiler.sites = {address}
            compiler.hooked_rc = set()
            compiler.mod_hooks = False
            compiler.preserve_registers = False
            compiler.imm_override = {}
            compiler.canon_of = {address: 0x1000}
            compiler.build = SimpleNamespace(canon_code=lambda a: a)
            emitted, count = compiler.emit_function(address)
            self.assertEqual(count, 1)
            self.assertIn("ppc_host_call(c, hook_00001000)", emitted)
            self.assertIn("ppc_host_call(c, site_00001000)", emitted)
            self.assertNotIn("hook_00001000(c)", emitted)
            self.assertNotIn("site_00001000(c)", emitted)


class BottleHooks(unittest.TestCase):
    def test_every_build_reads_the_bottle_hooks(self):
        """bottles_*hooks.txt are not hooks_*.txt: recomp.py adds them itself, for every build"""
        paths = [os.path.join(HERE, n) for n in ("bottles_hooks.txt", "bottles_font_hooks.txt")]
        for build in builds.all_builds():
            entries, skipped = builds.read_hooks(paths, build)
            self.assertEqual((len(entries), skipped), (24, []), build.name)
            for _, canon, addr, where in entries:
                self.assertEqual(addr, build.code(canon), where)
                if build.name != "USA":
                    self.assertFalse(build.body_differs(canon), "%s %s" % (build.name, where))


if __name__ == "__main__":
    unittest.main(verbosity=2)
