#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""recomp.py's output files are LF on every platform, and each code file declares just what it uses:
python3 test_recomp_output.py

The decompilation's funcdb.py indexes the translated files in characters and reads them back with seek(), which uses
byte offsets; a CRLF file (text mode on Windows) shifts every function after the first line and fails the decomp build
in funcdb.Cfg. A file left as CRLF by an older run is rewritten, not taken as unchanged.
"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import recomp  # noqa: E402


class OutputNewlines(unittest.TestCase):
    def test_written_with_lf(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = os.path.join(temporary, "out.cpp")
            with recomp._Output(path) as f:
                f.write("void a() {\n}\nvoid b() {\n}\n")
            with open(path, "rb") as f:
                self.assertEqual(f.read(), b"void a() {\n}\nvoid b() {\n}\n")

    def test_a_crlf_file_is_rewritten(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = os.path.join(temporary, "out.cpp")
            with open(path, "wb") as f:
                f.write(b"void a() {\r\n}\r\n")
            with recomp._Output(path) as f:
                f.write("void a() {\n}\n")
            with open(path, "rb") as f:
                self.assertEqual(f.read(), b"void a() {\n}\n")


class PerFileDeclarations(unittest.TestCase):
    """#1028: a code file's text (an installed game's compiled-object key) changes only when something it uses does"""
    DECLS = [("f_02000000", "void f_02000000(Cpu* __restrict c);\n"),
             ("f_02000010", "void f_02000010(Cpu* __restrict c);\n"),
             ("f_02000020", "void f_02000020(Cpu* __restrict c);\n"),
             ("f_02000010_orig", "\n/* hooked */\nvoid f_02000010_orig(Cpu* __restrict c);\n"),
             ("hook_02000010", "void hook_02000010(Cpu* c);\n"),
             (None, "\n/* instruction-level hooks */\n"),
             ("imp_coreinit_OSFoo", "\n/* imported functions */\nvoid imp_coreinit_OSFoo(Cpu* c);\n")]
    TEXT = ("void f_02000000(Cpu* __restrict c) {\n    imp_coreinit_OSFoo(c);\n    MUSTTAIL return f_02000010_orig(c);\n}")

    def test_only_what_the_file_uses(self):
        self.assertEqual(recomp.declarations_for(self.TEXT, self.DECLS),
                         "void f_02000000(Cpu* __restrict c);\n\n/* hooked */\nvoid f_02000010_orig(Cpu* __restrict c);\n"
                         "\n/* imported functions */\nvoid imp_coreinit_OSFoo(Cpu* c);\n")

    def test_a_hook_elsewhere_leaves_the_file(self):
        # a new hooked function the file does not call (f_02000020 -> hook_02000020 / f_02000020_orig): the same text
        more = self.DECLS + [("f_02000020_orig", "void f_02000020_orig(Cpu* __restrict c);\n"),
                             ("hook_02000020", "void hook_02000020(Cpu* c);\n")]
        self.assertEqual(recomp.declarations_for(self.TEXT, more), recomp.declarations_for(self.TEXT, self.DECLS))

    def test_a_used_declaration_that_changes_changes_the_file(self):
        changed = [(n, l.replace("Cpu* c)", "Cpu* __restrict c)") if n == "imp_coreinit_OSFoo" else l)
                   for n, l in self.DECLS]
        self.assertNotEqual(recomp.declarations_for(self.TEXT, changed), recomp.declarations_for(self.TEXT, self.DECLS))

    def test_every_symbol_it_refers_to_is_declared(self):
        text = self.TEXT + "\nvoid x(Cpu* c) { ppc_host_call(c, hook_02000010); site_02000004(c); hookorig_02000010(c); }"
        decls = recomp.declarations_for(text, self.DECLS)
        for name in ("f_02000000", "f_02000010_orig", "hook_02000010", "imp_coreinit_OSFoo"):
            self.assertIn(" %s(" % name, decls)
        # (site_/hookorig_ without a declaration in DECLS: a symbol the header does not have is not invented)
        self.assertNotIn("site_02000004", decls)


if __name__ == "__main__":
    unittest.main()
