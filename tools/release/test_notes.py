"""notes.py: the release notes, cut to GitHub's limit for a release and the development build alike.

python3 tools/release/test_notes.py
"""
import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notes  # noqa: E402

URL = "https://github.com/o/r/blob/0123456789abcdef/CHANGELOG.md"
SUMS = "\n".join("%064x  WindWakerHD-v9.9.9-platform%d.zip" % (i, i) for i in range(9))


def changelog(entries, title="v9.9.9"):
    body = "\n".join("- entry %d: %s" % (i, "word " * 30) for i in range(entries))
    return "# Changelog\n\n## Next update\n\n- unreleased\n\n## %s\n\n### Thanks\n\n%s\n\n## v9.9.8\n\n- old\n" % (title, body)


class Notes(unittest.TestCase):
    def test_anchor(self):
        self.assertEqual(notes.anchor("v0.6.0"), "v060")
        self.assertEqual(notes.anchor("Next update"), "next-update")

    def test_short_notes_unchanged(self):
        new = notes.section(changelog(10), "v9.9.9")
        self.assertEqual(notes.shorten("v9.9.9", new, SUMS, None, 120000, URL), notes.render("v9.9.9", new, SUMS))

    def test_long_release_notes_cut_at_an_entry(self):
        new = notes.section(changelog(1000), "v9.9.9")  # about 160000 characters
        self.assertGreater(len(notes.render("v9.9.9", new, SUMS)), 125000)
        for devel in (None, "0123456789abcdef"):
            got = notes.shorten("v9.9.9", new, SUMS, devel, 120000, URL)
            self.assertLessEqual(len(got), 120000)
            self.assertGreater(len(got), 115000)  # not cut much further than needed
            self.assertIn("**Install:**", got)
            self.assertIn(SUMS, got)  # the checksums stay
            self.assertIn("…and more: the full list is in [CHANGELOG.md](%s#v999)." % URL, got)
            before = got.split("\n\n…and more")[0]
            self.assertRegex(before.rsplit("\n", 1)[1], r"^- entry \d+: (word ){29}word$")  # a whole entry last

    def test_cli_and_real_size(self):
        with tempfile.TemporaryDirectory() as d:
            cl, sums = os.path.join(d, "CHANGELOG.md"), os.path.join(d, "SHA256SUMS.txt")
            open(cl, "w", encoding="utf-8").write(changelog(1000))
            open(sums, "w").write(SUMS)
            tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "notes.py")
            r = subprocess.run([sys.executable, tool, cl, "v9.9.9", sums, "--max-chars", "120000", "--full-url", URL],
                               capture_output=True, text=True, check=True)
            self.assertLessEqual(len(r.stdout), 120000)
            self.assertIn("notes shortened to", r.stderr)
            full = subprocess.run([sys.executable, tool, cl, "v9.9.9", sums], capture_output=True, text=True, check=True)
            self.assertGreater(len(full.stdout), 125000)  # without the option: as before
            bad = subprocess.run([sys.executable, tool, cl, "v9.9.9", sums, "--max-chars", "10"], capture_output=True, text=True)
            self.assertNotEqual(bad.returncode, 0)  # --max-chars needs --full-url


if __name__ == "__main__":
    unittest.main()
