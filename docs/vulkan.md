# Vulkan renderer

The Vulkan renderer (by OpenAI Codex, originally the `vulcan` branch) translates GX2 to Vulkan; on a
Mac it runs on MoltenVK. The shader translator and texture addressing reuse the vendored Cemu
components under MPL-2.0; Cemu's emulator runtime is not needed.

## One app, two renderers (macOS)

The default macOS build (`WWHD_RENDERER=BOTH`) contains the Metal renderer and the Vulkan renderer.
`runtime/src/gfx/renderer.h` is the interface: each renderer fills a table of entry points
(`gfx/metal_backend.mm` for Metal, namespace `gfx`; `gfx/vulkan/backend_table.cpp` for Vulkan,
namespace `gfxvk`), and the GX2 layer, save states, menus and input call `render::*`, which
forward to the renderer chosen once at start-up:

1. `--renderer=metal|vulkan` (or `--renderer metal|vulkan`) on the command line,
2. `WWHD_RENDERER_RUNTIME=metal|vulkan` (tests),
3. the saved choice from **Graphics > Renderer** (`renderer` in
   `~/Library/Application Support/wwhd/display.plist`), which takes effect at the next start; the
   menu offers "Restart Now" (the game relaunches itself with the same arguments),
4. the default: Vulkan (MoltenVK), except while the Phone GamePad is on (Settings > Controls > Phone
   GamePad, `remotePad` in the same file, or `WWHD_REMOTE_PAD`): then Metal, because the phone's picture is
   encoded only on the Metal path (`gfx/remote_video.mm`). This only changes the default; a choice above wins
   (`render::default_api` in `gfx/renderer.cpp`).

If Vulkan cannot start, the game falls back to Metal and shows why (log, a sheet on the TV window,
the window title says "Metal (Vulkan unavailable)"): no Vulkan loader or glslang installed (both are
weak imports, so the app still starts without them), no driver (MoltenVK), no device with Vulkan 1.1 or newer. `WWHD_VK_FORCE_INIT_FAIL=1` forces this path for testing.

The macOS release includes everything Vulkan needs, nothing has to be installed: the setup puts the
Vulkan loader (`libvulkan.1.dylib`, built from Khronos' Vulkan-Loader) and MoltenVK
(`libMoltenVK.dylib` with its `MoltenVK_icd.json`, Khronos' MoltenVK release) next to the game, and
glslang is compiled into it (pins: `tools/release/macos_vulkan.py`). The game loads that loader
(its rpath is its own folder, never Homebrew) and points it at that MoltenVK unless `VK_DRIVER_FILES`
or `VK_ICD_FILENAMES` is set; the log says which (`[vulkan] loader:`, `[vulkan] driver:`).
Source builds use Homebrew's loader, MoltenVK and glslang as below.

Both renderers use the same AppKit host (`gfx/display.mm`, `menu.mm`, `input.mm`,
`controls_ui.mm`, `mods/mouse.mm`): TV and GamePad windows, full screen, GamePad screen modes
(separate window, picture-in-picture, automatic), scaling filters, aspect ratio, the Controls window,
the Gameplay mods including the mouse camera, save states, 40/60/90/120/240 fps frame interpolation. Vulkan presents into
the windows' views through a `CAMetalLayer` and `VK_EXT_metal_surface`; `display_plan()` gives it the
same layout as the Metal composition (picture rectangle, GamePad overlay with frame and opacity,
filter), and `gfx/vulkan/present.cpp` draws it. The TV window title starts with the renderer in use.

Settings → Display has PiP size (5–100 %) and opacity (10–100 %) sliders, nine positions and a
placement diagram (drag freely, click a circle to snap to a position); the outlined game preview
can also be dragged while placement is open. See [GamePad screen modes](gamepad-display.md).

| Feature (macOS app) | Metal | Vulkan |
| --- | --- | --- |
| TV / GamePad windows, full screen, display modes, PiP, automatic PiP | yes | yes |
| Scaling smooth / sharp / integer, FXAA | yes | yes |
| Sharpening (CAS) and colour saturation (`gfx/post_color.h`) | yes | yes |
| Internal resolution, AO modes, full-size AO depth, 16x AF | yes | yes |
| Dynamic resolution (Settings → Graphics: off, down to 75 % or 50 %) | yes | yes |
| Aspect ratio (16:9, 4:3, 16:10, 21:9, 32:9, match window) | yes | yes |
| 40/60/90/120/240 fps interpolation | yes | yes |
| Save states (menu, Shift+F1..F5 / F6, F2..F5) | yes | yes (a state loads with either renderer) |
| Controls window, keyboard, game controllers, mouse camera, mods | yes | yes |
| Climb mod stamina wheel | yes | yes (ported shader; not yet seen in a test run) |
| Frame dumps `WWHD_DUMP_FRAMES`, `WWHD_DUMP_PRESENT` | yes | yes |
| Capture frame (P) | pictures + draw log | pictures only (no draw log) |
| Screenshot key (F10, `runtime/src/screenshot.h`) | yes | yes (read back at the submission's fence, no wait) |
| Shader head start (`--warm-shaders`) | yes | offline GX2 shader replay and compatible local pipeline warming |

Other builds: `-DWWHD_RENDERER=METAL` (Metal only, no Vulkan dependencies) and
`-DWWHD_RENDERER=VULKAN` (Vulkan only with the portable SDL3 host: SDL windows, input and audio;
the default on Windows/Linux). Test runs: `WWHD_HIDDEN_WINDOWS=1` keeps the windows off screen
(frame and present dumps still work), `WWHD_EXIT_AT_FRAME=n` quits in order at frame n,
`WWHD_TEST_RENDERER_SWITCH=frame:metal|vulkan` does what "Restart Now" does, `WWHD_LOG_TITLE=1`
logs the window title.

For Metal and Vulkan save-state comparisons, use `WWHD_TEST_ORIGIN_LOAD=n` to start
scenario inputs after n post-load Link steps, and `WWHD_DUMP_LOAD_FRAMES=n,...` to dump TV,
GamePad and optional presented images at renderer-frame offsets from the completed load
(`load_frame_<n>.png`, `_drc.png`, `_present.png`). Capture logs include the actual completed-load
renderer frame, capture frame, and load/current logic steps. Lists use unsigned decimal offsets
separated by commas; malformed entries stop parsing. A requested load frame can complete a frame
later in another run; fixed-frame inputs and captures can therefore compare different game states.
Renderer offsets alone do not align interpolation phase at 60 fps. For a phase-aligned capture,
`WWHD_TEST_CAPTURE_LOAD_COUNTER=n` selects a full-pass swap at the restored game counter plus n,
on the guest thread before the render queue. It uses the ordinary `captures/<time>/` TV, GamePad
and presented capture files. Keep the selected counter and scenario origin identical between
barrier modes and retain the load/capture logs. Paused menus freeze the game counter; use
`WWHD_TEST_CAPTURE_LOAD_STEP=n` instead to select a full-pass swap n logic steps after load.
With `tools/bench/run_bench.py`, use `--origin-load-steps n` to align both inputs and the
interpolation mode switch to that restored clock; an absolute startup mode switch can change
random-seed evolution when a load completes one step later.

Trace CSVs include optional `cpu_ns` samples for shader and pipeline compiler calls
and the startup worker's lifetime. `-1` means unavailable. CPU time is measured on
the calling thread only and excludes driver/helper threads. The summary separates
CPU samples from elapsed time and reports sample coverage. Startup lifetime includes
recipe loading, waits and cleanup, overlaps individual compilation samples, and is
not an additional CPU cost to sum with them. Its completion records published-ready
and failure counts; cancellation counts remain in the runtime log. Queue completion
does not prove that every pipeline for a later scene is ready.

## Separate cold and warm benchmark caches

For cross-build comparisons, pass `--variant-caches` to `tools/bench/run_bench.py`
with named `--variant` and `--variant-binary` options. Each variant then uses a
separate application-cache directory. For a warm comparison, also pass `--warmup`:
each variant gets a discarded route with its own executable before measured runs
start. A failed warm-up stops the comparison. Use a fresh output/cache directory
when the binaries or route change.

For a cold comparison, use `--cold-caches` with a separate output directory and
omit `--warmup`. Every run and retry receives new application caches. Driver
caches remain uncontrolled; describe that limitation in results. Use the same
load-relative route and presentation settings for both comparisons. Host-load
and exclusivity gates can reject disturbed samples, but do not establish that
the machine was otherwise idle.

## Repeatable picture comparisons

Use a clean baseline build and the changed build with the same local state and
input preset. The preset name selects the input sequence; verify the actual
scene in your state. `tools/bench/run_picture_check.py` captures each build twice,
using fresh save copies, settings and application caches. Inputs and captures
are tied to post-load logic steps; interpolation is disabled (30 FPS). It checks
that the selected full-pass checkpoint and scenario endpoint completed before
accepting a capture. This is a correctness check, with no performance summary.

The comparison scripts require Pillow (`python3 -m pip install Pillow`). For example:

```sh
python3 tools/bench/run_picture_check.py \
  --baseline /absolute/path/to/baseline/wwhd --baseline-revision BASELINE_COMMIT \
  --candidate build/cmake/wwhd --candidate-revision CHANGED_COMMIT \
  --game game --save save --state-dir /absolute/path/to/local/states \
  --scene outset --origin-load-steps 180 --capture-load-step 200 --seconds 2 \
  --out build/bench/picture-check
```

Add `--validation` when Khronos layers are installed and discoverable. Each run
retains its exact command/environment, executable/state hashes, logs and captures.
`pictures.json` compares baseline repeats, candidate repeats and baseline/candidate
pairs for TV, GamePad and composed-window pictures. Missing captures also fail
the check. The default tolerance is zero RGB and alpha differences; nonzero variation
is reported and exits unsuccessfully, rather than assumed harmless. Amplified
RGB difference PNGs are for inspection. The separate `compare_pictures.py` accepts
an explicit channel tolerance for investigations; justify any tolerance using
baseline repeatability before treating it as a pass. This single checkpoint does
not prove other scenes, transitions or pending-frame correctness.

Keep all output under ignored `build/` or another local evidence directory.
Captures and diffs contain game imagery and must not enter commits, releases or
CI artifacts. No runtime frame-time claims should be made from these capture runs.

## Build

Use Clang/clang++ with CMake, Vulkan 1.3 headers, a Vulkan 1.1 or newer loader, glslang and zlib
(and SDL3 and, on Windows/Linux, LZ4 for the SDL host). The GPU and driver must support Vulkan 1.1
or newer. Dependencies must match the target architecture.

The renderer normally uses Vulkan 1.3 dynamic rendering, or `VK_KHR_dynamic_rendering` on Vulkan
1.1 / 1.2. Devices without that feature automatically use classic render passes. This allows older
Vulkan 1.1 / 1.2 drivers, including the AMD Radeon R5 with driver 21.5.2, to start.

Intel GPUs on Windows with a driver older than **101.2121** also use render passes, even when the
driver advertises dynamic rendering. Issue #144 crashes inside Intel's 101.2115 driver during an
MRT pass. The cutoff is conservatively the next legacy-driver release after that failing version;
**101.2121 is not a confirmed fix**. Intel's [101.2121 release discussion](https://community.intel.com/t5/Graphics/Version-31-0-101-2121-Graphics-Driver/td-p/1479202)
establishes that release, but does not document a fix for this crash. This rule applies to Windows
only; Intel Mesa drivers on Linux keep the normal capability-based selection.

On Android the renderer uses render passes by default, even where dynamic rendering is available:
there they cost less render-thread CPU per frame (`kRenderPassesByDefault` in
`gfx/vulkan/rendering_path.h`). Desktop platforms keep dynamic rendering.

For testing, set `WWHD_VK_FORCE_RENDERPASS=1` to force render passes on any supported device, or
`WWHD_VK_FORCE_RENDERPASS=0` to bypass automatic fallback and the Android default and require dynamic rendering. With `=0`,
a device without dynamic rendering cannot start. Unset the variable to restore automatic selection.
The startup log and GPU report name the selected path and its reason. Render-pass mode uses a
separate on-disk pipeline cache with a `-rp` suffix; switching paths does not discard either cache.
With `WWHD_VK_STATS=1`, fallback diagnostics also report framebuffers created per frame.

The executable imports no Vulkan functions (`VK_NO_PROTOTYPES`): `gfx/vulkan/loader.h` loads them
at run time through the loader's `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr` (SDL host:
`SDL_Vulkan_LoadLibrary`; macOS app: the weakly linked loader, Homebrew's or the release's own). On Windows and Linux the
Vulkan loader is not linked at all, so a missing loader or an older one (Vulkan 1.2 drivers on
Windows lack `vkCmdBeginRendering`) no longer stops the program before it starts. Without a usable
GPU, the SDL host shows a message box naming the GPU, its Vulkan and driver versions and what is
missing, and exits.

On macOS:

```sh
brew install cmake vulkan-headers vulkan-loader molten-vk glslang   # sdl3 too for WWHD_RENDERER=VULKAN
cmake -S . -B build/cmake -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++   # BOTH
cmake --build build/cmake --parallel
# Vulkan only, SDL3 host:
cmake -S . -B build/vulkan -DWWHD_RENDERER=VULKAN -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
```

Generate `build/gen` from your own game as described in the main README first.
Set `GEN_DIR` to use another generated-code directory. For Windows, use a Clang
CMake toolchain with the required dependencies; generated guest code requires
Clang's `musttail` support. Cross-compiling runtime files alone does not establish
that the executable links or runs on Windows/Linux.

## Check the renderer

```sh
./build/vulkan/wwhd --renderer-smoke
```

This test does not read game assets. It checks GPU texture uploads, mip/layer
readback, clears, blits, depth/stencil, a generated triangle and presentation.
It also queues ten asynchronous submissions, wraps the four-slot ring, and checks
immutable upload payloads and deferred-buffer retirement by GPU readback, and the
scaled depth/stencil copies below (drawn, texel by texel, and through a real aspect-ratio and
resolution change of a depth target).

Scaled depth copies: a resolution or aspect-ratio change rescales every render target, and a
scaled GX2CopySurface scales its source. Vulkan makes blits of depth/stencil formats optional,
and some drivers (Adreno: `D16_UNORM` and `D32_SFLOAT`, issue #72) have none, so for such a format
the copy is drawn instead (depth through `gl_FragDepth`, stencil one bit per pass, no
`VK_EXT_shader_stencil_export` needed), with the texel a nearest-filter blit would pick. Devices
that can blit keep the blit. The first time a format takes another path, one log line names it.
If a device can neither blit nor draw a format, a whole destination is cleared (depth 1, stencil
and colour 0) and a partial one keeps its contents, instead of aborting the game.
`WWHD_VK_DEPTH_COPY=draw` forces the drawn copy on any device (test aid, e.g. on a desktop GPU);
`WWHD_VK_DEPTH_COPY=none` takes neither the blit nor the draw for depth formats, which shows the
last resort.
To enable Khronos validation, install the Vulkan validation layers and set
`WWHD_VK_VALIDATION=1`. On Homebrew, set `VK_LAYER_PATH` to
`/opt/homebrew/opt/vulkan-validationlayers/share/vulkan/explicit_layer.d`.
Test aids for older drivers: `WWHD_VK_FORCE_API=1.2` (or `1.1`) makes the renderer treat every GPU as
if it reported that Vulkan version, so a Vulkan 1.3 GPU takes the `VK_KHR_dynamic_rendering` path;
`WWHD_VK_HIDE_EXTENSIONS=VK_KHR_dynamic_rendering` (comma-separated names) hides device extensions,
which together with `WWHD_VK_FORCE_API=1.2` automatically selects classic render passes. Add
`WWHD_VK_FORCE_RENDERPASS=0` to verify the error for explicitly requiring unavailable dynamic rendering.
If the loader does not discover MoltenVK, set `VK_DRIVER_FILES` to its installed
`MoltenVK_icd.json` (Homebrew places it below `$(brew --prefix molten-vk)/etc/vulkan/icd.d`).

## Current scope

This backend is under development. It records real Vulkan draw calls and translates
Latte shaders to SPIR-V. Guest GX2Flush, GX2DrawDone and presentation queue work using four fenced
submission slots (see "CPU/GPU overlap" below); readbacks, captures and save states wait for
completion. Each
slot retains its command/descriptor pools and upload arena until its fence completes,
so memory use is higher than the original single-slot implementation.
Geometry shaders, transform feedback, multisampled guest surfaces and some format
conversions are rejected explicitly. Vulkan now provides live Graphics controls, including a
macOS menu; other Metal-specific menus remain unported. SDL mouse capture and camera
input are supported. MoltenVK devices without sampler LOD bias use zero bias,
matching the existing Metal backend; native Vulkan devices retain the bias. Shader warmup/cache behavior differs from Metal.

Vulkan keeps persistent device pipeline caches under the host configuration
directory's `shader-prebuild/live` folder. Each GPU and driver cache UUID has its
own filename. On the first launch after updating, existing default caches from
`shadercache` are copied into this folder without overwriting current caches.
`WWHD_VK_PIPELINE_CACHE=/path/cache.bin` selects
an isolated cache file; `WWHD_VK_PIPELINE_CACHE_DIR=/path/caches` selects a folder
with separate files per device. The explicit file override takes precedence.
`WWHD_VK_PIPELINE_CACHE=0` disables persistence. Setting
`WWHD_SHADER_CACHE=0` also disables persistence unless a Vulkan cache file or directory
is selected. Caches are matched to the device and pipeline-cache UUID;
incompatible, truncated, or checksum-invalid files fall back to an empty cache. New data is saved
atomically after 120 frames without new pipelines. First-time shader translation
and pipeline creation can still cause stalls.

Successful guest pipelines also retain local, pointer-free recipes in
`<pipeline-cache-file>.recipes`, bounded to 16,384 entries / 256 MiB. The file (format version 2)
stores each distinct SPIR-V program once, compressed, and recipes name it; in memory recipes share
that compressed copy (a whole-game file from setup's model step: about 15 MB on disk, 11 MB of
programs in memory). Version 1 files still load and are rewritten as version 2 at the next save.
A background writer saves
an atomic snapshot every two minutes while entries change, and a final checkpoint saves the latest
entries at orderly shutdown or the scripted test endpoint. A crash can lose entries added since the
last completed snapshot; the previous complete file remains usable. On the next start, a
worker reads compatible recipes and compiles them while the title screen runs. Recipes from setup's
model step also name the object archives whose models use them: those wait until the game loads
one of their archives, then a few compiler threads (one on Android) build them before the models
first appear, giving way whenever the game needs a pipeline at once. When more unused pipelines are
ready than the limit allows (1,024; 256 on Android), those of archives no longer loaded go first.
It compiles into the demand compiler's driver cache (below; its own cache only until that one exists). When a
draw needs a pipeline the worker has ready and the exact key, both SPIR-V programs and descriptor layouts match,
the render thread builds its own pipeline, a driver-cache hit (about 0.25 ms on an Adreno 750), and the worker's
copy is destroyed: on Qualcomm's driver, frames drawn with the worker's pipeline objects themselves were about
1.4 times as costly (issue #334, `warm_handover.h`). `WWHD_VK_WARM_HANDOVER=1` hands the worker's pipelines over
again (measurements). `WWHD_VK_PIPELINE_WARMUP=0` disables this recording and replay. Missing or unfinished pipelines use a separate demand compiler with an
owned state snapshot and independent native cache. With Shader compile Off, exact guest draws remain at
the head of the ordered command stream until ready; the renderer can repeat the
last complete scan image while waiting. It never substitutes state or drops that
draw. This still delays new guest frames and input response. **Shader compile** Fast (below) lets
draws skip that wait. Presentation/overlay
pipeline misses currently wait without repeat pumping; this is a remaining
limitation. BC texture decoding still creates its compute pipeline synchronously;
its cost is recorded as `bc_decode_compute_pipeline` when tracing is enabled.
`WWHD_VK_ASYNC_PIPELINES=0` selects diagnostic synchronous graphics creation.
Recipe files contain game-derived shader code and must stay local.

The head start's Metal pipeline recipes (the shaders by the Metal renderer's keys, target formats, blend, write
mask and vertex strides) are guest-level too. With `WWHD_VK_METAL_RECIPES=1` the setup's Vulkan preparation
(`--warm-shaders`) rebuilds each one's draw state from its two shaders' recorded registers (the pixel shader's state
with the vertex stage's programs, fetch shader, resources and primitive type) and makes the Vulkan pipeline through
the same code a draw uses (`draw.cpp derive_guest_pipeline_recipe`), in the head start's order; the recipes join
the local database. With the full template: 38,094 Metal recipes give 1,160 distinct Vulkan pipelines beyond the
template's own Vulkan ones, and in four test scenes the share of pipelines the game asks for that the database
already has rose from 54–84 % to 66–95 % (`[vulkan pipelines] ... new keys N, K of them in the recipe database`,
with `WWHD_VK_STATS` or `WWHD_VK_CPU_ONLY_STATS=1`), the same pipelines the Metal head start lacks in those scenes.
In play these Metal-derived recipes are not part of the start queue (compiling ~1,000 of them there took the 1 % lows
down on a phone): they carry a mark in the database and are compiled ahead by one low-priority thread, back to back
before play and throttled once a play stage is drawing (after each compile it rests four times as long, at least
8 ms: `WWHD_VK_METAL_QUEUE_REST`, `WWHD_VK_METAL_QUEUE_REST_MS`), waiting while the game's own compiles run, and only
while the pool of ready pipelines has room. A recipe the game asks for loses the mark and joins the start queue from
the next start. `WWHD_VK_METAL_QUEUE=start` (with the start queue, as before), `off` (demand only; the driver cache
still has them) and `play` (measurements: no run before play) compare the choices.
`WWHD_VK_WARM_PRUNE=1` (preparation only) starts the driver pipeline cache empty and compiles every recipe of the
database into it, so entries no recipe uses any more are not carried over. `WWHD_VK_DEMAND_PROMOTE=1`: a pipeline
the game needs while the warm-up worker's driver compile of it is running waits for that compile (at most
`WWHD_VK_DEMAND_PROMOTE_MS`, default 1000) instead of compiling it a second time. `WWHD_VK_RECIPE_KEY_DUMP=file`
(debug) lists derived keys, missed keys and the head start's shader identities.

Every demanded draw remains Exact. While a pipeline is pending, owned native
commands can be prepared ahead of it. Ordered emission waits for the exact
pipeline and emits every command. Boundaries such as readback, presentation and
resource retirement drain the retained commands first. This overlap can shorten
some waits; it does not guarantee removal of cold shader stutter.

Cemu informed the worker, cache and startup precompile design; no implementation
code was copied. Cemu shader and pipeline cache files are never inputs to this workflow.

## Shader compile: Off or Fast

Settings → Graphics → **Shader compile** decides what happens when a draw needs a shader or pipeline
that is not ready yet. It works with both renderers and on every platform, is saved with the other
settings and takes effect at once.

- **Off (exact, default):** the draw waits for its shader. Every frame is complete, but the first
  visit to a place can stutter. Vulkan repeats the last finished picture meanwhile. Metal keeps its
  long-standing rule: it waits up to 25 ms per frame (`WWHD_COMPILE_WAIT_MS`) and then leaves a draw
  out for a moment, but always waits for a target's first frame.
- **Fast (not exact):** smoother first visits, but objects, shadows or effects may be missing for a
  moment. The draw waits at most 4 ms per frame (quick results from a warm cache do not count), is
  then left out of that frame and appears once its shader is ready, usually a frame or two later.
  Shadow maps, reflections, post effects, full-screen passes and the first frame after a load can be
  left out.

What Fast still waits for, so nothing wrong lasts and game logic does not change:

- targets the game reads back, including the depth buffer of the game's sun check (its glare);
- targets it copies from now and then (snapshots, photos);
- targets that are new or drawn only now and then (a one-off capture).

Presentation and overlay never wait for game shaders.

The game's sun check reads depth from the picture (a "depth peek"). Its answers now always reach
the game two steps after the request, whatever the timing: with Off and Fast, with or without load,
the game sees the same answers. The sun glare reacts one game step later than on the Wii U, for no
cost (see [performance.md](performance.md)).

In a test on a Mac (MoltenVK; title screen, Windfall, a Hyrule room and the open sea at dusk, each
a first visit with empty game shader caches, two runs each), the frames waited 2.1 to 3.6 s in all
for shaders with Off and 0.4 to 0.5 s with Fast; Fast's longest frame per place was 81 to 422 ms
against 105 to 740 ms with Off. Fast left out about 810 draws in 38 frames, mostly for one to three
frames; the most visible were a fade overlay missing for one frame (a flash on the file screen and
when entering the Hyrule room) and enemies on the sea. With warm caches Fast left no draw out.

`WWHD_BG_SHADERS=0|fast` sets the level for that start (the buttons are then greyed out; `safe`,
a former level, reads as 0). `WWHD_BG_SHADER_WAIT_MS` sets Fast's per-frame wait. The log records
the level at start-up and each change (`[shaders] shader compile off|fast`). **Copy performance
report** has a line with the level, the draws left out, the waits, and why the other draws waited.
`WWHD_TEST_BG_SHADERS=fast@<frame>` (or `0@`) sets it at a TV frame in a scripted test.
`WWHD_BG_SHADERS_DUMP=<n>` (Vulkan) writes the TV image of the first n frames that left a draw out,
and of the two frames after each, to see what was missing.

Fast is close to Cemu's **Async shader compile**: Cemu leaves a draw out while its pipeline
compiles and draws it once ready, at once (no wait), keeping only very small draws without a depth
buffer (full-screen quads) and one game-specific target size exact. Fast waits a short budget first,
which catches most quick compiles, and keeps read-back, copied and one-off targets exact.

## Preparing shaders

Setup's **Preparing shaders** step uses your own game archives and the release's state template to
compile covered shaders and compatible pipelines before play. Allow roughly tens of seconds on a
recent Mac; slower computers and different drivers can take longer. Generated shader and driver
caches stay local.

On macOS, where **Graphics → Renderer** offers Metal and Vulkan (MoltenVK), setup prepares both from
one shared head start: first for Metal, then for Vulkan, on one progress bar. The preparation manifest
records each renderer's result, and the game uses the prepared caches only for a renderer that is ready.
If Vulkan cannot start on the Mac, Metal is still prepared and Vulkan is skipped with a short message.
A setup that finds an earlier preparation for one renderer prepares only the missing one. Windows,
Linux and Android prepare Vulkan only.

Uncheck **Prepare shaders now** in setup, use `--skip-shader-prebuild` in terminal setup, or press Back
on Android's preparation screen to skip. A missing template or a preparation failure does not prevent
playing: shaders compile on demand. Skipping is remembered for the same game and template, including across runtime updates.

Choose **Settings → Graphics → Rebuild shader cache**, then run setup repair/update to prepare again
(on macOS for both renderers; a renderer that failed or was unavailable is retried only then).
Ordinary game launches never start preparation. Setup repair/update checks whether preparation needs
refreshing. Player caches persist in `shader-prebuild/live` across preparation generations. The active generation
lives under the host configuration directory's `shader-prebuild` folder; portable installations use their
user directory. Cache overrides take precedence over this selection.

**Preparing shaders: models** is an optional setup step, off by default on desktops (experimental there)
and recommended on Android (see below): switch it on with "Also prepare model shaders (experimental)" in setup (the setup window, the
question of the text setup, or `--model-sweep`); setup remembers the choice, so Repair (which also
carries out Rebuild shader cache) runs it again. It runs for each prepared renderer (on macOS Metal and
Vulkan at the same time, on one bar): the game starts hidden and muted from its title screen (no save is
needed or touched), loads every object archive and every stage's rooms named in your game files and
draws each of their models once, shows the title's sea and sky at other times of day and in a storm,
shows every actor the rooms place for a few frames (made by the game, drawn, never running its logic,
then removed) and the grass they plant with and without its wind animation, enters every stage at its first
room (the sea at every island) and shows it under its own lighting, fog and sky (the game's own stage change, as
starting a game does), and
finally opens the file select, so the pipelines they need are recorded for this build and this computer
(about 20 minutes on a recent Mac, Metal and Vulkan at the same time; the game runs without a frame limit
meanwhile). Metal builds the recorded pipelines in the
background at start; Vulkan builds an archive's pipelines when the game loads it (a room's when the room loads,
a stage's when it is entered; the latest load first); pipelines of the title's own scene are built at start.
Nothing from the game is shipped: the archive list is read from your own files and only names are stored.
Cancelling keeps everything prepared so far; the next setup continues where it stopped. A model, actor or stage
that makes the game stop is skipped the next time (`shader-prebuild/model-sweep/<renderer>/skip.txt`, names
only; `tools/installer/model_sweep_skip.txt` lists those known already). The actor placements read from the rooms
stay in that folder too (`actors.txt`). Particle effects, Link's own drawing while he moves and sailing are not
part of it yet; they are prepared when first seen in play. `WWHD_SETUP_MODEL_SWEEP=1` (or `0`) overrides the
choice; `WWHD_SETUP_MODEL_SWEEP_VISITS=0` leaves the stage visits out.

On Android the step is the setup screen's "Prepare model shaders (recommended)" switch, ticked until the player
unticks it (`ModelsStep.RECOMMENDED`; the choice is remembered). On a Xiaomi 14 the 25-place test route had about
35 pipeline waits with the step and about 1000 without; the step took about 40 minutes there. It runs after the
graphics are prepared (or at once on a ready game when ticked later), inside the app. The setup service drives the
same sweep (`tools/android/android_models.py` around `model_sweep.py`); each attempt of the game runs in its own
process (`ModelPrepareActivity`, `:modelprep`), which the setup screen starts, so a model that stops the game ends
only that attempt. The player sees only setup's progress screen (the phase or stage, the bar, the time left and
Cancel) in landscape: the game renders the sweep hidden (`WWHD_HIDDEN_WINDOWS`: into its own render targets, as in
play, with nothing presented; `gfx/hidden_presentation.h`). The recorded pipelines do not depend on the screen: a
pipeline key holds the shaders, the formats of the game's render targets and the fixed-function state, never the
swapchain's. Cancel stops the attempt in order and keeps what was prepared (ticking the switch again continues
it); setup's heat and battery pauses and Pause stop it the same way, and it goes on with Continue. Leaving the
screen pauses the step until setup is shown again. `tools/installer/model_sweep_keys.py` compares the key logs
(`WWHD_VK_KEY_LOG`) of a hidden and a presenting run of the same slice (`WWHD_TEST_PRESENT_HIDDEN=1` makes hidden
windows present).

The template covers recorded states rather than every possible scene. Uncovered shaders and pipelines
can still cause a first-use hitch. Pending draws wait for their exact state; the renderer can repeat the
last complete picture during that wait. For local template selection and recording commands, see the
[maintainer guide](../tools/shadercache/README.md).

Vulkan also persists compiled SPIR-V in the host configuration directory's
`shadercache/vulkan-shaders/spirv.bin`. `WWHD_VK_SHADER_CACHE=/directory` selects
an isolated directory; `WWHD_VK_SHADER_CACHE=0` disables disk storage. An explicit
directory overrides `WWHD_SHADER_CACHE=0`. Canonical GLSL and stage deduplication
remains active in memory when disk storage is disabled. Fresh decompiler metadata
is kept for every guest variant; identical final shader programs share compilation.
The file (format `WWVKSC04`) stores each distinct SPIR-V program once (compressed) and, per
translated shader, a hash and the length of the GLSL it was compiled from, not the GLSL text;
shaders with the same final program share one copy, also in memory. Files from older versions
(`WWVKSC03`, `WWVKSC02`) still load and are rewritten in the new format. The 128 MiB limit
counts distinct programs. In memory, shaders likewise keep the SPIR-V (shared with the
cache) and the GLSL hash; the text is released once its compilation has started.
`WWHD_VK_SHADER_SOURCE_VERIFY=1` keeps it, confirms every hash match between translated
shaders byte for byte and lets failed-pipeline captures include the GLSL. Key verification
(`WWHD_VK_SHADER_KEY_VERIFY`) keeps it too.

Shader keys have two levels, like Cemu's base and auxiliary shader hashes but exact
about what the GLSL translation reads (`gfx/vulkan/shaders.cpp`, `gather_linkage` and
`variant_hash`). The linkage key is the program, the fetch shader, the pixel-shader input
table (input count, position import, parameter generation, and per input its semantic,
flat and noperspective bits), the vertex input semantics, and for vertex shaders the
viewport-transform enable, half Z, points and streamout enable; for pixel shaders the
output mask (`CB_SHADER_MASK`), the alpha test and the front-face import. The variant key
adds, for the texture units the program samples, their dimension and integer format, the
semantic ids of the parameters a vertex shader exports, and streamout strides when it writes
streamout; the units and exports are recorded from the program's first translation.
A pixel shader is translated for the draw's vertex shader: an input that none of the vertex
shader's exports feeds is declared as a constant with the GPU's default value for it
(`SPI_PS_INPUT_CNTL` DEFAULT_VAL) instead of an input, so the pixel shader's variant key also has
the mask of those inputs and their default values (`ps_link`). A declared input that no output
writes made the Adreno driver refuse the pipeline (PR #30, the boat ride after the sword and shield).
Render-target formats, samplers, buffer addresses and units the program does not sample
are not in the key. Keys that still translate to an identical shader (GLSL, resource
mapping, uniform offsets, descriptor ranks) share one shader and its pipelines. Pipeline
identity is fixed from that exact translation key before SPIR-V publication and
stays the same on cold and warm cache paths. Distinct translations are no longer
merged solely because their final SPIR-V and mappings happen to match; this can
increase native pipeline creation calls.
`WWHD_VK_SHADER_KEY_VERIFY=1` also computes the previous, wider key on every lookup and,
once per distinct wider key, translates again under the current registers and compares
the result with the shader the narrow key returned; any difference is logged as
`[vulkan shader key] VIOLATION` and counted in the stats (`=N` checks one wider key in N).
Sharing shaders whose translation is identical is the idea of PR #46 by rhemfur, who found that
5,072 translations in Outset (Galaxy S25) had only 686 distinct GLSL texts and that the resulting
pipelines (7,500 in two minutes, about 0.12 MB each) eventually exhausted memory.

Measured on macOS (MoltenVK), 60-second scripted runs from a save state with empty shader caches,
devel against the narrow keys (PR #46 alone in brackets):

| | before | PR #46 | narrow keys |
| --- | --- | --- | --- |
| Outset translations / pipelines | 6,127–6,670 / 3,229–3,525 | 6,670 / 339 | 569 / 204 |
| Windfall translations / pipelines | 4,337–4,981 / 2,323–2,672 | 4,981 / 501 | 829 / 236 |
| Frames over 50 ms, Outset / Windfall | 21–26 / 18 | | 15–16 / 11–13 |

Peak resident memory was 100–115 MB lower. Without a frame limit render-thread CPU time fell by
11–12% and the 99th-percentile frame interval from 39 to 20 ms (Outset) and 26 to 15 ms (Windfall);
with 8–10 ms of artificial render-thread load at paced 60 fps, CPU time fell by 4–7% and slow
frames by about 40%. The verify mode found no violations and the Khronos validation layer reported
nothing.

Pipelines are keyed by the two shader identities, the fetch layout, topology, attachment
formats, vertex strides and the fixed-function state the pipeline bakes in, normalized so
that ignored state (blend words of attachments that do not blend, stencil words with the
stencil test off, depth bias words with the bias off) does not create pipelines. The key is
a fixed-size struct hashed and compared as bytes. Descriptor sets are cached per
submission by a 64-bit hash of layout and descriptors, confirmed by comparing them.

The versioned cache checks the compiler recipe, exact shader source, checksum,
record bounds and SPIR-V structure. Incompatible or corrupt files become misses.
After 120 quiet frames, the render thread copies a bounded immutable snapshot
and schedules one background save. The worker serializes, checksums, and atomically
replaces the file; it does not access Vulkan objects or the live shader cache.
Completion is polled on the render thread. Shaders discovered during a save remain
dirty for a later snapshot, and failed writes remain eligible for retry. Orderly
window close joins any worker and saves the latest records before exiting. Forced
termination can leave the most recent additions unsaved. Files and live canonical
entries are bounded to 128 MiB. New programs compile once when
encountered; this does not precompute every unvisited scene or warm all device
pipelines before gameplay.

An isolated Outset startup through frame480 originally compiled 2,135 variants
in 2.44 seconds. Deduplication compiled 412 distinct programs in 0.59 seconds;
closing at frame500 saved 415 programs in a 9.8 MB cache. A fresh-process reload
hit every variant with zero SPIR-V compilation and about 17.5 ms cache-load time.
This reduces compilation hitches; sustained frame rate has a separate CPU/GPU
budget.

Set `WWHD_VK_STATS=1` to report frame rate, frame-interval percentiles, upload
traffic, shader compilation, and GPU/presentation waits every 120 frames.
The SDL window title displays live presented FPS and the selected 60 FPS mode.
Stats also report descriptor allocation/reuse, SPIR-V compilation and disk hits,
decompiler time, and Vulkan pipeline-creation time. Cache snapshot-copy time is
reported separately from background serialization and disk-write time.
On POSIX hosts, stats also report render-thread CPU milliseconds per frame using
`CLOCK_THREAD_CPUTIME_ID`, sampled once per reporting window. This excludes blocked
waits and OS descheduling, and excludes CPU work on other threads. Discard startup
reports when comparing warmed scenes. Uniform preparation, reuse hits/bytes,
descriptor bind opportunities, actual bind calls, and skipped sets are reported
alongside upload traffic; snapshot counts describe requests, including reuse hits.
Benchmark with validation disabled; the validation layer adds substantial CPU
overhead when gameplay submits thousands of draws each frame.

On macOS, direct Metal resource bindings are the default MoltenVK path. Set
`MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=1` to restore argument buffers if needed
for larger resource limits or another device. A same-scene M3 Max comparison
measured about 30 FPS with argument buffers and 30–40 FPS with direct bindings;
these are historical measurements from before the later CPU fixes. The setting is documented in
[MoltenVK configuration parameters](https://github.com/KhronosGroup/MoltenVK/blob/main/Docs/MoltenVK_Configuration_Parameters.md).

## CPU paths (on by default since 2026-10-07; formerly "opt-in CPU experiments")

The following paths are on by default on every platform (`runtime/src/main.cpp`,
`default_vulkan_cpu_paths`; before 2026-10-07 only in the Android port). Each is active only when its
environment value is exactly `1`; set it to `0` to turn that path off. Together they cut the
render-thread CPU time by 8-14% on an M3 Max and by about a quarter on a Galaxy S25 Ultra; see
`docs/performance.md` ("Desktop CPU/GPU overlap and CPU path defaults") for the per-path
measurements. Timing comparisons should use the same binary, saved scene, graphics settings, warmed
caches and a quiet host, with validation disabled.

For timing with detailed per-draw instrumentation disabled, unset
`WWHD_VK_STATS` and set `WWHD_VK_CPU_ONLY_STATS=1`. This reports render-thread
CPU time, FPS, frame pacing, and cumulative shader/pipeline cache counters every
120 frames. It leaves comparison clocks, detailed preparation counters, and
wait timers disabled. CPU time excludes sleeping and GPU waits.

| Environment option | Scope and correctness constraints |
| --- | --- |
| `WWHD_VK_REUSE_UNIFORM_SNAPSHOTS` | Reuses immutable uniform slices after full fresh byte comparison within the same device/submission generation. Support uniforms are packed and texture/AO patches applied before lookup; allocation alignment and zero padding remain unchanged. |
| `WWHD_VK_UNIFORM_VERIFY` | Debug check. Packs each stage's support uniforms a second time and compares the bytes with those the draw uses; logs mismatches and a count every 2^20 checks. |
| `WWHD_GX2_SUBMITTED_UNIFORMS` | On by default (both renderers). Draws in a called display list read their uniform blocks as they were when the game submitted the call, as the console's GPU does; `0` reads them whenever the render thread gets to the draw (the old behaviour, which made pictures depend on thread timing). See `runtime/src/gx2/submitted_uniforms.h`. |
| `WWHD_GX2_SUBMITTED_STATS` | Debug. Logs, every 1000 display-list calls, how many uniform blocks and bytes their submissions copied. |
| `WWHD_VK_REUSE_FEEDBACK_IMAGES` | Retains compatible feedback-copy images in separate shader-stage/texture-unit slots, bounded to 128 MiB of retained image allocations. Every attachment alias still receives a fresh copy, with barriers preserving prior reads before overwrite. Replaced resources remain fence-retired. |
| `WWHD_VK_SKIP_REDUNDANT_BINDS` | Omits only exact consecutive descriptor bindings, including layout, sets, dynamic offsets, command buffer, and submission generation. It can bind just the changed stage; resource preparation still runs. Pass changes reset the tracked state. |
| `WWHD_VK_DESCRIPTOR_RANKS` | Precomputes descriptor binding ranks and compacts active writes/offsets in binding order. Invalid or duplicate metadata falls back to the original sorting path. |
| `WWHD_VK_PIPELINE_LOOKASIDE` | Adds eight exact pipeline-key entries ahead of the existing map lookup. Full key comparison, device checks, and reset handling remain in place. |
| `WWHD_VK_SHADER_ADDRESS_MEMO` | Texture address words 2/3 no longer invalidate the last Vulkan shader lookup. Other register classification is unchanged; textures and attachment aliases are resolved afresh, and context/save-state loads invalidate shader memoization. |
| `WWHD_VK_FETCH_MEMO` | Reuses the last fetch-program lookup within one frame after fresh header/range validation, preserving the existing once-per-frame program-byte hashing contract and save-state reset. |
| `WWHD_VK_SPECIALIZE_INDICES` | Selects a typed endian/restart reader once per draw and directly fills expanded primitive indices. Native index eligibility and the final immutable index extent scan remain unchanged; wrapped big-endian guest ranges use the original reader. |
| `WWHD_VK_SHADER_STATE_MEMO` | Retains four exact gathered linkage-key entries per shader stage. Every lookup freshly gathers all linkage words and compares every active byte, count, and program hash seed. Misses use the identical hash mixer; save-state and sentinel calls clear the memo. |
| `WWHD_VK_SKIP_VERTEX_BINDS` | Omits only identical host vertex buffer/offset bindings after fresh snapshot preparation. Sixteen binding slots are guarded by command buffer, submission generation, and pass resets. Index bindings remain fresh. Combine with exact vertex snapshot reuse to make unchanged slice identities available. |
| `WWHD_VK_SAMPLER_MEMO` | Reuses immutable sampler handles after exact device, fresh sampler-word, compare/integer, and effective anisotropy matching. Texture preparation still runs before lookup. |
| `WWHD_VK_TEXTURE_STAGING` | `ring`: texture levels are staged through the recording submission's upload arena (only blocks it already has; at most `WWHD_VK_TEXTURE_STAGING_MB`, default 16, per submission) instead of one staging buffer per level. The texture stats line counts levels and MiB per path. |
| `WWHD_VK_TEXTURE_BUDGET` | `1`: images of CPU-written textures (never GPU-written surfaces or attachments) are released, least recently looked up first, while they exceed `WWHD_VK_TEXTURE_BUDGET_MB` (default a quarter of the device memory budget); `WWHD_VK_TEXTURE_IDLE_FRAMES=n` also releases those unused for n frames; textures used in the last `WWHD_VK_TEXTURE_PIN_FRAMES` (3) frames stay. A released texture keeps its surface; its next lookup makes the image again and uploads it from guest memory. |
| `WWHD_ARTISTIC_MIPS` | `1` (Metal and Vulkan): textures whose mip levels are not box downscales of each other (gfx/artistic_mips.h; checked at upload on the first levels of at most 64x64 down to 4x4, mean RMS difference over 15 %) get log2 of the target's internal resolution scale added to their LOD bias and no forced anisotropy. `WWHD_ARTISTIC_MIPS_LOG=1` logs verdict changes (`=2` on Metal: every verdict). |
| `WWHD_VK_SPARSE_HASH_MEMO` | Only used where page write tracking is unavailable (texture changes are detected by `runtime/src/write_watch.h`; the sparse check is its fallback). Compares all freshly read, ordered sparse texture samples before reusing their hash. Full texture checks, invalidation, and uploads remain unchanged. Retains 64 entries by default; `WWHD_VK_SPARSE_HASH_ENTRIES=256` selects a bounded 16 MiB sample store. Oversized sample sets stream through the original mixer. |
| `WWHD_VK_SHADER_KEY_DIRTY` | Avoids shader-generation bumps only for explicitly classified register bits absent from the current Vulkan shader key. Program headers, fetch strides, unknown registers, and context/save-state invalidation remain conservative. |
| `WWHD_VK_VERTEX_HISTORY_REUSE` | Adds a second distinct vertex snapshot key per binding, requiring `WWHD_VK_REUSE_VERTEX_SNAPSHOTS=1`. Every candidate receives a fresh full payload comparison within the same device/submission generation; changed bytes allocate a fresh slice. |

The four additional paths together with the previous ten and vertex snapshot
reuse passed a 2,400-frame Khronos game run with a guarded wide-view save-state
restore, resolution transitions, FXAA, anisotropy, and high-resolution AO.
The run exited normally without validation errors, and its actual presentation
capture was inspected. In this scene the 256-entry sparse memo matched all
roughly 170 checks per frame after warming; secondary vertex reuse avoided about
2.6 MiB of additional copies per frame, and the register classifier avoided about
1,460 generation bumps per frame. These are work counts; performance and default
selection still require controlled comparisons with validation disabled.

The first six paths together passed a 2,400-frame full-game Khronos validation
run, including a guarded save-state load and resolution/FXAA/anisotropy transitions,
with normal exit and no validation errors. The boot-time unused-fragment-output
warning also occurs with these paths disabled. All seven paths also passed the
native build, four CTest checks, actual-device Khronos smoke checks, and a separate
1,800-frame game run with a guarded save-state restore and inspected capture.
The measured scene shows about 4,244 fetch-memo hits and 150 pipeline-lookaside hits
per frame; roughly 4,935 descriptor sets and 0.50 MiB of uniform uploads are avoided
per frame. These are work counts, not timing claims. Preliminary CPU comparisons
were taken under substantial external CPU load and do not establish a final speedup;
all seven paths remain opt-in pending controlled measurements.

The index specialization passed 3,594,240 UBSan differential vector/extent checks,
265 additional edge checks, an independent source review, and the native build.
Private conversion microbenchmarks support the reduced decoding/expansion cost;
they do not establish game FPS gains. Both newer paths together with the previous
seven and exact vertex snapshot reuse passed a 1,800-frame Khronos game run with
a guarded save-state restore, normal exit, no validation errors, and an inspected
actual swapchain capture. The state memo avoids hashing on roughly 70% of its
2,150 lookups per frame in that scene. Controlled timing remains required before
default selection.

All ten paths plus exact vertex snapshot reuse also passed a 2,400-frame Khronos
run with guarded save-state restore, 1→1.5→2→3→1 resolution transitions, FXAA,
anisotropy, and inspected actual swapchain capture. Vertex bind elision skips
roughly 4,124 calls per frame in the saved scene while retaining fresh byte checks.
State memo differential QA passed 100,000 cases with UBSan. ASan could not run:
a process sample showed a runtime initializer deadlock before `main`.

## Guest buffer cache

The guest buffer cache replaces the per-draw copies of guest vertex arrays, index arrays and uniform
blocks into the upload arena with persistent GPU copies keyed by guest address
(`runtime/src/gfx/vulkan/buffer_cache_core.h`, glue in `buffer_cache.cpp`). It is **on by default everywhere**: macOS, desktop Linux (Steam Deck included), Android (issue #56:
0 verify mismatches, ~13 more presented fps in heavy views on an Adreno 830) and Windows (issue #91:
13-19% less render-thread time on an RX 6700 XT, no geometry problems); `WWHD_VK_BUFFER_CACHE=1` turns it on and
`WWHD_VK_BUFFER_CACHE=0` off on any platform.
Verify mode (`WWHD_VK_BUFFER_CACHE_VERIFY=1`) keeps a CPU copy of every upload and compares guest
memory against it, so it never reads the mapped GPU memory (uncached on discrete GPUs: it ran at ~1 fps
on an RX 6700 XT before, issue #91).

**Verify mode:** on drivers whose upload memory is not host-cached (e.g. AMD on Windows) the verify
mode reads it back and becomes unusably slow; it is a diagnostic, not needed for normal play. Earlier
note: it stayed opt-in until it had been checked on
those hosts, where the page-fault handling it relies on costs more and Linux limits the number of
protected regions. Please run a normal play session, or the benchmark scene, once with
`WWHD_VK_BUFFER_CACHE_VERIFY=1 WWHD_VK_CPU_ONLY_STATS=1` and report:
- the `[vulkan buffer cache] verify:` lines (the mismatch count must stay 0; any `VERIFY MISMATCH` line
  is a bug, please include it),
- the `page write faults` count of the `[vulkan textures]` lines and the `protect failures` count of
  the `[vulkan buffer cache]` lines,
- and, if you can, render-thread CPU and FPS with `WWHD_VK_BUFFER_CACHE=1` against `=0`
  (`tools/bench/run_bench.py --variant off:WWHD_VK_BUFFER_CACHE=0 --variant on:WWHD_VK_BUFFER_CACHE=1`).

- **Validity without hashing.** An entry is current while none of its pages has a newer stamp in the
  page write tracker (`runtime/src/write_watch.h`, shared with the texture checks): the upload arms
  (write-protects) the range before reading it, and the first CPU write to such a page faults once and
  stamps it. Kernel writes are bracketed by `HostWrite` (FSReadFile). Explicit guest signals stamp a
  separate hint array that only the buffer cache reads: `DCFlushRange`, `DCFlushRangeNoSync`,
  `DCStoreRange`, `DCStoreRangeNoSync` and `GX2Invalidate` of attribute or uniform buffers (in command
  order). A save-state load drops every entry. Nothing writes guest memory from the GPU (no stream-out;
  render targets stay GPU images). Checking an entry costs one atomic load when nothing was stamped
  anywhere since its last check, otherwise one stamp comparison per page.
- **What is cached.** Vertex-array prefixes, guest uniform blocks (FULL_CBANK shaders), native index
  data (with a CPU shadow and a memoized index extent, so draws never rescan it) and converted index
  data (big-endian, fans, quads, loops, other restart markers: a hit skips the conversion). A request
  with the same start and at most the cached size hits; a longer one uploads the longer range; ranges
  with other starts are separate entries. Packed uniform variables stay in the arena.
- **Dynamic ranges.** A range re-uploaded because of writes three times, each within four frames of the
  previous upload, is no longer armed and takes the arena path; it is tried again after 64 frames,
  doubling up to 2048.
- **Memory.** 32 MiB host-visible blocks, device-local when the device offers it (unified memory,
  resizable BAR or the 256 MiB BAR window, of which at most half is used). `WWHD_VK_BUFFER_CACHE_MB`
  sets the budget (default 256). Replaced regions are retired with the recording submission and freed
  after its fence. Entries unused for 1800 frames are evicted, the least recently used ones when over
  budget.
- **Verify mode.** `WWHD_VK_BUFFER_CACHE_VERIFY=1` (implies the cache) compares every hit with freshly
  read guest bytes (converted indices: a fresh conversion) and logs `VERIFY MISMATCH` with address and
  size; a difference caused by a write racing the check (newer stamp) is counted as "raced" instead.
- `WWHD_VK_BUFFER_CACHE_HINTS=0` ignores the DCFlush/GX2Invalidate hints (write faults only).

With `WWHD_VK_CPU_ONLY_STATS=1` the 120-frame report adds a `[vulkan buffer cache]` line: lookups,
hit rate, uploads, stale entries, dynamic bypasses, resident MiB, hints and protect failures; the
`[vulkan textures]` line shows the page write faults (textures and buffers together).

Measured 2026-10-07 on an Apple M3 Max (Vulkan via MoltenVK), against the then-new desktop defaults
(lazy DrawDone, async present, the 15 CPU paths), 6 interleaved runs per variant, hidden windows,
`tools/bench/run_bench.py` (state load at frame 450, 40 s scripted walk), medians:

| Scene, mode | Render-thread CPU ms/frame off → on | Swaps/s off → on | Uploads MiB/frame off → on |
| --- | --- | --- | --- |
| Outset, 30 fps uncapped | 5.05 → 4.65 | 190.5 → 197.1 | 18.1 → 10.3 |
| Windfall, 30 fps uncapped | 5.32 → 4.41 | 187.5 → 210.2 | 25.7 → 9.2 |
| Outset, 60 fps paced | 5.32 → 4.98 | 59.7 → 59.7 | 18.2 → 10.3 (hold frames too) |
| Windfall, 60 fps paced | 5.48 → 4.75 | 59.7 → 59.7 | 25.9 → 9.3 (hold frames too) |

Page write faults rise from about 2 to 9-15 per frame (about 3.7 µs each on this machine). With an
artificial 10 ms render-thread load (Windfall, paced 60, visible windows) the cache raised swaps/s from
57.8 to 59.2 and drawn in-between frames from 99.2% to 100%, and lowered the p95 swap interval from
20.6 to 19.0 ms. The snapshot-reuse defaults (`WWHD_VK_REUSE_VERTEX_SNAPSHOTS`,
`WWHD_VK_VERTEX_HISTORY_REUSE`, `WWHD_VK_REUSE_UNIFORM_SNAPSHOTS`) are complementary: the cache supersedes
them for the ranges it serves; they still trim the arena copies of dynamic ranges (turning them off with
the cache on costs 0.06-0.2 ms/frame). What remains in the arena (about 8.5 MiB/frame of vertex data)
is ranges the game rewrites every frame; they were invalidated by write faults, not by the hints.
Verify mode found 0 mismatches in 142 million checked hits (330 s per scene, 30 and 60 fps).

## Live graphics controls

In the macOS app the Graphics and Display menus and their keys work as with Metal. The SDL game window
also accepts the following default shortcuts; change them in **Settings → Shortcuts**.
Each action supports a modified key, an alternate key, and a controller combination.
Repeated keydown events are ignored.
The shortcuts are scoped to the game window, respect host-input disabling, and do
not toggle settings while entering text. Menu checkmarks reflect pending settings;
resolution changes latch at the next render-frame boundary. Unsupported effect
controls remain disabled until the renderer reports support.

| Control | Behavior |
| --- | --- |
| `R` | Cycle internal resolution through 1×, 1.5×, 2×, and 3×: 1280×720, 1920×1080, 2560×1440, and 3840×2160. The menu also selects each preset directly. |
| `O` | Cycle AO mode: 0 original Wii U behavior, 1 centre-depth filtering fix, 2 centre fix plus corrected noise tiling. |
| `M` | Toggle full-size AO depth. A private 1.5× replay of the game's depth-downsample pass supplies the AO pass without changing guest surface metadata. |
| `N` | Toggle anisotropic filtering up to 16×, bounded by device support, for eligible mipmapped asset textures. |
| `8` | Anti-aliasing: Original (the game's own FXAA pass), Off, FXAA, SMAA, Temporal (experimental) in turn (#1033, #1056; every choice but Original neutralises the game's pass, `runtime/src/game_fxaa.cpp`). Post-process antialiasing of the TV picture's scene before the HUD; it does not enable multisampled guest surfaces. Temporal is AMD FSR 3 at the picture's own size (`fsr3.cpp`, shaders vendored in `runtime/third_party/fsr3`), offered when the device has the storage formats it needs. |
| `6` | Toggle 60 FPS interpolation mode. Selecting it does not guarantee its target frame rate. |
| Graphics menu: Scaling | Select smooth, sharp, or integer scaling for presentation. |

Startup overrides match Metal: `WWHD_RES_SCALE` selects the initial internal scale
(1–4); `WWHD_AO_MODE` selects AO mode 0–2. If `WWHD_AO_MODE` is absent, presence of
`WWHD_NO_AO_QUIRK` selects mode 0, otherwise mode 2 is the default. The explicit AO
mode takes precedence over the legacy flag, whose value is ignored.
`WWHD_AO_HIRES` defaults to on (off on Android, where the phone GPU is the limit in heavy views, issue #56); `0` disables it, `1` enables it. `WWHD_FULL_LIGHT` (Full-size torchlight: the point-light buffer at the screen's resolution) defaults to on (off on Android, like `WWHD_AO_HIRES`); `0` disables it, `1` enables it. `WWHD_SHARP_TEXT` (Sharper text: the game's glyphs keep crisp edges above 1x, `runtime/src/gfx/sharp_text.h`, both renderers) defaults to on; `0` disables it, `1` enables it (`WWHD_SHARP_TEXT_LOG=1` logs each text draw's sheet and gain once). `WWHD_SHADOW_EDGES` and `WWHD_SHADOW_RIMS` set Shadow blur (the sun shadow mask's softening at outlines, see `gfx/area_sample.h`), original by default. `WWHD_SHADOW_EDGES=1` (hybrid, with `WWHD_SHADOW_RIMS` on by default): keeps the original shadow softening on objects and backgrounds while replacing outer halos behind foreground silhouettes with the depth-aware blur. With `WWHD_SHADOW_RIMS=0` (depth-aware) the softening keeps to each surface both ways, so objects keep their own shadow right up to their outline; `WWHD_SHADOW_EDGES=0` (original) keeps the game's blur. Enabling Depth-aware or Hybrid uses extra GPU time and VRAM (about 83 MB at 3x / 150 MB at 4x for Depth-aware, and about 120 MB at 3x / 205 MB at 4x for Hybrid including Original snapshots and foreground silhouette scratch) and compiles new pipelines the first time it is switched on. `WWHD_ANISO` defaults to off and a
nonzero value enables it. `WWHD_FXAA` defaults to off and its presence enables it,
including a value of `0`, matching Metal's existing behavior.
`WWHD_SHARPEN=0..1` (Graphics › Sharpening (CAS), 0 off by default) and `WWHD_VIBRANCE=0..2` (Graphics › Colour
saturation, 1 the original, 1.3 Vivid) set the colour step of issue #746, described in
[Sharpening and colour saturation](#sharpening-and-colour-saturation) below.
`WWHD_SCALE_FILTER=smooth|sharp|integer` selects the initial presentation filter (sharp is pixel perfect:
each rendered pixel a crisp block of the same size at any scale, only the screen pixels on a block's edge blended);
smooth is the default. Live settings currently apply to this process.

A full-game Khronos validation run passed internal-scale transitions
1× → 1.5× → 2× → 3× → 1× with FXAA, anisotropy, AO mode 2, and full-size AO depth
enabled. Four CTest host regressions and the GPU smoke test passed. The native
macOS Graphics menu was verified through its accessibility item list. Captures of
actual swap output with FXAA on and off differed at 31,446 pixels, verifying that
the toggle reaches presentation. These checks establish the tested controls and
rendering paths, not higher-resolution frame-rate acceptance. Higher-resolution
performance remains unverified; contemporaneous 1× and 2× runs both measured
roughly 30 FPS while other CPU workloads were active.

## Save-state shortcuts

In the macOS app, the Save States menu and keys work as with Metal. In the SDL game window, `F6` loads slot 1 and `F2` through `F5` load slots 2 through 5;
`Shift+F1` through `Shift+F5` save those slots. Repeated keydown events are ignored,
and these keys do not reach the game's button mapping. The Screenshot binding (F10 by default,
Settings → Shortcuts) works in every game window the same way; `WWHD_TEST_SCREENSHOT=<frames>` scripts it. Host-input-disabled scripted
runs do not accept the shortcuts. State files remain in the configured state directory.

The Shortcuts tab also offers picture-in-picture, the performance overlay, mute and volume,
Switch first-person aiming and Show HUD, initially unbound, and Mark a spot (F9, the world editor's test mode only). Bindings are stored with the game controls in `controls.json`; older Screenshot
bindings migrate automatically. Conflicts include game keys and duplicate combinations.
Home is the default controller button shown under **Settings**, and is remappable there.
Esc (or F1) opens Settings. With a captured mouse, the first Esc frees the mouse and a second
one opens Settings. Escape closes Settings when no input is being recorded. While recording,
Escape, L/R, Select and Home are assigned without triggering their normal menu actions.

Right-click to clear a binding in either Controls or Shortcuts. With a binding focused,
Delete, Backspace or the controller button mapped to X clears it. Right-click during mouse
capture assigns the right mouse button. Capture/Share, rear paddles and touchpad clicks are
also assignable and start unbound. Combinations consume only their two buttons while both
are held; single-button shortcuts consume their button while held. Using Select as a hold
button reserves it for combinations.
Android keyboard shortcuts require `WWHD_ANDROID_KEYBOARD`; controller combinations do not.

A load must pass the existing allocation, thread, and guest-stack guards. A state
that loads in the same process may fail during a new process's startup; matching
printed LR/SP values do not establish that deeper guest stack frames match. Loading
later can succeed if the worker threads reach compatible waits. Failed loads do not
bypass these checks or establish a valid benchmark starting point.

## The CPU never reads mapped upload memory, unless it is host-cached

The upload arena (`allocate_upload`) and the buffer cache's blocks are host-visible memory the CPU
writes and the GPU reads. On discrete GPUs that memory is uncached or write-combined (plain
host-visible system memory, or device-local BAR / resizable-BAR memory), and CPU reads from it are
about 100 times slower than cached reads. On Apple silicon (MoltenVK) all memory is cached, so such
reads do not show up there. Issue #44: v0.2.4 turned the vertex snapshot reuse paths on everywhere,
and their comparisons against `slice.mapped` cost an RX 6700 XT 57 ms per frame.

Rule: mapped upload memory is only written. Every reuse check or scan uses a CPU copy in ordinary heap
memory, kept next to the slice and filled before the slice is written from it (so both hold the same
bytes even when the game writes the range meanwhile):

- vertex snapshots and vertex windows (`WWHD_VK_REUSE_VERTEX_SNAPSHOTS`, `WWHD_VK_VERTEX_HISTORY_REUSE`):
  `vertex_snapshot_history.h`;
- uniform snapshots (`WWHD_VK_REUSE_UNIFORM_SNAPSHOTS`): `uniform_snapshot.h`;
- native index extents: the buffer cache entry's shadow, or a CPU copy the arena slice is written from;
- converted indices are built in a CPU vector and scanned there.

`runtime/tools/snapshot_cache_test.cpp` (CTest `snapshot_caches`) poisons every mapped byte right after
it is written and checks that the caches still find exactly the expected reuse hits. The only read of
mapped GPU-input memory left is the buffer cache's opt-in diagnostic `WWHD_VK_BUFFER_CACHE_VERIFY=1`.
Buffers the CPU is meant to read (captures) come from
`create_readback_buffer`, which prefers host-cached memory.

**Unless it is host-cached.** Where the arena's memory type is both `HOST_CACHED` and `HOST_COHERENT`,
CPU reads cost what heap reads cost and the copies are pure overhead (on an M3 Max about 0.2 ms of
render-thread time per frame at Outset, 60 fps). That is every memory type on Apple silicon (MoltenVK),
and the usual case on UMA drivers (many Android GPUs, integrated GPUs that expose cached host memory).
`allocate_upload` records the type of each arena block it creates (`R.uploadCached`, true only while
every block is CACHED and COHERENT) and sets `R.uploadReadsDirect`; then:

- the reuse caches keep no copy: an entry's slice is written from the fresh guest bytes and later
  compared against `slice.mapped`, which holds exactly those bytes (slices are immutable until their
  submission retires). The mode is stored per entry, so a comparison always matches how its entry was
  made;
- the native index scan of the uncached index path scans the arena slice.

CACHED without COHERENT never counts: the arena requires COHERENT and does no flush or invalidate.
Uncached memory (discrete GPUs, Windows/Linux AMD and NVIDIA) keeps the copy path unchanged. The reuse
decisions and hit counts are identical in both modes; `snapshot_caches` runs every sequence in both
(poisoned arena for the copy mode, a readable one for direct reads) and checks equal hits, and that
direct reads against a poisoned arena miss.

`WWHD_VK_UPLOAD_READS` overrides the choice for A/B runs: `auto` (default), `shadow` (always keep CPU
copies, e.g. to measure the discrete-GPU path on a Mac) or `direct` (always read the slices; slow on
uncached memory, a diagnostic only). The log line `[vulkan] upload arena memory: ...` reports the
memory and the mode.

## CPU/GPU overlap: lazy DrawDone and asynchronous presentation (all platforms)

Since 2026-10-07 every platform uses the two paths that were Android defaults before:

- `WWHD_VK_LAZY_DRAW_DONE` (default on, `0` restores the wait): GX2DrawDone queues the work instead
  of waiting for an idle device. The renderer copies all guest data (vertices, indices, uniform
  blocks, textures) into fenced upload slices when it records the work and never writes GPU results
  back to guest memory, so the game only needs its commands executed, which `render_sync` already
  waits for (Cemu's GX2DrawDone waits for its GPU thread in the same way). Save states still wait
  for the idle GPU.
- `WWHD_VK_ASYNC_PRESENT` (default on, `0` restores the drain): the presentation submission goes into
  the submission ring and `swap()` does not wait for the GPU, so the render thread records frame N+1
  while the GPU draws frame N. Both window hosts (SDL and the macOS AppKit host). Captures, frame and
  present dumps read back through a waiting flush. Auto GamePad mode reads menu state without GPU readback.

The Metal renderer keeps its GX2DrawDone wait: it binds large vertex buffers straight from guest
memory. See `docs/performance.md` ("Desktop CPU/GPU overlap defaults") for the measurements.

## Submission pool

The renderer records into a ring of submission slots (command buffer, fence, descriptor pool and
upload memory each). When the render thread comes back round to a slot the GPU has not finished, it
waits for it. `WWHD_VK_SUBMISSION_POOL=N` sets the number of slots at start, 4 to 16 (default 4);
`WWHD_VK_SUBMISSION_POOL8=1` (8 slots) and `=0` (4) are accepted as an older name. The log names the
active size (`[vulkan] submission pool 4 slots`) and so does the performance report header.

The count is the number of slots in rotation. With "Faster rendering (replays unchanged draws)" (decomp
build, `WWHD_CHEAPIB_B1_SKIP=1`) the logic frame's slot stays held for the in-between frames that replay
its commands, and the rotation passes it over. The renderer then creates one slot more for it, and the
default rotates 5 slots instead of 4, since the cheap in-between frames let the render thread run further
ahead of the GPU: 6 slots by default, `WWHD_VK_SUBMISSION_POOL=N` gives N in rotation (N + 1 in all), the
phone and Steam Deck default 8 gives 9, at most 16. The log says so (`faster rendering: one held, the rest
in rotation`). Before, the rotation had one slot fewer than chosen (issue #721; Mac, 240 fps, Outset: 0.31
ms of slot waits per frame with 3 in rotation, 0.07-0.09 with 4, 0.005 with 5). With replays off nothing
changes. With
`WWHD_VK_STATS=1`, `[vulkan submission ring]` reports the waits for a free slot and the submissions
and frames still in flight at each swap.

More slots don't make frames faster: when the CPU is the limit the ring is never full, and when the
GPU is the limit the render thread only queues more work ahead of it, which adds up to a frame of
input latency and about 32 MiB of upload memory per extra slot. See `docs/performance.md`
("Submission pool size") for the measurements.

## Draw batching (all platforms)

Every platform defaults to submitting after 2,048 guest draws, with at most three
mid-frame submissions (measured on macOS and Windows; Linux uses the same defaults). Each submission retains its upload slices, descriptor
pool and deferred resources until its fence completes. The next draw reopens
attachments with `LOAD`, preserving draw order and contents. This uses the
existing asynchronous submission path.

Set `WWHD_VK_DRAW_BATCH=0` to disable mid-frame batching, or set an explicit
positive draw count to tune it. Empty or invalid values disable batching.
`WWHD_VK_DRAW_BATCH_CAP=1|2|3` sets the maximum mid-frame submissions (default three).
See `docs/performance.md` for the local Windows comparison.

## Recording graphics on a second thread (on by default on phones and the Steam Deck)

Settings → Graphics → Advanced → "Record graphics on a second thread" moves the recording and
submission of the Vulkan commands from the render thread to a second thread. The render thread
still decides what to draw (shaders, pipelines, textures, uploads); it copies each command's
arguments into a compact byte stream, and the second thread turns that stream into the actual
Vulkan calls and submits them. The pictures are the same either way.

- It can raise the frame rate on devices whose CPU limits it, such as phones and handhelds.
- On computers where the CPU is not the limit it brings nothing, and the hand-over between the
  two threads can make frame times less even.
- It uses a little more CPU time and battery.

It is on by default on Android and the Steam Deck, whose render thread limits the frame rate, and the
commands are then also prepared in parallel (`WWHD_VK_RECORD_MT`, see below); everywhere else it stays
off by default. (On the Steam Deck it was off for a while because the game crashed at start in Gaming
Mode, issue #178; that crash came from reading display timings through gamescope's layer, which the
game now does safely, see Smooth frame pacing below.)

The choice is saved with the other graphics settings and applies the next time the game starts.
`WWHD_VK_RECORD_WORKER=1` turns it on and any other value turns it off for one start; the
environment variable takes precedence over the saved setting. The log says which path runs
(`[vulkan record worker] enabled` or `disabled`).

Uploads, descriptor pools and other resources of a submission stay alive until its GPU fence
completes, exactly as without the second thread. Screenshots and other readbacks, presentation,
save states and shutdown first wait for the second thread to finish the commands they depend on.
A command whose arguments do not fit the stream is recorded directly by the render thread after
the second thread has caught up, so the order of the commands never changes.

## Phones and the Steam Deck: defaults and Smooth frame pacing

On Android and the Steam Deck the renderer starts with (the normal build and the decomp build alike; cmake
`WWHD_VK_SMOOTH`, on by default, compiles this code in, and OFF leaves it out):

- graphics recorded on a second thread with multi-threaded preparation: `WWHD_VK_RECORD_MT=127`
  (command-pool resets on the second thread, hand-over at pass ends, recycled buffers, the second
  thread presents, descriptor tokens, pipeline futures, no mid-frame draw-batch submissions while it
  records);
- hot vsync waits (`WWHD_VSYNC_HOT_WAIT_US=8000`): the game thread's waits in GX2WaitForVsync of at
  most 8 ms spin instead of sleeping (longer ones sleep). On a phone the passes after such a sleep ran
  40-50 % slower (the cores clock down while both threads wait), and with the faster second-thread
  recording the game waits more often, so without this the slowest frames got slower in places.
  Only with frame interpolation on (40-240 fps): at 30 fps the default is 0, since spinning gave no
  pacing gain there on a Xiaomi 14 (lava 1 % low 20.7 instead of 21.3 fps) and the phone warmed
  faster. The default follows the frame rate setting while the game runs; the log names the value
  in use and why. `WWHD_VSYNC_HOT_WAIT_US=0` turns it off everywhere, any other value applies in
  every mode;
- 8 submission slots (`WWHD_VK_SUBMISSION_POOL=8`): with the second thread recording, a slot the GPU had
  not finished came round once every 64 frames and cost a refresh;
- the late present acknowledgment (`WWHD_VK_LATE_PRESENT_ACK=1`): the render thread waits for the second
  thread's TV submission only right before that frame's present instead of right after it;
- submission pool resets on a reset thread (`WWHD_VK_ASYNC_POOL_RESET=1`; the decomp build's fast mode
  uses it on every device);
- on the Steam Deck also even frame pacing, as on Android (`WWHD_INTERP_EVEN_PACING`);
- Settings → Graphics → Advanced → "Smooth frame pacing" (on by default; applies after a restart):
  display pacing (`WWHD_VK_DISPLAY_PACING=11`). At one frame per refresh (60 fps on a 60 Hz screen),
  CPU-side even pacing still runs. Each frame can use the next available refresh so a long startup
  queue cannot set a lasting delay. On Android with true 60 fps, Smooth frame pacing also uses
  recent TV presentation times to keep the game clock in step with a 60 Hz screen. The console's
  59.94 Hz clock otherwise slips a refresh roughly every 10 seconds on an AYN Thor. Matching its
  display runs the game about 0.1–0.2% faster. Turn off Smooth frame pacing and restart to keep
  the console rate. Without fresh timing feedback or when the game falls back to 30 fps, this
  adjustment is inactive. When a frame spans multiple refreshes (60 fps on a 120 Hz
  screen), each TV frame asks the screen for its refresh
  (`VK_GOOGLE_display_timing`), one frame interval after the previous frame's, at least the present
  call plus the measured present-to-screen time (`WWHD_VK_DISPLAY_PACING_Q`, default 0.5, of frames that
  asked for nothing). The TV swapchain gets one more image (bit 2) so that a frame waiting for its
  refresh does not hold the image the next frame needs. Where the driver has no
  `VK_GOOGLE_display_timing` nothing changes (the log says
  `VK_GOOGLE_display_timing unavailable (display pacing off)`). Bit 8 (bounded latency) keeps the
  present-to-screen time from creeping up; each part has its own variable, and bit 8 sets these defaults:
  - `WWHD_VK_DISPLAY_PACING_GRID=1`: each asked refresh is snapped to the screen's real refresh grid,
    because the driver's refresh duration can be slightly short (8.31 instead of 8.333 ms; the chain
    then drifted and moved a refresh later every couple of seconds).
  - `WWHD_VK_DISPLAY_PACING_CAP=4.2`: a frame that misses its refresh raises the target by half a
    refresh, to at most this many ms above the measured time.
  - `WWHD_VK_DISPLAY_PACING_DECAY=300`: after this many frames without a miss the target goes a
    quarter refresh back down, never below the measured time.
  - `WWHD_VK_DISPLAY_PACING_KEEP` (ms, default 0): a present call up to this late keeps its refresh.

  `WWHD_VK_DISPLAY_PACING=3` is the earlier rule without bit 8: every miss raised the target for good,
  so the latency grew over a session (26–34 ms within one 75 s bench run). Bit 4 (adaptive target,
  lower after 120 frames without a miss, down to one refresh) is off: it made the frames less even.

  On Linux outside Android (the Steam Deck, also in Gaming Mode, where `VK_GOOGLE_display_timing`
  comes from gamescope's WSI layer, not from the driver) the extension is checked before it paces:
  the refresh duration must match the display's refresh rate (gamescope's layer reports 16.667 ms
  until the compositor has sent its own value, and the OLED Deck runs at 90 Hz), and 16 plausible past
  timings must come back within 300 presents. If they do not, or stop coming, the game asks for no
  more present times and keeps the CPU-side even pacing; the log line
  `[vulkan display pacing] source:` says which source paces and why. Past timings are read by asking
  for the count first: gamescope's layer up to 3.16.31 erased as many stored timings as the caller's
  array holds, which corrupts its memory when fewer are stored (fixed in gamescope 3.17.0); this is
  the likely cause of the Gaming Mode start crash on the Steam Deck (issue #178).

Every environment variable still wins over these defaults; on other devices none of them is on. On a
Xiaomi 14 at the cliff in the decomp build (fast mode, against the single-thread renderer): render thread 17.3 → 12.7 ms per frame, 53.5 → 59.8 frames
a second on screen; dropped in-between frames 374–415 → 5–22 per 90 s. With Smooth frame pacing,
frame intervals that are not two refreshes of the 120 Hz screen are 0.7–0.9 % (6–7 % with it off)
and frames reach the screen about 22 ms after the present call (15 ms with it off), steady at the
cliff and in the lava area; turn it off for the lowest latency.

`WWHD_VK_FRAME_BREAKDOWN=1` (with `WWHD_VK_STUTTER_TRACE`) adds per-frame rows to the stutter trace:
the render thread's idle, swap, acquire, present and wait times, each even-pacing present, every game
flip, the game thread's waits and dropped in-between frames, and on Android the on-screen time of each
frame. `[vulkan display timing]` (with `WWHD_VK_STATS`) counts the on-screen intervals in refreshes.

## macOS defaults and tuning

Mac/MoltenVK gameplay and correctness tests are the current priority. The macOS
Vulkan defaults now select command-buffer prefill mode 3, asynchronous batches of
2,048 draws with a cap of three extra submissions per frame, and precise vsync
sleeping. Explicit environment overrides take precedence. Windows/Linux defaults
remain unchanged and further device testing there is deferred. Vertex snapshot
reuse is on by default on every platform since 2026-10-07 (see "CPU paths").

| Option | Behavior and default |
| --- | --- |
| `WWHD_VSYNC_PRECISE` | macOS defaults to enabled: sleep to near the vsync deadline, then spin for the final portion (up to 2 ms). Set `0` to disable. Other platforms keep the previous off default. Precise sleeping increases CPU use. |
| `MVK_CONFIG_PREFILL_METAL_COMMAND_BUFFERS` | macOS defaults to `3`; an explicit MoltenVK override, including `0`, is respected. Normal macOS render batches use an autorelease pool. Other platforms receive no application override. |
| `WWHD_VK_DRAW_BATCH` | Defaults to `2048` when unset, on every platform. Set `0` to disable. Positive decimal values up to 1,048,576 select the batch size; malformed or out-of-range values disable batching. |
| `WWHD_VK_DRAW_BATCH_CAP` | Accepts `1`, `2`, or `3`. When unset, defaults to `3`. An explicitly invalid value falls back to `2`. Has no effect with batching disabled. |
| `WWHD_VK_REUSE_VERTEX_SNAPSHOTS=1` | Reuse a bounded vertex snapshot only after exact guest-byte comparison within the same fenced submission generation. On by default since 2026-10-07 (`0` turns it off); measured as a small net CPU gain and 3.3 MiB/frame fewer uploads on Outset. |

Draw batching keeps the four-slot fence retirement contract. More submissions can
reduce the final GPU tail, but add attachment LOAD/STORE boundaries and descriptor
cache resets, and can wait when the ring wraps. Capture/readback and save states still drain work. Use matching camera views and warm caches for
comparisons, and keep validation runs separate from timing runs.

On Apple M3 Max, warm static-view, camera-sweep, and character movement/swimming
benchmarks achieved 99.78%, 100%, and 99.45% coverage of nominal 59.94 Hz display
ticks. These percentages measure flip intervals divided by elapsed vsync ticks,
not the percentage of frames meeting the ready-time deadline. The static run
covered 1,799 flip intervals over 1,803 ticks; a capture inside its measurement
window can contribute to a long interval. The character run covered 1,799 intervals
over 1,809 ticks, with eight late-ready frames among 1,800 samples.

The camera sweep covered all 1,799 ticks with no late-ready frames among 1,800
samples over 30 seconds. Its 99th-percentile ready time was 13.558 ms and maximum
16.622 ms against the 16.683 ms deadline. It reached far views of roughly 6,500
draws per frame; this is not an exact reproduction of the earlier user view of
roughly 6,600 draws. Character checks are complete.

A separate default-only warm heavy-view run in true 60 FPS mode (a mode since retired) averaged roughly
6,230 draws per frame. Over 30 seconds it covered 1,799 flip intervals across
1,800 nominal display ticks (99.94% coverage, one missed tick). Its 99th-percentile
ready time was 15.488 ms and maximum 18.894 ms; every warmed 120-frame reporting
window measured approximately 59.4–60 FPS. This verifies the selected macOS defaults
for that tested scene, while retaining the occasional missed deadline.

These results apply to the benchmarked scenes and configuration, not every area
or device. First-use shader/pipeline warmup can still hitch. Selected 60 FPS mode
and the live FPS title alone do not establish performance acceptance.

Windows/Linux save states use a separate LZ4 format version; they do not interchange
with Apple's existing compressed save states. Windows uses conservative safe
parking at host wait points; arbitrary guest-entry save parking is not enabled.

## Validation checkpoints

The selected macOS defaults passed a fresh-process Khronos gameplay validation run:
a guarded slot-5 state restore succeeded, the game reached the frame-1,800 checkpoint
and exited normally, and the log contained zero VUID reports, warnings, or errors.
A preceding cold-cache run reached frame 2,280 before its bounded duration timeout;
it was a partial run rather than the completed validation checkpoint. That cold
run compiled 518 canonical programs in 766 ms. Two background cache saves consumed
38.3 ms on the worker, with 2.2 ms of render-thread snapshot copying; the fresh
warm-cache process compiled zero programs. These measurements separate first-use
warmup cost from steady gameplay.

Earlier macOS/MoltenVK checkpoints passed four CTest host regressions and the GPU smoke
test with Khronos validation enabled, including upload-arena fence reuse and
interior mip invalidation, asynchronous slot wrap, and dynamic-UBO binding order
and reuse after pool reset. Actual Outset Island gameplay and scripted keyboard
movement render correctly on an Apple M3 Max through MoltenVK. Earlier warm gameplay builds
ran approximately 29.4–30.0 FPS, with median frame intervals near 33.4 ms and
95th percentiles around 36–37 ms; occasional longer frames remain. Enabling
true 60 FPS mode (since retired) alone did not guarantee sustained 60 FPS. A bounded
20-frame trace measured a median 17.53 ms from vsync wake to the next swap,
missing the 16.68 ms deadline with one vsync wait per frame in that earlier build.
At an earlier optimization checkpoint, descriptor/state deduplication, asynchronous
flush slots, word-based shader and texture hashing, and direct Mac bindings produced
a 60-second true-60 dock run that
measured 39.13 FPS across warmed frames 720–1920 (31.13–55.77 FPS in
120-frame intervals). The comparable argument-buffer run was about 30 FPS.
The subsequent historical checkpoint with dynamic uniforms and the consecutive
binding fast path measured 47.27 FPS (34.75–59.44 FPS per 120-frame interval), with zero
SPIR-V compilation after cache reload. Across the longer warm run it averaged
46.69 FPS. These scene-specific results do not establish smooth or sustained
60 FPS. Vertex position
invariance prevents multipass depth artifacts on Link. All 195 captured vertex
shader variants passed SPIR-V compilation with invariant position outputs.
Earlier validation runs reported unused fragment outputs during depth-only passes;
the final gameplay validation run above reported no warnings.
Broader gameplay and devices remain to be validated. On Linux (Ubuntu 24.04, Clang 18) the
executable builds without warnings and links against placeholder guest code
(`tools/recomp/stubgen.py`), the unit tests pass and `--renderer-smoke` passes on Mesa lavapipe with
the Khronos validation layer reporting nothing (`.github/workflows/linux.yml`); gameplay on Linux
needs your own recompiled game and remains to be tested. On Windows (x86_64, Clang/MinGW: llvm-mingw
or MSYS2 CLANG64) the executable builds and links, the unit
tests pass, and `--renderer-smoke` passes under Wine with lavapipe (`.github/workflows/windows.yml`
builds and runs the tests natively); a run on Windows hardware with a GPU and gameplay remain to be
tested.

For an isolated capture, set `WWHD_CAPTURE_PATH` to the PNG output path and
`WWHD_CAPTURE` to the renderer frame number (default120). Keep these artifacts
private; they contain game imagery.

## Render-thread profiler

`runtime/src/render_prof.h` (both renderers) is **off by default**. Settings → Graphics → Overlay →
**Detailed performance profiling** turns it on (saved with the other settings, on every platform). It
takes effect at once, between two frames; the first detailed report is ready about 120 frames later.
`WWHD_PROFILE=1` forces it on and `WWHD_PROFILE=0` off for that start; the checkbox is then greyed
out. The log records the state at start-up and each change (`[prof] detailed performance profiling
on|off`). When on, every 120 frames it builds a report that `WWHD_PROFILE=1`, `WWHD_VK_STATS` or
`WWHD_VK_CPU_ONLY_STATS=1` log as `[prof]` lines, and that the settings overlay's
**Copy performance report** button (Graphics tab) puts on the clipboard. Its two header lines
(`runtime/src/report_header.h`) say where the report comes from: the version and commit (release
builds: the tag; others `git describe`, e.g. `v0.2.5+3`), the OS and version, the GPU with its driver
version (decoded as vulkaninfo does) and Vulkan version, or the Metal device; then the renderer, host,
frame mode, internal scale, buffer cache on/off, the gyro source when not off, and as `overrides:` the
CPU paths not set to `1` and lazy DrawDone / async present when turned off. With profiling off,
**Copy performance report** leaves out the detailed timing/upload/draw-class sections below and says
in one line that the setting turns them on. `WWHD_VK_STATS` alone does not turn on the profiler.

Periodic interpolation, swap-rate and continued-draw logging is also opt-in. Set
`WWHD_LOG_FLIP_PACING` to restore interpolation and swap-rate lines; set
`WWHD_INTERP_PASS_STATS` to add interpolation pass CPU timing. Set `WWHD_VK_STATS` to enable
continued-draw statistics and the periodic interpolation/swap lines (and additional Vulkan
diagnostics). `WWHD_SCHED_STATS` also restores the swap-rate line and enables scheduler statistics;
setting it to `2` additionally enables timed scheduler statistics. These logging switches check
whether the variable is set, so even a value of `0` enables them. For a detailed shared report, turn
on **Detailed performance profiling**, play a few seconds, then copy the report. The detailed report
contains:

- frame time, swaps/s, logic steps/s, render-thread CPU, time in GX2 ops and idle;
- ms per frame per op and, sampled on one draw in 64, per draw phase (shader lookup, index
  conversion, targets, pipeline, uniforms, textures, descriptors, pass, recording, vertex
  snapshots, draw/submit);
- the `other` op bucket per command (`other ops`), and the draws by kind (`draws by kind`: translated
  draws, the decomp build's native packet instances with and without a draw, and its described J3D
  draws, each with the part of its time the phase marks cover: only translated draws mark phases, so
  the others are the draw phases' `untracked`), and the packet instances by draw site (`packet
  instances by site`: grass, flower, layout, ...). A packet instance is one call of the site (one grass
  tuft); most are drawn in shader-rewrite or multi-draw batches, so their count is not the GPU's draw
  count, and the normal build's draw runs count a whole run as one draw;
- the uniforms phase in parts (stage setup, packing the support uniforms, guest uniform blocks,
  the support-uniform upload), timed on another one draw in 64 so that the phase totals do not
  carry these timers; one timer call's cost is taken off each part;
- render-thread waits for the GPU and the swapchain; game-thread waits for the render thread
  (DrawDone, CopySurface, flips);
- uploads per frame by kind (vertex, index, uniform blocks, packed uniforms, texture staging; logic
  and interpolation hold frames apart) and, on one frame in 16, the unique guest bytes those
  copies read;
- the texture cache: full checks of CPU textures per frame and the guest bytes they hash, how many were
  served from the cache and how many uploaded again, and the texture budget's releases and remakes;
- the GPU timeline: GPU busy time per frame and the idle gaps between command buffers (Metal: each
  command buffer's GPU start/end; Vulkan: the submission timestamps, when GPU timestamps are on);
- draw classes: draws with no register change since the previous draw, draws where only ALU
  constants, uniform-block or vertex-buffer words changed (continued-draw candidates), and the most
  written other registers;
- Vulkan shader translations: new programs vs. new variants, and which state words differ from the
  nearest existing variant of the same program (texture/sampler words of units the shader samples
  vs. units it does not).

`tools/bench/run_bench.py` runs fixed scenes from a save state and summarizes these reports (see
`docs/performance.md`, "How to profile").

## Resource dependencies

Precise barriers are **opt-in on every platform** (`WWHD_VK_NARROW_BARRIERS=1`). On MoltenVK they
measured neutral (7 interleaved pairs); on an OnePlus 8 Pro (Adreno 650, Mesa Turnip) they gave no
speed difference but caused device-lost in 4 of 10 runs (0 of 18 with them off or with Turnip's
sysmem rendering), so Android no longer enables them by default (issue #104). The precise path records each image's last write scope
and accumulated reader stages, including attachments, feedback copies, mip chains, composition
and readbacks. Texture bindings name the shader stage that actually reads them. Barrier elision
preserves the conservative dynamic-rendering pass boundaries. Source access masks contain writes only; a write waits for all pending readers.
Same-layout reads skip dependencies once the producer is visible to that stage/access; new readers
and layout transitions still get dependencies. Layout transitions remain ordered as image writes.
Image ranges remain whole-resource. Buffer compute/readback dependencies use the same derivation;
coherent upload/cache slices are immutable until their submission fence retires, so submission
makes host writes visible without an extra GPU barrier. All resources use one queue family.

`WWHD_VK_NARROW_BARRIERS=0` selects conservative image scopes and `=1` the precise path, on every
Vulkan platform.
Scripted synchronization and frame-equivalence checks cover the default path. Stable conservative scenes
require bit-identical precise frames. For a scene with conservative repeat variation, compare five
captures per path: candidate differences must stay within the conservative pixels, value ranges and
maximum difference counts. New regions or larger differences fail. `WWHD_VK_VALIDATION=1`
now explicitly enables Khronos synchronization validation as well as the usual validation checks.
Fixed per-mip transfer barriers and fence/host lifetime rules remain in place. CI calibrates the
layer with `WWHD_VK_SYNC_NEGATIVE_CONTROL=1` and `--renderer-smoke`: two intentional unordered writes
must report a synchronization hazard. Regular renderer smokes still require zero validation errors.
CI also enables the layer's shader-access heuristic and attachment LoadOp-after-StoreOp checks.

Known baseline issue: conservative MoltenVK repeats can vary at isolated foliage-edge pixels,
including depth values. MoltenVK/Metal alpha-edge behavior is suspected; the root cause remains
unconfirmed. Some broad 60 fps replay differences were traced to enabling interpolation at an
absolute boot step while state loads completed a step apart. Use `--origin-load-steps` in the
benchmark tool to align interpolation and input to the restored clock, and select full-pass
captures by post-load counter (or logic step for paused menus). Track remaining baseline variation
separately from barrier acceptance, without weakening
synchronization validation or the bounds above.

The write-only source and previous/next-use approach was inspired by GreenNaugahyde's Android
renderer (MPL-2.0); this implementation uses upstream resource tracking and copies no fork code.
See [Android device checks](android-device-checklist.md) for the pending Mali/Adreno capture.

### Desktop barrier measurement

On Apple M3 Max with MoltenVK, seven interleaved conservative/precise pairs used the
same warmed Outset route, restored-clock inputs and paced 60 fps presentation.
The first five pairs met the inconclusive-result extension criterion; four additional
measurements completed before the remaining six were cancelled at the user's request.
Only quiet runs (load below 12 throughout, no competing game) were accepted.

Values are medians [Q1, Q3] in milliseconds across seven runs per path; each run
averages retained profiler windows after warmup.

| Metric | Conservative | Precise |
| --- | --- | --- |
| Frame time | 16.757 [16.754, 16.761] | 16.752 [16.748, 16.761] |
| Render-thread CPU | 4.990 [4.920, 5.142] | 5.034 [4.999, 5.211] |
| GPU submission intervals | 3.373 [3.359, 3.409] | 3.367 [3.329, 3.409] |

All IQRs overlap. No desktop speedup is established; paced presentation also limits
throughput conclusions. GPU intervals are timestamp interval sums, not GPU busy time.
Android performance remains pending physical Mali/Adreno measurements.

## Optional performance diagnostics

These switches require the exact value `1` and remain disabled by default.

- `WWHD_VK_GPU_TIMESTAMPS`: measures submission timestamp intervals using two queries per fenced submission slot. Results are collected only after the existing completion fence, without query waits. The interval sum is not GPU busy time or the frame critical path; unsupported or zero-only timestamp results cannot establish GPU cost.
- `WWHD_VK_UNCAPPED`: bypasses guest wall-clock flip eligibility for throughput diagnostics, while retaining FIFO GPU completion ordering. Frame-driven simulation accelerates; timebase/audio clocks remain real-time. This is not normal gameplay FPS. The same switch is now in the settings overlay (Graphics → "Uncapped (debug: the game runs too fast)", not saved) and `WWHD_UNCAPPED=1` sets it for either renderer; while it is on, the swapchains present with immediate (or mailbox) instead of the chosen mode, and Metal turns the layers' displaySyncEnabled off.
- `WWHD_VK_READY_FLIP_WAIT`: experimental waiting for an already-eligible pending flip to complete instead of sleeping another full guest tick. It preserves the existing minimum swap interval and GPU completion guards. Literal wait-for-vblank behavior changes for an eligible pending flip; keep opt-in until matched gameplay benchmarks and correctness checks establish suitability.
- `WWHD_VK_READY_FLIP_PARK`: experimental eligible-flip completion wait after the save-state freeze gate and before guest-core reacquisition. The optional host callback runs while the thread is marked running and its guest core remains released; it keeps the existing flip eligibility and FIFO GPU guards. This avoids a second core release/acquire roundtrip. Default sleep behavior and Metal callers remain unchanged.
- `WWHD_VK_FEEDBACK_STATS`: counts full feedback copies and identical source versions within one draw across both shader stages. It reports physical texels rather than estimated bandwidth and does not skip copies.

The saved uphill 3x scene passed 2400 frames with both experimental switches, guarded checkpoint restore and Vulkan synchronization validation on Apple M3 Max. This establishes a tested path, not a universal synchronization proof or FPS improvement. Duplicate feedback counters were zero for that scene, so duplicate-copy elimination was rejected there. Comparisons must use the same executable, accepted checkpoint, resolution and graphics settings; a rejected state load invalidates the scene benchmark.

The PARK experiment separately passed the native build, four CTest regressions, extracted-function UBSan ordering/guard tests, and 2400-frame synchronization validation with an accepted uphill checkpoint. Its gameplay performance still requires matched non-validation comparisons.

`WWHD_VK_GPU_PASS_TIMESTAMPS=1` adds bounded render-pass and feedback-copy scopes: at most 256 pairs per submission, recorded outside dynamic rendering and collected after the existing fence. Top-eight format/extent buckets report stage intervals, draw counts, unavailable/zero results and capacity drops. This instrumentation affects GPU scheduling: a matched uphill 3x calibration measured about 45 FPS with scopes versus 55 FPS without them. Use it to investigate work, and disable it for performance acceptance; interval sums are not exclusive GPU busy time.

`WWHD_VK_VERTEX_WINDOW_STATS=1` measures a conservative unused-prefix opportunity without changing uploads. Its separate index scan adds CPU overhead, so its FPS is not a gameplay benchmark. The accepted uphill checkpoint showed approximately 27.4 MiB of copied-prefix requests with 8.0 MiB never referenced by the draw.

The strict opt-in `WWHD_VK_VERTEX_COPY_WINDOW=1` instead fuses minimum and maximum index reduction, retains the original physical allocation and draw addressing, and copies/compares only the proven fetch window. Unsupported bounds/rates/layouts keep the original full-prefix path. A separate cache includes reservation, window offset/length, device and submission generation; fresh guest data is always compared. Device smoke tests passed full/window pixel equivalence with poisoned leading bytes, signed base vertex, restart, vertex-index checks, mutations and submission-ring retirement. Actual saved-scene validation and matched FPS acceptance are still required before adoption.

Small register updates (at most 16 words) use the fused Vulkan path by default. Set `WWHD_VK_FUSE_SMALL_REGS=0` to disable it. Matched scene tests suggest roughly 2% less renderer CPU time; FPS benefit remains modest and subject to run drift.

`WWHD_VK_MEMORY_LOG_FRAMES=N` (a positive integer, for example `300`) adds aggregate
`[gfx] memory` reports every N renderer frames. Unset, zero or invalid values disable
process queries and cache traversal. Reports include current process RSS (zero means
unavailable), cached surfaces and their image allocations, unique upload blocks, and
retained shader text and SPIR-V capacity counters (SPIR-V shared by a shader and its disk
cache entry is counted once). The regular log and crash log ring retain these short
lines; they contain no shader source, guest memory or save data.

These counters are not a heap total or peak RSS. Shader counters exclude compiler
results, asynchronous disk snapshots, metadata and allocator overhead; image counters
exclude retired, non-cache and driver allocations. Use an aggregate heap summary with
a repeatable scene when investigating retention, and disable diagnostics for performance
comparisons.

## Dynamic resolution

**Settings → Graphics → Dynamic resolution** lowers the internal resolution by itself while the
graphics card can't keep up with the frame rate, and raises it again when there is room. Choose
**Down to 75%** or **Down to 50%**: the lowest share of the chosen internal resolution it may use.
It is **off** by default.

- It helps when the graphics card is what holds the game back: a weaker GPU, or a high internal
  resolution. When the processor is the limit, the resolution stays where it is.
- It changes in small steps (1×, ⅞, ¾, ⅝, ½ of the internal resolution), one step at a time, and
  waits before going back up, so it does not swing back and forth. A change does not cause a stutter.
- The picture gets softer while the resolution is lower. Its size and place in the window stay the
  same, and it is always scaled smoothly while lowered (also with sharp or integer scaling).
- It uses some extra graphics memory for the neighbouring steps: about 35–55 MB at 1×, more at
  higher internal resolutions.
- The current resolution is shown in the performance overlay and in the copied performance report.

Both renderers (Metal and Vulkan) support it. The idea comes from GreenNaugahyde's Android fork.

## Depth clipping in shaders on panvk (Mali)

Mali GPUs have no geometric clipper: panvk clips depth by culling each fragment whose depth leaves the
viewport's depth range. That cull works on depth interpolated in screen space, which drifts past 1.0 on
far-plane geometry whose triangles pass beside or behind the camera: the sky's cloud band on the title
screen and at sea lost pieces along straight edges, flickering as the camera moved. Turning on depth
clamp avoids the cull but also lets through what only it removes: the game draws primitives on the
camera plane (w = 0), which clipping discards; with clamp, one of them filled the 16:9 picture with a
single colour at sea near Outset.

On panvk, draws that don't write depth therefore clamp depth and clip in their shaders: the vertex
shader passes the clip-space distances to the near and far planes, interpolated like the point on the
triangle, and the pixel shader discards outside them (and at w = 0). Draws that write depth keep the
hardware path, so opaque geometry keeps the early depth test; draws whose own state turns off near or
far clipping are unchanged. A draw with a stage that can't take the change (a graphics-pack shader
without the decompiler's `SET_POSITION`) keeps the hardware path for both stages and is drawn as before;
the log names the shader. `WWHD_VK_CLIP_EMULATION=0` turns this off, `=1` turns it on for other
drivers with the depthClamp feature; the log names the choice. It is part of the shader key, so shader
caches keep both variants.

## Choosing the GPU

In Settings → Graphics → GPU (Vulkan), choose Automatic or a graphics card. The choice applies after restarting. Automatic keeps the driver's order, preferring cards with Vulkan 1.3. Unavailable cards show the reason; if a saved card is missing or unusable, the game uses Automatic and shows a notice.

On hybrid laptops, choose the discrete NVIDIA or AMD GPU to use it instead of integrated graphics. For a single start, `WWHD_VK_DEVICE` overrides the saved choice: use a zero-based index from the startup GPU list, or a case-insensitive part of the GPU name (for example `WWHD_VK_DEVICE=NVIDIA`). The first matching name is used. This setting is available with Vulkan on desktop platforms.

For a one-shot correctness check during a real demand-compilation repeat, set
`WWHD_VK_PENDING_CAPTURE_DIR` to a fresh local directory. Both published TV and
GamePad scans must exist. The first eligible pending presentation writes
`tv-before.png`, `tv-after.png`, `gamepad-before.png`, `gamepad-after.png` and
`proof.json`. Set `WWHD_VK_PENDING_CAPTURE_AFTER_LOAD=1` to wait until a full-state
load has completed. Metadata records the renderer frame, load/logic steps,
whether presentation succeeded, and exact scan equality. A proof requires
`presented`, `guest_frame_and_scans_unchanged`, `tv_exact` and `gamepad_exact` all
to be true. This captures published scan pixels only: it excludes composed-window
layout and overlays, and does not replace baseline comparisons after resumption.
Readbacks deliberately stall submissions and may allow the compiler to finish
during capture, so this diagnostic must be disabled for performance measurements.
No artificial compilation delay is introduced. The diagnostic attempts at most
once per process and bounds each scan to 16 megapixels; keep its output local.

## Steam Deck Gaming Mode

In Gaming Mode, the GamePad screen defaults to **Picture-in-picture** and the game starts
in **Full screen**, unless you already saved a choice or supplied a launch override.
This also applies to the Windows build through Proton when the gamescope session is detected.
Desktop Mode keeps its existing defaults.

Change **View** under **Settings → Graphics → GamePad screen**, or change **Full screen**
in Graphics. Your choices are remembered. A separate GamePad window is still available,
but Gaming Mode shows one window at a time and may scale the game picture, making it blurry.

The old launch-option workaround to hide the GamePad and force full screen is no longer
needed for a fresh configuration. Remove those launch options to use picture-in-picture;
existing launch overrides still take precedence. The aspect default is unchanged: choose
**Match window** or **16:10** to use the Deck screen's shape.

### 90 fps

**Settings → Graphics → Frame rate → 90 fps** draws 3 frames for every game step (two in-between
frames), 11.1 ms apart. The game keeps its speed (30 steps a second); **Keep game speed** is the
same setting as for 120 and 240 fps. When the computer cannot draw 3 frames a step it draws 2
(60 fps) and goes back to 3 only after they have fitted for about a second, so it does not flip
between 90 and 60 every few frames.

90 fps needs a display that shows every frame for the same time:

- **A 90 Hz or 180 Hz display** (the Steam Deck OLED at 90 Hz): every frame stays for one (two) refreshes.
- **Variable refresh** (FreeSync, G-Sync, Adaptive-Sync) at 90 Hz or more: the display refreshes when a
  frame comes. The game cannot see whether variable refresh is on, so turn on **My display has variable
  refresh** under the frame rate (shown while 90 fps is chosen). It needs variable refresh on in the
  display's menu and the graphics driver, and usually full screen. A Mac's ProMotion screen does not
  count: it shows every frame on its 120 Hz grid (measured), so a MacBook Pro draws an even 60 at 90 fps.

Elsewhere (a fixed 60, 120 or 144 Hz display) 90 fps would be shown for 1 and 2 refreshes in turn,
which looks like judder, so the game draws an even 60 fps instead; Settings shows a note under the
frame rate and the log says so. `WWHD_DISPLAY_VRR=0|1` overrides the detection and the choice for a
start; `WWHD_INTERP_UNEVEN_90=1` (developer builds) draws 90 anyway.

**90 fps (true logic)** (decomp version only): the game logic itself runs 90 steps a second, three per
30 Hz frame, and every drawn frame is a step of its own (none blended). It needs the same displays as
90 fps above. Where 90 fps would be drawn as 60 (a fixed 60, 120 or 144 Hz display) it runs as **60 fps
(true logic)**: two steps per 30 Hz frame on the 60 frames. `WWHD_T60_STEPS=3` chooses it for a start.

### 40 fps on the Steam Deck

**Settings → Graphics → Frame rate → 40 fps** draws 4 frames for every 3 game steps: smoother than
30 fps, and much lighter than 60 fps, so the battery lasts longer. The game itself keeps its speed
(30 steps a second).

40 fps only looks even when the screen's refresh rate is a whole multiple of 40. Set it in the
quick access menu (**...** button → Performance → Refresh Rate):

- **Steam Deck LCD:** 40 Hz. Every frame stays on screen for one refresh.
- **Steam Deck OLED:** 80 Hz. Every frame stays on screen for two refreshes. (At 90 Hz the OLED shows
  90 fps evenly instead: see 90 fps above.)

At 60 Hz, 40 fps can't be even: frames alternate between one and two refreshes, which looks like a
slight judder. The game still runs it, but Settings shows a note under the frame rate, and the log
says so. In that case choose 30 or 60 fps, or change the refresh rate. Leave the Framerate Limit in the
same menu off (or at 40) so it doesn't hold frames back.

Keep game speed works at 40 fps as at 60 fps: if the Deck can't draw 40 frames a second, it skips
some in-between frames, never the game's speed.

## Sharpening and colour saturation

Settings › Graphics › **Sharpening (CAS)** (0–100 %, off by default) and **Colour saturation** (0–200 %, 100 %
the original, the *Vivid* button 130 %), also in the item menu's settings page and the macOS Graphics menu
(issue #746). Saved with the other graphics options; `WWHD_SHARPEN=0..1` and `WWHD_VIBRANCE=0..2` override them
at start. Both renderers draw it with the same shader text (`runtime/src/gfx/post_color.h`).

- **What:** sharpening is contrast-adaptive sharpening after AMD FidelityFX CAS (MIT; written from the published
  algorithm): a cross-shaped negative lobe whose weight shrinks where the 3x3 neighbourhood has little room left,
  so flat areas, dark and bright parts and hard edges do not ring; the result is kept within the neighbourhood's
  range (no halos). 100 % is CAS at its full sharpness. Colour saturation scales each pixel's chroma around its
  Rec. 709 luma (brightness and hue kept); above 100 % pale colours gain more than strong ones (vibrance) and the
  boost stops where a channel would leave the picture's range, so it never clips.
- **Where:** on the TV picture's finished 3D scene, at the first HUD layout drawn into it, right after FXAA
  before the HUD (#587): the HUD and the text stay as they are. A picture without a HUD layout (cutscenes, the
  title, stereo 3D eyes) gets it on its scan, the whole picture, with FXAA first. The order is the game's frame
  (with its ambient occlusion and bloom) → FXAA → sharpening → saturation → HUD → window composition (scaling,
  HDR). In HDR (scRGB or HDR10) the step works on the game's SDR picture before the HDR mapping, so the HDR
  output gets the same, in-range result and highlights are not sharpened into halos.
- **Frame generation:** 60 fps (generated) copies the scene after this step; an in-between picture is made from
  that copy and the real frame's HUD, and is not filtered again, so every presented frame, real or in-between,
  carries the step exactly once. Frame interpolation draws every frame in full, each with its own step.
- **Cost:** off, nothing runs. On, one copy and one full-screen pass of the TV picture per frame (about the
  cost of FXAA before the HUD).


## ReShade (Windows)

ReShade can work with the game, but only set up this way (issue #746, where it "doesn't hook in"):

- **Pick the game, not the launcher.** `Wind Waker HD.exe` in the release folder is the setup and launcher: it
  starts the game built on your computer as a separate program and closes. ReShade installed for the launcher never
  sees the game. In the ReShade installer pick `data\bin\wwhd.exe` in the release folder (portable releases;
  `data\bin\wwhd-decomp.exe` for the decomp version), or `bin\wwhd.exe` in the data folder of a non-portable install
  (`decomp\bin\wwhd.exe` for the decomp version).
- **Pick Vulkan.** The game draws with Vulkan only and loads no Direct3D, DXGI or OpenGL library, so ReShade's
  DirectX or OpenGL install (a `dxgi.dll`, `d3d11.dll` or `opengl32.dll` next to the program) never runs. ReShade's
  Vulkan support is an implicit Vulkan layer that the installer registers for the whole computer (it asks for
  administrator rights) and that turns itself on only for the programs picked in the installer.
- **Check the log.** At start the game's log lists the Vulkan layers the loader offers (`[vulkan] layers: ...`;
  Settings › Graphics › Bug reports › Write a log file). ReShade's layer (`VK_LAYER_reshade...`) must be in that
  list; if it is not, ReShade's Vulkan layer is not registered: run the ReShade installer again and choose Vulkan.
- **After an update**, setup replaces the whole `bin` folder with the new build (the old one is moved to
  `bin.previous`), so a `ReShade.ini`, presets and a `reshade-shaders` folder kept in `bin` are gone: keep them in
  another folder (ReShade's settings name the preset and effect folders) or run the ReShade installer again.
- **What it sees.** ReShade works on the window's final picture: the game with its HUD, the GamePad picture-in-
  picture and the settings overlay. Depth-based effects find no usable depth buffer (the game's depth stays in the
  renderer's own images at the internal resolution). Colour effects work. For sharpening and colour, the built-in
  Sharpening (CAS) and Colour saturation (above) work before the HUD and in HDR; for a HUD that steps aside,
  Display › Screen (HUD) fades it while nothing needs it.
