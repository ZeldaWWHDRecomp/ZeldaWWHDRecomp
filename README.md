# The Legend of Zelda: The Wind Waker HD — native port (macOS, Linux, Windows, Android)

[![Discord](https://img.shields.io/badge/Discord-Join%20the%20community-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/dhFYzCJUAm)

A static recompilation of the Wii U version (USA, European or Japanese) that runs natively on **macOS** (Apple Silicon),
**Linux**, **Windows** and **Android** (arm64; the setup app builds the game on the phone, see
[Android](#android-build-it-yourself)). The
game's PowerPC code is translated to C ahead of time, the Cafe OS libraries the game uses are
reimplemented natively, and GX2 graphics are implemented directly on Metal (macOS) or Vulkan (all
platforms), with no Cemu runtime and no GPU command emulation.

How it works and how it differs from running the game in Cemu: [docs/how-it-works.md](docs/how-it-works.md).

Tingle Bottles through a server somebody hosts (experimental, little tested):
[docs/tingle-bottles.md](docs/tingle-bottles.md), [hosting one](docs/tingle-bottles-hosting.md).

The project has three parts:
- **The port** (this repository): the recompiled game on macOS, Linux, Windows and Android, described below.
- **The decompilation** ([ZeldaWWHDDecomp/wwhd](https://github.com/ZeldaWWHDDecomp/wwhd)): readable C++ source
  for the game's code, each function tested against the original. The port can already run it in an
  **decomp build**, the path towards a fully native source port; see
  [decomp build](#optional-decomp-build).
- **Mods** ([ZeldaWWHDRecomp/ZeldaWWHDMods](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDMods)): built-in options
  and a catalogue of community mods, installed from inside the game; see [Mods](#mods).

## What's new

**v0.5.2: the Japanese release, Link's look, an iPhone as the GamePad and a much faster renderer.**
- **New:** the Japanese release is supported, Link's colours can be changed per save file, an iPhone can be the
  Wii U GamePad for the Mac, randomized games are made right in the game, and there are new Fix original game bugs,
  Classic Wind Waker (speedrun), Quit Game and Grass draw distance options. Updates keep your files and only
  recompile what changed.
- **Faster:** draw batching cuts the render thread by about a quarter on phones and more on the Mac, smoother frame
  pacing on Android and the Steam Deck, and far less memory for Metal shaders.
- **Decomp version:** setup lets you choose the recompiled or the decomp version on every platform, with code mods
  and a much faster fast mode.
- Many fixes: 60 fps now matches 30 fps in more places (sky colours, music fades, message icons, objects at sea),
  the Steam Deck Game Mode crash, randomizer fixes for European and Japanese games, and more. Thanks to all
  contributors and VR-WakerHD.

The changes in each update are in [CHANGELOG.md](CHANGELOG.md) and in the release notes on the
[Releases](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/releases) page.

## Legal notice

This is an unofficial fan project. It is not affiliated with, endorsed or sponsored by Nintendo.
"The Legend of Zelda", "The Wind Waker", "Wii U" and related names are trademarks of their
respective owners and are used here only to describe what this software is compatible with.

This repository contains **no game code, no game assets and no keys**: no executable, no
recompiled or disassembled game code, no textures, models, audio, shaders, screenshots or other
material from the game, and no console encryption keys. It contains only the tools and the
runtime written for this project (plus the third-party code listed under Credits).

To use it you need your own, legally obtained copy of the game, dumped from your own Wii U disc
and console. Everything game-specific (the extracted files, the recompiled code in `build/gen/`,
shader caches) is generated locally on your machine from your dump, and must not be
redistributed. The `.gitignore` keeps all of it out of the repository.

## Install (releases)

Releases are portable: unzip, start **Wind Waker HD**, choose your dump. Releases contain only this
project's runtime, tools and setup: **no game files, no game code and no keys**. The game's code can
only exist once it is built from your own dump, so the first start prepares the game once, on your
computer (about two minutes); every later start launches the game directly.

1. Download the zip for your system from the
   [Releases](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/releases) page and unzip it anywhere
   (a games folder, an external drive):
   - **macOS**: Apple Silicon, macOS 14 or newer (Vulkan renderer through MoltenVK, included, by default;
     Metal can be picked in Graphics > Renderer and is used while the Phone GamePad is on)
   - **Windows**: x86-64 (`windows-x86_64`, Windows 10 version 1903 or newer, or Windows 11) or arm64 (`windows-arm64`, Windows 11 on
     ARM, e.g. Snapdragon X), a GPU with Vulkan 1.3 drivers (or Vulkan 1.1 / 1.2 drivers with
     `VK_KHR_dynamic_rendering`). The arm64 zip runs natively, and only on ARM64 (its setup says so
     on an x86-64 PC). On ARM, 60 fps keeps the game's speed by default (Graphics > "Keep game
     speed"), as on Android: where two frames per step do not fit, in-between frames are skipped
     instead of slowing the whole game down
   - **Linux**: x86-64 (`linux-x86_64`) or arm64 (`linux-aarch64`, e.g. Raspberry Pi 5, Asahi Linux
     on Apple Silicon, other ARM boards and laptops), glibc 2.35 or newer (Ubuntu 22.04+, Debian 12+,
     Fedora 36+, Arch, SteamOS 3, Raspberry Pi OS 12), a GPU with Vulkan 1.3 drivers (or 1.1 / 1.2 with
     `VK_KHR_dynamic_rendering`). Take the zip
     that matches `uname -m` (`x86_64` or `aarch64`); setup says so if it doesn't. Or take the
     single-file **AppImage** (same two architectures) instead of the zip (issue #55): `chmod +x` it
     and start it from anywhere, Steam Deck included. Nothing is unzipped and the file itself is never
     written to.
2. Start **Wind Waker HD** (`Wind Waker HD.app`, `Wind Waker HD.exe`, or `wind-waker-hd` /
   `Wind Waker HD.desktop` on Linux). The first start asks for:
   - your **disc image** (`.wux` or `.wud`), a **Cemu archive** (`.wua`), or an already **extracted
     game folder** (with `code`, `content` and `meta`, e.g. from dumpling or Cemu). An extracted folder
     is used where it is, nothing is copied; a disc image or Cemu archive is extracted into the
     release folder (about 1.7 GB);
   - for a disc image, its **disc key** (a `.key` file with the image's name next to it is used
     automatically) and the **Wii U common key** (16 bytes, the same on every console; choose a key
     file or paste the 32 hex digits into the hidden field; a `common.key` next to the image or in the
     release folder is used automatically). Keys are checked before anything is extracted, never
     stored, and not part of any log. A Cemu archive or an extracted folder needs no keys.
   - A Cemu archive (Cemu's "Convert to compressed Wii U archive (.wua)") often holds the game, its
     update and DLC together. Setup uses the game itself, title 00050000-10143500 (USA),
     00050000-10143600 (Europe) or 00050000-10143400 (Japan), version 0, and says
     so in its log; an update in the archive is not used: the port is built for the code of version 0,
     and the update's files belong to its newer code. The archive's checksum is verified before
     anything is extracted.

   Then it prepares the game (extract, translate the code to C, compile with a pinned compiler) and
   offers to bring in a save: a Wind Waker HD `cking.sav` folder (Cemu, Wii U), a GameCube `.gci`
   (converted to HD), or the saves and settings of an earlier installation or another Wind Waker HD
   folder (copied, never moved). The USA version (title 00050000-10143500), the European one
   (00050000-10143600) and the Japanese one (00050000-10143400) are supported, version 0 of each (the disc or eShop release, without the
   update): before translating, setup checks the game's code (`code/cking.rpx`) against the SHA-256
   of each and explains what to use instead when it matches neither (e.g. a game folder with an
   update copied over it). The European game plays in English, French, German, Italian or Spanish —
   its own text, chosen in the settings' Language tab. The Japanese game plays in Japanese; One
   screen mode's Options order is USA/Europe only. How one port serves all three: [docs/builds.md](docs/builds.md).
3. That's it: start Wind Waker HD to play. To repair, update or change the game, hold **Shift** while
   starting it (macOS, Windows) or start it with `--setup` (Linux; also the "Setup" action of its
   menu entry).

First start, per system:
- **macOS**: the release is not signed by Apple, so the first time macOS says the app "cannot be
  opened". macOS 14: right-click (Ctrl-click) the app, **Open**, **Open**. macOS 15 and newer: click
  **Done**, then **System Settings › Privacy & Security › Open Anyway**. If Apple's Command Line Tools
  (the free compiler, which also brings Python) are missing, Wind Waker HD offers Apple's installer.
  Start the app **inside the unzipped folder** and keep it there: it needs `tools/`, `sdk/` and
  `portable.txt` next to it. Don't drag only `Wind Waker HD.app` into Applications; to keep the game
  somewhere else, move the whole folder. The folder must be writable (not a disk image or a read-only
  drive). If macOS asks whether Wind Waker HD may access your Downloads (or Desktop, Documents) folder,
  click **Allow**: the game is prepared in that folder. Releases up to v0.2.3 stopped with "Setup could
  not continue … must stay in the unpacked release folder" when started straight from the unzipped
  download (issue #48, macOS App Translocation); with those, run
  `xattr -dr com.apple.quarantine <the unzipped folder>` in Terminal once, then open the app again.
  When setup cannot continue it says what failed and what to do, and writes it to
  `data/setup-window.log` (or `~/Library/Logs/Wind Waker HD setup.log` when the folder is not writable).
- **Windows**: the release is not code-signed, so SmartScreen may say "Windows protected your PC":
  **More info › Run anyway**. Python comes with the release (`tools/python`, the official embeddable
  Python). The first start downloads the compiler (llvm-mingw, 190 MB) into the release folder, SHA-256 checked, no administrator rights; at the end you can remove
  the compiler again (it is only needed to repair, and downloaded again then).
- **Linux**: start `wind-waker-hd` (or `Wind Waker HD.desktop`; some desktops ask to allow launching
  it first). It uses your Python 3 and downloads the compiler (zig, 55 MB; the x86-64 or arm64 build
  matching your system) into the release folder;
  you can remove it at the end.
- **Linux (AppImage)**: `chmod +x WindWakerHD-*-linux-*.AppImage`, then start that file (from a file
  manager, a terminal or Steam as a non-Steam game). It needs no unzipping and no writable folder of
  its own. Ubuntu 24.04 and newer have no FUSE by default: install `libfuse2t64` (`libfuse2` on older
  releases), or start it with `--appimage-extract-and-run`. Repair or change the game with `--setup`.
  Everything it creates is listed under "Everything stays in the release folder" below.
- **Linux with an NVIDIA GPU on Wayland** (issue #309): on Wayland the game turns on NVIDIA's older
  sync method by itself (`__NV_DISABLE_EXPLICIT_SYNC=1`), because the newer one can make the desktop
  close the game's window. If you see flicker or slowdown, start it with `__NV_DISABLE_EXPLICIT_SYNC=0`
  to switch that off; if the window still closes, start it with `SDL_VIDEO_DRIVER=x11` (XWayland). A
  hybrid laptop also needs `prime-run` to use the NVIDIA GPU.

**Everything stays in the release folder** (in `data/`): the built game, the extracted game files,
saves (`data/save`), settings, controls, save states and shader caches (`data/user`), crash logs
(`data/captures`), the setup log and the downloaded compiler. Nothing is written to your user folders
(Application Support, AppData, .config, Applications, Start menu) unless you tick "add a shortcut" at
the end. To remove everything, delete the folder. Starting a newer release: unzip it next to the old
one, start it, choose your game (the old folder's `data/game` can be used in place) and copy your saves
and settings from the old folder.

The **Linux AppImage is not a portable folder** (issue #55): its file is read-only, so the game, its
code and saves go to `~/.local/share/wwhd` and the settings, controls, save states and caches to
`~/.config/wwhd` (or `$XDG_DATA_HOME` / `$XDG_CONFIG_HOME`; `--data-dir FOLDER` chooses another place
for the first, for example an SD card on a Steam Deck). Nothing is written beside the `.AppImage`. The
applications menu entry (`~/.local/share/applications/wwhd.desktop`, starting the same game) is a setup
choice, "Add a menu entry": off by default from the AppImage, since the AppImage starts the game itself, on
by default for a source build; `--desktop-entry` / `--no-desktop-entry` answer it in a terminal, updates
keep the choice, and "no" removes an entry an earlier setup added (only its own). To remove everything,
delete the file, those two folders and the menu entry if you added one. **Portable use** (the AppImage runtime's own portable mode): start the AppImage once with
`--appimage-portable-home`, or create a folder named like it plus `.home` next to it (for example
`WindWakerHD-v0.2.13-linux-x86_64.AppImage.home`). The AppImage then uses that folder as your home
folder, so the game, its code, saves, settings and caches stay in it (`.local/share/wwhd`,
`.config/wwhd`, `.cache`); keep the file and the folder together, and start the AppImage itself (the
setup's menu entry stays inside that folder too). If your session sets `XDG_DATA_HOME` or
`XDG_CONFIG_HOME`, those still win over the portable folder. The `.data` folder of v0.2.13 is no
longer used (the AppImage says so when it finds one); the changelog has how to move it to `.home`.

The setup also runs in a terminal (the fallback): `tools/Setup in Terminal.command` (macOS),
`tools/Setup in a console window.bat` (Windows), `tools/setup-in-terminal.sh` (Linux). How it works
and the interface between the window and `tools/installer/setup.py`:
[tools/installer/README.md](tools/installer/README.md). Scripted use: `tools/installer/setup.py --help`.

Source builds (below) and the Linux AppImage (without a `.home` folder) are not portable: they keep using the per-user folders
(`~/Library/Application Support/wwhd`, `%LOCALAPPDATA%\WWHD` for the game and saves,
`~/.config/wwhd` for the settings on Linux), as before.

## Requirements (building from source)

- **macOS** on Apple Silicon, **Linux** (x86-64 or arm64, Vulkan) or **Windows** (x86-64 or arm64,
  Vulkan); the platform-specific build steps are under "Building" below
- macOS: Xcode command line tools (`xcode-select --install`)
- zstd for the extractor's `.wua` support: a system one if installed (`brew install zstd`, `apt install
  libzstd-dev`; found through its CMake package or pkg-config), otherwise CMake downloads the pinned
  source (`-DWWHD_BUNDLED_ZSTD=ON` always does, as release builds do)
- CMake 3.20 or newer
- Python 3 with `pycryptodome` for `tools/wudextract.py` (`pip3 install pycryptodome`); the native
  `wwhd-extract` built with the project (`build/cmake/wwhd-extract --help`) needs neither
- optional: `capstone` (`pip3 install capstone`) for the disassembler helper `tools/ppcdis.py`
- optional, decompilation tools only: `ninja` and the requirements of the zeldaret/tww build
  (see below)

You also need, from your own console and disc:

- a disc image of The Wind Waker HD (USA, Europe or Japan) in `.wud` or `.wux` format (or a Cemu archive,
  `.wua`: `build/cmake/wwhd-extract --title 0005000010143500 extract game.wua game`, with
  `0005000010143600` for the European game or `0005000010143400` for the Japanese one, no keys);
- its disc key (16 bytes) in a `.key` file next to the image, with the same base name;
- the Wii U common key, either in a file `common.key` (16 raw bytes or 32 hex digits) next to
  the image or in the current directory, or in the `WIIU_COMMON_KEY` environment variable
  (32 hex digits). As a text file it is one line of 32 hex digits, nothing else; a wrong or
  malformed common key also makes the extraction fail with a decryption error.

None of these are included or will be provided.

## Building

For the Vulkan renderer also: `brew install vulkan-headers vulkan-loader molten-vk glslang` (the
build needs them; the app still runs with Metal on a Mac without them). `-DWWHD_RENDERER=METAL`
builds a Metal-only app without any Vulkan dependency.

```sh
# 1. extract the game into game/ (game.wux with game.key next to it, plus your common key)
python3 tools/wudextract.py game.wux extract game
#    -> game/code/cking.rpx, game/content/..., game/meta/...

# 2. recompile the game code to C (writes build/gen/; stays on your machine).
#    --online-hooks: with online co-op, off until you turn it on in Settings (docs/online-coop.md)
python3 tools/recomp/recomp.py game/code/cking.rpx build/gen --online-hooks

# 3. build
cmake -S . -B build/cmake && make -C build/cmake -j$(sysctl -n hw.ncpu) wwhd
```

### Linux

The Linux build uses the Vulkan renderer with the SDL3 host (windows, input, audio). On Ubuntu 24.04:

```sh
sudo apt install clang cmake ninja-build zlib1g-dev liblz4-dev libvulkan-dev glslang-dev \
  mesa-vulkan-drivers libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev \
  libxfixes-dev libxkbcommon-dev libwayland-dev libasound2-dev libpulse-dev libudev-dev libdbus-1-dev
# SDL3 is not packaged in 24.04: build it from source (https://github.com/libsdl-org/SDL, release-3.2.x)
cmake -S . -B build/linux -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build/linux
./build/linux/wwhd --renderer-smoke     # checks the Vulkan renderer, no game files needed
```

If linking fails with unwinder errors (missing `_Unwind_*` symbols or `-lunwind`), your clang is set up to
use LLVM's libunwind. Configure with the GCC unwinder instead:

```sh
cmake -S . -B build/linux -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_EXE_LINKER_FLAGS="--unwindlib=libgcc"
```

On Arch-based systems (Arch, CachyOS, Manjaro):

```sh
sudo pacman -S clang cmake ninja sdl3 vulkan-headers vulkan-icd-loader glslang shaderc python-pycryptodome
# plus the Vulkan driver for your GPU, e.g. vulkan-radeon (AMD) or vulkan-intel
```

Wii U volumes are case-insensitive and the game asks for paths in a different case than the
extracted folders (e.g. `Audiores` vs `AudioRes`); the runtime resolves such paths itself on
case-sensitive file systems. When the game asks for text (your name), a text window appears over
the game (see *Entering text* under Playing).

On Linux and Windows, **F11** or **Alt+Enter** switches the focused window (TV or GamePad) to full
screen and back; the TV window's full screen (also the settings overlay's *Display > Full screen*) is
remembered in `settings.ini` and the next start begins the same way. Clicking/dragging with the left mouse button in the GamePad window uses the
touch screen. The GamePad screen has the macOS modes (settings overlay, *Display*): a separate
window, a picture-in-picture overlay in a corner of the TV window (corner, size and opacity
selectable; click it to touch), the automatic overlay, off, or the GamePad picture alone in the TV
window (click it to touch); **Ctrl+G** shows/hides it, and the choices are saved in `settings.ini`. Closing the TV window ends the
game; closing the GamePad window only hides it. These builds have no menu bar: the macOS menus'
options (Graphics, Display, Input, Save States) are in the settings overlay (**F1**, see Playing),
plus the number-key shortcuts and the environment variables below.

Settings, controls and save states live under `~/.config/wwhd` (or `$XDG_CONFIG_HOME/wwhd`).
To check the build without the game, `python3 tools/recomp/stubgen.py build/gen-stub` writes
placeholder guest code and `-DGEN_DIR=$PWD/build/gen-stub` builds against it (the result cannot
run the game).

### Windows

The Windows build uses the same Vulkan renderer and SDL3 host as Linux. Both native LLVM and
MSYS2 CLANG64 builds are supported. Choose either method below and use separate build directories
when switching toolchains. Both require the generated `build/gen` from the recompiler steps above.

#### Native LLVM (PowerShell, without MSYS2)

Install LLVM (with `clang` and `clang++`), CMake, Ninja, Visual Studio's **Desktop development
with C++** workload (for the Windows headers and runtime libraries), and the Vulkan SDK. Ensure
`clang`, `clang++`, `cmake` and `ninja` are on `PATH`, and `VULKAN_SDK` points to the SDK installation.
Run from PowerShell:

```powershell
cmake -S . -B build/windows -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows
ctest --test-dir build/windows --output-on-failure
./build/windows/wwhd.exe --renderer-smoke
```

CMake uses installed native dependency packages where available and downloads pinned source
releases of missing glslang, SDL3, zlib and LZ4 dependencies into the build directory. The first
configure therefore needs internet access. SDL3's DLL is copied next to the executable. To use
an existing zlib installation, set `ZLIB_ROOT` or the standard `ZLIB_INCLUDE_DIR`,
`ZLIB_LIBRARY_RELEASE` and `ZLIB_LIBRARY_DEBUG` cache variables.

#### MSYS2 (CLANG64 shell)

Install [MSYS2](https://www.msys2.org/), open its **CLANG64** shell, and install the toolchain and
dependencies with `pacman`. This method uses MSYS2 packages and does not require Visual Studio
Build Tools or the separate Vulkan SDK:

```sh
pacman -S mingw-w64-clang-x86_64-{clang,cmake,ninja,python,vulkan-headers,vulkan-loader,glslang,sdl3,lz4,zlib}
cmake -S . -B build/windows-msys2 -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows-msys2
ctest --test-dir build/windows-msys2 --output-on-failure
./build/windows-msys2/wwhd.exe --renderer-smoke   # checks the Vulkan renderer, no game files needed
```

Run it from the CLANG64 shell, or copy the DLLs it needs (`SDL3.dll`, `libc++.dll`,
`libunwind.dll`, zlib) from `C:\msys64\clang64\bin` next to `wwhd.exe`; `vulkan-1.dll` comes with
your GPU driver. Settings, controls and save states live in `%APPDATA%\WWHD`. Python for the
extraction and recompiler steps can be the MSYS2 one (`pip install pycryptodome`).

For either method, use Release for gameplay performance. Microsoft's `cl.exe` compiler is not
supported because the recompiled game requires Clang's `musttail` support.

The build fails with a clear message if `build/gen` has not been generated. The runtime checks at
startup that `game/code/cking.rpx` matches the recompiled code.

#### Windows on ARM64

On an ARM64 PC (e.g. Snapdragon X), the native LLVM method works with the ARM64 LLVM
(`aarch64-pc-windows-msvc`; the copy in Visual Studio's *C++ Clang tools* component was tested) and
Visual Studio's ARM64 build tools, from an ARM64 developer prompt (`vcvarsarm64.bat`), plus the
ARM64 Vulkan SDK. The release is built like the x86-64 one, with the pinned llvm-mingw for ARM64
hosts (`llvm-mingw-20260922-aarch64` in `tools/installer/toolchains.json`, target
`aarch64-w64-mingw32`); see the `windows` job of `.github/workflows/release.yml`.

With Visual Studio's bundled clang, add `-DCMAKE_LINKER_TYPE=MSVC`: its `lld-link` is built without
libxml2 and embeds an application manifest Windows refuses to start ("side-by-side configuration is
incorrect"); Microsoft's `link.exe` merges it correctly. CMake links clang's compiler-rt builtins on
the MSVC ABI (128-bit division, `__udivti3`, which no MSVC library provides on ARM64).

### Unit tests and faster rebuilds

The unit tests can run in parallel, as CI runs them (use your core count; `-j 8` here):

```sh
ctest --test-dir build/linux --output-on-failure -j 8
```

Each test gets its own user folder. A test's temporary files need names no other test or process
uses: a fixed name in the temp folder breaks under `-j`. A test that checks timing (a wake-up or a
stop within some milliseconds, a sleep against a deadline) fails on a busy CPU without a bug, so
add it to `wwhd_serial_timing_tests` in `CMakeLists.txt` and it runs alone. A test that takes
minutes goes in `wwhd_slow_tests_first`, so it starts first rather than holding up the end of the run.

Most of a build is compiling, and the generated game code is large. With
[ccache](https://ccache.dev) installed, add these to the first `cmake` command to reuse earlier
compiles, including from other build folders:

```sh
-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
```

With several checkouts, set ccache's `base_dir` to a folder above them all
(`ccache --set-config base_dir=$HOME/src`) so they share compiles. In CI, a full Linux build went
from about an hour to under a minute with a filled cache.

### Android (build it yourself)

The Android port is by [rhemfur](https://github.com/rhemfur) (issue #23): the Vulkan renderer on
an arm64 phone through SDL3's Android activity, measured at 30–32 fps in the heaviest scenes on a
Galaxy S25 Ultra (Snapdragon 8 Elite). **Releases never contain `libmain.so` or anything derived
from the game files**, and they never will. An APK you build yourself from your own dump contains
your recompiled game, so it is for your own phone only: don't share it. (CI builds that APK only with
placeholder code, to check that it compiles.)

**Development builds and releases include the setup app** (`…-android-arm64.apk`, no game code in it):
install it, choose your game, and setup builds the game on the phone.

For players: [docs/android.md](docs/android.md) explains what the Android version does, the tested
phones and how to play ([Português](docs/android.pt.md), [Español](docs/android.es.md)).

You need:
- a phone with arm64, Android 13 or newer and Vulkan 1.3;
- **a game controller** (Bluetooth or USB) is best: it is the GamePad's buttons and sticks.
  Without one, the 🎮 button under the view button (top left) shows on-screen controls: two
  sticks, the D-pad, A B X Y, L R ZL ZR and + − (shown or hidden, remembered). They are a second
  controller, so a physical one keeps working, and touches elsewhere still reach the GamePad's
  touch screen. Keyboards only type text (`WWHD_ANDROID_KEYBOARD=1` in `env.txt` makes them a
  GamePad too);
- on the computer: the Android SDK (platform 36, build tools 35.0.0), NDK 30.0.16248370, JDK 17
  or newer, CMake 3.20+ and Ninja, Python 3, and your own game code (steps 1 and 2 under
  Building, **without** `--online-hooks`: the Android build has no online co-op yet. With a desktop
  `build/gen` that has them, recompile into another folder and set `GEN_DIR` to it).

```sh
android/build_native.sh            # libmain.so, libSDL3.so, libc++_shared.so -> android/app/libs
#   CPU=generic (default): any arm64 phone; CPU=oryon-1: tuned for the Snapdragon 8 Elite (e.g.
#   Galaxy S25), runs only there. ANDROID_SDK, NDK_VERSION, GEN_DIR, JOBS: see the script.
python3 android/make_icon.py       # optional: the launcher icon from your game/meta/iconTex.tga (Pillow)
cd android && ./gradlew assembleRelease
adb install -r app/build/outputs/apk/release/app-release.apk
```

Start the app once: it creates `Android/data/org.wwhdrecomp.wwhd/files/` on the phone's storage
(reachable over USB). Copy your extracted game there as `game/` (`code/`, `content/`, `meta/`);
`save/` takes a save (`user/cking.sav`, the same layout as on the computer); `config/wwhd/` holds
`settings.ini` and the shader caches; an optional `env.txt` takes `WWHD_` options, one `NAME=value`
per line. Long-press the app icon to export or import the save as a zip.

In the game, the button in the top left corner switches the view: a tap cycles TV with the GamePad
picture in a corner, the GamePad picture alone (Minus in the game switches to Off-TV Play, the game
on the GamePad) and the TV alone; a long press switches 60 fps (its dot: green on, yellow while the
phone pauses it because it is too slow or too hot). Touches on the GamePad picture touch the
GamePad. The settings overlay (hold Select or press Home) has the other GamePad screen modes and
the graphics options.

## Playing

```sh
./build/cmake/wwhd                 # options: --game DIR (default game), --save DIR (default save)
```

`--renderer=metal` or `--renderer=vulkan` (or `WWHD_RENDERER_RUNTIME=metal|vulkan`) overrides the
saved renderer choice for one start.

**Vulkan presentation** (settings overlay › Graphics › Presentation): *Vsync (smooth)* (FIFO, the
default), *Low latency* (MAILBOX: the newest frame at each refresh, no tearing) or *Off (may tear)*
(IMMEDIATE). Only modes the driver offers can be chosen (MoltenVK on macOS offers vsync and
immediate, no mailbox); a change applies at once and is saved with the other graphics options.
`WWHD_VK_PRESENT_MODE=fifo|mailbox|immediate` overrides it for one start (not saved). The log says
which mode is in use and which the driver offers (`[vulkan] TV present mode fifo (available: …)`).

Two windows open: the TV and the GamePad screen (map, items, menus). Click and drag in the
GamePad window to use the touch screen. Saves go to `save/`.

**Settings overlay:** press **F1** in the game window, or **Cmd+,** on macOS (also *Settings…* in the app
menu; most Mac keyboards send F1 only with **Fn+F1** unless "Use F1, F2, etc. keys as standard
function keys" is on), or hold Select / Minus for half a second, or press Home, on a controller, for an in-game menu over the picture: save states, graphics, display (full screen, remembered for
the next start; picture scaling; the GamePad screen), audio (master, music, sound effects, voices and ambience volumes and the speaker setup),
gameplay mods and cheats (Graphics also has the Vulkan presentation mode), controls (the same controller drawing as Input > Controls…: select a
button or chip and press the key or controller input to use; also on Windows and Linux) and the
console language (only the languages your game contains can be chosen; the USA game has English,
French and Spanish, the European one English, French, German, Italian and Spanish; experimental:
those languages from your own European or Japanese copy of the game played with the USA code, see
[docs/language-packs.md](docs/language-packs.md); fan translations
into Arabic or Hebrew are drawn right to left, see [docs/rtl-text.md](docs/rtl-text.md)).
Mouse, keyboard (arrows, Enter, Esc) and controller (D-pad / stick, A, B; L / R switch tabs) all work.
The game keeps running but gets no input while it is open; Esc, F1 or B closes it. On macOS it shows
the same options as the menu bar, and both stay in sync. Shift+F1 still saves state slot 1; **F6 loads slot 1**.

**Entering text (the name screen):** when the game asks for text — your name when you start a new
file — a text window appears under the game's own name field (also in the GamePad-only and
picture-in-picture modes; it scales down to fit, and on very small windows moves up over the field),
with a field, a character counter (the name takes up to 8 characters) and an on-screen keyboard. The
game's field shows the name in the game's font as you type. Only characters the game's font can draw
are offered: the keys and typed characters are checked against the font the name is drawn with
(`CKingMsg.bffnt`, read from your own game files at run time); a missing one is refused with a short
note. Type on the keyboard (any layout, accents and dead keys, input methods), **Enter** = OK,
**Esc** = Cancel, Backspace / Delete / arrows edit. With a controller: D-pad or left stick choose a
key, **A** types it, **B** deletes, **X** adds a space, **Y** is Shift (once, then Caps), **L / R**
switch between letters, accented letters and symbols (kana on a Japanese game), **ZL / ZR** move the
caret, **Start** or the OK key confirms. The mouse clicks keys too; on Android the system keyboard
also opens. The game gets no input while the window is open, and none after it closes until the
button that confirmed is released. `WWHD_SWKBD_TEXT=<name>` answers automatically (test runs); only
where the overlay can't show does the old prompt remain (the typed text in the window title on
Windows/Linux, a dialog on macOS).

### Controls

Default keyboard layout:

| Keyboard | Wii U GamePad |
|---|---|
| W A S D | left stick (move) |
| arrow keys | right stick (camera) |
| K or Space | A |
| J | B |
| L | X |
| I | Y |
| Q / E | L / R |
| Left Shift | ZL (target) |
| C | ZR |
| Enter / Tab | + / − |
| H | Home |
| 1 2 3 4 | D-pad up / down / left / right |
| X / V | left / right stick click |

**Input › Controls…** remaps everything on a drawing of the controller: click a button, stick
direction or stick click, then press a key or a controller button / stick direction (each input
has a key, an alternate key and a controller binding); Esc cancels, right-click clears. Pressed
buttons light up and the sticks show their deflection, so you can test the mapping; a key bound
twice is marked with a warning. Changes apply immediately, also while playing. A dead zone for
controller sticks and an option to invert the camera's up/down are at the bottom, with **Reset to
Defaults…**. The mapping is saved to `~/Library/Application Support/WWHD/controls.json`
(`WWHD_CONTROLS=<file>` uses another file); deleting it restores the defaults. The diagnostic keys P, F12 and 9, and Esc, remain reserved.

**Settings → Shortcuts** remaps Settings, full screen, Screenshot (**F10**), Quit Game, saving and loading
slots 1–5, and the graphics shortcuts. Each action has a key with Shift/Ctrl/Alt (also Cmd on
macOS), an alternate key, and a controller combination: hold one button, then press another,
for example **Select + D-pad Up**. Click a binding to capture it; Esc cancels, right-click or
**Clear** unbinds it. Conflicting keys (including game controls) and duplicate combinations
are marked. **Reset to defaults** resets this tab. The GamePad picture-in-picture, performance
overlay, mute, volume, Switch first-person aiming (Controls › Camera's First-person aiming, with a
short notice; L3 suits it), Show HUD (brings the faded HUD back for 5 seconds; D-pad Down suits it) and
Quit Game actions start unbound. Defaults otherwise stay unchanged.

**Minimal HUD** (Settings → Display → Screen (HUD), the item menu's settings page, and on macOS
Graphics → Screen (HUD); #453) fades the hearts, rupees, magic meter and button icons while nothing
changes, for a clean picture and against burn-in on OLED screens. Each fade can also be turned on alone:
*Hearts only in combat*, *Rupees only when they change*, *Magic only while used* and *Buttons only when
needed*. The button icons (A, B, X, Y, R, ZR with their action words, and the d-pad's icons) come back
while an enemy is locked on or an item is in hand, for 4 seconds after an item is set on X, Y or R, and
when a button shows a new action such as Open, Speak or Climb (for 4 seconds, or until the action goes
away). The game's own prompt at the bottom of the screen (such as "A Open") is never faded. In menus,
talks and scenes the HUD shows as usual. All off by default; `WWHD_HUD_FADE=minimal` (or a list such as
`hearts,buttons`) turns them on for a run without saving.

**Your own HUD layout** (Settings → Game → HUD, below the fades; #937): choose a *HUD part*
(hearts, rupees, magic, the A/B/X/Y/R/ZR buttons or the d-pad icons), then move it left or right and up or
down, make it smaller or larger (50 to 200%), or hide it with *Always hide*. Moves are a share of the
screen, so a part keeps its place at any aspect ratio; a resized part grows from its corner at the screen's
edge. *Always hide* also applies in menus and talks, and the Show HUD shortcut doesn't bring the part back;
hidden buttons still work. *Reset this part* and *Reset all HUD parts* return to the game's own look, the
default. The buttons move together, not one by one, and the GamePad's own screens stay as they are.
`WWHD_HUD_PLACE="hearts=100,0,150,0;rupees=0,0,100,1"` (right and down in tenths of a percent, size, hidden;
also `magic`, `buttons`, `dpad`) sets a layout for a run without saving.

**Quit Game** opens the quit confirmation directly, without navigating through Settings. Assign a
controller combination in **Settings → Shortcuts → General → Quit Game**, for example hold Select
and press Start. The confirmation starts on **Cancel**; A on Cancel, B or Esc returns to play.
Move onto **Quit** and confirm to close the game. Progress since the last in-game save is lost.

A combination consumes only its two buttons, only while both are held; other game inputs keep
working. Select used as a combination's hold button is reserved for combinations instead of the
held-Select Settings shortcut. **Tapping Home always opens Settings**, even if its keys are cleared;
if Home is a combination hold button, its Settings tap acts on release. Esc always closes Settings.
On Android, shortcuts from a keyboard require `WWHD_ANDROID_KEYBOARD`; controller combinations always work. Shortcuts are saved in the
`shortcuts` section of **controls.json**, with the game controls. An existing Screenshot key
or controller binding is preserved when loading an older file. macOS shows the assigned keys
in the **Shortcuts** menu.

The **Graphics** menu in the menu bar switches fixes and enhancements while playing (the TV
window title shows what is active and the current frame rate): 60 fps by frame interpolation
(**6**; 40, 90, 120 and 240 fps in the menu and the settings overlay), internal resolution 1x / 1.5x / 2x / 3x / 5x / 6x (**R**
cycles up to 3x; the game renders at 1280x720, 2x renders at 2560x1440), anti-aliasing (Original: the game's own FXAA, Off, FXAA, SMAA or Temporal (experimental); **8** goes round them), sharpening (CAS)
and colour saturation (Vivid), sharper text,
ambient-occlusion mode (**O** cycles), full-size occlusion depth (**M**), full-size torchlight, 16x anisotropic
filtering (**N**), depth of field (the game's blur of distant objects), the aspect ratio, the renderer (Metal or Vulkan), **Take Screenshot** (**F10**,
rebindable in Controls: the TV picture as a PNG at the internal resolution, without the settings
overlay, in `~/Library/Application Support/wwhd/screenshots`; also *Open Screenshots Folder* and an
option to save the GamePad screen too), and a frame capture for debugging (**P** or fn+F12, written to `captures/`;
captures contain game imagery, so keep them to yourself). The Graphics choices are remembered
between launches (macOS preferences; `defaults delete wwhd` resets them).

The settings overlay's **Graphics** tab also provides experimental **Stereoscopic 3D**
(Vulkan-only): Half SBS, Full SBS and top-and-bottom (TAB), with depth, convergence and eye-swap
controls, and on Windows **LeiaSR** for glasses-free 3D monitors (Acer SpatialLabs, Samsung Odyssey 3D; the
monitor's own software must be installed, and the game must be full screen on that monitor). Each eye renders its own geometry and camera-dependent effects; this does not use
depth-map reprojection. The HUD, settings cursor and GamePad touch mapping follow the packed
output. Stereo starts off. **30 FPS is recommended for stereo for now: frame pacing is
inconsistent at higher targets**, and performance and effect correctness have not been verified
throughout the game or across all Vulkan platforms.

**Gameplay FOV** in the same tab adjusts the camera from 75% to 250%, with a 110-degree
vertical cap. It defaults to 100% (the original view). Gameplay and combat use matching camera
and culling projections, including both stereo eyes; cutscenes, dialogue, menus and transitions
retain their authored FOV. First-person view, item aiming and the Telescope are widened by the
same factor, so their zoom is weaker above 100%. The setting is saved between launches.

**HDR output** (Vulkan, Windows and Linux) offers scRGB presentation when the GPU driver offers
it for the game window. On Windows, turn on **Use HDR** for the display the game is on; the game
reads that setting for the window's current monitor and warns (without locking HDR) when it is off. Where the surface has no scRGB (Mesa on Wayland), it
presents HDR10 (BT.2020, PQ) instead; enable HDR for the output in your compositor. When SDL
runs the game through XWayland (sway and other compositors without `wp_fifo_v1`), choosing
HDR starts the game on Wayland from the next launch; SDL prefers XWayland there for frame
pacing, so pacing may change. `SDL_VIDEO_DRIVER` still overrides this, and under gamescope
(Steam Deck), which provides HDR to XWayland itself, the game stays on XWayland.
Paper white, peak brightness, exposure, highlight expansion and settings-menu brightness are
adjustable. This expands the game's SDR output into HDR; it does
not recover already-clipped lighting or provide native pre-tonemap HDR rendering. The in-game
HUD follows paper white, while the settings menu has a separate brightness control. HDR starts
off and must be enabled explicitly. If HDR is unavailable, output falls back to SDR with a
note in the Graphics overlay. Default calibration is 240-nit paper white, 1025-nit peak,
-0.32 EV exposure, 0.32 highlight expansion and 160-nit settings menus. Calibrate for the display
in use. PNG screenshots remain SDR.

The **Gameplay** menu has optional changes to how the game plays, all off by default: climb any
wall (with a stamina wheel; B or A lets go), a direct right-stick camera (no easing, adjustable
speed), a mouse camera (click the picture to capture the pointer, Esc releases it; the item menu and the other
menus on the GamePad's touch screen free it for the mouse), what the mouse
wheel does (first person, the camera's zoom or its bindings), quick doors and fast scene changes.
It also has cheats: all items, the full-power Master Sword and Mirror Shield, 20 hearts / double
magic / 5000 rupees, and infinite health, magic or ammo. Story cheats (all songs, Triforce shards,
dungeon map/compass/boss key, a small key) can change or break story events, so use a spare save
file. Cheats edit the live save data; save in game to keep them.

The **Save States** menu (and the Saves tab of the settings overlay) saves to one of 5 slots and
loads it back (**Shift+F1–F5** save, **F2–F5** load; F6 loads slot 1);
each slot shows its time and area. Slots are kept in `~/Library/Application Support/wwhd/states/`
and survive restarts. By default a slot holds a **portable state** (`slotN.wwstate`, a few KB):
your progress and Link's place, no game data, safe to attach to bug reports (with story mods, their
progress goes into `slotN.wwstate.records` beside it). Loading one works
once a Quest Log is being played (it waits until then): the progress is put into the game and Link
enters the saved stage at the saved spot (on the boat if he was on it). It is not an exact snapshot:
enemies, cutscenes and other actors start fresh. A portable state can only be saved while you
control Link (not during cutscenes, dialogue or stage changes). A state from another Quest Log is
loaded into the one being played, with a notice.
**Full save states** (Save States menu or Saves tab, off by default, for debugging;
`WWHD_FULL_SAVE_STATES=1`) save the whole running game instead (`slotN.bin`, about 270 MB) and
restore it exactly; they contain game code and data, **never share them**. A full state made by an
incompatible build is refused. Loading a slot loads whichever kind it holds.

**Crash Recovery** (Save States menu, off by default, or `WWHD_CRASH_RECOVERY=1`): every 2 minutes the
game is saved into one of three automatic states (`states/auto/`, about 260 MB each; the save
freezes the game for about 0.1 s), and the controller input since the latest one is recorded. After a
crash, the crash log names them, and `WWHD_REPLAY=<n> ./build/cmake/wwhd` loads automatic state n and
plays the recorded input back to reproduce the crash. Automatic states can also be loaded from the menu.

Game controllers (Xbox, PlayStation, Switch Pro, MFi) work too; by default buttons map by
position (the bottom face button is the Wii U's B), and they can be remapped in the Controls window.
On macOS the app also reads generic HID gamepads through IOKit (for example a Steam Controller as
Steam Input's virtual pad), which GameController.framework does not surface.
**Face buttons** in the settings overlay (F1 → Controls) or the Input menu switches that preset:
*by position (Nintendo)* is the default; *by label (Xbox)* makes the button named A drive the Wii
U's A instead — on an Xbox pad that means A accepts/acts and B goes back (issue #78), and the X/Y
items follow the printed labels too. *Automatic* reads the labels printed on the pad that was
plugged in first and follows them, so an Xbox pad plays by label and a Nintendo pad by position
without touching the setting. The choice rewrites the four face bindings only; keyboard keys
and the other inputs stay as they are, and a hand-edited face binding shows as *custom* (which also
leaves Automatic).
In *by label* (including when *Automatic* resolves to it), in-game dialog icons and HUD face-button
backgrounds use Xbox-style colours (green A, red B, blue X, yellow Y); changing the setting updates
cached prompts without a restart. The HUD button cluster also follows the Xbox positions: A bottom,
B right, X left, Y top. In-game shoulder prompts use R1/R2 for R/ZR and L1/L2 for L/ZL in this mode.
*By position* keeps the game's positions. **Face button colours** picks the Xbox look's colours: *Xbox*
(green A, red B, blue X, yellow Y), *GameCube* (the same Xbox letters and layout in the GameCube colours: green A,
red B, grey X and Y) or *Off* (white buttons); the PlayStation shapes keep their own colours. **Button prompts:
Nintendo** takes the same colours with A on the right and B at the bottom, as on pads like the Retroid Pocket 5.
With Xbox, Nintendo or PlayStation prompts, action words take their
button's colour (**Coloured face button text** off keeps the game's), and a *custom* set of face
bindings shows each action's own button, with the HUD cluster drawing each button where it sits on the
pad (sword on Xbox X: the sword is on the left). See [in-game glyphs](docs/button-glyphs.md).
The **Input** menu switches whether keyboard and controllers act as the Wii U GamePad (default)
or as a Wii U Pro Controller (`WWHD_PRO_CONTROLLER=1` starts in that mode); with the Pro
Controller, the GamePad window keeps its screen and touch input.
When the game asks for text (e.g. your name), the text window described above opens.

**GameCube layout** (Controls, or macOS Input menu) changes the whole controller layout. Select a
controller under **Bindings for** to keep its layout separate; **Restore previous controller bindings**
keeps the old buttons available, even after restarting. With **Automatic** selected for shared bindings,
the first connected GameCube pad gets its own preset only if it has no saved custom profile and the
shared non-face bindings are unchanged. Existing custom profiles win. This does not change keyboard bindings.

| GameCube input | HD action |
| --- | --- |
| A / B | A action/confirm / B sword/back |
| X / Y / Z | X / Y / R item slots (hold for the optional item ring) |
| L / R, including full click | ZL target / ZR shield, crouch, rope and boat actions |
| Control stick / C-stick | Move / camera, aim and baton directions |
| Start (tap, then release) | Plus: items, collection and maps; use the GamePad window for touch pages |
| D-pad up / down / left / right | HD up (baton) / down / left (ship cannon) / right (salvage) |
| Hold Start + D-pad up | Right stick click: first-person view (Picto Box uses its assigned item button) |
| Hold Start + D-pad down / left / right | Minus (Off-TV Play) / L (GamePad page) / Home (Settings by default) |
| Left stick click; screenshot; Jump / Moon jump | Unbound on the pad; existing keyboard shortcuts remain |

L and R activate at **25% travel**, or at their digital click. Light L already locks on: HD has no
separate analog camera-centering stage. Clicking further adds no second action. The C-stick is passed
through like a modern right stick; the preset keeps your camera inversion settings. For the original
camera feel, choose horizontal inversion in the game's camera options. Start is deferred until release
so a chord does not also open the menu. HD's D-pad and menu navigation are retained; the original
GameCube D-pad map shortcuts are reached through Start's menu instead.

Based on the original GameCube manual, pp. 8–12, listed on
[Nintendo's manual index](https://en-americas-support.nintendo.com/app/answers/detail/a_id/16961/~/nintendo-gamecube-and-game-boy-advance-manuals).
**No real adapters have been tested yet.** Nintendo WUP-028 / compatible Wii U mode, recognized PC-mode
adapters and Switch Online GameCube mappings are based on SDL's driver/database; an 8BitDo receiver's
Xbox/Switch mode cannot identify the attached controller automatically. Choose GameCube manually if
needed. See [adapter coverage, full action table and design notes](docs/gamecube-controller.md).

Rumble works too: what the game asks its controller's motor to do is passed to the connected
controllers that have one, which includes the Pro Controller's. A host controller has a single
motor, so a GamePad rumble pattern plays as on/off (or half strength where it alternates), and the
motors stay still while the settings overlay is open, while no game window has focus and once the
app quits. **Controls > Controller > Rumble** in the settings overlay (F1) turns it off and is
remembered (`WWHD_RUMBLE=0` starts with it off). On macOS the motors are driven through
GameController haptics, so any pad the framework reports haptics for rumbles (the Steam Controller
on macOS 27 and newer, a DualSense, and others).

**Gyro aiming** (settings overlay → **Controls** → **Controller** → **Gyro…**, off by default): in first person the
game turns the camera when the GamePad moves. The port turns its virtual GamePad with a host
controller's gyro (SDL3; on the macOS app through GameController.framework), a Cemuhook (DSU) server
or the mouse (Steam Input "gyro to mouse": while the game aims, the pointer is captured and the mouse
turns the GamePad); it works in GamePad and Pro Controller mode. The axis mode (player space, yaw or
roll), sensitivity and invert per axis, a recalibrate button or key, and the Cemuhook server, port and
slot are saved; `WWHD_GYRO=off|controller|cemuhook|mouse` overrides the source at start. Details,
troubleshooting and what to test: `docs/gyro.md`.

The **Display** menu: full screen for the TV window (**⌘F**, **⌃⌘F** or the green button; the
pointer hides after 2 s without movement), picture scaling (smooth, sharp, or integer scale) and
where the GamePad screen goes: a separate window (which can be put on another display, also in
full screen there), a picture-in-picture overlay in a corner of the TV picture (size, corner and
opacity selectable; click it to touch), an automatic overlay that appears for a few seconds when
the GamePad picture changes a lot (a page or menu switches; **⌘G** keeps it up), off, or *GamePad
only* (the GamePad picture alone in the TV window, click it to touch; Minus in the game switches to
Off-TV Play).
**⌘G** shows/hides the GamePad screen in any mode. Window positions, full screen, these choices
and the renderer are remembered in `~/Library/Application Support/wwhd/display.plist`
(delete it to reset).

Closing the TV window (its close button or **⌘W**) quits the game, as on Linux and Windows; closing
the GamePad window only hides it (**⌘G** brings it back). While a save file is being played, closing
the TV window or **⌘Q** first asks *Quit Wind Waker HD?*: **Quit**, **Cancel** (keep playing), or
**Save State and Quit**, which writes save state slot 1 (Save States menu) and then quits. On the
title screen and the file select, before a file is loaded, it quits without asking.
`WWHD_QUIT_PROMPT=0` turns the question off; scripted and hidden test runs never ask.

### Steam Deck

In Gaming Mode the Steam button belongs to Steam and there is no keyboard, so keyboard shortcuts
(and a menu key set to a keyboard key) can't reach the game (issue #112):

- **Settings overlay:** hold the **View** button (two squares, left of the screen) for half a second.
  Save states are in its first tab (Saves). The Steam button opens Steam's menu only: the game ignores it in
  Gaming Mode (Controls → Controller → **Home / Guide button**, Automatic by default).
- **Save-state shortcuts:** in Steam, open the game's controller settings and map the back buttons
  (L4/R4/L5/R5) to keyboard keys: **Shift+F1** saves slot 1, **F6** loads slot 1, **F2–F5** load slots 2–5,
  **Shift+F2–F5** save them. Steam sends those keys to the game.

## Mods

Mods are managed in the game: **Settings (F1) → Mods**.
- **Built-in:** options that come with the port, all off by default, for example the direct right-stick camera,
  the mouse camera, run/swim and sailing speed, quick doors, climbing any wall, and fast forward for cutscenes
  and dialogue.
- **Community:** mods from the [mod catalogue](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDMods), installed from
  the menu, plus imported packages and Cemu graphics packs. Experimental mods are hidden unless you turn on
  **Show experimental mods**, and your saves are backed up before one is switched on.

**Writing mods (Mod SDK v2):**
- Code mods are written in C (or C++) and compiled for the game's own CPU (32-bit PowerPC). One package works on
  macOS, Windows and Linux.
- When a player installs one, the port translates it and compiles it with the compiler it already has. The game
  code itself is not translated again.
- Mods hook or replace game functions at runtime, use the game's own data and objects, can draw on screen (HUD
  API) and use host services. Content mods (file replacements) and settings presets need no code.
- New Windows and macOS installs have code-mod support built in by setup. Elsewhere it is off until a code mod is
  switched on; the first time, the game is rebuilt once (a few
  minutes).
- Mods contain no game code or game files; anything they need from the game is read from your own copy, on your
  machine.

How to write and submit a mod, the package format and the review rules:
[ZeldaWWHDMods: creating a mod](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDMods/blob/main/docs/creating-a-mod.md).
The SDK reference is [docs/mod-sdk-v2.md](docs/mod-sdk-v2.md), the mod manager is described in
[docs/mod-manager.md](docs/mod-manager.md).

## Notes

- Shaders are translated on first use and cached in `~/Library/Caches/wwhd/shaders.bin`; later
  runs replay that cache at startup.
- [docs/performance.md](docs/performance.md) covers how to profile the port, measured fixes and
  open performance leads.
- Useful environment variables: `WWHD_NO_AUDIO=1`, `WWHD_NO_GAMEPAD=1` (no second window), `WWHD_NO_CONTROLLERS=1` (SDL builds: ignore host game controllers), `WWHD_LANGUAGE=<code>` (console language: 1 English, 2 French, 5 Spanish, … — the USA/Asia disc carries English, French and Spanish; a language the game doesn't contain starts in English; with `WWHD_LANGUAGE_REGION=eu` or `jp` from a language source, docs/language-packs.md), `WWHD_RTL=0` / `1` (right-to-left text for Arabic and Hebrew packs off / forced on, docs/rtl-text.md),
  `WWHD_DRC_MODE=window|pip|auto|off|gamepad`, `WWHD_FULLSCREEN=0|1` (the TV window starts windowed / in
  full screen this time instead of as it was left; that session's full screen is not remembered), `WWHD_ASPECT=16:9|window|16:10|21:9|32:9|<w:h>`,
  `WWHD_HUD_ASPECT=match|16:9|21:9|32:9` (Graphics › Constrain HUD to aspect ratio at start: the shape
  the HUD is laid out in when narrower than the picture, `match` being the picture's own; overrides the saved choice),
  `WWHD_AUDIO_VOLUME=0..1` (the master volume the session starts at, whatever the Audio slider saved), `WWHD_AUDIO_OUTPUT=auto|tv|gamepad` (the host plays the TV's sound, plus the GamePad's in Off-TV Play: auto; or only one of them), `WWHD_SHADER_CACHE=<file>|0`, `WWHD_AO_MODE=0..2`, `WWHD_AO_HIRES=0|1`, `WWHD_FULL_LIGHT=0|1`, `WWHD_SHARP_TEXT=0|1`, `WWHD_SHADOW_EDGES=0|1`, `WWHD_SHADOW_RIMS=0|1`, `WWHD_ANISO=0|1`, `WWHD_RES_SCALE=1|1.5|2|3|5|6`,
  `WWHD_FXAA=0|1`, `WWHD_SMAA=0|1` (SMAA anti-aliasing), `WWHD_AA_OFF=1` (Anti-aliasing Off: no smoothing at all, the game's own FXAA neither), `WWHD_TAA=0|1` (temporal anti-aliasing, experimental; `WWHD_TAA_LOG=1` logs its GPU time on Vulkan), `WWHD_SHARPEN=0..1` (sharpening, 0 off), `WWHD_VIBRANCE=0..2` (colour saturation, 1 original, 1.3 Vivid), `WWHD_QUIT_PROMPT=0` (macOS: quit without asking, also during a game), `WWHD_INTERP=1`, `WWHD_INTERP_FPS=40|60|90|120|240` (frame interpolation at that rate),
  `WWHD_INTERP_PACED=0|1` (start values for the Graphics menu; they
  override the remembered choices); `WWHD_DISPLAY_HZ=n` replaces the detected display refresh rate
  that 120/240 fps are capped to (0: no cap); `WWHD_DISPLAY_VRR=0|1` says whether the display has variable refresh
  (90 fps is drawn on one of 90 Hz or more, else only on a 90 / 180 Hz display; overrides the detection and the
  saved choice); `WWHD_INTERP_UNEVEN_90=1` draws 90 fps on any display of 90 Hz or more, unevenly (testing); `WWHD_UNCAPPED=1` starts with the debug switch
  "Uncapped" on (no frame limit, no vsync; the game runs faster than real time);
  `WWHD_SHADOW_SCALE=n` gives the shadow maps their own resolution factor (by default they scale with
  the internal resolution; since v0.2.9 both look practically the same, issue #67). `=1` keeps the
  console's 1024x1024 and uses much less GPU memory at 2x/3x, useful on weaker hardware; `WWHD_STATE_DIR=<dir>`
  stores save states elsewhere; `WWHD_FULL_SAVE_STATES=0|1` full or portable save states for this
  start; `WWHD_PORTABLE_LOAD=<file.wwstate>` loads that portable state (e.g. from a bug report) as
  soon as a Quest Log is being played; `WWHD_RUMBLE=0|1` (all hosts) start value for Controls > Controller > Rumble (overrides the remembered
  choice); `WWHD_LOG_RUMBLE=1` logs the game's motor requests and what the motors do.
  `WWHD_STRICT_MUL=0` turns off the GPU's 0×anything=0 multiply rule in shaders (on by default, as in
  Cemu; off only for performance comparisons, it brings back e.g. the black letter in the Rito mail sorting game).
- Crashes and game halts write `captures/crash-<time>.log` (crash address, registers, the guest call
  chain, a host backtrace and the last log lines; useful for bug reports, it contains only addresses,
  function names, the file names of the program's modules and log text). A crash address outside the
  game code names its module and offset (`in amdvlk64.dll+0x1A2A01`): a graphics driver, or an
  overlay's Vulkan layer; the log lists the Vulkan layers at start (`[vulkan] layers:`).
- Debugging aids (frame/draw dumps, traces, scheduler statistics) are documented next to their
  code: grep for `WWHD_` in `runtime/src`.

## Optional: keep your save in a cloud folder

**Settings → Saves → Save folder → Choose save folder...** (Windows, macOS, Linux) puts your save in a
folder you choose, for example in OneDrive, Dropbox, iCloud Drive or Google Drive, so the cloud app
keeps it the same on all your computers. Choose the same folder on each computer.

- The change takes effect at the next start: your save is copied there then (never moved). If that
  folder already has a save, the game shows both dates and asks which one to keep; the other one is
  kept in `save-backups`.
- Your save (`user/cking.sav`, the pictographs and the story progress inside it) goes there.
  Portable save states can go there too with **Save states sync**: **No sync** (default), **Manual
  save slots only** (slots 1-5) or **Manual and autosaved states** (also Last session and Auto save
  1-3). They live under `states/` in the chosen folder; full debug states (`slotN.bin`), crash
  recovery, screenshots and settings stay on the computer, and each install keeps its own
  `save-folder.json` choice, so **Back to default** returns to the usual folder. When sync is turned
  on for a chosen folder that has no save states yet, the local synced states are copied there (the
  local files stay); a folder that already has save states is left alone. Changing to another chosen
  folder copies the states from the previous chosen folder's `states/`. Turning sync off (or going
  back to default) copies the synced states back to the local folder when they are newer, backing up
  the replaced local files into `state-backups` first.
- With **Save states sync** on, a cloud conflict copy (`slot1-PC.wwstate`, `slot1 (conflicted
  copy).wwstate`, `slot1 2.wwstate`) is asked about per slot at the next start, like `cking*.sav`;
  the other copies and the slot's mod-progress file (`*.wwstate.records`) are kept in the local
  `state-backups` folder first. Nothing is removed without that backup or without an answer.
- If the cloud app kept both sides of a conflict (`cking-PCNAME.sav`, `cking (conflicted copy).sav`,
  `cking 2.sav`), the next start backs up the folder and asks which save to play with.
- While the game runs, a small `wwhd-playing.lock` in the folder names the computer. Another computer
  starting with the same folder warns first. Close the game on one computer before playing on another.
  The same lock covers the synced save states.
- If the save can't be read (a cloud file that isn't on this computer yet), the folder is missing
  (the cloud app signed out, a drive unplugged) or a save that was there is gone, the game asks
  first (try again, or quit) instead of starting a new, empty save there.
- The game writes the save (and synced save states) to a temporary file next to it and renames it into
  place, so the cloud app never uploads half a save. If the cloud app holds the file and the rename
  keeps failing, the new save stays next to it (`cking.sav.wwhd-part`) and the next start offers it. A
  write that fails (a full disk) never replaces the save. Nothing is replaced or removed without a
  backup first, and without your answer nothing is removed at all.
- A folder inside the current save folder (or the other way round) can't be chosen. Choosing a
  folder that already holds other files (such as the OneDrive folder itself) puts the save in a
  `Wind Waker HD` folder inside it.
- `--save DIR` on the command line still wins over the choice, unless it is the install's own `save`
  folder, which the launchers and shortcuts always pass.

## Optional: bring your GameCube save to HD

`tools/savegame/gc2hd.py` converts a GameCube Wind Waker save (`.gci`, USA GZLE01, Japanese GZLJ01 or European GZLP01,
e.g. from a memory-card dump or Dolphin) into a Wind Waker HD save (`cking.sav`), all three files
with their progress, items, songs, charts and story state. It works for this port and for Cemu.

```sh
python3 tools/savegame/gc2hd.py "My Save.gci" -o converted     # writes converted/cking.sav
python3 tools/savegame/hd_save_info.py converted/cking.sav      # shows what is in it
```

Back up your old `cking.sav`, then put the new one in `save/user/` (Cemu:
`mlc01/usr/save/00050000/10143500/user/80000001/` for the USA game). The Tingle Tuner becomes the
Tingle Bottle (HD's item in the same slot); Picto Box photos are carried over, HD-only statistics
are not; Japanese player names become "Link". HD moved a few rewards: if your save already did one
of those places, the tool (and setup) asks whether you get HD's reward now or collect it again, and
`wwsave.py repair-gc` fixes saves converted by earlier versions. Details and options: [tools/savegame/README.md](tools/savegame/README.md).
Tested with 167 GameCube saves across the whole story (100% and Any% routes).

## Preparing shaders (automatic)

After building the game, setup offers **Preparing shaders**. It uses your own game files and a
small state template supplied with the release to compile covered shaders and pipelines for your
computer before you play. Preparation usually takes tens of seconds on a recent Mac; the time varies
with your computer and graphics driver. The generated caches stay on your computer.

On a Mac, where **Graphics → Renderer** lets you choose Metal or Vulkan, setup prepares shaders for
both, one after the other on the same progress bar, so the game starts prepared with either renderer.
If Vulkan cannot start on your Mac, Metal is still prepared and Vulkan is skipped with a short
message. Windows, Linux and Android prepare Vulkan.

On a Mac with **Xcode 26 or newer** installed, the last step compiles every shader ahead of time for Metal
(with Xcode's Metal compiler, downloading its Metal toolchain once if needed; about 85 MB on disk), so the
game compiles none while you play and uses less memory (about 130 MB less on an M1). Without it, setup
skips this step with a short message and the game compiles its shaders during play, as before; running
setup again after installing Xcode (repair/update) adds it. A `shaders.metallib` built into an Apple TV or
iPhone app contains shaders made from your game, so such a build is for your own devices and must not be
distributed.

You can uncheck **Prepare shaders now**, or use `--skip-shader-prebuild` with terminal setup.
On Android, Back skips the preparation screen. If preparation fails or the build has no template,
setup skips it with a short message and the game compiles shaders as needed during play.
Skipping is remembered for the same game and template, including after game runtime updates.

Use **Settings → Graphics → Rebuild shader cache**, then run setup and choose repair/update to
prepare a fresh cache. Launching the game never starts preparation automatically. Uncovered areas can still
stutter the first time you visit them. When a shader is unavailable, the renderer waits for its exact
state and may repeat the last finished picture.

Caches live in the host settings folder's `shader-prebuild` directory, or
`data/user/shader-prebuild` in a portable installation. Keep generated caches and recordings local.

**Help cover more scenes (issue #177):** **Settings → Graphics → Export shader template** saves a
code-free `my-template.bin` (hashes and settings only, no shader code) from the shaders your game has
recorded. Attach it to [issue #177](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/issues/177).
Terminal commands for Windows, macOS, Linux and the AppImage are in the
[shader template guide](tools/shadercache/README.md#contributing-your-shader-template-players-issue-177).

### Vulkan shader head start on Windows and Linux

Local recording and preparation are available for developers and players who want to cover additional
scenes. See the [shader-template maintainer guide](tools/shadercache/README.md) for the Windows and
Linux commands and local template selection.

## Optional: decompilation tools

`tools/decomp/` names WWHD functions by matching them against the
[zeldaret/tww](https://github.com/zeldaret/tww) GameCube decompilation (CC0); the 60 fps features
are built on those names (`tools/recomp/hooks.txt`, `runtime/src/interp*.cpp`, `runtime/src/game_hooks.cpp`).
Findings are in `docs/decomp-notes.md`.

`tools/verify/` is a differential test harness for a functionally verified decompilation: it runs
hand-written C++ next to the recompiled original on generated and recorded inputs and compares
return values, memory effects and call sequences (see `tools/verify/README.md`). The verified
source itself is derived from the game and is **not** part of this repository.

```sh
git clone https://github.com/zeldaret/tww tww     # git-ignored reference checkout
python3 tools/decomp/match.py game/code/cking.rpx tww build/names.tsv
```

The assert, string and actor-profile stages only need the decompilation's sources. The
call-graph stage additionally needs the decompilation built (`tww/build/GZLE01`), which in turn
needs `ninja` and your own GameCube disc image of The Wind Waker (USA) as described in the tww
README. `build/names.tsv` is derived from the game and stays on your machine.

## Optional: decomp build

Instead of the recompiled game code, the port can also run the game's decompiled source. It is
based on the public decompilation project **[ZeldaWWHDDecomp/wwhd](https://github.com/ZeldaWWHDDecomp/wwhd)**
(a verified decompilation of The Wind Waker HD, included as the git submodule `decomp/`):
`-DWWHD_DECOMP=ON`. Functions that aren't decompiled, and the
libraries, are still recompiled from your own copy of the game (USA, version 0), so the decomp build
needs your game files like the normal one. macOS only so far; the normal build stays the default and
recommended way to play.

```sh
git submodule update --init decomp
cmake -S . -B build/decomp -G Ninja -DWWHD_DECOMP=ON -DWWHD_RENDERER=METAL -DGEN_DIR=$PWD/build/gen-decomp
# the first configure stops and prints the recompiler command for the decomp build's function list:
python3 tools/recomp/recomp.py game/code/cking.rpx build/gen-decomp --decomp-hooks build/decomp/decomp/decomp_hooks.txt
cmake -S . -B build/decomp && cmake --build build/decomp --target wwhd -j 4
./build/decomp/wwhd
```

**In setup:** choose **Decomp version** under "Which version of the game to build" in the setup window, or run
setup in a terminal with `--decomp` (`tools/Setup in Terminal.command`, `tools/setup-in-terminal.sh` or
`tools\Setup in a console window.bat`); `--recomp` goes back to the recompiled version. Setup keeps one version at a
time: switching runs setup again with the other choice, and the decomp's downloaded source and compiled parts stay
cached, so switching back is quicker. It builds the decomp build's fast mode (about 40 to 80 minutes on a busy Mac,
less on a quiet one; about 1 GB while it builds; `--decomp-plain`: the plain decomp build, for testing). On macOS it
starts with Vulkan (MoltenVK), like the recompiled version, where its native renderer helps (Metal while the
Phone GamePad is on, or if you chose it in Graphics › Renderer).

What runs decompiled, the current status and how it is compared with the normal build:
[docs/decomp-build.md](docs/decomp-build.md).

## Status

The game is playable from start to finish (players have completed it) on macOS, Windows, Linux
and Android, and bugs are fixed as they are reported (see the [changelog](CHANGELOG.md) and the
[issues](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/issues)). Rendering is compared with
Cemu side by side. It runs at the console's 30 fps or, with frame interpolation, at 60, 120 or
240 fps (up to the display's refresh rate). Known gaps: geometry
shaders and rectangle primitives are not implemented yet (not encountered in the game so far).

## Other platforms

**Nintendo Switch:** [SwitchWakerHD](https://github.com/centollOS/SwitchWakerHD) is a community port built on this
project, by Pulpparty, depende3000, centollOS and contributors. Like this project, it needs your own copy of the game,
and no builds containing game code are shared. It is a separate project, not tested or supported here: please report
Switch issues on its tracker.

## License

The code of this project is licensed under the Mozilla Public License 2.0 (see `LICENSE`).
Vendored third-party code keeps its own license: Cemu (MPL-2.0), metal-cpp (Apache-2.0), {fmt} (MIT), Dear ImGui (MIT) and ImGuizmo (MIT); see Credits. The extractor links zstd (BSD-3-Clause); releases build it from its pinned release source. The game itself is Nintendo's property and is not included.

## Credits

European-game builds and the executable-derived address map are by
[ElFDA](https://github.com/ElFDA), contributed in [PR #77](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/pull/77).
The combined integration adds the runtime address audit and regional regression scenarios.
Thanks also to [GreenNaugahyde](https://github.com/GreenNaugahyde) and the MPL-2.0
[ZeldaWWHDRecompAndroid](https://github.com/GreenNaugahyde/ZeldaWWHDRecompAndroid) fork: its EUR
address mapping informed the desktop prototype, and the rendered mip chains and sun depth peeks
(bloom, haze, the sun's glare), the GPU decoder for compressed textures, custom Adreno driver
support and the run/swim speed boost were adapted from or modelled on its work.

The Android port (`android/`, the Android parts of the runtime, the single-screen view) is by
[rhemfur](https://github.com/rhemfur), who also contributed the paced frame interpolation, the
Vulkan presentation and feedback-image work, and Linux/Windows fixes.

GPU address library, shader decompiler and a few reference structures are vendored from
[Cemu](https://github.com/cemu-project/Cemu) (MPL-2.0, see `runtime/third_party/cemu/LICENSE.txt`);
`tools/wudextract.py`, `runtime/src/espresso_fp.c` and parts of the OS layer are ported from or
follow Cemu as noted in those files (in the Vulkan renderer: the vertex-format table and the
shader parser glue). Also vendored: [metal-cpp](https://developer.apple.com/metal/cpp/)
(Apache-2.0, `runtime/third_party/metal-cpp/LICENSE.txt`), [{fmt}](https://github.com/fmtlib/fmt)
(MIT, `runtime/third_party/fmt/LICENSE`) and [Dear ImGui](https://github.com/ocornut/imgui) v1.92.9b by
Omar Cornut and contributors, for the settings overlay (MIT, `runtime/third_party/imgui/LICENSE.txt`),
[ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) by Cedric Guillemet, for the world editor's move and turn
handles (MIT, `runtime/third_party/imguizmo/LICENSE`), and
[SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego
Gutierrez, the SMAA anti-aliasing (MIT, `runtime/third_party/smaa/LICENSE.txt`), and the FSR 3 upscaler's shaders
from the [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) v1.1.4 by Advanced Micro Devices,
the Vulkan renderer's temporal anti-aliasing (MIT, `runtime/third_party/fsr3/LICENSE.txt`).
The GameCube save converter's list of rewards HD moved and its picture album layout follow
[ww-gc2hd](https://github.com/fedetrim/ww-gc2hd) by Federico Trimboli (MIT, `tools/savegame/LICENSE.ww-gc2hd`).
The Cemu archive (`.wua`) reader in `tools/wudextract/zarchive.cpp` is written from the format of
[ZArchive](https://github.com/Exzap/ZArchive) by Exzap (MIT No Attribution; nothing of it is
vendored); [zstd](https://github.com/facebook/zstd) by Meta Platforms (BSD-3-Clause) decompresses
it: release builds compile its pinned 1.5.7 release (URL + SHA-256 in `cmake/Zstd.cmake`) statically
into `wwhd-extract` and include its license in `third-party-licenses/`; source builds use a system
zstd when there is one.
The Linux AppImage starts with the AppImage project's
[type2-runtime](https://github.com/AppImage/type2-runtime/tree/8f39b89e2ac31e1640b3d3f7e9a5108e6ce805fa)
(commit 8f39b89, MIT), which links libfuse 3.15.0 (LGPL-2.1), squashfuse 0.5.2 (BSD-2-Clause),
zstd 1.5.6 (BSD-3-Clause), zlib 1.3.2 (Zlib), mimalloc 2.1.7 (MIT) and musl 1.2.5 (MIT) statically;
their licenses and where to get the source are in the AppImage's `third-party-licenses/`
(`AppImage-runtime-README.txt`).
