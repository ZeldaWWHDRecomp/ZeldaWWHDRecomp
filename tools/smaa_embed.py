#!/usr/bin/env python3
"""runtime/third_party/smaa/SMAA.hlsl -> smaa_source.inc: its text as C++ raw string pieces of at most 8000
characters (some compilers limit one string literal), cut at line ends; ASCII only. Usage: python3 tools/smaa_embed.py"""
import os
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "runtime", "third_party", "smaa")
# (its comments have a few Latin-1 characters: shader compilers get ASCII, those become "?")
text = open(os.path.join(D, "SMAA.hlsl"), encoding="latin-1").read().replace("\r\n", "\n")
text = "".join(c if ord(c) < 128 else "?" for c in text)
assert ")smaa\"" not in text
pieces, cur = [], ""
for line in text.splitlines(keepends=True):
    if len(cur) + len(line) > 8000:
        pieces.append(cur)
        cur = ""
    cur += line
pieces.append(cur)
with open(os.path.join(D, "smaa_source.inc"), "w", encoding="utf-8", newline="\n") as f:
    f.write("// SMAA.hlsl as C++ string pieces: written by tools/smaa_embed.py, do not edit\n")
    for p in pieces:
        f.write('R"smaa(' + p + ')smaa"\n')
