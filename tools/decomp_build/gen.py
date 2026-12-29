#!/usr/bin/env python3
"""Decomp build (CMake WWHD_DECOMP=ON, docs/decomp-build.md): which game functions run as compiled
decompiled source, and the generated glue for them.

usage: gen.py DECOMP_DIR OUT_DIR [--game RPX | --no-game] [--jobs N] [--game-build] [--hook-shard N]

DECOMP_DIR is the decompilation (the `decomp` submodule): DECOMP_DIR/wwhd_src (the source),
DECOMP_DIR/tools/verify/{include,src,units}. Every output goes to OUT_DIR (the CMake build directory,
never the source tree or the submodule) and is rewritten only when it changes:

  decomp_hooks.txt  the decompiled functions (canonical addresses). recomp.py --decomp-hooks routes
                    them through the runtime (hook_X); setup passes the same list to the recompiler.
  hooks.cpp         one slot per listed function and its hook_X entry point
                    (runtime/src/decomp/decomp.h: decompiled code or the recompiled f_X_orig)
  hooks_K.cpp       --hook-shard N: the hook_X entry points, N per file (K = 1, 2, ...), hooks.cpp then holds the
                    tables only. Each entry point compiles to the same code either way (g_slots is reached through
                    the GOT / an external symbol in both); one file of ~39000 entry points and the slot table takes
                    17-37 min at -O3 (the inliner's cost grows with the table and entry points together), the shards
                    seconds each, in parallel. units.cmake lists the files (WWHD_DECOMP_HOOK_SOURCES)
  guest_hooked.txt  --guest-hooks (fast mode): the decompiled functions code mods hook, for native_rules.py
  units.cmake       the game units and their source files, for CMakeLists.txt
  units.json        the same for setup (tools/installer/setup.py builds the decomp version)
  glue/N.cpp        per unit: tools/decomp_build/glue.cpp with the unit's name
  functions.tsv     address, unit, name of every listed function
  frame_exact.txt   the listed functions a unit spec marks frame-exact (`framexact FUNC RET`): the runtime
                    keeps the dispatch table for calls into and from them (runtime/src/decomp/decomp.h)
  excluded.txt      decompiled functions that stay recompiled, with the reason
  skipped.txt       verify units that are not game code (a harness control/companion source, or a source
                    that is not in the tree), with the reason
  glued/PATH        GameCube-style sources (a `/* WWHD glue` block) as the decompilation's harness compiles
                    them: rewritten by its tools/verify/autoglue.py (function entry glue, VERIFY marks, guest
                    views of static tables, guest copies of string literals)
  include/assets/   the model data headers of tools/verify/assets.txt (tools/verify/assets.py; a decompilation
                    without assets.py has none)
  verify/image.bin  the loaded sections of the game's code (tools/verify/mkimage.py)
  hinc/             --hcall / --ptr-ic (fast mode only): wwhd_src/include with every call by constant address
                    written as gabi::hcall and call_ptr / tail_ptr as call_ptr_ic / tail_ptr_ic (the sources' own
                    calls too, in their glued copies)

The last three are made from your own copy of the game (--game, cking.rpx of the USA game): the
decompilation does not contain the game's model data, and autoglue reads the content of the strings
and checks the tables against the game's code. They are game data: they stay in OUT_DIR. Sources
without a glue block need nothing from the game; a decompilation without any needs no --game.
--no-game (tools/decomp_build/windows_compile_check.py, CI): the same outputs without the game, for compiling only:
placeholder strings, model data of zeros, autoglue's checks against the game skipped (Glue.load_no_game).

Game units: verify units (tools/verify/units/*.txt; with the decompilation's tools/verify/specfile.py: the
specs its own gates run, sub-folders and `include` lines too) that share source files with VERIFY marks form one
game unit (connected components), named after its shortest verify-unit name. A shared source without
marks (support code: guest-call stubs, the translation unit's gc_tu) is compiled into each game unit
that lists it, as each verify unit is its own program in the decompilation's harness. Every
`VERIFY(0xADDR, fn)` in its sources is a candidate for ADDR. Excluded here: addresses the runtime already hooks (hooks*.txt, decomp_only_hooks_*.txt; the
decompiled function would bypass that hook) and addresses verified in more than one game unit (the
first unit by name keeps it). recomp.py excludes the rest, which needs the game's code: an address
that is not a function entry, or a function containing an instruction-level hook ("@ADDR").
"""
import argparse
import collections
import concurrent.futures
import glob
import json
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "recomp"))
import builds as game_builds  # noqa: E402
sys.path.insert(0, HERE)
import native_returns  # noqa: E402
from longpaths import longpath  # noqa: E402
import port_sites  # noqa: E402


def unit_specs(src):
    """the verify-unit specs of the decompilation -> [(unit name, [spec lines])]. A decompilation with
    tools/verify/specfile.py (unit specs with `include` lines and specs in sub-folders) is read as its own
    gates read it: specfile.gated_specs (which leaves out units/shared/ and the units/_NAME/ self-tests and
    diagnosis specs) and specfile.expanded_lines. Without it: units/*.txt, line by line. A spec in a
    sub-folder is named with `__` for each `/` (game unit names become file names)."""
    vdir = os.path.join(src, "tools", "verify")
    if os.path.isfile(os.path.join(vdir, "specfile.py")):
        import importlib.util
        spec = importlib.util.spec_from_file_location("decomp_specfile", os.path.join(vdir, "specfile.py"))
        specfile = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(specfile)
        udir = os.path.join(vdir, "units")
        return [(name.replace("\\", "/").replace("/", "__"), specfile.expanded_lines(os.path.join(udir, name + ".txt")))
                for name in specfile.gated_specs(udir)]
    out = []
    for f in sorted(glob.glob(os.path.join(glob.escape(vdir), "units", "*.txt"))):
        with open(longpath(f), encoding="utf-8", errors="replace") as fh:
            out.append((os.path.basename(f)[:-4], fh.read().splitlines()))
    return out


def spec_files(src):
    """every spec file (include fragments too): CMake configures again when one of them changes"""
    return [p for p in glob.glob(os.path.join(glob.escape(src), "tools", "verify", "units", "**", "*.txt"), recursive=True)]


VERIFY_ONLY = "tools/verify/units/"  # sources of the harness's control and companion variants


FRAMEXACT = re.compile(r"^\s*framexact\s+([0-9A-Fa-f]{8})\b")


def frame_exact(src):
    """the functions any gated unit spec marks frame-exact (`framexact FUNC RET`, the harness checks the
    original's frame bytes, LR and callee-saved registers for them) -> {addr}"""
    return {int(m.group(1), 16) for _, lines in unit_specs(src) for line in lines
            for m in [FRAMEXACT.match(line.split("#")[0])] if m}


def read_units(src):
    """-> (units: name -> [sources], skipped: [(name, why)]). A spec is not game code when it compiles a source
    of the verification harness itself (tools/verify/units/...: control and companion variants that define a
    game function a second time) or when one of its sources is not in the tree (a spec of generated
    sources); both are skipped and listed in skipped.txt."""
    units, skipped = {}, []
    for u, lines in unit_specs(src):
        srcs = []
        for line in lines:
            t = line.split("#")[0].split()
            if t and t[0] == "src":
                srcs += [x for x in t[1:] if x not in srcs]
        if not srcs:
            continue
        own = [x for x in srcs if x.replace("\\", "/").startswith(VERIFY_ONLY)]
        missing = [x for x in srcs if not os.path.isfile(os.path.join(src, x))]
        if own:
            skipped.append((u, "verify-only source %s" % " ".join(own)))
        elif missing:
            skipped.append((u, "source not in the tree: %s" % " ".join(missing)))
        else:
            units[u] = srcs
    return units, skipped


def components(units, joins=None):
    """game units: verify units connected by shared sources; only sources in `joins` (when given) connect
    (a shared support source without VERIFY marks, e.g. a `_pending.cpp` of guest-call stubs or one that
    defines its translation unit's gc_tu, is compiled into each game unit that lists it instead)"""
    parent = {}

    def find(x):
        while parent.setdefault(x, x) != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for u, srcs in units.items():
        find("u:" + u)
        for s in srcs:
            if joins is None or s in joins:
                parent[find("u:" + u)] = find("s:" + s)
    groups = collections.defaultdict(lambda: ([], set()))
    for u, srcs in units.items():
        g = groups[find("u:" + u)]
        g[0].append(u)
        g[1].update(srcs)
    out = {}
    for us, srcs in groups.values():
        name = min(us, key=lambda x: (len(x), x))
        out[name] = (sorted(us), sorted(srcs))
    return out


GLUE_MARK = "/* WWHD glue"


def verify_marks_text(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)   # commented-out VERIFY lines do not count
    text = re.sub(r"//[^\n]*", "", text)
    marks = [(m.start(), int(m.group(1), 16), m.group(2).strip())
             for m in re.finditer(r"\bVERIFY\(\s*(0x[0-9A-Fa-f]+)\s*,\s*([^)]*)\)", text)]
    # autoglue names an overloaded method by a typed cast: VERIFY_NAMED(0xADDR, static_cast<...>(&C::f), "name")
    marks += [(m.start(), int(m.group(1), 16), m.group(2))
              for m in re.finditer(r'\bVERIFY_NAMED\(\s*(0x[0-9A-Fa-f]+)\s*,.*?,\s*"((?:[^"\\]|\\.)*)"\s*\)\s*;', text)]
    return [(a, n) for _, a, n in sorted(marks)]


FILE_SCOPE_VIEW = re.compile(r"^((?:const\s+)?[A-Za-z_][^\n=;]*?(?:&\s*(\w+)|\(&(\w+)\)(?:\[\d+\])+)\s*=\s*"
                             r"gabi::(?:object_at|local_static)<)", re.M)
EXT_STUB = re.compile(r"^(?!static\b|inline\b)(\S[^\n]*/\* other unit \(ext\) \*/)$", re.M)
EXTERN_NAME = re.compile(r"\bextern\s+[^;{]*?(\w+)\s*\)?\s*(?:\[[^\]]*\]\s*)*;")
LEAN_CALL = re.compile(r"\bgabi::call<(.+?)>\(0x([0-9A-Fa-f]{8})(\s*,\s*|\s*\))")


def lean_call(m):
    """gabi::call<R>(0xADDR, args) -> gabi::lcall<0xADDR, R>(args)"""
    return "gabi::lcall<0x%s, %s>(%s" % (m.group(2), m.group(1), "" if "," in m.group(3) else ")")


def header_call(m):
    """fast mode (--hcall): gabi::call<R>(0xADDR, args) -> gabi::hcall<0xADDR, R>(args) (gabi.h: the callee's exported
    native entry when it is register-exact in another unit and takes this call's registers, else gabi::call)"""
    return "gabi::hcall<0x%s, %s>(%s" % (m.group(2), m.group(1), "" if "," in m.group(3) else ")")


PTR_CALL = re.compile(r"(?<![\w:.>])(?:gabi::)?(call_ptr|tail_ptr)\s*([<(])")


def ptr_call(m):
    """fast mode (--ptr-ic): call_ptr<R>(fn, args) / tail_ptr<R>(fn, args) -> gabi::call_ptr_ic<decltype([]{}), R>(fn,
    args): a closure type of its own per call site (gabi.h GABI_PTR_IC: one cached target per site)"""
    if m.group(2) == "<":
        return "gabi::%s_ic<decltype([]{}), " % m.group(1)
    return "gabi::%s_ic<decltype([]{})>(" % m.group(1)


# --stackarg (fast mode, cmake WWHD_DECOMP_FAST_STACKARG): the constant-address do_call sites of the stack-argument
# callees native_rules.py --stackarg may make native (its STACKARG_NATIVE) as gabi::do_call_sa<ADDR> (gabi.h
# GABI_STACKARG: the native call when the callee's unit made it one, else the same do_call)
SA_CALL = re.compile(r"\bgabi::do_call\(\s*gabi::cpu\s*,\s*(\w+)\s*,\s*0x(02011D2C|025580FC)\s*,\s*(\d)\s*\)")


def sa_call(m):
    return "gabi::do_call_sa<0x%s>(gabi::cpu, %s, %s)" % (m.group(2), m.group(1), m.group(3))


def fast_rewrite(text, hcall, ptr_ic):
    """the fast-mode rewrites of a source or header (--hcall, --ptr-ic) -> (text, count)"""
    n = 0
    if hcall:
        text, k = LEAN_CALL.subn(header_call, text)
        n += k
    if ptr_ic:
        text, k = PTR_CALL.subn(ptr_call, text)
        n += k
    return text, n


NO_GAME_STR = "wwhd-placeholder-"  # --no-game: the text every `str ADDR` line reads (Glue.load_no_game)
HCALL_DIR = "hinc"  # OUT_DIR/hinc: the decompilation's wwhd_src/include with header_call applied (--hcall)


def header_calls(src, out, hcall=True, ptr_ic=False):
    """--hcall / --ptr-ic (cmake WWHD_DECOMP_FAST_HCALL / _PTR_IC): OUT/hinc mirrors DECOMP_DIR/wwhd_src/include
    (every file, so "..." includes between headers stay inside the copy) with fast_rewrite applied (calls by constant
    address as gabi::hcall, call_ptr / tail_ptr as their per-site cached forms); cmake puts it before
    wwhd_src/include. Returns (files, rewritten files, rewrites)."""
    base = os.path.join(src, "wwhd_src", "include")
    n = nfiles = ncalls = 0
    for d, _, fs in os.walk(base):
        for f in fs:
            p = os.path.join(d, f)
            dst = os.path.join(out, HCALL_DIR, os.path.relpath(p, base))
            with open(p, encoding="utf-8", errors="surrogateescape") as fh:
                text = fh.read()
            new, k = fast_rewrite(text, hcall, ptr_ic)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            write_if_changed(dst, new, errors="surrogateescape")
            n += 1
            nfiles += 1 if k else 0
            ncalls += k
    return n, nfiles, ncalls


STATIC_DECL = re.compile(r"^static\s+[^;(=\n]*?\b(\w+)\s*(?:\[[^\]\n]*\]\s*)*[;=({]", re.M)


class Glue:
    """The decompilation's own source rewriter (tools/verify/autoglue.py) and model data headers
    (tools/verify/assets.py), with every output and the game image in OUT_DIR instead of its build/."""

    def __init__(self, src, out, rpx, no_game=False):
        self.src, self.out, self.rpx, self.no_game = src, out, rpx, no_game
        self.image = os.path.join(out, "verify", "image.bin")
        self.include = os.path.join(out, "include")
        self.mods = None

    def load(self):
        if self.mods:
            return self.mods
        if self.no_game:
            return self.load_no_game()
        if not self.rpx or not os.path.isfile(self.rpx):
            sys.exit("gen.py: the decompilation's GameCube-style sources need your own copy of the game (model "
                     "data, string and table glue): no game code at %s (CMake: -DWWHD_DECOMP_GAME=<game "
                     "folder with code/cking.rpx>)" % (self.rpx or "(none given; --game)"))
        if not os.path.exists(self.image) or os.path.getmtime(self.image) < os.path.getmtime(self.rpx):
            os.makedirs(os.path.dirname(self.image), exist_ok=True)
            # mkimage.py reads the RPX with this repository's tools/rpx.py
            env = dict(os.environ, PYTHONPATH=os.pathsep.join(
                [os.path.join(ROOT, "tools")] + ([os.environ["PYTHONPATH"]] if os.environ.get("PYTHONPATH") else [])))
            # (through -c: an isolated Python, such as the Windows installer's embedded one, ignores PYTHONPATH)
            boot = ("import os, runpy, sys; "
                    "sys.path[:0] = [p for p in os.environ['PYTHONPATH'].split(os.pathsep) if p]; "
                    "sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name='__main__')")
            r = subprocess.run([sys.executable, "-X", "utf8", "-c", boot, os.path.join(self.src, "tools", "verify", "mkimage.py"),
                                self.rpx, self.image + ".tmp"], env=env, capture_output=True, text=True)
            if r.returncode:
                sys.exit("gen.py: mkimage.py failed:\n%s%s" % (r.stdout, r.stderr))
            os.replace(self.image + ".tmp", self.image)
        sys.path.insert(0, os.path.join(self.src, "tools", "verify"))
        # autoglue reads the game's sections with rpx.py: the decompilation's own tools/rpx.py where it has one, else
        # this repository's (the public decompilation does not carry it)
        if os.path.join(ROOT, "tools") not in sys.path:
            sys.path.append(os.path.join(ROOT, "tools"))
        # the public snapshot has tools/verify/assets.py (model data headers from the game); a decompilation
        # without it keeps that data in its sources and needs no headers
        assets = None
        if os.path.isfile(os.path.join(self.src, "tools", "verify", "assets.py")):
            import assets
        import autoglue
        with open(self.image, "rb") as fh:
            d = fh.read()
        regs, i = [], 0
        while i < len(d):
            a, n = struct.unpack_from("<II", d, i)
            i += 8
            regs.append((a, d[i:i + n]))
            i += n
        if assets:
            assets.IMAGE, assets.OUT, assets._image = self.image, os.path.join(self.include, "assets"), regs
            assets.RPX = self.rpx  # (its own default: the decompilation's game/code/cking.rpx)
        autoglue._image = regs
        # autoglue's bss_ranges() (the zero-filled sections, for initialised views there) reads the RPX at the
        # decompilation's own game/code/cking.rpx, a link the decompilation as it ships does not have: its sections
        # from the RPX given here instead
        if hasattr(autoglue, "bss_ranges"):
            from rpx import Rpx, SHT_NOBITS
            autoglue._bss = [(s.addr, s.file_size) for s in Rpx(self.rpx).sections
                             if s.type == SHT_NOBITS and s.addr]
        self.mods = (assets, autoglue)
        return self.mods

    def load_no_game(self):
        """--no-game (tools/decomp_build/windows_compile_check.py: a compile check without the game): autoglue and assets
        with an image of zeros. Every `str` line reads a placeholder text of its own (wwhd-placeholder-ADDR, which also
        stands for the source's literal), the table and assert-text checks against the game are skipped, the model data
        headers hold zeros. The glued sources compile as with the game (same declarations, same glue); their data is
        not the game's, so nothing built from them may be run."""
        sys.path.insert(0, os.path.join(self.src, "tools", "verify"))
        if os.path.join(ROOT, "tools") not in sys.path:
            sys.path.append(os.path.join(ROOT, "tools"))
        assets = None
        if os.path.isfile(os.path.join(self.src, "tools", "verify", "assets.py")):
            import assets
            assets.OUT = os.path.join(self.include, "assets")
            assets.img_read = lambda a, n: bytes(n)
            assets.stale = lambda path: True  # (never one made from the game)
        import autoglue
        same_text, source_spelling = autoglue.same_text, autoglue.source_spelling

        def placeholder(content):
            return isinstance(content, str) and content.startswith(NO_GAME_STR)
        autoglue._image, autoglue._bss = [], []
        autoglue.img_read = lambda a, n: bytes(n)
        autoglue.img_cstr = lambda a: "%s%08X" % (NO_GAME_STR, a)
        autoglue.same_text = lambda host, content: placeholder(content) or same_text(host, content)
        autoglue.source_spelling = lambda text, pos, content: (content if placeholder(content)
                                                               else source_spelling(text, pos, content))
        autoglue.assert_text_use = lambda *a, **k: False
        autoglue.check_table = lambda *a, **k: (0, 0)
        self.mods = (assets, autoglue)
        return self.mods

    def assets(self):
        """every header of tools/verify/assets.txt (as verify.py prepare_shared does)"""
        assets, _ = self.load()
        if not assets:
            return 0
        try:
            man = assets.manifest()
            for h in man:
                assets.generate(h, man)
        except assets.AssetError as e:
            sys.exit("gen.py: assets: %s" % e)
        return len(man)

    def transform(self, rel):
        """source `rel` (relative to DECOMP_DIR) as autoglue rewrites it -> (text, statics, externs):
        `statics` the names of its file-scope statics, `externs` the names it and its headers declare
        extern (both for link_statics)"""
        _, autoglue = self.load()
        with open(os.path.join(self.src, rel), encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        try:
            res = autoglue.transform(text, rel)
        except autoglue.GlueError as e:
            sys.exit("gen.py: autoglue: %s" % e)
        headers = [text] + [t for _, t in autoglue.include_closure(text, rel)]
        externs = set()
        for t in headers:
            externs.update(EXTERN_NAME.findall(t))

        # an `ext` glue line defines a guest-call stub for a function of another verify unit. A game unit can
        # join both, or two sources with the same stub: the stub is made weak, so the real definition wins
        # and stubs merge. Inside decompiled code both reach the function through the guest anyway
        # (WWHD_GLUE_FUNC calls nested decompiled code by its address). A stub of a function the source or
        # one of its headers declares `static` is its own (and cannot be weak).
        def weak_stub(m):
            name = re.match(r"[^(]*?((?:\w+::)*~?\w+)\s*\(", m.group(1))
            if name and "::" not in name.group(1):
                decl = re.compile(r"\bstatic\b[^;{}]*\b%s\s*\(" % re.escape(name.group(1)))
                if any(decl.search(t) for t in headers):
                    return m.group(1)
            return "__attribute__((weak)) " + m.group(1)
        res = EXT_STUB.sub(weak_stub, res)
        # native calls (form N): results reach the guest registers as on the guest path (native_returns.py)
        res = native_returns.rewrite(res)[0]
        # lean calls (form L): an ext stub enters a decompiled callee by its slot (gabi.h lcall; a callee that is not
        # decompiled in this build keeps gabi::call there)
        res = EXT_STUB.sub(lambda m: LEAN_CALL.sub(lean_call, m.group(0)), res)
        return res, set(STATIC_DECL.findall(text)), externs


def link_statics(text, statics):
    """autoglue writes a file-scope `static T x;` as `T& x = gabi::object_at<T>(ADDR);` without the
    `static`. In the harness every verify unit is its own program, but a game unit here can join several
    verify units' sources (d_a_npc_ji1_*.cpp, each with its own `static ... l_hio`): the views of
    `statics` get the internal linkage of the statics they stand for back."""
    return FILE_SCOPE_VIEW.sub(lambda m: ("static " if (m.group(2) or m.group(3)) in statics else "") + m.group(1), text)


TU_DATA = re.compile(r"^const gc_tu_data gc_tu\s*=\s*\{", re.M)


def tu_data_fields(text):
    """the designated initialisers of a source's `const gc_tu_data gc_tu = {...};` as {field: value}"""
    m = TU_DATA.search(text)
    depth, i = 1, m.end()
    while depth:
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        i += 1
    body = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text[m.end():i - 1], flags=re.S)
    fields, depth, cur = {}, 0, ""
    for ch in body + ",":
        if ch == "," and depth == 0:
            if cur.strip():
                k, _, v = cur.strip().partition("=")
                fields[k.strip()] = " ".join(v.split())
            cur = ""
            continue
        depth += {"{": 1, "}": -1}.get(ch, 0)
        cur += ch
    return fields


def shared_tu_data(comps, texts):
    """gc_api's per-translation-unit data (`gc_tu`, gc_api/tu.h): the sources of one original translation
    unit (d_a_player_main_06/07/08.cpp, joined in one game unit through d_a_player_main.cpp) each define
    it with what they use. In a game unit the definition that holds all the others' fields is kept and
    the others become weak (texts[s] rewritten); sources that disagree stop the build."""
    weak = {}
    for c, (_, srcs) in comps.items():
        defs = [(s, tu_data_fields(texts[s])) for s in srcs if TU_DATA.search(texts[s])]
        if len(defs) < 2:
            continue
        best = max(defs, key=lambda d: len(d[1]))
        for s, f in defs:
            bad = [k for k, v in f.items() if best[1].get(k) != v]
            if bad:
                sys.exit("gen.py: game unit %s: gc_tu of %s and %s differ in %s" % (c, s, best[0], ", ".join(bad)))
            if s != best[0]:
                weak.setdefault(s, set()).add(c)
            elif weak.get(s):
                sys.exit("gen.py: %s: gc_tu is needed strong in %s and weak in %s" % (s, c, ", ".join(weak[s])))
    for s in weak:
        texts[s] = TU_DATA.sub(lambda m: "__attribute__((weak)) " + m.group(0), texts[s], count=1)
    return set(weak)


_worker_glue = None


def _glue_worker_init(src, out, rpx, no_game=False):
    global _worker_glue
    _worker_glue = Glue(src, out, rpx, no_game)


def _glue_worker(rel):
    return _worker_glue.transform(rel)


def runtime_hooks():
    """The functions the runtime hooks itself (canonical addresses; instruction sites are left to recomp.py)."""
    d = os.path.join(ROOT, "tools", "recomp")
    entries, _ = game_builds.read_hooks(game_builds.hook_files(d) + game_builds.decomp_only_hook_files(d)
                                          + [os.path.join(d, "bottles_hooks.txt")],
                                        game_builds.canonical_build())
    return {canon for site, canon, _, _ in entries if not site}


def write_if_changed(path, text, errors=None):
    try:
        with open(path, encoding="utf-8", errors=errors) as fh:
            if fh.read() == text:
                return
    except (OSError, UnicodeDecodeError):
        pass
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n", errors=errors) as fh:
        fh.write(text)
    os.replace(tmp, path)


def c_string(s):
    return '"%s"' % s.replace("\\", "\\\\").replace('"', '\\"')


def cmake_path(p):
    return p.replace("\\", "/")


def decomp_revision(src):
    try:
        r = subprocess.run(["git", "-C", src, "rev-parse", "HEAD"], capture_output=True, text=True, timeout=30)
        return r.stdout.strip() if r.returncode == 0 else ""
    except (OSError, subprocess.SubprocessError):
        return ""


def hidden(name):
    """names no tool reads that the system writes on its own (Finder's .DS_Store, ._ files, __pycache__)"""
    return name.startswith(".") or name == "__pycache__"


def inputs_stamp(argv, src, out, game):
    """a hash of everything gen.py reads: its arguments, the decompilation (wwhd_src, tools/verify) and its revision,
    the game's RPX, this directory's and tools/recomp's files, tools/rpx.py, PYTHONPATH and the Python version"""
    import hashlib
    h = hashlib.sha256(b"gen-1\n")
    h.update(("%r\n%s\n%s\n%s\n%s\n" % (argv, src, out, os.environ.get("PYTHONPATH", ""), sys.version)).encode())
    h.update((decomp_revision(src) + "\n").encode())
    files = []
    for top in (os.path.join(src, "wwhd_src"), os.path.join(src, "tools", "verify")):
        lt = longpath(top)  # (walked with \\?\ on Windows; the names hashed stay below top as given)
        for dp, ds, fs in os.walk(lt):
            ds[:] = sorted(d for d in ds if not hidden(d))
            below = os.path.relpath(dp, lt)
            files += [os.path.join(top, f) if below == "." else os.path.join(top, below, f)
                      for f in sorted(fs) if not hidden(f)]
    for d in (HERE, os.path.join(ROOT, "tools", "recomp")):
        files += [os.path.join(d, f) for f in sorted(os.listdir(d)) if os.path.isfile(os.path.join(d, f)) and not hidden(f)]
    files += [os.path.join(ROOT, "tools", "rpx.py")] + ([game] if game else [])
    if "--guest-hooks" in argv[:-1]:  # (its content: a code-mod set change regenerates hooks.cpp and the rules)
        files.append(os.path.abspath(argv[argv.index("--guest-hooks") + 1]))
    for p in files:
        h.update(p.encode() + b"\0")
        try:  # (longpath: the decompilation's deepest unit specs exceed MAX_PATH below a deep Windows folder)
            with open(longpath(p), "rb") as fh:
                for chunk in iter(lambda: fh.read(1 << 20), b""):
                    h.update(chunk)
        except OSError:
            h.update(b"-")
        h.update(b"\n")
    return h.hexdigest()


def guest_hooks(path):
    """--guest-hooks FILE: hex addresses, one per line (# comments, blank lines)"""
    with open(path, encoding="utf-8") as fh:
        return {int(l.split("#")[0].strip(), 16) for l in fh if l.split("#")[0].strip()}


HOOK_SHARD = re.compile(r"hooks_(\d+)\.cpp$")


def write_hooks(out, head, entries, shard):
    """hooks.cpp: HEAD (the declarations and tables, ending inside extern "C" {) with ENTRIES (the hook_X lines); with
    SHARD > 0 the entries go to hooks_1.cpp, hooks_2.cpp, ... SHARD each and hooks.cpp keeps only HEAD. Shard files of
    an earlier run beyond the new count are removed (this script's own outputs). Returns the files, hooks.cpp first."""
    files = [os.path.join(out, "hooks.cpp")]
    if shard <= 0:
        write_if_changed(files[0], "\n".join(head + entries + ["}", ""]))
        n = 0
    else:
        write_if_changed(files[0], "\n".join(head + ["}", ""]))
        n = (len(entries) + shard - 1) // shard
        for k in range(n):
            files.append(os.path.join(out, "hooks_%d.cpp" % (k + 1)))
            write_if_changed(files[-1], "\n".join(["// generated by tools/decomp_build/gen.py", '#include "decomp/decomp.h"',
                                                   "", 'extern "C" {'] + entries[k * shard:(k + 1) * shard] + ["}", ""]))
    for f in os.listdir(out):
        m = HOOK_SHARD.match(f)
        if m and int(m.group(1)) > n:
            os.remove(os.path.join(out, f))
    return files


# outputs whose presence the skip checks (the rest are written with them)
STAMPED = ("decomp_hooks.txt", "hooks.cpp", "units.cmake", "units.json", "functions.tsv", "excluded.txt", "skipped.txt")


def main():
    """gen.py, skipped when OUT_DIR/gen.inputs.sha256 records the same inputs (inputs_stamp) and its outputs are there:
    it then prints what the run that made them printed"""
    import io
    argv = sys.argv[1:]
    pos = [x for x in argv if not x.startswith("-")]
    stamp = None
    if len(pos) >= 2 and "-h" not in argv and "--help" not in argv:
        src, out = os.path.abspath(pos[0]), os.path.abspath(pos[1])
        game = argv[argv.index("--game") + 1] if "--game" in argv[:-1] else None
        stamp = os.path.join(out, "gen.inputs.sha256")
        said = os.path.join(out, "gen.stdout")
        key = inputs_stamp(argv, src, out, os.path.abspath(game) if game else None)
        try:
            same = open(stamp).read().strip() == key and all(os.path.isfile(os.path.join(out, f)) for f in STAMPED)
        except OSError:
            same = False
        if same:
            with open(said, encoding="utf-8") as fh:
                sys.stdout.write(fh.read())
            return
        if os.path.exists(stamp):
            os.remove(stamp)  # (this script's own stamp: a failed run must not leave the old one)

    class Tee(io.StringIO):
        def write(self, x):
            sys.__stdout__.write(x)
            return super().write(x)
    tee = Tee()
    old, sys.stdout = sys.stdout, tee
    try:
        _main()
    finally:
        sys.stdout = old
    if stamp:
        write_if_changed(said, tee.getvalue())
        write_if_changed(stamp, key + "\n")


def _main():
    ap = argparse.ArgumentParser(usage=__doc__.strip().splitlines()[3][7:])
    ap.add_argument("src")
    ap.add_argument("out")
    ap.add_argument("--game", help="cking.rpx of your own copy of the game (USA)")
    ap.add_argument("--no-game", action="store_true",
                    help="compile checks only (windows_compile_check.py): no game; the glue reads placeholder strings "
                         "and zeros, the checks against the game are skipped; the result must not be built into a game")
    ap.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1), help="parallel autoglue processes")
    ap.add_argument("--hooked-bodies", action="store_true",
                    help="fast mode: functions the runtime hooks run their decompiled body behind the hook")
    ap.add_argument("--hcall", action="store_true",
                    help="fast mode: calls by constant address outside the ext stubs as gabi::hcall (OUT_DIR/hinc)")
    ap.add_argument("--ptr-ic", action="store_true",
                    help="fast mode: call_ptr / tail_ptr with a cached target per call site (OUT_DIR/hinc)")
    ap.add_argument("--stackarg", action="store_true",
                    help="fast mode: constant-address do_call sites of the stack-argument callees as gabi::do_call_sa")
    ap.add_argument("--guest-hooks", metavar="FILE",
                    help="fast mode: the game functions the code mods hook (one hex address per line, # comments): "
                         "never entered natively (native_rules.py: callee=guest), listed in hooks.cpp (kGuestHooked)")
    ap.add_argument("--hook-shard", type=int, default=0, metavar="N",
                    help="hook_X entry points in files of N (hooks_1.cpp, ...; hooks.cpp keeps the tables); 0: all in "
                         "hooks.cpp")
    ap.add_argument("--game-build", action="store_true",
                    help="the units are compiled with GABI_GAME_BUILD (the decompilation's port_hooks.h points call the "
                         "port): list their sites as moved (port_sites.py)")
    a = ap.parse_args()
    if a.no_game and a.game:
        sys.exit("gen.py: --no-game and --game exclude each other")
    src = os.path.abspath(a.src)
    out = os.path.abspath(a.out)
    for need in ("wwhd_src", "tools/verify/include/gabi.h", "tools/verify/units"):
        if not os.path.exists(os.path.join(src, need)):
            sys.exit("gen.py: %s has no %s (run: git submodule update --init decomp)" % (src, need))
    os.makedirs(os.path.join(out, "glue"), exist_ok=True)

    units, skipped = read_units(src)
    write_if_changed(os.path.join(out, "skipped.txt"), "".join("%-40s %s\n" % x for x in skipped))
    hooks = runtime_hooks()
    gluer = Glue(src, out, os.path.abspath(a.game) if a.game else None, a.no_game)
    texts = {}          # source (relative) -> its text as compiled
    glued = {}          # glued source -> (file-scope statics, extern names of it and its headers)
    n_assets = 0
    to_glue = []
    for s in sorted({s for srcs in units.values() for s in srcs}):
        with open(os.path.join(src, s), encoding="utf-8", errors="replace") as fh:
            texts[s] = fh.read()
        if GLUE_MARK in texts[s]:
            to_glue.append(s)
    if to_glue:
        n_assets = gluer.assets()  # also the game image, before the workers read it
        # autoglue takes most of the time: the sources in parallel (each worker loads the image once)
        with concurrent.futures.ProcessPoolExecutor(max_workers=max(1, a.jobs), initializer=_glue_worker_init,
                                                    initargs=(src, out, gluer.rpx, a.no_game)) as ex:
            for s, (text, statics, externs) in zip(to_glue, ex.map(_glue_worker, to_glue, chunksize=8)):
                texts[s] = text
                glued[s] = (statics, externs)
    # fast mode: port instruction hooks moved into the decompiled source (fast_hooks.py)
    moved_sites = []
    if a.hooked_bodies:
        import fast_hooks
        for s in list(texts):
            texts[s], done = fast_hooks.apply(s, texts[s])
            if done:
                glued.setdefault(s, (set(), set()))
                moved_sites += [(h["site"], h["func"]) for h in done]
    marked = {s for s, t in texts.items() if verify_marks_text(t)}
    comps = components(units, marked)
    alias = {u: c for c, (us, _) in comps.items() for u in us}
    # file-scope statics keep internal linkage, except names another source of the same game unit (or its
    # headers) declares extern: d_a_player_main.cpp's `static ... mAnmDataTable[]` is used by the other
    # parts through d_a_player_main_01.h, JAIZelBasic.cpp's statics through JAIZelBasic.h
    unit_externs = collections.defaultdict(set)
    for c, (_, srcs) in comps.items():
        for t in srcs:
            if t in glued:
                unit_externs[c] |= glued[t][1]
    in_units = collections.defaultdict(list)
    for c, (_, srcs) in comps.items():
        for t in srcs:
            in_units[t].append(c)
    for s, (statics, _) in glued.items():
        keep = statics - set().union(*(unit_externs[c] for c in in_units[s]))
        if keep:
            texts[s] = link_statics(texts[s], keep)
    rewritten = set(glued) | shared_tu_data(comps, texts)
    # --hcall (fast mode): the sources' own calls by constant address (the ext stubs are lcall already) as gabi::hcall
    n_hcall = 0
    if a.hcall or a.ptr_ic:
        for s in sorted(texts):
            texts[s], k = fast_rewrite(texts[s], a.hcall, a.ptr_ic)
            if k:
                rewritten.add(s)
                n_hcall += k
    n_sa = 0
    if a.stackarg:
        for s in sorted(texts):
            texts[s], k = SA_CALL.subn(sa_call, texts[s])
            if k:
                rewritten.add(s)
                n_sa += k
        print("decomp: fast mode (stackarg): %d do_call sites as do_call_sa" % n_sa)
    compiled = {}       # source (relative) -> the file that is compiled: itself or its rewritten copy
    for s in texts:
        if s in rewritten:
            compiled[s] = os.path.join(out, "glued", s)
            os.makedirs(os.path.dirname(compiled[s]), exist_ok=True)
            write_if_changed(compiled[s], texts[s])
        else:
            compiled[s] = os.path.join(src, s)
    n_glued = len(glued)

    owner = {}          # addr -> (unit, name, used)
    excluded = []       # (addr, unit, name, why)
    for c in sorted(comps):
        for s in comps[c][1]:
            for addr, name in verify_marks_text(texts[s]):
                if addr in owner:
                    if owner[addr][0] != c:
                        excluded.append((addr, c, name, "also verified in %s (kept there)" % owner[addr][0]))
                    continue
                if addr in hooks and not a.hooked_bodies:
                    excluded.append((addr, c, name, "already a runtime hook"))
                    owner[addr] = (c, name, False)
                else:
                    owner[addr] = (c, name, True)
    listed = sorted(x for x, v in owner.items() if v[2])
    units_used = sorted({owner[x][0] for x in listed})
    uidx = {u: i for i, u in enumerate(units_used)}
    rev = decomp_revision(src)

    # --hooked-bodies (cmake WWHD_DECOMP_FAST): a function the runtime hooks (hooks*.txt) keeps its hook_X; the hook's
    # f_X_orig runs the decompiled body (recomp.py renames the recompiled one f_X_orig_rc, the slot's original). Listed
    # as `# hooked-body ADDR` comment lines, which only recomp.py reads (the runtime's hook stays the guest entry).
    hooked = sorted(x for x in listed if x in hooks)
    lines = ["# generated by tools/decomp_build/gen.py: the decompiled functions of the decomp build",
             "# (canonical addresses; recomp.py --decomp-hooks)%s" % (" from decomp %s" % rev if rev else "")]
    lines += ["%08X  # %s %s" % (x, owner[x][0], owner[x][1]) for x in listed if x not in hooks]
    lines += ["# hooked-body %08X  # %s %s" % (x, owner[x][0], owner[x][1]) for x in hooked]
    lines += ["# moved-site %08X  # in %08X (tools/decomp_build/fast_hooks.py)" % x for x in sorted(moved_sites)]
    # port hooks the decompiled source carries itself (port_sites.py; game build only): recomp.py keeps no function for
    # these sites
    # (an OPTION site without its marker is moved too: its option is off in this build, hooks.cpp kUnwiredSites)
    unwired = port_sites.unwired(set(listed), texts) if a.game_build else []
    if a.game_build:
        lines += ["# moved-site %08X  # in %08X (%s)%s" % (m["site"], m["func"], m["path"],
                                                           ", unwired: %s off" % m["option"] if m in unwired else "")
                  for m in port_sites.moved(set(listed), texts)]
    write_if_changed(os.path.join(out, "decomp_hooks.txt"), "\n".join(lines) + "\n")
    write_if_changed(os.path.join(out, "excluded.txt"), "".join(
        "%08X %-28s %-40s %s\n" % e for e in sorted(excluded)))
    write_if_changed(os.path.join(out, "hooked.txt"), "".join("%08X\n" % x for x in hooked))
    write_if_changed(os.path.join(out, "functions.tsv"), "".join(
        "%08X\t%s\t%s\n" % (x, owner[x][0], owner[x][1]) for x in listed))

    h = ["// generated by tools/decomp_build/gen.py", '#include "decomp/decomp.h"', "", 'extern "C" {']
    h += ["void f_%08X_orig%s(Cpu*);" % (x, "_rc" if x in hooks else "") for x in listed]
    h += ["}", "", "namespace decomp {", "const char* const kUnits[] = {"]
    h += ["    %s," % c_string(u) for u in units_used]
    h += ["};", "const unsigned kNumUnits = %d;" % len(units_used), "const UnitAlias kAliases[] = {"]
    al = sorted((u, c) for u, c in alias.items() if c in uidx)
    h += ["    {%s, %d}," % (c_string(u), uidx[c]) for u, c in al]
    h += ["};", "const unsigned kNumAliases = %d;" % len(al), "Slot g_slots[] = {"]
    h += ["    {0x%08Xu, %d, %s, f_%08X_orig%s%s}," % (x, uidx[owner[x][0]], c_string(owner[x][1]), x,
          "_rc, nullptr, nullptr, 0, 0, 0, 1" if x in hooks else "", "") for x in listed]
    fx = sorted(frame_exact(src) & set(listed))
    write_if_changed(os.path.join(out, "frame_exact.txt"), "".join("%08X  # %s %s\n" % (x, owner[x][0], owner[x][1]) for x in fx))
    h += ["};", "const unsigned kNumSlots = %d;" % len(listed)]
    # --guest-hooks (fast mode): the decompiled functions code mods hook; native_rules.py reads guest_hooked.txt, the
    # runtime kGuestHooked (decomp_mods.cpp: a hook outside it means this build binds its callers natively)
    gh = sorted(guest_hooks(a.guest_hooks) & set(listed)) if a.guest_hooks else []
    write_if_changed(os.path.join(out, "guest_hooked.txt"), "".join("%08X\n" % x for x in gh))
    h += ["const uint32_t kGuestHooked[] = {%s};" % ", ".join(["0x%08Xu" % x for x in gh] or ["0u"]),
          "const unsigned kNumGuestHooked = %d;" % len(gh)]
    h += ["const uint32_t kFrameExact[] = {%s};" % ", ".join(["0x%08Xu" % x for x in fx] or ["0u"]),
          "const unsigned kNumFrameExact = %d;" % len(fx)]
    uw = sorted(m["site"] for m in unwired)
    h += ["const uint32_t kUnwiredSites[] = {%s};" % ", ".join(["0x%08Xu" % x for x in uw] or ["0u"]),
          "const unsigned kNumUnwiredSites = %d;" % len(uw), "}  // namespace decomp", "", 'extern "C" {']
    entries = ["void hook_%08X(Cpu* c) { decomp::call(c, %d); }" % (x, i) for i, x in enumerate(listed) if x not in hooks]
    # a hooked function's original (recomp.py: f_X_orig calls hookorig_X): the decompiled body, else f_X_orig_rc
    entries += ["void hookorig_%08X(Cpu* c) { decomp::call(c, %d); }" % (x, i) for i, x in enumerate(listed) if x in hooks]
    hook_sources = write_hooks(out, h, entries, a.hook_shard)

    glue = cmake_path(os.path.join(HERE, "glue.cpp"))
    cm = ["# generated by tools/decomp_build/gen.py", "set(WWHD_DECOMP_UNIT_COUNT %d)" % len(units_used)]
    deps, quoted = set(), set()
    uj = []
    for i, u in enumerate(units_used):
        uj.append({"name": u, "glue": os.path.join(out, "glue", "%d.cpp" % i), "sources": [
            {"path": compiled[s], "quote": os.path.dirname(os.path.join(src, s))
             if compiled[s] != os.path.join(src, s) else None} for s in comps[u][1]]})
        gp = os.path.join(out, "glue", "%d.cpp" % i)
        # unit 0's glue defines the game units' shared thread-local block (glue.cpp, gabi.h GABI_SHARED_TLS)
        write_if_changed(gp, "// generated by tools/decomp_build/gen.py\n#define DECOMP_UNIT %s\n%s#include \"%s\"\n"
                         % (c_string(u), "#define GABI_TLS_OWNER 1\n" if i == 0 else "", glue))
        srcs = [cmake_path(compiled[s]) for s in comps[u][1]]
        deps.update(cmake_path(os.path.join(src, s)) for s in comps[u][1])
        cm.append('set(WWHD_DECOMP_UNIT_%d_NAME "%s")' % (i, u))
        cm.append("set(WWHD_DECOMP_UNIT_%d_SOURCES\n  %s)" % (i, "\n  ".join('"%s"' % s for s in srcs)))
        # a glued copy includes the headers next to its original ("..." includes)
        for s in comps[u][1]:
            if compiled[s] != os.path.join(src, s) and s not in quoted:
                quoted.add(s)
                cm.append('set_property(SOURCE "%s" APPEND PROPERTY COMPILE_OPTIONS -iquote "%s")' % (
                    cmake_path(compiled[s]), cmake_path(os.path.dirname(os.path.join(src, s)))))
    # what the lists above depend on: CMake configures again when one of these changes
    deps.update(cmake_path(p) for p in spec_files(src))
    if os.path.isfile(os.path.join(src, "tools", "verify", "specfile.py")):
        deps.add(cmake_path(os.path.join(src, "tools", "verify", "specfile.py")))
    deps.update(cmake_path(p) for p in game_builds.hook_files(os.path.join(ROOT, "tools", "recomp")))
    deps.update(cmake_path(p) for p in game_builds.decomp_only_hook_files(os.path.join(ROOT, "tools", "recomp")))
    deps.add(cmake_path(os.path.abspath(__file__)))
    deps.add(cmake_path(os.path.join(HERE, "native_returns.py")))
    deps.add(cmake_path(os.path.join(HERE, "fast_hooks.py")))
    deps.add(cmake_path(os.path.join(HERE, "port_sites.py")))
    deps.add(cmake_path(os.path.join(HERE, "longpaths.py")))
    if n_glued:
        deps.update(cmake_path(os.path.join(src, "tools", "verify", f)) for f in ("autoglue.py", "assets.py", "assets.txt")
                    if os.path.isfile(os.path.join(src, "tools", "verify", f)))
        if gluer.rpx:
            deps.add(cmake_path(gluer.rpx))
    cm.append("set(WWHD_DECOMP_GEN_DEPENDS\n  %s)" % "\n  ".join('"%s"' % d for d in sorted(deps)))
    cm.append("set(WWHD_DECOMP_HOOK_SOURCES\n  %s)" % "\n  ".join('"%s"' % cmake_path(p) for p in hook_sources))
    write_if_changed(os.path.join(out, "units.cmake"), "\n".join(cm) + "\n")
    write_if_changed(os.path.join(out, "units.json"), json.dumps(
        {"revision": rev, "functions": len(listed), "units": uj}, indent=1) + "\n")
    print("decomp: %d game units, %d functions decompiled, %d excluded (%s); %d of %d sources glued, %d model "
          "data headers" % (len(units_used), len(listed), len(excluded), os.path.join(out, "excluded.txt"),
                            n_glued, len(compiled), n_assets))
    if a.hcall or a.ptr_ic:
        nh, nf, nc = header_calls(src, out, a.hcall, a.ptr_ic)
        print("decomp: fast mode (%s): %d calls rewritten in the sources and %d in %d of %d headers (%s)" % (
            "+".join(x for x, on in (("hcall", a.hcall), ("ptr-ic", a.ptr_ic)) if on), n_hcall, nc, nf, nh,
            os.path.join(out, HCALL_DIR)))
    if skipped:
        print("decomp: %d verify units skipped (not game code: %s)" % (len(skipped), os.path.join(out, "skipped.txt")))


if __name__ == "__main__":
    main()
