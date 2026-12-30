#!/usr/bin/env python3
"""Statically recompile a Wii U RPX into C.

usage: recomp.py game/code/cking.rpx OUTDIR [--insns-per-file N] [--build NAME] [--mod-hooks] [--preserve-registers] [--decomp-hooks FILE] [--ppc-nan-propagation]

The rpx is identified by its SHA-256 (tools/recomp/builds.py). Functions are named by their
*canonical* (USA) address, so the runtime refers to the same f_XXXXXXXX whichever build of the game
it was translated from; the dispatch table maps this build's real addresses to them.

--mod-hooks (or WWHD_RECOMP_MOD_HOOKS=1): every function body starts with a check of its byte in
g_mod_hook_flags (runtime/src/mods/guest_mods.cpp), so guest mods (docs/mod-sdk-v2.md) can hook or
replace any game function at runtime without rebuilding the game code.

--preserve-registers: experimental patched-RPX builds whose assembly helpers do not follow the
PowerPC EABI. Keep all guest register writes across function returns and calls, including scratch
GPRs/FPRs and CR bits. Disables the CR liveness and leaf/nonleaf register-local passes, without
adding mod hooks or changing RPX identification. Vanilla builds retain their normal optimizations.

--decomp-hooks FILE: the code for the decomp build (CMake WWHD_DECOMP=ON, docs/decomp-build.md); it also
routes the roots in tools/recomp/decomp_hostrt_hooks.txt (the port-owned guest runtime) to their host
replacements (runtime/src/hostrt), which only the decomp build has. FILE
(written by tools/decomp_build/gen.py) lists the decompiled functions; each becomes a hook (f_X calls
hook_X in the runtime, which runs the decompiled function or the recompiled f_X_orig). A listed address
that is not a function entry, or a function containing an instruction-level hook ("@ADDR"; the
decompiled function would bypass it), stays as it is: it gets an f_X_orig that is never reached and is
listed in g_recomp_decomp_kept (table.c), so the runtime keeps it recompiled. FILE is copied to
OUTDIR/decomp_hooks.txt (CMakeLists.txt checks that the build's list matches). USA build only (the
decompiled code uses the USA build's addresses).

--ppc-nan-propagation (or WWHD_RECOMP_PPC_NAN=1): verification builds only, off for the game port. The
arithmetic float instructions (fadd fsub fmul fdiv fmadd fmsub fnmadd fnmsub, their single forms and the
paired-single ps_add ps_sub ps_mul ps_div ps_madd ps_msub ps_nmadd ps_nmsub ps_muls0/1 ps_madds0/1
ps_sum0/1) return the NaN the PowerPC returns: frA, else frB, else frC (fmadd family: A, B, C), quieted,
and the default QNaN 0x7FF8000000000000 for an invalid operation (tools/recomp/ppc_nan.h, copied to
OUTDIR and included by funcs.h). Without it the host compiler's operand order decides which of two NaNs
survives. Off, the output is byte for byte what it was before the option existed.

Code-quality passes (each on by default; the variable set to 0 when generating turns it off):
  WWHD_RECOMP_CRLIVE       condition-register liveness: compares store only the CR bits read later (crlive.py)
  WWHD_RECOMP_LEAF         leaf functions keep guest registers and CR bits in C locals (leaflocal.py)
  WWHD_RECOMP_NONLEAF      functions with calls keep guest registers in C locals between calls (leaflocal.py)
  WWHD_RECOMP_GQR          paired-single loads/stores through GQRs the game never writes skip the GQR check
  WWHD_RECOMP_RAWSTORE     an stfs of a register still holding an lfs value stores the loaded word (rawstore.py)
WWHD_RECOMP_PLAIN=1 turns them all off: the output is then the same as without these passes (the
plain c->r[N] form that tools/verify reads).
Checking builds (set to 1): WWHD_RECOMP_CR_CHECK (a dropped CR bit that is read aborts),
WWHD_RECOMP_LEAF_POISON (scratch registers get garbage at returns).

Output:
  OUTDIR/funcs.h         prototypes of every recompiled function and import
  OUTDIR/code_NNN.c      recompiled functions
  OUTDIR/table.c         guest address -> host function table
  OUTDIR/imports.c       weak default implementations of imported functions
  OUTDIR/imports.json    import slot addresses (for the runtime loader)
  OUTDIR/report.txt      statistics and unhandled instructions
"""
import argparse
import io
import bisect
import collections
import json
import os
import re
import shutil
from pathlib import Path
import sys

sys.path.insert(0, os.path.dirname(__file__))
import builds as game_builds
from analyze import Program, sext
from ppc2c import translate, Unhandled
from rpx import R_PPC_ADDR16_HA, R_PPC_ADDR16_LO, R_PPC_ADDR16_HI
import ppc2c
import crlive
import leaflocal
import rawstore

# the generated symbols a code file can refer to (funcs.h declares them): its functions, hooked originals, runtime hooks,
# instruction hooks and imports
SYMBOL_RE = re.compile(r"\b(?:f_[0-9A-F]{8}(?:_orig(?:_rc)?)?|hook_[0-9A-F]{8}|hookorig_[0-9A-F]{8}|site_[0-9A-F]{8}|imp_\w+)\b")



def declaration_index(decls):
    """{symbol: position in decls} of header_parts' declarations (the first, where funcs.h declares one twice)"""
    index = {}
    for i, (name, _) in enumerate(decls):
        if name:
            index.setdefault(name, i)
    return index


def declarations_for(text, decls, index=None):
    """the declarations a code file's text refers to: funcs.h's lines for them, in funcs.h's order (nothing else, so
    a declaration the file does not use can change without changing the file)"""
    index = declaration_index(decls) if index is None else index
    used = sorted({index[m] for m in SYMBOL_RE.findall(text) if m in index})
    return "".join(decls[j][1] for j in used)


class _Output(io.StringIO):
    """An output file that is written only when its text changed: a run on the same game and tools leaves
    every file (and its time) as it was, so the build does not compile the game code again."""

    def __init__(self, path):
        super().__init__()
        self.path = path

    def __exit__(self, *exc):
        if exc[0] is None:
            text = self.getvalue()
            try:
                with open(self.path, encoding="utf-8", newline="") as old:
                    same = old.read() == text
            except (OSError, UnicodeDecodeError):
                same = False
            if not same:
                with open(self.path, "w", encoding="utf-8", newline="\n") as f:
                    f.write(text)
        return super().__exit__(*exc)


# condition-register liveness (crlive.py): on unless WWHD_RECOMP_CRLIVE=0; WWHD_RECOMP_CR_CHECK=1
# generates a checking build that poisons the dropped bits and aborts if one is ever read
CRLIVE = ppc2c.pass_on("WWHD_RECOMP_CRLIVE")
CR_CHECK = os.environ.get("WWHD_RECOMP_CR_CHECK", "0") == "1"
# leaf functions keep guest registers in locals (leaflocal.py): on unless WWHD_RECOMP_LEAF=0
LEAF = ppc2c.pass_on("WWHD_RECOMP_LEAF")
# functions with calls keep guest registers in locals too (leaflocal.transform_nonleaf): on unless
# WWHD_RECOMP_NONLEAF=0
NONLEAF = ppc2c.pass_on("WWHD_RECOMP_NONLEAF")
# paired-single loads and stores through GQRs the game never writes skip the GQR check
# (static_float_gqrs): on unless WWHD_RECOMP_GQR=0
GQR_STATIC = ppc2c.pass_on("WWHD_RECOMP_GQR")
# lfs -> stfs copies store the loaded word, bit-identical (rawstore.py): on unless WWHD_RECOMP_RAWSTORE=0
RAWSTORE = ppc2c.pass_on("WWHD_RECOMP_RAWSTORE")


def unknown_build_message(path):
    return "%s is not a build of the game this port knows (SHA-256 %s...); known: %s" % (
        path, game_builds.file_sha256(path)[:16],
        ", ".join("%s %s" % (b.name, b.title_id) for b in game_builds.all_builds()))


def c_ident(s):
    return re.sub(r"[^A-Za-z0-9_]", "_", s)


def branch_target(addr, w):
    """Static target of a non-linking b/bc, or None."""
    op = w >> 26
    if op == 18 and not (w & 1):
        return (sext(w & 0x03FFFFFC, 26) + (0 if w & 2 else addr)) & 0xFFFFFFFF
    if op == 16 and not (w & 1):
        return (sext(w & 0xFFFC, 16) + (0 if w & 2 else addr)) & 0xFFFFFFFF
    return None


# imported data objects get runtime-owned storage at fixed addresses
DATA_IMPORT_BASE = 0xC1000000
DATA_IMPORT_STRIDE = 0x1000


class Recompiler:
    raw_stores = 0     # rawstore.py statistics (report.txt)
    single_stores = 0

    def __init__(self, path, build=None, mod_hooks=False, decomp_hooks=None, preserve_registers=False, online_hooks=False):
        """`build` is which build of the game `path` is (tools/recomp/builds.py); by default it is
        identified by its SHA-256, and an rpx that is none of them is refused."""
        self.build = build or game_builds.identify(path)
        if self.build is None:
            raise SystemExit(unknown_build_message(path))
        if getattr(self.build, "randomizer", False) and decomp_hooks:
            raise ValueError("randomized builds cannot use decompiled function replacements")
        self.mod_hooks = mod_hooks
        self.preserve_registers = preserve_registers or getattr(self.build, "randomizer", False)
        if getattr(self.build, "randomizer", False):
            from randomizer_compat import RPX_LIMITS
            self.p = Program(path, rpx_limits=RPX_LIMITS)
            if self.p.rpx.buffer_sha256 != self.build.sha256:
                raise ValueError("randomized RPX changed before translation parsed its input buffer")
        else:
            self.p = Program(path)
        self.p.discover()
        self.entries = set(self.p.entries)
        self.imports = {}  # slot address -> (lib, name, kind)
        self.data_import_addr = {}  # slot address -> runtime storage address
        for sym in self.p.rpx.symbols:
            if sym.import_lib and sym.type != 3:  # skip section symbols
                self.imports[sym.value] = (sym.import_lib, sym.name, sym.import_kind)
        for i, slot in enumerate(sorted(s for s, v in self.imports.items() if v[2] == "d")):
            self.data_import_addr[slot] = DATA_IMPORT_BASE + i * DATA_IMPORT_STRIDE
        self._imm_overrides()
        # Game functions replaced by runtime hooks (tools/recomp/hooks.txt: one address per line,
        # canonical i.e. USA) plus the extra lists (hooks_*.txt). "@ADDR" is an instruction-level
        # hook: site_ADDR(c) runs just before the instruction at ADDR (also when ADDR is reached by
        # a branch), so it can adjust what that instruction uses.
        # the decomp build adds its own runtime replacements (decomp_only_hooks_*.txt, and the port-owned
        # guest runtime's host replacements in decomp_hostrt_hooks.txt, runtime/src/hostrt); the normal
        # build keeps the game's code there and never reads these lists
        hook_list = game_builds.hook_files()
        # online play (CMake WWHD_ONLINE=ON, docs/online-server.md): the functions the online code hooks. Not named
        # hooks_*.txt, so that the normal build's code (and the randomizer profiles) do not change
        self.online_hooks_file = None
        if online_hooks:
            self.online_hooks_file = os.path.join(os.path.dirname(os.path.abspath(__file__)), "online_hooks.txt")
            if not os.path.isfile(self.online_hooks_file):
                sys.exit("recomp.py --online-hooks: %s is missing" % self.online_hooks_file)
            hook_list.append(self.online_hooks_file)
        # Tingle Bottles (bottles_*hooks.txt, also not hooks_*.txt). A randomized game gets them only if the
        # randomizer left the hooked functions unchanged; without them Bottles is unavailable in that game.
        self.bottle_hooks = True
        if getattr(self.build, "randomizer", False):
            from randomizer_compat import bottles_unchanged
            self.bottle_hooks = bottles_unchanged(self.p.rpx, self.build.name)
            print("Tingle Bottles: %s in this randomized game" % (
                "available" if self.bottle_hooks else "not available (hooked functions differ or are not checked)"))
        if self.bottle_hooks:
            here = os.path.dirname(os.path.abspath(__file__))
            for name in ["bottles_hooks.txt"] + ([] if decomp_hooks else ["bottles_font_hooks.txt"]):
                if not os.path.isfile(os.path.join(here, name)):
                    sys.exit("recomp.py: %s is missing" % os.path.join(here, name))
                hook_list.append(os.path.join(here, name))
        if decomp_hooks:
            hostrt = os.path.join(os.path.dirname(os.path.abspath(__file__)), "decomp_hostrt_hooks.txt")
            if not os.path.isfile(hostrt):  # (read_hooks skips missing files: a release without it linked nothing)
                sys.exit("recomp.py --decomp-hooks: %s is missing" % hostrt)
            hook_list += game_builds.decomp_only_hook_files() + [hostrt]
        hook_entries, self.skipped_hooks = game_builds.read_hooks(hook_list, self.build)
        self.canon_of = {}              # this build's address -> canonical address (for symbol names)
        self.hooks, self.sites = set(), set()
        for site, canon, addr, _ in hook_entries:
            self.canon_of[addr] = canon
            (self.sites if site else self.hooks).add(addr)
        self._fixpoint()
        self._check_hooks(hook_entries)
        self._check_names()
        self.decomp_hooks_file = decomp_hooks
        self.decomp, self.decomp_kept = set(), []
        self.hooked_rc = set()  # decomp build, `# hooked-body ADDR`: runtime-hooked functions whose original is decompiled
        if decomp_hooks:
            self._decomp_hooks(decomp_hooks)

    def _decomp_hooks(self, path):
        """The decomp build's functions (see --decomp-hooks): hooked like the runtime's own hooks, unless
        the recompiler has to keep them."""
        if not self.build.canonical:
            raise SystemExit("--decomp-hooks: the decomp build is made from the USA game only (this is the %s "
                             "build); the decompiled code uses the USA build's addresses" % self.build.name)
        entries, _ = game_builds.read_hooks([path], self.build)
        if not entries:
            raise SystemExit("--decomp-hooks: %s lists no functions" % path)
        self._bounds()
        # `# moved-site ADDR` (fast mode, tools/decomp_build/fast_hooks.py; game build, tools/decomp_build/port_sites.py):
        # the decompiled function calls that port hook itself, so the site does not keep its function recompiled (the recompiled original still has it)
        moved = {int(m.group(1), 16) for m in (re.match(r"#\s*moved-site\s+([0-9A-Fa-f]{8})\b", l)
                                               for l in open(path, encoding="utf-8")) if m}
        if moved - self.sites:
            raise SystemExit("%s: moved-site %s is not an instruction hook" % (
                path, " ".join("%08X" % x for x in sorted(moved - self.sites))))
        sites = sorted(self.sites - moved)
        for site, canon, addr, where in entries:
            if site:
                raise SystemExit("%s: instruction-level entries are not allowed in a decomp hook list" % where)
            if addr in self.hooks:
                raise SystemExit("%s: %08X is already a runtime hook; regenerate the decomp list (the build "
                                 "does: tools/decomp_build/gen.py)" % (where, canon))
            if addr not in self.entries:
                self.decomp_kept.append((addr, "not a function entry"))
                continue
            i = bisect.bisect_left(sites, addr)
            if i < len(sites) and sites[i] < self.func_end(addr):
                self.decomp_kept.append((addr, "contains instruction hook @%08X" % sites[i]))
                continue
            self.decomp.add(addr)
        # `# hooked-body ADDR` (gen.py --hooked-bodies, the decomp build's fast mode): a function the runtime hooks keeps
        # hook_X; its f_X_orig enters the decompiled body (hookorig_X, the runtime's slot), the recompiled code becomes
        # f_X_orig_rc (the slot's original). One with an instruction hook inside stays as it is (kept).
        for line in open(path, encoding="utf-8"):
            m = re.match(r"#\s*hooked-body\s+([0-9A-Fa-f]{8})\b", line)
            if not m:
                continue
            addr = int(m.group(1), 16)
            if addr not in self.hooks:
                raise SystemExit("%s: hooked-body %08X is not a runtime hook" % (path, addr))
            i = bisect.bisect_left(sites, addr)
            if i < len(sites) and sites[i] < self.func_end(addr):
                self.decomp_kept.append((addr, "hooked body contains instruction hook @%08X" % sites[i]))
                continue
            self.hooked_rc.add(addr)
        self.hooks |= self.decomp

    def _check_hooks(self, hook_entries):
        """A hook is written against the canonical code, so check that it can mean the same thing in
        this build (see tools/recomp/mkbuildmap.py). An instruction-level site inside a function the
        build compiled differently patches different code: that is an error. A hook on the entry of
        such a function wraps it whole, which usually still holds, but it is reported."""
        self.hooks_in_changed = []
        for site, canon, addr, where in hook_entries:
            if self.build.body_differs(canon):
                if site or addr not in self.entries:
                    raise SystemExit('%s: %08X is inside a function the %s build compiled differently; the '
                                     'hook is written for the canonical (USA) code. Mark its file with '
                                     '"# builds: USA" or write the hook for this build.' % (
                                         where, canon, self.build.name))
                self.hooks_in_changed.append((where, canon, addr))
                print("warning: %s: the %s build compiled %08X (there: %08X) differently; the hook wraps "
                      "the whole function, so check that it still means the same thing" % (
                          where, self.build.name, canon, addr), file=sys.stderr)
            if not self.p.in_text(addr):
                raise SystemExit("%s: %08X (%s build: %08X) is outside the game's code" % (
                    where, canon, self.build.name, addr))
            if not site and addr not in self.entries:
                raise SystemExit("%s: %08X (%s build: %08X) is not the start of a function there" % (
                    where, canon, self.build.name, addr))

    def _imm_overrides(self):
        """Resolve the immediates of instructions referencing imported symbols."""
        self.imm_override = {}
        for sec, addr, typ, sym, add in self.p.rpx.relocs:
            if not sym.import_lib or sec.name != ".text":
                continue
            s = (self.data_import_addr.get(sym.value, sym.value) + add) & 0xFFFFFFFF
            v = {R_PPC_ADDR16_HA: ((s + 0x8000) >> 16) & 0xFFFF,
                 R_PPC_ADDR16_LO: s & 0xFFFF,
                 R_PPC_ADDR16_HI: s >> 16}.get(typ)
            if v is not None:
                self.imm_override[addr & ~3] = v

    def _bounds(self):
        self.sorted_entries = sorted(self.entries)

    def func_of(self, a):
        i = bisect.bisect_right(self.sorted_entries, a) - 1
        return self.sorted_entries[i] if i >= 0 else None

    def func_end(self, start):
        i = bisect.bisect_right(self.sorted_entries, start)
        return self.sorted_entries[i] if i < len(self.sorted_entries) else self.p.text_hi

    def _fixpoint(self):
        """Branch targets that land inside another function become entries."""
        rounds = 0
        while True:
            self._bounds()
            new = set()
            for i, w in enumerate(self.p.words):
                a = self.p.text_lo + 4 * i
                t = branch_target(a, w)
                if t is None or not self.p.in_text(t) or t in self.entries:
                    continue
                if self.func_of(t) != self.func_of(a):
                    new.add(t)
            rounds += 1
            if not new:
                break
            self.entries |= new
        self.fixpoint_rounds = rounds
        self._bounds()

    # --- callbacks used by ppc2c.translate ---
    def branch(self, addr, tgt):
        if addr in self.p.import_calls:  # tail call into an imported function
            lib, name, slot = self.p.import_calls[addr]
            self.used_imports.add(slot)
            return "MUSTTAIL return %s(c);" % self.imp_name(slot)
        if self.cur_start <= tgt < self.cur_end:
            self.labels.add(tgt)
            if tgt <= addr:  # loop back-edge: re-read guest memory (spin waits, see PPC_LOOP in ppc.h)
                return "PPC_LOOP(); goto L_%08X;" % tgt
            return "goto L_%08X;" % tgt
        if tgt in self.entries:
            return "MUSTTAIL return f_%08X(c);" % self.sym(tgt)
        return "c->pc = 0x%08Xu; MUSTTAIL return ppc_dispatch(c);" % tgt

    def call(self, addr, tgt):
        if addr in self.p.import_calls:
            lib, name, slot = self.p.import_calls[addr]
            self.used_imports.add(slot)
            return "%s(c);" % self.imp_name(slot)
        if addr in self.p.undef_calls:
            return "ppc_unimplemented(c, 0x%08Xu, 0); /* call to undefined symbol */" % addr
        if tgt in self.entries:
            return "f_%08X(c);" % self.sym(tgt)
        return "c->pc = 0x%08Xu; ppc_dispatch(c);" % tgt

    def ret(self):
        return "return;"

    def indirect_jump(self, addr):
        jt = self.p.jump_tables.get(addr)
        if jt:
            base, count = jt
            cases = []
            for i in range(count):
                slot = base + 4 * i
                if self.cur_start <= slot < self.cur_end:
                    self.labels.add(slot)
                    cases.append("case 0x%08Xu: goto L_%08X;" % (slot, slot))
            back = any(self.cur_start <= base + 4 * i <= addr for i in range(count))  # may loop: see branch()
            return "%sswitch (c->ctr) { %s } c->pc = c->ctr; MUSTTAIL return ppc_dispatch(c);" % (
                "PPC_LOOP(); " if back else "", " ".join(cases))
        return "c->pc = c->ctr; MUSTTAIL return ppc_dispatch(c);"

    def sym(self, addr):
        """The canonical (USA) address `addr` is named by: the same number for the USA build, the
        function's canonical address for any other. Generated symbols use it so that the runtime's
        f_XXXXXXXX, hook_XXXXXXXX and site_XXXXXXXX never change with the build.

        Code without a canonical counterpart -- a function only this build has, or an entry the
        fixpoint found inside a function this build compiled differently -- is named
        f_8XXXXXXX (builds.BUILD_ONLY | its own address), so it never takes a canonical name."""
        canon = self.canon_of.get(addr)
        if canon is not None:
            return canon
        if self._differs_inside(addr):
            return game_builds.BUILD_ONLY | addr
        return self.build.canon_code(addr)

    def _differs_inside(self, addr):
        """Is `addr` past the entry of a function this build compiled differently (its address)?"""
        b = self.build
        if not getattr(b, "differing", None):
            return False
        if not hasattr(self, "_other_differ"):
            self._other_differ = sorted((o, o + s) for _, _, o, s in b.differing)
            self._other_differ_starts = [o for o, _ in self._other_differ]
        i = bisect.bisect_right(self._other_differ_starts, addr) - 1
        return i >= 0 and self._other_differ[i][0] < addr < self._other_differ[i][1]

    def _check_names(self):
        """Two different addresses of this build must never get the same generated name."""
        seen = {}
        for a in sorted(self.entries | self.hooks | self.sites):
            n = self.sym(a)
            if n in seen and seen[n] != a:
                raise SystemExit("%s build: %08X and %08X would both be named %08X" % (
                    self.build.name, seen[n], a, n))
            seen[n] = a

    def imp_name(self, slot):
        lib, name, kind = self.imports[slot]
        return "imp_%s_%s" % (c_ident(lib.replace(".rpl", "")), c_ident(name))

    # --- emission ---
    def emit_function(self, start):
        self.cur_start, self.cur_end = start, self.func_end(start)
        self.labels = set()
        body = []
        for a in range(start, self.cur_end, 4):
            w = self.p.word(a)
            try:
                s = translate(a, w, self)
            except Unhandled as e:
                self.unhandled[str(e)] += 1
                s = "ppc_unimplemented(c, 0x%08Xu, 0x%08Xu);" % (a, w)
            body.append((a, w, s))
        hooked = start in self.hooks
        # the passes (crlive.py, leaflocal.py) only where no outside code can look at this function's
        # registers mid-way: not in hooked functions (hook_X runs around f_X_orig), not in functions
        # with instruction hooks (ppc_host_call(c, site_X) reads and changes the Cpu struct) and not in
        # builds with guest mod hooks (a mod may hook or replace any function). Experimental patched
        # assembly can also return scratch registers outside the EABI, so preserve every write there.
        plain = self.preserve_registers or hooked or self.mod_hooks or any(a in self.sites for a, _, _ in body)
        if CRLIVE and not plain:
            live_after, fields = crlive.analyze(body, self.cur_start, self.cur_end, self.p.jump_tables, branch_target,
                                                self.sites)
            body = [(a, w, crlive.rewrite(s, fields[i], live_after[i], CR_CHECK, a)) for i, (a, w, s) in enumerate(body)]
            self.cr_stats[0] += sum(1 for f in fields if f is not None)
            self.cr_stats[1] += sum(1 for i, f in enumerate(fields) if f is not None and (live_after[i] >> (4 * f)) & 0xF == 0)
        elif CRLIVE and CR_CHECK and not self.mod_hooks and not self.preserve_registers:
            # checking build: plain functions store every CR bit, but they still check what they read
            # (a bit another function dropped)
            body = [(a, w, crlive.rewrite(s, None, 0, True, a)) for a, w, s in body]
        raws = set()
        if RAWSTORE:
            body, raws = rawstore.transform(body, self.labels, self.sites)
            self.raw_stores += sum(1 for _, _, s in body if "st32(ea, fw" in s)
            self.single_stores += sum(1 for _, _, s in body if "st32(ea, f32_as_u32((float)" in s)
        # restrict: guest memory never aliases the register file, so the compiler may keep
        # registers in host registers across guest loads/stores
        name = self.sym(start)
        fname = ("f_%08X_orig_rc" if start in self.hooked_rc else "f_%08X_orig") % name if hooked else "f_%08X" % name
        out = []
        if hooked:
            # runtime hook: callers reach hook_X, which may call the original code (f_X_orig)
            out.append("void f_%08X(Cpu* __restrict c) { ppc_host_call(c, hook_%08X); }\n" % (name, name))
        if start in self.hooked_rc:
            # decomp build (hooked-body): the hook's original is the decompiled body (or this code, the slot's original)
            out.append("void f_%08X_orig(Cpu* __restrict c) { hookorig_%08X(c); }\n" % (name, name))
        out += ["void %s(Cpu* __restrict c) {" % fname, "    PPC_ENTER(0x%08Xu);" % start]
        if self.mod_hooks:
            # guest mods: the check sits in the game's code (f_X, or f_X_orig behind a port hook), so the
            # port's own hooks (interpolation) stay outermost and mods hook the game's code
            out.append("    PPC_MOD_HOOK(%d, 0x%08Xu);" % (self.ordinal[start], start))
        if raws:
            out.append("    uint32_t %s;" % ", ".join("fw%d" % n for n in sorted(raws)))
        tail_wb = ""
        stmts = [s for _, _, s in body]
        if LEAF and not plain and leaflocal.eligible(stmts):
            prologue, stmts, tail_wb = leaflocal.transform(stmts)
            body = [(a, w, s) for (a, w, _), s in zip(body, stmts)]
            out += ["    %s" % p for p in prologue]
            self.leaf_count += 1
        elif NONLEAF and not plain:
            done = leaflocal.transform_nonleaf(stmts, [a for a, _, _ in body])
            if done:
                prologue, stmts, tail_wb = done
                body = [(a, w, s) for (a, w, _), s in zip(body, stmts)]
                out += ["    %s" % p for p in prologue]
                self.nonleaf_count += 1
        for a, w, s in body:
            if a in self.labels:
                out.append("L_%08X: ;" % a)
            if a in self.sites:
                out.append("    ppc_host_call(c, site_%08X);" % self.sym(a))
            out.append("    %s /* %08X: %08X */" % (s, a, w))
        # fall through into the next function
        if self.cur_end < self.p.text_hi:
            # code falling into a hooked function continues with its original code
            nxt = ("f_%08X_orig" if self.cur_end in self.hooks else "f_%08X") % self.sym(self.cur_end)
            out.append("    %sMUSTTAIL return %s(c);" % (tail_wb + " " if tail_wb else "", nxt))
        else:
            out.append("    ppc_unimplemented(c, 0x%08Xu, 0); /* fell off end of text */" % self.cur_end)
        out.append("}")
        return "\n".join(out), len(body)

    def run(self, outdir, per_file):
        os.makedirs(outdir, exist_ok=True)
        # (CMakeLists.txt checks that this marker matches WWHD_ONLINE)
        marker = os.path.join(outdir, "online_hooks.txt")
        if self.online_hooks_file:
            shutil.copyfile(self.online_hooks_file, marker)
        elif os.path.exists(marker):
            os.remove(marker)
        self.unhandled = collections.Counter()
        self.cr_stats = [0, 0]  # CR writers, writers with no live bit
        self.leaf_count = 0
        self.nonleaf_count = 0
        self.used_imports = set()
        self.imm_override = self.imm_override
        files, cur, n = [], [], 0
        self.ordinal = {e: i for i, e in enumerate(self.sorted_entries)}
        for start in self.sorted_entries:
            src, count = self.emit_function(start)
            cur.append(src)
            n += count
            if n >= per_file:
                files.append(cur)
                cur, n = [], 0
        if cur:
            files.append(cur)
        # Each code file declares only what it refers to (issue #1028), not the whole funcs.h: an installed game's
        # compiled-object cache is keyed by a source's preprocessed text, so with funcs.h included every object missed
        # whenever any function's declaration came or went (one new hook: all of them). The prelude and the
        # declarations are funcs.h's own lines, in funcs.h's order; funcs.h stays for every other user.
        prelude, decls = self.header_parts()
        index = declaration_index(decls)
        for i, funcs in enumerate(files):
            text = "\n\n".join(funcs)
            with _Output(os.path.join(outdir, "code_%03d.c" % i)) as f:
                f.write(prelude + declarations_for(text, decls, index) + "\n" + text + "\n")
        self.write_headers(outdir, prelude, decls)
        if ppc2c.NAN_PROPAGATION:  # the helpers, next to funcs.h (the decomp's verify build has its own runtime)
            with _Output(os.path.join(outdir, "ppc_nan.h")) as f:
                f.write(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "ppc_nan.h"), encoding="utf-8").read())
        if getattr(self.build, "randomizer", False):
            with _Output(os.path.join(outdir, "randomizer.json")) as output:
                json.dump(self.build.randomizer_report, output, indent=2)
                output.write("\n")
        else:
            Path(outdir, "randomizer.json").unlink(missing_ok=True)
        self.write_report(outdir, len(files))

    def static_float_gqrs(self):
        """GQRs (bit n: GQRn) that no mtspr in the game's code writes. The runtime starts every
        thread with GQR0, GQR1, GQR6 and GQR7 at 0 (threads.cpp) and GQR2-5 at quantized formats,
        so only GQR0 and GQR1 can count."""
        written = set()
        for a in range(self.p.text_lo, self.p.text_hi, 4):
            w = self.p.word(a)
            if w >> 26 == 31 and (w >> 1) & 0x3FF == 467:  # mtspr
                spr = ((w >> 16) & 31) | (((w >> 11) & 31) << 5)
                if 912 <= spr <= 919 or 896 <= spr <= 903:
                    written.add((spr - 912) if spr >= 912 else (spr - 896))
        return sum(1 << n for n in (0, 1) if n not in written)

    def header_parts(self):
        """funcs.h's parts: its prelude (the definitions and includes before the declarations) and its declarations
        as [(symbol, line)] in its order; a section heading comes with the first declaration after it"""
        # GQRs no instruction of the game writes keep their initial value (0: plain floats), so paired-
        # single loads and stores through them need no check of the GQR (ppc.h psq_load_l)
        # (not with guest mod hooks: a mod's code may write any GQR)
        gqr = ("#define PPC_GQR_STATIC_FLOAT 0x%02X\n" % self.static_float_gqrs()
               if GQR_STATIC and not self.mod_hooks else "")
        prelude = '%s%s#include "ppc.h"\n\n' % ("#define PPC_CR_CHECK 1\n" if CR_CHECK else "", gqr)
        if ppc2c.NAN_PROPAGATION:  # --ppc-nan-propagation: the helpers the float instructions call
            prelude += '#include "ppc_nan.h"\n\n'
        decls = []
        for e in self.sorted_entries:
            decls.append(("f_%08X" % self.sym(e), "void f_%08X(Cpu* __restrict c);\n" % self.sym(e)))
        heading = "\n/* hooked functions: hook_X is implemented in the runtime, f_X_orig is the game's code */\n"
        if not self.hooks:
            decls.append((None, heading))  # (funcs.h has the heading whatever follows)
        for e in sorted(self.sym(a) for a in self.hooks):
            decls.append(("f_%08X_orig" % e, heading + "void f_%08X_orig(Cpu* __restrict c);\n" % e))
            decls.append(("hook_%08X" % e, "void hook_%08X(Cpu* c);\n" % e))
            heading = ""
        if self.hooked_rc:
            heading = "\n/* decomp build: hooked functions whose original is decompiled (hookorig_X: runtime) */\n"
            for e in sorted(self.sym(a) for a in self.hooked_rc):
                decls.append(("f_%08X_orig_rc" % e, heading + "void f_%08X_orig_rc(Cpu* __restrict c);\n" % e))
                decls.append(("hookorig_%08X" % e, "void hookorig_%08X(Cpu* c);\n" % e))
                heading = ""
        if self.decomp_kept:
            heading = "\n/* decomp build: listed functions kept as they are (table.c g_recomp_decomp_kept) */\n"
            for a, _ in self.decomp_kept:
                # (a kept hooked function is declared above already: the same line twice, as funcs.h always had)
                decls.append(("f_%08X_orig" % self.sym(a), heading + "void f_%08X_orig(Cpu* __restrict c);\n" % self.sym(a)))
                heading = ""
        heading = "\n/* instruction-level hooks (\"@ADDR\" in hooks.txt), run before the instruction at ADDR */\n"
        if not self.sites:
            decls.append((None, heading))
        for e in sorted(self.sym(a) for a in self.sites):
            decls.append(("site_%08X" % e, heading + "void site_%08X(Cpu* c);\n" % e))
            heading = ""
        heading = "\n/* imported functions */\n"
        if not any(kind == "f" for _, _, kind in self.imports.values()):
            decls.append((None, heading))
        for s in sorted(s for s, (lib, name, kind) in self.imports.items() if kind == "f"):
            decls.append((self.imp_name(s), heading + "void %s(Cpu* c);\n" % self.imp_name(s)))
            heading = ""
        return prelude, decls

    def write_headers(self, outdir, prelude=None, decls=None):
        func_slots = sorted(s for s, (lib, name, kind) in self.imports.items() if kind == "f")
        if prelude is None:
            prelude, decls = self.header_parts()
        with _Output(os.path.join(outdir, "funcs.h")) as f:
            f.write("#pragma once\n" + prelude)
            f.write("".join(line for _, line in decls))
        with _Output(os.path.join(outdir, "table.c")) as f:
            f.write('#include "funcs.h"\n#include "recomp_table.h"\n#include "guest_addr.h"\n\n')
            f.write("const RecompEntry g_recomp_funcs[] = {\n")
            for e in self.sorted_entries:
                f.write("    {0x%08Xu, f_%08X},\n" % (e, self.sym(e)))
            f.write("};\nconst unsigned g_recomp_func_count = %d;\n\n" % len(self.sorted_entries))
            f.write("const RecompImport g_recomp_imports[] = {\n")
            for s, (lib, name, kind) in sorted(self.imports.items()):
                fn = self.imp_name(s) if kind == "f" else "0"
                addr = self.data_import_addr.get(s, s)
                f.write('    {0x%08Xu, 0x%08Xu, "%s", "%s", %d, %s},\n' % (s, addr, lib, name, kind == "f", fn))
            f.write("};\nconst unsigned g_recomp_import_count = %d;\n" % len(self.imports))
            f.write("const uint32_t g_recomp_entry_point = 0x%08Xu;\n" % self.p.entry)
            f.write("const unsigned g_recomp_bottle_hooks = %d;\n" % self.bottle_hooks)
            self.write_build_map(f)
            if self.decomp_hooks_file:
                self.write_decomp(f, outdir)
            # Off mode emits exactly devel's files, including table.c. Only an enabled
            # build registers hook tables with the runtime; the marker cannot be
            # spoofed by changing a player setting or a sidecar JSON file.
            if self.mod_hooks:
                n = len(self.sorted_entries)
                f.write("\n/* guest mod hooks: on */\n")
                f.write("static uint8_t mod_hook_flags[%d] = {0};\n" % n)
                f.write("static const PpcFunc mod_bodies[] = {\n")
                for e in self.sorted_entries:
                    f.write("    f_%08X%s,\n" % (self.sym(e), "_orig" if e in self.hooks else ""))
                f.write("};\n")
                f.write("extern void ppc_mod_register(unsigned, uint8_t*, const PpcFunc*);\n")
                f.write("__attribute__((constructor)) static void register_mod_hooks(void) {\n")
                f.write("    ppc_mod_register(%d, mod_hook_flags, mod_bodies);\n}\n" % n)
        with _Output(os.path.join(outdir, "imports.c")) as f:
            # (its own declarations only, as a code file: a new hook elsewhere leaves its compiled object as it was)
            names = {self.imp_name(s) for s in func_slots}
            f.write(prelude + "".join(line.lstrip("\n").replace("/* imported functions */\n", "") for name, line in decls
                                      if name in names))
            f.write("\nvoid hle_unimplemented(Cpu* c, const char* lib, const char* name);\n\n")
            for s in func_slots:
                lib, name, _ = self.imports[s]
                f.write('__attribute__((weak)) void %s(Cpu* c) { hle_unimplemented(c, "%s", "%s"); }\n' % (
                    self.imp_name(s), lib, name))
        with _Output(os.path.join(outdir, "imports.json")) as f:
            json.dump([{"slot": s, "lib": l, "name": n, "kind": k} for s, (l, n, k) in sorted(self.imports.items())], f, indent=1)

    def write_decomp(self, f, outdir):
        """Decomp build: the listed functions the recompiler kept. The runtime's hook_X (generated from the
        same list) refers to f_X_orig of every listed function, so a kept one gets an f_X_orig too: the
        plain function where it is one (never reached: nothing calls hook_X), else a stop."""
        f.write("\n/* decomp build (--decomp-hooks): %d functions decompiled, %d kept */\n" % (
            len(self.decomp), len(self.decomp_kept)))
        for a, why in self.decomp_kept:
            if a in self.hooks and a not in self.decomp:  # a hooked body kept: the slot's original is f_X_orig itself
                f.write("void f_%08X_orig_rc(Cpu* __restrict c) { f_%08X_orig(c); }  /* %s */\n" % (self.sym(a), self.sym(a), why))
            elif a in self.entries:
                f.write("void f_%08X_orig(Cpu* __restrict c) { f_%08X(c); }  /* %s */\n" % (self.sym(a), self.sym(a), why))
            else:
                f.write("void f_%08X_orig(Cpu* __restrict c) { ppc_unimplemented(c, 0x%08Xu, 0); }  /* %s */\n" % (
                    self.sym(a), a, why))
        kept = sorted(self.canon_of.get(a, a) for a, _ in self.decomp_kept)
        f.write("const uint32_t g_recomp_decomp_kept[] = {%s};\n" % (", ".join("0x%08Xu" % a for a in kept) or "0u"))
        f.write("const unsigned g_recomp_decomp_kept_count = %d;\n" % len(kept))
        # every call of an imported function (bl, REL24 into an import section) -> its import slot: the code in
        # guest memory is not relocated there, so the runtime cannot tell which import a bl calls
        # (runtime/src/decomp: the LR of a decompiled function's guest call is the original's return address)
        calls = sorted((self.canon_of.get(a) or self.build.canon_code(a), slot) for a, (_, _, slot) in self.p.import_calls.items())
        f.write("const uint32_t g_recomp_decomp_import_calls[][2] = {%s};\n" % (
            ", ".join("{0x%08Xu, 0x%08Xu}" % c for c in calls) or "{0u, 0u}"))
        f.write("const unsigned g_recomp_decomp_import_call_count = %d;\n" % len(calls))
        shutil.copyfile(self.decomp_hooks_file, os.path.join(outdir, "decomp_hooks.txt"))

    def write_build_map(self, f):
        """The address map of this build, for the runtime (runtime/include/guest_addr.h)."""
        b = self.build
        f.write('\n/* %s build: canonical (USA) address -> this build\'s (tools/recomp/builds.py) */\n' % b.name)
        f.write('const char g_guest_build_name[] = "%s";\n' % b.name)
        f.write('const char g_guest_build_title_id[] = "%s";\n' % b.title_id)
        f.write('const char g_guest_build_rpx_sha256[] = "%s";\n' % b.sha256)
        for kind, steps in (("code", b.code_steps()), ("data", b.data_steps())):
            f.write("const GuestStep g_guest_%s_steps[] = {%s};\n" % (
                kind, ", ".join("{0x%08Xu, %d}" % (a, d) for a, d in steps)))
            f.write("const unsigned g_guest_%s_step_count = %d;\n" % (kind, len(steps)))

        for kind in ("code", "data"):
            lo, hi = b.bounds.get(kind, (0, 0))
            f.write("const uint32_t g_guest_%s_lo = 0x%08Xu, g_guest_%s_hi = 0x%08Xu;\n" % (kind, lo, kind, hi))
        changed = ", ".join("{0x%08Xu, 0x%08Xu}" % (a, a + size) for a, size, _, _ in b.differing)
        f.write("const GuestChanged g_guest_changed_code[] = {%s};\n" % (changed or "{0u, 0u}"))
        f.write("const unsigned g_guest_changed_code_count = %d;\n" % len(b.differing))
        # canonical functions the build does not have (the Japanese build): guest_code_valid() refuses them
        removed = ", ".join("{0x%08Xu, 0x%08Xu}" % (a, a + size) for a, size in b.removed)
        f.write("const GuestChanged g_guest_removed_code[] = {%s};\n" % (removed or "{0u, 0u}"))
        f.write("const unsigned g_guest_removed_code_count = %d;\n" % len(b.removed))

    def write_report(self, outdir, nfiles):
        with _Output(os.path.join(outdir, "report.txt")) as f:
            f.write("build: %s (title %s)\n" % (self.build.name, self.build.title_id))
            for name, only in self.skipped_hooks:
                f.write("hooks skipped: %s (only for the %s build)\n" % (name, only))
            for where, canon, addr in self.hooks_in_changed:
                f.write("hook on a function this build compiled differently: %08X (here %08X, %s)\n" % (
                    canon, addr, where))
            if self.decomp_hooks_file:
                f.write("decomp build: %d functions decompiled, %d kept\n" % (len(self.decomp), len(self.decomp_kept)))
                for a, why in self.decomp_kept:
                    f.write("  decomp kept: %08X %s\n" % (a, why))
            f.write("functions: %d\nfiles: %d\nfixpoint rounds: %d\n" % (len(self.sorted_entries), nfiles, self.fixpoint_rounds))
            f.write("imports used: %d of %d\n" % (len(self.used_imports), len(self.imports)))
            if ppc2c.NAN_PROPAGATION:
                f.write("PowerPC NaN propagation: on (verification build, ppc_nan.h)\n")
            # only with the passes on: with them off (WWHD_RECOMP_PLAIN=1) every output file is the same
            # as without them
            if getattr(self.build, "randomizer", False):
                f.write("randomizer compatibility: %s; RPX %s\n" %
                        (self.build.randomizer_report["profile"], self.build.sha256))
            if self.preserve_registers:
                f.write("guest register preservation: on (CR liveness and ABI register-local passes off)\n")
            if CRLIVE and not self.mod_hooks and not self.preserve_registers:
                f.write("CR writers: %d, %d with no live bit (liveness on%s)\n" % (
                    self.cr_stats[0], self.cr_stats[1], ", check build" if CR_CHECK else ""))
            if (LEAF or NONLEAF) and not self.mod_hooks and not self.preserve_registers:
                f.write("leaf functions with registers in locals: %d\n" % self.leaf_count)
                f.write("functions with calls with registers in locals: %d\n" % self.nonleaf_count)
            if RAWSTORE:
                f.write("raw lfs->stfs copies (rawstore.py): %d, stores of single results: %d\n" % (self.raw_stores, self.single_stores))
            f.write("unhandled instruction kinds:\n")
            for k, v in self.unhandled.most_common():
                f.write("  %6d  %s\n" % (v, k))
        print(open(os.path.join(outdir, "report.txt")).read())


if __name__ == "__main__":
    ap = argparse.ArgumentParser(usage=__doc__.strip().splitlines()[2].replace("usage: ", ""))
    ap.add_argument("rpx")
    ap.add_argument("outdir")
    ap.add_argument("--insns-per-file", type=int, default=30000)
    ap.add_argument("--build", help="which build the rpx is, when it should not be identified by "
                                    "its SHA-256 (%s)" % ", ".join(b.name for b in game_builds.all_builds()))
    ap.add_argument("--mod-hooks", action="store_true", default=os.environ.get("WWHD_RECOMP_MOD_HOOKS") == "1")
    ap.add_argument("--randomizer", action="store_true", help="validate and translate a compatible randomized RPX (USA, EU or JP)")
    ap.add_argument("--expected-rpx-sha256", help="randomizer: require the exact RPX checked by setup")
    ap.add_argument("--preserve-registers", action="store_true",
                    help="experimental patched RPX: preserve scratch GPR/FPR/CR writes across guest calls")
    ap.add_argument("--online-hooks", action="store_true", default=os.environ.get("WWHD_RECOMP_ONLINE_HOOKS") == "1",
                    help="the code for an online play build (CMake WWHD_ONLINE=ON)")
    ap.add_argument("--decomp-hooks", help="the decomp build's function list (tools/decomp_build/gen.py)")
    ap.add_argument("--ppc-nan-propagation", action="store_true", default=os.environ.get("WWHD_RECOMP_PPC_NAN") == "1",
                    help="verification builds: float instructions return the NaN operand the PowerPC would (ppc_nan.h)")
    a = ap.parse_args()
    ppc2c.NAN_PROPAGATION = a.ppc_nan_propagation
    if a.randomizer and a.build:
        ap.error("--randomizer and --build cannot be combined")
    if a.randomizer and a.decomp_hooks:
        ap.error("--randomizer and --decomp-hooks cannot be combined")
    if a.expected_rpx_sha256 and not a.randomizer:
        ap.error("--expected-rpx-sha256 requires --randomizer")
    build = None
    if a.randomizer:
        import randomizer_compat
        try:
            build = randomizer_compat.identify(a.rpx, expected_sha256=a.expected_rpx_sha256)
        except (ValueError, OSError, KeyError) as error:
            ap.exit(1, "randomizer compatibility check failed: %s\n" % error)
    if a.build:
        build = game_builds.by_name(a.build)
        if build is None:
            sys.exit("unknown build %r; known: %s" % (a.build, ", ".join(b.name for b in game_builds.all_builds())))
    Recompiler(a.rpx, build, mod_hooks=a.mod_hooks, decomp_hooks=a.decomp_hooks,
               preserve_registers=a.preserve_registers, online_hooks=a.online_hooks).run(a.outdir, a.insns_per_file)
