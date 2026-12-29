#!/usr/bin/env python3
"""runtime/third_party/fsr3/{gpu,shaders} -> fsr3_sources.inc: every vendored FSR 3 shader file as {path, piece}
entries (the path relative to gpu/ or as shaders/<name>), its text in order as C++ raw string pieces of at most
8000 characters cut at line ends (compilers limit one string literal, MSVC also a concatenated one); line ends \\n.
Usage: python3 tools/fsr3_embed.py"""
import os
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "runtime", "third_party", "fsr3")
files = []
for sub in ("gpu", "shaders"):
    root = os.path.join(D, sub)
    for here, _, names in os.walk(root):
        for n in names:
            full = os.path.join(here, n)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            files.append((rel if sub == "gpu" else "shaders/" + rel, full))
files.sort()
with open(os.path.join(D, "fsr3_sources.inc"), "w", encoding="utf-8", newline="\n") as out:
    out.write("// the vendored FSR 3 shader files as {path, piece}: written by tools/fsr3_embed.py, do not edit\n")
    for rel, full in files:
        text = open(full, encoding="ascii").read().replace("\r\n", "\n")
        assert ")fsr3\"" not in text
        pieces, cur = [], ""
        for line in text.splitlines(keepends=True):
            if len(cur) + len(line) > 8000:
                pieces.append(cur)
                cur = ""
            cur += line
        pieces.append(cur)
        for p in pieces:
            out.write('{"%s", R"fsr3(' % rel + p + ')fsr3"},\n')
