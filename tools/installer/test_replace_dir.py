#!/usr/bin/env python3
"""setup.replace_dir: a folder Windows holds for a moment is retried; one held for good gives a message (issue #1196)."""
import os
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import setup  # noqa: E402


class ReplaceDir(unittest.TestCase):
    def folders(self, root):
        dst, new = os.path.join(root, "game"), os.path.join(root, "game.new")
        for d, text in ((dst, "old"), (new, "new")):
            os.mkdir(d)
            with open(os.path.join(d, "f"), "w") as f:
                f.write(text)
        return new, dst

    def read(self, dst):
        with open(os.path.join(dst, "f")) as f:
            return f.read()

    def test_briefly_held_folder_is_retried(self):
        real, refusals = os.replace, [PermissionError(13, "Access is denied")] * 2

        def held(a, b):
            if refusals:
                raise refusals.pop()
            real(a, b)

        with tempfile.TemporaryDirectory() as root:
            new, dst = self.folders(root)
            with mock.patch.object(setup.os, "replace", held), mock.patch.object(setup.time, "sleep"):
                setup.replace_dir(new, dst)
            self.assertEqual(self.read(dst), "new")
            self.assertEqual(sorted(os.listdir(root)), ["game"])

    def test_held_folder_gives_a_message_and_keeps_the_old_one(self):
        with tempfile.TemporaryDirectory() as root:
            new, dst = self.folders(root)
            refuse = mock.Mock(side_effect=PermissionError(13, "Access is denied"))
            with mock.patch.object(setup.os, "replace", refuse), mock.patch.object(setup.time, "sleep"):
                with self.assertRaisesRegex(setup.SetupError, "could not replace the folder"):
                    setup.replace_dir(new, dst)
            self.assertEqual(self.read(dst), "old")


if __name__ == "__main__":
    unittest.main()
