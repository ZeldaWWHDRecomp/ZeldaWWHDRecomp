# Setup (first start)

The release packages contain no game files and no game code. The first start of **Wind Waker HD**
builds the game on the player's machine from their own dump (a disc image, a Cemu archive or an
extracted game folder): it extracts the game (a disc image or archive only), translates its code to C, compiles it with a pinned compiler
and links it with the prebuilt runtime. Later starts launch the built game directly. Player
instructions are in the main README ("Install (releases)").

## Portable releases

A release folder contains `portable.txt`. Then everything stays in `<release>/data`:

| path | what |
|---|---|
| `data/bin/wwhd` (`.exe`) | the built game; `data/bin/portable.txt` puts the runtime in portable mode |
| `data/game/` | game files extracted from a disc image or Cemu archive (an extracted folder chosen by the player is used where it is) |
| `data/save/` | saves |
| `data/user/` | settings, controls, graphics options, save states, shader caches (`host::portable_user_dir()`) |
| `data/captures/` | crash logs (the game runs in `data/`) |
| `data/install.json`, `data/setup.log` | what was prepared (paths inside `data/` relative, so the folder can move), and the setup log |
| `data/toolchain/`, `data/python/` | the downloaded compiler (Windows, Linux; kept by default for guest mods and repair) and Python (Linux without Python 3; the Windows release ships its Python in `tools/python`) |

Guest builds use `data/guest-sdk.json`: setup's compiler argument vector, Python, translator
and runtime headers. Version 2 stores paths inside the portable release relative to the config
file, so moving the release folder preserves them; external/system tools remain absolute.
The Zig global cache also stays in the selected toolchain directory. Version 3 (current) adds
`$RELEASE/<path>` for paths inside an AppImage: its mount point (`/tmp/.mount_XXXXXX`) changes on
every start, so the game resolves them against the running image's `$APPDIR`. A version 2 config
written from an AppImage holds an earlier mount's absolute paths; the game maps those onto the
running image too, and `--repair-guest-python` rewrites them as `$RELEASE/`. Versions 1 and 2 remain
readable. Removing the downloaded compiler is optional, but guest builds then require running
setup again to restore it. No environment secrets are persisted in this file.

Runtime side: a `portable.txt` next to the game executable makes `host::config_dir()` return
`<folder>/user` (`runtime/src/platform/host.h`); `main.cpp` points the macOS-only paths (save states,
display settings, Metal shader cache) there through their existing overrides; `gfx/menu.mm` keeps the
graphics options in `user/graphics.plist` instead of NSUserDefaults; the Controls window does not
autosave its frame. Without the marker (source builds) nothing changes. Shortcuts (Applications entry,
Start menu, applications menu) are only created when the player asks for one; they show the game's own icon
(`write_game_icon`; on macOS a small app that starts the release's app, a link before the game is set up). Outside a portable folder on
Linux (a source build, the AppImage) setup asks "Add a menu entry" (`--desktop-entry` / `--no-desktop-entry`;
yes by default, no from an AppImage; remembered in `install.json` as `desktop_entry`); "no" removes a
`wwhd.desktop` only when its Name, Comment and Exec lines are setup's own.

Without `portable.txt` (a source build, or a Linux AppImage: its mount is read-only, issue #55) the
same tree lives in the per-user folders of earlier releases instead: `data/` above becomes
`~/Library/Application Support/wwhd`, `%LOCALAPPDATA%\WWHD` or `$XDG_DATA_HOME/wwhd`
(`~/.local/share/wwhd`), and `data/user/` becomes that platform's `host::config_dir()`
(`~/.config/wwhd` on Linux). `setup.py default_data_dir()` and `gui/setup_gui.cpp data_dir_of()`
implement the same rule; `tools/release/appimage.py` drops `portable.txt` from the package for exactly
this reason. On macOS the game's executable is then in `~/Applications/Wind Waker HD.app` and everything else stays in
that folder; the game finds it through the app's launcher script (`runtime/src/platform/start_folder.h`
`install_folder`), and a randomized game or another code-mod build chosen for the next start is started from there by
the app. `install.json` then keeps `exe` and `game_dir` as absolute paths (`rel_to_data` is a
no-op without the marker).

## Pieces

| file | what |
|---|---|
| `setup.py` | all of the installation logic (Python 3.8+, standard library only) |
| `decomp_setup.py` | the optional decomp version (macOS, Linux, Windows; fast mode by default, `--decomp-plain` the plain decomp build; [docs/decomp-build.md](../../docs/decomp-build.md)) |
| `decomp_platform.py` | the decomp version's per-OS parts: unit isolation on Linux (zig `ld.lld -r` + `tools/decomp_build/elf_localize.py`) and Windows (`unit_ir.py --libllvm`), capstone pins, the Windows path limit |
| `toolchains.json` | pinned compilers and Python downloads (URL + SHA-256); CI builds with the same ones |
| `gui/setup_gui.cpp` | **Wind Waker HD**, the program a release starts: first-start setup, then the game launcher (SDL3 + Dear ImGui) |
| `install-macos.command` | setup in Terminal, macOS (shipped as `tools/Setup in Terminal.command`) |
| `install-windows.bat` | setup in a console window, Windows (`tools/Setup in a console window.bat`): runs `Wind Waker HD.exe --console-setup`, which runs `setup.py` in that console with the bundled Python (`tools/python`) |
| `install-linux.sh` | setup in a terminal, Linux (`tools/setup-in-terminal.sh`; falls back to a pinned standalone Python) |
| `build_cache.py` | kept translations (`data/code-translations`) and copy-on-write copies (updates, below) |
| `release_update.py` | updating from an earlier release folder (below) |
| `test_setup.py` | unit tests of the helpers (`python3 tools/installer/test_setup.py`) |
| `test_release_update.py` | unit tests of the update pieces |

In a release folder the program is `Wind Waker HD.app` (macOS), `Wind Waker HD.exe` (Windows) or
`wind-waker-hd` plus `Wind Waker HD.desktop` (Linux); the terminal setup in `tools/` is the fallback.

## Updating to a new release

A new release keeps everything the player has and builds only what changed.

- **What is reused.** The translated game code is kept by its inputs in `data/code-translations/`
  (`build_cache.py`: the game's code, the shipped translator, its arguments; two kept, compressed): an
  update whose translator is unchanged translates nothing. Compiled objects are kept in
  `data/code-objects/` by their preprocessed source, flags and compiler (`object_cache.py`; the release
  folder's own path does not count), so a changed translator or runtime header recompiles only the files
  whose text changed. Shaders: the prepared generation is keyed by the renderer's identity
  (`cmake/pipeline_identity_inputs.txt`), not by the game binary, so an update that leaves the renderer
  as it was keeps it as it is; when only the renderer changed, the head start is reused and only the
  pipelines are compiled again (the driver's own caches keep what still matches).
  macOS: the last step compiles every shader a launch replays ahead of time into the generation, where
  the game takes them instead of compiling (and keeps no shader text). With Xcode 26 or newer (its Metal
  toolchain is downloaded once if missing), one more Metal warm writes every shader's source
  (`WWHD_SHADERLIB_SOURCES`), compiled by `shader_library.py` into `shaders.metallib` with Xcode's Metal
  compiler. The manifest records it (`library`: `ready`, `unavailable` without Xcode 26, `failed`,
  `skipped`); without it, shaders compile during play as before. A `shaders.metallib` built into an
  Apple TV or iPhone app contains shaders made from the game: such a build is for your own devices and
  must not be distributed.
- **Staged.** The new game is linked into `data/bin.staging`, started once (`wwhd --build-identity`) and
  only then swapped in. The game before it stays as `data/bin.previous` (one previous build; an older
  one goes once the new build has passed its check). An interruption leaves the game before it in
  place; one between the two renames is finished at the next start.
- **From an earlier release folder.** The Welcome screen of a new release that has nothing prepared
  offers *Update from <version>* when an earlier release folder with a prepared game is next to it (or
  one the player chooses). The game is built from that folder's game files and caches first; then its
  data comes over: game files, saves, settings, controls, mods, randomized games, shader caches, the
  compiler and the caches. Where the drive has copy-on-write clones (APFS on macOS, Btrfs or XFS on
  Linux) everything is cloned, which takes no extra space, and the earlier release keeps working on its
  own copy. Elsewhere (NTFS, ext4) it is moved; the screen says before the player confirms that the
  earlier release will not start the game afterwards, its game is kept as `data/bin.previous` and a
  `DATA-MOVED.txt` in its folder says where the data went. The transfer is journaled
  (`data/update-from.json`); an interrupted one is finished from the Welcome screen (*Finish the
  update*). Console: the same question, or `setup.py --update-from <folder> [--allow-move]`.
- **Not brought over:** the earlier release's game binary, its code-mod and randomized-game builds
  (`code-builds/`: they belong to that release; this one builds its own when they are played) and its logs.

## Wind Waker HD (the program a release starts)

On start, when `data/install.json` says the game is prepared for this release (same version as
`sdk/manifest.json`, the executable and the game files are there), it starts the game right away and
shows no window of its own (macOS, Linux: `exec`, so the Dock keeps "Wind Waker HD"; Windows: starts
the game without a console window and exits). Otherwise, or with Shift held at start (macOS,
Windows) or `--setup`, it shows the setup.

Game options given to the program are passed on to the game: `--editor` (the [world
editor](../../docs/mod-editor.md)), `--trace`, `--warm-shaders`, `--renderer NAME`, and everything after
`--`. For example `"Wind Waker HD.exe" --editor`, `open "Wind Waker HD.app" --args --editor` or
`./wind-waker-hd --editor`. All other options are for the setup. The terminal setup (`setup.py`) passes game
options on in the same way when it starts the game.

The setup is only a front end: it runs the release's terminal setup with `--gui-protocol` as a child
process (so Python is found or fetched exactly as in the terminal setup; on Windows it starts
`setup.py` directly with the Python the release ships, see below) and talks to `setup.py`
over its stdin/stdout. Screens: welcome (or, when installed: play / update / repair / reinstall /
import saves or settings / open the folder), choose the disc image, Cemu archive or game folder (native file dialogs), keys
(disc images only: disc key found next to the image or chosen; common key as a file or pasted into a hidden field), installation
(a bar per step, an overall bar, the log under "Details"), optional save import (an HD `cking.sav`
folder, a GameCube `.gci` converted with `tools/savegame/gc2hd.py` (when the save did places whose
HD reward differs, setup lists them and asks: protocol problem `choice`), or the saves and settings of an
earlier installation or another release folder, copied), done (Play, Open folder, Quit; in a portable
release also: remove the downloaded compiler, add a shortcut), and error screens with Retry and Copy
log. On macOS it first checks for Apple's Command
Line Tools and offers Apple's installer, as the Terminal launcher does.

Finding the release folder: the program looks for `tools/installer/setup.py` next to itself (macOS: next
to `Wind Waker HD.app`). A downloaded app opened from Finder on macOS runs from a random read-only copy
of the bundle alone (App Translocation, `/private/var/folders/.../AppTranslocation/<id>/d/`), so it
asks Security.framework (`SecTranslocateIsTranslocatedURL`, `SecTranslocateCreateOriginalPathForURL`,
loaded at run time) where the original bundle is and uses the folder around it. The question is about
the bundle itself: those functions fail for paths that do not exist, such as `Contents/Resources`
(issue #48). The terminal launcher then removes the quarantine from the release folder, so later starts
are not translocated. Before the setup starts, the data folder is checked for writing (a disk image, a
read-only drive). Every "Setup could not continue" screen says what failed (path, operation, error
text) and what to do, offers to show the folder involved, and appends the same text to
`data/setup-window.log` (or, when there is no writable release folder, `~/Library/Logs/Wind Waker HD
setup.log` on macOS, `%TEMP%\Wind Waker HD setup.log` on Windows, `$TMPDIR/wind-waker-hd-setup.log`
on Linux).

Build: `-DWWHD_SETUP_GUI=ON` adds the `wwhd-setup` target (`cmake/SetupGui.cmake`). SDL3 is linked
statically on macOS and Windows (pinned source, release toolchain); Linux uses the shared SDL3 the
release ships in `sdk/runtime`. The ImGui SDL3 and SDL_Renderer backends are the unmodified ones of
the vendored ImGui release.

## Windows: the bundled Python

The Windows release ships the official embeddable Python (`python.windows` in `toolchains.json`)
unmodified in `tools/python`: the release workflow downloads the pinned zip, `tools/release/package.py
--windows-python` checks it against the pin and every file against `tools/release/python-windows-files.json`
and unpacks it, and `tools/release/guard.py` allows exactly those files there. Its programs and DLLs keep
the Python Software Foundation's signature (the release workflow checks it); its license is in
`third-party-licenses/Python.txt`. It lives in the release folder, not in the data folder, because it belongs
to the release (like `tools/` and `sdk/`): the same place works for portable and per-user (`%LOCALAPPDATA%\WWHD`)
installations and for `--data-dir`/`WWHD_DATA_DIR`, and a newer release brings its own.

`Wind Waker HD.exe` starts `tools\python\python.exe tools\installer\setup.py --gui-protocol` directly
(`gui/console_setup_win.cpp`); `--console-setup ARGS` (the first argument; used by
`tools\Setup in a console window.bat`) runs `setup.py ARGS` in the console it was started from. If
`tools\python` is missing, both say that the release is incomplete and should be unzipped again. The program
contains no download code and starts no script host; `setup.py` uses the Windows API through ctypes for its
file dialogs and shortcuts. Until 0.2.6 a PowerShell script started with `-ExecutionPolicy Bypass` removed
the "mark of the web" from every file in the release folder and downloaded Python; antivirus heuristics read
that as a dropper (issue #58). Nothing needs the mark removed: SmartScreen asks once for `Wind Waker HD.exe`
and remembers "Run anyway", and programs started with CreateProcess (Python, the extractor, the compiler,
the game) and DLLs are not checked for it.

## Windows: unpacking the compiler

Setup downloads llvm-mingw (a zip of about 190 MB, SHA-256 checked) into `data\toolchain\` and unpacks its
roughly 10,000 files there. This can take several minutes, longer while an antivirus program scans each new
file; the step shows "Unpacking the compiler … 4,200 of 10,412 files" as it goes (issue #388). When
unpacking or moving the unpacked folder into place fails, setup stops and says why. The usual causes are an
antivirus program locking a file or moving it to quarantine, and a full disk. The technical error is in
`data\setup.log`. Try these in order:

1. Add the release's `data` folder to your antivirus program's exclusions (or wait until its scan has
   finished), free disk space if it is low, and open Wind Waker HD again. The finished download stays in
   `data\toolchain\` and is used again, so only the unpacking repeats.
2. Unpack the compiler yourself and point setup at it (below).

### A compiler folder that lost files

Setup checks the compiler it downloaded each time it uses it. When one of the files it runs is gone (an antivirus
program moved `bin\libLLVM-*.dll` to quarantine, a removal stopped halfway), it says so and gets the compiler again
(issue #997). If the file disappears again right after unpacking, setup stops with the antivirus hint below.

### Using a compiler you unpacked yourself (`WWHD_TOOLCHAIN_DIR`)

`WWHD_TOOLCHAIN_DIR` points setup at an already unpacked copy of the **same pinned compiler**; setup then
neither downloads nor unpacks one. CI uses it too. Setup uses that folder as it is: it only checks that the
files it runs are there (the compiler programs, `llvm-ar` and the LLVM library `bin\libLLVM-*.dll`, which the
decomp version needs) and stops with the missing file named otherwise. It does not check it against the pin, so
it must come from exactly the archive in `toolchains.json` (the `url` of the
`llvm-mingw-20260922-ucrt-x86_64` entry, or `…-aarch64` on Windows on ARM). Keep the folder afterwards:
guest mod builds use the compiler from it.

1. Take the zip setup left in `data\toolchain\` (for example `llvm-mingw-20260922-ucrt-x86_64.zip`), or
   download it from that `url`.
2. Unpack it with 7-Zip or Explorer (**Extract All**) to a short path, for example `C:\wwhd-compiler`. It
   contains one folder named like the zip, for example `C:\wwhd-compiler\llvm-mingw-20260922-ucrt-x86_64`,
   with `bin\` inside.
3. Set `WWHD_TOOLCHAIN_DIR` to that inner folder and run setup again:
   - console setup: in a Command Prompt run
     `set WWHD_TOOLCHAIN_DIR=C:\wwhd-compiler\llvm-mingw-20260922-ucrt-x86_64`, then start
     `tools\Setup in a console window.bat` from that same window;
   - the setup window: run `setx WWHD_TOOLCHAIN_DIR C:\wwhd-compiler\llvm-mingw-20260922-ucrt-x86_64` (or add it
     under **Advanced system settings › Environment Variables**), then open Wind Waker HD again. Remove the
     variable when you no longer need it.

The variable works the same way on Linux with the unpacked `zig-…` folder of the matching `toolchains.json`
entry.

## Linux on x86-64 and arm64

There are two Linux releases, `linux-x86_64` and `linux-aarch64`, built by the same release job on
an x86-64 and an arm64 runner. Each records its toolchain in `sdk/manifest.json`: `zig-0.16.0`
(x86-64 host, target `x86_64-linux-gnu.2.35`) or `zig-0.16.0-aarch64` (arm64 host, target
`aarch64-linux-gnu.2.35`), both pinned with their SHA-256 in `toolchains.json`, so the game code a
player compiles always matches the prebuilt runtime. `setup.py` refuses a release for the other
architecture (`uname -m`), and the terminal setup fetches the matching standalone Python
(`python.linux` or `python.linux-aarch64`) when the system has no Python 3.8+.

On Linux arm64 the runtime reserves the guest's 4 GB at 64 GiB instead of 32 TiB (`PPC_MEM_BASE`,
as on Android): many arm64 kernels (Raspberry Pi OS and other 4K-page configurations) give processes
only a 39-bit (512 GiB) address space. Plain `char` is built signed there (`-fsigned-char`, also
for the player-compiled game code), as on x86-64 and Apple arm64.

The game code is compiled without debug information (`-g0`, on every platform): zig writes it by
default, which made the Linux game about 500 MB. Function names stay in the symbol table, so crash
reports still name them. Developers keep the debug information with `--debug-info` or
`WWHD_SETUP_DEBUG_INFO=1` (also for the decomp version's units).

Options: arguments it does not know are passed to `setup.py` (`--data-dir DIR`, `--app-dir DIR`,
`--jobs N`). For tests: `--self-test` (start setup.py, wait for its hello, render the first screen,
exit 0), `--automate SCRIPT.json` (scripted clicks, see the comment in `setup_gui.cpp`) and
`--screenshots DIR`. With `SDL_VIDEO_DRIVER=offscreen` nothing is shown on screen (software
rendering), which is how CI and local tests run it.

## `setup.py --gui-protocol`

One JSON object per line. Events on stdout all have `"event"`:

| event | fields |
|---|---|
| `hello` | `version`, `platform`, `data_dir`, `app_dir`, `log`, `portable`, `package`, `installed` (state or null), `game_files`, `game_dir`, `save_exists`, `legacy` (an earlier installation to copy from), `free_bytes`, `language_sources` (as the `language_sources` reply), `toolchain`, `code_mods`, `model_sweep` (the experimental step "Preparing shaders: models", off by default; the last choice), `model_sweep_text`, `desktop_entry_offered` (Linux outside a portable folder: the "Add a menu entry" choice, issue #625), `desktop_entry` (its default: the last choice, else yes, no from an AppImage), `desktop_entry_text`, `decomp_offered` (the decomp version can be built: releases that bring its parts), `decomp` (its option), `decomp_text`, `decomp_docs` |
| `log` | `text` (also written to `setup.log`) |
| `plan` | `steps`: `[{id, title}]` of the installation that starts |
| `step` | `n`, `total`, `title`, `id` (`keys`, `archive`, `folder`, `compiler`, `extract`, `copy`, `translate`, `compile`, `app`, `shaders`, `decomp`) |
| `progress` | `label`, `done`, `total`, `detail` |
| `reply` | `id` and `cmd` of the request, `ok`; on failure `problem` and `message` |
| `fatal` | `message` (setup cannot run, e.g. the wrong release for this system) |

Requests on stdin: `{"cmd": ..., "id": n, ...}`

| cmd | fields | reply |
|---|---|---|
| `probe` | `path` | `kind` (`image`/`archive`/`folder`), `disc_key` (found next to the image), `common_key` (where one was found); for a folder `in_place`, `bytes`; for an archive `title`, `folder`, `bytes`, `message` (which title is used and why); problem `wrong_title` when the archive has no usable game |
| `check_keys` | `image`, optional `disc_key_file`, `common_key_file` or `common_key_hex` | `title_id`, `files`, `bytes`; problems `disc_key_wrong`, `common_key_wrong`, `wrong_title`, ... |
| `install` | `source` (`image`/`archive`/`folder`/`installed`), `path`, optional `jobs`, `code_mods`, `model_sweep` (also prepare model shaders, experimental; remembered), `desktop_entry` (Linux: the applications menu entry; remembered), `decomp` (also build the decomp version, in fast mode unless the install chose `--decomp-plain`, [docs/decomp-build.md](../../docs/decomp-build.md); remembered) | streams `plan`/`step`/`progress`/`log`, then `app`, `exe`, `data_dir`, `game_dir`, `toolchain_bytes`, `decomp_exe` (empty when not built), `decomp_error` (why it failed; the normal game is installed) |
| `import_save` | `kind` (`hd`/`gc`), `path`, optional `replace` | `message`; problem `exists` when a save is installed and `replace` is not set (with `replace`, the old save is moved to `save/user.backup-<time>` first) |
| `import_existing` | optional `path` (another release folder; none: the earlier per-user installation), `replace` | `message` (saves and settings copied, never moved; problem `exists` as above) |
| `language_sources` | | `sources`: `[{region (EU/JP), title_id, source, packs: [{file, language, bytes, sha256}]}]` (experimental, [docs/language-packs.md](../../docs/language-packs.md)) |
| `add_language_source` | `path` (a European or Japanese `.wux`/`.wud`, `.wua` or extracted folder), for an image optional `disc_key_file`, `common_key_file` or `common_key_hex` | `sources` (the added ones); only `content/Common/Pack/permanent_2d_*.pack` and `meta/meta.xml` are taken, into `data/game-lang/<EU\|JP>`; problem `language_source` (e.g. the USA game, an update, no packs) or a key problem as for `check_keys` |
| `remove_language_source` | `region` (`EU`/`JP`) | `removed` (the folder) |
| `remove_toolchain` | | `freed` bytes |
| `shortcut` | | `path` of the created shortcut (portable release; with the game's own icon once the game is set up, issue #660; remembered in `install.json` as `shortcut`, and a repair or update writes it again) |
| `launch` | | starts the installed game (the decomp version when `start_decomp` is set) |
| `start_decomp` | `on` | `start_decomp`: Play (and starting Wind Waker HD) starts the decomp version from now on; problem `not_built` |
| `quit` | | |

Keys: an image install uses the keys from the last successful `check_keys`; they stay in the
`setup.py` process's memory and are dropped when the installation starts extracting. Requests are
never logged or echoed, and no key is written to disk or passed on a command line.

## Cemu archives (`.wua`)

A `.wua` is Cemu's Wii U archive: a [ZArchive](https://github.com/Exzap/ZArchive) file (zstd-compressed
64 KiB blocks, SHA-256 of the whole file in its footer) with already decrypted titles, one folder per
title named `<title id>_v<version>`, often the game, its update and DLC together. No keys are needed:
the GUI skips the key screen and the terminal setup asks for none.

`wwhd-extract --title 0005000010143500 info GAME.wua` lists every title folder and the one selected;
setup then decides (`archive_choice` in `setup.py`) and logs which title it uses and why:

- the game itself, `0005000010143500_v0`, `0005000010143600_v0` or `0005000010143400_v0`, is used: the port's translated
  code and its hooks are made for version 0 of the USA, European or Japanese game (the disc and eShop release);
- an update (`0005000e10143500_v..`) is not used, neither its code (another version) nor its data
  files (they belong to the update's code); DLC or other titles are listed as not used;
- an unsupported region, an archive with only the update, another game, or a version other than 0 stop
  with an explanation.

`wwhd-extract --title FOLDER --progress extract GAME.wua data/game.partial` first checks the archive's
SHA-256 ("phase verify", the step's bar shows "checking the archive"), then writes the title folder's
`code`, `content` and `meta` ("phase extract"); damaged archives (exit 8), truncated or foreign files
(exit 7) and a missing title (exit 10) are reported before anything is written. The space check is
the selected title's size plus 1 GB, as for a disc image. Tests: `extract_wua` (ctest, a synthetic
archive written by the test) and `ArchiveTitles` in `test_setup.py`.

## Game version check

The hooks (`tools/recomp/hooks*.txt`) use canonical USA addresses. Setup accepts `code/cking.rpx`
from The Wind Waker HD USA (00050000-10143500), Europe (00050000-10143600) or Japan (00050000-10143400),
version 0. The build registry (`tools/recomp/builds.py`, `builds/eu.json`, `builds/jp.json`) keeps each SHA-256
(a checksum only: it identifies the file and contains nothing of it;
`guard.py` flags 32-digit, key-shaped strings, not 64-digit sums) and `check_game_version` compares
it for every source before anything is translated: an extracted folder at the "folder" step (and
already when the window probes it), a disc image or Cemu archive right after extracting (into
`game.partial`, which is then removed, so an earlier `game/` stays), a repair or update with the
installed files. On a mismatch the message says what was found (another title, "an update merged in"
when `code/app.xml` or `meta/meta.xml` give a version above 0 or the update's title id, otherwise
"not a file the port knows" with the start of its SHA-256), what is needed and how to get it. Tests:
`GameVersion` in `test_setup.py` (synthetic files; `WWHD_GAME_DIR=game` also checks your own copy).
The recompiler reads only `code/cking.rpx` (the runtime checks at start that it matches the translated
code); the other files in `code/` (`app.xml`, `cos.xml`) are metadata and are not checked.
For Europe it emits mapped hooks and runtime address tables automatically; no USA dump or
separate language source is needed. See [regional builds](../../docs/builds.md).


## Local setup Python capabilities

Guest compilation and Python mod setup use the interpreter recorded in `guest-sdk.json`.
Setup verifies Python 3.14 or newer and an actual isolated `compression.zstd` round trip,
rather than assuming that a version number guarantees the optional compiled codec.
Windows uses only the release's official, hash-checked embeddable Python 3.14.8; the
installer never downloads a replacement there. An incomplete/older Windows release must
be replaced with the complete current release.

On macOS (arm64 and x86_64) and Linux (aarch64 and x86_64), a capable setup interpreter is
reused. Otherwise the trusted installer downloads the architecture-specific standalone
Python pinned in `toolchains.json`, verifies its SHA-256, and installs it privately under
`data/setup-python/`. It probes the staged interpreter before selecting it. The system
Python is unchanged. Downloads remain installer operations; mod setup tools retain their
reviewed local file capabilities and cannot download or launch programs.

If that download fails after its retries (issue #472: GitHub answering HTTP 504), setup
still finishes and the game starts. `guest-sdk.json` then names the private Python's
future path in `python`, the reason in `python_pending`, and the interpreter that ran
setup in `setup_python`; `install.json` records `setup_python_missing`. The first mod tool
that needs the Python starts `setup.py --repair-guest-python` with `setup_python` in the
background and shows that it is downloading; a failure is shown once and the next use
retries. A code-mod rebuild or randomizer build first downloads it the same way.

Existing installations can update only this interpreter, preserving the compiler and
other bridge settings, by passing `--repair-guest-python` to their release's terminal
setup launcher (plus `--data-dir PATH` for a nondefault installation). This does not rebuild
game code. A normal setup/repair also refreshes the interpreter configuration. Portable
format-v2 paths remain relative to the data directory and survive moving the release.

The Windows ZIP pin is published by [Python.org](https://www.python.org/downloads/release/python-3148/).
Standalone pins use the publisher's SHA-256 asset digests from
[python-build-standalone 20261003](https://github.com/astral-sh/python-build-standalone/releases/tag/20261003).
When updating Windows, regenerate every-file hashes in `tools/release/python-windows-files.json`
and update the release workflow's versioned DLL signature check together with the archive pin.
Android guest mods remain unsupported; these interpreter paths describe supported desktop setup.
