# Wind Waker HD on Android

**English** · [Português](android.pt.md) · [Español](android.es.md)

The Wind Waker HD runs natively on Android devices. It isn't an emulator: the game's own
code is recompiled for ARM processors and draws with Vulkan. You need your own copy of the Wii U
game; this project never provides game files.

## What the Android version does

| | |
|---|---|
| **On-screen controls** | Both sticks, the D-pad, A B X Y, L R ZL ZR and + −. The 🎮 button under the view button (top left) shows or hides them. With **Touch buttons** set to **Automatic**, a connected controller hides them. Tap near the top left during play to reveal them for five seconds, or choose **Always show** in **Settings → Controls → Touch**. A Bluetooth or USB controller works too. Hold 🎮 to edit the touch layout: drag a control, tap it and use Size −/+ to resize it, then tap Done. Reset restores the original layout. Positions and sizes are saved on this device and stay on screen after rotation. Editing releases held controls and does not send touches to the game. **R3** (first person) is there by default; in the editor, **Add button** / **Remove button** also adds **L3** and **HUD** (shows the faded HUD for 5 s; visible only while the HUD fades, e.g. with Minimal HUD), and **Always visible** keeps one button on screen while the context buttons hide the others. |
| **Touch styles** | Settings → Controls → Touch → **Touch style**. **Flexible** (the default) keeps the buttons where the layout puts them, but a stick appears where your thumb lands: the left half moves Link, the right half turns the camera, by swiping (the default; **Swipe speed**, and **Swipe speed on the boat** while sailing) or as a camera stick (**Right half**). **Classic** keeps both sticks at fixed places, as before; once chosen, it stays. Classic shows every button all the time; the context buttons (only the buttons that do something now, with the game's words and pictures of Link) are part of Flexible. **Show sticks** off makes the floating sticks invisible. **Left stick follows the thumb** (both styles) pulls the stick along when your thumb slides past its edge. The view button and the GamePad picture keep their touches. Each style has its own layout; a layout you made before the styles existed is used for both. In the layout editor, Size −/+ sets 75–130 % of a control's size, and **Shape**, **Opacity** and **Fill** change its look; **Grid** snaps controls to a grid mirrored about the screen's centre; **Layouts…** has the default and Arc layouts, saved layouts, and export or import as a file. (Idea from the GreenNaugahyde Android fork.) |
| **Phone vibration** | In **Settings → Controls → Sticks and vibration → Rumble on**, **Automatic** uses the phone when you play by touch and the controller otherwise. The second automatic option also uses the phone for controllers without rumble. Choose **Controller**, **This device** or **Both** to pick the motors yourself. The main **Rumble** switch and Android's vibration settings still apply. `WWHD_PHONE_RUMBLE` accepts `0`, `touch`, `fallback`, `device` or `both` for one launch. |
| **The GamePad screen on pause** | Press + to open the pause menu and + again to go back. On a [dual-screen handheld](#dual-screen-handhelds), you can also use the GamePad screen directly. |
| **60 fps** | In **Settings → Performance → Frame rate**, **60 fps** interpolates between 30 game steps per second. The decomp version also offers **60 fps (true logic)**. It runs gameplay at 60 steps per second, with events, messages, menus and stage changes at 30. |
| **Older Android devices** | If your Adreno GPU's driver is too old, the error screen offers to install a custom driver such as Mesa Turnip. |
| **GPU recovery** | After a GPU device-lost error, the next start names the driver and offers the system driver, another installed driver, or the existing driver ZIP picker before starting Vulkan. Continuing keeps your current choice; an unfinished first-start probe still falls back to the system driver. |
| **Saves** | Export and import your save files and keep them in Android's backup. Saves from a real Wii U (USA or Europe) work too. |

Android requests a 60 Hz display mode for 30 fps and interpolated 60 fps, or the selected 90/120/240 Hz cadence for faster interpolation (for 90 fps the phone's 90 Hz mode, else 180 Hz, else its next faster one). For 40 fps it asks for 120 Hz (a multiple of 40), or 80 Hz if the screen has it. Android may choose another supported rate. The request is reapplied after returning to the game. To leave refresh-rate selection entirely to Android, set `WWHD_NO_60HZ=1` in a developer build (`0` keeps the request enabled).

With 60 fps or faster on, frames are spaced evenly: a frame that is ready early waits a few
milliseconds so that each one stays on screen for the same time. This matters most with **Record graphics on a second
thread** on: on a 120 Hz phone screen a third of the frames used to stay for one or three refreshes
instead of two, which looked like a slight judder; now almost all stay for two. The game itself never waits for this, so its speed does not
change. To turn it off, set `WWHD_INTERP_EVEN_PACING=0` in a developer build.

### 40 fps

**Settings → Performance → Frame rate → 40 fps** draws 4 frames for every 3 game steps. It's smoother
than 30 fps and uses less power and heat than 60 fps. The game keeps its speed either way.

40 fps needs a screen that runs at 40, 80 or 120 Hz, so that every frame stays on screen equally
long. The game asks the phone for 120 Hz, but some phones decide the refresh rate themselves
(a Xiaomi 14 with HyperOS sometimes stayed at 60 Hz). If the screen stays at 60 Hz (or 90 or 144 Hz), the frames alternate between one and two refreshes,
which looks like a slight judder. The game still runs it, but Settings shows a note under the frame
rate. In that case choose 30 or 60 fps.

### 90 fps

**Settings → Performance → Frame rate → 90 fps** draws 3 frames for every game step, 11.1 ms apart:
smoother than 60 fps and lighter than 120 fps. Many phones have a 90 Hz mode (or 90 Hz screens),
which the game asks for. Phones with an adaptive refresh rate (Android 16 and an LTPO panel) also show
90 fps evenly when their screen stays at 120 Hz. On a phone whose screen runs at 60 Hz, or at a fixed
120 Hz without adaptive refresh, 90 fps would be uneven (frames shown for 1 and 2 refreshes in turn),
so an even 60 fps is drawn and Settings shows a note. Keep game speed for 90 fps is the setting for
120/240 fps; when 3 frames a step do not fit, it draws 60 until they fit again for about a second.
**90 fps (true logic)** in the decomp version runs the game logic itself at 90 steps a second (every
frame its own step), on the same screens; where 60 fps are drawn instead it runs as 60 fps (true logic).

### Dynamic resolution

**Settings → Performance → Resolution → Dynamic resolution** lowers the resolution by itself while the phone's
graphics chip can't keep up with the frame rate, and raises it again when there is room. Choose
**Down to 75%** or **Down to 50%**: the lowest share of the internal resolution it may use. It is
**off** by default.

- It helps on phones whose graphics chip is what slows the game down. When the processor is the
  limit, the resolution stays where it is.
- It changes in small steps, one at a time, and waits before going back up. A change does not cause
  a stutter.
- The picture gets softer while the resolution is lower; it stays the same size on the screen and is
  scaled smoothly.
- It needs about 35 MB more graphics memory at 1× (for the neighbouring steps).
- The current resolution is shown in the performance overlay and in the copied performance report.

(The idea comes from GreenNaugahyde's Android fork.)

## Tested phones

Measured with the game's own profiler in the busiest part of Outset Island (about 3,900 draws per
frame). *Game speed* is the game's logic steps per second: 30 is full speed.

| Device | SoC / GPU | Frame rate | Game speed | Status |
|---|---|---|---|---|
| Galaxy S25 Ultra | Snapdragon 8 Elite, Adreno 830 | about 59 fps | 29.7 / 30 | great |
| Galaxy Z Fold 8 | SM8850, Adreno 840 | 60 fps, 30 when hot | 26–30 / 30 | great, on both screens |
| Lenovo Legion Tab | Snapdragon 8 Gen 3, Adreno 750 | steady 30 fps | 28.7–30 / 30 | good |
| OnePlus 8 Pro | Snapdragon 865, Adreno 650 (Mesa Turnip) | 30 fps | 26–30 / 30 | runs; one GPU crash still being looked at |
| Galaxy Tab S6 Lite | Snapdragon 720G, Adreno 618 (Mesa Turnip), 4 GB | 15–24 fps | 15–24 / 30 | runs slowly: about half speed in Outset |

You need a 64-bit Android device with Android 13 or newer and Vulkan 1.3 (or a custom driver on Adreno),
and a few GB of free storage.

## Dual-screen handhelds

On the AYN Thor, the TV picture appears on the upper screen and the GamePad on the lower one.
**One screen (handheld)** defaults to off when a second screen is available. Touch the GamePad
picture to choose a file or use the item menu. On the Thor's 1240 × 1080 panel the 16:9 picture
is centred. The space above and below it can show the menu background and does not accept taps.

Press Android Back to open **Settings → Picture → GamePad screen**. Check **Show GamePad screen**
if the lower screen is blank. On the Thor this box can be checked even when **View** says **Off**.
**Swap TV and GamePad displays** moves the GamePad picture and its touch input together.
See [GamePad display modes](gamepad-display.md).

With both screens active on an AYN Thor (Android 13, Adreno 740, v0.6.3), the upper screen averaged
59.9 fps over 25 seconds of movement and camera turns at the Outset Island lookout, measured from
SurfaceFlinger presentation timestamps. The game reported 30 logic steps per second with
interpolation. This short check used a different view from the benchmarks above.

## 60 fps and heat

60 fps draws twice as many pictures as 30 fps, so the device works harder and gets warmer. When the
device says it is close to getting too hot, the game pauses 60 fps and shows a steady 30 fps at full
game speed. Once the device has cooled down, 60 fps comes back by itself.

Handhelds with a cooling fan (AYANEO, KONKR, AYN Odin and Thor, Retroid) can stay at 60 fps longer
than phones, so the game waits longer on them before it pauses 60 fps.

Choose a mode in **Settings → Performance → Frame rate → Heat guard**.

- **Normal** (default): the right limit for your kind of device.
- **Relaxed**: waits longer before pausing 60 fps, on any device.
- **Off**: never pauses 60 fps because of heat.

Relaxed and Off keep 60 fps longer, but the device may get warm, and when it gets too hot it slows
itself down, which can make the game stutter or run slower. If that happens, go back to Normal.

### Keep off the fastest cores

Android processors have cores of different speeds. The one or two fastest ones use the most power at full speed.
The game normally runs on those (and, if there is only one, on the next fastest too), because a steady frame rate
needs them on many devices.

**Settings → Performance → Frame rate → Keep off the fastest cores** (off by default) leaves them free: the game, the renderer and
the second graphics thread then run on the next fastest cores, and everything else (sound, shader compiling)
on any other core. It applies at once and is saved.

- **What it can bring:** less heat and a longer battery life, on devices whose other cores are fast enough. How much
  depends on the device, so compare both on yours: play the same place for the same time with the setting off and on.
- **What it can cost:** frames. If the other cores are too slow for your frame rate, you see fewer frames a second;
  with **Keep game speed** (on by default on Android) the game itself keeps its speed as long as it reaches 30 frames.
  Below that, in the busiest places, the game runs in slow motion. Then turn the setting off again, or choose a lower
  frame rate.
- The line under the setting names the cores that are left free and the ones the game uses. Which cores are the fastest
  comes from the system, not from a list of devices. The setting is greyed out, with the reason, where it can't help:
  all cores are equally fast, only small cores would be left (many mid-range devices), or the system doesn't say how
  fast the cores are.
- The log says what was done (`[perf] keep off the fastest cores: ...`), and the copied performance report has a line
  too. `WWHD_AVOID_FASTEST_CORES=1` or `0` in `env.txt` wins over the setting.

It works together with the performance hints the game gives Android: when frames take too long, the system can still
raise the clocks, now of the cores the game uses. (The idea comes from Nycolazs' Android fork.)

## Gyro aiming with your phone

Open **Settings → Controls → Sticks and vibration → Gyro**, then choose **Device gyro (phone/tablet)**.
This is off by default and needs both a gyroscope and an accelerometer. Rest the
phone for a second to calibrate. Enable **Options > Gyro** in the game and aim in
first person, keeping the right stick at rest. The axes follow the displayed screen
in either landscape direction. It works with touch controls or a controller.
Sensors stop in the background and while settings block gameplay; rest the phone
again after returning. Sensitivity, inversion and recalibration are explained in
the [gyro guide](gyro.md). The status line says if sensors are unavailable.

## How to play

### The setup app (no PC needed)

The setup app comes with every release: download `WindWakerHD-<version>-android-arm64.apk` from the
[Releases](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/releases) page (the `android-x86_64` APK is for emulators and Chromebooks). It carries no game
code: it builds the game on your Android device from your own copy. Later versions install over it and keep
your saves and settings (the Android device prepares the game again when an update needs it).

1. Install the APK. If you already have a version you built on your PC, export your save first
   (long-press the app icon), then uninstall it: the two are signed differently.
2. Open the app, tap **Choose your game** and pick what you have:
   - **Extracted game folder**: put the game in a folder of its own, for example `Download/WindWakerHD`,
     and choose that folder (the one that contains `code`, `content` and `meta`). The folder picker opens in
     Download. Android doesn't allow choosing Download itself, the top of the internal storage or
     `Android/data`, so the game needs a folder of its own. If you choose the folder just above the game,
     the app finds the game inside it; if you choose a wrong folder, it tells you which one to choose
     before anything is copied.
   - **Cemu archive (.wua)** or **Disc image (.wud / .wux) with keys**: a single file, which you can
     choose from any folder. A disc image also needs the disc key and the common key (Cemu's `keys.txt`
     covers both).

   When you choose a different game, the copy the app made of the earlier choice is deleted to free the
   space; the game you can already play stays.
3. Tap **Start / resume / retry setup**. The Android device extracts and compiles the game once; the screen
   shows the progress, for example "Compiling: 30/80 · about 12 min left". You can leave the app
   meanwhile, and **Pause setup** stops it safely.
4. When it says the setup is complete, tap **Play current build**.

**If setup keeps starting over** (it repeats the same step, or says it stopped after Android ended it several
times): Android, or the phone maker's battery saver, ends setup's process, most often for memory while it compiles.
Setup notices this: after the first time it compiles with one process instead of several (less memory), and after
three times in the same step it stops and says why instead of starting over again. Then:
- allow the app to run without restrictions: on Xiaomi/POCO/Redmi (MIUI, HyperOS) **Settings > Apps > Manage apps >
  Wind Waker HD > Battery saver > No restrictions**, and turn **Autostart** on; on other phones turn off battery
  optimization for the app;
- close other apps, keep the phone charging and the setup screen open, then tap **Continue**.

**Share log** in the setup app shares setup's own log (`setup.log`, the run before as `setup-previous.log`): each
run, each step, and each time Android ended setup with the reason Android recorded.

Code mods (for example the story quests) need the game built with code-mod support: turn on
**Code mods** in the setup app, before or after the first setup. See
[Choosing code-mod support](setup-code-mods.md#android).


**Prepare model shaders (recommended)** is ticked by default. After setup, the game draws every model, room and
placed actor once and visits every stage, hidden behind the setup's progress screen, so far fewer stutters happen
the first time you see a place (on a Xiaomi 14: about 35 shader waits on a 25-place test route instead of about
1000). It takes about 40 minutes on a recent phone, longer on older ones; keep the screen on. Untick it to skip
the step. **Cancel** stops it at any time and keeps what was prepared; ticking it again continues.

### Sync folder (Syncthing and similar)

Android 11 and newer hide `Android/data` from other apps, so a sync app such as Syncthing can't reach the game's
saves there. **Keep a copy in a sync folder** in the setup app (open it with the launcher's **Game setup**
shortcut) keeps an extra copy in a folder you choose, for example one Syncthing shares with your other devices.
It is off until you turn it on; then choose the folder.

- **What is copied:** your saves (`save/`, each randomized game's own `save-randomizer-…` folder and each mod's own
  `save-mod-…` save profile, with the same names the computer version uses) and the
  randomizer's settings for the next game (`randomizer/settings/config.yaml` and `preferences.yaml`) both ways;
  what each randomized game was made from (`randomizer/seeds.json`, and for each game its `config.yaml`,
  `preferences.yaml`, `last.json` with the permalink and seed, and its spoiler log) only from the phone to the
  folder. The randomized game itself (hundreds of MB) is not copied: on another device, make it again with
  **Randomized game…** and the permalink from `last.json` (an imported seed needs its folder imported there too).
- **When:** before the game starts and after it has closed (Quit Game, or once Android has ended it in the
  background), never while you play. The game always plays from the phone's own saves.
- **Only copies.** Nothing is deleted or moved, on either side: a file you delete on one side is copied back
  from the other. A phone file that is about to be replaced is copied to `save-sync-backups/<date>` first (the
  last 10 are kept; you see them in the file manager's **Wind Waker HD** place). The folder's own
  `wwhd-sync-backups/` keeps its last 10 the same way.
- **Changed on both sides** since the last sync: the setup app asks which one to keep; the other one goes to the
  backups. When the game starts from its widget or a shortcut, or the copy after playing runs, there is no one to
  ask: the phone's is kept and the folder's stays beside it as `….wwhd-conflict-<date>` (rename it back to use it).
- **The first time,** when the phone and the folder already have a different save (for example one from another
  device), the setup app asks which one to keep, as the computer version's Save folder does; the other one goes to
  the backups (on the phone and in the folder's `wwhd-sync-backups/`). Until you choose, nothing is replaced on
  either side: the phone plays its own, the folder keeps its own, and the phone's is put beside it as
  `….wwhd-conflict-phone`.
- **A computer playing from the folder:** while the computer version plays from a save folder in the sync folder,
  it keeps a `wwhd-playing.lock` there, renewed every 5 minutes. When that lock is less than 15 minutes old, that
  save is not synced at all; the phone plays its own and says "A computer is playing from this folder".
- **If the folder is gone, read-only or no longer allowed,** the game starts with the phone's saves as usual and
  says so; the setup app shows the last result under the option.
- **Turning it off** stops syncing; both copies stay as they are.
- **With a computer:** in the game on the computer, choose `<the folder>/save` in **Settings › Saves › Save
  folder**; randomized saves are then in the folders beside it on both.
- Uninstalling the app deletes the phone's saves and backups, but not the copy in the sync folder.

### Or: build it on your PC

1. Install the Android SDK and NDK, JDK 17 or newer, CMake, Ninja and Python 3.
2. Extract your game and generate its code (steps 1 and 2 under *Building* in the [README](../README.md)).
3. Run `android/build_native.sh`, then `./gradlew assembleRelease` in `android/`.
4. Install the APK over USB with `adb install -r app/build/outputs/apk/release/app-release.apk`.

The full steps are in the README, section *Android (build it yourself)*.

### Quest floating screen (preview)

The same APK supports Quest and ordinary Android devices. On Quest it opens a
floating screen; phones and tablets retain the normal app view without starting
OpenXR. If OpenXR cannot initialize, the renderer falls back to the normal
Android surface. No separate APK or setting change is needed on a phone.

The PC build steps above include the theater by default. To omit it and the
OpenXR loader, use `QUEST_THEATER=OFF android/build_native.sh` and
`./gradlew assembleRelease -PwwhdQuestTheater=false`. Set both options together.

The screen starts in 2D against a black background. Point below it to reveal
**Adjust**, then use the trigger to open controls for 2D/3D, curvature,
passthrough and recentering. Hold grip while pointing at the screen to move it;
while holding, the stick adjusts size horizontally and distance vertically.
Quest controllers operate the theater; use a gamepad for gameplay. Hand tracking
is not included. Curvature, passthrough and controller models depend on runtime
support. Controller model appearance still needs broader device validation.

The game still renders with Vulkan. OpenXR presents the floating screen and its
controls; it does not turn the game into a head-tracked first-person VR game.
Frame interpolation can provide smoother output, but neither a locked 30 FPS
simulation nor locked 60 FPS output is guaranteed on Quest 3.

Moon jump is an optional cheat in **Gameplay → Cheats**, off by default. Enable it and hold **L** to rise; the left stick steers relative to the camera while airborne, including after you release L. Release the stick to stop horizontal flight. **No fall damage after moon jump** is a separate option that applies only to a flight started with this cheat. Both options work with 30 fps and frame interpolation; loading a state clears the current flight.

## Fair play

- Use your own copy of the game, dumped from your own disc or console.
- An APK you build on your PC contains your recompiled game. Keep it for your own Android device and never
  share it.
- If someone offers a ready-made APK with the game inside, it isn't from this project.

## Questions

**Do I need a controller?**
No. The on-screen controls cover the whole GamePad. To keep them visible with a controller
connected, set **Settings → Controls → Touch → Touch buttons** to **Always show**.

**Which version of the game?**
The Wii U release of The Wind Waker HD, USA, Europe or Japan. Saves from a real USA or European Wii U work too.

**My Android device gets hot. Is that normal?**
The game is demanding. When the Android device gets warm, the game drops from 60 to a steady 30 fps on its
own and keeps its full speed. See [60 fps and heat](#60-fps-and-heat) for the Heat guard setting, and
[Keep off the fastest cores](#keep-off-the-fastest-cores) for a setting that can save power on fast devices.

**What happens when I save a full state?**
By default, Android pauses the game while memory is compressed in small chunks and written to the
slot, avoiding a second full memory image. Slow storage can make this pause longer. Desktop keeps
the existing fast path with background compression. All new builds load streaming v3 and fast v1/v2
states from any platform; old builds reject v3 states.

**Full-state save path:** In Save states, choose **Auto** (default), **Streaming** or **Fast**. Auto uses less-memory streaming on Android and the existing fast background-compression path on Windows, macOS and Linux, including Crash Recovery. The choice is stored as `auto`, `streaming` or `fast` in `full_save_path.cfg` beside `full_save_states.cfg` in the states folder. All new builds load v3 streaming states regardless of this setting; compatible legacy states remain readable.

**What happens when my Android device runs low on memory?**
The game frees memory it can rebuild, so Android is less likely to close it: spare upload buffers,
graphics pipelines prepared ahead that nothing has drawn yet, and textures that haven't been drawn
for a while. It does this when Android reports low memory, when you switch to another app, and
when it sees that little memory is free while you play (Android 14 and newer no longer report this
to running apps, so the game checks every two seconds). Anything freed comes back when it's needed
again, which can cause a short stutter. The log shows each step as a `[memory]` line.
`WWHD_TEST_MEMORY_TRIM=frame,...` triggers it at those render frames for testing.

**Something doesn't work.**
Please open an [issue](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/issues) with your Android device
model, Android version and what happened. After a crash, the next start offers the crash report
to share. This also covers Android-recorded foreground low-memory kills, signals and ANRs, when
Android makes the exit history available. System summaries include the reason, timestamp,
status/signal, process importance and last PSS/RSS memory sample. They omit system descriptions,
traces, process-state bytes and logcat to avoid including names, save data or private paths.
Normal quits, background memory reclamation and save-tool stops do not trigger a system report.
A nearby native crash report is included in the same share file when available. Sharing is optional.

### Optional memory diagnostics

For diagnostic launches, `WWHD_VK_MEMORY_LOG_FRAMES=300` adds aggregate `[gfx] memory`
reports every 300 renderer frames to regular and crash logs. Unset, zero or invalid
values disable collection. Reports contain current RSS, cached image allocations,
upload blocks and retained shader payload capacities; they contain no shader source
or save data. RSS is not a heap total or peak measurement.

After compiling, the game keeps only the SPIR-V and a hash of each shader's GLSL text; the
text itself is released (set `WWHD_VK_SHADER_SOURCE_VERIFY=1` to keep it for diagnostics).
Counters exclude compiler results, disk snapshots, metadata, allocator overhead and
retired/non-cache/driver images. Use aggregate heap summaries with a repeatable scene
for retention investigations, and disable diagnostics for performance comparisons.


---

The Android port is by [rhemfur](https://github.com/rhemfur), part of ZeldaWWHDRecomp. A fan
project, not affiliated with or endorsed by Nintendo. The Legend of Zelda and The Wind Waker are
trademarks of Nintendo.

For developer crash diagnostics, `WWHD_CRASH_GUEST_MEMORY=1` adds a bounded 128-byte window for each guest register only when the complete window belongs to an executable, non-writable RPX section. A load-time executable baseline is retained after loader copies. At a crash, bounded volatile reads verify all 128 current guest bytes against that baseline; only a complete match emits baseline bytes. Modified or unavailable code is wholly redacted, without exposing changed bytes or hashes. This sample is not atomic with guest writes; heap, stack, writable data, unknown ranges and section boundaries are redacted. No ASCII, thread names or save contents are added. The report also includes a recent numeric snapshot of guest address regions, registered thread count and process RSS (which may be unavailable). This option is off by default and adds no memory queries or image copies while off. The retained original code is capped at 16 MiB and 64 non-overlapping sections; larger or ambiguous ranges stay redacted. Original code bytes may still identify the game build; review the report before sharing.
