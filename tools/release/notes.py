#!/usr/bin/env python3
"""Release notes from CHANGELOG.md: install instructions + the release's changes + checksums.

usage: notes.py CHANGELOG.md VERSION SHA256SUMS.txt [--devel COMMIT] [--max-chars N --full-url URL] > notes.md

--devel: notes for the rolling development pre-release; VERSION is then "Next update", the block
of unreleased changes.
--max-chars: GitHub refuses a release body over 125000 characters (HTTP 422 "body is too long"; the
v0.6.0 notes were 138840). Longer notes keep the install text and the checksums; the changes are cut
after the last whole entry that fits, followed by a link to the full section (--full-url: the
CHANGELOG.md of the release's commit; the section's anchor is added).

CHANGELOG.md has one "## vX.Y.Z" section per release; the notes take the section for VERSION
(none found: a pointer to the changelog).
"""
import argparse
import re
import sys


def section(text, title):
    m = re.search(r"^## %s\s*$\n(.*?)(?=^## |\Z)" % re.escape(title), text, re.S | re.M)
    return m.group(1).strip() if m else ""


def anchor(title):
    """GitHub's anchor of a "## title" heading: lower case, punctuation dropped, spaces as hyphens"""
    return re.sub(r"[^\w\- ]", "", title.lower()).replace(" ", "-")


def render(version, new, checksums, devel=None):
    out = ""
    if devel:
        out += ("""**Development build of devel @ %s: not a release.** It has the changes below that are not
released yet, and has had less testing than a release. Use it to try a fix, and include the commit
(%s) when you report a problem. The latest release is on the Releases page.
""" % (devel[:7], devel[:7])) + "\n"
        version = "development build"
    out += ("""**The Wind Waker HD, native PC port, %s**

This release contains **no game files, no game code and no keys**. You need your own disc dump
(.wux/.wud with its disc key, plus the Wii U common key from your console), a Cemu .wua archive
(no keys needed), or an already extracted game folder. The installer builds the game from it on your machine.

**Install:** download the zip for your system, unzip it anywhere and start **Wind Waker HD**. The
first start prepares the game once from your dump (about two minutes); later starts launch it directly.
Everything stays in that folder.
- macOS (Apple Silicon, macOS 14+): `Wind Waker HD.app`. The release is not signed by Apple:
  macOS 15+: System Settings > Privacy & Security > Open Anyway; macOS 14: right-click > Open.
  Keep the app inside the unzipped folder (move the whole folder, not just the app)
- Windows: `Wind Waker HD.exe` (SmartScreen: "More info" > "Run anyway"); `windows-x86_64` for x86-64,
  `windows-arm64` for Windows on ARM (Snapdragon X)
- Linux (glibc 2.35+, Vulkan): `wind-waker-hd`; `linux-x86_64` for x86-64, `linux-aarch64` for arm64
  (Raspberry Pi 5, Asahi Linux, ARM laptops). Or one file: `chmod +x` the `.AppImage` and start it
  from anywhere (Steam Deck included); its game, code, saves and settings go to `~/.local/share/wwhd`
  and `~/.config/wwhd` instead of beside it (Ubuntu 24.04+: `libfuse2t64`, or
  `--appimage-extract-and-run`)
- Android (arm64, Android 13+, Vulkan 1.3): install the `android-arm64.apk` (`android-x86_64` is for
  emulators and Chromebooks), choose your game in the app, and it builds the game on the phone (once,
  a few minutes). Signing certificate SHA-256:
  `7F:F6:D3:5E:4E:45:11:5E:E4:93:65:EF:5B:40:C0:EB:83:EA:F7:6C:C1:1C:E9:67:F2:64:5C:50:4F:58:B2:13`

See "Install (releases)" in the README for details.

## What's new

%s

## Checksums (SHA-256)

```
%s
```
""" % (version, new or "See CHANGELOG.md.", checksums)) + "\n"
    return out


def shorten(version, new, checksums, devel, max_chars, full_url):
    """the notes within max_chars: the changes cut after the last whole top-level entry ("\\n- ") that fits,
    then a link to the full section"""
    notes = render(version, new, checksums, devel)
    if len(notes) <= max_chars:
        return notes
    more = "\n\n…and more: the full list is in [CHANGELOG.md](%s#%s)." % (full_url, anchor(version))
    room = len(new) - (len(notes) - max_chars) - len(more)
    cut = new.rfind("\n- ", 0, max(room, 0))
    if cut <= 0:
        cut = max(room, 0)
    return render(version, new[:cut].rstrip() + more, checksums, devel)


def main():
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    a.add_argument("changelog")
    a.add_argument("version")
    a.add_argument("sums")
    a.add_argument("--devel")
    a.add_argument("--max-chars", type=int)
    a.add_argument("--full-url", help="the CHANGELOG.md of the release's commit (with --max-chars)")
    args = a.parse_args()
    if args.max_chars and not args.full_url:
        a.error("--max-chars needs --full-url")
    with open(args.changelog, encoding="utf-8") as f:
        text = f.read()
    new = section(text, args.version)
    with open(args.sums) as f:
        checksums = f.read().strip()
    if args.max_chars:
        notes = shorten(args.version, new, checksums, args.devel, args.max_chars, args.full_url)
    else:
        notes = render(args.version, new, checksums, args.devel)
    sys.stdout.write(notes)
    if len(notes) < len(render(args.version, new, checksums, args.devel)):
        print("notes shortened to %d characters (limit %d)" % (len(notes), args.max_chars), file=sys.stderr)




if __name__ == "__main__":
    main()
