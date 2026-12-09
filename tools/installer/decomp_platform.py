"""The decomp version's per-OS parts (decomp_setup.py; docs/decomp-build.md "In setup"): which toolchain does what,
with the compiler setup already downloads for the normal game and nothing from the system.

  macOS    Apple's Command Line Tools: `ld -r` turns hidden symbols local (ld64); fast mode can link the whole image
           with ThinLTO through the compiler's libLTO (decomp_setup.whole_lto).
  Linux    the pinned zig (toolchains.json; also on the Steam Deck, whose system has no compiler): `zig ld.lld -r`
           merges a unit (fast mode: its ThinLTO bitcode, one backend job), then tools/decomp_build/elf_localize.py
           makes its hidden symbols local (llvm-objcopy --localize-hidden, which zig does not have). No whole-image
           link (zig has neither llvm-link nor libLTO).
  Windows  the pinned llvm-mingw: COFF has no relocatable link, so a unit's bitcode (every unit source compiled with
           -flto=thin) is linked and isolated in the IR by tools/decomp_build/unit_ir.py through llvm-mingw's own
           LLVM library (bin/libLLVM-NN.dll, the LLVM C API) and compiled to one native object (--native).
decl_lint.py (fast mode's declaration table) runs `clang++ -fsyntax-only`: the toolchain's own clang++ (Windows:
llvm-mingw's bin; Linux: a script in the work folder that runs zig c++ for the release's target, ZIG_CLANGXX)."""
import glob
import os
import platform
import re
import shutil
import struct
import subprocess
import sys

IS_MAC = sys.platform == "darwin"
IS_WIN = sys.platform.startswith("win")
EXE_SUFFIX = ".exe" if IS_WIN else ""

# fast mode's declaration table runs decl_lint.py, which disassembles the game code with capstone (BSD-3-Clause; a
# py3-none wheel from PyPI: no compiled Python module, its own libcapstone). Pinned per OS and processor
# (platform.machine()); none for Windows on ARM64 (PyPI has no such wheel): fast mode is not offered there
# (tools/release/package.py ships only the plain parts for windows-arm64).
_PYPI = "https://files.pythonhosted.org/packages/"
CAPSTONE = {
    ("darwin", "arm64"): {"url": _PYPI + "8f/43/29cd1dbdb2b55bf339bca36444809503b8311dcc04898726a7e35b47ac86/"
                                         "capstone-5.0.7-py3-none-macosx_11_0_arm64.whl",
                          "sha256": "acb89f5bf6f625745a104a3a44819d3acea173228055c1eadc60d2282ae490bb", "size": 1200084},
    ("darwin", "x86_64"): {"url": _PYPI + "b7/6c/f02847b3385651eb00a6a27049bd12982cdd61e981b248e7f0dc8ed15756/"
                                          "capstone-5.0.7-py3-none-macosx_10_9_x86_64.whl",
                           "sha256": "a9f64e3d75d8c4d7b3d26bba153b2992aadcf6b8d57674b4ef176b4ecdd9822f", "size": 1188995},
    ("linux", "x86_64"): {"url": _PYPI + "15/3e/3a4f45dd4eda6fc8051f76bf3ed50ead6040d827000371211fbaaf057625/"
                                         "capstone-5.0.7-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl",
                          "sha256": "b809a9654844ce0d35099121a851ddd2ab2689df1ff6687037babcedcaae6391", "size": 1482184},
    ("linux", "aarch64"): {"url": _PYPI + "7d/32/084419edcd9a3efaadf5c22166de625090fae833aad0672ddd9fa436d1e2/"
                                          "capstone-5.0.7-py3-none-manylinux_2_17_aarch64.manylinux2014_aarch64.whl",
                           "sha256": "c58546c814567c95e4b9a63bdb8624c960cb8508855c7c767d5f108d7bc09ce2", "size": 1458867},
    ("windows", "x86_64"): {"url": _PYPI + "70/39/2138d890a8e827636b9de9924fbc8527fe83e38b6d26605b30ac55e30ebe/"
                                           "capstone-5.0.7-py3-none-win_amd64.whl",
                            "sha256": "4ab8bcb7da8f221ff45926ca168ca33e76f7237d06fbf3c10780002faa2670e1", "size": 1272204},
}
MACHINES = {"amd64": "x86_64", "x64": "x86_64", "x86_64": "x86_64", "arm64": "arm64", "aarch64": "aarch64"}


# glibc carves an executable's static thread-local data (PT_TLS) out of every thread's stack, so a thread created with
# the default stack size (Mesa's queue threads, SDL's, ...) keeps only what is left: with ~9 MB of TLS (gabi.h's guest
# string tables once per game unit) the Linux decomp version crashed while Vulkan started (ZeldaWWHDRecomp#178).
# setup refuses a decomp version above this (the fixed build has ~60 KB); macOS and Windows keep TLS apart.
STATIC_TLS_LIMIT = 1 << 20


def elf_static_tls(path):
    """an ELF64 executable's static TLS size in bytes (PT_TLS p_memsz, 0 without one); None when it is not ELF64"""
    with open(path, "rb") as f:
        head = f.read(64)
        if len(head) < 64 or head[:4] != b"\x7fELF" or head[4] != 2:
            return None
        e = "<" if head[5] == 1 else ">"
        phoff, = struct.unpack_from(e + "Q", head, 0x20)
        phentsize, phnum = struct.unpack_from(e + "HH", head, 0x36)
        if phentsize < 56:
            return None
        f.seek(phoff)
        table = f.read(phentsize * phnum)
    for i in range(min(phnum, len(table) // phentsize)):
        p_type, = struct.unpack_from(e + "I", table, i * phentsize)
        if p_type == 7:  # PT_TLS
            return struct.unpack_from(e + "Q", table, i * phentsize + 40)[0]
    return 0


def os_name():
    return "darwin" if IS_MAC else "windows" if IS_WIN else "linux"


def capstone_pin(system=None, machine=None):
    """the capstone wheel for this OS and processor, or None"""
    system = system or os_name()
    m = MACHINES.get((machine or platform.machine()).lower(), (machine or platform.machine()).lower())
    if system == "linux" and m == "arm64":
        m = "aarch64"
    if system == "darwin" and m == "aarch64":
        m = "arm64"
    if system == "windows" and m == "aarch64":
        m = "arm64"
    return CAPSTONE.get((system, m))


def total_memory():
    """the machine's memory in bytes (0 when unknown), as setup.default_jobs reads it"""
    try:
        if IS_MAC:
            return int(subprocess.check_output(["sysctl", "-n", "hw.memsize"]))
        if IS_WIN:
            import ctypes

            class MS(ctypes.Structure):
                _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                            ("ullTotalPhys", ctypes.c_ulonglong), ("a", ctypes.c_ulonglong * 6)]
            ms = MS()
            ms.dwLength = ctypes.sizeof(MS)
            ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(ms))
            return int(ms.ullTotalPhys)
        with open("/proc/meminfo") as f:
            return int(re.search(r"MemTotal:\s+(\d+)", f.read()).group(1)) * 1024
    except Exception:
        return 0


def exe_path(data_dir, portable):
    """Where the decomp game goes: next to the normal one in a portable release (it shares bin/'s runtime files and
    portable.txt, so settings, saves and shader caches), else decomp/bin/ in the data folder."""
    if portable:
        return os.path.join(data_dir, "bin", "wwhd-decomp" + EXE_SUFFIX)
    return os.path.join(data_dir, "decomp", "bin", "wwhd" + EXE_SUFFIX)


# Windows: what the decomp step reads or writes below the data folder with ordinary paths (no \\?\) must stay within
# MAX_PATH (setup.WINDOWS_MAX_PATH, 259), unless Windows has long paths enabled (long_paths_enabled). The deepest such
# path is a name of the decompilation's (test_setup.DecompDesktop.test_deepest_decomp_path checks it against the
# submodule):
#   decomp-src\<12 hex>\wwhd_src\include\gc_api\PowerPC_EABI_Support\Runtime\Inc\CPlusLibPPC.h      (94)
# The work folder's are shorter (decomp-work\gen\glued\wwhd_src\JSystem\...\object-ambientlight.cpp, 85; the unit
# objects decomp-work\units\N\K_<source name>.o, 69). Deeper ones are opened with \\?\ paths: setup's own steps
# (unpacking and checking the source), the decompilation's unit specs (tools\verify\units\lib2_agl_18\nulltrap_witness_
# ..., up to 151 below the data folder), which gen.py and decl_lint.py read through the decompilation's
# specfile.longpath and tools/decomp_build/longpaths.py, and decl_lint.py's scratch copies
# (decomp-cache\decl-N\work\decl_lint\tu\<20 hex>_<source name>, 102), which it writes through specfile.longpath; the
# compiler, the linker and llvm-mingw's LLVM library (unit_ir.py) open files through LLVM, which widens long paths
# itself. The programs themselves start from below DATA\toolchain (setup.DEEPEST_DATA_PATH).
DEEPEST_DECOMP_PATH = 94
WINDOWS_MAX_PATH = 259
LONG_PATHS_KEY = r"SYSTEM\CurrentControlSet\Control\FileSystem"


def long_paths_enabled():
    r"""Windows: LongPathsEnabled is 1 in HKLM\SYSTEM\CurrentControlSet\Control\FileSystem (read only; setup never
    changes it). Python, the compiler and the linker then accept ordinary paths beyond MAX_PATH. False when it is
    not set or cannot be read, and on the other OSes."""
    if not IS_WIN:
        return False
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, LONG_PATHS_KEY) as k:
            return winreg.QueryValueEx(k, "LongPathsEnabled")[0] == 1
    except (ImportError, OSError, IndexError):
        return False


def _plain(p):
    """p with backslashes, without a trailing one or an extended-length prefix (\\\\?\\, \\\\?\\UNC\\)"""
    p = os.fspath(p).replace("/", "\\")
    if p.startswith("\\\\?\\UNC\\"):
        p = "\\\\" + p[8:]
    elif p.startswith("\\\\?\\"):
        p = p[4:]
    return p.rstrip("\\")


def nested_folder(package):
    """True when the release folder is inside a folder of the same name (...\\NAME\\NAME, what Windows' Extract All
    makes of NAME.zip)"""
    parts = [x for x in _plain(package).split("\\") if x]
    return len(parts) >= 3 and parts[-1].lower() == parts[-2].lower()


def windows_path_problem(data_dir, windows=None, package=None, long_paths=None):
    """None, or why the data folder is too deep for the decomp step on Windows (checked before the decomp source is
    downloaded). package: the release folder; when the data folder is inside it (a portable release), the message
    names that folder and, when it was unzipped into a folder of the same name, says so. long_paths: Windows has long
    paths enabled (None: read it, long_paths_enabled), then nothing is too deep."""
    if not (IS_WIN if windows is None else windows):
        return None
    most = WINDOWS_MAX_PATH - 1 - DEEPEST_DECOMP_PATH
    data_dir = _plain(data_dir)
    n = len(data_dir)
    if n <= most:
        return None
    if long_paths_enabled() if long_paths is None else long_paths:
        return None
    pkg = _plain(package) if package else None
    if pkg and data_dir.rsplit("\\", 1)[0].lower() == pkg.lower():
        limit = most - (n - len(pkg))
        msg = ("This folder's path is too long for building the decomp version on Windows (%d characters, at most %d "
               "work). Move the Wind Waker HD folder to a shorter place such as C:\\Games\\WindWakerHD (its files "
               "directly inside, not a folder inside a folder of the same name) and start it again." % (len(pkg), limit))
        if nested_folder(pkg):
            msg += (" It is now inside a folder of the same name (%s), as Windows' Extract All unpacks it: move the inner "
                    "folder." % "\\".join(pkg.split("\\")[-2:]))
        return msg
    return ("The data folder's path is too long for building the decomp version on Windows (%d characters, at most %d "
            "work). Choose a shorter place such as C:\\Games\\WindWakerHD and start it again." % (n, most))


def toolchain_kind(tc):
    """"xcode-clt", "zig" or "llvm-mingw" (setup.get_toolchain's Toolchain.kind; read from the compiler otherwise)"""
    kind = getattr(tc, "kind", "") or ""
    if kind:
        return kind
    first = os.path.basename(tc.cxx[0]).lower()
    if first == "xcrun":
        return "xcode-clt"
    if first in ("zig", "zig.exe"):
        return "zig"
    if "mingw32" in first:
        return "llvm-mingw"
    return ""


def tool_path(tc, name):
    """the toolchain's NAME as one path: xcrun -f on the Mac, the compiler's own bin folder otherwise"""
    if tc.cxx and os.path.basename(tc.cxx[0]) == "xcrun":
        return subprocess.run(["xcrun", "-f", name], capture_output=True, text=True, check=True).stdout.strip()
    here = os.path.join(os.path.dirname(tc.cxx[0]), name + EXE_SUFFIX)
    if os.path.dirname(tc.cxx[0]) and os.path.isfile(here):
        return here
    return shutil.which(name) or name


def libllvm(tc):
    """llvm-mingw's LLVM library (bin/libLLVM-NN.dll), or None. WWHD_DECOMP_LIBLLVM: another one (tests)."""
    if os.environ.get("WWHD_DECOMP_LIBLLVM"):
        return os.environ["WWHD_DECOMP_LIBLLVM"]
    found = sorted(glob.glob(os.path.join(glob.escape(os.path.dirname(tc.cxx[0])), "libLLVM-*.dll")))
    return found[-1] if found else None


def clangxx_dir(tc, work):
    """a folder with a `clang++` for decl_lint.py's -fsyntax-only pass (put first on PATH)"""
    kind = toolchain_kind(tc)
    if kind == "zig":
        # zig has no clang++ program: a script that runs zig c++ for the release's target (tc.cxx = zig c++ -target T)
        d = os.path.join(work, "bin")
        os.makedirs(d, exist_ok=True)
        path = os.path.join(d, "clang++")
        with open(path, "w", encoding="utf-8") as f:
            f.write(ZIG_CLANGXX % {"cxx": " ".join(sh_quote(a) for a in tc.cxx)})
        os.chmod(path, 0o755)
        return d
    return os.path.dirname(tool_path(tc, "clang++"))


# decl_lint.py's clang++ on Linux. With -fsyntax-only (how decl_lint.py runs it) clang checks the source and prints its
# diagnostics, the output decl_lint.py reads; then zig, which looks for the object file the check does not write, adds
# "<source>:1:1: error: FileNotFound" (zig 0.16) for every source, which decl_lint.py takes for a compile error of each
# unit (#178: every unit failed, exit 2). The script drops that one line and exits as clang did: 1 on a real error.
ZIG_CLANGXX = """#!/bin/sh
case " $* " in
*" -fsyntax-only "*) ;;
*) exec %(cxx)s "$@" ;;
esac
err=$(%(cxx)s "$@" 2>&1 >/dev/null)
err=$(printf '%%s\\n' "$err" | grep -v ': error: FileNotFound$')
[ -n "$err" ] && printf '%%s\\n' "$err" >&2
case "$err" in
*": error: "* | *": fatal error: "*) exit 1 ;;
esac
exit 0
"""


def sh_quote(a):
    return a if re.match(r"^[A-Za-z0-9_./:=+-]+$", a) else "'" + a.replace("'", "'\\''") + "'"


def unit_flags_extra(tc, fast):
    """more compile options for a game unit: on Windows every unit source is bitcode (the IR isolation needs it;
    fast mode's flags have -flto=thin already)"""
    return ["-flto=thin"] if toolchain_kind(tc) == "llvm-mingw" and not fast else []


def link_flags_extra(tc):
    """more link options for the decomp version. Linux (zig): a position-independent executable. zig links a non-PIE
    image at 16 MB by default, so the program's code, data and brk heap lie below 4 GB, where the decompiled code's
    raw guest addresses (02000000-50000000) live too and gabi.h cannot tell one from the other (ZeldaWWHDRecomp#178:
    a guest string address taken for a host literal stopped the game with SIGILL). The kernel loads a PIE above
    4 GB, as on macOS, Windows and Android. zig compiles position-independent code by default, so the release's
    runtime objects and setup's own link the same way."""
    return ["-pie"] if toolchain_kind(tc) == "zig" else []


def elf_type(path):
    """an ELF64 file's e_type (2 executable, 3 shared object / PIE), None when it is not ELF64"""
    with open(path, "rb") as f:
        head = f.read(18)
    if len(head) < 18 or head[:4] != b"\x7fELF" or head[4] != 2 or head[5] not in (1, 2):
        return None
    return struct.unpack_from("<H" if head[5] == 1 else ">H", head, 16)[0]


def merge_commands(tc, pkg, out, objs, fast, lto=False, liblto=None, python=None):
    """The commands that make one game unit's object `out` from its objects `objs`, hidden symbols local (see the
    module text). lto/liblto: macOS fast mode's whole-image link (decomp_setup.whole_lto). python: the interpreter for
    the port's tools (sys.executable)."""
    python = python or sys.executable
    tools = os.path.join(pkg, "tools", "decomp_build")
    kind = toolchain_kind(tc)
    if kind == "zig":
        lld = [tc.cxx[0], "ld.lld", "-r"] + (["--lto-O2", "--thinlto-jobs=1"] if fast else [])
        return [lld + ["-o", out] + objs, [python, os.path.join(tools, "elf_localize.py"), out]]
    if kind == "llvm-mingw":
        lib = libllvm(tc)
        if not lib:
            # (setup.get_toolchain gets the pinned compiler again when its folder lacks it, issue #997)
            raise OSError("the compiler (llvm-mingw, %s) has no bin/libLLVM-*.dll: run setup again, it gets the compiler "
                          "again (an antivirus program may have moved the file to quarantine)" % os.path.dirname(tc.cxx[0]))
        return [[python, os.path.join(tools, "unit_ir.py"), out, "--libllvm", lib, "--cc", tc.cxx[0], "--native"] + objs]
    # macOS (Apple's Command Line Tools), as before
    if lto:
        return [[python, os.path.join(tools, "unit_ir.py"), out, "--liblto", liblto, "--cc", tool_path(tc, "clang++")]
                + objs]
    if fast:
        return [tc.cxx + ["-r", "-nostdlib", "-flto=thin", "-o", out] + objs]
    return [["xcrun", "ld", "-r", "-o", out] + objs]
