#!/usr/bin/env python3
"""npc_catalogue.py finds the message pack of every game region (a European game has no UsEnglish pack)."""
import os, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npc_catalogue  # noqa: E402


def pick(*names):
    with tempfile.TemporaryDirectory() as base:
        os.mkdir(os.path.join(base, 'Pack'))
        for n in names:
            open(os.path.join(base, 'Pack', n), 'wb').close()
        return os.path.basename(npc_catalogue.language_pack(base))


assert pick('permanent_2d_UsEnglish.pack', 'permanent_2d_UsFrench.pack') == 'permanent_2d_UsEnglish.pack'
assert pick('permanent_2d_EuGerman.pack', 'permanent_2d_EuEnglish.pack',
            'permanent_2d_EuFrench.pack') == 'permanent_2d_EuEnglish.pack'
assert pick('permanent_2d_JpJapanese.pack', 'szs_permanent0.pack') == 'permanent_2d_JpJapanese.pack'
assert pick('permanent_2d_EuItalian.pack', 'permanent_2d_EuGerman.pack') == 'permanent_2d_EuGerman.pack'
try:
    pick('szs_permanent0.pack')
    raise AssertionError('a game without a 2D pack was accepted')
except OSError:
    pass
print('ok')
