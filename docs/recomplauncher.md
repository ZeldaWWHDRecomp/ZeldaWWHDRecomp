# RecompLauncher

`recomplauncher.json` (repository root) tells [RecompLauncher](https://github.com/elripalda/RecompLauncher), and other
launchers that read the format, how to set up and start a release. `tools/release/package.py` puts it at the top of
every desktop release zip, and `appimage.py` carries it into the AppImage's root. The format:
<https://recomplauncher.com/schema/recomplauncher.json>. `tools/release/test_recomplauncher.py` checks the file against
the rules it relies on and against what setup and the release actually have; keep both in step.

## What it says

- **Inputs:** the player's `.wux`/`.wud` disc image (then also the disc key and the Wii U common key), `.wua` archive or
  extracted game folder. No game files or keys are in the manifest or the release.
- **Setup:** `--console-setup --yes --no-launch --source=PATH [--disc-key=FILE] [--common-key=FILE]`. Windows runs it
  through `Wind Waker HD.exe`, Linux through `tools/setup-in-terminal.sh`, macOS through `tools/Setup in Terminal.command`.
  With `RECOMPLAUNCHER=1`, setup also prints `progress <0-1> <step>` lines. It builds without the optional choices of the
  setup window (code mods, model shaders, the decomp version).
- **Start:** the program a player starts. On Windows it stays running until the game closes when
  `RECOMPLAUNCHER=1`, so the launcher sees the session.
- **Setting:** full screen or window (`--fullscreen`, `--windowed`).
- **Save:** `{install}/data/save`. Save states, settings and the separate saves of randomized games are not listed, and a
  save folder chosen under Settings > Saves is not followed.

## Where things are written

Everything stays in `data/` in the game's folder, as in any portable release. RecompLauncher unpacks the Linux AppImage
into a plain folder; with `RECOMPLAUNCHER=1` and no `APPIMAGE`, setup and the game's launcher treat that folder like a
portable release. One exception: if the game was already set up in the per-user folder (`~/.local/share/wwhd`) and not
in the game's folder, that installation is used as before, so the save stays in place (and the launcher does not back it
up).

There is no `done` list and no `keeps_copy`: a new release runs setup again with the player's copy. An extracted game
folder is used where it is, so it must stay there.

Android APKs carry no manifest and have no cloud saves through the launcher.
