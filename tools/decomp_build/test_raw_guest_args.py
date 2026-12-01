#!/usr/bin/env python3
"""No decompiled source turns a guest string's or function's guest address back into a host pointer (#178).

gabi.h's ArgPack decides by is_guest whether a char pointer argument of a guest call is a host string literal
(replaced by its registered guest copy, guest_str) or already a guest address, and the same for function pointers
(guest_fn). `reinterpret_cast<const char*>(gabi::guest_str("..."))` hands it a guest address typed as a host pointer.
On the Steam Deck (setup's Linux decomp build: zig's non-PIE image at 16 MB) 0x10167234 counted as a host literal,
guest_str found no copy and stopped the game with SIGILL (agl::CascadeShadow::initializeUnits, "shadow_unit_%d";
agl::RootNode::setNodeMeta had the same form). The literal itself (or the u32) is what the source passes.

With the decompilation of the submodule (decomp/, or WWHD_DECOMP_DIR)."""
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
DECOMP = os.environ.get("WWHD_DECOMP_DIR") or os.path.join(ROOT, "decomp")

# a cast to a pointer type around gabi::guest_str / guest_str_site / guest_fn (C++ cast or C-style cast)
CAST = re.compile(r"(?:reinterpret_cast\s*<[^<>;]*\*[^<>;]*>\s*\(|\(\s*(?:const\s+)?[A-Za-z_][\w:]*\s*(?:const\s*)?\*\s*\))"
                  r"\s*(?:gabi::)?guest_(?:str|str_site|fn)\s*\(")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def scan(root):
    """[(path, line, text)] of every such cast in root's C++ sources"""
    found = []
    for dp, _, files in os.walk(root):
        for fn in sorted(files):
            if not fn.endswith((".cpp", ".h", ".hpp", ".inc")):
                continue
            path = os.path.join(dp, fn)
            with open(path, encoding="utf-8", errors="replace") as f:
                text = strip_comments(f.read())
            for m in CAST.finditer(text):
                line = text.count("\n", 0, m.start()) + 1
                found.append((os.path.relpath(path, root), line, text.splitlines()[line - 1].strip()))
    return found


class RawGuestArgs(unittest.TestCase):
    def test_pattern(self):
        bad = ['f(x, reinterpret_cast<const char*>(gabi::guest_str("shadow_unit_%d")), 1);',
               'f(reinterpret_cast<const char *>( gabi::guest_str("%s%s")));',
               'f((const char*)gabi::guest_str("a"));',
               'f(reinterpret_cast<void (*)()>(gabi::guest_fn((const void*)&g)));',
               'f((char *) guest_str_site(Site{}, "a"));']
        good = ['f(x, "shadow_unit_%d", 1);',
                'u32 a = gabi::guest_str("a");',
                'p->mText = gabi::at<be<u8>>(gabi::guest_str("depth_shadow"));',
                'f(gabi::guest_fn(reinterpret_cast<const void*>(&g)));',
                '// reinterpret_cast<const char*>(gabi::guest_str("old form"))']
        for s in bad:
            self.assertTrue(CAST.search(strip_comments(s)), s)
        for s in good:
            self.assertFalse(CAST.search(strip_comments(s)), s)

    @unittest.skipUnless(os.path.isdir(os.path.join(DECOMP, "wwhd_src")), "no decompilation (git submodule update --init decomp)")
    def test_decomp_sources(self):
        found = scan(os.path.join(DECOMP, "wwhd_src"))
        self.assertEqual(found, [], "guest addresses cast back to host pointers (pass the literal or the u32):\n" +
                         "\n".join("%s:%d: %s" % f for f in found))


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1] + sys.argv[1:])
