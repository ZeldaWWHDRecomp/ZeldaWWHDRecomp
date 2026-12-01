#!/usr/bin/env python3
"""gabi.h's host/guest pointer test (is_guest, ArgPack) in a game unit built the way setup builds the decomp version:
the decompilation's real gabi.h compiled with the game-build options, the unit merged and isolated with setup's own
commands (tools/installer/decomp_platform.merge_commands), the program linked with the toolchain's compiler driver and
run where it can run (guest_ptr_test.cpp says what it checks). #178: setup's Linux toolchain (zig) links a non-PIE
image at 16 MB, below 4 GB, where gabi.h took every host address for a NULL guest object's member, so a decompiled
function passed by name reached the guest as its host address cut to 32 bits; with that fixed, a raw guest address in
a char pointer (a format string's guest copy) counted as a host literal and guest_str stopped the game (SIGILL).
Setup now links the Linux decomp version as a PIE (loaded above 4 GB, decomp_platform.link_flags_extra), so both
kinds stay apart; the program here is linked the same way.

usage: test_guest_ptr.py --toolchain NAME [--toolchain-dir DIR] [--decomp DIR] [--mode fast|plain|both] [--work DIR]
                         [--no-run]
  (test_unit_merge.py's options; DIR of --decomp: the decompilation, default the port's decomp submodule)
CI: the Linux release jobs (pinned zig). Locally on a Mac: --toolchain xcode-clt (an image above 4 GB); zig's Linux
target with --toolchain zig-0.16.0 --toolchain-dir <a zig 0.16 folder> --no-run (built, linked, its image placement
reported, not run)."""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "installer"))
import test_unit_merge as tum  # noqa: E402 (same folder: run, can_run, the unit options)

MAIN = r"""#include <cstdint>
struct Cpu;
extern "C" void ppc_trap(Cpu*, uint32_t) { __builtin_trap(); }  // (the runtime's; gabi.h's trap path references it)
extern "C" int wwhd_guest_ptr_check();
int main() { return wwhd_guest_ptr_check(); }
"""


def elf_image(path):
    """(ELF type, lowest PT_LOAD address) of a 64-bit little-endian ELF program, or None for another format"""
    with open(path, "rb") as f:
        d = f.read(1 << 16)
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 1:
        return None
    etype, = struct.unpack_from("<H", d, 16)
    phoff, = struct.unpack_from("<Q", d, 0x20)
    phentsize, phnum = struct.unpack_from("<HH", d, 0x36)
    loads = [struct.unpack_from("<IIQQ", d, phoff + i * phentsize) for i in range(phnum)]
    return etype, min(p[3] for p in loads if p[0] == 1)


def one_mode(tc, work, decomp, fast, run_it):
    import decomp_platform
    os.makedirs(work, exist_ok=True)
    env = tc.env or dict(os.environ)
    flags = (tum.UNIT_FLAGS + ["-fno-strict-aliasing", "-DGABI_GAME_BUILD=1", "-include",
                               os.path.join(HERE, "frames_vis.h"), "-I", os.path.join(decomp, "tools", "verify", "include"),
                               "-I", os.path.join(ROOT, "runtime", "include")]
             + (["-flto=thin"] if fast else []) + decomp_platform.unit_flags_extra(tc, fast))
    obj = os.path.join(work, "guest_ptr_test.o")
    tum.run(tc.cxx + flags + ["-c", os.path.join(HERE, "guest_ptr_test.cpp"), "-o", obj], env)
    unit = os.path.join(work, "unit.o")
    for cmd in decomp_platform.merge_commands(tc, ROOT, unit, [obj], fast):
        tum.run(cmd, env)
    main_src = os.path.join(work, "main.cpp")
    with open(main_src, "w") as f:
        f.write(MAIN)
    main_o = os.path.join(work, "main.o")
    tum.run(tc.cxx + ["-std=c++20", "-O2", "-c", main_src, "-o", main_o], env)
    exe = os.path.join(work, "guest_ptr" + (".exe" if decomp_platform.toolchain_kind(tc) == "llvm-mingw" else ""))
    # linked as setup links the decomp version (decomp_platform.link_flags_extra: Linux, a PIE)
    tum.run(tc.cxx + [main_o, unit, "-o", exe] + decomp_platform.link_flags_extra(tc), env)
    what = "fast (ThinLTO bitcode)" if fast else "plain"
    img = elf_image(exe)
    where = ""
    if img:
        where = (" (PIE: loaded above 4 GB)" if img[0] == 3 else
                 " (non-PIE image at %#x%s)" % (img[1], ", below 4 GB: the #178 case" if img[1] < 1 << 32 else ""))
    if not run_it:
        print("ok %s: unit built, merged and linked%s (not run on this host)" % (what, where))
        return
    p = subprocess.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    text = p.stdout.decode("utf-8", "replace").strip()
    if p.returncode:
        raise SystemExit("FAILED %s%s (exit %d):\n%s" % (what, where, p.returncode, text))
    print("ok %s%s: %s" % (what, where, text.splitlines()[-1] if text else ""))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--toolchain", required=True)
    ap.add_argument("--toolchain-dir")
    ap.add_argument("--decomp", default=os.environ.get("WWHD_DECOMP_DIR") or os.path.join(ROOT, "decomp"))
    ap.add_argument("--mode", choices=("fast", "plain", "both"), default="both")
    ap.add_argument("--work")
    ap.add_argument("--no-run", action="store_true")
    a = ap.parse_args()
    if not os.path.exists(os.path.join(a.decomp, "tools", "verify", "include", "gabi.h")):
        raise SystemExit("no decompilation at %s (git submodule update --init decomp, or --decomp DIR)" % a.decomp)
    if a.toolchain_dir:
        os.environ["WWHD_TOOLCHAIN_DIR"] = os.path.abspath(a.toolchain_dir)
    import setup
    work = a.work or tempfile.mkdtemp(prefix="wwhd-guest-ptr-")
    os.makedirs(work, exist_ok=True)
    try:
        tc = setup.get_toolchain(a.toolchain, work, None)
        print("toolchain: %s (%s)" % (tc.desc, " ".join(tc.cxx)))
        run_it = not a.no_run and tum.can_run(tc)
        for fast in ((True, False) if a.mode == "both" else (a.mode == "fast",)):
            one_mode(tc, os.path.join(work, "fast" if fast else "plain"), os.path.abspath(a.decomp), fast, run_it)
    finally:
        if not a.work:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
