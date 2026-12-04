"""The decomp version's Python tools run in UTF-8 mode, whatever the system's code page (issue #837)."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

import decomp_setup

HERE = Path(__file__).resolve().parent


class DecompToolsUTF8(unittest.TestCase):
    def test_tools_start_in_utf8_mode(self):
        self.assertEqual(decomp_setup.PY[1:], ["-X", "utf8"])
        with tempfile.TemporaryDirectory() as temporary:
            spec = Path(temporary) / "unit.txt"
            spec.write_bytes("# a comment — with an em dash, “quotes” and 雪\n".encode("utf-8"))
            env = os.environ.copy()
            env["PYTHONUTF8"] = "0"  # as a CJK Windows without the UTF-8 beta option
            env.pop("PYTHONIOENCODING", None)
            # open() without encoding=, as the decompilation's specfile.py reads its unit specs
            code = ("import locale,sys;print(locale.getpreferredencoding(False));"
                    "print(open(sys.argv[1]).read().strip().encode('unicode_escape').decode())")
            r = subprocess.run([*decomp_setup.PY, "-c", code, str(spec)], env=env,
                               capture_output=True, text=True, encoding="utf-8")
            self.assertEqual(r.returncode, 0, r.stderr)
            encoding, text = r.stdout.splitlines()
            self.assertEqual(encoding.lower().replace("-", ""), "utf8")
            self.assertIn("\\u2014", text)

    def test_every_tool_launch_uses_utf8_mode(self):
        for name in ("decomp_setup.py", "setup.py"):
            source = (HERE / name).read_text(encoding="utf-8")
            for line in source.splitlines():
                # a Python tool started from the package: [sys.executable, <script under PKG>, ...]
                if re.search(r"\[sys\.executable,\s*os\.path\.join\(", line):
                    self.fail("%s starts a tool without -X utf8: %s" % (name, line.strip()))


if __name__ == "__main__":
    unittest.main()
