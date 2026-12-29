"""Windows extended-length paths for the decomp build's own reads of the decompilation (gen.py, decl_table.py,
decl_cache.py).

The decompilation's deepest files, its unit specs (tools/verify/units/lib2_agl_18/nulltrap_witness_..., 127 characters
below its root), exceed MAX_PATH (259 characters) below DATA\\decomp-src\\<12 hex>\\ once the data folder is deeper than
about 110 characters, e.g. a release unzipped in Downloads. Windows without LongPathsEnabled then reports them missing
(open: FileNotFoundError, os.path.isfile: False). The decompilation's own tools/verify/specfile.py opens them through
its longpath(); what this repository reads of that tree (input hashes) goes through longpath() here. The other files
the build reads or writes stay within MAX_PATH below an accepted data folder
(tools/installer/decomp_platform.py DEEPEST_DECOMP_PATH)."""
import os
import sys

LONGPATH_PREFIX = "\\\\?\\"


def native_windows():
    """True on Windows with a Python whose os.path joins with backslashes (not MSYS2's, where a \\\\?\\ path would be
    taken literally)"""
    return sys.platform == "win32" and os.path.join("a", "b") == "a\\b"


def longpath(path, windows=None):
    """path for a Windows file API without the MAX_PATH limit: absolute, normalised, backslashes, with the prefix
    \\\\?\\ (\\\\?\\UNC\\server\\share\\... for a network share); a prefixed path or a device path (\\\\.\\) unchanged.
    Unchanged elsewhere (windows=None: this OS, native_windows()). windows=True: the string form of an absolute
    Windows path, on any OS (tests); a relative one is returned unchanged. The same rules as
    tools/installer/setup.py longpath (test_gen.LongPaths compares them). Only for the file operation itself, never in
    a message or a hash name."""
    native = windows is None
    if not (native_windows() if native else windows):
        return path
    path = os.fspath(path)
    if path.startswith(LONGPATH_PREFIX) or path.startswith("\\\\.\\"):
        return path
    if native:
        path = os.path.abspath(path)
    path = path.replace("/", "\\")
    if path.startswith("\\\\"):  # \\server\share\...
        parts = path[2:].split("\\")
        root, rest = "UNC\\" + "\\".join(parts[:2]) + "\\", parts[2:]
    elif len(path) >= 2 and path[1] == ":":
        root, rest = path[:2] + "\\", path[2:].split("\\")
    else:
        return path
    out = []
    for part in rest:
        if part in ("", "."):
            continue
        if part == "..":
            if out:
                out.pop()
            continue
        out.append(part)
    return LONGPATH_PREFIX + root + "\\".join(out)
