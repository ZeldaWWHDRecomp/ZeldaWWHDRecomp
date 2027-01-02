# Changelog

What changed in each update of the Wind Waker HD native port. Downloads and the same notes per
release: [Releases](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/releases). "Next update" lists
what is on `devel` and not released yet (also in the
[development build](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/releases/tag/devel-build)).

## Next update

### New
- **Local co-op: two players on one computer (experimental, #1186).** **Settings › Online › Play on this computer**
  starts a second copy of the game and connects the two; each reads its own controller, which you can also choose under
  **Settings › Controls**. See [online co-op](docs/online-coop.md). Desktop only, not in the decomp version. **Not yet
  tried:** the button itself, real controllers, sound, the GamePad picture, one window per screen, Windows, Linux and
  Steam.
- **A GamePad layout for tall, nearly square screens** such as the AYN Thor's lower one (#1155, thanks
  @Super3nry23). Off by default.
- **Tingle Bottles through a server you choose (experimental, #1154).** **Settings › Bottles**: send and pick up
  Tingle Bottles through a server that someone runs. It is off until you join one, no server is built in and there is
  no public list; servers are run independently of this project. See [Tingle Bottles](docs/tingle-bottles.md), with
  what has not been tested, and [hosting a server](docs/tingle-bottles-hosting.md). Desktop only.
- **Online co-op writes its connection to the log** (#1198): connecting, connection lost, refused and session ended in
  the game's log, and joins, leaves and refusals in the server's.

### Faster
- **Fewer render spikes when the camera turns** in the Vulkan decomp version (#1193, thanks @Filip722).
- **Android, true 60 fps: no more dropped frame every ten seconds or so on 60 Hz screens** (#1192, thanks
  @Filip722). With Smooth frame pacing on (the default), the game follows the screen's clock and runs about 0.1–0.2%
  faster than the console; turn it off for the console's speed.
- **Fewer stalls when the camera turns** to things not seen yet, in Vulkan (#1182, #1183, thanks @Filip722), and
  **faster texture loading** (#1184, thanks @Filip722).
- **Android: interpolated 60 fps no longer settles at 46–48 fps on 60 Hz screens** (#1168, thanks @Filip722). This
  pacing change also applies to the Steam Deck.
- **Fewer stutters when new textures load** (#1172, thanks @Filip722) and **less HUD drawing work** (#1175, thanks
  @Filip722) in the Vulkan decomp version.
- **Less Vulkan recording work outside profiling** (#1176, thanks @Filip722).
- **Less GPU time per frame in Vulkan** (#1170, thanks @Filip722), **fewer redundant redraws** in the Vulkan decomp
  version (#1178, thanks @Filip722) and **cheaper HUD handling at true 60** (#1174, thanks @Filip722).

### Fixed
- **Windows setup: a finished game build is no longer thrown away when a temporary folder cannot be deleted**
  (#1214), for example while OneDrive or a virus scanner holds it.
- **GameCube adapters on the Mac: the log now shows which way each stick reads** (#1213, #556), so a problem report
  needs only "Write a log file".
- **Quick doors on "Walk through": no more crash when you pause while a door is closing** (#1211, #1195), and house
  doors no longer stay hanging open.
- **Online co-op: other players farther away have normal eyes again, and show in the right area after a warp**
  (#1212). Online servers need updating for this (protocol 5).
- **Online co-op counts every heart piece both players found** (#1210), and repairs saves that came up short. Three
  letter rewards, the barrel game and the squid battle can now be claimed once per party, like chests.
- **Online server: the party keeps its leader over a restart** (#1209). The previous leader has a minute to come
  back before the role passes on, and the party's mod list is kept.
- **Online co-op: the nearest players are the ones drawn** (#1206). In a crowd larger than a game shows, players
  next to you could be invisible while distant ones were drawn.
- **Online co-op, Stay together: losing the host** (#1208) now returns every guest to the title, and a guest brought
  back beside the host no longer falls over and over, losing health.
- **Online co-op: "Stay together" works again** (#1205). Guests could not load the host's world, so nobody was
  asked at doors or brought along. Switching it on after friends have joined now works too.
- **Online co-op keeps shared progress** (#1204). Loading an older save no longer removes your partner's progress,
  joining no longer wipes small keys, and bow, picto box, sail, sword and shield upgrades are shared. Both players
  and the server need the new version. Still open: heart pieces each player found while apart can count one short.
- **Online co-op: no more crash in a dungeon when a friend is sailing** (#1202).
- **Online co-op: tighter checks on what other players send** (#1200). In direct play, a guest now needs **Stay
  together** switched on to join the host's world.
- **Online play returns to its faster connection after an outage** (#1201), instead of staying on the fallback or not
  reconnecting. Server hosts: kicks stick, player limits also apply to reconnects, and `restart`/`ban` reject bad
  arguments.
- **Windows setup: two ways it could stop** (#1197): "Access is denied" while replacing the game folder is now
  retried and explained, and "The handle is invalid" while translating the game code is fixed. Not yet tried on Windows.
- **The Vulkan stutter trace no longer adds hitches of its own** during long recordings (#1194, thanks
  @Filip722).
- **Android: sound no longer crackles when the phone is under load** (#1190, #1142).
- **Clouds no longer stutter when the camera turns** with Faster Rendering (#1188, thanks @Filip722).
- **True 60: camera turns slow down smoothly when you let go of the stick** (#1191, thanks @Filip722), and showing
  the camera a step early no longer changes the game's random sequence (#1189, thanks @Filip722).
- **Link no longer looks doubled when you turn the camera while running** at true 60 in the decomp version
  (#1185, thanks @Filip722).
- **Android: the game pauses after Home or screen sleep** (#1169, thanks @Filip722). Offline play and sound stop in
  the background and texture memory can be freed there.
- **Level editor: placed Wizzrobes' fire shows** (#1177, #1166), and the flight platform no longer has the minigame's
  invisible outer walls.
- **True 90/120 logic: doors and Link** (#1167). With Quick doors on, doors open again (#1160) and Link no longer
  passes through them afterwards (#1163). His hands no longer float off his arms (#1161, also at true 60), and walking
  out of water no longer makes him jump (#1164; the rarer jump on the way in is still open). Not tested on Windows.
- **A Vulkan synchronisation error on the render-pass path** (#1171, thanks @Filip722).
- **The Android GPU driver guide matches how the driver and caches behave** (#1173, thanks @Filip722).
- **Short taps on the Android GamePad screen register** (#1159, thanks @Filip722). A quick tap on a second screen
  could be over before the game looked, so it did nothing.
- **No more green outline around the game on Android** (#1157, thanks @Filip722). Closing the keyboard with Enter
  could leave a border around the whole picture.
- **Android guides show where the settings are now** (#1158, thanks @Filip722). The first-run touch hint and the
  Android, GamePad and gyro guides point to the current Settings pages, and explain the touch buttons with a
  controller and the two screens of the AYN Thor.
- **GameCube save conversion no longer leaves saves that can't be finished** (#1151). HD moved some rewards (Triforce
  Chart chests, some Treasure Chart chests, the Hero's Charm, Mrs. Marie). The converter and setup now ask whether you
  get HD's reward now or collect it again, and `wwsave.py repair-gc` fixes saves converted earlier. Picto Box pictures
  are now carried over, and the Sail and Wind Waker no longer stay on item buttons. Partly based on Federico Trimboli's
  ww-gc2hd.

## v0.6.3

An update to v0.6.2: co-op for up to four players (early version), a new Settings layout, a movable HUD, GamePads on Android and Linux phones and handhelds, portable save state sync, and many graphics, performance and controls fixes.

### Thanks
- @wazerxo: names for save state slots (#1137), first-person and boat cannon inversion (#1138, #1140), the movable HUD
  (#1141), Android smoke test fixes (#1139).
- @Pyronewbic: the phone GamePad on Linux and the Android and Linux GamePad apps (#1053, #1063, #1067, #1069, #1071,
  #1078, #1084, #1090, #1131, #1132).
- @victoria4dx: depth of field switch, 5x and 6x resolution, LeiaSR output (#1048, #1049, #1050).
- @TitanTerminalFail (#1005), @Senooy (#1113) and @CharlieMacnamara (#1133): render-thread performance.
- @FoxVisionPro: the RX 9070 XT device loss at sea (#1103).
- @keton: save state sync (#1124). @lukeanthony007: volume sliders (#1102).
- @SomeoneIsWorking: Skip cutscenes (#1130). @7akeem0: Arabic translation support (#1074).
- @sorrosss: the submarine halt after loading a state (#1034). @StevGod: randomizer settings for mods (#1031).
- @AsadSi and @Galvakron: the multiplayer work co-op is built on, including AsadSi's voice chat.

### New
- **Co-op for up to four players (early version).** **Settings › Online**: one player hosts, the others join with the
  host's code. No server is needed. Hosts accept players from the local network or a VPN only, unless you allow
  internet addresses; traffic is not encrypted, so use a VPN to play over the internet. **Voice chat** is off until
  each player turns it on; there is no echo cancellation. Co-op is off by default, needs your own copy of the game on
  each computer, and has not yet been tested between two computers. Not on Android or in the decomp version yet.
  Builds on Galvakron's and AsadSi's multiplayer work; voice chat from AsadSi's Co-op 1.0 (thanks @AsadSi and
  @Galvakron).
- **New Settings layout.** Settings now sort every option by what you want to do: Quick setup, Game, Controls,
  Picture, Performance, Sound, System, Mods and Help, with folding sections, a search over all options and their help
  texts, a dot on options changed from their default, **Reset section** on each section and a Show advanced switch per
  page. The menu has a new look: page tabs on L and R, one row per option with its help line and its control on the right,
  and the community mods as cards with their descriptions. **Quick setup** has four presets, **Performance**, **Balanced**, **Quality** and **Original**, plus **Custom**, which
  lights up when your settings match none of them and brings your own settings back after you try a preset. Every
  option keeps its saved value. The old tabs stay for one more release: turn off
  **System › Menu › New Settings layout** (or start with `WWHD_SETTINGS2=0`).
- **Move, resize or hide parts of the HUD** (#937, thanks wazerxo). **Settings › Game › HUD** has a **HUD
  part** list: hearts, rupees, magic, buttons and d-pad icons. Each can be moved, made 50 to 200% of its size or always
  hidden, and put back with **Reset this part** or **Reset all HUD parts**. The buttons move together. Everything starts
  as the game draws it.
  In the new Settings the controls are rows like the rest, with the changed dot and **Reset section**.
- **Names for save state slots** (#1097, thanks wazerxo). **Rename** in **Settings › Saves** gives slot 1-5 a name of
  up to 32 characters. The name stays with the slot when you save over it, and is not copied by Save states sync.
- **Android touch controls: stick clicks, pinned buttons and Show HUD** (#1129). There is now an **R3** button (first
  person); hold the controller button to edit the layout, where you can also add **L3** and a **HUD** button that brings
  the faded HUD back for 5 seconds, remove any of the three, and set a button to **Always visible** so it stays in
  Flexible while the others follow the context. Saved layouts load as before.
- **RecompLauncher support** (#1126). Releases include `recomplauncher.json`, so RecompLauncher can set the game up from
  your own copy (asking for the disc keys a `.wux` or `.wud` needs), start it, choose full screen or a window, and back
  up your save. The game also takes `--fullscreen` and `--windowed` for one start (docs/recomplauncher.md). Not tried in
  RecompLauncher yet.
- **Skip cutscenes.** With **Mods › Built-in › Skip cutscenes** on, hold **+** during a cutscene to skip the rest of it.
  Every step of the scene still runs, undrawn and silent, so items, flags and Link's place end up as if it had been
  watched; a long scene takes a few seconds, with the scene racing by on the Vulkan renderer. Questions and parts you
  play stop the skip, and a scene that cannot be skipped says so. Off by default (docs/cutscene-skip.md).
- **Save states can sync with your save folder** (#1124, thanks keton). With a folder chosen under **Settings › Saves ›
  Save folder**, the new **Save states sync** keeps your save states in it too, under `states/`, so a cloud app carries
  them to your other computers: **Manual save slots only** (slots 1-5), or **Manual and autosaved states** (also Last
  session and Auto save 1-3). Off by default, desktop only, and it takes effect at the next start. Full save states,
  crash recovery, screenshots and settings stay on the computer. Local states are copied, not moved; if the cloud app
  kept two copies of a state, you are asked which to use, and the others are kept in `state-backups`.
- **Audio: Music, Sound effects, Voices and Ambience volumes** (#1102). **Settings › Audio** has a slider for each, under Master
  volume, to turn the music down without the sounds or the other way round. They act inside the game's own sound
  engines, on top of its own fades and ducking, so they work in the original and the HD sound alike: Music is the
  islands', dungeons' and battles' music and the cutscene and boss streams; Voices are Link's, the characters' and the
  creatures' voices; Ambience is the sea, wind, rain, rivers, waterfalls and lava; Sound effects are everything else.
  A sound that is already playing keeps its volume; loops and music change right away. Each is remembered; Master volume still applies
  on top. `WWHD_AUDIO_MIX_TRACE=1` logs which kind each sound is the first time it plays.
- **Anti-aliasing: Original, and Off is really off** (#1056). The game has an FXAA pass of its own, and it ran whatever
  **Graphics › Anti-aliasing** said: Off still showed it, and the port's FXAA, SMAA and Temporal ran on top of it. The
  setting now has a fifth choice, **Original**: only the game's own FXAA, as on the Wii U, and the default. **Off** is no
  anti-aliasing at all, the game's pass neither (hard edges), and FXAA, SMAA and Temporal replace the game's pass
  instead of adding to it. A saved Off from before loads as Original, the picture it showed; a saved FXAA, SMAA or
  Temporal stays. **8** goes round Original, Off, FXAA, SMAA and Temporal. `WWHD_AA_OFF=1` starts with Off.
- **Depth of field can be switched off** (#1048). **Graphics › Depth of field**, on both renderers: off removes the game's
  blur of distant objects (and of near ones where a scene has it), so far islands and scenery are sharp. On by default, as
  the original game. The Telescope's dark ring stays, and the black-and-white scenes and scenes that blur the edges of the
  picture are drawn as before. `WWHD_DOF=0` turns it off for one run.
- **Android: Sync folder for your saves** (#1064). **Keep a copy in a sync folder** in the setup app keeps an extra copy of
  your saves and the randomizer's settings in a folder you choose, for example one Syncthing shares with your
  other devices (Android 11 and newer hide the game's own folder from such apps). The copy is updated before the
  game starts and after it closes, never while you play, and the game still plays from the phone's own saves.
  Nothing is deleted on either side; a phone file about to be replaced is kept in `save-sync-backups` first, and
  when a save changed on both sides, or the folder already has a different save the first time, you choose which
  one to keep. Mods' own save profiles are included, and a save a computer is playing from right now is left
  alone. Because the copy is outside the app, uninstalling the app does not lose it. Off by default: with it off
  nothing changes (docs/android.md "Sync folder").
- **Anti-aliasing: Temporal (experimental)** (#1033). **Graphics › Anti-aliasing** has a fourth choice on both
  renderers: each frame is drawn shifted by a fraction of a pixel and the frames are blended over time, which also smooths
  what edge-based anti-aliasing can't (thin lines, shimmering detail at a distance). The Metal renderer uses Apple's
  MetalFX (macOS 13 or newer; the choice is hidden on older systems), the Vulkan renderer AMD FidelityFX Super
  Resolution 3, both at the game's own resolution, before the HUD. It is experimental: only the camera's movement is fed
  in, so quick moving things can leave faint trails, and the picture is a little softer than with SMAA. Costs about
  0.5 ms a frame (MetalFX) and about 2 ms (FSR 3) at 1280x720 on an M3 Max. With 60 fps and more every presented frame
  gets its own shift and is blended in.
- **Anti-aliasing: SMAA** (#1033). **Graphics › Anti-aliasing** is now Off, FXAA or SMAA (the reference SMAA by
  Jimenez et al., preset High, with colour edge detection), on both renderers. SMAA finds the edges and blends along
  them: jagged outlines and silhouettes go smooth while the cel-shaded colours and textures stay as sharp as without
  anti-aliasing (FXAA softens them a little). Like FXAA it works on the 3D picture before the HUD, so the HUD and text are
  not touched. About 0.3 to 0.5 ms a frame on an M3 Max. **8** goes round Off, FXAA and SMAA; a saved FXAA setting
  stays FXAA.
- **Android GamePad** (#1067, #1071, #1078). `android-gamepad/` is a small Android app that makes a phone the Wii U
  GamePad, as the iPhone GamePad does: the GamePad picture at 60 fps, touch, an on-screen pad laid out as a GamePad
  (or a controller attached to the phone), gyro aiming, sound and rumble. It connects to the game by address and pairs
  with the code the game shows.
- **Linux GamePad** (#1082, experimental). `linux-gamepad/` is a small app that makes a Linux handheld the Wii U
  GamePad for the game on another computer: the GamePad picture at 60 fps (decoded by the system's FFmpeg), touch,
  its controls and, with InputPlumber (tested on a ROG Ally X), gyro aiming. It pairs with the code the game shows.
  It now plays the GamePad speaker too, as the phone apps do, while the computer plays the TV sound (`--no-sound`
  keeps it all on the computer). Rumble comes later.
- **Stereoscopic 3D: LeiaSR for glasses-free 3D monitors** (#1050; Windows x64, Vulkan). **Graphics › Stereoscopic 3D › 3D output**
  has a fifth choice for Acer SpatialLabs, Samsung Odyssey 3D and other monitors with the LeiaSR runtime, which comes with
  the monitor's own software. Both eyes are drawn at full resolution and woven for the panel, following your eyes. Use full
  screen on the 3D monitor; on another monitor, or without the runtime, the picture is 2D and the settings window says why.
- **Internal resolution: 5x (6400x3600) and 6x (7680x4320)** (#1049). Two more choices in **Graphics › Internal resolution**, for
  powerful graphics cards (not on Android). They need several GB more video memory than 3x, above all at 21:9 and 32:9.
  **R** still goes round 1x to 3x. A picture larger than the graphics card's largest image is drawn at the largest
  resolution that fits, and the Settings window says so (this also helps 3x at wide aspect ratios on phones and tablets
  whose graphics allow smaller images).
- **Phone GamePad on Linux** (#1053). Settings > Controls > Phone GamePad is now offered on Linux too: the phone's
  controller, touch, rumble, sound and keyboard work as on macOS. The phone needs the computer's address (no Bonjour
  on Linux yet). The game also sends the GamePad picture, to the phone apps and the Linux GamePad, through the
  system's FFmpeg (4.4 to 9; nothing is bundled): encoded by the graphics card (VA-API or NVENC) where it can, else by
  the processor. Without a usable FFmpeg the rest works, and the settings say why there is no picture.
- **Arabic translations: name entry, coloured words and the pirate riddle** (#1074). With an Arabic translation
  installed as a content mod, the name prompt uses the translation's own font. In any right-to-left text, Arabic
  letters stay joined where a word changes colour (a button icon still breaks the word). A translation can also ask
  for the overheard pirate password to be given at the door with `content/Common/Pack/auto-pirate-password.txt`
  ([docs/rtl-text.md](docs/rtl-text.md#pirate-password)); without that file the keyboard works as before.

### Changed
- **Vulkan: a little less CPU work per frame** (#1113, thanks @Senooy). On ARM64, index buffers are converted with
  NEON, drawing commands are replayed without memory allocations, and buffer and code lookups go faster.
- **On a Mac the game now starts with the Vulkan renderer.** Unless you chose a renderer in **Graphics › Renderer**, the
  game starts with Vulkan (MoltenVK, included) instead of Metal, as the decomp version already does. A renderer you
  chose stays yours, and if Vulkan can't start the game still falls back to Metal. While the Phone GamePad is on
  (Settings › Controls › Phone GamePad) the game keeps starting with Metal, because the phone's GamePad picture is
  only made by the Metal renderer; the Phone GamePad settings say so when Vulkan is in use.
- **Settings > Controls > iPhone GamePad is now Phone GamePad.** The settings, the pairing dialog and the log say
  "phone"; the controller keeps its name, iPhone GamePad, in Controls, so saved bindings keep working.
- **Updates recompile only the game code a release changed.** Each translated code file now declares only the
  functions it uses instead of including the list of all of them, so the compiled-object cache keeps every file whose
  own code did not change. A release that adds a hook (0.6.1 to 0.6.2: one) recompiled all 80 code files; now it
  recompiles 2 (the hooked function's file and the function table). The compiled game is the same, byte for byte
  (#1028).

### Fixed
- **Windows and Linux: the level editor's buttons work with One screen mode on** (#1145). Left clicks went to the GamePad
  picture instead of the editor, so **Add**, **New mod...** and the other buttons did nothing.
- **Vulkan: no more "device lost" at sea on an RX 9070 XT** (#836). The game could freeze for a few seconds and close, most
  often on the Great Sea and at any frame rate. The renderer cleared the sun's shadow map with a transfer command, and
  that card hangs in the pass that draws into it afterwards. Depth buffers are now cleared as a rendering pass begins;
  the picture does not change. Drivers without dynamic rendering keep the old clear (thanks @FoxVisionPro).
- **Decomp version: the King of Red Lions no longer flickers on the title screen with "Faster rendering"** (#1128).
  At 60 fps and more, the in-between frames placed models that have their own view with the game camera's, so the
  boat was missing from every one of them.
- **Story Notebook: resident names on European and Japanese games.** The names and places of the townspeople were read
  only from the USA game's English text pack, so other games showed descriptions and no spot.
- **Boat cannon: Invert camera up/down also works for the mouse with the game's own inversion on** (#1029, thanks
  wazerxo). The two no longer cancel each other out, as in first person. A controller's stick still follows the game's
  setting only.
- **Invert camera up/down also inverts first person with the game's own inversion on** (#1029, thanks wazerxo). The two
  no longer cancel each other out. To invert first person alone, use the game's setting only.
- **Steam Deck: the gyro should no longer need Steam's gyro setting** (#1127, not yet confirmed on a Deck). In Game
  Mode the built-in gyro could stay silent until the Steam menu was opened. The game now switches the sensors on itself
  while the Controller gyro source uses them. `WWHD_DECK_IMU=0` turns this off.
- **Phone GamePad: nothing is streamed until the phone answers** (#1132, thanks Pyronewbic). A connection request with
  a forged sender address could make the game send the GamePad picture and sound to a device that never asked. Now only
  the welcome reply goes out until the phone shows it received it. The phone apps need no update.
- **Mods: switching mod profiles no longer turns the story system off.** A profile that never saved the story
  system's switch (the Default profile before any mod was switched, or a profile from before the story system) got it
  turned off on a switch to it, and with it letters, quests and every mod built on them. Its default is on, as at start.
- **Frame interpolation: no crash when 40 fps or more comes back on** (#1112). When interpolation paused (a phone's
  heat or frame-rate guard, or a switch to 30 fps in Settings) and came back on later, the game could crash at once,
  for example while sailing. Interpolation remembered animations it had drawn between two game frames and set them
  back afterwards, but the game had gone on meanwhile and could have removed them. What was drawn before the pause is
  now forgotten.
- **Touch controls: letting go on the item ring takes what is under the finger** (#1112). Lifting the finger on an
  item (the Boomerang, say) sometimes closed the ring with nothing set, most often at a low frame rate. The finger's
  lift reached the ring before the button's release, and in between the ring saw no finger and picked nothing. The
  ring now keeps the finger's last pick until the button lets go.
- **Android: Settings fit on small high-DPI screens; new UI size Extra small** (#1099). On a small screen with a high
  DPI, such as the Anbernic RG DDS (1200x720), Settings drew so large that a page didn't fit, even on **Small**.
  **Automatic** now also makes sure the page has room and draws smaller when it doesn't, down to 5.5 mm per control (the
  RG DDS gets about a fifth more room each way than on Small). The new **Settings › Display › UI size › Extra small**
  sets 5.5 mm yourself. The Retroid Pocket Mini and, a little, the Retroid Pocket 5 also get smaller Settings on
  Automatic; phones, tablets and 6" or larger handhelds keep their size.
- **Setup: a linker crash is retried on one thread** (#1115). On a Retroid Pocket 5, setup failed at its last step,
  linking the game, every time: the linker crashed and Android's pointer-tag check stopped it ("Pointer tag ... was
  truncated"). When the linker crashes like this, setup now links once more on a single thread, which takes longer.
- **Setup: "Preparing shaders: models" no longer leaves hidden games running** (#1101). With code mods on, the game
  setup started for this step switched to the code-mod build and ended, so setup tried three times, gave up, and three
  hidden copies of the game kept running (each with a lot of memory and CPU) and held the install's files, which could
  make a later setup fail with "Access is denied". The games setup starts for its shader steps (and the editor's
  background game) now keep the build they were started as, setup says so plainly should a game still switch, and
  every process such a game started ends with it.
- **Android: controller sticks and D-pad work again after closing the keyboard without Enter** (#1096). When the
  on-screen keyboard (for example at **Change Name**) was closed with the back button or by swiping it away, the
  buttons still worked but the sticks and the D-pad did nothing. The hidden text field the keyboard types into kept
  the input focus, and stick and D-pad movement goes only to the focused view. The game view now takes the focus back
  as soon as the keyboard closes; the overlay's text fields use the same path.
- **Android: the Anbernic RG DDS's D-pad and sticks work** (#1098). On the RG DDS's built-in controller
  ("retrogame_joypad", USB 484B:1101) only the buttons worked with the controller layout SDL makes for it. The game
  now gives SDL that controller's full layout itself before using it, the same one that worked as a
  `SDL_GAMECONTROLLERCONFIG` line in env.txt, so that line is no longer needed.
- **Beedle's shop: every item can be chosen by touch** (#1094). With touch controls (Flexible layout) a tap on the
  leftmost item in Beedle's shop did nothing. His shop opens with no item chosen, and from there it ignored the push
  the touch controls made towards that item, so they gave up. A tap now first gets the shop to choose an item (as
  the game's own item list does from "nothing chosen": right picks the first item, left the last) and then moves to
  the tapped one. A tap still never buys before the item is chosen.
- **Settings › Display: the Picture-in-Picture diagram no longer traps the D-pad** (#1095). Once the placement
  diagram had the focus, the D-pad and arrow keys only moved the picture, so a controller could not get past it to
  the rest of the page. The diagram now works like a slider: press A (Enter) on it to move the picture with the
  D-pad (arrow keys), a light border shows that, and A again or B (Esc, Android's Back) finishes without closing
  the menu. Dragging and tapping with the mouse or a finger work as before.
- **Vulkan: no crash after changing Internal resolution in the settings** (#1091). Right after a change of **Graphics ›
  Internal resolution** (and sometimes at the start, with the settings open) the game could stop with "device lost"
  (Windows) or "stale descriptor token" (Steam Deck). A draw that reads the full-resolution shadow made that picture
  first, and when the small pass behind it needed its pipeline compiled, the renderer showed the last finished frame
  while it waited, which ended the draw's command buffer in the middle; the draw then used resources of the finished
  one. A draw now waits for such a pipeline without showing a frame in between.
- **Metal: the game's own anti-aliasing works** (#1056). On the Metal renderer the game's FXAA pass left the picture as
  it was, so edges (Link, the King of Red Lions, arrows) were harder than on the Vulkan renderer and on the Wii U. The
  pass reads other pixels of the picture it draws into, and Metal read only the pixel being drawn; such a draw now reads
  a copy of the picture made just before it, as on Vulkan.
- **Touch controls: the Flexible layout no longer turns into the Classic one after using a bag** (#1051). After
  equipping All-Purpose Bait or a Hyoi Pear (or anything else from the Spoils, Bait or Delivery Bag) and leaving the
  item screen from inside the bag, the touch controls showed every button with plain letters, as the Classic layout
  does, until the item screen was next left from outside a bag. It was most visible on the boat, where the Flexible
  layout hides the items you can't use there. The game leaves its bag selector open in that case, and the port took it
  for an open menu; outside TV play it now counts only while the game's menu is actually up.
- **Touch controls: A is back in Sploosh Kaboom, the Barrel Shoot and the mail sorting** (#1075). With the Flexible
  layout, A was hidden in these minigames, so you couldn't fire or throw a letter: the layout shows A when the game
  puts an action on it, and these games read A without one. Now A stays on while you play them.
- **Touch controls: the Hookshot pulls you over again with "Items by tap"** (#1066). With **Items by tap** on, the
  Hookshot's chain came back after a short distance and never pulled Link to the target: right after the shot the
  touch controls held the button again (as they do for the bow, to draw the next arrow), and for the Hookshot a new
  press means "reel the chain back in". Now the button stays up after a Hookshot shot, like a real controller, and
  each further tap is a short press: tap while the chain is out to reel it back in, tap again to shoot.
- **Touch controls: the grappling hook reaches its target with "Items by tap"** (#1080). With **Items by tap** on,
  the grappling hook's rope turned back halfway: right after the throw the touch controls pressed the button again,
  and a new press while the rope flies calls it back. The button now stays up after the throw, as it does for the
  Hookshot (#1066): tap again while the rope flies to call it back.
- **Touch controls: you can conduct the duets with Makar and Medli** (#1052). With the Flexible layout, the sticks
  did nothing while you conducted the Wind God's Aria with Makar at the Wind Temple (and the Earth God's Lyric with
  Medli at the Earth Temple): the game shows the song's notes as a message during the duet, and the touch controls
  took it for a talk, so a finger went to the talk instead of becoming a stick. Now your fingers conduct there as
  they do when you play the Wind Waker on your own.
- **Touch controls: the bait button stays on the boat** (#1051). With the Flexible layout, an item button holding
  All-Purpose Bait or a Hyoi Pear no longer disappears while sailing: the game lets you use both on the boat, and the
  list of items allowed there had left them out.
- **Android touch controls: the layout editor no longer closes the app, and its bar can move out of the way** (#1104).
  Exporting or importing layouts, or pulling down the notification shade, while the editor was open closed the app
  (an export left an empty file): the editor closed itself whenever the game lost the focus, and removed its bar
  while Android was still telling the views about it. The editor now stays open while the file picker, a dialog or
  the shade has the focus, so an export or import comes back into it. The editor's bar has **Bar to bottom** /
  **Bar to top** and **Hide bar** (a small **Show the editor bar** button brings it back); controls stay clear of only
  the part of the screen the bar covers, so they can go right up to the top edge.
- **Dungeon map: no more crash on the boss's floor (#1055, decomp version).** With the compass, choosing the floor
  the boss is on in the dungeon map (for example 3F in Dragon Roost Cavern or 2F in the Forbidden Woods) closed the
  game. That floor shows the boss's skull, and the skull's picture was drawn without the information the game hands
  every picture it draws. It now gets it, as in the original game, and the floor shows with the skull.
- **Automatic picture-in-picture: the Ballad of Gales warp chart stays uncovered** (#1047). Playing the Ballad of
  Gales no longer puts the GamePad's song guide over the warp chart on the TV; the chart stays fully visible, like on
  the Wii U.
- **True logic 60 / 90 / 120 fps: no more shimmer while you turn the camera (#1038, decomp version).** Turning the
  camera (right stick or mouse) at a true logic frame rate drew it a little unevenly: on the frames between two
  30 Hz game frames its angle came from the camera's own estimate of that moment, which fell short of half-way (about
  47 % of the turn at 60 fps), and the next frame caught up. The whole picture shook back and forth every other frame
  (about 2 pixels at 1280x720, more at higher resolutions), which showed most on fine detail far away. On those
  frames the camera now works out where its current game frame will end (the same calculation the game makes at the
  frame's end, with this frame's stick input, then undone; the game itself is unchanged) and is drawn evenly on the way
  there (60 fps: half way). A turn moves by the same angle every frame, as with interpolated 60 fps, also while it
  speeds up or slows down, and it starts on the very next frame after you move the stick, with no added delay.
- **Sharpening and colour saturation work in One screen mode (#988).** In Off-TV Play (One screen mode, the default on
  Android) the two Graphics sliders had no effect: they were applied to the TV's hidden "playing on the GamePad"
  screen, not to the game picture shown. That picture now gets them too, before its HUD (both renderers). The TV
  picture is unchanged.
- **Frame interpolation: the camera stays smooth against walls.** Above 30 fps the camera moved in 30 Hz steps while
  a wall or the room's corners pushed it (most of the time indoors): the frames between two game steps were drawn at
  the nearer of the two distances, or not blended at all. A camera that keeps swinging in or out along walls is now
  blended like any other; a sudden pull-in (a free camera hitting a wall, a new obstacle) still is not.
- **Leaving a submarine after loading a save state no longer stops the game.** A save state keeps the stage, room and
  Link, not which ship you came in from, so after loading one inside a submarine the ladder out found no ship to put
  Link beside and the game stopped with its own assertion (`ikada_data != (0)`). Each submarine is one room of its
  stage and never moves, so the way out now comes from that room: you leave beside the submarine you are in.
- **The setup and launcher window fits small screens** (#1026). On a Steam Deck (1280x800, more so with desktop
  scaling) the window was larger than the screen and its page had no scrollbar, so Update and Play were out of reach
  unless the window was resized. The page now scrolls (scrollbar, mouse wheel, and a controller moves between the
  buttons), the buttons stay at the bottom (Play and Update to this release are there now), and the window opens
  no larger than the screen.
- **A Metal-only build (`-DWWHD_RENDERER=METAL`) compiles again** (#1053).

## v0.6.2

An update to v0.6.1: true 90 fps game logic in the decomp version, the game's sound with its highs back (the audio chip's own sample-rate conversion), the Boomerang's item modes for mods, live rooms and marks in the mod editor, and fixes for setup on Android and Windows (#997, #999, #1001).

### New
- **Mod editor: marks.** In test mode, F9 (or holding a finger in the GamePad picture's top-right corner) saves a mark:
  a note on the spot you see, with the stage, room, Link's place, the camera and a picture. Marks also keep the time
  of day, the weather and the switches. `check_marks` puts the camera back at each mark, compares it with the
  accepted picture and makes a sheet; marks on other stages are checked in a background game (#985, #986).
- **Mod editor: a background game for agents.** A second, hidden game an MCP client can drive with its own MCP
  interface (warp, camera, pictures) while you play; it starts ahead when a mod with marks is opened (#990).
- **Mods: item modes.** A mod can give the Boomerang a mode of its own, switched like the Hero's Bow's arrows: while
  aiming, ZR says "Switch" and switches, and the icon on the buttons and in the item menu shows the mode (the game's
  icon tinted, the mod's picture over it). The mode is an item with `"mode_of"`: owning it unlocks it, it never fills the
  bag (docs/mod-sdk-v2.md "Item modes").
- **Mods: streaming from the mod's own package.** `wwhd_asset_read(path, offset, buffer, size)` reads part of a file in
  the mod's own `assets/` folder (`.rmc` files for now), at most 1 MiB per call, as the game streams its music from
  disc: a mod's music no longer has to fit in its module. Only the calling mod's package is read; folders, `..` and
  links are refused; the files being streamed stay open between calls (docs/mod-sdk-v2.md "Streaming from your
  package").
- **90 fps true logic (decomp version).** **Graphics › Frame rate › 90 fps (true logic)**: the game logic runs 90
  steps a second, three per 30 Hz frame, so every drawn frame is a step of its own. It needs what 90 fps needs (a 90 or
  180 Hz display, or variable refresh); elsewhere it runs as 60 fps true logic. Values the game counts in steps (an
  effect's age, a timer) now end each frame exactly on the 30 Hz game's value at any number of steps, not only at 2
  and 4 (1/3 of a frame is not exact in the computer's numbers).
- **Mod stages: a light layer that moves with the water.** An extra material marked `"with_water": true` (a light
  layer, foam or reflections drawn on a room's water) now drains and fills with the room's moving water; before, only
  the kit's water layer moved and such a layer stayed hanging at the old level.
- **Mod stages: blended extra materials show in every model of a room.** A blended (`"add"` / `"alpha"`) copy showed
  only in a room's model 0: in model 1 (the kit's water layer) or model 2 (`with_water`) the water was drawn over it,
  because the game draws a room's translucent surfaces in the reverse of the order they are handed in. The blended copies
  now come first in their model, and a mod stage room hands in models 2 and 3 before model 1, as the game itself does in
  Omori.
- **Mod editor: live rooms.** In test mode a mod stage's room changes while you play it: save a room's model (or a
  picture, or the manifest) and within about two seconds the room is built again and swapped into the running game,
  without a restart or a warp, the way the game itself swaps rooms. Link is never left without a floor: standing in
  the room he is set on its new floor, or the swap waits until he has left it; the other rooms' actors and the camera
  stay. `reload_room` with a room does the same on request, and `rebuild_stage` now swaps the changed rooms in
  instead of loading the stage again ([Live rooms](docs/mod-stages.md#live-rooms)).
- **Faster stage builds:** a room's model is read about a third faster (the same bytes as before).

### Fixed
- **Android: building the decomp version no longer stops with "not available on Android"** (#1021). Its first step
  makes an image of your game with a small Python tool, started through a few lines of `python -c`; the app runs the
  setup's Python tools inside itself, but not that form, so it tried to start the app's Python as a program and stopped.
  It now runs that form inside the app too, the source listing for shared build folders lists the files itself when
  there is no git, and a program the app cannot run is named first in the message, with the tool that asked for it.
- **True logic at 60, 90 or 120 fps (decomp version): the Telescope's "B Back" no longer flickers** (#1019). With a
  controller's own button look (Xbox, PlayStation) and B on its own button, the prompt jumped between its place and the
  place of the button it is bound to on every frame. A lone prompt now stays where the game draws it on every frame.
- **Android: making a randomized game works again** (#1011). The translation stopped with "unexpected subprocess requested
  by translation": the app took only the plain and code-mod translator commands, not the randomized game's (and the
  decomp release's) extra arguments. They are now checked by their parts.
- **The game's sound has its highs back.** The port mixed every voice with a straight line between two samples and
  went from 32 to 48 kHz the same way, which took 1-3.5 dB off at 6-14 kHz and mirrored the highs above 16 kHz (a
  gritty top). It now uses the audio DSP's own 4-tap polyphase conversion and a filtered 32->48 kHz step (#995).
- **A mod character's face no longer goes blank for a few frames** when a cutscene switches its face (eyes, brows,
  mouth): face joints switch at once, as the game swaps NPC faces, while the body still blends (#993).
- **Mods: an item mode is on as soon as it is unlocked.** The first time a mod's Boomerang mode is unlocked in a save
  (from its chest, or an old save's item converted), the Boomerang changes to it; ZR still switches, and the player's later
  choice stands. Before, a converted save stayed in the normal mode (the Rime Observatory's frost was off at Ophion).
- **Android: the decomp version builds again (#1001).** Choosing it stopped with "absolute executable path required": since
  #837 setup starts its Python tools as `python -X utf8 tool.py`, which the app did not recognize as its own in-process
  tools, so it tried to start the app's Python as a program. They run in the app again.
- **Android setup no longer starts over endlessly** (#999). When Android (or a phone maker's battery saver, as on
  MIUI) ended setup's process, setup restarted the interrupted step from its start without a word, again and again.
  Now it notices each end and logs it with Android's reason; after an end while compiling it compiles with one process
  (less memory); after three ends in the same step it stops and says what to do (Continue tries again). Setup keeps
  its own log, and **Share log** in the setup app shares it.
- **Windows setup: switching to the decomp version no longer stops with "the compiler (llvm-mingw) has no
  bin/libLLVM-*.dll"** (#997). Setup now checks the compiler folder it downloaded before using it; when a file it needs
  is missing (most often moved to quarantine by an antivirus program after the compiler was unpacked), it says so and
  gets the compiler again. A compiler folder given with `WWHD_TOOLCHAIN_DIR` that lacks one is refused with the file named.
  The reported case had another cause: an install folder with `[ ]` in its name ("D:\\[Recomps]\\...") made the decomp
  build's search for the LLVM library read `[Recomps]` as a pattern, so it found nothing although the file was there.
  That search, and the decomp build's other file searches below the install folder, now take the folder's name as it is.
  The declaration table's check of the decompiled calls had the same blind spot: below such a folder it found none of
  the runtime's built-in functions and went on without an error, treating every one as reading all its arguments. It
  now finds them there, and stops with the folder named when it finds none.
- **Mods: a data searchlight stays lit in cutscenes.** It went dark while any event or demo ran (an island's arrival
  scene showed its lamps out). The Forsaken Fortress's searchlights shine and sweep through its cutscenes; a mod's now
  does too, and only stops looking for Link while the scene runs.
- **Story Notebook: a long mod name on a quest's page.** The "From" line ran the name into the step markers and the
  "Step n of m" label (a 39-letter name made the line unreadable). The markers and the label now have a line of their
  own under the name, so the name gets the whole width; only a name longer than that is cut. A tracked step with no
  place on the chart says so beside its place's name, as the page's text promised.
- **Mods: a data searchlight that finds Link now holds on him.** It kept sweeping its path through the catch and no
  alarm sounded. Now it does what the Forsaken Fortress's searchlight does: it stops, turns to Link and follows him
  while he runs, and the alarm sounds, before the catch. Its lamp also turns toward its path the fortress's way (eased,
  rounding the corners) instead of jumping to the point. Its beam now stops at the first wall, floor or roof in its way
  and the spot lies there, and Link is found anywhere in the beam (the fortress's 4.6 m catch capsule from the lamp to
  the spot) rather than only around a spot at its path's height: a wall that stops the beam hides him, and standing
  still in a barrel hides him, as the docs said.

## v0.6.1

A small update to v0.6.0 for mods: room for larger quest mods, and an enemy's own health and speed.

### New
- **Mods: an enemy's own health and speed** (#968). A native ReDead, Bokoblin, Moblin, Darknut, ChuChu or Keese (SDK v3 and
  a mod stage's) takes `"health"` (the game's units) and `"speed"` (a factor on the distance it covers) over the game's
  own values; the game's create still sets its own first. In the editor's Inspector, `set_actor` and `place_in_stage`.
  (`docs/mod-sdk-v3.md`, "Enemy health and speed".)

### Changed
- **Mods: larger packages.** A package now declares up to 32 models, 128 actors and 32 scenes (were 16, 64 and 16), for
  a mod such as the merged sky island and Rime Observatory (22 models, 76 actors, 13 scenes). The enabled mods together
  keep the 128-actor ceiling, and each package's models stay within its 48 MiB model budget. (`docs/mod-sdk-v3.md`.)

## v0.6.0

### Thanks

Thanks to everyone who sent code for this release:
- @itsarahtonin: lighting at higher resolutions and fractional scales (#632, #749), the shadow blur without halos
  (#702, #803), and GameCube prompts that look like the GameCube release's HUD (#751).
- @keton: prompts that keep their look with Jump anywhere (#636), HUD placement for a narrower aspect ratio (#637), and
  the controller's face layout for guest mods (#693).
- @mobby45: the per-mod "Trust rebuilds" switch (#840), Beedle's Rock Spire shop in the randomizer (#865), and the
  Tingle Bottle message (#868).
- @radialmonster: the decomp version's Windows tools and source pin (#679, #680), a Vulkan depth-copy fix (#716),
  40 unused functions removed (#719), and loading a portable state from the title screen (#738).
- @Pyronewbic: the Linux decomp version's in-game rebuild no longer overwrites the running game's libSDL3 (#918).

And thanks to everyone who reported bugs, tested development builds and sent logs.

### Highlight

- **The decomp version: Wind Waker HD built from its decompiled source.** Next to the recompiled version, setup can
  now build the game from the public, verified decompilation of *The Wind Waker HD*
  ([ZeldaWWHDDecomp/wwhd](https://github.com/ZeldaWWHDDecomp/wwhd)): every decompiled game function, 22,705 of
  them, runs as compiled C++ source instead of code translated from the game. In setup, choose **Decomp version**
  under "Which version of the game to build" (macOS, Windows, Linux including the Steam Deck, and Android; it needs
  the USA game); a repair or update keeps your choice, and running setup again switches back. It plays
  the same game: in our test routes its game state matches the recompiled version's step by step. Your own copy of
  the game is still needed, as before: the decompiled source contains none of the game's code or data, and the parts
  the decompilation doesn't cover are recompiled from your copy when setup runs. The recompiled version stays the
  default. Details: [docs/decomp-build.md](docs/decomp-build.md).
- **True 60 fps game logic (decomp version)** (#633). The decomp version can now run the game's logic at a true 60 or 120 steps a second instead of drawing in-between pictures of 30 Hz
  frames: **Graphics › Frame rate › 60 fps (true logic)** or **120 fps (true logic, experimental)**. Link, enemies,
  the camera, effects and sound run on every step, and the game stays exactly on the 30 Hz game's path: on 36 test
  routes (short scenes, Link's moves, four event scenes and three long play-throughs) the game state matches the
  30 Hz game frame for frame at both rates. Off by default; a change applies at the next frame and is saved
  (`WWHD_T60_STEPS` overrides it at start). The performance overlay shows a "True logic" line while it runs. The
  recompiled (standard) version is unchanged; its 60 and 120 fps stay frame interpolation.

### New
- **Mod stages: the game's collision attributes on a material.** A room's `surfaces` gives a ground-model material's
  triangles the codes Nintendo's rooms carry: a wall or roof edge Link doesn't grab (`"wall": "no_grab"`, the game's
  wall code 2), climbing and ladder walls, abysses, what passes through (the camera, arrows, bombs, ...), no
  shadows, and the special and material-sound codes. In the editor under a room's Surfaces, and with
  `set_stage_field rooms/<n>/surfaces/<material>`.
- **Mods: data searchlights closer to the fortress's.** Their light fades in and out as the fortress's lamps do (13
  steps), their glass can glow with it (`"glass"`), they go out while an event or a demo runs and for a calm second
  after (`"searchlights": true` on a demo keeps them), the beam is put away while the camera is inside it, `"hours"`
  takes a mod's own `{from, to}`, and code and the editor read their state (`wwhd_searchlight_state`,
  `searchlight_state`). (`docs/mod-sdk-v3.md`, "Searchlights of your own".)
- **Demos: Link's face and gaze.** A demo changes Link's face while his clip plays on (`faces`: his cutscene face, one
  of his own player faces by number, or his own again), and his head and eyes turn to an actor or a place also during
  his clips (`look_at` with a `position`), with the game's own head code. In the editor and MCP (`add_demo_event`
  `faces`, `demo_choices` `link_faces`). (`docs/mod-sdk-v3.md`, demo Link.)
- **Demos: the room's own characters.** A demo actor `"resident": "Ah"` takes over the room's Ho Ho (or a Rito, a
  villager) as he stands, as the game's demos drive their characters: his place, angles and clips (his own or a
  `game_clips` copy's, AhM's `arms_out`) on his own model, no second one; afterwards he goes back to his routine from
  the demo's last pose. In the editor and MCP (`add_demo_actor` `resident`). (`docs/mod-sdk-v3.md`, demo actors.)
- **Scenes: the game's own music.** A scene's music step can start a game track by name (`"bgm": "MBOSS"`) and fade
  the game's music out, as the game's events do, without code. `list_game_music` lists the tracks.
  (`docs/mod-sdk-v3.md`, scene music.)
- **Mods: models that move on a switch.** A mod model in a mod stage can move while a switch of the stage is on and
  back when it is off (`"switch_move"`: the court's bars that rise for a fight, a grate, a bridge), with its collision
  and a game sound, as the game's gates move. In the world editor and MCP (`set_actor` `switch_move`).
  (`docs/mod-sdk-v3.md`, "Models that move on a switch".)
- **Mod stages: checkpoints.** Once Link has stood in a stage's checkpoint, a fall brings him back there, as the
  game's doors move his restart point (`"checkpoints"`, `place_in_stage` `checkpoint`). (`docs/mod-stages.md`,
  "Checkpoints".)
- **Mods: a searchlight's head turns, its body stays.** A data searchlight can turn only a bone of its model (`"head"`),
  as the fortress's lamp turns its head. (`docs/mod-sdk-v3.md`, "Searchlights of your own".)
- **Demos: actors that move through a message.** A demo actor with `"moves_through_hold": true` keeps moving along
  its tracks while a demo message waits for the press (the camera and the others wait). In the editor and MCP
  (`edit_demo_actor`). (`docs/mod-sdk-v3.md`, demo messages.)
- **Mods: searchlights of your own, from data.** A mod lamp can work as the Forsaken Fortress's searchlight with no
  code (`"searchlight"`): its spot sweeps a path at the game's pace, the lamp turns to it, the game's light lights it,
  a beam model of yours stretches from the lens to it, and Link found in it is caught as in the fortress and sent to
  a place, by night only, put out by a switch (an operator's defeat) or a flag. Check warns when a lamp's beam is cut
  by its own tower or parapet. A skinned model's materials can glow (`import_model` and the new
  `set_model_materials`). (`docs/mod-sdk-v3.md`, "Searchlights of your own".)
- **World editor: a scene's camera from Blender, and many keys at once.** `import_demo_camera` takes a camera
  animated in Blender (a `.glb` with the camera and its animation) into a demo step: its moves become the scene
  camera's keys and its lens the field of view. `set_demo_keys` sets many keys of many lanes in one call and one undo
  step. Both are MCP commands. (`docs/mod-editor.md`, demo commands.)
- **Mod stages: enemies by day and by night.** An enemy, a pot, a piece of the puzzle kit or a decoration can be in a
  stage only by day or only by night (`"time": "day"` or `"night"`), through the game's own day and night layers, as
  its islands have their night guards. In the world editor and MCP (`place_in_stage` `time`); Check warns about a
  switch that waits for enemies that aren't there half the day. (`docs/mod-stages.md`, "Day and night".)
- **Mod stages: defeated enemies set a switch, alone or as a group.** Every enemy of a stage can set a switch when
  it is defeated (`"sets"`): an Armos, ChuChu, Keese or Peahat too, which have no defeat switch in the game, through
  the game's own "all enemies defeated" actor waiting for that one enemy. The new `enemies_dead_switch` is that actor:
  it sets its switch when its room's enemies are defeated, or with `"group"` only the enemies of that group, so a
  fight's foes can share a room with others that don't count. An earth shutter can wait for a group too
  (`"opens_when_enemies_dead": "court"`). In the world editor and MCP (`place_in_stage`); Check reports a group no
  enemy is in. (`docs/mod-stages.md`, "Defeated enemies set a switch".)
- **Mods: the game's own smoke, flames, fire and sparks, kept going.** A mod actor or world object can keep one of
  the game's particle effects going at a point of its own (`"emitter"`: smoke, torch-flame, fire or sparks, with a
  rate, scale, direction and alpha), the way the game keeps its lamps burning: a chimney that smokes, a forge
  that sparks. It is in the world editor and MCP (`set_actor` `emitter`).
- **Mod stages: a bokoblin's defeat sets a switch.** A stage's bokoblin or darknut can turn on a switch of the stage
  when it is defeated (`"sets"`, the enemy's own death switch), and it stays defeated; a bokoblin can also run a
  quest's `then` like a darknut.
- **World editor: a scene preview can be answered over MCP.** `answer_scene` presses on where a previewed scene waits
  for the player (a line, a demo's message) and answers a choice by its option, and `scene_state` says the step's
  kind and a choice's options.
- **World editor: play a build through over MCP.** An MCP client can now play as a player would: `press` (the
  game's buttons and stick, also on the title screen and at messages and choices), `walk_to` (Link walks to a
  point), `give_item` (an item the game's own way) and `defeat_enemies` (the room's enemies die the light arrow's
  death, with their drops and death switches, so an enemies-dead shutter opens). `read_state` reports the walk and
  the defeat.
- **Mods: a mod lamp catches Link as the Forsaken Fortress's searchlight does.** `wwhd_search_find` plays the
  fortress's own catch (its event and camera, Link turning to the light, the alarm stopping) and sends Link to the
  mod's place; a mod stage gets the catch events with `"search_events": true`.
- **Mods: a mod model's draw distance.** A mod actor or world object can say how far away it is still drawn with
  `"cull_far"` (the game's own cull distance, which it raises for its windmill and its ferris wheel), so cloud banks
  and beacons seen from far no longer pop in as the camera closes in. Animated mod actors, such as a creature in a
  cutscene, are now drawn farther by default. It is in the world editor and MCP (`set_actor` `cull_far`).

- **Controls: Menu confirm and Menu back** (#858). Two new bindings on Settings › Controls › Bindings set the
  buttons that confirm and go back in menus, separately from the A and B that Link uses in play. They cover the title
  and file select, the pause and item menus, talks and choices, and the Settings overlay. For example, put the sword
  on Y and still confirm with the bottom button and go back with the right one. The button pictures in menus follow
  them. Unbound by default: the menus use A and B as before. (`docs/controller-input.md`, "Menu confirm and Menu back".)
- **Mod demos: coloured fades.** A demo's `fade_out` and `fade_in` take a `color` ([red, green, blue], 0 to 1): a
  flight can pass through white clouds instead of black across a stage change; the colour stays on the screen through
  the change and the next demo fades in from it. (`docs/mod-sdk-v3.md`, "Fades and stage changes".)
- **Mods: scale from code.** `wwhd_actor_set_scale(handle, x, y, z)` stretches a mod model each step, up to 25.5 on
  each axis, for a searchlight beam that reaches a moving spot or anything that grows and shrinks. Actors whose bodies
  follow their declared size (world objects, enemies, carried props, grapple points) refuse it and say why in the log.
  (`docs/mod-sdk-v3.md`, "Scale from code".)

- **Mod demos: doors.** A demo can open and close a room's stone shutter door at a frame (`doors`), its bars too, as
  the game moves them; the door's lock and the player's way through are as they were when the demo ends.
  (`docs/mod-sdk-v3.md`, "Doors".)
- **Mod demos: hide a room actor.** A demo can leave a room's own actor out of the picture (`"hidden": true`) or show
  it only from or until a frame (`show` track), without changing it; it stays hidden between two demos of a scene and is
  back when the scene ends. (`docs/mod-sdk-v3.md`,
  "Hiding a room actor".)
- **Mod demos and scenes: shouts.** A demo message, a `say` line or a choice's question can be shown bigger or
  smaller, as the game's own shouts are: `{big}`, `{huge}`, `{small}` or `{size:N}` in the text, `{/}` back to the
  normal size. (`docs/mod-sdk-v3.md`, "Shouts and asides".)
- **Mod scenes: the camera's field of view and a target that follows smoothly** (#931). A `camera`, `camera_path` or
  `camera_follow` step can set the camera's view angle (`fovy`, 5 to 120 degrees), as the game's demo cameras do, for a
  wide shot or a close-up. A camera aimed at a moving actor can ease after it (`target_ease`, the part of the way it
  moves each step, the game's own easing) instead of being fixed on it; with `target_joint` it eases after that bone.
  Both are in the world editor and MCP (`edit_scene_step`). (`docs/mod-sdk-v3.md`, "Scenes".)
- **Mod scenes: a branch by a switch or a flag** (#932). A scene's `branch` step goes on at one of two steps (`on`,
  `off`) depending on a stage switch of the mod stage Link is in or on a mod flag, with no box for the player: a staged
  shot can pick its side from where Link stands, and a mod's code can choose by setting the switch or flag before
  `wwhd_scene_play`. In the world editor and MCP, `add_scene_step` `branch` brings its two steps.
  (`docs/mod-sdk-v3.md`, "Scenes".)
- **Mods: the game's wall lamp lights its spot** (#933). A placed game object, such as the game's own wall lamp
  (`game:lamp`), can light a disc on the ground from data (`"light_spot"`) as a mod lamp does, turned with the object.
  It is in the world editor and MCP (`set_actor` `light_spot`). (`docs/mod-sdk-v3.md`, "Light spots".)
- **Mods: "Trust rebuilds (developer mode)" for guest mod authors** (#838). On a local guest mod's page (Details), a
  switch keeps the player's confirmation when the mod's files change, so an author rebuilding their own mod isn't asked
  at every build. A change that widens what the mod may do (dependencies, setup tools, kind, guest API, heap, a save
  profile claim, a permission) still asks; catalogue installs never qualify; the log notes each trusted rebuild and
  the Mods list shows the switch is on. Deleting a mod's folder by hand now forgets its confirmation too.
- **Mod models up to Nintendo's own largest** (`"detail": "high"`): 24,576 vertices and 16,384 triangles (was 8,192 and
  12,288), textures up to 2,048 × 2,048 (was 1,024) and 23 MiB of compressed textures per model (was 5), as the game's own
  set pieces, bosses and figurines have. Static models can now be detailed too: their textures are stored compressed with
  smaller copies, as a skinned model's. A mod's models may take 48 MiB of the game's heap together (was 16), a room's 64
  (was 32), a detailed model 32 (was 8); the reserve the game keeps free before each load is unchanged, so a model that
  doesn't fit where it stands is refused with a line in the log. A model's GLB may be up to 64 MiB (was 8).
- **Mod stages: rooms as full as Nintendo's.** A room's ground model may draw 40,000 triangles (was 20,000; Hyrule Castle
  has 34,584); collision stays at 20,000, so a room with more visible triangles has a `_col` mesh of its own. A room holds
  474 points of actors (was 64; Outset places 474 actors). What a room can really hold is now checked against what the
  game has: the actors of the rooms loaded together must fit its actor heap (8.5 of its 10 MiB) and its tables of bodies,
  attack shapes, targets, colliders, collision models and lights, each kind with its measured share; a stage that doesn't
  is refused and says what is over. Before, only a warning above 224 points said so, and a full heap crashed the game.
  SDK v3 actors keep their 64 points a room.
- **Mod creatures: up to 80 bones** in a skinned model (was 64; Gohdan has 73). The game's skinning shaders declare a
  table of 64 matrices, but the game hands them the model's whole table and the port's shaders read all of it: Gohdan's 70
  skinning matrices draw that way, and so does an 80-bone creature (tested on macOS).
- **Mod stages: rooms with Nintendo's number of materials.** A room may have 64 extra materials (was 8) with 64 pictures
  of their own (was 8); the Earth Temple has 57. An extra material can be drawn blended (`"blend": "alpha"`, a veil or a
  window) or as added light (`"blend": "add"`, a glow), up to 30 a room as at Windfall, and can play another kit material's
  texture animation (`"moves_like"`: the lava's flow on a floor of its own), up to 8 a room. Packed pictures may be up to
  4096 x 4096 (was 1024), 16 MiB of them a room.
- **Mod stages: a light direction for each room.** A room's light (its own, a named one or the stage's) can say where
  the room's main light comes from (`light_from`), how strong it is (`light_power`), the two numbers the HD game reads
  beside it (`light_hd`), its colour (`light_tint`) and how much it wavers (`light_flicker`): the room file's light vector,
  which a mod room took from its kit room until now. 239 of Nintendo's 414 rooms have one.
- **Mod demos: a model's eyes.** A demo's model actor can play one of its archive's texture pattern animations (`btp`:
  Ho Ho's blink), so a game character's model blinks as the game's own does. (`docs/mod-sdk-v3.md`, "Own clips on a
  game character".)
- **Mod demos: own clips on a game character.** A package can bring its own animations for a game character (a
  `game_clips` model: a `.glb` of clips on the character's joints) and play them on the game's own model in a demo. The
  port makes a renamed copy of the character's archive from your own game files with the clips added (Ho Ho's `Ah`
  becomes `AhM`); the game's own archive stays untouched. (`docs/mod-sdk-v3.md`, "Own clips on a game character".)
- **Mod stages: coloured lights.** A room's `"point_lights"` light the room and the actors near them in a colour of
  their own, with a reach, a flicker and, if wanted, only at night, as the game's lanterns do. Up to 16 a room.
- **Mod stages: flowing water and other moving pictures.** A room's extra material can scroll its picture on its own
  (`"scroll": {"u", "v"}`, repeats a second) with an optional sway (`"wobble"`), as the game's lava and waterfalls move:
  the port writes the material a texture animation of its own. Up to 8 a room.
- **Mod tools: a game character's skeleton for authoring.** `tools/story_mods/game_skeleton.py` exports a game
  model's joints (names, hierarchy, bind pose) and a clip's first frame from your own game files as a local glTF, to
  author your own clips for that character. The file stays on your computer (its name must say PRIVATE, never inside a
  package). (`docs/mod-sdk-v3.md`, "A game character's skeleton".)
- **Mod demos: music at a demo frame.** A demo's `music` starts or stops a package's music cue at a frame of the
  demo, through the package's music hook as a scene's music step, so a cue can begin in the middle of a demo (right
  after a message) without splitting it. (`docs/mod-sdk-v3.md`, scene music.)
- **Mod demos: the camera shakes.** A demo's `shakes` shake the camera and rumble the controller with the game's
  own earthquake and impact patterns: a single jolt at a frame, or a quake that lasts a number of frames, strength
  1 to 8, with or without the rumble. (`docs/mod-sdk-v3.md`, "Shakes".)
- **Mod models: soft glows, beams and light.** A mod model's material with glTF `alphaMode` `BLEND` is now drawn like the
  game's own glows: its texture's alpha blends it over what is behind (soft edges, a fading beam), and
  `"extras": {"blend": "add"}` adds its light, as the game's lantern light and auras do. Before, only cut-out alpha was
  possible. (`docs/mod-sdk-v3.md`, "Soft glows, beams and light spots".)
- **Mod demos and scenes: a line's voice.** A demo message or a `say` step may name the voice its box opens with, from
  the game's own characters (Aryll's "Hoy!", Grandma, Komali, Makar, Beedle, Ho Ho's "Ho ho!", ...) or any clip a game
  message uses by number; without it the box is silent. (`docs/mod-sdk-v3.md`, "A line's voice".)
- **Mods: text in the game's own font.** A code mod can draw its text on the screen in the font of the game's talks or menus
  instead of the port's, so a boss's name card looks like the game's own. The letters come from your own game, in its language.
  Existing mods look the same. (`docs/mod-sdk-v2.md`, "Text in the game's font".)
- **Mod stages: pictures in an eighth of the memory.** A mod's dungeon can store its own pictures the way the game stores its
  own (`"packed_textures"`, for a whole room or single pictures), so a hub with many rooms has space for more and larger ones.
  The port packs them carefully when it builds the stage, says what each one gained and lost, and names those where the
  difference can show. Without the setting nothing changes. (`docs/mod-stages.md`, "Packed pictures".)
- **Mod stages: a colour for a room's water.** The light of a mod's room has a new field, `"water_colour"`. With a solid sheet
  under the clear surface, water that drains on a switch is blue and sinks as one, instead of a milky grey or the blue staying behind on
  the floor. Without the field nothing changes. (`docs/mod-stages.md`, "A colour for the water".)
- **Mod stages: pots that hold something.** A pot of a mod's dungeon was always empty. `"drops"` fills it: `random` takes the
  game's own table, which gives hearts when Link is weak, `supplies` its mix with arrows, bombs and magic, and `heart`, `rupee`,
  `magic`, `arrows` and `bombs` always give that. It also works for jars, barrels, skulls, buckets, stools, rocks, crates and
  stone pillars, and the world editor has it next to the pot. Existing packages are unchanged.
  (`docs/mod-stages.md`, "What pots hold".)
- **Mod stages: new pictures for misty and glowing materials.** A room's `textures` and `extra_materials` can now give your own
  picture to the grey textures of the game's blended and scrolling materials too (drifting mist, glows, falling snow), not only to
  colour textures. (`docs/mod-stages.md`, "New pictures for kit textures".)
- **Mod creatures: 64 clips, and clips driven by code.** A skinned model of a mod (SDK v3) held 8 animation clips; it
  now holds 64. A code mod can play a clip with its own blend time, at any speed, backwards, from any frame or over again
  (`wwhd_actor_play`), and ask when a clip has ended or reached a frame, for sounds and hits
  (`wwhd_actor_clip_get`, `wwhd_actor_clip_passed`). Existing packages are unchanged. (`docs/mod-sdk-v3.md`,
  "Clips from code"; example `sdk-v3-rich-creature`.)
- **Mod creatures: detailed models, and materials that glow and change.** A skinned model of a mod can be declared with
  `"detail": "high"`: textures up to 1024 × 1024 in the game's own compressed format with smaller copies for the distance
  (4 MiB a model instead of 1 MiB uncompressed) and twice the vertices. Code mods can change the materials of each
  actor while the game runs: their colour, how much they glow, their texture (a closed eye, a cracked gem) and whether
  they are drawn at all, for armour that breaks off. Existing models look the same.
  (`docs/mod-sdk-v3.md`, "Detailed models".)
- **Mod creatures: bones moved by code.** A code mod can turn, move and scale the bones of its own creatures every step, on
  top of the playing clip or instead of it (`wwhd_actor_pose`): a neck that follows Link, a lantern that swings, a serpent
  whose whole body follows its head through the room. Hit zones, shadow and the pictures in between at 60 fps and more
  follow, and things can ride on a bone (`wwhd_actor_bone_matrix` and the new `posed` callback).
  (`docs/mod-sdk-v3.md`, "Bones from code"; example `sdk-v3-rich-creature`.)
- **Boss bodies: bites and frozen poses.** The hit zones of a mod's creature can hurt Link too, for as long as the mod says
  (`wwhd_actor_attack_zones`), and the mod learns when one touched him or his shield stopped it. A creature can freeze in the
  pose it is in, or with any of its clips, and the frost can come in slowly (`wwhd_actor_freeze_as`). (`docs/mod-sdk-v3.md`,
  "Boss bodies".)
- **Mod creatures: up to 64 bones** in a skinned model instead of 32, as many as the game's own shaders take.
- **Mods: more actors in a room.** A room of a mod stage, and a room mods add actors to, held 16 actors whatever they
  were. It now has 64 points: a pot, switch or platform takes 1, a torch or a small enemy such as a ChuChu or Keese 2, a
  Bokoblin, Darknut or Wizzrobe 4. So a room holds up to 64 pots, 32 ChuChus or 16 Darknuts, or a mix, and a mod
  stage's 24 decorations on top. The numbers are measured: Nintendo's dungeon rooms place 19 actors in the middle and 72 at
  most, and a typical full room costs less CPU time than the fullest of those. Packages made for 16 actors keep working. A package over the limit is
  refused with what its points went on, and Check warns when the rooms loaded together have more than 224 points (too
  many actors at once crash the game). (`docs/mod-stages.md`, "How many actors a room holds".)
- **Mod stages: a crystal switch can show what it does.** A `crystal_switch` takes an optional `camera` (`position`,
  `target`, `seconds`), as the gates do: the first time the crystal is struck the camera moves there, the crystal
  turns on in the picture (a locked chest opens up, say), and the camera returns to Link. The crystal's own time starts
  only then, so a short time isn't used up by the shot. It plays once per save, whatever strikes the crystal and from
  any distance. Crystals without `camera` stay as they were. (`docs/mod-stages.md`, "A crystal switch's camera shot".)
- **Mod stages: scenes in your own stage.** A package scene's room or area trigger can name one of the package's
  own mod stages (`"stage": "stage:<stage id>"`), as its actors and room paths already can: an intro camera
  when Link enters a room of your dungeon, say.
- **Mod actors: boss bodies (ride, hit zones, freeze).** A code mod's own actor (SDK v3) can declare a `body`:
  - a collision box, cylinder or sphere on its root or on one bone. It follows the actor every step, so Link can
    stand on it and ride along while the code moves the actor;
  - up to 8 hit spheres on bones (weak points). Each hit tells the mod's `on_hit` which zone was hit and with what:
    sword, boomerang, arrow, bomb, hookshot, hammer or grappling hook, the ice bit included;
  - a freeze call (`wwhd_actor_freeze`). It stops the actor's motion and animation, tints it frost blue and can make
    its ride surface solid only while it is frozen.

  A body marked `shared` also tells other mods (`wwhd_actor_zone_listen`), and they may freeze it: the Rime
  Boomerang can freeze a boss it doesn't own. (`docs/mod-sdk-v3.md`, "Boss bodies".)

- **Sharpening (CAS) and Vivid colours** (#746, thanks @joonkimdmd and @xXSabrewulfXx). Settings › Graphics has
  **Sharpening (CAS)**, AMD's contrast-adaptive sharpening (0–100 %, off by default): crisper detail at any
  internal resolution, without halos. **Colour saturation** (0–200 %, 100 % the original) has a **Vivid** button
  (130 %) that boosts pale colours more than strong ones and never clips. Both work on the 3D picture after FXAA
  and before the HUD, so the HUD and text stay as they are, on Metal and Vulkan, in SDR and HDR, and with frame
  interpolation and generated frames (every shown frame is sharpened once). Also in the item menu's settings
  page and the macOS Graphics menu; saved, `WWHD_SHARPEN` / `WWHD_VIBRANCE` override them at start.
- **Code mods: a boss camera.** `wwhd_actor_camera_frame` switches the camera to one of the game's camera types
  for as long as a code mod asks for it each step, as Nintendo's bosses do: its boss types (`"WindBoss"`,
  `"Boss01"`, …) follow Link from further away with the mod's own actor as the target, and `WWHD_CAMERA_LOCK` adds
  the forced lock-on that keeps Link and the actor in view. The camera looks at a point of the model the mod
  chooses (a head, a weak spot).
- **Minimal HUD: the button icons fade too, and a Show HUD shortcut** (#453, thanks @MayflyAU and @xXSabrewulfXx).
  Like the Ocarina of Time remake's "Pro" HUD and kinder to OLED screens: **Display › Screen (HUD) › Minimal HUD**
  turns on all the HUD fades at once (hearts, rupees, magic meter and, new, the button icons). The new **Buttons only
  when needed** fades the button cluster (A, B, X, Y, R and ZR with their action words) and the d-pad's icons while
  nothing calls for them; they come back while an enemy is locked on or an item is in hand, for 4 seconds after an
  item is set on X, Y or R, and when a button shows a new action such as Open, Speak or Climb (for 4 seconds, or
  until the action goes away). The everyday words (Roll while running, Crouch, the sword) don't count, and the
  game's own prompt at the bottom of the screen ("A Open") always shows. Menus, talks and scenes show the HUD as
  usual. A new shortcut, **Show HUD** (Settings › Shortcuts, unbound by default; D-pad Down suits it, the
  right-stick click is the game's first person), brings everything back for 5 seconds. In the settings overlay, the
  item menu's settings page and the macOS Graphics menu (Screen (HUD)); all off by default; `WWHD_HUD_FADE=minimal`
  for a run.

- **Mod stages: camera zones.** A room's `cameras` gives a box of its floor a camera of its own while Link stands in
  it, as Nintendo's dungeons handle tight places: a `fixed` shot (an eye and a target), a `look_at_link` eye or a
  `path` of eyes that follows Link from eye to eye (a spiral stair or a shaft), the game's `tower` camera, or one of its
  closer `follow` cameras (`corridor`, `small_room`, `down`, ...). It is the game's own camera data (the room's camera
  list and arrows, and the floor's camera entries), so the game's camera does the rest. Fixed cameras keep Link's
  heading across a cut while the stick is held, as in the game; `"stick_follows_camera": true` lets the stick follow
  the camera instead, so a steady stick takes Link round and down a spiral stair. Check reports a zone without floor,
  overlapping zones and path eyes outside their box; the editor draws the zones and their eyes with move handles.
  (`docs/mod-stages.md`, "Camera zones".)
- **Mod stages: push blocks of any size, with pictures of your own.** The crate, the black block, the golden block
  and the new mossy stone block can be sized in a mod stage: `scale` (0.4 to 2), or `width_m` (0.6 to 3) and
  `height_m` (0.35 to 3) apart, so a dungeon can have small studs (1.1 m across, 0.55 m high) that Link takes hold of,
  pushes and pulls like the game's blocks (a block lower than a hop gives him the game's half second to press A
  before he hops onto it). Their collision, the floor and wall checks and the push step follow the size (a push moves
  a block half its width). In a mod stage a floor switch's rim no longer stops a push block, so a block pushed onto a
  plate presses it, a heavy plate too (the game counts only Link in Iron Boots there). The blocks are `actor_textures` targets too; the mossy block's picture has its sides and its top
  apart (stone sides, a brass cap). The editor's Check warns of a floor switch off every block's grid and, with the
  room's collision, of a block that doesn't fit, has no floor, can't move or reaches its plate only through a wall.
  Nintendo's stages keep the game's blocks. (`docs/mod-stages.md`, "Push blocks of any size".)
- **Mod stages: water that drains and fills.** A room's water can now move with a switch, as the Tower of the Gods'
  water rises and falls: `"water": {"switch": "trench-drain", "level": -230}` lowers the surface to that height while
  the switch is on (a higher level fills the room) and brings it back when the switch goes off. The room's own
  `col_water` and its water drawn with the kit's sea materials move together, smoothly (`speed`, 0.25 to 5 m/s); Link
  swims while there is water under him and walks the trench floor once it has drained. The Tower of the Gods' water
  sound plays while it moves (`"sound": false` leaves it out), and an optional `camera` (`position`, `target`,
  `seconds`) shows it with the game's own switch-event shot. The level is kept across saves, other rooms and save
  states. Check reports a room's water without `col_water`, a level too close to its modelled height, a switch nothing
  sets, and a shot whose switch is set too far from its target. (`docs/mod-stages.md`, "Water that drains and fills".)
- **Mod stages: pictures of your own on the moving pieces and gates.** A package's `actor_textures` can now give
  the game's moving pieces and gates in mod stages new pictures: the floating platform, the lift, the turning grate,
  the floor spikes, the Blade Trap, the spike barrier, the Beamos, the three shutters, the iron gate, the drop
  ladder, the rising stairs and the light bridge (`"target"`: the game actor or the mod-stage kind, `"texture"`: which
  of its game textures). The port binds them itself, without code, to every instance in the package's own stages
  (or the `"stage"` named: another package's stage, or every mod stage); Nintendo's dungeons keep their look. Content
  packages with stages can declare them too, up to eight per package. `tools/story_mods/actor_textures.py` writes the
  pieces' game textures from your own files as PNGs to paint over. (`docs/mod-sdk-v3.md`, "Textures on the moving
  pieces and gates of mod stages".)
- **Mod stages: your own models in your stage.** A package's SDK v3 actors (static or skinned models with their
  paths, combat, talk and code-mod behaviour) and room paths can stand in one of the package's own mod stages:
  `"stage": "stage:<stage id>"`. The port changes it to the stage's game name when the package loads; the actor
  walks its path against the stage's built collision and a code mod finds it with `wwhd_actor_find`, as on a game
  stage. An unbuilt stage leaves the package's world content out with a line in the log.
- **Mod stages: gates with the game's camera shot.** When a switch opens something, the camera now shows it as in
  Nintendo's dungeons: it swings to the gate, the gate opens, and play goes on. New room actors that open on a
  `switch`: `shutter` (the Tower of the Gods' double shutter, or the Wind and Earth Temples' ones that close again),
  `big_gate` (the Tower of the Gods' iron gate, which sinks into the floor), `drop_ladder`, `rising_stairs` and
  `light_bridge`; a `fire` can go out on a switch (`stops_on`) with its shot. The port writes the events these game
  actors wait for into the stage's event list, with the camera placed from the gate's position and facing; an
  optional `camera` (`position`, `target`, `seconds`) moves it, and `"cutscene": false` leaves it out for a ladder or
  the stairs. Check reports gates of one kind whose shots differ (they share the game's event); the editor's Stages
  tab places them. (`docs/mod-stages.md`, "Gates and camera shots".)
- **Mod stages: the dungeon map's floor buttons switch floors.** A stage with `map` and rooms on several floors works as
  Nintendo's dungeons do on the map screen: a touch on a floor button on the GamePad (the D-pad up or down on the
  TV's map page with the Pro Controller) shows that floor's rooms, with its chests and boss door when Link has the
  compass. The map opens on Link's floor and goes back to it when he moves into another room; his mark shows only
  on his floor, whose button keeps a red dot. The port now draws the floor buttons and the title itself: the game's
  own showed the template dungeon's floors and name under the stage's. The floors are the rooms' `floor` fields.
- **Mod stages: the dungeon map looks like Nintendo's.** A mod stage's map page is now the game's own page set to
  the stage: the game's floor buttons with the stage's floors (B5 to 5F) in the game's font and words, Link's face
  beside his floor's button, the boss skull beside the boss floor with the compass, and the stage's title on the
  banner in the game's font. The plan is drawn as the game draws its dungeons: sand rooms with a brown edge, faint
  grey rooms that only the dungeon map shows, the game's door marks, stair plates with the floor they lead to, the
  game's chest icon (closed chests; opened ones leave the map) and boss skull, and Link's face with his arrow. A
  room can have a picture of its own on the map (`map_image`). (`docs/mod-stages.md`, "The dungeon map".)
- **Mod stages: moving platforms and traps.** Seven of the game's own moving pieces, as Nintendo's dungeons use them
  (dungeon-design study of Dragon Roost, the Forbidden Woods, the Tower of the Gods, the Earth and Wind Temples):
  `moving_platform` (the Tower of the Gods' platform: along a path of points, back and forth or round, 0.5 to 4.5 m/s,
  Link rides it), `elevator` (the Wind Temple's lift: 7.5 m up or down while a switch is on), `rotating_platform`
  (the Wind Temple's grate: a quarter turn each time its switch changes, as a floor or a wall that tips down),
  `floor_spikes` (down while a switch is on: a timed crystal lowers them for a while), `blade_trap` (rushes along a
  line when Link steps in front), `spike_wall` (the Forsaken Fortress' spikes: rise out of the floor on a switch) and
  `beamos` (the laser sentinel). They take the puzzle kit's switch names (`"switch": "gate"`); Check reports a switch
  nothing sets; the editor places them (Stages tab, `place_in_stage`). See docs/mod-stages.md, "Moving platforms
  and traps".
- **Mod stages: a moving platform can wait at its stops.** A `moving_platform` with `"dwell_s": 2.0` (0 to 10
  seconds, default 0: no wait, as before) comes to rest on each point of its path and waits there, as Nintendo's lifts
  wait at their landings, so Link can walk onto it on foot and ride it (a tower lift beside an empty shaft). Check
  refuses a wait out of range or on a `smooth` platform; the editor's `place_in_stage` takes it too. See
  docs/mod-stages.md, "Moving platforms and traps".
- **Mod stages: light per room.** A mod stage's rooms can be lit as Nintendo's dungeons are, each room with its own
  entry in the stage's light table: a room's `"light"` names one of the stage's `"lights"` (rooms of a family share
  one, as Dragon Roost's lower rooms or the Tower of the Gods' servant wing do) or is a light of its own. A light
  starts from the stage's light, or a room of any stage of the game (`{"stage": "M_NewD2", "room": 4}`, Dragon Roost's
  dark room), and can set the actors' and the room's ambient and light colours, the fog's colour and its distances
  in metres (`"fog_near": 0, "fog_far": 40`; the stage's own `light` takes these fields too). The game blends from one
  room's light to the next as Link goes through a door. A stage without room lights builds as before.
  (`docs/mod-stages.md`, "Light per room".)
- **Mod SDK: textures on native actors a code mod spawns** (preview). A code mod can declare its own PNGs in
  `manifest.json` (`"actor_textures"`: id, png, target) and show one on a single live instance with
  `wwhd_actor_texture_bind(actor, id)`, in that actor's create. The first audited target is the magma rock
  (`Obj_Magmarock`) spawned with the Rime floe parameter word: the texture replaces its base colour (or, with
  `"sampler": "_a1"`, its second texture, the lava glow) on that instance only, every other magma rock of the game keeps its own; no game model or texture is changed. Works on
  Metal and Vulkan; a single mip. (`docs/mod-sdk-v3.md`, "Textures on native actors a code mod spawns".)
- **Mod stages: extra materials, more textures per room.** A room's ground model can now have materials of its own
  (`"extra_materials"`: `{"wall_lower": {"from": "lambert5_v", "textures": {"Txy_koori6": "stage-tex/lower.png"}}}`):
  each one a copy of a kit material (its shader, samplers, render state, light and texture animations) that samples
  new pictures in place of some of its kit textures. So a room is no longer limited to the kit room's texture slots
  (often one wall slot): a lower wall course, a floor border and pillars can each have their own picture, lit and
  shaded as the kit's surface. Up to 8 extra materials and 8 different pictures per room, on top of the 8 texture
  overrides; each picture is stored once per room and `check_stage` counts it in the 96 MiB estimate of the rooms
  loaded together. (`docs/mod-stages.md`, "Extra materials".)
- **Mod stages: switches, puzzles and decoration.** A mod stage can now hold the game's puzzle pieces, wired by
  switch names (`"sets": "library-door"`; the port numbers them, a number or the stage's `switches` pins one):
  crystal switches (stay on, or timed), floor switches (light or heavy, latching or only while pressed), torches
  (lit, or unlit until lit, which sets their switch; on an iron stand, a wooden one or a wall's sconce), AND
  switches and area switches. Doors can be `enemies` doors (barred until the room's enemies are defeated),
  `sealed`, have bars on the back side until a switch (a one-way shortcut) or stand in one room as a door out of
  the stage; chests can appear on a switch or when the enemies are defeated, or wait locked for a switch, and
  hold the game's items (rupees, spoils, ammunition and equipment such as the Hookshot). New decoration: the game's
  pedestal fire, lava flames and a light. Check reports a switch something waits for that nothing sets (a
  misspelt name), a switch nothing reads and enemies doors without enemies; the editor places every new piece
  (Stages tab, `place_in_stage`), `list_stages` lists the switches, and `set_stage_switch` turns one on while you
  test. The game's log names each switch as it changes. See docs/mod-stages.md, "Switches and puzzles".
- **Mod stages: the Armos, the Peahat and the Wizzrobe, and enemy variants for guest mods.** A stage's rooms can
  hold the game's Armos (`wake_radius`; `wakes_on_switch`: it sleeps until a switch), Peahat (`notice_m`,
  `notice_height_m`) and red Wizzrobe (`appears_on_switch`; a `path` of points it blinks between), and an Armos
  standing on a light floor switch presses it. Three variants are placed for a guest mod that changes the enemy: `chuchu` `rime`,
  `wizzrobe` `astromancer` and `peahat` `star_gyre` (the game sees the green ChuChu, the red Wizzrobe and a Peahat);
  the mod asks the port which actor of the manifest it is looking at with `wwhd_stage_actor_tag` (package, stage,
  room, id, kind, variant and its switches). The editor places them (`place_in_stage`, the Stages tab). See
  docs/mod-stages.md, "Enemies" and "Enemy variants for guest mods".
- **90 fps** (frame interpolation). A new choice between 60 and 120 fps (Settings › Graphics › Frame rate, the
  item menu's Settings page and the macOS Graphics menu): 3 frames for every game step, 11.1 ms apart; the game
  keeps its 30 steps a second. It needs a display that shows every frame equally long: a 90 or 180 Hz one (the
  Steam Deck OLED at 90 Hz, many phones' 90 Hz mode, which Android is asked for), or variable refresh at 90 Hz or
  more (FreeSync, G-Sync, Adaptive-Sync: turn on "My display has variable refresh" under the frame rate; Android
  16 phones with an adaptive refresh rate are detected). A Mac's ProMotion screen shows frames on its 120 Hz
  grid, so a MacBook Pro draws 60 there.
  Elsewhere it draws an even 60 fps and Settings says so. Keep game speed is the 120/240 fps setting; when 3
  frames a step do not fit it draws 60 until they fit again for about a second. `WWHD_INTERP_FPS=90` starts it
  (an old `WWHD_INTERP_FPS=100` now means 90, not 60).

- **Automatic button prompts follow the keyboard and mouse** (#731, thanks @flinterwood for the request). With
  **Controls › Prompts › Button prompts** on *Automatic* (the default), the HUD, the item buttons, the item menu
  and the dialogue prompts show the keys and mouse buttons you bound (for example K, J, L, I, E, C, M1) as soon as
  you play with the keyboard and mouse, and switch back to the controller's buttons on a controller press.
  Rebinding updates them at once. Keys that are not game bindings, mouse camera movement and a drifting stick do not
  switch, and using both at once does not flicker. *Keyboard / mouse* keeps the keycaps always; it is now also on
  the item menu's settings page. Details in [docs/button-glyphs.md](docs/button-glyphs.md).
- **Invert camera left/right** (#604). A new setting next to Invert camera up/down (Settings → Controls, the macOS
  Controls window and the item menu's Settings page) turns the camera the other way left and right: the follow
  camera, first person, every item aim, the rope-swing camera and the mouse and touch camera. Like up/down it is
  applied where the camera reads the right stick, so the Wind Waker baton and other right-stick controls are not
  inverted. Off by default; saved controls are unchanged until you turn it on. Recompiled version only for now:
  the decomp build shows it greyed out.

- **Every randomizer setting in the game: Settings › Randomizer › Customize...** (computers). Next to the presets,
  **Customize...** shows all the settings of a new randomized game on the setup window's six pages (where items can
  be, dungeons, entrances, hints, starting items, convenience), with the mouse, the keyboard or a controller. A preset
  fills them, any change shows "custom", the entrance randomizer is summed up above the pages, and the permalink
  under them is the randomizer's own for those settings; pasting a permalink fills them. **Make this game** makes the
  game from exactly those settings through the same background job as a pasted permalink. The release's randomizer
  keeps them (in the data folder's `randomizer/game-settings`, kept for the next start). Android keeps the presets
  and the pasted permalink.
- **Randomizer: starting gear and excluded locations in Customize...** Settings › Randomizer › Customize... and the
  setup window's New game have two more pages. **Starting gear** chooses what the game starts with, the starting
  sword included: a checkbox per item and a count for progressive items and small keys (Progressive Sword 0 to 4,
  bow, bombs, shield, sail, songs, pearls, dungeon items, ...), with **The randomizer's default** and **None**. Until
  now the randomizer's default (the Hero's Sword, a shield, magic, the Swift Sail and two songs) always applied.
  **Excluded locations** lists every location by place, with a search and exclude all / none per place. Both are in
  the permalink exactly as in the PC randomizer 1.2.0, and the line above the pages sums them up. Swordless still
  takes the sword out, and a permalink that is swordless with a starting sword is refused instead of breaking the
  saved settings. The "Starting items" page is now **Hearts and spoils**. Excluding the few places a dungeon's first
  small key can be in makes TWWHD Randomizer 1.2.0 search for ever (the official build too); the in-app randomizer
  now stops after 3 minutes of filling and says why instead of leaving the job running.
- **Automatic picture-in-picture: Song list while conducting: Show / Hide** (#694, thanks @Outlander87). With
  **Display › GamePad screen** set to Automatic, the Wind Waker's song list used to open picture-in-picture while
  Link conducts, which can cover the main picture at large sizes. The new option **Song list while conducting**
  (under the View choice in Settings › Display, on the item menu's Screen settings page and in the macOS Display
  menu) keeps it closed with *Hide*: menus still open picture-in-picture, conducting doesn't. The picture-in-picture
  shortcut (Cmd+G / Ctrl+G, or a controller combination set in Settings › Shortcuts) still shows the song list
  while you conduct and hides it again; that look ends with the song, so nothing stays open afterwards. *Show* is
  the default and keeps the current behaviour. Saved (`WWHD_AUTO_PIP_BATON=0/1` for a run). Also: the
  **GamePad picture-in-picture** shortcut bound in Settings › Shortcuts now pins in Automatic as Cmd+G does,
  instead of switching the view to plain picture-in-picture.
- **Zoom the camera with the mouse wheel** (#696, thanks @Eggtooth). A new choice, **Mouse wheel** in **Settings ›
  Controls › Camera**: *First person* (forward enters first person, back leaves it: the former First-person shortcut
  switch), *Zoom* (forward brings the camera closer, back further) or *Bindings* (the Wheel up / Wheel down bindings,
  the default, as the switch was off by default). Zoom uses the game's own zoom, the one of the right stick's up/down,
  so the original limits on how close and how far and its wall checks stay: a notch zooms as far as the stick held
  fully for 4 steps, trackpads zoom smoothly, and it works with either Right stick up/down choice and at every frame
  rate. **Wheel zoom** chooses what it zooms: *Distance only* (the default) only moves the camera closer or further
  and keeps its height, angle and field of view, within the game's distance limits; *Original* is the game's own
  zoom, which also lowers the camera as it comes closer and raises it as it goes further. **Wheel zoom smoothing** sets how long the camera takes to catch up with the wheel: Off (at once), 0.15 s,
  0.3 s (the default), 0.5 s or 1 s. A saved First-person shortcut switch carries over (on: First person, off:
  Bindings). Also on the item menu's settings page, in the macOS Controls window and the Gameplay menu; saved
  (`WWHD_MOUSE_WHEEL=0/1/2`, `WWHD_WHEEL_ZOOM_STYLE=0/1` and `WWHD_WHEEL_ZOOM_SMOOTH=0..4` for a run).
- **Look up and down: zoom while holding L** (#688, thanks @stonerbong42069). With **Right stick up/down: Look up
  and down**, holding a button switches the right stick back to the original zoom while it is held: **Zoom while
  holding** in **Settings › Controls › Camera**, right under it. *L* (L1 / LB, Q on the keyboard: the Wii U's L
  as bound in Controls) is the default; the game uses L in play only to turn the GamePad screen between Items and
  Map, which a short tap of L still does (when you let go), and holding it neither targets nor changes the camera.
  *ZL (targeting)* zooms while Link targets instead (targeting itself is unchanged), and *Off* always looks up and
  down. The mouse camera's up/down zooms too while the button is held. Also on the item menu's settings page and in
  the macOS Controls window; saved (`WWHD_CAM_ZOOM_HOLD=0/1/2` for a run).
- **Mouse camera: First-person sensitivity** (Settings › Controls › Camera, under Mouse sensitivity). It multiplies
  the mouse sensitivity in first person and while aiming only (R3 look, bow, hookshot, boomerang, grappling hook,
  telescope, Picto Box): 0.25x to 4x, 1.00x by default, so looking around on foot and aiming can turn at different
  speeds. Also on the item menu's settings page and in the macOS Controls window; saved with the profile
  (`WWHD_MOD_MOUSE_FP` for a run). **Mouse sensitivity now goes up to 1.00 degree per point** (before: 0.30), for
  400 to 800 DPI mice. The minimum (0.08) and the default (0.15) are unchanged.
- **First-person aiming: Right stick (HD) or Left stick (classic)** (#666, thanks @rnp509). A new choice in
  **Settings › Controls › Camera**: with *Left stick (classic)* the left stick aims in first person, as on the
  GameCube: R3 look, the bow, hookshot, boomerang, grappling hook, telescope and Picto Box (also from the boat), and
  the right stick takes over what the left stick did there (walking, and zooming the telescope and the Picto Box).
  The game's aiming speed and limits stay, and Invert camera up/down and the game's own aiming inversion still
  apply. Outside first person, and while targeting with an item, nothing changes. Only controllers swap: the
  keyboard, mouse and gyro aim as before. *Right stick (HD)* is the default; also on the item menu's settings page
  and in the macOS Controls window (`WWHD_AIM_LEFT_STICK=1` for a run).
- **Switch first-person aiming shortcut** (#666 follow-up, thanks to Ranpo / @mobby45 for the idea). A new app
  shortcut in **Settings › Shortcuts** (group Controls) switches **First-person aiming** between *Right stick (HD)*
  and *Left stick (classic)* while you play, also in the middle of an aim: the next stick read uses the new choice.
  The choice is saved as if changed in Controls › Camera, and a short notice says which stick aims now (in the
  game's language: English, French, German, Italian or Spanish). It is **unbound by default**: bind it to a key, a
  controller button (L3, for example, which the game doesn't use) or a hold-and-press combination. As with the
  other shortcuts, its button reaches neither the game nor its own game binding while it is held.
- **Right stick up/down: Zoom or Look up and down** (#661, thanks @stonerbong42069). A new choice in
  **Settings › Controls › Camera**: *Zoom (original)* keeps Wind Waker's camera, where up brings the camera closer
  and lower and down further and higher; *Look up and down* tilts the camera up and down around Link instead and
  keeps its distance, as in most current third-person games. Invert camera up/down still applies, and the mouse
  and touch camera follow the choice. First person, aiming and targeting are unchanged. Off (Zoom) by default; also
  on the item menu's settings page and in the macOS Controls window (`WWHD_CAM_STICK_PITCH=1` for a run).
- **Slow walk** (#626). A new input in **Settings › Controls**, **Slow walk (hold)**, under Jump anywhere and the
  moon jump: while it is held, the left stick (the movement keys or a controller) moves Link at a share of its
  tilt, so a full tilt walks instead of running. The share is its **Speed**, 10–90 %, 30 % by default (also on
  the settings page as **Controls › Slow walk speed**). Unbound by default, since Left Shift is the keyboard's ZL;
  choose a key or controller input for it. Controls files from before keep working unchanged.
- **FXAA no longer blurs the HUD and text** (#587). With FXAA (Graphics › Edge smoothing) on, the game's 3D picture
  is now smoothed before the HUD is drawn over it, so hearts, rupees, the buttons, text and menus stay sharp while
  3D edges are smoothed as before. Pictures without a HUD (cutscenes, the title's 2D parts) are smoothed as before.
  Metal and Vulkan, with every resolution scale, HDR, frame interpolation and 60 fps (generated). `WWHD_FXAA_HUD=1`
  smooths the whole picture as before; with FXAA off nothing changes.
- **Button prompts: Nintendo** (#584, thanks @jamescastells). Coloured buttons in the Nintendo layout, for pads and handhelds
  with A printed on the right, B at the bottom, X on top and Y on the left, such as the Retroid Pocket 5. Choose *Nintendo* in
  **Settings › Controls › Prompts › Button prompts**; "Face button colours" gives the colours (*GameCube*: green A, red B, grey
  X and Y), "Coloured face button text" follows them, and the shoulder buttons are L, R, ZL and ZR. If the button printed A
  swings the sword, switch **Face buttons** between *by position* and *by label*. *Original*, *Automatic* and all other looks
  stay as they were. (`docs/button-glyphs.md`.)
- **Face button colours: Off / Xbox / GameCube** (#584, thanks @jamescastells). The "Coloured face buttons" on/off
  setting is now a choice in **Settings › Controls**: *Xbox* (green A, red B, blue X, yellow Y, as before), *GameCube*
  (the Xbox letters and layout in the GameCube look's colours: green A, red B, grey X and Y, to match pads such as the
  Retroid Pocket 5) or *Off* (white buttons). "Coloured face button text" follows the chosen colours. The PlayStation
  shapes keep their own colours, and the settings say so. Also on the item menu's settings page and in the macOS
  Controls window. Controls files from before keep working: on reads as Xbox, off as Off.
- **Mod stages: the game's props and ambient effects.** A mod stage's rooms can be dressed like Nintendo's
  dungeons with the game's own actors: `"actor": "decoration"` with a `variant` gives the knight statue, the stone
  tablet, the Tower of the Gods' pedestal and breakable pillar, a burnable tapestry, a red pennant,
  tables, wooden barricades, push crates and blocks, water jars, barrels, stools, skulls, buckets, rocks, an ice
  block that melts and an oil lamp, with the game's collision and an optional `scale` where it follows. And
  `"actor": "ambient"` gives snow or dust motes in a cylinder (`radius_m`, `height_m`) and fireflies with their cyan
  light. A room holds up to 24 of them on top of its 16 actors, at most 4 ambient effects (the port's particle
  budget). The `light` actor takes a `brightness` (0.5 to 3). The game's lights take no colour from their placement,
  so a cold light still has to come from the room's light. The editor's Stages tab and `place_in_stage` place them,
  and Check warns about a heat haze with a template other than Dragon Roost's. (`docs/mod-stages.md`, "Decorations
  and ambient effects".)
- **Android: Keep off the fastest cores** (#810, idea from the Nycolazs Android fork's "CPU cores" option, thanks
  @Nycolazs). The game runs on a device's fastest processor cores, which use the most power. The new setting in
  **Settings › Graphics**, next to Heat guard, keeps it off them: it runs on the next fastest cores instead
  (on a Snapdragon 8 Elite the six performance cores). That can save battery and heat where those are fast enough;
  it isn't measured yet, so compare both on your device. Where they aren't, you see fewer frames a second. Off by
  default, applies at once, and greyed out with the reason on devices where it can't help. The line under it and the
  log name the cores. `WWHD_AVOID_FASTEST_CORES` overrides it. (`docs/android.md`, "Keep off the fastest cores".)
- **Mod stages: Bokoblins that patrol.** A stage's Bokoblin with a `path` walks it with the game's own patrol, as the
  Forsaken Fortress's guards do: it turns round at the ends or goes round a closed path (`path_closed`), comes after Link
  when it sees him and goes back to its path afterwards. `sight_m` sets how far it sees.
- **Mod stages: a shutter that opens when the enemies are defeated.** The earth shutter (`"variant": "earth"`) takes
  `"opens_when_enemies_dead": true` instead of a switch: it stays shut while its room has enemies and rises with the
  game's camera shot when the last one is defeated, as the Earth Temple's do.
- **Mods: light spots.** `wwhd_light_spot` lights a disc on the ground from a lamp of the mod's own, with the game's
  own light as the Forsaken Fortress's searchlights do: the ground, walls and Link inside it are lit and shaded. A lamp
  actor can do it from data too (`"light_spot"`, also in the world editor), and its spot follows it as it turns.
  (`docs/mod-sdk-v3.md`, "Light spots".)

- **Mod stages: the Forsaken Fortress's searchlight.** A stage can place the game's own searchlight (`searchlight`):
  its lamp, beam and lit spot sweep a path at night. When it finds Link it catches him as in the fortress, with the
  game's own catch and camera shot, and sends him to a place of the stage instead of the fortress's jail (`caught`);
  or it turns on a switch of the stage (`sets`).
- **Mod demos: Link looks at someone, and moves from where he stands.** Link's `look_at` turns his head and eyes to
  another of the demo's actors with the game's own head turning (in his wait, walk and dash modes), and
  `position_relative` makes his position keys offsets from where the player left him: a few running steps toward a
  character work from any start.

### Improved

- **Mod stages: a searchlight worked by a Bokoblin.** A searchlight's `"operator"` names a Bokoblin of its room within 6
  m (with a `path`: its way from its post). It becomes the game's lookout and works the light as in the Forsaken
  Fortress: when it leaves its post or is defeated, the light stops sweeping at once instead of on the next room load.
  In the world editor and MCP (`place_in_stage` with `operator`).
- **World editor: `set_stage_switch` says when the game is held.** In the editor's view the game stands still, so a
  door's bars or a gate answer a switch only when Play resumes (a room reload made them from the switches instead,
  which looked like the only way). The answer now has `"playing"` and, when the game is held, says so.
- **Editor: batches of changes, and scene errors that name the step.** `batch` runs several changes of a mod as one,
  checked together at the end and undone in one step, so a small-key door can come before its key chest and a switch and
  the gate it opens can be renamed together. A scene whose steps don't form a valid graph now
  says which step and why ("step 7 (outro) can't be reached: no step leads to it ...") instead of one sentence for all.
  (`docs/mod-editor.md`.)
- **World editor: who says a demo's line.** A demo message can name its `speaker`; the editor's demo checks then say
  when the speaker is out of the camera's view or turned away from it, or Link isn't facing them (`demo_lanes`, the
  scene preview, MCP).
- **Mod demos: a particle effect can be a short puff.** A demo particle used to emit until its demo ended, so landing
  dust stayed far too long. Its emitter can now be set the game's way: `frames` (how long it emits; its particles then
  live out their lives), `life` and `rate` (the game's landing smoke: life 40, rate 10), and `fade_out` (it fades out
  and ends at a frame, the game's END_FADE_OUT). In the world editor and MCP (`add_demo_event`).
- **Editor: stages can be inspected while they're built.** `get_stage` shows a stage as the manifest declares it with
  every spawn, actor, exit, door, join, entry and warp and its path for `set_stage_field`, and each room's ground bounds.
  `list_stages` no longer fails for every stage while one is mid-build: that one is listed with its problem. A ground
  model's bounds now take its nodes' transforms and read the positions when the file has no min / max, so `add_stage`
  places the default spawn on such a model too. (`docs/mod-editor.md`.)
- **World editor: a demo's fades.** The demo step inspector has a Fades section (fade in after a hold, fade out at a
  frame, their lengths and colours with a colour picker), and `demo_lanes` reports them; over MCP they are fields of
  `edit_scene_step`.
- **Mod stages: 64 model materials a room.** A room's `materials` map (its ground model's material names to kit
  materials) takes up to 64 names, as many as its extra materials (it took 16); Nintendo's fullest room has 57 materials.
- **Mods: an actor in a missing room of a mod stage is reported.** An actor placed in one of the package's own
  stages in a room that stage doesn't have (its rooms were renumbered) never appeared, without a word. The log and the
  editor's `check_stage` now warn, naming the actor, the room and the stage.
- **Controls: the stick preview shows the numbers** (#854). While a stick is pushed, Controls → Controller shows
  what the controller delivers in each direction and the length the game gets after the dead zone and range
  (`↑0.91 · 0.89`), so a receiver that stops short of full tilt is visible; **Left stick range** fixes it.
- **Mods: a patrolling Bokoblin of a mod stage sees as far as its `sight_m`.** The game's patrol noticed Link at a
  fixed 10 m whatever its sight, which only standing Bokoblins used. A mod stage's patrol with `sight_m` now notices
  him at that distance while it walks its path; the game's own Bokoblins are unchanged.
- **Mods: actors scale up to 25.5.** A placed actor's `scale` may now go up to 25.5 on each axis (it was 10), the game's
  own largest placement scale, so a mod can place a building-size model as Nintendo's rooms do. A scaled collision body
  still has to fit 1 km each way.
- **Mods: 16 models a package.** A package may declare up to 16 models instead of 8 (an island with many props,
  bodies of water taking two each). The memory a mod's loaded models use is limited as before.
- **Mods may load more creatures at once:** the models and actors of one mod that are loaded together may take 16 MiB instead of
  8, so a boss with its effects leaves room for more. When a mod needs more, the message says how much it would take.
  (`docs/mod-sdk-v3.md`.)
- **Mod demos: fades that last through a stage change.** A demo's `fade_out` fades the picture to black at a frame while
  its actors play on, and `fade_in` starts a demo black and fades it in. The black stays through a stage change in
  between (a flight that carries Link to the next stage) about as long as the game's own black at a stage change, until
  the next demo's fade-in or a short hold on the new stage. Before, such a change showed a fade of a few frames, flat dark frames, the new place's light coming up and,
  between two scenes, play with the HUD. The default lengths are the game's own stage change. (`docs/mod-sdk-v3.md`,
  "Fades and stage changes".)
- **Bigger detailed models for mods:** a mod creature with `"detail": "high"` may take 8 MiB of the game's memory instead of 6,
  and its textures 5 MiB instead of 4, so a boss keeps full-size textures also with several looks to change between.
  (`docs/mod-sdk-v3.md`, "Detailed models".)
- **Remove randomized games in the game: Settings › Randomizer** (requested on Discord). Every randomized
  game in the list now has **Remove...**, also one whose files are missing or that was never built, so the list can be
  cleaned up without the setup window; **Remove all ... whose files are missing...** does several at once. It asks
  first: the game's files and its spoiler log are deleted, its saves and save states stay. The game being played can't be
  removed, and removing the one chosen for the next start goes back to the game as it is.
- **Android: the list of randomized games in Settings › Randomizer**, as on a computer: each game with its name, what
  the next start plays, **Remove...** with the same question, and **Play from the next start** for the game as it
  is and the randomized game before the current one (the phone keeps only those builds). The page also shows the current
  randomized game's name, permalink and spoiler log on the phone now.
- **Performance report: what the decomp version's render time is spent on** (#178, thanks @krittinen). The detailed
  part (Settings › Graphics › "Detailed performance profiling") no longer puts the decomp version's described J3D
  draws (the models) into "other": they count as draws now, and new lines split the draws by kind (translated draws,
  native draw packets, described J3D draws) and the packet draws by where they come from (grass, flowers, HUD
  layouts, ...), so "untracked" draw time has a name. A packet draw is one grass tuft or flower: the decomp version
  hands the renderer each of them and draws them in a few batches, which is why it shows two to four times the draws
  of the recompiled version, whose draw runs count a whole row of grass as one draw. "Game CPU" also shows the passes
  that run a game step and the frames in between on their own (with 60 fps interpolation its average mixes the two,
  and its current value is whichever ran last).

- **Mod stages: Check warns about collision in a doorway.** A door's scene walks Link through on his own and waits
  until he is past the door; a post, a rail end or a wall in his way stops him, and the scene never ends (the game is
  stuck, the editor says "a cutscene or event is running"). The Rime Observatory's D5 had a gallery post 32 cm in
  front of it on one side. `check_stage` now warns about a door whose rooms' collision has a wall within 0.7 m of
  its centre line, 2 m in front of or behind it (`docs/mod-stages.md`, "Keep the doorway clear").
- **Mod stages: the first start after installing or updating a mod no longer waits for its stages.** A mod with a
  stage of its own (The Rime Observatory has 14 rooms) used to hold the game for about half a minute, with no
  window, while the port built the stage from your game files. Now the build runs in the background while the code
  mods compile and the game starts: the title screen comes up as usual, a line at the bottom says "Building The Rime
  Observatory: room 5 of 14", and only going into the stage waits for it. The build itself is much faster too (the
  rooms build in parallel, each picture is prepared once for all rooms): The Rime Observatory takes 3 to 5 seconds
  instead of about 30. An update that changes one room rebuilds only that room. The built stages are the same as
  before. (`WWHD_MOD_STAGES_SYNC=1` builds before the game starts, as before; docs/mod-stages.md, "Building".)

- **Decomp version: "Faster rendering" without B1, so shadows no longer step during camera pans** (#745, thanks
  @radialmonster). B1, the part that replays the recorded graphics commands for the frames between game steps, sent
  the GPU only some of each frame's values, so shadows stayed a game step behind. It is now off by default
  (`WWHD_CHEAPIB_B1=1` turns it on for tests); the rest of "Faster rendering" stays on.

- **Mod stage editor.** An id with an uppercase letter is refused with the rule it breaks (`actor id "C1": lowercase
  letters, digits, - _ . (1 to 32); uppercase letters aren't allowed ("c1" is)`), and an unknown field is named;
  `add_stage` takes a kit room of any stage (`{"stage", "room"}`), as `add_room` does; `list_stages` lists the
  switches the game sets itself (doors and enemies, by number), which `set_stage_switch` takes; `set_stage_switch`
  answers at once from a script (it said "the game didn't answer" though the switch came on) and says "queued"
  when the game is busy; `read_state` gives Link's hearts, and `warp` takes `"play": true` (Link gets the controls
  once he has arrived, for scripted play). Check warns about one-sided collision walls with floor
  behind them, which Link walks through from behind. Link sliding along a wall into a closed door no longer slips past
  its bars: the game's door collision has no sides, and the port now adds them (and a wall in a sealed door's plane). The docs have water pools (the kit's sea layers with black vertex
  colour), one-sided collision, the switch numbers the game sets, scripted play and the light's fog in big rooms.
- **Toon clouds and cloud shadows: about 2× cheaper on the GPU, same picture** (PC, Android and Mac; Vulkan and
  Metal). The toon clouds now work out each cloud's shape (its nine puffs and colours) once per pixel instead of at
  every step of the ray, skip the rays that provably cannot hit a cloud, and the cloud shadows test four clouds at a
  time, skip the pixels they cannot darken and are not drawn at all at night. Measured at Outset on an M3 Max: Lite
  1.6× (Metal) and 2.1× (Vulkan) cheaper, High 1.5× (Metal) and 4-5× (Vulkan), cloud shadows 2.7× (Metal). The
  picture is the same (offline comparison over eight skies: at most a few dozen isolated knife-edge pixels differ,
  fewer than when the old shader's clouds move by a hair; shadows bit-identical).
  Settings, tiers and environment variables are unchanged.
- **Faster rendering no longer waits for the GPU once a step** (decomp version; #721, thanks @radialmonster). With
  **Faster rendering (replays unchanged draws)** on, the render thread waited for the graphics card to finish almost
  everything queued once per game step, when the previous step's frame was let go, and the in-between frames had one
  submission slot fewer than chosen (the step's frame keeps its own). Now only the frames that still use the step's
  frame are waited for, and while the setting is on the renderer keeps a slot for the step's frame and 5 in rotation
  (6 in all by default; `WWHD_VK_SUBMISSION_POOL` counts the slots in rotation). With the setting off nothing
  changes.
- **A portable state loads straight from the title screen** (#722). With Settings › Saves › **At start** set to a
  slot or *Continue last session* (or `WWHD_AT_START`), or with a portable state loaded on the title screen by its
  hotkey or the menu, the state used to wait until a Quest Log was continued, which on a new install meant the file
  select, name entry and intro first. It is now loaded on the title screen as soon as the title has faded in: the
  game goes straight into the saved place, in the Quest Log the state was made in (saving in game writes to that
  log). Loading a state while a Quest Log is being played is unchanged: it goes into that Quest Log, with the notice
  when the state is from another one. A full state (`slotN.bin`) still waits for a Quest Log. `WWHD_DIRECT_START=0`
  keeps the old way.
- **Sharper text at higher resolutions** (#621). The game's letters come from small font pictures made for the Wii U's
  1280x720; at a higher internal resolution they were only scaled up, so dialogue, the HUD's counters and button words
  and the menus looked soft. Their edges are now drawn as crisp at 2x-4x as at 1x, with the same colours, outlines and
  drop shadows; icons and other pictures are unchanged, and at 1x nothing changes. New option Settings › Graphics ›
  **Sharper text** (on by default; also in the in-game settings page and the macOS Graphics menu; `WWHD_SHARP_TEXT=0`
  turns it off). Metal and Vulkan.
- **Steam Deck: Controller gyro works under Steam Input** (#566). In Game Mode (and any game started from Steam with
  Steam Input) Steam hides the Deck's built-in controller from games and gives them its virtual pad, which has no
  gyro, so **Controller gyro** had nothing to read. The game now keeps reading every button from Steam's virtual pad
  and opens the built-in controller next to it for its gyro and accelerometer only: its buttons never count twice,
  it never rumbles and the prompts keep following the controller in use. A controller with its own gyro in use
  keeps its gyro. Without Steam Input the built-in controller is the normal controller, as before.
  `WWHD_DECK_GYRO=0` turns this off. Thanks to the Metroid Prime 2 port's approach and rivyr, who worked it out
  there.
- **Linux: the applications menu entry is optional** (#625). Setup asks "Add a menu entry" (in the setup window
  and in a terminal; `--desktop-entry` / `--no-desktop-entry` answer it). It is on by default for a source build
  and off when setup runs from the AppImage, which starts the game itself. Updates and repairs keep the choice,
  and "no" removes the `wwhd.desktop` an earlier setup wrote (only setup's own entry, never another one).
- **Settings › Randomizer says what the current game's settings are.** Under the seed and its permalink the page now
  shows the settings the game was made with, as the randomizer reads them from that seed: the preset they are
  ("Settings: Standard (the preset)") or "custom" with the closest preset, the entrance randomizer in a few words
  ("Entrances: full (every kind); mixed, decoupled") and the other settings that differ from that preset. The preset
  choice below is now labelled **Settings for a new game**: it only applies to the next game made, so a game made
  from a pasted permalink with the entrance randomizer no longer looks as if its settings were lost. The page also
  says that a pasted permalink brings all its settings and that every setting can be chosen in the setup window
  (Randomized games › New game). Setup writes the summary when it makes a game, and for games made earlier when it
  makes the next one or its Randomized games page opens.

### Fixed
- **Mod creatures: no snap at the end of a clip blend.** A skinned mod creature's clip blend trailed a clip that moves
  fast (a bird's wingbeat after its glide) and caught up in one frame at the blend's end. The blend is now a crossfade
  from the pose it started from to the clip's pose of each frame, so it ends on the clip without a jump.
- **Mod quests: a message left open no longer aborts the scene.** A mod scene ended (and its quest could get stuck) when
  the player kept a message, a choice or a demo's message open longer than about twenty seconds, or for five minutes in all:
  the scene counted reading time against its steps' deadlines. The scene's clocks now stand still while a box waits for the
  player, as the game's own events do (v0.5.3 has the same limits). Steps that really fail still end the scene.
- **Mod demos: a coloured fade holds through the stage change.** A demo's `fade_out` with a `color` went white, grey,
  black and grey again over the loading: the stage change dims the picture with the display's own fader, which is black.
  The fader now takes the fade's colour too, so a cloud pass stays white until the new stage fades in.
- **Mod scenes: characters stay when their room unloads mid-scene.** A mod character a scene held was deleted with
  its room when the game unloaded the room under the running scene (a sea room, as Link's place changed), so it
  vanished from the demo and the next demo waited for it in vain. While a scene holds it, it now lives in the stage's
  layer; afterwards it goes back to its room, or, when the room is gone, comes again when the room loads.
- **Mods: a model texture of the wrong size says what is wrong.** A static model whose texture is, for example,
  16 x 64 pixels was refused with "model texture exceeds 512 pixels". The message now names the texture, its size and
  the rule: the width a multiple of 64 and the height of 8, each at most 512, or 2048 with `"detail": "high"`.
- **Mod demos: Link without a position track stays where he stands.** A demo that played one of Link's clips or
  modes without a position track for him put him at the world's origin; on the sea that unloaded the room he stood in.
  He now stays where he was when the demo started, as the docs promised.
- **Mods: one mod's enemies no longer stop every code mod.** When a mod placed the game's enemies (Moblins, Stalfos, ...) next to a
  mod that changes one kind's own code, such as the Rime Observatory's Star Gyre (a Peahat), no code mod started at all. Now only that
  kind is left out (beside the Rime Observatory: Peahats), every other enemy and mod runs, and the log and a notice over the game name
  the clash. (`docs/mod-sdk-v3.md`, "Native enemies".)
- **Setup: game files in a folder with non-ASCII characters were "not found"** (#969). The setup window hands paths to
  its Python part as UTF-8, which read them in the Windows ANSI code page (a Cyrillic folder came out garbled). The
  setup's Python now runs in UTF-8 mode and reads its requests as UTF-8, and its "File not found" message shows the
  path it was given. The randomizer program (wwhd-rando) now carries the UTF-8 manifest the game and the extractor
  have, so its data folder may be under a user name in any script; a test opens a Cyrillic, CJK and emoji path the
  ways the game does.
- **Mouse buttons bound to game buttons did nothing without the mouse camera** (#844). They applied only while the
  mouse camera held the pointer, and in One screen a left click was taken as a touch of the GamePad screen. A bound
  mouse button now presses its game button like a key, also in One screen (a game menu on the GamePad screen keeps
  its touch); with the mouse camera the first click still captures the pointer. The click that focuses the game window
  only focuses it. The log says when a binding is set and why a bound press pressed nothing.
- **Demos: a resident (Ho Ho) juddered while a demo drove him.** His own turn code turned him up to 11 degrees toward
  his look target every step and the demo set him back the next, so his head and spyglass flickered between the two
  (through a whole talk). While a demo drives a resident his own execute is now held, as a game character's demo mode
  applies only the demo's data, and given back when the demo ends. `WWHD_DEMO_RESIDENT_TRACE=1` logs him step by step.
- **Mod actors: code poses on a skinned model without clips did nothing.** The game moves a model's bones only while a
  clip plays, so `wwhd_actor_pose` (and the searchlight's head) never reached the picture of a model that has none, such
  as the sky island's beacons. Such a model now gets one clip, `rest` (its bind pose), and plays it; a pose that can't be
  applied is refused with a log line instead of being kept silently.
- **Mod scenes: stray frames at a talk's or a demo's end.** After a talk box closed, a few frames of the talk camera
  with the HUD showed before the scene the talk started; between two demos, the last picture held for half a second
  and could differ from where the demo's camera ended. The scene's event is now ordered before the talk ends, so the
  game ends the talk and starts it in the same event check (as its own talks go into their cutscenes), a demo shows its
  first camera from the first frame after the step before it, and the previous demo is cleared in 2 steps instead of 10.
- **One screen + mouse camera: the mouse stayed dead after leaving the inventory from inside a bag** (#958). With
  the Spoils, Bait or Delivery Bag open, leaving the inventory left every click swallowed and the mouse camera never
  captured until the bag was closed. In Off-TV Play an open bag now counts as a menu only while the game's own menu
  state is on, as the game shows its item screen there.
- **Mod stages: a Bokoblin or Darknut that "sets" a switch numbered 0 set nothing.** The game reads their death
  switch 0 as "none", and the first switch name of a save group got number 0, so an operator's defeat could put
  nothing out. In a save group where one of them sets a switch, names now start at 1, and Check refuses a `sets` of 0.
  Check also counts a mod lamp's `stops_on` switch as read, instead of warning that nothing reads it.
- **Mod stages: a switch that was on from the start next to a searchlight.** The game's searchlight turns switch 0
  on as it starts (it does that without a lookout Bokoblin), so a puzzle switch that got number 0 in a stage with a
  searchlight was on at once: its gate open, its chest there. In a save group with a searchlight the switch names now
  start at 1, and Check reports a switch 0 given by number there. (`docs/mod-stages.md`, "Searchlights".)
- **World editor: small fixes from rebuilding a quest over MCP only.** `place_in_stage` places a door of one room
  (`to_room` the room Link is in: a keep's door with its grille), and a searchlight given an exact position stays
  there instead of 25 m higher. `set_stage_field` can start a list the stage has none of yet (`doors/0`, `warps/0`).
  `check_package` is no longer valid while `check_stage` reports an error, and lists the stages' problems. The
  scene particle picker has the game's ground dust and water splash (search "dust").

- **World editor: `defeat_enemies` defeats an Armos.** The Armos takes a light arrow only on its eye (high on its body),
  which the hit never reached. The hit now reaches each enemy's lock-on point, where a player's arrow flies, and an
  enemy killed by a neighbour's hit counts as defeated instead of making the command wait until it gives up.
- **Mod demos: characters keep moving while a message waits.** While a mod demo's message box waited for the press,
  every character in it froze in mid-pose (a bird stopped mid-flap). Now the camera, positions and keys still wait,
  but the clips play on as in the game's own cutscenes: a looping clip keeps going round, and a clip that holds its end
  stays on its last frame.
- **Mod demos: the first frame shows the demo's start.** On a demo's first frame its mod characters still stood where
  and as they were before it: a mount showed without its riders, in its old place and pose, and jumped into the
  demo's start one frame later. Their first positions, clips and carried actors now apply before that frame is drawn.
- **World editor: an MCP request during the game's start no longer crashes it.** A tool call (`read_state`) that came
  before the game was in memory read Link's place and crashed the game; the editor's commands now wait for the game.
- **The Tingle Bottle says why it can't be used** (#859). Using it, or sending a pictograph in one from the Picto
- **Editor: placing at a position is exact; doors and the rest take an angle; actors in a mod stage are stored by the
  stage's id.** `place_in_stage` with `"at": "position"` put enemies, chests, gates and traps 1.5 or 3 m "ahead" of
  the given place; it now puts them there. Its new `"angle"` (degrees) sets the way a door, spawn, chest or enemy
  faces (before, always Link's facing, even from another stage). `add_actor` takes an own stage as
  `"stage:<mod>/<id>"`, `"stage:<id>"` or its id, and an actor, a room path or a scene's room / area trigger placed in
  one of the mod's stages is stored as `"stage:<id>"`, not by the stage's game name (a hash another installed mod's
  stage can push aside, so not the same on every computer).
- **Editor: small things an MCP client tripped over.**
  - Chests read one set of item names: `green_rupee` ... `silver_rupee` and `heart_piece`, in stage chests, world
    chests and charts alike; the older `rupee_green` ... and `piece_of_heart` are read as the same items.
  - The scene commands take the scene as `scene` (as the step commands do) or `id`, and `set_scene_choice` takes `text`
    for `label`.
  - `export_package` over MCP without a path writes a new `<mod>-<date>` folder in the editor's export folder; a relative
    path is inside it.
  - `focus` in Play stops Play and brings the editor's view back looking there, instead of "not while playing".
  - `add_stage` takes `light` (a place of the game's light through the day) and otherwise says the stage follows its
    template's light, which is why an open-air stage on some templates is dark at night.
- **Editor: code-only packages open for check_package.** A guest mod without world content (a test bot) said "no
- **Mods: an emitter after a scene clears its particles.** A mod actor's emitter whose particles the game cleared
  underneath it is now set again instead of writing to an emitter another effect took over. With
  `WWHD_PARTICLE_TRACE=1` each emitter's state is logged every 5 seconds, and `set_time` sets the hour from the
  world editor and MCP, to check a place at night.
- **Linux: the decomp version no longer crashes when it is rebuilt while it runs.** An in-game rebuild of the code
  mods (turning code-mod support on or off, or a code mod that needs it) wrote the new `libSDL3.so.0` into the one the
  running game had loaded, and the game died with SIGBUS (signal 7) right after "Built the decomp version". It died
  before the mod profile recorded the rebuild, so every launch started the same rebuild and crashed again. The file
  is now written beside it and renamed over it, as the game binary already was.
- **Editor: game_clips models pass check_package.** A package with clips for a game character's model (`"kind":
  "game_clips"`, a `.glb` of animations only, as the sky island's Ho Ho) was refused by the editor's check_package and
  export with "1–64 meshes", the static model's rule. It now gets its own check: animations only, the clip names, and
  the clips' joints against the game's model, as the port does when it makes the copy. `check_model` with `archive`
  does the same for a file. (`docs/mod-sdk-v3.md`, "Own clips on a game character".)
 **The Tingle Bottle says why it can't be used** (#859). Using it, or sending a pictograph in one from the Picto
  Box, did nothing at all: the game waited for Miiverse, which is gone. A notice now says "Tingle Bottles need
  Miiverse, which is no longer available." (with the game's "can't use it" sound when the bottle itself is used). The
  bottle stays in the inventory. Notices of the port posted while nothing else was on screen now show too.
- **Mod cutscenes: a clip's "blend" morphs on every switch, and the demo stands still at a message.**
  A game model's switch to its next clip cut in one frame whatever "blend" said (the transition reached the model as
  0); the blend is now handed to the model at each switch. And while a demo message waited for the player's press,
  the demo went on under the box: the camera moved and cut to the next shots, the actors' tracks ran on, and the
  port's own timing (held clips, hidden actors, doors, fades) came late after it. Now the whole demo waits for the
  press, as the game's own cutscenes do.
- **Mod demos: stand-ins stay on the screen between chained demos.** A demo's model, mod character or created game
  actor that the scene's next demo has again (same id) was removed at the demo's end and made again by the next one,
  so the place stood empty for about half a second at the seam. It now stays, in its last pose, and the next demo
  takes the same actor over. `WWHD_DEMO_DRAW_TRACE=1` logs which demo actors are drawn each step, to check seams.
- **Mod demos: a model actor is there from a demo's first frame.** A demo's game model (`"model"`) appeared only at
  the demo's 3rd or 4th frame, while the game loaded it. The demo now waits on its first frame until its models are
  in (at most a second), so its clips start at their first pose when they appear.
- **Mod cutscenes: a clip with `"loop": false` on a game model now plays once and holds its last pose.** It
  restarted from the model's rest pose every clip length, because the game's player of the clip loops it. Clip
  changes no longer jump either: every clip after an actor's first morphs from the pose before over 6 frames, and
  `"blend"` (0 to 60 frames) sets it per clip, on game models and on mod characters. A mod character's demo clip
  starts from its beginning at its frame even when the character plays that clip already.
- **Mod stages: a room whose collision has only walls builds.** A room whose collision held walls and no floor seen
  from above (for example stray triangles edge-on to the map) stopped the stage build with "min() arg is an empty
  sequence" while drawing the room's map. Such a room now simply has no map picture.
- **"Last session" is kept when quitting right after a game menu** (#876). Quitting with Settings › Quit Game while
  the game still counted a menu as open (just after closing the item menu) skipped the Last session without a word,
  so the next start offered an older place. The newest Auto save of the session now becomes the Last session when
  Link's place can't be saved at the quit, and every skipped Last session says why in the log.
- **Mod models: two games preparing the same model no longer break it.** When two game windows (or test runs) prepared
  the same mod model into one cache at once, one could remove the other's temporary files and the model was left out
  ("No such file or directory: ... .textures" / ".json.tmp"). Each conversion now writes files of its own and renames
  them into place.
- **Mod scenes: a scene that failed can start again.** A room or area scene that failed (its demo didn't start, an
  actor wasn't ready) stayed done for the room visit, so a story could get stuck. It is now armed again for its next
  trigger, up to twice a room visit; a skipped scene is never armed again.
- **Randomizer: Beedle's Rock Spire shop sells out the right item.** When the shop ship at Rock Spire Isle sold the
  same item twice (two Pieces of Heart, for example), buying the second one marked the first slot as sold: the item
  stayed for sale and the tracker never saw it bought. Each slot now sets its own sold-out flag (TWWHD Randomizer's
  fix, SuperDude88/TWWHD-Randomizer#180, taken into the built-in randomizer for the USA, European and Japanese
  games). Randomized games made before this keep the old behaviour: make the game again to get the fix.
- **Mod demos: a model of an NPC's archive no longer crashes the game.** A demo model actor of a game character's
  archive (Ho Ho's `Ah`) crashed the game when the demo started while that character was on the stage (or had been):
  the character's head-turning hooks on the shared model ran on the demo's model too. They now stay off while the
  demo plays; the character turns its head again afterwards.

- **Quit Game no longer ends in an error on Android** (#849). Quitting (the Quit Game shortcut, Settings › Quit Game or
  the file select's Quit) ended with "GX2 render thread: render-pass cache is not initialized" every time: the
  renderer's caches were shut down while the game, still running until the app had closed, sent its next frame.
  From the shutdown on, the game's frames are no longer drawn, and the app closes cleanly. This applies to every
  quit path on every system.

- **Mod text boxes no longer play a game character's voice.** A mod's lines are shown in the game's own message
  window, borrowing one of the game's messages, and that message's voice came along: every line of a mod's demo
  started with Aryll's "Hoy!", and talks played a passer-by's voice. Mod text boxes are now silent (as the game's own
  system texts), and the game's own lines keep their voices.
- **The decomp version builds on Chinese, Japanese and Korean Windows** (#837, thanks @rx9009). Setup's decomp step
  stopped at "Preparing the decompiled source" with `UnicodeDecodeError: 'gbk' codec`: its Python tools read the
  decompilation's UTF-8 files with the system's code page. Setup now starts all its Python tools in UTF-8 mode.

- **Setup says which file of your game is missing** (#819, thanks @SlyDevil6858). An extracted game folder with `code`, `content`
  and `meta` but without `code/cking.rpx` or `meta/meta.xml` in them was refused with "does not contain an extracted game".
  Now the message names the missing file and the folder, and says what to do.

- **Mod stages: a door's bars wait for the gate in front of it.** When an `and_switch` opened a gate that stands before a door,
  the bars' camera shot could play first, while the gate was still shut: for almost two seconds one saw the door's leaf from
  close up and the sky beside it. The gate now always opens first, then the bars rise.
- **Mod scenes: a stage change during a scene no longer stops the game.** When a mod scene with a `demo` step was cut off
  because the stage changed (a door, Link's death, or a mod's code sending Link elsewhere), the game stopped: ending the scene
  stopped the camera it had started, but that camera had already gone with the old stage. Now a scene only stops the camera it
  started, if that camera is still there; a scene also doesn't start while there is no camera.
- **Mod scenes: a room change no longer ends a scene, and the camera always comes back.** When a scene took Link into
  another room of the same stage (a demo walking him through a door), the scene stopped there and the camera stayed where
  the scene had left it: Link could move but you couldn't see him. Now the scene goes on to its end, and after every end
  (finished, skipped or broken off) the camera follows Link again.
- **Mod scenes: no play frames between chained scenes, and a smooth way back.** A scene that starts the next one at its
  end now hands over directly: before, about 15 frames of the play camera and HUD showed between the two. And at the end
  the camera turns from the scene's last shot to Link by itself, as the game leaves a talk, instead of flying from where it
  was before the scene. When the last shot is far from Link, behind a wall or well round him (from his side or front),
  the way back goes through a short black instead, so the camera never travels through the stage or the things around
  him.
- **Save states: music after loading from the title screen.** After loading a portable save state on the title screen, many
  places had no music (for example Dragon Roost and Windfall), until you went through a door to another area or loaded again.
  Battles and jingles could be heard, the dungeon's or island's own music couldn't.
- **Android: an app update keeps the game you chose.** After **Play the game as it is**, setup still remembered the
  randomized game it had made last: the next app update, or the code-mod switch, built that one again and chose it.
  Now they build the game the next start plays, and it stays chosen, also when another one is chosen while setup works.
  An update of a randomized game builds the same game again, whatever settings the next new game has, so its saves
  go on. A choice made with an earlier app version counts too.
- **"Hearts only in combat" works with few hearts** (#797, thanks @hazeinhead). The hearts stay on the screen while life is low,
  and three hearts or less counted as low, so early in the game they never went away. Now low is a quarter of the hearts
  or less, or one heart.
- **macOS app made by setup outside a portable release** (a source build's setup): the game looked for its randomized
  games and code-mod builds inside `Wind Waker HD.app` instead of its data folder. Settings › Randomizer listed no games,
  a randomized game or a code-mod build chosen for the next start never started, and a restart into a new one failed.
  The app now uses the data folder, and the builds it starts keep the app's graphics settings. A randomized game chosen
  earlier plays from the next start; Settings › Randomizer switches back to the game as it is. Games and saves stay where
  they are. The downloaded releases are portable and were not affected.
- **Decomp version: "Keep game speed" works with true 60 fps logic** (#178, thanks @krittinen). With Graphics ›
  Frame rate › 60 fps (true logic) the setting could not be turned on, although the performance overlay recommended
  it, so a computer that drew fewer than 60 frames a second ran the whole game slower (a Steam Deck at about 53 fps:
  26 instead of 30 game steps a second). Now it works there too: a moment that doesn't fit in time runs as one
  30 fps step instead of two steps (the converted actors take one full step, as in menus and stage changes), so the game keeps
  its speed and only that moment is shown at 30 fps. Measured on a Mac with an added render load (about 50 fps): 30.0
  instead of 24.8 game steps a second, the same frame rate. 120 fps (true logic) runs all four steps of a frame or
  one. Settings explains it under the option.
- **Mod actors: the Boomerang locks onto mod enemies and boss weak points.** Sweeping the Boomerang's aim over a
  combat mod actor or a boss body's hit zone now locks it like a game enemy, so one throw can hit several. Before, the aim passed over them without a lock and only
  a straight throw hit them.

- **Portable save states keep mod progress.** A portable state (the normal Save, Quick save, the automatic saves,
  Last session) now also keeps the progress of the installed story mods at the moment it is made: a mod dungeon's
  opened chests, doors, switches, keys and dungeon items (including the room Link is in, not saved anywhere yet), mod
  items such as the Rime Boomerang with their bag places and buttons, quests, letters and charts, and where a Quest
  Log continues in a mod stage. Before, a state made in a mod dungeon came back with the dungeon as last saved in
  the Quest Log, so a run without an in-game save was lost. The progress goes into a small file beside the state
  (`slotN.wwstate.records`); loading puts it back after the state's own progress. As with the game's progress, the
  Quest Log in `cking.sav` only changes when you save in game. Progress of a mod that isn't installed is kept (it
  comes back once the mod is installed and you save) and a notice names the mod. An older state without the file
  still loads; mod progress is then as last saved in the Quest Log, and a notice says so once per session.
  "Copy save for bug report" lists the file too. (`docs/portable-save-states.md`, "Mod progress".)

- **Mod stages: two door softlocks.**
  - **A door opened from a moving piece.** When Link came into a mod stage (a warp, a continue, a stage change) onto
    a moving piece such as floor spikes, a platform or a lift, and opened a door from there before stepping on the
    room's floor, the door's scene never ended. The lock opened, but the door stayed shut and Link stayed in front of
    it (the Rime Observatory's boss door, whose landing has floor spikes). The game loads the rooms behind a room's
    doors from the floor under Link, and a moving piece's collision doesn't say which room it belongs to. In a mod
    stage the rooms of the room Link is in are now loaded while he stands on such a piece (the log says
    `[mod-stages] room N: its room list loaded`).
  - **A door behind a shut gate.** A plain door with a shutter or big gate in front of it offered A while the gate was
    shut, and Link walked into the gate and the scene never ended. Such a door now takes the gate's switch as its bars
    on that side, so it opens only after the gate does. Check names a gate in front of a key, boss or enemies door, or
    behind a boss door, which can't work this way (`docs/mod-stages.md`, "Gates and camera shots").
- **Mods: the log says what became of every moving-piece texture** (follow-up to #772). A mod stage's
  `actor_textures` for its moving pieces and gates shared one log budget of 64 lines with every bind, so in a
  dungeon whose floor spikes are created again on each room change the lines about the moving platform and the
  Beamos were never written, and a picture that did not show gave no reason. Now each texture gets its own lines
  per visit of the stage (binds, refusals with the check that failed, a picture lost at a material refresh), and on
  leaving the stage one line per texture in scope says how often it was bound or why it never was (no instance
  created, or the refusal). The SDK's targets table now says that the moving platform's glowing orange key pattern
  is a mask the picture can't change.

- **GameCube player models: a pack's own eyes and casual clothes** (#783, thanks @Tommy-See). The converter
  (Mods › Install from a file or folder) now also takes a pack's repainted pupil (`hitomi`) and all the eye shapes
  of a blink when a pack paints them over only a little: before, a custom pupil such as the Wolf Link pack's blue
  one stayed the game's dark one and sat in the wrong place in the pack's eyes, and some blink frames showed the
  game's eye shapes. A pack that lays Link's body out anew but leaves the game's own casual clothes texture with it
  (a "hero clothes only" pack such as Wolf Link "Without Shirt") no longer shows scrambled colours in the island
  clothes: the hero clothes' texture is used for both, and the conversion report says so. Packs that keep the
  game's own pictures convert exactly as before (checked with the original `Link.arc`). Packs converted with an
  older version take the fix with **Convert again** on their page.
- **A missing message no longer stalls the game** (#740). When the game asks for a numbered message (an item's
  "You got ..." message, a talk) that its text doesn't have, for example from a broken or foreign language pack or
  a seed made for other text, the event waiting for it never ended: a chest closed its message box at once and Link
  stayed in his get pose without the item. The port now shows a short stand-in line, "(This message is missing from
  the game's text.)", in an ordinary message box, so the event goes on and the item is given; the log names the
  missing message once (`[text] message 00165 is missing ...`). USA, EU and JP. Text mods themselves are merged per
  message (below), so this is only the safety net.
- **Text mods no longer softlock a randomized game's dungeon-item chests** (#740, thanks
  the reporter, who found the cause). A content mod that replaces the game's text (a 2D language pack such as
  `permanent_2d_UsEnglish.pack`, for example a player model's gender-adjusted dialogue) replaced the whole file, so
  the messages a randomized game adds for its own items (the dungeon keys, maps and compasses: "You got a Dragon
  Roost Cavern Small Key!") were gone. Opening such a chest closed the message box at once, Link stayed in his get
  pose and the item was never given. A text mod's pack is now merged per message over the pack the game would read
  without it (the seed's, a language source's or the installed game's): the lines the mod changed win, every other
  message stays, and the mod's copy of a game line doesn't undo a seed's change. A message file of the mod that
  can't be read is taken from that pack instead. The merged pack is built once and kept in
  `ModManager/TextCache`; the log says `[text] ... merged per message`.
- **Code-mod audio no longer drops a 3 ms frame now and then.** The port mixed a code (guest) mod's audio streams
  only when no `wwhd_audio_*` call was busy at that moment; otherwise it played the game's sound alone for that
  3 ms audio frame and the music had a short gap (about once a minute for a mod that calls 2 or 3 times a step,
  more often with more calls). Each stream is now a lock-free queue between the mod's calls and the mixer, so the
  mixer never waits and never skips, and the mod's calls no longer get "busy" because the mixer is running.
- **Linux: the decomp version no longer crashes at start** (#178, thanks @krittinen). On Linux (seen on a Steam
  Deck) the decomp version crashed while Vulkan was starting, in a thread of the graphics driver; the standard
  version was fine. Each part of the decompiled game kept two small per-thread tables for its text strings, about
  9 MB of per-thread data in all, and on Linux that is taken out of every thread's stack, so threads the driver
  starts with a normal stack had almost none left. The tables are now made when a thread first needs them, the
  per-thread data is a few dozen KB, and setup refuses a decomp build whose per-thread data would still be too big.
- **A code mod with a dungeon was skipped for its room pictures.** A code (guest) mod's package counted every PNG
  in `assets/` and `textures/` as a HUD texture (at most 32 and 16 MiB decoded), so a mod stage's room pictures
  pushed it over and the manager skipped the whole package ("Guest package HUD textures exceed 16 MiB decoded").
  The pictures the package's stage rooms (`textures`, `extra_materials`) and `actor_textures` name are now checked
  by their own limits only; the HUD limits stay for the package's other images.
- **Steam Deck: Steam's menus no longer control the game** (#757, thanks @krittinen). In Steam's Gaming Mode the
  game kept reacting to the controller while the Steam menu, the Quick Access menu or the Home overlay was open,
  also with Controls › Controller input in the background off: Steam draws these menus over the game without
  taking the window's focus, and since #566 the game also reads the Deck's gyro directly. The game now reads
  gamescope's focus and pauses the controllers while Steam's menus have the input (held buttons are let go, rumble
  and gyro stop, the button that closes the menu stays Steam's until released); the log says `[input] Steam
  overlay open: controller input paused` / `closed: controller input resumed`. `WWHD_STEAM_OVERLAY=0` turns it
  off; desktops are unchanged.
- **Steam Deck: the Steam button no longer opens Settings in Gaming Mode** (#757, thanks @krittinen). In Steam's
  Gaming Mode the Steam button reached the game as the controller's Home / Guide button, so it opened the port's
  Settings over Steam's own menu. The port now leaves the button to Steam there (Gaming Mode is detected as for
  the fix above, through gamescope). Settings still opens with the **View** button held for half a second, Esc /
  F1, or any button bound to Settings in Shortcuts. The new **Controls › Controller › Home / Guide button**
  (Automatic / On / Off) changes this: Automatic (default) is off in Gaming Mode and on everywhere else; it is
  saved with the controls. The log says `[input] Home / Guide button ignored ...` when the button is set aside.
- **Decomp version on Windows: Link's roll, ledge climb and ladder played no animation.** Link held the first
  picture of the move and snapped to the next one at its end; looping moves (running, waiting) played. Fast mode
  called some functions natively with more arguments than they take, which reads the right values on macOS, Linux
  and Android but shifts every floating-point argument one place on Windows x86-64: the clamp that keeps a one-shot
  animation's frame in range always gave its first frame. Those calls now go the normal way on Windows. Only the
  decomp version on Windows x86-64 was affected.
- **Instant text and No text pauses outside talks** (#753). Both mods (Settings › Mods) only acted while the talk
  window was the active message window, so item-get, chest and other event messages kept typing letter by letter
  and kept their built-in pauses (No text pauses only took effect after a first talk). They now act on every message
  window while a message is shown and as soon as they are switched on; Instant text also shows the rest of an
  item-get message at once, which the message's own "type the rest" mark had kept typing. Choices and the waits for
  a button stay. `WWHD_INSTANT_TEXT_LOG=1` now logs every message.
- **Mod stages: a hub with many doors loads.** Each room archive of a mod stage carried the kit room's whole room
  model (all its textures and models, about 22 MB for even the smallest room), and the game loads a room together
  with every room behind its doors and joins: a hub with six or more of them ran out of the game's memory for room
  archives and the game halted (`d_s_room.cpp:637 "fileList != (0)"`). A room archive now holds only what the room
  draws (its ground model, the kit materials and textures it uses, new pictures with their mip chains, the shader
  archives), so its size follows the room: the Rime Observatory's rooms went from 22 MB to 7 to 15 MB, and its hub
  with eight loaded rooms now loads. `check_stage` warns about a room whose loaded rooms are estimated over the
  limit (about 96 MiB with the stage archive), and the game's log gives each room's built size. See
  docs/mod-stages.md, "Memory".
- **Faster rendering: shadows no longer step during camera pans** (decomp version; #745, thanks @radialmonster).
  With **Faster rendering (replays unchanged draws)** on, shadows moved with the camera only at the game's 30 Hz
  rate while it panned, and looked jerky; with it off they were smooth. The in-between frames looked the shadows
  up with the camera of the game's last step. They now use their own camera, as the frames drawn in full do. This
  costs about 10 µs per in-between frame.
- **Steam Deck and Linux: the decomp version stopped at start** (#178, thanks @krittinen). Right after the
  graphics started, the decomp version built by setup on Linux stopped with `indirect branch to unknown address
  05760CB0`. Setup's Linux compiler (zig) places the game program below 4 GB, where the decompiled code took the
  program's own functions and texts for game addresses: a game constructor handed to the game's array helper
  arrived as a number that is no game function. They are now told apart by where the program starts; macOS,
  Windows and Android were not affected.
- **Steam Deck and Linux: the decomp version stopped at start with signal 4** (#178, thanks @krittinen). With the
  fix above, the game got as far as starting its audio threads and then stopped with `CRASH: signal 4` (an illegal
  instruction). Two decompiled functions (the shadow set-up and the debug parameter tree) passed a game text's game address as if it were one
  of the program's own texts. Below 4 GB the program could not tell the two apart, looked for a text that doesn't
  exist and stopped on purpose. Both functions now pass the text itself. Setup also links the Linux decomp version
  as a position-independent program, which Linux loads above 4 GB as on the other systems, so the program's own
  addresses and the game's never overlap again (should that link fail, setup links as before and notes it in
  setup.log). macOS, Windows and Android were not affected.
- **Steam Deck and Linux: the decomp version's link step** (#178, thanks @krittinen). Building the decomp version
  stopped at "Linking the decomp version..." with `failed to open object ...: ProcessFdQuotaExceeded`: the Linux
  linker (zig's) keeps all of its about 1500 input files open at once, more than the 1024 open files SteamOS and
  many desktop Linux systems allow a program by default. Setup now raises its own open-file limit to what the
  system allows (setup.log notes it; on macOS too, where the default is 256), and where that is still too low it
  links the game's objects from archives instead, which makes the same game. Should the linker still run out of
  open files, setup says how to raise the limit (`ulimit -n 65536`).
- **Mod stages: the lava glows.** A mod stage's `lava` showed only the dark moving crust, without Dragon Roost's
  bright yellow glow. The glow is the game's glowing domes, which it scatters along a room path, and the stage had
  none: the port now gives each lava floor a path over its area, so it looks as the game's lava rooms do.
- **The mouse pointer now shows in the item menu with the mouse camera** (#733, thanks @flinterwood). With the mouse
  camera holding the pointer, opening the item menu (or the map, the bottles, the other menus on the GamePad's touch
  screen, and the item menu's settings page) left it hidden, so items could not be dragged with the mouse; only
  opening and closing Settings (F1) showed it, and then it stayed shown in play. Now such a menu frees the pointer and
  shows it while you play with the keyboard and mouse (with a controller it stays hidden until the mouse moves), and
  play captures it again when the menu closes, as it does after closing Settings. Mouse buttons bound to game buttons
  keep working in the menu, a click there no longer captures the pointer, and Esc still frees it for good.
- **Vulkan: crash in the NVIDIA driver with Dynamic resolution on** (#728, thanks @mobby45). With Dynamic resolution
  set to "Down to 75%" (or 50%), the game could crash at start or when the setting was changed (`nvoglv64.dll`, right
  after "render target images of the neighbouring levels made ahead"; reproduced with Cloud shadows on). The images kept for the
  neighbouring resolution levels were given every view of their render target, also the cloud shadows' depth view
  and the depth copy's source views, whose keys were then read as a view type the driver does not know. They now get
  only the texture views; the others are made when first used. Other drivers (MoltenVK) only reported the invalid
  view.

- **Randomizer: the game would not start after a randomized game's folder was deleted by hand** (reported on Discord,
  Windows). Deleting a seed's folder in Explorer (`randomizer/seeds/<id>`) while it was the one the game starts left
  only "Wind Waker HD: prepare this seed ... does not match the prepared executable" and **Quit**. Now the game starts
  the normal game instead, with its own saves, and says once that the seed's files are missing (the normal game's
  build when it is ready, else the installed game). A randomized game's build that finds its files gone offers
  **Play the normal game** or Quit; the message for a seed with other files in its place now says what to choose in
  setup. The setup window's Randomized games page and `setup --list-seeds` show such a seed as missing (`"missing":
  true`), and **Delete...** / `--delete-seed` now forget it even when it was the one being played (the game as it is
  is chosen first). The seed's own saves (`save-randomizer-<sha>`) and the normal saves stay. The decomp version no
  longer says a seed is selected when its files are gone, and making the same seed again restores a folder whose
  files were deleted.
- **Decomp version: the GamePad window no longer blinks black with "Faster rendering"** (#720, thanks
  @radialmonster). With **Faster rendering (replays unchanged draws)** on, the GamePad picture went black for a 30 Hz
  frame's in-between pictures every second or two (more often at high frame rates). It happened when the GPU work was
  submitted in the middle of the GamePad's draw list. The in-between pictures then drew that list again in full after
  replaying the TV's lists, but the replays had only restored the shader constants those lists set, not the rest of
  the GPU state, so the GamePad list drew with the wrong state and nothing showed. A replayed list now leaves all the
  GPU state it set. On a Mac (240 fps setting, Outset, 10,000 frames): 29 black flashes before, none in two runs after,
  and replays cost no extra time.
- **Windows: the decomp version from a long folder path** (v0.5.3 development build, the release unzipped by
  Extract All into Downloads: a folder inside a folder of the same name). Setup stopped at "Preparing the decompiled
  source" with `spec include not found: ...\data\decomp-src\78fc1fc0043b\tools\verify\units\lib2_agl_18\nulltrap_witness_000_...txt`
  although the file was there: that path is 273 characters long, and Windows (without long paths enabled) reports
  files beyond 260 characters as missing to programs that use ordinary paths. The decompilation's tools and the
  decomp build now open its deepest files with Windows' extended-length paths, as setup's own unpacking already did,
  so the decomp version builds from such a folder. A data folder that is still too deep for the build (more than 164
  characters) stops setup before its first step with a clear message: move the Wind Waker HD folder to a shorter place
  such as `C:\Games\WindWakerHD`, with its files directly inside (it also says when the folder is inside a folder of
  the same name). With long paths enabled in Windows nothing is too deep; setup only reads that setting.
- **Decomp version on Linux and the Steam Deck: setup stopped at "Checking the decompiled calls against your game"**
  (#178, Steam Deck with Bazzite, the release on an SD card). `decl_table.py: decl_lint.py failed (exit 2)`, and
  `decl_lint.log` listed every one of the 2253 decompiled sources with `<source>:1:1: error: FileNotFound`. The cause
  was neither the SD card nor the spaces in the folder name: the declaration table checks each source with
  `clang++ -fsyntax-only`, which on Linux is zig's `zig c++`, and zig 0.16 runs clang's check and then reports
  `FileNotFound` for the object file such a check never writes, for every source and in every folder. The work
  folder's `clang++` script now drops that one line and exits as clang did, so a real compile error still fails the
  step. The decomp version's setup on Linux and the Steam Deck can now finish this step (from any drive or folder).
- **Decomp version: a big stutter every few seconds** (reported on Discord, Windows 11). Every 300 frames (every 5 s at
  60 fps, 2.5 s at 120 fps, 10 s at 30 fps) the decomp version's native-draw path wrote a block of about 20 long
  statistics lines (`[native-draw] ... last 300 frames`, `[j3d-desc]`, `[native-pass]`, `[j3d-d1]`,
  `[j3d-desc-depth]`, `[pkt-persist]`, `[pardecide-s1]`) to the log and the console on the render thread, at the
  swap, while every other thread that logged waited. On Windows the console write is unbuffered and slow: the
  report showed frames of up to 136 ms (on a Mac with a slow console in its place, 37 ms instead of 16.7). These lines are now off by default; they come back with **Settings › Graphics ›
  Detailed performance profiling** or `WWHD_RENDER_STATS=1` (`=0`: never). The Metal renderer's `[gfx] frame ...`
  block every 300 frames is under the same switch. Also, the log no longer writes on the thread that logs: a
  line is formatted and queued, and a writer thread writes the log file and the console in order (a crash still
  writes the last lines to the crash log, and quitting writes everything queued first). `WWHD_LOG_SYNC=1` writes on
  the calling thread as before.
- **No crash in the Rito Aerie cutscene on Dragon Roost Island late in the story** (#707, thanks
  @leonardobailon64). Link's cutscene animations are in two archives, and the game switches to the second for good
  once Aryll is rescued in the Forsaken Fortress. On a save where the first meeting in the Rito Aerie (Quill bringing
  Link to the chieftain) was never watched, that early cutscene plays again after the rescue and asks the second
  archive for the first one's animations: it got a texture animation instead and crashed in the middle of the
  cutscene, with every renderer and frame rate. This is a bug of the original game's own code, so the fix is part of
  **Settings › Mods › Fix original game bugs** (on by default): Link's cutscene lookups take the animation from the
  other archive when the selected one has a different kind of file under that number, and the cutscene plays with
  Link's right animations. Normal play order is unchanged. With the setting off the game plays like the original,
  including this crash.
- **Setup window, Randomized games › New game: every setting can be changed.** *Path hints* could not be set (the
  randomizer's own name table spells it "Path ints"), and choosing *Swordless* made the settings unreadable until
  they were reset (the starting sword stayed in the starting items, which the randomizer refuses with Swordless:
  the sword and the Hurricane Spin are now taken out, as the PC randomizer does). *Required bosses' items*, *Outset
  pig colour* and *First-person camera* never showed (no name, or another spelling, in the randomizer's table), and
  *Start with a random item-sliding item* was missing; all of them show now. Only race mode (no spoiler log) stays
  out: the port refuses it.
- **PC-mode GameCube adapters work on the Mac with their real layout** (#556, thanks @zeldafan2000). macOS describes
  these adapters (Mayflash-style, USB ID 0079 1843/1844/1846, "GameCube Controller Adapter") only as a generic
  controller, and the game read that description: the C-stick ran backwards, the control stick moved Link at a crawl
  (its range was read wrong), the face buttons were mixed up and L/R did nothing. The game now reads these adapters
  directly, in the layout SDL uses for them: A, B, X, Y, Z, Start and the D-pad as printed, both sticks over their
  full range (centred where they rest when the adapter starts, reaching full deflection), analog L/R with their
  clicks, and each port in use as a controller of its own ("GameCube Controller Adapter (port 1)", with the GameCube
  layout set up automatically). macOS's generic copy is left out so nothing is read twice. Bindings you made for the
  generic "GameCube Controller Adapter" are kept but no longer used. `WWHD_HID_DUMP=1` logs what a HID controller
  reports (its elements once, raw values as they change) for bug reports; see
  [GameCube controller](docs/gamecube-controller.md#pc-mode-adapters-on-macos).
- **Decomp version: the rat's trapdoor in Windfall's jail (`Nzfall`) no longer animates a stray model** (#705,
  thanks @radialmonster). The game's animation helper for this object takes one more value than the decomp version
  gave it: a second model to animate, which the trapdoor doesn't have (the original passes none). The decomp version
  left that value as whatever was in memory there, so when the trapdoor changed its animation it could also animate
  some other actor's model, or crash. Setup's model preparation hit this on Windows right after the `NpcSo` actors: an access violation, and `Nzfall:FFFFFFFF:0:0` was skipped. It now passes "none", as the original
  does. The trapdoor in Windfall's jail (`Pnezumi`, where Tingle is held) runs the same code in play. The
  recompiled (standard) version was not affected.
- **Setup's model preparation no longer skips `Vtil:vtil1.bdl` or another object's model** (#703, thanks
  @radialmonster). When the title's story intro came while the preparation was drawing an object's models, it put the
  object aside, released it and tried it again after the intro. The released object was still listed in the game's
  resource table storage, which the preparation looked objects up in, so it took the object for one the game still
  held and later drew its models from memory that had been freed: an access violation in the model drawing,
  `Vtil:vtil1.bdl` in a Windows run. The preparation now looks objects up only among the ones the game holds, so an
  object put aside for the intro is loaded again and drawn as usual. Play itself is unchanged.
- **Setup's model preparation no longer skips actors it does not need to** (#697, thanks @radialmonster). Setup
  prepares the actors' models by showing each one at the title screen, one after the other. Three of them stopped it,
  though none was at fault: `Hsh2` ("indirect branch to unknown address 00300000"), `Bms2` (an access violation) and
  `woodbx` (no progress for 60 s). Every 70 seconds or so (in game time) the title plays its story intro, which makes
  the title's actors anew, Link among them; the preparation took the new ones for its own and deleted them with the
  actor it was showing, so the camera called into a deleted Link, or the intro never finished and the stage visits
  after the actors waited for it. The preparation now pauses its actors while the intro runs and goes on after it. And
  Kalle Demos (`Bkm`) makes his hands and feet after he appears; the preparation deleted him before they came up, and
  a hand left without him stopped the game at the next actor (`Bms2`). The preparation now waits for what an actor
  makes and deletes it with the actor. Play itself is unchanged.
- **Setup's model preparation no longer fails now and then before it starts** (#690). The preparation draws the
  models from the title screen and presses A to get past the notice screen at start. If one of those presses came
  just as the title appeared, the title took it as "start the game" and opened the file select ("Name"); the
  preparation never began, setup waited five minutes, found nothing to skip and gave up on the models. The presses
  now stop as soon as the game heads for the title. If the title still leaves for the file select, the attempt ends
  at once and setup starts it again (up to three times in a row) instead of failing; later in the preparation it
  goes on where it was, with nothing skipped. Play itself is unchanged.
- **Mouse camera: first person and aiming now turn exactly as far as the camera on foot.** With the same Mouse
  sensitivity, first person and the item aims could turn noticeably less than the camera on foot. Mouse movement
  that arrived while the game read the controller a second time in a logic step was thrown away in first person.
  That happens with a Pro Controller connected, with code mods and story mods that read the input, while climbing
  and, above all, in the decomp version's true 60 / 120 fps logic, which reads on every step. There, first person
  also turned by only part of the movement, because the game moves first-person
  aiming by a share of the step. Movement now carries over to the next step, and in true 60 it is spread over the
  frame's steps, so one mouse point turns the view by the sensitivity's degrees at every frame rate. The camera on
  foot also no longer loses the first 1/30 s of a movement from rest. Releases before v0.5.2 aimed first person
  through an emulated right stick that ignored Mouse sensitivity and topped out at 108 degrees a second; v0.5.2
  already replaced it.
- **Decomp version: setup's model preparation no longer stops on some stage rooms with "Latte GLSL translation
  failed"** (#682, thanks @radialmonster). The decomp version's native renderer (Vulkan) keeps a description of each
  J3D material draw and reuses it while the material's objects stay at the same addresses. A room or model loaded
  where another one had been (setup's model sweep loads one after the other: Cave10 after Cave09, I_SubAN, TF_06)
  could leave those addresses unchanged but rewrite the shader's display list with the new room's programs. The
  description kept the old program addresses, so the draw translated whatever lay there now: the game stopped, or
  crashed while translating (at `M_DragB_Stage`, reported as `QuadRenderer::draw`). A described draw now also checks
  that list against its bytes and describes the draw again when it changed. The recompiled version, and Metal, are
  unchanged (`WWHD_NATIVE_J3D_DESC_LISTCHECK=0` turns the check off).
- **Setup's model preparation no longer stops at a sea stage resource now and then** (#686). The preparation draws
  the models from the title screen, and about every half minute of game time the title plays its idle story intro.
  Leaving the title releases its own copy of the sea's stage resources, and that release frees every heap the game
  keeps for the sea's island models (the `LOD` archives). When the intro came while the preparation had one of those
  loaded, its own release later freed them a second time and the game stopped ("indirect branch to unknown address
  00000000" in `deletePathRes`, at a different sea archive each time); models drawn from the title's sea resources
  at that moment could stop it as well (`sea_Stage:vr_sky.bmd`). It depended on how busy the computer was, so it
  came and went. The preparation now finishes or puts back what it has loaded when the title starts a scene change,
  and goes on once the title is back. Play itself is unchanged (`WWHD_DSWEEP_SCENE_GUARD=0` brings back the old
  behaviour, for testing).
- **Moon jump: no more softlock when Link touches lava** (#616, thanks @swinter-code). Holding the moon jump as
  Link fell into lava (in Dragon Roost Cavern, for example) skipped the burn and the return to the room's entrance:
  afterwards only the moon jump moved Link, and saving was refused because the game still thought an event was
  running. The moon jump now leaves Link alone while he takes damage, during his lava, freeze and death sequences,
  and while an event or cutscene runs (talks too). It works again as soon as he is back in play.
- **Frame interpolation: distant grass and bushes no longer flicker at 120 / 240 fps with a wider field of view**
  (#656, thanks @Ren148). With a gameplay FOV scale above 100 %, the in-between frames that 120 and 240 fps add
  decided what to draw with the original, narrower view, while showing the wider one. Tall grass, bushes and
  flowers near the edges of the picture were then drawn in some frames and missing in others. These frames now
  decide with the view they show. At 30 fps, and at a FOV scale of 100 % with 16:9 or a wider aspect ratio, nothing
  changes.
- **Achievements: "Love Letters" no longer unlocks with the Note to Mom's Piece of Heart** (#650, thanks @rnp509). It
  checked the reply letter to the Note to Mom (from Baito's mother) instead of Maggie's quest. It now unlocks when
  Moblin's Letter has been handed to Maggie, the same check Maggie makes before she gives her Piece of Heart. Already
  earned achievements are kept.
- **Settings: the face button colour options are dimmed when they have no effect** (#584, thanks @jamescastells).
  With Button prompts set to Original (or Keyboard / mouse, or an automatic look that resolves to one of them) the
  game's own buttons are shown and the colour options do nothing, but they stayed active. They are now dimmed there,
  with a note: "Face button colours" works with the Xbox and PlayStation looks (GameCube buttons always have their
  own colours), "Coloured face button text" with those and GameCube. In the in-game settings, the macOS Controls
  window and the item menu's settings page; the saved choices are kept.
- **Windows: "HDR (scRGB)" can be chosen with Windows HDR on** (#593, thanks @jlchips). The game used SDL's "HDR
  enabled" flag, which only means the monitor reports a peak brightness above the Windows SDR content brightness,
  and which keeps the values of the monitor the window was created on. With Use HDR on, the HDR choice could stay
  greyed out (hard to see in the menu style, so clicks seemed to do nothing) under the wrong hint "Enable HDR in
  Windows". The game now asks Windows (DXGI) whether the monitor the window is on is in HDR mode, checks again when
  the window moves to another monitor, displays change or the game regains focus, and lets you choose HDR whenever
  the GPU offers scRGB or HDR10; with Use HDR off it shows a warning instead of locking the option. A saved HDR
  choice is no longer switched to SDR at start because of SDL's flag. Dimmed (unavailable) controls in the settings
  are now clearly dimmed. The `[HDR]` log lines name the display, its DXGI colour space, reported peak and SDR
  white, and the headroom. See [docs/hdr.md](docs/hdr.md).
- **Frame interpolation: the camera no longer turns choppily along walls above 30 fps** (#585, thanks @PeonTheGrate
  for the report and the video). When the camera touches a wall the game pulls it in front of the wall, and those
  steps were drawn exactly so the in-between frames could not end up inside the wall; turning the camera along a
  wall does that on almost every step, so the camera moved in 30 fps steps there. Those steps are blended now, with
  the in-between frames never further from Link than both game steps (so not inside the wall). The first pull-in
  onto a wall, a sudden jump of more than 30 % and cutscene cuts are still drawn exactly. `WWHD_INTERP_CAM_WALL=0`
  restores the old behaviour.
- **Lighting: no dotted grid in the ambient occlusion at 2x and 3x** (#631, thanks @itsarahtonin for the fix, #632).
  At higher internal resolutions the blur of the AO and sun-shadow light buffer read its taps off the console's
  texel grid, which left a faint dotted pattern wherever the AO is partly dark. The taps now read the console's grid
  at whole-number scales (fractional scales keep the previous filter, 1x is unchanged), so the AO looks as it does at
  1x; Metal and Vulkan.
- **Portable release: the shortcut has the game's icon** (#660, thanks @joonkimdmd). The shortcut setup offers at
  the end (Start menu, applications menu, Applications folder) showed the release launcher's plain icon. It now
  shows the game's own icon, made from your game files as the per-user install's shortcuts already do: on Windows
  the Start menu shortcut, on Linux the menu entry (`Icon=`), and on macOS the Applications entry, now a small app
  of its own that starts the release's app (a link while the game is not set up yet). A shortcut made by an
  earlier setup gets the icon at the next repair or update.
- **GameCube button prompts: X, Y and Z no longer cover the item icons** (#669, thanks @rnp509). With **Controls ›
  Button prompts › GameCube**, the X and Y beans and the purple Z plate were drawn on top of the items on those
  buttons (the bow, the bombs, the hookshot), so the item could hardly be seen. They are drawn behind their item
  again, as the original plates and the Xbox and PlayStation looks do; with an empty slot the button looks as
  before. A, B and the R plate are unchanged, at every aspect ratio.
- **Windows: the decomp version builds again** (#678, thanks @radialmonster). Two of the steps where setup's
  "Also build the decomp version" stopped on Windows are fixed. One file of the decompilation (`d/d_snap.cpp`) used
  `std::pair` without including `<utility>`, which llvm-mingw's C++ library does not include on its own; the
  decompilation now includes it (ZeldaWWHDDecomp/wwhd#4). And the final link failed with 29 "duplicate symbol"
  errors for `.weak.gmem_frame_info.default..refptr.g_decomp_call_tab`: every game unit had its own weak copy of
  `gmem_frame_info`, and on Windows each copy also defines a helper symbol with the same name in every unit. The
  units now only refer to it, and the runtime defines it once. macOS, Linux and Android build as before.
  One more file stopped it: the decompilation's `c_lib_callsig_t60.h` (true 60's call-site log) included
  `<dlfcn.h>`, which Windows doesn't have, for one offset in a log line; on Windows it now takes the offset from the
  exe's image base (radialmonster's fix).
- **Mod items: a new item's caption no longer takes the controls.** When a mod gave Link an item while you were playing, its
  caption took the stick and all buttons until you pressed A or B, and the game went on: in a fight Link just stood there. The
  caption was also only on the GamePad's picture, so you may not have seen why. Now it stands at the top of the picture you play
  on, smaller, and you keep control: A, B or a tap closes it, or it goes by itself after a few seconds.
- **Mod stages: no crash on a kit material without textures.** Building a room whose kit room has a material without any
  texture, such as the even colour of Fairy01's water, stopped the build with an error. Now it is copied as it is.

### Build and testing

- `WWHD_MOD_ACTOR_HEAPS=1` no longer crashes a build without code-mod support (or without mod actors) during play:
  the heap sample waits until the mod actors are set up.
- **Releases from a green dry run** (#657). A release tag now publishes the already checked files of a green dry
  run of the same commit (started with `version` set to the release, e.g. `v0.6.0`) instead of building every
  platform again; the files are checked again (names, version, signatures, the guard) before publishing. Without such
  a dry run the tag builds as before.
- **Windows compile check of the decomp version** (#678). A new CI workflow (`decomp-windows`) compiles every
  decompiled source of every game unit with the pinned llvm-mingw and setup's exact Windows options, for x86-64
  (fast mode, plus a link of five merged units that catches duplicate symbols like #684) and arm64 (plain build).
  It runs on Linux without the game, on pull requests that touch the decompilation or the decomp build and on every
  push to devel and main, so a header Windows doesn't have or a libc++ difference shows up before a release instead
  of in setup on a player's PC. Run it by hand with `tools/decomp_build/windows_compile_check.py`.

## v0.5.3

A fix release for setup on Windows; the game itself is unchanged from v0.5.2.

### Fixed

- **Windows: setup no longer stops with "The game folder ...data\bin is in use" after linking** (#674, #672, thanks
  @Killjoy7530 and @jhsousa3838-dotcom). Setup links the new game into `data\bin.staging`, starts it once to check
  it, and then renames the folder to `data\bin`. Right after that check run, Windows (usually Windows Defender
  scanning the new program) can keep the game open for a few seconds, so the rename failed with "Access is denied"
  although nothing was running, both on a fresh install and on an update. Setup now waits and tries again for up to
  about half a minute; if the folder is still locked, the message also suggests excluding the game folder from the
  antivirus for a moment. Your game before the update stays unchanged either way.

## v0.5.2

### Thanks

Thanks to everyone who sent code for this release:
- @fayep: an iPhone as the Wii U GamePad (#488, #507, #509, #534), the Metal shader library built by setup (#505),
  less Metal memory and a leak fix (#501, #503), the Metal fault on older iPads (#520), Metal-only builds (#508),
  holding Select for Settings (#527), no picture-in-picture box at Game Over (#528), Story Notebook icons (#589),
  GamePad touch claims for mods (#549), and faster CI and tests (#515, #517, #530)
- @DaniXK-96: less render-thread CPU per draw (#400), Grass draw distance (#401), renderer and build options for
  experiments (#402)
- @itsarahtonin: prompts that follow the controller in use (#462), the GameCube A in the action hint (#460), the
  settings page's held stick (#463), the full save state crash (#456)
- @DynDec: support for the Japanese release (#575)
- @themelektaus: the randomizer fix for European and Japanese games (#629, for #628)
- @davidsgullick: controller rumble on macOS again (#464)
- @rhemfur: the save folder also applies from launchers (#485)
- @RivierGrullon: the Quit Game shortcut (#537)

Some features in this release come from other projects, with their authors' code or ideas:
- **@mkooner's VR-WakerHD**: multithreaded draw recording and draw batching (#606, #608)
- **The GreenNaugahyde and Nycolazs Android forks**: fewer render passes on Mali and PowerVR (#476)
- **SwitchWakerHD**: the measurements behind less work on the game thread (#550)

And thanks for reports, ideas and testing: @DamnFine815, @darklinkpower, @Eggtooth, @FabricioArroy0, @GoHoo,
@Holiuwu12, @KaitoCrisHub, @LexBoosT, @mi5t, @plxjammerplx, @sebar25, @StevGod, @thejorro, @XAlboX, @xsoalokinx
and @zeldafan2000.

### New

- **Support for the Japanese release** (00050000-10143400, v0; #575, thanks @DynDec). Setup accepts the Japanese
  disc image, the recompiler maps the Japanese code onto the USA addresses (moved play-object members are
  translated), the in-app randomizer works on it, and the overlay loads a system Japanese font when Japanese text is
  needed. Not yet on the Japanese release: catalogue minimap mods, One-screen's controller-free Options, and story
  scene choices. Played from the start through the Forsaken Fortress on Windows; other platforms untested so far.
- **Link's look** (#492). Change the colours of Link's hair, skin, eyes, tunic and hat, undershirt, trousers, boots
  and belt buckle. Link's own textures are recoloured in memory, nothing of the game is stored except the chosen
  colours, and with no colours chosen nothing changes. The look is kept per save file. The colour page shows Link in
  a close camera with the menu on the right in the game's menu style (right stick or L/R turn the camera, A keeps,
  B puts the old look back).
- **macOS: an iPhone as the Wii U GamePad** (#488, #507, #534, thanks @fayep). An iPhone app (built from `ios/`, see
  `ios/README.md`) shows the GamePad picture over Wi-Fi and sends touch, gyro and the buttons of a controller
  attached to the phone, with rumble and the GamePad speaker. A new phone pairs with a 6-digit code shown on the
  Mac. The phone shows the game's GamePad boot image as its background, uses its full height in landscape, and its
  status text is white. The picture is sent at about 2 Mbit/s (854×480; more for a larger picture, between 1.5 and
  6 Mbit/s) with peaks capped at 1.5 times that in any second, so a busy home Wi-Fi no longer leaves it 4–5 seconds
  behind the TV. Needs the Metal renderer; Linux and Windows don't offer it.
- **Make randomized games in the game** (#457, #452). **Settings › Randomizer** is now always there and makes and
  imports randomized games itself: choose Beginner, Standard or Everything, a seed name or a permalink and **Make
  this game**, or **Import seed...** for the official randomizer's output. Setup makes and builds it in the
  background while you keep playing (with progress, Cancel and setup's message if it fails); then **Restart now** or
  later. On Android the phone's setup service builds it (it pauses when the phone gets hot) and the next start of
  the app plays it. The full option pages stay in the setup window.
- **New setting "Fix original game bugs"** (#555, Settings › Mods › Built-in and the in-game settings page, on by
  default). The first fix: the pause menu no longer loses its selection cursor after a door or other scene change
  once you had zoomed into a square on the MAP tab's chart (#336, thanks @XAlboX for the logs and video). Turn it
  off and the game behaves exactly like the original.
- **Settings › Mods › More › Speedrun: Classic Wind Waker (dive and storage)**, off by default (#470, thanks
  @KaitoCrisHub for the request in #405). HD cancels the Wind Waker as soon as Link starts to fall and puts him back
  into his waiting state when a demo ends, which removed the dive out of a ledge climb and dry storage. The switch
  brings back the original GameCube behaviour, the same change the TWWHD Randomizer's Classic mode makes, now for
  the normal game too. It takes effect at once; with it off the game runs exactly as before.
- **New shortcut: Quit Game** (#537, thanks @RivierGrullon). **Settings › Shortcuts › General › Quit Game** opens the
  quit confirmation directly, for example from holding Select and pressing Start. It starts on Cancel; Cancel
  returns to play (or to Settings if you opened it there), Quit closes the game. Unbound by default.
- **Graphics › Grass draw distance** (#401, thanks @DaniXK-96). A new Vulkan setting that skips far tall grass
  patches: All (the original, default), Far 4000, Medium 3000 or Near 2000 units from the camera. In thick grass
  like Forest Haven it saves a lot of render-thread time on slower PCs (46 → 60 fps on an i3 laptop at Near); palms,
  small plants and nearby grass always stay.
- **Updates keep what you have** (#479). A new release offers to update from your earlier release folder, cloned
  where your drive allows (the old release keeps working), otherwise moved after you confirm. It brings over your
  game files, saves, settings, controls, mods, randomized games and shader caches, and only recompiles the parts of
  the game code that changed (on a Mac about 4 s when the game code is unchanged). Prepared shaders survive updates
  that leave the renderer unchanged. Android app updates recompile only changed files and clean up old builds.

### Performance

- **Much less render-thread work through draw batching** (#606, from VR-WakerHD, thanks @mkooner). Runs of draws
  that share all their state are drawn as one instanced draw. At the Outset Island cliff about 4,400 draws a frame
  become 34, which cuts the render thread by about 28 % on a Xiaomi 14 (17.8 → 12.9 ms, now a steady 60 fps there)
  and by 35–45 % on a Mac. The picture is unchanged. On by default in the normal build; `WWHD_VK_BATCH_RUNS=0` turns
  it off.
- **Groundwork for multithreaded draw recording** (#608, from VR-WakerHD, thanks @mkooner). The Vulkan renderer's
  per-draw state and shared caches are ready to be used from more than one thread. Nothing changes for players yet.
- **Phones and the Steam Deck: smoother frame pacing in the normal build** (#574, #576, #577). The pacing part of
  the smooth defaults is on for Android and the Steam Deck: 8 submission slots, submission pool resets on a separate
  thread and display pacing with bounded latency (Xiaomi 14 at 60 fps: +2.2 fps on the cliff, +1.5 fps in the Dragon
  Roost lava room, better p99 and 1 % lows). Graphics are also recorded on a second thread, and short waits for the
  screen (up to 8 ms) wait actively instead of sleeping, since after short sleeps the phone clocked its cores down:
  +8 fps on the cliff (p99 −2.2 ms, 1 % low +3.9 fps) and +6 fps in the lava room. At 30 fps (frame interpolation
  off) the active waiting is off by default, since it made no frames smoother and warmed the phone a little faster;
  the default follows the frame rate setting while you play. `WWHD_VSYNC_HOT_WAIT_US=0` turns the active waiting off,
  and "Smooth frame pacing" off in Settings → Graphics → Advanced turns display pacing off for the lowest latency.
  Desktop computers are not affected.
- **Steam Deck: graphics are recorded on a second thread again by default**, with multi-threaded recording and hot
  vsync waits, as on Android phones. It was switched off as a precaution after the Game Mode start crash (#178); that
  crash's real cause was fixed in how display timings are read. Settings → Graphics → Advanced → "Record graphics on
  a second thread" (or `WWHD_VK_RECORD_WORKER=0`) still turns it off.
- **Vulkan: cheaper window composition** (#598). Putting the TV/GamePad pictures, bars and frames into the window
  does about 60 % less GPU work, pixel-identical. On phones this shows as lower GPU clocks (less heat and battery)
  rather than a higher frame rate. `WWHD_VK_PRESENT_TRIM=0` turns it off.
- **Vulkan: the hidden TV picture is no longer copied every frame** (#599). In one-screen (handheld) mode, as on
  Android phones, the TV picture is only a "playing on the GamePad" screen that nothing displays; its 1080p copy is
  skipped while no screen shows it, and made in the same frame as soon as one does. `WWHD_VK_SKIP_HIDDEN_TV=0` turns
  it off.
- **Vulkan: less render-thread CPU per draw** (#400, thanks @DaniXK-96). Faster shader lookups, buffers that keep
  their size between frames and fewer copies for chunked draws: about 3 % less render-thread time on a laptop
  (i3 + 920MX), the same picture.
- **Vulkan on Mali and PowerVR: fewer render passes** (#476, from the GreenNaugahyde and Nycolazs Android forks).
  About 3 fewer render passes per frame, which saves memory traffic on tile-based phone GPUs. On by default only on
  Mali and PowerVR; elsewhere it measured no gain and stays off. `WWHD_PASS_SUBSET` / `WWHD_PASS_PREFETCH` turn it on
  (1) or off (0) on any GPU.
- **Less work on the game thread** (#550, thanks to SwitchWakerHD for the measurements). Replaced system functions and
  port hooks no longer set up a 4 KB stack frame for their error report (about 15,000–36,000 calls a frame), layout
  panes skip name checks that aren't about them (`WWHD_PANE_NAME_FILTER=0` restores the old path), and write-tracking
  hints no longer update unread statistics. It matters most on slow CPUs.
- **macOS: setup compiles every shader ahead of time with Xcode 26** (#505, thanks @fayep). With Xcode 26 or newer
  installed, setup builds every shader the game uses into one `shaders.metallib`, so the game compiles none at start
  and keeps no shader text in memory (about 130 MB less on an M1 Mac mini). Without Xcode 26 the step is skipped;
  installing it later adds the library on the next setup run. A library built into an Apple TV or iPhone app contains
  shaders made from your game, so such builds are for your own devices only.
- **Metal: about 160 MB less memory with the full shader prebuild** (#503, thanks @fayep). Startup shader replay takes
  about 0.1 s longer.
- **Renderer and build options for experiments** (#402, thanks @DaniXK-96), all off by default: a partial fast path
  (`WWHD_VK_FASTPATH_PARTIAL=1`, 0 mismatches over millions of draws, up to 1.4 ms less render-thread time in busy
  scenes as measured by the author), a fast path oracle (`WWHD_VK_FASTPATH_ORACLE=1`) and draw cost split
  (`WWHD_VK_PROF_SPLIT=1`), `WWHD_PPC_TRACE=OFF` and profile-guided optimisation (`WWHD_PGO_*`), and
  `WWHD_TEST_INPUT_LOG` to record live input as a test scenario. Normal builds are unchanged.

### Improved

- **Minimal performance overlay** (#634). Settings → Graphics → Performance overlay is now Off / Minimal / Full.
  Minimal shows one small line in the top-left corner (frame rate, frame time and the render thread's time per frame)
  and writes no GPU timestamps. The shortcut cycles through the three.
- **Mouse camera: first person and every aim turn like a PC shooter** (#561, thanks @Eggtooth, #558). First person
  and every first-person aim (bow, hookshot, boomerang, grappling hook, telescope, Picto Box) turn directly with the
  mouse at your Mouse sensitivity, with no stick emulation, acceleration or easing, and no gyro setup. Up/down follows
  Invert camera up/down.
- **Mouse aiming works with the game's Options › Gyro off** (#560, thanks @Eggtooth, #525). With the gyro source
  "Mouse aiming", the mouse aims even when the game's own Gyro option is off. Your game's options and save are not
  changed, and controller gyro still follows the game's Gyro option.
- **Button prompts: Automatic follows the controller you're using** (#462, thanks @itsarahtonin; #459). With several
  controllers connected, prompts switch to the controller you last pressed something on. The Steam Input virtual pad
  shows Xbox prompts. The Face buttons preset still uses the first controller.
- **PlayStation prompts for PlayStation controllers on the Mac and on the iPhone GamePad** (#509, thanks @fayep).
  The game shows ✕ ○ □ △ instead of Xbox-style prompts, and the iPhone GamePad app tells the game which controller is
  attached to the phone. Button bindings don't change.
- **Controller bindings follow the controller in use** (#491). The Bindings page opens on the controller in use
  instead of the shared set (seen on an AYN Odin, where only A worked), and the shared set says when the controller in
  use has its own bindings. Recording a binding measures each input against where it rests, so a half-resting
  trigger or a drifting stick no longer blocks the recording or gets recorded instead. If your controller's own
  bindings are broken: Bindings for → your controller → **Use the shared buttons**, or Reset to defaults.
- **21:9 fills 3440×1440 screens** (#495, #490, thanks @thejorro). The 4:3, 16:10, 21:9 and 32:9 presets use the
  window's exact shape when it is within 1 % of the preset. Other window shapes keep the exact preset.
- **Holding Select to open Settings no longer switches to Off-TV Play** (#527, thanks @fayep). While a hold could
  still open Settings, Select stays from the game: a short tap reaches it on release, a hold that opens Settings and
  the tap that closes it never do. Nothing changes when Select is part of another shortcut.
- **Automatic picture-in-picture: no black box at the Game Over save question** (#528, thanks @fayep).
- **Game pages: the game font stays while scrolling, and the cursor reaches the Settings tabs** (#506). On the
  Settings page, Up from the first row moves onto the tab row, so the tabs are reachable without L/R.
- **Pause menu: the cursor comes back if the menu loses its focus** (#510, #454, refs #336, thanks @XAlboX for the
  logs). After long play the pause menu could stay open without its cursor; it now comes back after about a second.
  The cause isn't found yet: `captures/wwhd.log` gets a `[menu-cursor]` line naming what is missing, so please attach
  the log if this happens.
- **Setup retries a game-code file that fails to compile once** (#563, thanks @LexBoosT, #552), for example when the
  PC briefly runs low on memory or a virus scanner holds a file. If it still fails, the error shows the compiler's
  message, and setup.log records the full command.
- **Setup no longer stops when the Python for mods can't be downloaded** (#478, thanks @sebar25 for the report,
  #472). The game is built anyway; the download is retried the first time a mod needs it.

### Fixed

- **Randomized European and Japanese games crashed when a Tingle Statue (and a few other items) was collected**
  (#628, #629, thanks @themelektaus for the fix and @StevGod for the report). Four places (the Dampa pig minigame, the
  two potion shop slots and Zunari's Magic Armor slot) used the USA release's addresses, so the item's number was
  written into another of the randomizer's functions, which could close the game, and those places gave an item the
  spoiler log did not name. Each release's own addresses are used now; USA games are unchanged. Seeds already made
  keep the fault: make a new one.
- **Randomized games crashed at start or ran the original item functions** (#467, thanks @KaitoCrisHub for the
  report, #383). TWWHD Randomizer 1.2.0 points some of the game's tables at its own code through the game file's
  relocation entries, which the port now applies too, so every 1.2.0 seed runs the randomizer's own item functions.
  Unmodified games are byte for byte unchanged. Seeds already made are rebuilt the next time setup prepares them.
- **Frame interpolation now matches 30 fps in more places** (#595, #615, #617, #601, #446). At 60 and 120 fps: sky
  and light colour changes (weather, day/night fade, room and sea light blends, item-get and arrow flashes) no longer
  run 2x–4x too fast; music fades no longer run at double speed (the HD sound player updates once per game step);
  button icons in message boxes animate at the right speed; objects at sea (floating barrels, for example) act on the
  same frames as at 30 fps, since each of the two ocean cameras gets its own visibility check; cut trees come to rest
  at the exact angle (`WWHD_INTERP_TREE_MTX=0` restores the old behaviour); and the pirate ship's sail no longer tears
  (thanks @darklinkpower for the report; a regression in v0.5.1: cloth drawn into two alternating buffers keeps
  switching on every drawn frame). 30 fps is unchanged.
- **The Ballad of Gales arrival whirlwind is heard again at 60 fps** (#533, thanks @DamnFine815). With frame smoothing
  the sound engine heard the camera one game step late, so right after a stage change it dropped sounds that started
  there.
- **Steam Deck: crash at start in Game Mode** (#178, #582, #586, thanks @xsoalokinx for the report and testing).
  Gamescope's Vulkan layer (up to 3.16.31) corrupted memory when the game read past display timings, and the game
  crashed a few seconds after start ("GX2 render thread: POD Vulkan operation failed: -4"). Display timings are now
  read safely and checked before the game paces on them; otherwise it paces on its own CPU-side pacing, so Game Mode
  keeps smooth frame pacing. A log line (`[vulkan display pacing] source: …`) says which one is used.
- **Quick doors: Walk through no longer freezes the game in the Tower of the Gods** (#539, #529, thanks @GoHoo for
  the report and logs). Leaving the map room or the key room through a walk-through door started the hall's scenes
  early; walk-through doors now give the room's new actors the same short wait the door scene does.
- **Full save states load after taking a picto again** (#565). A full state made before the first picto of a session
  could not be loaded after it ("thread JpegEncodeMgrThread … is at a different place"), and the other way round. If a
  full state is still refused, the message names exactly what differs.
- **Loading a full save state in a new session could crash the Vulkan renderer** (#456, thanks @itsarahtonin for the
  report and fix, #451) with "missing sampled texture", when the state was saved while restyled button prompts were
  shown. Such text is now rebuilt from the game's own font after the load.
- **Story Notebook icons in the bag** (#589, thanks @fayep). Each bag place shows one notebook icon (no second,
  flickering copy), the carried letter shows the game's letter icon, and switching between Pro Controller and GamePad
  no longer leaves icons or the notebook page on the other screen.
- **Achievements: Grandma's Secret unlocks when the chest under Grandma's house is opened** (#511).
- **One screen (handheld) mode: the mouse camera works again** (#514, thanks @mi5t). A click in play captures the
  pointer, while clicks in the game's touch menus still act as touches. On Android in One screen mode, a finger in
  those menus goes straight to the game.
- **One-screen mode: no slowdown with the GamePad menu open on Vulkan** (#497, #493, thanks @thejorro), and **no
  flicker in the GamePad bars at resolution scales 3 and 4** (#498): the bar background is captured only from the
  GamePad picture (on Metal too), at most at 1920×1080 and scaled up. The bars look the same.
- **Dual-screen handhelds (AYN Thor style): Select switches between TV and GamePad play again** (#531). One screen
  mode is now off by default when a second screen shows the GamePad picture. If you turned it on yourself, your choice
  is kept.
- **Controllers stopped working after clicking the GamePad window** (#406, thanks @KaitoCrisHub for the report).
  Controllers keep driving the game while either game window is in front. The option is now called **Controller
  input in the background** (Settings › Controls, off by default). Keyboard and mouse still need a game window in
  front.
- **L didn't turn the GamePad page during play** (#483, thanks @KaitoCrisHub for the report, #406). L switches
  between Items and Map again; only with a jump mod on does a shared L1 jump instead.
- **The pause menu cursor no longer gets stuck after the settings arrow** (#484, thanks @XAlboX for the report and
  logs, #336).
- **Opening the item menu's settings page with the stick turned "Invert camera up/down" off** (#463, thanks
  @itsarahtonin for the report and fix, #461). Stick directions held when the page opens now act only after release.
- **The GameCube A in the floating action hint was drawn about four times too large** (#460, thanks @itsarahtonin for
  the report and fix, #458).
- **Saves: a save folder chosen in Settings → Saves also applies when you start from a launcher** (#485, thanks
  @rhemfur; #487), also for randomized games and save profiles; any other `--save` on the command line still wins.
- **World editor: the warp refuses the title screen, the file select and the ending** (#538).
- **Linux and Steam Deck: quitting can no longer hang the game on exit** (#536); on macOS it could crash at exit
  instead.
- **Mac: controllers with a simpler layout work in the game and the in-game Settings** (#557, thanks @zeldafan2000
  for the report, #556), such as GameCube adapters with a third-party driver. A log line names what a newly connected
  controller reports.
- **Mac (Metal): the soft shading around characters and edges no longer goes missing** (#610). In some sessions a
  depth-writing shader failed to build at startup, which skipped about 3,200 draws per session.
- **Metal: no more frozen picture from a GPU fault on older iPads** (#520, thanks @fayep), and **Vulkan: run-time
  indexed uniform reads stay in bounds** (#521). Out-of-range reads now return zero (on an A12Z iPad Pro the title
  screen froze; newer Apple GPUs could show stray pixels). Prepared shaders are rebuilt once after this update.
- **Metal: a memory leak that grew with play time** (#501, thanks @fayep). On an M1 Mac mini: 4,788 leftover
  command buffers after 3.5 h before, 4 after.
- **macOS: controller rumble works again** (#464, thanks @davidsgullick, #346). A change made while #347 was reviewed
  used a looping haptic player that controllers reject; rumble now uses one long haptic event whose strength changes
  live, and keeps the recovery when macOS resets the haptics engine.

### Android

- **The in-app randomizer is in the app again** (#542). The published Android builds were made without it, so
  **Settings › Randomizer** said "This app has no randomizer." The build now fails if an APK comes out without it.
- **Faster rendering** (#559, #473, #614). The Vulkan renderer uses render passes by default (Xiaomi 14 at the Outset
  cliff: about 1.5 ms less render-thread time in the normal build, 17.83 → 16.04 ms and 53.5 → 58.6 fps in the decomp
  build; `WWHD_VK_FORCE_RENDERPASS=0` brings dynamic rendering back; "60 fps (generated)" no longer stops the renderer
  with render passes; prepared shaders are rebuilt once). The game library calls its own functions directly (`-Bsymbolic-functions`: about 0.65 ms faster game logic
  per step and 1.25 ms on the render thread). And a per-draw lookup from #608 that cost about 0.5–0.7 ms per frame is
  gone again.
- **The game's picture uses the whole screen on handhelds with a navigation bar** (#349, #480, #489, #502, thanks
  @plxjammerplx for the report, logs and testing). On the Retroid Pocket Nova the navigation bar covered the rupee
  counter or the bottom 48 rows stayed black. The picture, the view button and Match window leave out bars the system
  draws over the game, the full-screen calls those systems need are used and applied before the game's first layout,
  and the log records what Android reports about the screen.
- **The telescope works with the Flexible touch layout again** (#523, thanks @Holiuwu12). The right half looks
  around, the left half zooms.
- **Tapping the game-over question works** (#455, for #427) on the Flexible touch style.
- **No "Tap to start" text on the title screen** (#466, thanks @FabricioArroy0 for the request, #465). Tapping still
  starts the game.

### Mods and mod SDK

- **Code mods can claim touches on the GamePad picture** (#549, thanks @fayep). `wwhd_touch_claim` with
  `WWHD_TOUCH_GAMEPAD` claims rectangles of the GamePad picture (854 x 480), with the same rules as on the TV picture.
  Works in a GamePad window, on a phone and in One screen mode. Older ports refuse such a claim. Mod manager 1.12.0.
- **Link's look for mods** (#492). Mods open the colour page with `wwhd_appearance_open` or the story action
  `{"action": "appearance"}` (mod manager 1.11.0); a dyer on Windfall who opens it comes as the `link-appearance`
  package.
- **Guest mods on the Japanese release** (#575). Guest mods built with the new SDK (guestmod-0.4) resolve play-object
  offsets per release; mods with hand-written moved offsets are refused on the Japanese release, and such packages
  need port 0.5.2 / mod manager 1.13.0 or newer.

### Decomp version

- **Setup: choose the recompiled or the decomp version** (#605, #609). Setup asks which version to build, the
  recompiled version (default) or the decomp version (experimental), and builds and starts only that one. Running
  setup again with the other choice switches; if that build fails, the installed version stays. Installs that built
  both keep starting the same version as before until you choose. In the terminal: `--recomp` / `--decomp`. The
  randomizer needs the recompiled version. The Android app's setup asks too; the decomp build takes about 1.5–2 hours
  the first time on a Xiaomi 14, and the game built before stays playable until it finishes. Also fixed on Android:
  the compile cache was lost on every app update, and a large preprocessed file could reuse the wrong cached object.
- **The decomp version on every macOS release, Linux, Steam Deck and Windows, with code mods** (#597, #602). Offered
  in regular macOS releases, building the fast mode (about 40 to 80 minutes more on a busy Mac; 4 GB free while it
  builds, about 800 MB stay), and on Linux (x86_64 and ARM64, including Steam Deck) and Windows with the compiler
  setup already downloads. Linux and Windows x86_64 build the fast mode; Windows on ARM builds the plain decomp
  version only; on Windows the game's data folder path must be at most 164 characters (setup checks it). Not yet
  tested on a real Linux, Steam Deck or Windows machine: reports welcome. On the Mac it starts with Vulkan (MoltenVK)
  and the normal game keeps Metal; a saved renderer choice still wins. Code mods work in it (Story Notebook and
  catalogue code mods load, switching code mods rebuilds it). A randomized game plays in the normal game only. Full
  save states load only in the version that made them; portable states move between them. Also fixed: two files
  setup needs were missing from releases. Known issue: on MoltenVK the graphics device was lost in 1 of 5 test runs;
  if that happens, choose Metal in Settings > Graphics > Renderer.
- **New in fast mode: "Faster rendering (replays unchanged draws)"** in Settings > Graphics > Frame rate, on by
  default. With 40-240 fps, the frames between two game steps replay the step's draws and update only what moves,
  the game no longer waits for the GPU before the next step, and a step gets no more in-between frames than the GPU
  can draw in time. On a Xiaomi 14 at 120 fps (warm phone): 24-30 % less render time, up to 11 % more frames (60
  instead of 54-59), slowest 1 % of frames 3-7 ms shorter, late frames on screen 1-4 a minute instead of 5-73. Needs
  the Vulkan renderer and "Record graphics on a second thread". Also fixed: the rupee counter's sparkle (and other
  particles drawn by background jobs) sometimes vanished in the in-between frames.
- **Fixed: the decomp version crashed when the Mirror Shield reflected light.** The recompiled version was not
  affected.
- **Fast mode: a native renderer, on by default** (#543, #594). The decompiled draw code describes what it draws as
  draw packets and render passes instead of emulated GPU register writes (grass, flowers, trees, weather, sea, magma,
  lines, particles, sky clouds, menus and text, post effects and shadows), and J3D models (characters, enemies,
  objects, map parts) are drawn from descriptions with states made once, including depth-only draws and indirect
  multi-draw batches. On a Xiaomi 14 at the cliff the renderer's CPU time per frame went from 24.9 to 17.4 ms
  (38 → 54 fps) and then from 13.4 to 12.6 ms; in the lava room from 24.1 to 20.0 ms (40 → 47 fps). Pictures are the
  same, except single grass pixels on GPUs that pick texture detail differently for grouped draws.
  `WWHD_NATIVE_DRAW=0` turns it off; each part has its own switch (`WWHD_NATIVE_DRAW_MDI`, `_BATCH`, `WWHD_NATIVE_PASS`,
  `_PASS_TRUST`, `WWHD_NATIVE_J3D_DESC`, `_DEPTH`, `_PASSBEGIN`, `_MSMEMO`, `WWHD_VK_RECORD_INDIRECT`); the J3D material
  cache (`WWHD_NATIVE_DRAW_J3D=1`) stays off. The decompilation update also brings binary-order and 32-bit address
  fixes and new port points for the GamePad gyro option and camera.
- **Fast mode: smoother frame pacing on Android and the Steam Deck** (#573). Graphics are recorded on a second thread
  with multi-threaded recording, and "Smooth frame pacing" (on by default) asks the screen for an even refresh. On a
  Xiaomi 14 (120 Hz) at the cliff: 12.7 ms render thread instead of 17.3 ms, 59.8 fps instead of 53.5, about 1 % of
  frames shown for an uneven time instead of 6–8 %. The cost: a frame reaches the screen about 22 ms after the game
  presents it, 7 ms later than without; turn "Smooth frame pacing" off in Settings → Graphics → Advanced for the
  lowest latency (after a restart). Screens without `VK_GOOGLE_display_timing` behave as before; see `docs/vulkan.md`.
- **Fast mode: less render-thread work** (#553, #554, #564, #569, #572, #603, #611), each measured on a Xiaomi 14
  with the picture unchanged: pools reset on a separate thread (cliff 17.33 → 16.54 ms, 54.8 → 56.7 fps;
  `WWHD_VK_ASYNC_POOL_RESET=0`); leaner native draw preparation (cliff 17.41 → 16.86 ms; `WWHD_NATIVE_DRAW_LEAN=0`);
  trees, wooden props, magma, sea waves and other repeated scenery in batches (cliff −0.72 ms, 54.1 → 56.0 fps; lava
  room −0.89 ms, 46.4 → 49.4 fps; Forbidden Woods −0.29 ms; `WWHD_NATIVE_DRAW_BATCH_SITES`); 3D line effects reuse
  their state (lava room −0.16 ms; `WWHD_NATIVE_DRAW_GATHER=0`); particle effects rebuild their GPU state less often
  (lava room −0.36 ms, about +1 fps; `WWHD_NATIVE_DRAW_KEEP=0`); model and effect draws handed over as one compact
  command (cliff −0.2 ms render, −0.45 ms recording thread; `WWHD_NATIVE_PAR_DECIDE=0` /
  `WWHD_NATIVE_J3D_DESC_SUPPORT2=0`); UI and text draws reuse their prepared state (cliff −0.1 ms, Windfall pier
  −0.15 ms; `WWHD_NATIVE_PKT_PERSIST=0`).
- **Fast mode: less game logic per frame, and every game function runs decompiled** (#471, #474, #482, #522, #524,
  #526, #541). All 38,834 functions run decompiled, including Link's player code, the camera, the Picto Box, sailing,
  the title screen and file select; the port's features there work through port points. Decompiled functions call
  each other natively, calls are bound at link time and the whole game is linked with ThinLTO where the machine
  allows (on the Mac too, with Xcode's link-time optimizer; about 2 minutes more at the final link;
  `WWHD_DECOMP_FAST_WHOLE_LTO=OFF`), math library calls take a direct path (sqrtf checked against the original on
  all 2^32 inputs; on by default since #482), message queues wake receivers only when they sleep (`WWHD_MSGQ_FAST`),
  and helpers, local variables, text strings and the environment-light lookup take shorter paths (each with an off
  switch: `WWHD_DECOMP_FAST_LOCAL`, `_STR`, `_A3_FN`, `_PTR_SUB`, `_LEAF`, `-DWWHD_DECOMP_FAST_<NAME>=OFF`). The speed
  steps are on by default in fast mode. Measured on a Xiaomi 14: the first fast mode 17.2 → 15.1 ms game logic per
  step (#471), worker threads waiting briefly before sleeping about −1 ms (#474), all functions decompiled 13.9 →
  11.9 ms at the cliff (#522), message queues 10.7 → 9.6 ms (#524), local variables, strings and direct calls about
  −0.5–0.7 ms, and #541's helpers 10.2 → 9.5 ms plus −0.17 ms for the light lookup. Fixed on the way: a crash entering
  Ice Ring Isle (decomp submodule f95e38b) and one after the file select. The decompilation submodule points to its
  latest public version (field names, the original assert texts).
- **Classic Wind Waker checked in the decompiled code** (#475, follow-up to #470); takes effect with the next decomp
  update.
- **Building the decomp version** (#532, #540, #578, #580, #583). A plain checkout of the public decompilation
  configures and builds (the game is read from `WWHD_DECOMP_GAME`), also for the fast build. Rebuilds are much faster:
  the declaration table is cached per source file (2–4 minutes after a `.cpp` edit instead of 13–17), `gen.py` and
  `native_rules.py` skip unchanged inputs (a no-change reconfigure 16 s instead of about 13 minutes;
  `native_rules.py` about 30 seconds after an edit instead of 7–16 minutes), `ccache` is used when installed, and
  Android builds rebuild only what changed (about 1.5 minutes with no change, 11–19 minutes after a decomp edit;
  `STABLE_SRC=1` in `android/build_native.sh`; the LTO cache is capped at 3 GB, `WWHD_DECOMP_LTO_CACHE_POLICY`). Also
  fixed: build folders could keep an outdated live-in table. `WWHD_DECOMP_BUILD_CACHE=off` and
  `-DWWHD_DECOMP_CCACHE=OFF` turn the caches off.
- The normal build is unchanged by everything in this section.

### Build and testing

- **Backup build pipeline for GitLab** (#570). A dormant GitLab CI copy of the GitHub workflows, so a private GitLab
  mirror can build and publish releases if the GitHub project ever becomes unavailable. It never runs on its own and
  has no effect on the GitHub builds. See `docs/gitlab-ci.md`.
- **macOS: Metal-only builds link again** (#508, thanks @fayep). The Vulkan crash hook is only compiled into builds
  with Vulkan.

## v0.5.1

### Thanks

Thanks to everyone who sent code for this release:
- @itsarahtonin: change Link's name mid-game (#343), sharp settings text at 4K (#345), `%` refused in new-game
  names (#351), the GameCube adapter on Windows (#357), and two test fixes (#403, #404)
- @GenissonEmilio: Android touch on the title screen, file select and name entry (#340), safer save import (#339),
  touch controls on the Poco M8 Pro (#338)
- @davidsgullick: controller rumble (#347) and Steam Controllers (#348) on macOS
- @mkopec: HDR metadata (#337) and the Mali (panvk) sky fix (#317)
- @rhemfur: keep your save in a cloud folder (#238)
- @RaphaelFakhri: Linux launchers for folders with special characters (#377)
- @DaniXK-96: a Vulkan colour-target fix (#399)
- @francosang: the HD minimap's SDK proposal (ZeldaWWHDMods #33), used for #434

Many features in this release come from two Android forks of the port, with their authors' code or ideas:
- **@GreenNaugahyde's Android fork** ([GreenNaugahyde/ZeldaWWHDRecompAndroid](https://github.com/GreenNaugahyde/ZeldaWWHDRecompAndroid)):
  the in-app randomizer, GameCube player models, Achievements, Game progress, Walk-through doors, 16-character
  names, Instant text, Deku Leaf wave to rise, touch button pictures, menu sounds, controller dialogs, frame
  generation and several Android memory and driver fixes
- **@Nycolazs' Android fork** ([Nycolazs/WindWakerHD-Android-Plus](https://github.com/Nycolazs/WindWakerHD-Android-Plus)):
  frame generation, the Turnip, Huawei, storm-picture, Shop Ship, texture-memory and low-memory fixes

And thanks for reports, ideas and testing: @aaronlink127, @AnythingVocaloid, @alexander-beepx,
@andreasbertram5-alt, @Eggtooth, @findel77, @Froggjarl, @jamesmendel, @KaitoCrisHub, @MattPlays02,
@plxjammerplx, @Sherisherisherisheri, @SpicyAwesomeSauce and @thejorro.

### New

- **Randomizer built in** (#430, #431, #390, #366, #408, #396, #433, #435, for #117, the in-app approach from the GreenNaugahyde
  Android fork, thanks @GreenNaugahyde; randomizer: TWWHD Randomizer 1.2.0, MIT). Setup's **Randomized games** page
  makes a seed from a preset, a seed name or a permalink, checks it against the port and builds it. A game made with
  the official TWWHD Randomizer is added with **Import seed…** on the same page (or `setup --import-seed PATH`).
  Every option of 1.2.0 is accepted, including Quiet Swift Sail and entrance shuffle (thanks @KaitoCrisHub for the
  report, #383); seeds from 1.1.1 and older are refused. In the game, **Settings › Randomizer** shows the seed, its
  permalink and (after a question) the spoiler log with a sea-chart map. Works for USA and European games and on
  Android. Every randomized game has its own saves, backups and save states; your normal save is never touched.
  **Choose your game and `setup --game-dir` no longer accept a randomized game folder**: install the game as it is,
  then import the seed. Randomized games installed the old way keep updating and keep their saves.
- **GameCube player models** (#432, from the GreenNaugahyde Android fork, thanks @GreenNaugahyde). Mods › **Install
  from a file** takes a GameCube model pack you have (a folder or zip with `Link.arc`). The port converts it on your
  device onto HD Link's skeleton, materials and animations, with textures upscaled to HD's sizes. On the model's page
  in the Mods tab you choose it per save file; the choice applies live, no restart. No model packs ship with the
  port.
- **New built-in mod: Achievements** (#410, goals, texts and points from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde). Off by default (Mods › Built-in). 99 goals read from your save data, earned for good, for all
  save files together and for each one; the record is kept in `achievements.json` in the port's config folder,
  never in the save. When you earn one, Link turns round and holds it up with the game's item fanfare (its volume is
  an option). Cheats pause achievements while they're used, unless you turn on **Earn with cheats**; loading a save
  state never takes one back. Pages on the item menu's settings page (Game tab) and in the Esc settings.
- **New built-in mod: Game progress** (#409, idea, count and places from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde; chart numbers from TWWHD Randomizer). Off by default (Mods › Built-in). Shows how much of the game
  your save file has found: a percent, a checklist in ten parts (dungeons, hearts, items, equipment, upgrades, songs,
  pearls and Triforce, charts, the sea chart, the Nintendo Gallery) and a sea-chart map of where each thing is
  found. An option shows the percent on screen. Two places (Crescent Moon Island's sunken treasure, Triforce
  Chart 2) are still to be checked in the game.
- **60 fps (generated), experimental** (#425, from the GreenNaugahyde and Nycolazs Android forks, thanks
  @GreenNaugahyde and @Nycolazs). On Vulkan, Graphics › Frame rate › **60 fps (generated, experimental)** keeps the
  game at 30 fps and generates every other frame on the GPU from the last real one (camera and object movement, with
  the HUD kept exact). Off by default; not yet checked on a phone. Not available on Metal (on a Mac, use the Vulkan
  renderer).
- **Keep your save in a cloud folder** (#238, for #190, thanks @rhemfur). Settings → Saves → **Save folder**
  (Windows, macOS, Linux) puts your save in a folder you choose, for example in OneDrive, Dropbox, iCloud Drive or
  Google Drive, so it stays the same on all your computers. The save only replaces the real one once it is fully on
  disk, a lock warns when the folder is in use on another computer, and cloud conflict copies are offered at the
  next start. Nothing is replaced or removed without a backup first and without your answer. See the README section
  "Optional: keep your save in a cloud folder".
- **Change Link's name mid-game, up to 16 characters** (#343, for #328, thanks @itsarahtonin; #428, idea from the
  GreenNaugahyde Android fork, thanks @GreenNaugahyde). The settings page in the pause menu (Game tab) and the
  Settings window's Saves tab can rename Link on the save file being played; the new name shows right away and is
  kept with your next save. Names can now have up to 16 characters: the game's texts use the whole name, the file
  select shows the first 8. The whole name travels with the save (backups, exports, randomizer saves). `%` and
  characters the game's font can't show are refused.
- **Quick doors: new "Walk through" mode** (#426, from the GreenNaugahyde Android fork, thanks @GreenNaugahyde).
  Quick doors is now Off, Faster or Walk through. With Walk through, dungeon shutters and house doors open as Link
  walks up, he walks through without the door scene and the door shuts behind him. Locked doors, boss doors and doors
  with bars keep their scene, sped up as with Faster. **Walk-through doors open with A** makes them wait for A. The
  game code is rebuilt once after the update.
- **Instant text and No pauses in texts** (#411, ideas and code from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde). Two new switches under Settings › Game, both off by default: message boxes show their whole
  text at once (each box still waits for A), and the short waits written into some texts are left out.
- **Deku Leaf: wave to rise** (#412, ideas and code from the GreenNaugahyde Android fork, thanks @GreenNaugahyde).
  A new built-in option next to Jump anywhere, off by default: while gliding, each wave of the Deku Leaf lifts Link a
  little, and holding the button keeps waving. The height of one wave is 50–200 %; the glide still uses magic.
- **GameCube controllers and button prompts** (#301, thanks @MattPlays02 for the idea; #374, for #355; #392, for
  #356, thanks @itsarahtonin for the report). Choose **GameCube** in Controls, or let Automatic pick it for a GameCube pad: A acts,
  B is the sword, X, Y and Z use the item slots, L targets and R shields (from a quarter of their travel or at the
  click), the C-stick turns the camera and a tap of Start opens the menus. A recognized GameCube controller gets this
  layout right away. **GameCube** button prompts show the GameCube's own buttons in the HUD, item menu and dialogue:
  the big green A, the red B, the kidney-shaped X and Y, the purple Z and the shoulder plates. Each controller can
  keep its own layout, and **Restore previous controller bindings** brings back the old buttons. Details in
  [docs/gamecube-controller.md](docs/gamecube-controller.md).
- **Keyboard and mouse button prompts** (#364, for #265, thanks @Eggtooth for the idea). Choose **Keyboard / mouse**
  under Controls › Button prompts and the game's prompts show the key or mouse button you bound (for example Tab,
  M1, LShift, Wh+), drawn in the game's own font. The camera mods (mouse camera, direct camera, first person) moved
  from Mods › Built-in to Controls, with their settings unchanged.
- **Aim the boat cannon with the mouse** (#360, for #332, thanks @AnythingVocaloid for the idea). With Mouse camera
  on and the pointer captured, moving the mouse aims the cannon on the King of Red Lions.
- **Targeting letterbox: On / Off with enemies / Always off** (#395, for #114, thanks @andreasbertram5-alt for the
  request). The bars that appear while holding target can be kept, hidden only when an enemy is targeted, or hidden
  always (also for free targeting). Cutscene, event and minigame bars stay.
- **A 4:3 aspect-ratio preset** (#359). Settings › Graphics (and the macOS Graphics menu) offer 4:3 next to the
  widescreen presets. `WWHD_ASPECT=4:3` selects it too.
- **Story-item cheats** (#362, for #289). Mods › More › Cheats › Story items can grant Nayru's, Din's or Farore's
  Pearl, or the fully powered Master Sword. The first use each session asks for confirmation, because it can change
  the story's order, and a backup of your save is made first.
- **HDR: metadata, darker shadows and a choice of format** (#337, thanks @mkopec, and @findel77 for testing; #333,
  thanks @findel77). With HDR on, the game tells the display its brightness range, so HDR TVs and monitors tone-map
  it correctly (**Auto Peak**, on by default, reads the display's peak). The picture is turned into HDR with a gamma
  2.2 curve, so shadows no longer look washed out; **SDR curve in HDR** offers Gamma 2.2 (default), Gamma 2.4 or
  sRGB (the previous look). **HDR format** picks Auto, scRGB or HDR10 (PQ). See [docs/hdr.md](docs/hdr.md).
- **Settings plays the game's menu sounds.** Moving, choosing, switching tabs and opening or closing Settings play
  the game's own menu sounds. Settings → Audio → **Menu sounds** (on by default). Idea from GreenNaugahyde's Android
  fork, thanks @GreenNaugahyde.
- **GamePad screen: bars filled with the menu background** (#397). Where the GamePad picture doesn't fill the
  screen (the Thor's second screen, phones in GamePad-only mode, the GamePad window), the bars around it show the
  menu's own background instead of black. On by default; **Settings → Display → Fill GamePad bars with background**.

### Improved

- **60 fps frame interpolation plays exactly like 30 fps** (#436). Before, some characters behaved differently at
  60 or 120 fps and random events drifted from what the game does at 30 fps (on Outset the grass cutter stopped
  cutting, and from then on enemy behaviour and drops differed). The picture still gets its in-between frames; the
  game logic behind them is now the same as at 30 fps.
- **True 60 is retired** (#407). The experimental "True 60" frame rate (Link and the camera at 60 game steps a
  second) was broken in many places and is gone; key 7 does nothing now. **If you had True 60 selected, the game
  starts with 60 fps frame interpolation instead.** Nothing to do on your side.
- **Touch controls: Link in the button pictures, a boat item ring and more taps** (#427, ideas and code from the
  GreenNaugahyde Android fork, thanks @GreenNaugahyde). Action buttons show a small picture of Link in that action's
  pose (jump, sword, crouch, roll, lift, talk, defend, grab, throw, the rope, Cruise and more) with the game's word
  under him, drawn from your own game files (Settings → Display → Touch controls → **Link in the button pictures**,
  on by default). On the boat, the item ring only shows items you can use there. Letters, stone tablets and signs
  move on with a tap, and after a game over you can tap Continue or Quit. The Classic style always shows every
  button. Not yet checked on a phone; reports welcome.
- **Settings dialogs with a controller** (#413, ideas and code from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde). Dialogs open with their default button selected (Cancel where the action can't be undone), the
  selection shows again when the controller takes over from the mouse, the right stick scrolls long dialog text, and
  a button still held while the menu opens presses nothing.
- **The Controls settings are split into pages** (#371). Settings › Controls has five tabs: Bindings, Controller,
  Prompts, Camera and Gameplay. Every setting keeps its value; only its place changed.
- **The settings page in the pause menu no longer takes Left from the game.** Left goes to the game's item slots
  first; only where the game has nothing further left does the cursor move onto the page arrow (A or Left again
  opens the page). ZL no longer opens it, and **Settings page in the pause menu** in Controls turns the arrow off.
  The arrow's design follows the GreenNaugahyde Android fork (thanks @GreenNaugahyde).
- **Picture scaling: Sharp is pixel perfect** (#414, idea from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde). The settings now say that **Sharp** shows each rendered pixel as a crisp block. Only the wording
  changed.
- **Windows setup: compiler unpacking shows progress** (#394, for #388, thanks @Sherisherisherisheri for the
  report). Setup shows how many files are unpacked instead of sitting silent for minutes, and if unpacking fails it
  says why (most often an antivirus program or a full disk) and what to do next.

### Fixed

- **Picto Box at wide and tall screens** (#303, thanks @aaronlink127). Wider than 16:9 or taller (16:10, 4:3,
  phones), the Picto Box now takes the same 16:9 picture as on the Wii U, and its subject check only counts what is
  inside that frame. Normal play keeps your full view.
- **Leaving Beedle's Shop Ship could stop the game** (#416, from the Nycolazs and GreenNaugahyde Android forks,
  thanks @Nycolazs and @GreenNaugahyde).
- **The 3D picture could go black for some frames in a storm** (#417, from the Nycolazs and GreenNaugahyde Android
  forks, thanks @Nycolazs and @GreenNaugahyde). Some GPUs (seen on Adreno 650 phones) produced invalid pixel values
  near lightning at night, which bloom spread over the whole screen. **Shaders are compiled once more after this
  update.**
- **A shader that crashes the GPU driver no longer stops the game from starting** (#418, from the GreenNaugahyde
  Android fork, thanks @GreenNaugahyde). The next start leaves that one shader out and logs it; it's tried again
  after a driver, GPU or port update (Linux, macOS and Android).
- **Loading a portable state made while crawling** (#365, for #361, thanks @thejorro for the report and the state).
  Link arrives still crawling instead of standing inside the tunnel's ceiling.
- **Controller dead after switching it in a menu** (for #330, thanks @itsarahtonin). Switching **Keyboard and
  controllers act as** while the pause menu or file select was open no longer leaves the game ignoring every button.
- **The rupee sparkle fades out with the rupee counter** (#358, for #353, thanks @thejorro for the report).
- **Match window keeps exact preset ratios** (#372, for #349, thanks @plxjammerplx for the report). A window shaped
  exactly like a preset (for example 1280×960) uses that preset's exact ratio instead of a rounded one.
- **Long help lines no longer make the settings page flicker at high resolutions** (#345, thanks @itsarahtonin).
- **The new-game name screen refuses `%`** (#351, thanks @itsarahtonin), which the game reads as a format code.
- **Start-up audio waits like on the console.** At boot the game now waits for its audio threads to finish setting
  up, as the Wii U does, so the sound system is always ready before the game first uses it.
- **Windows: a damaged native mod no longer freezes startup** (#437). It now fails with an error instead of waiting
  on a hidden Windows error box.
- **Windows: the Wii U GameCube adapter works** (#357, for #354, thanks @itsarahtonin). Install the WinUSB driver
  for it with Zadig (the same driver Dolphin uses); see the GameCube controller guide.
- **macOS: Steam Controllers launched through Steam** (#348, for #342, thanks @davidsgullick for the change and
  @jamesmendel for testing every step on real hardware). The macOS app reads Steam Input's virtual pad, so a Steam
  Controller started from Steam works and is found again after a reconnect.
- **macOS: controller rumble** (#347, for #346, thanks @davidsgullick). Any pad macOS reports haptics for rumbles,
  for example a DualSense.
- **Linux: NVIDIA on Wayland closing the game** (#309, thanks @Froggjarl). The game turns on NVIDIA's older sync
  method on Wayland by itself (`__NV_DISABLE_EXPLICIT_SYNC=1`, driver 575 or newer); a value you set yourself is
  kept. If it still closes, `SDL_VIDEO_DRIVER=x11` runs the game through XWayland.
- **Linux on Mali (panvk): one colour over the whole picture at sea** (#317, follow-up to #310, thanks @mkopec).
  v0.5.0's fix for the flickering sky could turn the picture one solid colour near Outset. On panvk, draws that don't
  write depth now clip in their shaders, as the Wii U does. `WWHD_VK_CLIP_EMULATION=0` turns it off. Details in
  [docs/vulkan.md](docs/vulkan.md).
- **Linux: launchers for data folders with special characters** (#377, for #376, thanks @RaphaelFakhri for the
  report and the fix). A folder name with `$`, `` ` ``, `"`, `\` or `%` (for example `Games 100%`) no longer breaks
  `play.sh` or the menu entry.
- **Vulkan: continued draws pick the right colour targets after a scissor change** (#399, thanks @DaniXK-96). A
  correctness fix; no known visible glitch.

### Android

- **Fixed: Android running at about half speed since v0.5.0** (thanks @SpicyAwesomeSauce, #334). From the second
  launch on, Snapdragon phones ran much slower (Windfall at 40 fps ran at about 22 fps). It holds 40 fps again, with
  no extra stutter when new areas load. `WWHD_VK_PIPELINE_WARMUP=0` is no longer needed.
- **Tap the title screen to start, and touch on file select and name entry** (#340, thanks @GenissonEmilio). Your
  touches reach the game's own GamePad touchscreen on those screens; with no second display, the GamePad picture
  shows on the main screen there and your view comes back afterwards.
- **Safer save import** (#339, thanks @GenissonEmilio; #382). An imported save is checked completely before it
  replaces yours, and your previous save is kept as a backup. An interrupted import brings your old save back,
  oversized or damaged archives are refused, and a second import or export can't start while one is running.
- **Touch controls stay visible on the Poco M8 Pro** (#338, thanks @GenissonEmilio). The phone's built-in key
  injector no longer counts as a controller.
- **Turnip on Adreno 6xx GPUs runs without UBWC** (#420, from the Nycolazs and GreenNaugahyde Android forks, thanks
  @Nycolazs and @GreenNaugahyde). With a custom Turnip driver, Adreno 6xx phones (seen on a Galaxy S20 FE) could
  restart at the first frame above 1x resolution; now 1.5x runs too. A `TU_DEBUG` you set yourself still wins.
- **BC textures decoded on the CPU on Huawei GPUs** (#419, from the GreenNaugahyde and Nycolazs Android forks,
  thanks @GreenNaugahyde and @Nycolazs). Huawei's Maleoon driver crashed compiling the texture decoder shader.
- **Textures that haven't been used for a while are freed** (#423, from the GreenNaugahyde and Nycolazs Android
  forks, thanks @GreenNaugahyde and @Nycolazs). Textures not drawn for about four minutes are released (sooner when
  memory is tight), so long sessions use less memory. `WWHD_VK_TEXTURE_BUDGET=0` turns it off. Not yet measured on
  a phone.
- **Dynamic resolution also steps down when memory runs low** (#422, from the GreenNaugahyde and Nycolazs Android
  forks, thanks @GreenNaugahyde and @Nycolazs). On devices with less than 3.8 GB of RAM it starts at 1× at most.
- **No save state when memory is about to run out** (#421, from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde). Such a save is refused with "not saved (too little free memory, close other apps)", instead of
  Android closing the game in the middle of it.
- **Share log can include your save files** (#415, ideas and code from the GreenNaugahyde Android fork, thanks
  @GreenNaugahyde). A new checkbox, off at every start, adds your save file and Picto Box photos for bug reports.
  Every name in the save becomes "Link" first. Not yet tested on a phone.
- **Fixed: code mods "not available" in Android development builds** (mods issue #6, thanks @alexander-beepx).
  Releases weren't affected.

### Mods and mod SDK

- **Profile mods get their own saves** (#385). A mod can declare its own save profile; its saves, backups, settings
  and save states are then kept apart from your normal game, so a profile mod can't overwrite an ordinary save.
  Turning the mod off (or **Switch all mods off**) takes effect on the next launch, which also gives Android players
  a way back to the normal game without reinstalling.
- **Fixed: Story Notebook leaving the menu broken** (mods issue #9, thanks @francosang). After the notebook closed,
  the menu cursor or bait icons could stay hidden; the item button now shows the notebook on the TV and the GamePad.
- **For mod authors: mirrored HUD images and the game's own layout texts** (#434, from the HD minimap's SDK proposal
  in ZeldaWWHDMods #33, thanks @francosang). A HUD image drawn with reversed UVs shows mirrored, and
  `wwhd_game_message_get("layout-message:<Layout>/<label>", …)` returns the game's own text for a layout label. Mods
  check `hud.mirrored-images.version` / `layout-message.version` first. HUD API 3, mod manager 1.9.0.
- **For mod authors: boat compasses and chart selection.** Code mods can take over the boat compass corner while
  sailing (`wwhd_hud_boat_compasses`) and select a sea chart like the GamePad does (`wwhd_map_chart_selected` /
  `_select` / `_cancel`). See docs/mod-sdk-v2.md. Used by the HD minimap mod.
- **For mod authors: mods can require an exact game build** (#429). A manifest can list `supported_game_builds` (for
  example `["USA"]`); the manager refuses the mod on a port built for another game version. Needs
  `minimum_manager_version` 1.8.0.
- **For mod authors: native actors, story flags, quick-use and traversal** (#375, #369, #389). C mods can register
  their own native actors with `wwhd_native_actor_profile_register`; `wwhd/save_flags.h` reads and changes the game's
  story flags with checked inputs (take a save backup first); and source mods get services for the game's quick-use
  item actions, ready-item checks, boat sail wind and target calculation.
- **Fixed for mod authors: C mods and hooks leave the game's state alone** (#367, #384, #387, #391). Hooks no longer
  change the hooked function's registers; C mods keep the game's paired-single float registers; and mods are built
  with `-mstackrealign`, since the game can call them with an 8-byte-aligned stack. Rebuild C mods from source to get
  the stack fix; older mods get a best-effort safeguard.
- **For mod authors: True 60 is gone** (#407). `render.true60` still exists and always reads 0, and `wwhd_logic_dt`
  is always one 30 Hz step.
- **Editor: MCP access starts once the game is ready** (#386). With `--editor --mcp`, the MCP server starts after
  the game code is loaded and all mods are initialized.

### Decomp build and testing

- **Decomp build (experimental)** (#368, #370, #373). In the `-DWWHD_DECOMP=ON` build, 63 functions of the game's
  compiler runtime and nn wrappers run as host code, each matched to the original by measurement (`WWHD_HOSTRT=0`
  runs the originals); the scalable font draws with the game's main font, since the port doesn't provide the Wii U's
  system font; and the build reads the decompilation's unit specs the way its own checks do. The normal build is
  unchanged and keeps the game's own code.
- **Tests** (#403, #404, thanks @itsarahtonin; #379). The Vulkan BC self-test accepts NVIDIA's slightly different
  BC4/BC5 rounding, the SDL input tests ignore real controllers such as a plugged-in GameCube adapter, and scripted
  Android runs (`WWHD_NO_HOST_INPUT`) skip the first-start touch-controls question.

## v0.5.0

- **Fixed: frame interpolation glitches.** With interpolation on (above 30 fps), the hookshot no longer leaves
  stray chain links from the last shot (#304, thanks @aaronlink127); the sun, moon and lens flare follow the drawn
  camera instead of juddering while you move (#320, thanks @CaptainLibrary); and the first loading screen runs at
  game speed instead of too fast (#300, thanks @CaptainLibrary).
- **Button prompts follow your custom face buttons.** With Xbox or PlayStation prompts, the HUD button cluster and the
  prompts in menus and dialogue now show the button each action is really on, for any face-button setup, and each
  controller with buttons of its own gets its own prompts. The HUD cluster draws each button where it sits on your
  pad, and action words take their button's colour (new setting: Controls → Coloured face button text; off keeps the
  game's white text). Also fixes Xbox button colours getting darker and darker in "play on GamePad" mode (#326).
  (#319, #326, thanks @itsarahtonin)
- **Quest Log dates are right again.** The file select showed today's date for every save, and saves were stamped
  with the time since the game started instead of the real date; both are fixed. A Quest Log saved with an older
  build shows the save file's date until you save it again. (thanks @koenada, #322)
- **Cheat: all Nintendo Gallery figurines.** Settings → Mods → Cheats completes Carlov's collection for a save that
  is already a gallery member (give him a color picto first). As in the game's ending, Carlov then leaves his
  workshop the next time it loads. (#327, thanks @Pulpparty)
- **File select: Quit is part of the game's selection.** Press Down on Quest Log 3 (or Up on Quest Log 1) and the
  game's own selector moves onto Quit; A asks "Quit the game?" just like X. Keyboard, controller and mouse all work.
  (#315, thanks @Eggtooth)
- **Settings page: a Graphics tab.** The settings page in the pause menu gains internal resolution, frame rate (30 to
  240 fps or True 60), dynamic resolution, bloom, FXAA, texture filtering, clouds, cloud shadows and full-size
  torchlight. Changes apply at once and match the Esc menu. (#315)
- **Fixed: a left mouse button bound to a button stopped working in menus** (Windows, Linux, Steam Deck). The
  settings page grabbed the click first; a bound mouse button now always works as that button. (#315, thanks
  @Eggtooth)
- **Fixed: choosing a GPU that can't show the picture crashed the game** (seen on Linux laptops with an NVIDIA GPU
  beside the built-in one). The game tries once more, then goes back to the automatic GPU choice and tells you why,
  instead of crashing at every start. (#309, thanks @Froggjarl)
- **Fixed: Picto Box quest stuck after importing a GameCube save.** On the GameCube the Deluxe Picto Box needs a Forest
  Firefly after Lenzo's test; HD gives it with the third picto. The save converter now gives the HD result, and saves
  converted earlier are repaired when the game loads them. (#306, thanks @pontesryan)
- **For mod makers: points on the picture, pinches and the microphone.** `wwhd_screen_point` projects a world point
  onto the drawn picture, touches get pinch events (two fingers, or the mouse wheel on desktop), and a mod can listen
  to the microphone for pitch while one of its options marked `"permission": "microphone"` is on. The game only asks
  for the microphone at that moment, never at the start, and turns the option off again if you decline; audio is
  analysed live and never stored. A mod that needs a newer game now says so clearly. See docs/mod-sdk-v2.md.
- **Talks, answers and shops by touch or mouse.** While a talk, a choice, a shop or the wind compass is up, tap
  the picture: a tap goes on, a held finger goes on by itself each time the text waits (never at a question), a
  tap on a line picks that answer, a tap on a shop item steers to it and a second tap asks its price (buying
  still needs "yes"), and the auction's numbers and the wind compass follow a drag. On by default on Android; for
  the mouse on desktop it is an option. Controllers get "Hold A to go on in talks" (off by default). Idea from
  GreenNaugahyde's Android fork.
- **One screen (handheld) mode.** The game plays as on the GamePad in Off-TV Play from the start: no "GamePad or
  Pro Controller?" question, Plus or Minus pauses, the Wii U leftovers (the Controller option, the slide-conducting
  guide) are hidden, and your finger works the game's own GamePad touch in its menus. On by default on Android
  (unless you chose the Pro Controller there), an option on desktop and the Steam Deck (Display; applies at the
  next start). Idea from SwitchWakerHD (thanks @l0nkDev).
- **Walking and camera options.** Walking direction (Controls) can stay as you pushed the stick while you turn the
  camera; the camera can swing behind Link while he runs; the direct camera is as fast on the boat as on foot; on
  Android a pinch changes the field of view. Idea from GreenNaugahyde's Android fork.
- **First start on a phone** asks "Use the new touch controls?" (new ones recommended, classic fixed sticks
  possible). New option: **Large Picto Box view** (Display → Screen (HUD)) drops the finder's black frame so the
  picture fills the screen.
- **Touch: B goes back while conducting the Wind Waker.** The song screen showed no way out by touch; B now shows
  the game's own "Return" whenever the game offers it.
- **Jump anywhere: a standing jump goes straight up.** It used to carry Link forward like the game's ledge jump,
  which could throw him off a narrow pier on a double jump; a jump while moving keeps your run.
- **Android: install a mod from a file.** Mods → More → Install from a file now works with the phone's file picker
  (it couldn't read the picked file before). Folders can't be picked on Android; choose the mod's file.
- **Android: less likely to be closed when memory runs low.** The game frees renderer caches it can rebuild when
  the system asks for memory. Idea from GreenNaugahyde's Android fork.
- **Meta Quest theater: 3D is Full SBS.** The theater's 3D button now gives each eye the full width, which looks
  much cleaner on the big virtual screen at about the same cost (thanks @rhemfur for the measurements, #248).
- **For mod makers: live options, input filters and touches.** Options marked `"live": true` change while the game
  runs, a code mod can adjust the controller state of each read, and it can claim areas of the picture for
  touches and clicks (also with the on-screen controls hidden, and drawn on the GamePad picture in One screen
  mode). See docs/mod-sdk-v2.md, "Live options, input filters and touches".
- **Meta Quest: no game icon offer.** The Quest's Library accepts a game icon but never shows it for a sideloaded
  app, so setup no longer offers one there and hides the "Add the game icon" button. Other Android launchers are
  unchanged. (#325, thanks @rhemfur)
- **Android: new Flexible touch controls, now the default.** A stick appears where your thumb lands: the left half
  of the screen moves Link, the right half turns the camera by swiping (Swipe speed, with its own speed on the boat)
  or as a camera stick. The buttons stay where your layout puts them. Classic keeps both sticks at fixed places as
  before, and once you pick it, it stays. New options: Show sticks (invisible floating sticks) and Left stick follows
  the thumb. The layout editor gains per-control size (75–130 %), shape, opacity and fill, a mirrored grid, and
  saved layouts with export and import; each touch style keeps its own layout, and a layout you made earlier is used
  for both. Settings → Display → Touch controls; details in [docs/android.md](docs/android.md). Idea from
  GreenNaugahyde's Android fork.
- **Touch: context buttons.** While you play by touch, a button shows only when it does something, with the game's own
  word or item icon on it (taken from your copy of the game), and golden rings play when A gets a new action. Items by
  tap: tap the bow, boomerang or hookshot to take it out and aim, tap again to shoot, B to put it away; while aiming
  only the buttons you need show. The sword goes back on its own a few seconds after the last swing, and the Deku Leaf
  when Link stands still. A tap on ZL with a target in reach keeps the lock until the next tap (or until the enemy is
  defeated). Each part has its own option under Touch controls. Idea from GreenNaugahyde's Android fork.
- **Item wheel.** Hold X, Y or R to pick an item from a ring and put it on that button: bags open as their own ring,
  the Wind Waker conducts at once, and on the boat the cannon and salvage arm are there too; an empty entry clears the
  button, and a short tap still uses the item. While the ring is open the game runs in slow motion (or normally, or
  paused). On by default for touch, and one switch in Controls turns it on for controllers. With touch controls the
  item buttons are named A1, A2 and A3. Idea from GreenNaugahyde's Android fork.
- **Controllers: setup, Jump buttons and per-controller buttons.** A new controller gets a short setup (face buttons
  by position or by label, three layouts, a try-it screen), and each controller can keep its own buttons
  (Controls → Bindings for). Controller details shows what the system knows about a pad and explains a missing
  Android driver for DualSense or Nintendo pads. Jump anywhere and the moon jump have buttons of their own (L1 / Q by
  default; on Android also on-screen Jump and Moon buttons). In play, L no longer turns the GamePad page unless
  "L turns the GamePad page" is on. Android: Rumble on can also use this device or both, and the gyro has an
  Automatic source. Idea from GreenNaugahyde's Android fork.
- **HUD fades (optional).** Display → Screen (HUD) can fade the hearts, rupees and magic meter while nothing changes:
  hearts come back with the sword out, while locked on, after a life change and when life is low; rupees on a change
  and in shops; magic after it changes. All off by default.
- **Graphics: torches no longer have a flickering outline.** Lit objects next to torches and other point lights had
  a thin edge that lit up and went dark from frame to frame, even when nothing moved, because the game lights them in
  a half-size buffer. The new Graphics option **Full-size torchlight** gives that buffer full size, so every pixel
  gets its own light (in the Mac Graphics menu and the settings overlay's Graphics tab; `WWHD_FULL_LIGHT=0|1`). It is
  on by default, and off on Android, where the phone's GPU is the limit in heavy views; in scenes with point lights
  it costs about 3% GPU time at 1x and 17% at 3x. Off keeps the original look. (#318, thanks @itsarahtonin)
- **Faster, lighter shader preparation in setup.** The shader template that ships with the game is now distilled:
  one entry per distinct shader instead of every recorded state (447 KB instead of 8 MB). Setup's "Resolving
  shaders from your game files" step takes about 12 seconds instead of a minute on a Mac (more saved on phones)
  and needs far less memory; the shaders and pipelines it prepares are exactly the same. Idea from SwitchWakerHD
  (thanks @Pulpparty and @depende3000).
- **Settings in the game's own pause menu.** The common settings now have a page in the item menu, drawn like the
  game's own menus (its paper, font, arrows and menu sounds, read from your copy of the game). Open it with the new
  arrow left of the items, by pressing Left from the leftmost item column, or by swiping. Tabs: Camera, Controls,
  Screen, Game (the built-in gameplay options, applied at once) and Mods, where a mod can show its own options. It
  works with a controller, keyboard, mouse (also on the TV picture in Pro Controller mode) and touch, and follows the
  game's language in English, French, German, Italian and Spanish. The full Settings window (Esc, F1 or holding
  Select) stays for everything else; both change the same settings. `WWHD_GAME_SETTINGS=0` hides the page. Players'
  and mod authors' notes: [docs/settings-page.md](docs/settings-page.md). Idea from GreenNaugahyde's Android fork.
- **Sound: waves, wind and other looping ambience no longer cut out.** The game's sound engine stops a sound channel
  when its audio work runs late, which on the Wii U meant an overloaded sound chip. On a computer or phone a single
  slow frame looked like that, so looping sounds went silent until the game started them again. That check is now off
  (also after loading a save state); `WWHD_DSP_KILL=1` restores the game's own behaviour. In a test with a short stall
  every two seconds, 33 sounds were cut before and none now. Ideas from GreenNaugahyde's Android fork and SwitchWakerHD
  (thanks @Pulpparty).
- **Diagnostics: a hang watchdog and a main-thread profile.** When no new frame arrives for 3 seconds, the log now
  gets a dump of the render thread and every game thread (what each waits for and where), repeated a few times, and a
  note when frames resume; `WWHD_NO_WATCHDOG=1` turns it off. `WWHD_MAIN_SAMPLER=1` (also in Android's `env.txt`) logs
  every 5 seconds where the game's main thread spends its time. The Vulkan memory log (`WWHD_VK_MEMORY_LOG_FRAMES`)
  now also lists pipeline counts, the warm pool and the recipe database. Idea from SwitchWakerHD (thanks @Pulpparty
  and @depende3000).
- **Shader translation: cube-map helper shaders translate again** (Vulkan and Metal). Some library shaders set a
  cube-map layer index on a texture slot that, in some states, holds an ordinary texture; the translator then used an
  undeclared variable and the shader failed. Shader preparation now finishes with no failed shaders (11 on Vulkan and
  18 on Metal before).
- **Vulkan: shader preparation no longer stops at a shader it can't translate.** One untranslatable shader used to
  end the preparation, leaving every shader and pipeline after it unprepared. Now that shader is skipped and logged,
  and the rest are prepared.
- **Vulkan: pipelines made from Metal recipes compile in a low-priority background queue** instead of the start queue.
  They no longer compete with the game's own compiles during play; pipelines the game actually uses move to the start
  queue from the next start. On a Snapdragon 8 Gen 3 phone, play and start-up are unchanged, since all of them finish
  before play. The queue matters with larger recipe sets. `WWHD_VK_METAL_QUEUE=start` restores the old behaviour.
- **HDR output on Linux, and HDR10 for displays without scRGB** (Vulkan; #311, thanks @mkopec). Settings → Graphics → HDR output now also
  works on Linux under Wayland. Where the system offers no scRGB output (Mesa drivers on Wayland), the game presents
  HDR10 (BT.2020 with the PQ curve) instead, with the same paper white, peak and exposure settings; the overlay shows
  which one is used. On compositors where SDL picks XWayland (such as sway), choosing HDR makes the game start on
  Wayland from the next start, since X11 windows can't show HDR. Under gamescope (Steam Deck),
  which gives XWayland HDR itself, the game stays on XWayland. Windows is unchanged.
- **World editor: fixes for full rooms and model changes** (#281, thanks @KelpyCode). When a room's memory was full,
  the game could crash while loading a placed object's archive. Now an object whose archive doesn't fit is not created
  (the editor says why) and is tried again on the next room load. Kit models and island buildings were checked against
  the whole room budget for buildings (32 MiB free) instead of their own size, so a watched model's new version could be
  refused until something was moved; the check now asks for the model's own size plus a small reserve, and the new
  version shows up right away. Changing a placement's kit or static model now also brings that model's own collision,
  live in the running game.
- **Bloom is smooth again at higher internal resolutions** (#307, #308, thanks @itsarahtonin). At 2x and 3x the glow around lit windows,
  doors, torches and Bokoblin eyes broke up into blocks and streaks, and small bright things such as rupees glowed
  only at some angles. The game makes its bloom from small copies of the picture, which were made at the higher
  resolution too: the pass that reads the picture skipped pixels, and the blur's lumps, which the console's final
  upscale blends away, got pixels of their own. The small copies now keep the console's size and read the picture
  as the Wii U does, so the glow looks as it does at 1x. 1x is unchanged.
- **macOS: move and resize the GamePad picture with the mouse** (#305, thanks @shaneoreilly). In the TV window, drag the
  picture-in-picture GamePad with the right mouse button (or with Option held) to move it, drag from its bottom-right
  corner or use the scroll wheel over it to resize it (5–100%). The placement becomes Custom and is saved. A plain left
  click on it is still a GamePad touch; menus and the editor keep their own mouse handling.
- **Torchlight on objects is sharp at higher internal resolutions** (#313, thanks @itsarahtonin). Torches and other
  point lights are lit through a half-size light buffer that lit objects read back with a depth-aware upsample. At 2x
  and 3x that upsample still worked on the console's grid, so the light along the edges of lit objects came out in
  blocks the size of console pixels. It now uses the larger buffer's own grid. 1x is unchanged.
- **Linux on Mali (panvk): no more flickering shapes in the sky** (#310, thanks @mkopec). Parts of the clouds and haze on
  the title screen and at sea flickered away in hard-edged chunks as the camera moved, because Mali drops pixels just
  past the far plane. On the panvk driver the game now clamps depth instead (`WWHD_VK_DEPTH_CLAMP_ALL=0` turns this off).
- **Linux: the installed game is about 10× smaller** (#314, thanks @missionfloyd). Setup now builds the game code without
  debug information and strips debug data when linking, so the Linux game shrinks from over 500 MB to well under
  100 MB, and setup compiles faster. Developers can keep debug information with `--debug-info` or
  `WWHD_SETUP_DEBUG_INFO=1`.
- **World editor: easier Claude / MCP setup** (#296, thanks @KelpyCode). `--editor --mcp` turns Claude / MCP access on at
  start (`--editor` alone keeps it off). The access token is now kept across restarts (Settings → Editor → Claude / MCP
  shows it, with Copy and New token), the Allow window has **Allow for this session**, and **Copy config for Claude
  Desktop** gives a ready entry for the Claude desktop app (through the `mcp-remote` bridge, needs Node.js 18+). See the
  editor docs.
- **World editor: exact joins and marked faces** (#281, thanks @KelpyCode). New ground whose join vertices sit exactly on
  an island's own vertices now counts as joined, so no small offset is needed any more (geometry that only touches, within
  0.25 units, is not overlapping). When a model is refused, the faces that cause the conflict are tinted pink in the editor,
  and `placement_conflicts` over MCP lists them. A part that only rests on the island's ground no longer counts as a
  conflict.
- **Metal: the shader cache keeps track of versions.** Its file now records the cache format, the macOS version and the
  GPU; entries from another version are dropped and repeated rows are pruned when it is rewritten
  (`WWHD_SHADER_CACHE_VERSIONING=0` turns this off).
- **Vulkan: new opt-in switches**, all off by default (ideas from aurora's GX layer, MIT):
  - `WWHD_VK_TEXTURE_STAGING=ring` (and `WWHD_MTL_TEXTURE_STAGING=pool` on Metal) stage texture uploads through the
    frame's upload memory; on the test phone this shortens the worst frames at area loads a little.
  - `WWHD_VK_METAL_RECIPES=1` lets the setup's Vulkan preparation also build pipelines from the head start's Metal
    recipes: fewer pipelines are compiled during play and first-visit hitches are shorter, but on phones the larger
    preparation can still be compiling while you play, so it stays opt-in for now.
  - `WWHD_VK_TEXTURE_BUDGET=1` keeps texture memory within a budget, releasing least-recently-used textures and
    reloading them when needed (for low-memory devices).
  - `WWHD_ARTISTIC_MIPS=1` gives textures with hand-drawn mip levels a resolution-aware level-of-detail bias.
- **Performance report:** new lines for the texture cache and the GPU timeline (GPU busy time per frame and the gaps
  between command buffers; on Vulkan with `WWHD_VK_GPU_TIMESTAMPS=1`).
- **World editor: island extensions can join an island's ground** (#281, thanks @KelpyCode). New ground that meets an
  island's ground at the same height (up to the 30-unit step Link and villagers walk over) counts as joined instead of
  overlapping, and an extension's sides may go into the cliff under its top; walls, raised parts and roofs still count.
  Villagers, start points and routes only count what rises into the space they need, and Windfall's kids, Tott and the
  pirates are recognised as villagers. The boat route around Windfall keeps the shop ship's real size clear.
- **World editor: placing a large model of your own live no longer crashes the game** (#281). With `add_actor`, a big
  model could be left out (its archive was being prepared again at that moment) and removing the failed actor then
  crashed the game. The model now appears as it does from the manifest, and an actor whose model can't be loaded is
  reported in the editor instead of crashing.
- **Mac: textures are as sharp as on the Wii U.** The game gives most textures a level-of-detail bias (usually one
  level sharper); Apple's samplers can't apply it, so on the Mac (Metal and Vulkan) textures were drawn one level
  blurrier. The bias is now applied in the shaders, so ground, walls and effects such as the glow under the Triforce
  chests look as intended. Windows, Linux and Android were already correct.
- **One mod that can't start no longer stops all the others.** A mod whose requirement can't be met (for example a
  GameCube game for mods that was moved or deleted) is now skipped on its own, along with any mods that need it, with
  a message in the log, in Settings → Mods and over the game saying what's missing and how to fix it. Before, it
  stopped every code mod from starting, including the Story Notebook and the sky island.
- **The glow under Triforce Shard and Chart chests no longer shows a blocky checkerboard** (#297, thanks
  @aaronlink127). The glow's texture has mipmap levels, and the second level was read from slightly the wrong address,
  so it showed scrambled blocks once the game sampled it (at high resolutions, where the game sharpens it by one
  level). Both renderers now find every level the way the Wii U does.
- **Performance report: the "uniforms" time is split into its parts** (#178): stage setup, packing, the game's
  own blocks and the support upload, so a report shows where that time goes on your device.
- **The camera is smooth again in the Boating Course minigame with frame interpolation** (#299, thanks
  @aaronlink127). The Boating Course draws two cameras at once, and after a few stage changes the two took each
  other's history slot on every frame, so the camera moved at the game's 30 steps per second while Link and the boat
  were smoothed, which made them seem to vibrate. Each camera now keeps its own history. This affected 40, 60 and
  120 fps and true 60; game logic and 30 fps are unchanged.
- **Android: setup now prepares model shaders by default, for far fewer stutters.** "Prepare model shaders
  (recommended)" is ticked on Android. After setup, the game draws every model, room and placed character once and
  visits every stage, hidden behind the setup's progress screen, so the shaders are ready before you play. On a
  Xiaomi 14 this cut shader waits on a 25-place test route from about 1,000 to about 35. It takes about 40 minutes
  on a recent phone (longer on older ones); you can untick it, and Cancel keeps what was prepared. Desktop setup is
  unchanged. Also fixed: on a fresh setup, the shaders prepared during setup's warm-up were not kept (Android and
  desktop Vulkan), and a chosen step that cannot run now says why instead of being skipped silently.
- **Mac (Metal): the distant sea at the horizon no longer flickers between runs.** Metal drew some objects straight
  from the game's memory while the game was already writing the next frame's positions into it. Vertex data the game
  rewrites is now copied when a draw is recorded, as on Vulkan. This also fixes a rare case where Metal could reuse
  overwritten settings from a recycled upload buffer. Shader settings outside display lists get the same treatment.
- **The distant sea and grass at Outset's cliff no longer change colour from run to run** (#178). The game shares
  one "current fog" between two CPU cores: while one core briefly switches it to the sea's fog, the other could copy it
  into the scene settings, so some frames picked up the sea fog. The copy now always takes the scene's normal fog,
  which is what the Wii U's timing gives. The same race in the other direction (the sea's waves picking up the normal
  fog, visible as a changing band at the horizon) is fixed too: every fog copy now reads the fog its own thread set.
  Sea and background fog are unchanged, and there is no speed cost.
- **World editor: kit models are easier to work with** (#281, thanks @KelpyCode). Replace from file and Watch file
  no longer fail with "invalid model declaration" on a model that uses the game's own materials, and they no longer
  refuse a new file that has a collision mesh. An object the game left out at start-up because something was in
  its way now appears as soon as you move it to a clear spot. You can keep a preview picture on a game material in
  Blender: the import removes it from the package by itself and says so. Placement now checks an object by its own
  shape instead of a box around it, so a large L-shaped piece no longer "hits" villagers, start points or routes
  that sit in the open space of its corner; anything its shape really reaches still blocks it. The route around
  Windfall at sea level is now named as the boat route it is.
- **Fixed: choosing Continue after a Game Over froze the game with frame interpolation on** (#295, thanks
  @aaronlink127). The Game Over screen's logic runs from a drawing step, so the extra in-between frames moved it
  forward before the save question was open, and the game picked "To Title" by itself. That logic now advances once
  per game step, as at 30 fps. Continue, Quit to Title and Save/Cancel work at 30, 40, 60, 120 and 240 fps.
- **Scenes look the same every run, like on the Wii U.** The game rewrites some per-frame scene settings while the
  renderer is still drawing the previous frame's display lists, so a few draws could pick up the next frame's values
  and some pixels (the distant sea at Outset's cliff, the Forbidden Woods canopy) changed from run to run. Display
  lists now draw with the settings as they were when the game submitted them, as the console's GPU does (Vulkan and
  Metal). Cost on an Android phone: about 2% render time in the heaviest scene tested, none measurable elsewhere.
- **Floating-point values are now loaded and stored exactly like on the Wii U.** The game's float loads and stores
  now move the bits the way the console's CPU does: special values (signalling NaNs) are no longer changed on the way,
  and a value that doesn't fit single precision is stored the way the console stores it. In our test runs the game
  plays exactly the same as before, with no measurable speed cost (measured on an Android phone). The decompiled
  game code is now checked against the same exact behaviour.
- **Fixed: building code mods could fail on Windows with "Access Denied"** (#282, thanks @Eggtooth). While setup
  builds code mods, the game reads the build's progress file for the progress bar. Windows refused to replace that
  file while the game had it open, so the build stopped at a random point. Setup now replaces it the way Windows 10
  and later allow for open files, and a progress update that still can't get through is skipped instead of failing
  the build.
- **Quit button on the file select screen** (#278, thanks @Tamryell and @CaptainLibrary). The save-slot screen has a
  **Quit** button at the bottom in the game's own style: press **X** (or click it) and confirm with Yes (No is
  selected first). Handy with a controller, on the couch or with remote play. Settings → Controls can hide it.
  The button and its Yes/No question use the game's own lettering, button plates and selection highlight, read from
  your game files, so they look like the game's Return/Erase/Copy/Start buttons.
- **Shader preparation's models step is steadier.** Four crashes in the step are fixed (a title-screen button
  pressed twice, an area requested before the previous one was released, and two cases where it released files the
  game was still using). Four characters that always stopped the step are now skipped from the start instead of after
  a restart. The step records the same shaders as before.
- **Controllers can keep playing while the game isn't focused** (#267, thanks @Linken17). Settings → Controls →
  **Controller input when the game isn't focused** (off by default): for a second screen, streaming or remote play.
  Only controllers: keyboard and mouse still work only while the game window is active, and a controller press in
  the background never opens Settings. Not on Android. On macOS it needs macOS 11.3 or later.
- **Fixed: Android said "Not available for this version of the game" for every code mod in Mods > Community**
  (ZeldaWWHDMods#6, thanks @alexander-beepx). An old rule from before Android supported code mods still blocked them in
  the Community list. They can now be installed on Android like on desktop (Code-mod support must be on).

- **Fixed: Link stayed invisible after some conversations with frame interpolation on** (#283, thanks @aaronlink127
  and @Omaley360 for the report, save state and confirmation). Some conversation shots hide Link for a moment; with
  interpolation at 60 fps and above he could stay hidden for a long while afterwards (the cabana door on Private
  Oasis, residents on Windfall). He now reappears exactly when he does at 30 fps.
- **Fixed: shader preparation failed when the game is on a network share (NAS)** (#290). Setup created its shader
  folder with "only this user" permissions that many network shares can't apply, so even setup itself couldn't write
  into it. The folder now gets the same permissions as the rest of the game folder. Also, "Setup in a console window"
  no longer warns that network paths are not supported.
- **Less shader stutter on Windows, Linux and Mac (Vulkan)**: after setup's models step, the game now builds every
  recorded shader pipeline in the background while you play, on low-priority threads, starting once the game is in
  play so the boot isn't slowed. In our tests over 19 places, pipelines built mid-play dropped from about 2,100 to 9.
  The models step now also visits every room with a player start, every sea island and each particle effect once,
  and a stage whose name matched a skip entry is no longer left out (the whole sea was skipped before).
- **World editor: use the game's materials without MCP** (#280, for mod makers). The model import has a new option
  **Use the game's materials (kit)**: pick the room (Link's by default), copy its material names for Blender, and the
  dialog shows which of your materials draw with the game's own textures, with a picker to map your own names onto
  the room's materials.
- **World editor: replace, watch and remove imported models** (#287). **Replace from file…** re-imports a model under
  the same name, and everything placed with it updates, collision included. **Watch file** re-imports it whenever
  you save it from Blender. **Remove** lists anything still placed with the model and asks first; Undo brings it all
  back. Also fixed: a removed object no longer counts as ground for the editor's own checks.
- **Fixed: characters didn't show up in a scene's Demo step** (#285, for mod makers). Link now starts at his first
  position key instead of walking there from wherever he stood, and game characters created for a demo (a pig, for
  example) follow their keys instead of their own routes. The editor warns in yellow when an actor's keys never come
  into the demo camera's view, and a first position key is placed at Link instead of far out at sea.
- **Fixed: Fast Forward's 3x and 4x ran only as fast as 2x** (#268). On a 60 Hz display the game waited for the screen
  after every step, which capped it at twice the normal speed. While Fast Forward is held, the game no longer waits
  for the screen, so 3x and 4x really run three and four times as fast, with or without frame interpolation and
  in True 60. Normal pacing comes back cleanly when you let go.
- **Experimental setup step: "Preparing shaders: models"** (off by default). When switched on in setup, it draws every
  object model, every stage's rooms and the characters and objects they place, the sky and weather at different times of
  day, plants and the file select once with the game's own code, so their shaders are ready before you play: in our test
  route, shaders compiled during play dropped from 277 to 33. It takes about 8 to 10 minutes on a Mac.
- **Smaller, faster shader caches:** each shader is now stored once in the pipeline recipes and the SPIR-V cache (the
  SPIR-V cache had stopped growing at its size limit), and shaders of an object's models are prepared as soon as the
  game loads that object.
- **Frame interpolation no longer changes the game** (40, 60, 120 and 240 fps). Extra frames drawn between the game's
  steps used up random numbers and decided what was visible with the blended camera, so enemies, effects and sounds
  could play out slightly differently than at 30 fps. The game now plays exactly as at 30 fps (at 40 fps also while
  Z-targeting); only the picture is smoother.
- **40 fps without judder** (#254): every frame now shows the game at its exact point in time (¾ of a step apart),
  instead of half, half, one and one step in turn. Camera turns are even.
- **Even more moves smoothly** with frame interpolation: camera shake, the sky's clouds, eye movements, lava, scene
  wipes, chains, the Swift Sail and boost blur, debris, Valoo, light beams and searchlights.
- **Fixed: fade-ins and fade-outs flickered** with frame interpolation (#273). Fades between scenes are smooth again
  at 40, 60 and 120 fps, including fades to white (for example leaving the Forbidden Woods). Wipes in cutscenes keep
  the same length at every frame rate.
- **More moves smoothly** with frame interpolation: boss hit flashes, sand floors, cloth and flags, water masks, shadows
  and mod HUDs. Objects at the screen edge no longer pop in or out between the game's steps.
- **Mods can use the game's own HUD art** (for mod makers): a guest mod can draw any texture or pane of the game's
  2D layouts (map frames, icons, markers) from the player's own game files, check whether one exists first, and
  ask for it enlarged smoothly and sharpened.
- **Fixed on Android: the "too warm" pause during setup could flash on and off in a loop** (#277) on some handhelds
  (AYANEO Pocket EVO and Pocket S). A heat pause now needs a real temperature to confirm it and always waits for you:
  **Continue anyway** works at any time, and **Continue** appears once the device has cooled down. Setup never goes on
  by itself after a heat pause, also when the app was in the background.
- **Fixed: some effects were drawn in the wrong place at aspect ratios other than 16:9** (#275): the elemental arrow
  glow and rupee sparkles now sit where they belong at every aspect ratio, also after switching it while playing or
  loading a save state.
- **Fixed: a possible crash at 40 and 120 fps when the scene changes** (a door, warp or loading zone while the camera
  moves), in development builds since the frame interpolation logic changes. Also: archive loads and the camera now
  follow the game's steps exactly at every frame rate, so scene changes and distant islands play the same as at 30 fps.
- **Fixed: the mouse camera's up/down was inverted in some interiors** (#274), for example Grandma's house and the
  Pictograph shop. Mouse and right stick now look up and down the same way everywhere, with and without "Invert camera
  up/down", and switching that setting while playing no longer leaves the camera inverted until a restart.
- **World editor: custom items** (#269, #270, for mod makers): opening a chest with a custom item no longer crashes,
  and the item's own icon is held up over Link's head. New items and icon changes now work while the game runs (a chest
  with a new item appears at once); changes that still need a restart are marked "Takes effect after a restart", and
  "Restart and return here" restarts the game and brings you back to the same spot.
- **World editor: own 3D models** (#280, for mod makers): own models now work in the Windows release (their converter
  could not start there before). A model built on an exported island stands exactly where it was modelled, the editor
  says why a model can't be shown instead of asking for a restart, and the import fixes common Blender exports by itself
  (several objects, quads, vertex colours, blended materials, large textures) with a note for each fix. A model with
  its own `_col` collision meshes now gets that collision when added as **Your model**, so Link walks on it and its
  walls stop him, and the import warns when a mesh's normals point inward (the model then looks dark where it is lit).
  The editor docs explain how to use the game's own materials and textures for a model. All of the game's model tools
  also start correctly under the Windows release's Python (no more "No module named …").
- **New setting: Shader compile** (Settings → Graphics). **Off** (the default) draws everything exactly and waits for
  shaders that aren't ready yet, as before. **Fast** keeps playing while new shaders compile and may leave out a few
  objects for a frame or two, for fewer stutters on first visits.
- **Fixed: the sun's glare could make the game behave slightly differently from run to run.** The game's check whether
  the sun is hidden got its answer whenever the GPU finished; it now arrives at a fixed point, so the game behaves the
  same regardless of timing (the glare reacts one game step later than on the Wii U; no cost).
- **The Goron merchants for mods** (for mod makers): the three Goron traders can be placed on a mod island and talk
  with your own text. Also new in the catalogue: torches, flames, fire jets and lava bubbles, Dragon Roost's bomb flower,
  the dungeons' stone block, rocks, boulders and blocks that break (and stay broken until the room loads again), more of
  Dragon Roost's and Fire Mountain's rocks, and Zunari's stall in three sizes.
- **Mod islands are seen from farther away** (for mod makers): island grounds, kit models and distant views stay visible
  across their square and into the next ones, with the game's haze. A stage entry can be a hole Link falls into, and a
  scene's area trigger can play again once Link has left the area.
- **Fixed on Android: false "too hot" warnings on some handhelds** (#254). Some devices report Android's highest heat
  level while they are cool (e.g. the AYANEO Pocket EVO at a 30 °C battery). Setup, the heat guard and the performance
  report now believe that only together with a real high temperature (battery 40 °C or more, or processor 90 °C or more).
- **Smoother frame interpolation** (40, 60, 120 and 240 fps). More things now move smoothly between the game's
  steps: the letterbox bars in cutscenes, the sword trail, the hookshot chain, the boomerang trail, the cannon's aiming
  arc, hair, strings and ropes, the sun, moon, lens flare and sea spray, the ship's hull, grass, trees and flowers when
  hit, and fallen trees as they fade out. Stage fades no longer run faster at higher frame rates, and the camera no
  longer jumps when it moves closer to Link, except when a wall pushes it in (#251).
- **The performance report shows the screen's refresh rate**: the rate the screen actually runs at, the rate the game
  asked for on Android, and whether the chosen frame rate is shown evenly on it (e.g. 40 fps needs a 40, 80 or 120 Hz
  screen) (#254).
- **Fixed: the game only started through the launcher** (#266). Started directly (e.g. `bin/wwhd` or `wwhd.exe`) from
  another folder, it couldn't find the game files. It now always works in its data folder; `--data-dir <folder>`
  chooses one explicitly.
- **A clear message when the mod compiler is missing** (#266). Code mods such as the Story Notebook need it; the game
  now says so over the game and in the Mods tab, with how to restore it (setup → Repair). Content mods (signs, stages,
  models) no longer need it.
- **Fixed: `"Wind Waker HD.exe" --editor` started the game without the world editor** (#266). The launcher now passes
  game options such as `--editor` on to the game on Windows, macOS (`open "Wind Waker HD.app" --args --editor`) and
  Linux (`wind-waker-hd --editor`).
- **Calm water around mod islands** (for mod makers). An island on the open sea can set a calm-water zone, so the
  waves fade out around it the way they do near the game's own islands, and the boat can land at a low pier without
  Link being washed off. Set it in the manifest or in the world editor's Inspector. See [world objects](docs/world-objects.md).
- **Lava for mods** (for mod makers). A `col_lava` ground burns Link exactly like the game's lava (he jumps, loses half
  a heart and is sent back) and makes bombs explode, in mod stages, world objects, island grounds and models with
  several materials. Mod stages and the world editor can place the game's moving lava floor and Dragon Roost's heat
  shimmer; on the sea the water tool can make a lava pool (e.g. in Fire Mountain's crater) that glows and flows like
  Fire Mountain's own lava. See [mod stages](docs/mod-stages.md).
- **Fixed: water in mod stages was not swimmable.** Its surface sat one level too deep for the game's water check, so
  Link stood on it; it now works like the game's own water.
- **Game materials on your own sea models** (for mod makers). A model placed on the sea can name the game's own
  materials (rock, ash, planks, …) instead of bringing textures; they are built from your game files and lit like
  the islands' own buildings at every time of day. Materials with your own small textures can sit next to them in
  the same model, and such a model can also be a distant view. Collision bodies can now have up to 8192 triangles,
  and the parts of one composition are placed together. See [world objects](docs/world-objects.md).
- **Bigger islands for mods** (for mod makers). One collision body on the sea can now be as large as a whole sea
  square (1 km instead of 200 m), like the game's own islands, so a big island no longer has to be split into
  sections with seams. The editor's focus frames objects that size.
- **Detailed performance profiling is now a setting, off by default** (#261, thanks @pancreations). The detailed
  per-draw profiler and the periodic performance lines in the log no longer run unless you want them: Settings →
  Graphics → Overlay → Detailed performance profiling turns them on at once, without a restart. Then play a few
  seconds and use "Copy performance report" for the detailed sections; with it off, the report says so.
- **Fixed: Link's fist could float off his arm with frame interpolation** after the Triforce cutscene, e.g. in
  Hyrule Castle (#255). A part of a model that did not move no longer makes the whole model skip smoothing.
- **Fixed: the game could hang after previewing a scene in the world editor.** A scene that creates an actor
  made the game draw it twice, and its models looped in the draw list. Scene actors are now created like the game's
  own, and a model entered twice is drawn once instead of looping.
- **Fixed: the world editor crashed when jumping into a mod's own stage** (e.g. to a quest step there). Every editor
  jump now uses the stage's game name and checks the room, and the game refuses a jump to a place it can't load.
- **Meta Quest: a floating theater** (#259, thanks @pancreations). On a Quest the game shows on a flat or
  curved screen in your room, with controls for 2D/3D, size, distance, passthrough and recentering; the controllers
  work the toolbar and the name keyboard, a gamepad plays the game. If the VR display stops during play, a "VR display
  stopped" panel says so instead of a black view. Other Android devices are unchanged.
## v0.4.0

- **Fixed: switches and doors waited for a restart in the world editor.** With all of the editor's live kinds
  installed, the table for the port's own actor types was full, so switches and doors fell back to "after a restart".
  They now appear at once like the other actors, and a failure names its cause in the log.
- **Mod stages: the light of a place of the game, the game's trees, joined rooms** (for mod makers). A mod stage
  can take its light from another place, e.g. `"light": {"stage": "sea", "room": 44}` for Outset's daylight that
  follows the game's clock; it can place the game's own trees (small, bushy, large with a scale, palm) as room
  actors; and rooms joined by an open passage are now drawn together. The editor accepts parameters of two types
  (such as a kit given by number or by stage and room). See [mod stages](docs/mod-stages.md).
- **Dynamic resolution** (all platforms, off by default; idea from the GreenNaugahyde Android fork). Settings →
  Graphics → Dynamic resolution lowers the internal resolution in small steps (down to 75% or 50%) while the
  graphics chip holds the game back, and raises it again when there is room. The picture keeps its size and is scaled
  smoothly, and a change of level causes no stutter. It helps on devices where the graphics chip, not the processor,
  is the limit; it costs some extra graphics memory (about 35 MB on a phone). See the Android and Vulkan docs.
- **Fewer shader variants on Metal (macOS)** (idea from the GreenNaugahyde Android fork). Metal now keys shaders on
  the same narrow state as the Vulkan renderer, so the same scenes need far fewer shaders and pipelines (in our Outset
  test about 500 instead of 3,500 shaders); existing shader caches keep working. Pictures are unchanged.
- **Crash logs and performance reports list the renderer's live shaders, pipelines and memory mappings**, which helps
  us find out-of-memory crashes.
- **Less GPU work on Vulkan** (idea and first versions from the GreenNaugahyde Android fork). Shaders use the slower
  exact multiply only where a value may be infinite, and rendered mip chains are built only as deep as the game samples
  them, starting from the first changed level. On our test phone the GPU time per frame fell by about 8–9%; pictures
  match the previous version (a few pixels differ in the lowest bits).
- **Export the game's islands for Blender** (for mod makers). The editor's new `export_glb` command (and
  `tools/story_mods/export_glb.py`) writes a game room, e.g. Outset or Windfall, or one building as a GLB file with
  textures, the game's material names and optionally collision by ground type and actor markers. It is a reference
  for scale, style and material names when building your own islands; the files are your own copy of the game's
  content and must not be shared or put into mods. See [world objects](docs/world-objects.md).
- **Fixed: mod stages in release builds.** The stage builder was missing from release packages, so mod stages,
  `list_kit_materials` and the stage templates failed there; development builds were not affected.
- **Mod stages and scenes: quests through stages, cutscene clips, carrying Link** (for mod makers). Chests,
  defeated Darknuts and warps in a mod stage can move a quest on (`then`), quest places can point into the mod's own
  stage, scenes can use clips from the game's cutscene archives that play once and hold, Link's face animations and
  blending, a smooth `blend` when attaching one actor to another (e.g. the Helmaroc King grabbing and carrying Link with
  the game's own capture animation), and a scene spawn that drops Link in from above.

- **Fixed: Continue last session after quitting inside a dungeon, cave or house.** Starting the game with
  **At start → Continue last session** (or a save state chosen to load at start) put Link at the save file's start
  point on Outset and then left the screen black. Link now arrives where you left off; loading states during play is
  unchanged.
- **Mod SDK: mod dungeon maps for HUD mods** (for mod makers). A guest mod can read the current room's map of a mod
  dungeon (rooms, visited rooms, Link's position, and with the compass the chests), so minimap mods can show mod
  dungeons too.
- **Vulkan stereo (3D) improvements** (#257, thanks @pancreations). Formats that can't be scaled fall back to
  full-size eyes instead of drawing into a cleared image, and stereo modes reuse their image memory between frames.
  Nothing changes with stereo off.

- **Less render-thread work on graphics register writes** (all platforms; idea from the GreenNaugahyde Android fork).
  Register writes look up what they affect in a table instead of walking ranges, shader constants take a fast path,
  and the hot paths no longer use per-thread variables: about 0.3–0.5 ms less render-thread time per frame in our tests.
- **Shadows on GPUs without depth clamp** (older Mali and PowerVR phones; idea from the GreenNaugahyde Android fork).
  Such GPUs used to fail on the game's shadow draws; the port now clamps depth in the shader instead.

- **Fixed: the Pirate's Charm shook without ringing at 60 fps and above** (#262). With frame interpolation the
  game's on-screen interface logic also ran on the in-between frames, where sounds are skipped so nothing plays twice,
  and the charm's ring always landed there. It now runs once per game step at every frame rate, as at 30 fps; this
  also brings the interface's other small animations back to their original speed.

- **Scenes and kit materials for mod makers.** A demo actor can ask for its own copy with `"spawn": "always"` (for
  example the Helmaroc King, while the room's own one waits hidden for its story moment). A room without a material
  mapping now uses the kit's main material instead of an arbitrary one, which fixes streaked or black ground. Scenes
  without text, sounds or story actions no longer need the Story Notebook. New editor and MCP commands:
  `list_kit_materials`, `edit_demo_actor`, `set_package_info`, and `focus` with an eye point.

- **Mod dungeons: sky islands and boss rooms** (for mod makers). A stage can borrow the sky of a game stage (day
  sky, stars or dusk) over your own models; `list_stage_templates` in the editor and MCP lists which stages have a
  sky, a boss door and music to borrow, and the Stages tab can filter for skies. New entry style: an updraft that
  lifts Link into the stage. A big chest can hold a heart container, and a warp can wait until a chest is opened.
  Talks and scene ends can take Link into a stage. A stage can bring its own shader template so it doesn't stutter
  on the first visit (installed after setup: run setup's Repair). Game Over in a mod stage restarts at the stage's
  start.
- **World editor: scenes play right away, and easier demo steps** (for mod makers). A new scene can be played with
  Play scene or Play step without saving and restarting first. In the Scenes window the step row no longer hides its
  buttons on narrow panels; the buttons say "Duplicate scene" / "Remove scene…" and "Duplicate step" / "Remove step",
  a step can be removed with right-click or Delete, and Undo brings back a removed scene. A demo step's actors and events
  are now picked from lists instead of typed as JSON: game characters, models and your mod's characters; sounds (with a
  Play button) and particles by name; joints, animations, Link's modes, time, rain and messages. The JSON stays under
  "Advanced". Full save states made by an older build in editor mode can't be loaded by this one.
- **Water tool: new ponds are swimmable, and pond surfaces always appear.** A new pond's level now defaults to its
  depth above the shore, so Link can swim in it right away; banks stay compact, and nothing reaches down to the sea
  floor. Some pond outlines left the visible water out because its surface model couldn't be prepared; that is fixed,
  and the editor names the reason if a model ever can't be prepared. Such a model no longer stops the game at start.
- **Less render-thread work on the Vulkan renderer** (#178). Shader programs are fingerprinted again only after the
  game writes to them, and texture invalidation now looks only at the textures it can reach. On a Snapdragon phone this
  cut the render thread's CPU time by about 11% in Windfall; the picture is unchanged.

- **Eighteen more islands to place** (for mod makers). Shark, Horseshoe, Rock Spire, Thorned Fairy, Seven-Star,
  Overlook, Stone Watcher, Cliff Plateau, Angular, Boating Course, Gale, Headstone, Greatfish, Cyclops Reef,
  Two-Eye Reef, Diamond Steppe, Mother & Child and Fire Mountain join the island grounds, built from your own game
  files. Diamond Steppe and Mother & Child keep their own moving water. Pits, holes and doorways send Link back to
  the restart point. Fire Mountain comes without its lava for now, and Bird's Peak is too large to offer.

- **World editor: building mod levels, also with an AI assistant** (for mod makers, preview). A new Stages tab creates
  a level from your room models (import, add, build, warp in), adds rooms, places entries, exits, doors with locks,
  chests, enemies, pots and return warps where Link stands, and moves them with handles in the picture. Check lists
  unreachable rooms, keys behind their own doors and room models without UVs or named materials. Every step is also an
  MCP command, so an assistant such as Claude Code can model rooms in Blender and build and look at the level in the
  game; see the new guide "Building a dungeon with an AI assistant".

- **Fixed: ponds on a mod's own island** (water tool). A pond drawn on a terrace of the mod's own island model no
  longer turns into a column down to the sea floor and is no longer refused as "in the way": the water's level follows
  the ground at its shore, the island's own surfaces count as ground, and only what really rises through the water (a
  wall, a pillar, a house) blocks it. Messages now name the game place that blocks a spot and where it is.

- **Mod SDK: a dungeon map for mod dungeons** (for mod makers, preview). A mod dungeon with a map shows it on the
  GamePad's map page (and on the TV's map tab with the Pro Controller): rooms seen from above, made from the rooms'
  floors, the rooms Link has visited, where he stands, and with the dungeon map every room; with the compass also the
  chests (open or not) and the boss door. Only Link's floor is shown for now.

- **40 fps mode.** A new frame rate next to 30, 60, 120 and 240 fps: three game steps over four frames, at full game
  speed. It suits screens that run at 40, 80 or 120 Hz, such as the Steam Deck LCD at 40 Hz or the OLED at 80 Hz, where
  every frame is shown for the same time. On Android the app asks for a matching screen rate; some phones choose the
  rate themselves, and on a 60 Hz screen 40 fps runs unevenly (Settings says so). Keep game speed works as at 60 fps.

- **Mod SDK: dungeons in mod levels** (for mod makers, preview). A mod level can now be a small dungeon: rooms taken
  from any game room or the mod's own models, small-key, boss and shutter doors, chests with a small key, map, compass
  or boss key, enemies (ChuChus, Bokoblins, Keese, Darknuts), pots and a return warp. Each mod dungeon keeps its own
  keys, opened chests and switches; the game's save still only stores a normal entrance. See the example
  "mod-stage-dungeon".

- **Mod SDK: new levels of their own** (for mod makers, preview). A mod can add a new cave or dungeon level with its
  own rooms, reached from a box in a game level and left through a floor exit. The level is built from the player's
  own game files when the game starts, with the look and music of a game level the mod names; doors between its rooms
  work. Saving inside it is safe: the game's save always keeps a normal entrance, so the save still loads with the mod
  removed, and with the mod the Quest Log continues inside. Save states made in a mod level ask for its mod. The editor
  lists mod levels for warping. See the example "mod-stage-cave".

- **Automatic picture-in-picture shows the Wind Waker's song list** (#256). With the GamePad screen set to Automatic
  picture-in-picture, the GamePad picture now also appears while Link conducts with the Wind Waker, with the song list
  and the conducting guide, and goes away again when he stops.

- **Fixed: Link's fist no longer flies in from elsewhere with frame interpolation** (#255). When Link's hand pose
  changed (for example from standing to running, or after targeting), a hand pose could appear for one in-between
  frame at the spot where it was last used and fly to his hand, most visibly at 120 fps and above. A part of a model
  that comes back after being hidden is now drawn where it is, without blending; everything else blends as before.

- **Mod SDK v3 and the editor: Kargarocs with riders and Wizzrobe summoners** (for mod makers). A Kargaroc can carry a
  Moblin or Bokoblin along a mod path and drop it at the path's release point. A Wizzrobe summoner teleports between the
  points of one path and calls waves of enemies at the points of the next, in the game's own wave sizes (up to 20);
  summoned enemies give no drops. The editor sets up both paths when a summoner is placed.

- **World editor: a water tool for ponds, rivers and waterfalls** (for mod makers, preview). Under Add > Water, click
  points on an island's ground: a pond gets a level handle, a river a band with flow arrows, shallow parts to wade and
  a reverse button, and a waterfall forms at a river's step or from two points. Link swims, wades and falls as in the
  game. Banks slope into the island's own grass and sand, the water is the game's own, and foam shows only at the
  shores. Check marks problems in red in the picture. The same is available as MCP commands. On the sea only; a pond
  can't be dug into the ground, so on a slope it sits in a grassy mound.

- **Fixed: the world editor no longer crashes at start when code mods are off.** With Code-mod support turned off
  (and in the decomp version), `--editor` now starts; live editing is off and the editor says so, and edits are still
  saved.

- **Mod SDK v3 and the editor: paths, the wall cannon, warship routes and wandering Floormasters** (for mod makers).
  A mod can draw lines and areas in a room (up to 16 per mod) and its enemies can use them. The game's wall cannon can
  be placed with an area as its firing range: it turns to Link and fires while he is inside, and a bomb destroys it,
  with the mod's own defeat flag and drops. An enemy warship can sail a route back and forth, firing at Link, and a
  Floormaster can glide along a line. The editor draws and edits paths in the picture, and its Check warns when a
  ship's route runs over land or a Floormaster's line leaves the floor; the same is available as MCP commands.

- **Mod SDK v3 and the editor: every placeable villager can walk a route** (for mod makers). The Windfall villagers
  without a walk of their own (the old women, the young women and the large sailors) now walk their routes with
  another villager's walk, fitted to their own bodies when the game starts, from the player's own files. Feet stay on
  the ground at any walking speed. Full save states made with the editor before this update can't be loaded.

- **Keep game speed at 60 fps holds full speed on devices just under 60 fps** (#254). With Keep game speed on, a
  device that draws a little under 60 fps (for example a phone at 57-58 fps) no longer runs the game slightly slow, and
  a short hitch no longer costs game time: the game skips exactly as many in-between frames as it needs, without
  waiting after a skip. A slow device that takes 20-25 ms per frame now shows a third to two thirds of its in-between
  frames instead of almost none, at full game speed. 30 fps, 120/240 fps and Keep game speed off are unchanged.

- **Mod SDK v3 and the editor: sea and dungeon enemies** (for mod makers). The Kargaroc (flying or perched, without
  riders), the red Wizzrobe with its fireballs, the enemy warship (at sea only; its cannonballs hit only Link and his
  boat), groups of one to five Gyorgs (they appear once Link has the boomerang), the Floormaster (it grabs Link and lets
  go again, it never takes him away) and the Big Octo as a target whose eyes are shot out (no swallowing, no whirlpool)
  can be placed, each with the mod's own defeat flag, drops and defeat switch. Defeating them by a mod doesn't count
  toward the game's sea kills.

- **Fixed: things can now be placed on top of a mod's island** (houses, signs, villagers, enemies and other world
  objects); the island no longer counts as "in the way". Objects only block each other where their shapes really
  overlap, so turned buildings next to each other are no longer refused. In the editor, clicking the open sea now
  places an island (or anything else) on the water surface.

- **Mod SDK v3 and the editor: more native enemies** (for mod makers). Stalfos, Redead, Mothula (on the ground or
  winged), Morth, Magtail, Poe, Armos and Armos Knight can be placed, each with the mod's own defeat flag, drops and
  defeat switch, live in the editor. What holds Link (a Redead's scream and bite, a Poe's possession, clinging Morths)
  lets go when the enemy is removed, its room changes or a state is loaded. A placed Stalfos does not split in two under
  a spin attack, and a placed Mothula does not release Morths; place Morths next to it instead.

- **Animated mod models can have several materials too** (for mod makers): up to 16 per model, each with its own
  texture, opaque or cut-out (for leaves, fences, hair) and optionally double-sided, with the same texture budget as
  static models. They work in scenes and demo steps, with save states and in the editor. An example walker is included.

- **Mod SDK v3 and the editor: demo steps, cutscenes played by the game's own cutscene system** (for mod makers, preview).
  A scene can now play a demo: keyframed camera, actors flying or walking along curves (game characters, villagers the
  mod placed, the mod's own actors, and Link in his cutscene poses), messages that wait for A, sounds and effects, one
  actor carried on another's joint (for example the Helmaroc King carrying someone), and time of day and rain that come
  back afterwards. Characters a demo needs but the room lacks are created for it. Demos can be skipped, follow each other
  directly, and a choice between two demo steps picks which one plays. A time change in a demo never starts a new day.
  In the editor, a demo step's lanes appear on the Scenes timeline with keys, clips, messages and carry markers, a
  preview at the cursor and curve handles in the picture; the same is available as MCP commands. Nothing changes for
  players or mods that don't use demo steps.

- **Mod SDK v3 and the editor: more native enemies** (for mod makers). Boko Babas, red and blue Bubbles, Fire Keese,
  Octoroks and Seahats can be placed, each with the mod's own defeat flag, drops and defeat switch. A Boko Baba bites but
  never grabs Link and leaves no flying head behind; a Seahat or Octorok defeated by a mod does not count toward the
  game's sea kills. (The game has no Ice Keese.)
- **Fixed: Link's boomerang, arrows and bombs now hit mod enemies.** Thrown, fired and exploding ones were ignored
  before, also by the Bokoblins, Moblins, Peahats and ChuChus placed by mods.

- **Mod SDK v3 and the editor: island grounds** (for mod makers). Six islands without their buildings can be placed as
  ground for a mod's own island: Crescent Moon, Triangle, Five-Star, Star, Bomb and a fairy island, in the editor's new
  **Islands** list. Each is made from your own game files the first time a mod uses it, has its own collision, shows on
  the horizon from the neighbouring squares, and the ship stops at its shore. Holes drop Link back to the room's start.
- **Mod collision: water to swim in, shallow water, waterfalls, ice and void surfaces**, and a water material for ponds
  (`"material": "water"`). A pond placed above the room's height range is not found as water; the docs explain this.
- **Fixed: mod collision marked as metal hurt Link** (it was read as a damage surface, e.g. on the buoy example). Full
  save states made before this update keep their objects; their old collision is used until the room is next loaded.

- **Mod SDK v3 and the editor: island parts** (for mod makers). Smaller pieces of other islands can be placed like the
  island buildings: Dragon Roost's shrine, torii, walkways, rope posts and sea rocks, Windfall's windmill cap, and two
  Forsaken Fortress shipwrecks. They are made from your own game files the first time a mod uses them, have their own
  collision and take the light of the room they stand in. Island pieces now check the textures they are built from, so
  existing piece caches are rebuilt once.
- **Fixed: the mod actor heap diagnostic** (`WWHD_MOD_ACTOR_HEAPS`) no longer crashes when a game heap isn't set up.
- **Mod SDK v3 and the editor: rat holes and patrolling Moblins** (for mod makers). A rat hole lets out three rats (or
  bomb rats, or a mix) one after another while Link is near; each defeated rat gives the hole's drops, and the hole
  closes once all three are beaten (its `defeat_switch` is set then). A bomb rat's bomb only hurts Link and the mod's own
  enemies. Placed Moblins can patrol a route like Bokoblins.
- **Fixed: a mod enemy, prop, switch or door that the game refuses to create no longer stops the game** later.

- **Island buildings and world objects: only real conflicts refuse a place now** (doors, start points, villagers and
  their walks, chests, event triggers); pots, signs, rupees, message and hint areas and the sea's surface no longer
  count. In the editor a building can be placed anywhere: on a red spot it shows as an outline with what is in the way
  drawn in, and it appears in the game once dragged to a green spot.

- **Mod SDK v3 and the editor: the Darknut** (for mod makers), plain, with a shield, with a helmet, or the Mighty Darknut
  with its cape. Its sword and cape stay its own and go with it, it writes no game switch, and its defeat can open a
  mod door (`defeat_switch`).

- **Mod models can have up to 16 materials** (for mod makers), each with its own texture, so mod islands can mix sand,
  grass, rock and wood like the game's own islands; cut-out materials (glTF alpha clip) for leaves, fences and foliage
  cards, and double-sided faces lit correctly on both sides. New example `world-objects-w5`.
- **Fixed: island buildings in released builds.** The release packages lacked the converter the island buildings
  need.
- **Quick-use locked items** (Mods > Built-in, off by default; #196, thanks @mhbxyz): while locked onto an enemy, one
  item-button press equips and uses the bow (including fire, ice and light arrows), boomerang, hookshot or grappling
  rope; bombs are readied and thrown, and equipping the hammer completes one strike. A **Quick-use animation speed**
  of 1x, 1.25x or 1.5x speeds up the supported equip animations.
- **Camera-directed items** (Mods > Built-in, off by default; #203, thanks @mhbxyz): Link turns once to face where
  the camera looks when you use the bow, boomerang, hookshot, grappling hook, bombs, hammer or an empty bottle, and
  Leaf gusts blow in the camera's direction. Aiming and lock-on work as before.

- **Keep game speed now holds the game's speed at 60 fps when the graphics can't keep up** (#178, e.g. Steam Deck):
  in-between frames that don't fit are skipped instead of slowing the game to 21–25 logic steps a second. The
  performance overlay's slow-motion warning now appears below 29 logic steps a second (was 26) and no longer flickers.
- **Mod SDK v3: more enemies and enemy switches** (for mod makers). The Peahat and a black ChuChu can be placed;
  enemies can open doors through a mod switch once all of them are defeated (`defeat_switch`, also in the editor's
  Inspector); Bokoblins can patrol a route of the mod's own.
- **World objects: island protection now works on the sea** (for mod makers). Placement used to read sea rooms at the
  wrong coordinates and protected nothing there, and dungeon rooms with a turned map were checked turned. World objects
  now keep clear of what the island needs (villagers and their routes, doors, chests, items, switches, cutscene areas
  and the places where Link arrives) by their real size instead of wide 100 m zones, and may stand over grass and trees.
  A world object that can't stand where it is placed is left out with a log line instead of stopping the game; the
  editor shows its footprint in red with the reasons.
- **Mod SDK v3 and the world editor: island buildings** (for mod makers). Mods can place some of the islands' own
  buildings as `"actor": "piece:<id>"`: four Outset houses (their windows light up at night), Outset's lookout tower
  and well shelter, the Flight Control Platform, the Private Oasis cabana and Tingle's tower. They are made once from
  your own game files, lit by the island's light at every time of day and in all weather, and Link can walk on them;
  their doors lead nowhere. A building must keep clear of the island's villagers and their routes, chests, doors,
  items and cutscene areas (the editor shows what is in the way), and a room's buildings share 24 MiB. In the editor
  they are in the Game objects palette.
- **Performance report: it says whether Keep game speed is on** (and at which interpolation rate), and the log records
  its value and where it came from at start and on every change.
- **Controller rumble no longer stops by mistake:** the safety stop for a stalled game could switch off a rumble that had
  just been started. The game's list of villager names (for mod makers) is now kept in the mod manager's folder; it is
  built once more after the update.
- **Mod SDK v3: placed villagers can walk a route.** Uo1, Uo2, Uo3, Um1 and Um2 walk up to 15 points with their own
  walk: once, in a loop or back and forth, at their own pace or yours, with optional strolling pauses. They still stop
  to look at Link and talk as usual, and a walker that runs into a wall or walks off an edge is caught. Your own
  models' routes can also go back and forth, pause now and then, and name their walk and idle clips.
- **World editor: a Route section in the Inspector** for walking villagers and your skinned models. Add points at Link
  or the camera, drag them in the picture, reorder or remove them, and set speed, mode and pauses; the route shows in
  green, and stretches without walkable ground in red. New route commands for MCP clients.
- **Mods and the world editor can place the game's own objects by name** (`game:palm`, trees, tables, shelves, lamps,
  plant pots, flowers, nests, the Rito and sea flags, the sea lookout tower, grass, flowers and small trees): they load
  from your own game files, never from the mod. In the editor: Add > Game objects, with Variant, Turn and Scale in the
  Inspector; `list_game_objects` over MCP.
- **Mod SDK v3: thirteen more Windfall villagers can be placed** (residents uo1, uo3, ub1–ub4, uw1, uw2, um2,
  sa1–sa4); um3, sa5, ug1 and ug2 are refused with the reason.
- **Mod SDK v3: more enemies** — red, blue and yellow ChuChus (`parameters.variant`), the Miniblin, and Bokoblins with
  a shield or a machete, each with the mod's defeat flag and drops. The editor picks a villager or an enemy variant
  from a list in Add and in the Inspector.
- **World editor: the Inspector no longer says an enemy's changes wait for a restart** when they apply at once.
- **World editor: story changes while the game runs.** Quests, quest talks (also those for the game's villagers),
  letters and charts change in the running game at the next calm moment, with every edit, Undo and Redo; an item's
  name, description, amount and use change at once. A new item, its icon, held model and hold_up, and removed charts
  still wait for a restart, and the status bar says which. The Quest Log is never touched: saves and save states
  always play with the current story, and the status bar says when a renumbered step moved a loaded quest.
- **World editor: New mod…** starts a new, empty mod of your own from inside the editor (also `new_mod` over MCP):
  its own package, turned on in your mod profile and opened at once.
- **World editor: quest talks for the game's villagers.** The game's own villagers show their names in the picture;
  click one to give it a quest talk in your mod, as a new quest, a new step or a step's talk (also `list_villagers`,
  `pick_villager` and `add_villager_talk`). The villager's own dialogue and save flags are never changed.
- **World editor: placing and dragging fixed.** Clicks find the ground under the mouse again (piers, roofs and grass
  were missed or hit the sea floor); residents, enemies and props appear at once also in a mod that had no actors at
  start-up; a dragged enemy or resident now moves with the drag instead of staying at its old spot; and a resident's
  type is chosen in Add and in the Inspector.
- **Story mods: Bokoblins see Link.** Bokoblins placed by a mod stood blind and never attacked; they now notice Link
  at the game's usual range and fight. (A save state with such a Bokoblin from before puts it aside.)
- **World editor: the docked panels react to the mouse again.** Since the dockable panels arrived, the full-screen
  picture could sit in front of the docked panels, so they got no hover or clicks on any renderer; the picture now
  always stays behind them.
- **Android: handhelds with a fan keep 60 fps longer** (#247). Their heat guard now pauses 60 fps at a thermal headroom of
  1.00 instead of 0.90 (Relaxed: 1.10); the AYANEO EVO and KONKR Pocket FIT Elite ran 60 fps well around 0.90-0.96.
  Phones keep their limit.
- **World editor: native scene previews after loading a save state.** A scene's native version now also plays in the
  preview after a save state was loaded or after a preview fell back to the scene's steps, and the editor says why
  when it can't restore the world after a preview.

- **Without mods and without `--editor`, the world editor and the Mod SDK v3 stay completely off.** Nothing of
  theirs runs or reserves game memory then, so full save states made without mods by builds from before 17 October
  load again.

- **Story mods: more of a quest without code** (for mod makers). Content packages may hold only letters, charts,
  items or quests; letters can wait for a quest or flag and a number of game days (`when`, `after_days`); characters and
  scenes can give a treasure chart; items with `hold_up` are held over Link's head when he gets them; placed chests can
  hold more rupees, a heart piece or container, or the mod's own items (with a "Chest holds" picker in the editor); and
  `reset_quest` also clears the quest's charts and items.
- **World editor: letters, treasure charts and items** (`--editor` and its MCP tools, for mod makers). A new Story tab
  and commands create, change and remove letters on their own, treasure charts (with the X placed at Link or the
  camera) and items (with icon import). Removing something still in use is refused with the list of its uses.
- **Android: heat guard for handhelds with a fan** (#247). AYANEO, KONKR, AYN and Retroid handhelds now keep 60 fps
  until they are much hotter than phones, and the new **Settings → Graphics → Heat guard** (Normal / Relaxed / Off)
  sets how early 60 fps pauses when the device gets hot. Phones keep their current limit by default.
- **Android: even frame pacing at 60 fps.** A frame that is ready early now waits a few milliseconds, so each frame
  stays on screen equally long. With **Record graphics on a second thread** on, a third of the frames on a 120 Hz phone
  screen used to stay for one or three refreshes instead of two (a slight judder); now almost all stay for two. The
  game's speed is unchanged. On by default on Android.
- **World editor: scene editor, live actors and smooth dragging** (`--editor`, for mod makers). A new Scenes window
  edits a scene's steps, takes camera keys from the fly camera, shows a timeline to scrub and retime, and sets choices,
  walking paths, triggers and the native version; scenes preview in the game with Skip and Stop. Pots, barrels, crates,
  switches, doors and enemies now appear and change live in the room, and dragging an actor moves it smoothly in place
  (one undo step). The editor and its MCP tools also cover the new quest forms: talks, flag and multi-quest conditions,
  finishing a quest and places inside buildings.
- **Mod SDK v3 preview: world objects** (for mod makers). Mods can place solid scenery and walkable islands in the sea,
  with collision from the model and wood, sand or grass ground; objects that bob on the waves or drift and can be
  ridden; surfaces Link can climb, hookshot and grapple; islands that are visible from neighbouring sea squares, get
  a ring on the sea chart and an arrival notice; and animated coast foam that uses the game's own foam look.

- **GamePad picture-in-picture: simpler settings** (#221). Settings → Display → Picture-in-picture now has one slider each
  for size (5–100 %) and opacity (10–100 %). Dragging the picture places it freely, and clicking one of the nine circles
  in the diagram snaps it to that spot.
- **Mod quests: finishing, flags and places inside buildings** (for mod makers). A character's dialogue or a scene's end
  can now finish a quest (the reward is given once), characters and quest steps can react to the mod's own flags or to
  several quests at once, a character can offer step-specific conversations, and a quest step can point into a
  building, cave or dungeon (the notebook shows where, and the sea chart marks the island).
- **Graphics: toon clouds, horizon haze and cloud shadows** (Settings → Graphics → Effects, all optional).
  **Cloud style** adds *Toon clouds (Lite / High)*: puffy, cel-shaded clouds that follow the game's own clouds, weather
  and time of day (Original stays the default; Lite is the lighter one for weaker devices). **Horizon haze** (100 % =
  original) gives a clearer, deeper blue sky when lowered together with Bloom strength. **Cloud shadows** (off by
  default) let the drifting clouds cast soft shadows on the sea, islands and characters. Stereo 3D keeps the original
  clouds for now.
- **Mod SDK v3 preview: native scenes** (for mod makers). A scene can include an optional native `turn_camera`
  version that the game's own event system plays: two residents turning toward each other and a camera move. It can be
  skipped with Plus and survives save states, and the scene's normal steps play whenever the native version can't run.
- **Android/Vulkan: texture decoder self-test.** Phones that decode compressed (BC) textures in a compute shader now
  check that decoder at start-up and switch to the CPU decoder if the graphics driver gets it wrong (Qualcomm's driver
  762 miscompiled it, leaving speckled edges on the HUD hearts and streaks on water when that path was used). One rare
  case in signed BC4/BC5 textures also decodes correctly now.
- **Mouse camera: smooth while sailing** (#237). Turning the camera with the mouse on the boat (sailing, paddling,
  salvage) now follows the mouse directly at the same sensitivity as on foot, instead of turning in jerky steps.

- **Settings dialogs and phone text size.** Every dialog in Settings now has a close button in its title bar and also
  closes with a tap outside it, Esc, B or Back; long dialogs such as Gyro aiming keep Close on screen. On phones,
  Settings uses smaller text so more fits at once, while buttons stay at least 7 mm tall to tap. Tablets, handhelds
  and PCs look as before, and the UI size setting still wins.
- **Android: code mods** (such as the story quests). Turn on **Code mods** in the setup app (or Settings → Mods): your
  device builds the game again with mod support, and builds each code mod itself the first time it's used. Uses the
  compiler and Python the setup already has; the download grows by only a few KB.
- **Record graphics on a second thread** (Graphics → Advanced, off by default). The render thread hands recording and
  submitting the Vulkan commands to a second CPU thread. On a Xiaomi 14 it makes typical frames a little faster (about
  20% less render-thread time) but adds short hitches (the slowest 1% of frames about 3 ms slower), so it stays opt-in
  everywhere for now. **Steam Deck owners:** please try it on and off in the same spot and tell us the fps, the 1% lows
  and whether the Deck runs warmer.
- **Shader cache saved more often:** pipelines built while playing are now saved every few minutes and when the Android
  app goes to the background, so fewer are rebuilt after a crash or after Android closes the game.

- **World editor (preview, for mod makers):** start the game with `--editor` for a dedicated editor mode: after the
  title screen and file select it opens a free camera with its own panels (toolbar, outliner, inspector, problems &
  export, log). Place new actors by clicking into the picture, move and turn them with handles (grid and angle
  snapping), import `.glb` models with clear limit checks, write dialogue with a live preview in the game's message box
  and choose what happens after it, change everything with undo/redo, warp to any island, room or quest place, check
  the package with a clickable problem list and export it. **Play / Stop** lets you test as Link in a test mode that
  never touches your real save, and Stop puts the world back. New enemies, pots, switches and doors appear after a
  restart. Saving writes only your mod's own package. See docs/mod-editor.md.

- **World editor: Claude and other MCP clients** (for mod makers). In `--editor` mode, Settings → Editor → **Claude /
  MCP access** lets Claude Code (or another MCP client) use the editor's commands: place and change actors, write
  dialogue, warp, take screenshots and check the package. It is off at every start, only reachable from your own
  computer with a new token each session, and removing, replacing or exporting asks you to **Allow** in the game first.
  See docs/mod-editor.md.

- **World editor: visual quest editor** (for mod makers). Build a quest as a graph: steps are nodes, and dragging
  from one step to the next chooses who moves the quest on; branches, unreachable steps and other problems show on
  the nodes. **Start at this step** jumps straight into a test of any step (test mode, only your mod's own progress
  is set), the quest step and your mod's flags show live while you play, and you can search, select several actors
  and copy/paste actors and steps, also into another room.

- **World editor: live handles, docking panels, Esc** (for mod makers). Dragging a move or turn handle now moves the
  actor (or the whole selection) live in the game, still as one Undo step. The editor's panels dock to the screen edges
  and into each other as tabs, with a default layout and **Reset layout**. While placing, dragging or connecting quest
  steps, the first Esc cancels that; Esc with nothing to cancel opens Settings.

- **Mod SDK v3 preview: enemies, props, switches and effects** (for mod makers). Mods can now place the game's own
  residents, breakable props, switches and doors, and enemies with their own state; original mod enemies take damage,
  react to hits, can be targeted, defeated and drop items; mod props can be carried and thrown, and original item models
  can sit in Link's hand; plus a curated set of the game's particle effects, simple mod effects and custom textures on
  placed props. New original example: a patrolling enemy.

- **Android two-screen handhelds:** with GamePad screen set to Off, the game no longer takes the lower screen for a moment when it starts (#222).
- **PowerVR phones (e.g. Pixel 10): no more stretched spikes** (#207). On PowerVR GPUs the game now converts vertex
  data on the CPU automatically, because their drivers decode some of it wrongly in the shader. Only the one kind of
  data they get wrong is converted (found with a tester's help), so it costs much less speed than converting all of it;
  **Graphics → Advanced → Convert vertices on the CPU** switches it off (Automatic restores it).
- **Shortcuts: remapping works, Esc opens Settings** (#220). Remapped shortcuts take effect again (the Controls tab was
  catching the input first). Every binding clears the same way in Controls and Shortcuts (right-click, or Delete /
  Backspace / X on a focused binding); extra controller buttons (Capture/Share, rear paddles, touchpad click) can be
  bound; Home is listed under Settings. **Esc** now opens Settings (with a captured mouse the first Esc frees it), F1
  keeps working for now, and on macOS Cmd+, still opens Settings from the app menu.

- **Steam Deck Gaming Mode: sharp picture by default** (#214). In Gaming Mode the game now starts in full screen with the
  GamePad picture as picture-in-picture, because Gaming Mode shows one window at a time and a separate GamePad window
  made the picture blurry. Also with the Windows build through Proton. Your own saved choices and launch options still
  win; the old launch-option workaround is no longer needed.

- **Sploosh Kaboom: no more doubled hit and miss markers at higher frame rates** (#179). The board's markers are moved
  between cells once per game step; the in-between frames no longer blend a marker from its old cell to its new one.

- **Option to turn off the letterbox bars while targeting** (#114). Settings → Mods → Built-in → Camera →
  **Letterbox while targeting** (on by default). Switched off, normal Z-targeting no longer shows the black bars;
  cutscenes, scripted cameras, minigames and item aiming keep theirs.

- **Run/swim speed: boost bar options and "Roll, then hold A"** (#233). New **Show boost bar** switch; with Boost time
  set to no limit the bar no longer appears; the boost bar and the climbing stamina wheel now hide while menus, cutscenes
  and conversations are on screen. New boost button **Roll, then hold A**: roll while running and keep A held to boost
  until you let go (on land).
- **Android: big update for phones and handhelds** (most ideas from GreenNaugahyde's Android fork):
  - **Fewer stutters after Android closes the game:** the shader cache is now also saved every few minutes and when the
    app goes to the background, so the next start doesn't rebuild what you already had (desktop benefits after a crash
    too).
  - **Display refresh rate:** the game asks Android for the rate it draws (60, or 120 with 120 fps interpolation). Some
    phones (for example Xiaomi with HyperOS) still limit games to 60 Hz on their own.
  - **If the graphics driver crashes,** the game offers another driver on the next start; **crash reports** now also
    cover times Android closed the game itself, and include more detail.
  - **Older Qualcomm (Adreno) drivers:** shader pipelines are built one at a time there, which avoids crashes on those
    drivers.
  - **Less memory:** shaders keep less data after compiling, and save states are written and read in small pieces
    instead of all at once (all platforms).
  - **Gyro with the phone's own sensors:** Controls → Gyro… → Source: **Device gyro**.
  - **Phone vibration** follows the game's rumble while you use touch controls (Settings → Controls → **Phone
    vibration**: Off, Touch only, or also when no rumble controller is connected).
  - **Touch layout editor:** hold the on-screen controller button to move and resize the touch controls.
- **Save states: Last session and auto saves** (all platforms). A **Last session** state is kept when you quit (on
  Android also when the app goes to the background); **At start → Continue last session** in the Saves tab picks up
  right where you left off. **Auto save** every 2, 5 or 10 minutes (off by default) into three rotating slots. These are
  save states, separate from the game's own save file (#234).
- **New built-in mods** (Settings → Mods → Built-in, off by default): **Faster ivy climbing**, **Faster ledge hanging**,
  and **Jump anywhere** (L by default, optional double jump). **Cheats** gain infinite rupees, infinite bait and spoils,
  infinite swimming and "Fill the bags".

  **Please help test these:** we've checked the basics on our own phone, but these need real players and other
  devices. If something doesn't work, open an issue with your device and the log (Settings → Graphics → Bug reports →
  **Share log** on Android):
  - auto saves and **Continue last session** after quitting or switching apps;
  - **Device gyro** aiming and **Phone vibration**;
  - the **touch layout editor**;
  - **Jump anywhere**, faster climbing/ledge hanging and the new cheats;
  - phones with **older Adreno** or other GPUs, and whether 120 fps reaches your display.
- **True 60: no more crash at Orca's sword training** (#223). Talking to Orca and choosing "yes" stopped the game in True 60
  mode; event commands now only run on full game steps.

- **GamePad sounds through the main speakers** (#218). Sounds the Wii U plays only on the GamePad's own speaker (switching
  items, saving and other GamePad menu sounds) are now heard during TV play too. Settings → Audio has the switch (on by
  default) and its own volume; sounds already on the TV aren't doubled, and Off-TV Play is unchanged.
- **Linux AppImage: code mods work again** (#230). Turning on a code mod such as the story quests failed with "Guest mod
  build tools are missing". Setups made with an earlier start of the AppImage are repaired automatically, without running
  setup again.

- **Settings: Quit Game** (#231). A button at the bottom right of every Settings tab, with a confirmation (Cancel is
  preselected), so you can quit with just a controller, e.g. on a Steam Deck in Gaming Mode or an Android handheld. On
  Android the game also leaves the recent apps list.
- **Graphics → Advanced, diagnostic options for broken 3D geometry** (e.g. PowerVR GPUs, #207): "Convert vertices on
  the CPU", "Full precision in shaders" and "No vertex reuse", each off by default and applied after a restart. They help
  us find the cause on GPUs we can't test ourselves; the first one is slow and only meant for testing.
- **Mod SDK v3 preview: animated characters and scenes.** Mods can add animated characters (a rigged glTF model
  with idle, walk, talk and extra clips) that look at Link, walk paths or to quest places, block Link and react to
  sword hits; mod code can drive them through a small C API. Scenes gain eased camera paths, follow shots, music,
  and the game's choice box with branches. Two original examples: a tide sprite on Windfall and a wandering creature
  (preview, for mod makers).
- **Mod SDK v3 preview: static mod models.** A quest mod can now place its own static model (a glTF `.glb` from
  Blender) in the world, lit and shadowed like the game's objects, with collision, L-targeting and a Check/Talk
  prompt. The model is converted on your own machine using a material from your own game, so packages never contain
  game files. The Windfall example gained an original carved post (preview, for mod makers).

- **Android handhelds** (thanks @almost-drowned-rat):
  - **Full screen** now hides the system bars on Android 11 and newer too, so they no longer cover the top and bottom
    of the picture (based on GreenNaugahyde's Android fork; #212, #225).
  - The app's **files folder** (saves, settings, mods) appears in the system Files app and file picker; the prepared
    game and shader caches are read-only there and console keys are never shown (#213, #226).
  - The system **Back** button or gesture opens and closes Settings, like F1 on desktop (#215, #227).
- **Meta Quest: "Add the game icon" works** (#249, thanks @rhemfur): on Quest the button now pins a shortcut in the
  Library, and it says so when no icon can be added.

- **Render-thread fast path** (Vulkan): a draw reuses the previous draw's prepared state when only pointers or
  arithmetic values change, about 6–9% less render-thread CPU in tests (most on devices where the render thread limits
  the frame rate, like the Steam Deck), with identical pictures. On by default; `WWHD_VK_FASTPATH=0` turns it off if
  you see wrong textures or blending, and please report it (#178).

- **Android two-screen handhelds: GamePad screen Off frees the lower screen** (#222). With the GamePad screen switched off,
  the lower screen is released to the launcher and other apps (e.g. a video on an AYN Thor); switching it back on takes it
  again with picture and touch.
- **Mods on Windows:** a mod's preparation tool can now load its own helper files there too (the port's Python on
  Windows didn't look next to the tool). This stopped the GC minimap from installing on Windows; gc-minimap 0.2.2
  also fixes it on its own for v0.3.0 (#224).

- **Settings → Shortcuts:** remap the app's shortcuts (Settings, full screen, screenshot, save and load states, the
  graphics toggles), each with a key, a second key and a controller combination such as Select + D-pad Up. New
  actions (GamePad picture-in-picture, performance overlay, mute, volume) start unbound, and **F6** now loads state
  slot 1. The defaults stay as they were (#220).
- **macOS setup:** when macOS points to another developer folder than the installed Command Line Tools (a removed
  Xcode, or one whose license hasn't been accepted), setup now uses the installed tools directly instead of waiting
  forever, and says what to do if they still can't be used (#219).

- **Android, two screens (AYN Thor and similar):** choosing GamePad screen **Off** (or hiding it) while the second
  screen is connected now turns that screen black and ignores its touches while the game plays on the main screen;
  the choice is remembered. Without that choice the second screen shows the GamePad as before (#222).

- **GamePad picture-in-picture placement:** nine positions (corners, edge centres, centre) plus a custom one,
  exact size (10–50%) and opacity (20–100%), and a small screen diagram in Settings → Display where you tap or drag
  the GamePad picture into place; while that section is open the game shows a live, draggable preview. The default
  bottom-right position now sits above the rupee counter instead of covering it (#221).
- **Mod SDK v3 preview (opt-in, for mod makers):** mods can place a small set of the game's own actors (chests,
  signs, a Windfall resident) with talk actions, and play short scenes: camera shots, dialogue, fades and the game's
  letterbox bars, skippable with Plus/Start. Placed chests and signs keep their state in the mod's own part of the
  save. Nothing changes without such a mod. See docs/mod-sdk-v3.md and the sdk-v3-windfall example.

- **Android: "Share log"** in the setup app and in Graphics → Bug reports: it shares the latest game logs through
  Android's share sheet, with your user paths removed (as in crash reports). Android now writes a log by default
  (at most 64 MB per run), so there is one to share after a problem. The log also lists more about the GPU (driver,
  vertex formats, limits), and Graphics → Advanced has **Force RGB vertex fallback** for testing GPUs like PowerVR
  (#207).
- **Intel graphics on Windows:** drivers older than 101.5000 now use the classic render-pass mode automatically,
  which fixes the crash at start on driver 101.3111 (Iris Xe) without setting anything (#204).

## v0.3.0

- **Controls: Xbox and PlayStation button prompts also with "By position"** (issue #209, thanks @jamescastells):
  with the Nintendo button layout on an Xbox or PlayStation controller, the game's button icons now show the button
  that is physically in that place (for example the roll as a red B and the sword as a green A on an Xbox pad).
  Custom face-button mappings show the buttons they are bound to. The settings' help texts now explain the two
  options more clearly. "By label" and "Original" look as before.

- **Vulkan: a fallback for GPUs without 3-part vertex formats** (issue #207, Pixel 10 Pro with a PowerVR GPU): some
  GPUs can't read three-component vertex data directly, which showed as "exploded" shapes and a black screen. The
  game now checks this at start and reads such data in two parts on those GPUs. Every other GPU keeps exactly the
  same shaders and caches as before.

- **Fixed: loading a save state switched the controller back** to the one the state was made with (for example a
  GamePad state loaded while playing with a Pro Controller). Save states now keep your current controller, and the
  game follows it right away, without any menus: after loading a full state, or after switching the controller in
  the Input menu during play, Link moves with the controller you use and the button prompts match.
- **Fixed: after loading a save state, story mod pages fell back to their plain look** (for example the Story
  Notebook's page). Their layouts are now built again right after the load.

- **Fixed: a story mod's treasure chart showed its X outside the map.** The chart view shows a small window of the
  sea square; a mod chart now uses the window that contains its treasure spot, so the X sits on the map at the spot,
  on the TV and the GamePad.

- **Linux: sharp picture with desktop scaling on Wayland** (issue #201, thanks @findel77): the game window now
  uses the screen's real pixel size, so with display scaling (for example 4K at 250%) the picture and the
  settings overlay are no longer rendered small and stretched. On older versions, `SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=1`
  works around it.

- **Mods: development builds can install packages for the next release.** A development build counts as the next
  version for the mod catalogue (for example v0.2.14 plus newer changes counts as 0.2.15), so packages that need
  the coming release, like the Story Notebook 0.6.1, install on it. Releases are unchanged.

- **Extended enemy lock-on** (#192, PR #193, thanks @mhbxyz): Mods → Extended enemy lock-on, off by default. The
  enemy lock-on range can be raised to 1x–3x (saved per profile), and R3 while locked on to an enemy switches to the
  next eligible enemy, wrapping around. The game's own targeting still decides who can be targeted; talking
  distances to characters are unchanged.

- **For porters: more overlay switches** (PR #205, thanks @Pulpparty): a port to another platform can now turn off
  code mods, mod downloads, the Speakers choice and the keyboard hints in the settings menu (`overlay::ext::Features`).
  Nothing changes on Windows, macOS, Linux or Android.

- **Fixed: ropes jittered with frame interpolation** (issue #202, thanks @floysh and @JulianSK1999): the grappling
  hook's rope in Link's hand and rope bridges (for example on Outset Island in the title scene) were drawn at the exact
  game step while everything around them was drawn in between, so they jumped back and forth at 60, 120 or 240 fps.
  They now move smoothly with the rest of the picture. 30 fps and true 60 are unchanged.

- **Cheats: moon jump** (idea from the GreenNaugahyde Android fork): in Gameplay → Cheats, off by default. Hold L
  to rise; the left stick steers relative to the camera. **No fall damage after moon jump** is a separate option.
  Works at 30 fps, with frame interpolation and in true 60; loading a state ends a flight.

- **Vulkan: textures a graphics driver cannot filter smoothly** (some Android GPUs) are now sampled sharply
  instead of breaking Vulkan's rules. Every other device keeps the same filtering as before.

- **Fixed: leftover memory in the save file's empty Quest Logs.** With story mods on, saving could copy leftover
  bytes into unused padding of the empty Quest Log slots. Those bytes are now always zero; the game never reads
  them, and the active Quest Log is unchanged.

- **Mod SDK v2: items and treasure charts for story mods** (for mod makers; nothing changes without such a mod):
  - **Mod items:** mods can declare their own items with names, descriptions, icons in the game's item pictures
    and stacks. Link keeps them in the Delivery Bag on extra pages, can put them in the bag's own places, and can
    put them, or the story notebook, on X, Y or R to use them. While Link has mod items, R in the Delivery Bag
    turns to the extra pages (L/R turn pages) instead of putting an item on R; X and Y still assign items.
  - **Treasure charts:** a mod's treasure chart now works like the game's own: the light ring at its spot, the
    crane, the chest and its item (a game item or a mod item), then the chart counts as finished.
  - **Saves:** mod items and charts are kept in the story mods' own part of the save, and turning the mods off
    shows the game's inventory exactly as before.

- **Story Notebook: a new look for mod quests** (Mod SDK v2): the notebook's list and quest pages are now drawn
  as real game layouts, on the TV and the GamePad, with a mini sea chart on each quest page, the open book in the
  Delivery Bag and the game's own fonts. A quest's page says "Not started yet" with its first place, "Finished"
  when done, and offers "Show on chart" only for a step with a place on the sea chart. For mod makers: mods can
  give their items their own icons in the game's item pictures (built from your own game files on your machine).

- **Android: system game modes** (idea from the GreenNaugahyde Android fork): the game declares Android's
  performance and battery-saving game modes, and the system no longer downscales the picture or overrides the
  frame rate, so the port's own resolution and frame pacing stay in charge.

- **Vulkan: a classic render-pass mode for older graphics drivers** (issues #144 and #51): the game now also runs
  on Vulkan 1.1 / 1.2 drivers without dynamic rendering (for example older AMD drivers), and older Intel
  Windows drivers (before 101.2121), which crashed on dynamic rendering, use the classic mode automatically.
  `WWHD_VK_FORCE_RENDERPASS=1` forces it for testing; `=0` turns it off. Everyone else keeps the current
  renderer path, with the same pictures and performance.

- **Fixed: Windows setup stopped while linking when the folder name had an emoji or other special characters**
  ("'charmap' codec can't encode character"). Setup now writes its linker file lists as UTF-8, so the game can be
  set up in any folder.

- **A new app icon** (issue #199, thanks @thorazine111-coder): a sailing boat on the sea, original artwork, on
  Android (adaptive icon on Android 8+) and in the Linux AppImage. The game's own icon from your copy is still
  available as a home-screen shortcut (Android setup: **Add the game icon to the home screen**).

- **Story system for quest mods** (letters, a quest notebook and sea-chart marks, in the game's own style). The
  port brings the system; all quest content comes from the mod catalogue:
  - **Story system** (Mods > Built-in, on): it needs the **Story Notebook** package from the mod catalogue, which
    setup installs (it needs the internet once). If setup was offline, install it later in Mods: switch the
    Story system on, or press Install on its line. It's required for every quest mod and stays enabled. The game's
    start never goes online; without the package the story system stays inactive and the normal game is
    unchanged.
  - **Letters by Rito mail:** a quest mod announces its quest with a letter from the Rito postbox, once Link has
    the Delivery Bag. The Story Notebook package's letter brings the **story notebook**.
  - **Story notebook:** in the Delivery Bag. Its page lists every mod quest with the next step, where to go and its
    status, with an Archive tab for finished quests. "Show on chart" puts the game's red circle on the tracked
    step, also in the zoomed chart square, and it follows characters who walk around.
  - **Quests described as data:** a mod's `manifest.json` lists its quests, steps, places, characters and rewards.
    Steps can wait for story or item conditions ("Not yet possible: ...").
  - **Characters take part:** a quest can give a resident new lines. When several quests want the same character,
    the game's own choice box asks which one. The King of Red Lions says a one-time line for the tracked quest.
    Residents are named by neutral ids; their names and places are read from your own game files.
  - **Mod charts:** a quest can hand Link its own chart (by letter, in a conversation or as a reward). It appears
    in the MAP menu's chart list after the game's charts, opens in the game's own chart view with an X at its
    place, and gets the check mark when its treasure is found. "Open chart" in the notebook jumps there. Mod
    charts have their own numbers after the game's 61 charts and never touch the game's charts or save data.
  - **Progress is kept in the save file** in a small block the game itself ignores. Removing the mods leaves a normal
    save.
  Details for mod authors in docs/mod-sdk-v2.md; the Story Notebook package and the example quest mods are in the
  mod repository.

## v0.2.14

- **The controller selection after the title screen is skipped** (issue #189, thanks @floysh): the game no longer asks
  whether you play with the Wii U GamePad or a Pro Controller, because the port already knows it from Controls. It picks
  the matching option through the game's own selection, so everything that depends on it stays the same. To choose by
  hand again, turn off **Controls > Skip controller selection**.

- **GamePad screen "Automatic": follows the game's menus** (from a play test): in the automatic GamePad screen mode,
  the GamePad picture now appears in the corner of the TV whenever the game opens something on the GamePad (items,
  maps, the collection, the Delivery Bag, save and options, song and warp lists) and goes away shortly after it closes.
  Before, it guessed from how much the GamePad picture changed and often missed the pause menu. Cmd+G still keeps
  it up, and Off-TV Play shows the GamePad picture full size as before. The other GamePad screen modes are unchanged.

- **PlayStation and Xbox button looks in the action hint near Link** (issue #188, thanks @floysh): the floating hint that
  appears next to Link (for example "Speak" in front of a character) still showed the A button with PlayStation or
  Xbox button labels. It now uses the same shapes and colours as the button cluster in the corner. With the original
  look nothing changes.

- **Experimental stereo 3D, HDR output and a gameplay FOV setting** (PR #168, thanks @pancreations): the Graphics tab
  gains **Stereoscopic 3D** (Vulkan only: Half SBS, Full SBS and top-and-bottom, with depth, convergence and eye swap;
  each eye renders its own view; 30 fps recommended for now), **HDR output** (Windows with Vulkan, when Windows HDR is
  on; falls back to SDR with a note if the display can't do it) and **Gameplay FOV** (75% to 250%; cutscenes, dialogue
  and menus keep their original view). All three are off / 100% by default, and the game looks and runs exactly as
  before until you turn them on. Settings are kept between launches, on macOS too.

- **Ports can bring their own renderer** (PR #187, issue #185, thanks @Pulpparty): a platform port (for example a
  Switch build with deko3d) can now register its own renderer at start-up (`gfx/renderer_ext.h`) without editing the
  renderer or GX2 code. Nothing changes for Metal and Vulkan: the renderer choice, menus, shader caches and
  performance stay as they were.

- **Mouse buttons and the wheel can be bound in Controls** (issue #165, thanks @PNOAGAMER): left, right, middle, side
  buttons 4/5 and wheel up/down are now bindable like keys, so the game can be played fully with mouse and keyboard
  together with the mouse camera (Mods > Built-in). Bound mouse buttons drive the game while the mouse camera has
  captured the pointer in the TV window; the settings menu, GamePad-window touch and text prompts keep the mouse as
  before, and "first person on the mouse wheel" keeps priority over wheel bindings. Nothing is bound by default.

- **Setup: disc images and Cemu's keys.txt** (from a player support case): a `.wux`/`.wud` needs two keys, the disc key
  of your dump and the Wii U common key. Setup now accepts Cemu's `keys.txt` directly and finds both keys in it
  (choose it once for either key), the disc key can also be pasted, and the keys screen explains this, including
  the no-key alternative (Cemu's "Convert to compressed Wii U archive (.wua)"). Clearer errors, e.g. when the
  common key was entered as the disc key. Key values are never shown, logged or saved. (Desktop setup; Android follows.)

- **Android setup: keys.txt and safer key handling:** the same `keys.txt` support as on desktop (choose Cemu's
  `keys.txt` once, setup finds both keys). Key files are now only read when needed and no longer copied into the app;
  if a key file was moved or its access was lost, setup asks you to choose it again instead of failing. Setups
  started with an older version keep working.

- **Less memory per shader translation** (PR #184, thanks @Pulpparty): the shader translator reserves 1 MB of text
  per shader instead of 12 MB and grows only if needed (the largest game shader is far smaller), which helps devices
  with little memory. One of its text functions also no longer cuts long text short.

- **Building from a folder with spaces in its path** (PR #183, thanks @Pulpparty): the shader translator and two tests no
  longer fail to compile when the checkout path contains a space (for example a Windows user name like `C:/Users/Jane Doe`).

- **macOS: Nintendo controllers have the right buttons** (issue #181, thanks @Nickinfinity): with a Switch Pro Controller,
  Joy-Cons or an SNES-style pad, **By position (Nintendo)** had A/B and X/Y swapped, because macOS reports these pads by
  their printed letters. They now drive the right buttons and show Nintendo icons; a single sideways Joy-Con is handled
  too. If you swapped A/B and X/Y by hand as a workaround, choose **Input > Face buttons > By position (Nintendo)** or
  **Automatic** once after updating; your saved bindings are otherwise kept.

- **Steam Deck Gaming Mode: the settings menu stays open** (issue #112, thanks @chaberl-art): with the TV and GamePad
  screens in two windows, the menu could close again right after opening. F1 now toggles once per press (a release
  is needed before it toggles again), keys and the save-state hotkeys (Shift+F1..F5 save, F2..F5 load) work from
  either game window, and switching focus between them clears held keys without closing the menu. The log now says
  why the menu opened or closed (`[overlay] closed (F1 key, window TV, ...)`). In Gaming Mode the menu, the save-state
  messages and touch now follow the window that has focus, so they also show when the GamePad window is the one on
  screen (before, the menu could open there invisibly and hold Link in place).

- **Settings overlay: extension points for other platforms** (PR #175, thanks @Pulpparty): ports such as the
  community Switch port can add their own settings tabs, hide built-in ones, plug in a system keyboard, controller
  shortcuts and on-screen layers, without changing the overlay's code. Nothing changes on our platforms.

- **The aiming reticle no longer doubles at 60+ fps** (issue #163, thanks @Julancho): with the boomerang, grappling
  hook and hookshot, the red aiming dot (and the boomerang's target markers) stayed at the game's 30 Hz position
  while the camera moved smoothly between frames, so it jumped back and forth during camera turns. It now moves
  with the camera; 30 fps is unchanged. `WWHD_RETICLE_FIX=0` turns the fix off.

- **No crash when memory for a shader's source runs out** (PR #171, thanks @Pulpparty): the shader translator's text
  buffer now handles failed allocations (the shader just fails to compile and is retried) instead of writing through
  a null pointer. Mostly matters on devices with little memory.

- **Android: setup works again on the development build.** Since the decomp version arrived in setup, the app's
  setup stopped right away ("No module named 'decomp_setup'"); the missing file is now packed with it. Also clearer
  game-icon hints: "already on the home screen" for the plain icon too, and wording that fits every launcher
  (PR #170, thanks @rhemfur).

- **Android setup polish** (from the tester report on PR #98, thanks @rhemfur): the "Rebuild shader cache" hint
  names the right button on each platform (on Android: *Start / resume / retry setup*); tooltips no longer stay on
  touch screens; setup's own step reads "Reading shaders from your game files" so it doesn't look skippable, and its
  notification brings setup back to the front; after an app update, setup shows "Updating the game for the new version".

- **Fixed: the boat barely turned with "Sailing speed" on** (issue #169). The game turns the boat more slowly the
  faster it sails, so the boosted speed hit its minimum turn rate. The rudder now responds like at normal speed for
  both sails, while the boat keeps its boosted speed; automatic wind and the jump height are unchanged.

- **Game code built with `-fwrapv`** (PR #172, thanks @Pulpparty): PowerPC integer arithmetic wraps around, and the
  compiler now guarantees the same for the recompiled game code, the decomp version and the verify tools, instead of
  relying on the code never overflowing. No visible change.

- **Fixed: "Invert camera up/down" also inverted the Wind Waker baton** (issue #167). The setting now applies
  only to the camera, including first-person views and item aiming (bow, hookshot, telescope, Picto Box) and the
  mouse camera (which now follows it too); the baton and other right-stick controls keep their normal direction.

- **Fixed: stutter at 240 fps and a slow start with "Keep game speed"** (issue #164). Since v0.2.13 the game's
  30 logic steps drifted against the display (59.94 Hz), so every few seconds the in-between frames bunched up and
  the picture hitched; the steps now follow the display's refresh. A hitch right after starting could also keep
  all in-between frames off (30 fps) until the frame rate was changed; that measurement is now retried. Slower PCs
  keep v0.2.13's smoother pacing (#125).

- **Mods tab: Built-in and Community.** The Mods list is split into *Built-in* (the options that come
  with the game, such as the camera and speed options) and *Community* (mods from the mod catalogue,
  installed or ready to download, plus imported packages and graphics packs); *More* is unchanged.
  Mods now use the game ID `wwhd` for both regions; older manifests with `wwhd-usa` keep working.
- **Fixed: Call of the Sky could not be switched on from the catalogue.** After confirming the
  experimental warning, the install stopped with "confirm the warning first", because the save backup
  was skipped. The backup now always runs once before the mod is switched on, and a failed backup shows
  its reason.
- **Fixed: a red "conflicting ID" box in Mods › More** (Code-mod support). Release builds also no longer
  show this debug highlight.

- **Fixed: controllers stopped responding in the game after the settings overlay or the name screen**
  (issue #153). If a trigger or stick did not fully return to rest, the game ignored all input after
  closing the overlay or entering a name until the controller was reconnected. Now only the button that
  closed it waits for its release; everything else reaches the game at once.

- **Linux AppImage: portable use now uses the AppImage's standard portable mode** (issue #55). Start
  the AppImage once with `--appimage-portable-home`, or create a folder named like it plus `.home` next
  to it (e.g. `WindWakerHD-…-linux-x86_64.AppImage.home`); the game, its code, saves, settings and caches
  then stay in that folder. **If you used the `….AppImage.data` folder from v0.2.13**, it is no longer
  used; to keep your saves and settings, move its contents before starting the new version:
  `….AppImage.data/share` → `….AppImage.home/.local/share`, `….AppImage.data/config` →
  `….AppImage.home/.config` and `….AppImage.data/cache` → `….AppImage.home/.cache`, then start the
  AppImage once with `--setup`.

- **Share your shader coverage:** Settings › Graphics › **Export shader template** (desktop) or
  `tools/shaderprep.py export` saves a code-free `my-template.bin` (shader hashes and GPU settings only, no
  game code) from your own shader caches, so it can be contributed to the template that setup uses to
  prepare shaders. `shaderprep.py template` no longer fails with "invalid recipe bounds" on long-played or
  Vulkan caches and skips damaged records instead of stopping.

- **European GameCube saves can be converted to HD** (`tools/savegame/gc2hd.py`): PAL saves (`GZLP01`)
  are accepted, names with accents (and Œ/œ) come through, and the save's language is kept. The
  converted `cking.sav` works with both the USA and the European HD game.
- **Android handhelds and controllers** (issue #152, thanks @OTPR26):
  - **Settings with a controller:** holding Select/− now opens the settings after half a second as
    intended (it could take about 3 seconds on some devices), and a one-time hint says so.
  - **Touch buttons hide with a controller:** the view and 🎮 buttons hide while a controller is
    connected (built-in or external) and come back for a few seconds with a tap in their corner.
    Settings › Display › *Touch buttons*: Automatic / Always show / Hide.
  - **AYN Thor / Odin built-in controls:** A, B, X and Y now sit in their Nintendo positions, all four
    can be bound in Controls, and empty bindings in `controls.json` are repaired.
  - **Larger settings on phones and handhelds:** the settings fill most of the screen with bigger
    buttons, sized for the screen; Settings › Display › *UI size* (Automatic / Small / Medium / Large).
    The desktop look is unchanged.
  - Texts say "Android device" instead of "phone", and the log names how Android reports a controller.

- **Fixed: Windows setup failed in deep folders** (issue #144), for example in Downloads after Windows'
  "Extract All" puts the folder inside a folder of the same name. The compiler now unpacks with long
  paths, and the game and setup use much shorter names for shader caches, temporary files, code-mod
  builds and save backups (existing caches are reused or rebuilt automatically). Only a folder deeper
  than 175 characters makes setup stop right away, before downloading anything, and ask you to move it
  to a shorter place such as `C:\Games\WindWakerHD`.
- **Development builds (macOS): setup can also build the decomp version** (experimental, off by
  default). A checkbox in setup (or `--decomp`) builds, next to the normal game, a version in which the
  game functions of the public decompilation run as compiled source; it is built from your own game
  on your Mac, and the normal game is always built first and stays the default. Choose which one starts
  in setup, or start Wind Waker HD with `--decomp`. Setup downloads the decompilation's source (about
  8 MB, only when the option is on) from its GitHub repository and checks it before use; the release
  itself does not contain it. The decomp build now uses the readable decompilation; its model data is
  generated from your game at build time. Regular releases are unchanged.

- **Fixed: unreadable shoulder labels on the HUD** (issue #143). With *L1 R1 L2 R2* or *LB RB LT RT* as
  shoulder names, the labels on the HUD's shoulder buttons were white on the white plates; they are now dark
  like the game's own letters again (and dim the same way). Dialog labels are unchanged.
- **Mods tab redesign.** Every mod has an on/off switch in one list, including mods you haven't
  downloaded yet: switching one on downloads it, sets it up and turns it on. When something is needed,
  one review asks it all at once (your GameCube game, choices, code-mod support, the experimental
  warning), then one progress view follows and keeps running while you play. Mod pages explain in one
  line why something can't change right now instead of showing greyed buttons; updating keeps a mod on
  or off as it was; Remove also deletes a mod's prepared files and says how much space that frees. The
  mod list loads by itself (cached, checked in the background; only the public list is fetched). Rarely
  used things (profiles, install from a file, GameCube game, code-mod support, save backups, mod list
  source, cheats) are under Mods › More.
- **Experimental: build the game from the decompilation** (macOS, for developers). The CMake option
  `WWHD_DECOMP=ON` compiles the game code from the public, verified decompilation
  ([ZeldaWWHDDecomp/wwhd](https://github.com/ZeldaWWHDDecomp/wwhd), a submodule in `decomp/`) instead of
  recompiling it; the libraries stay recompiled from your game. It plays identically to the normal build
  but still uses more CPU, so releases stay recompiled. Off by default: normal builds are unchanged. See
  docs/decomp-build.md.
- **Fixed: aspect ratios other than 16:9** (PR #146, thanks @fluxehub). At 16:10 (and 4:3) the
  extra height now shows more of the view above and below instead of cropping a 16:9 picture, and
  the HUD sits at the real screen edges. At 21:9 and 32:9 the button cluster and the Wind Waker's
  "Back" prompt keep the same distance from the edge as at 16:9, and the Wind's Requiem screen
  fills the whole screen instead of showing dark side bars. Layouts drawn to both the TV and the
  GamePad no longer flicker between the two aspect ratios, and Vulkan no longer leaves the last
  pixel row black at 16:10 with 1.5x. 16:9 is unchanged.
- **Android: a menu on the game widget and an "Add the game icon" button** (PR #150, thanks
  @rhemfur). Long-press the home-screen widget, then Settings (Samsung) to export or import the save
  or open the game setup. The setup screen has **Add the game icon to the home screen** under Play
  for players who declined or removed it, and the automatic offer now waits until the setup screen
  is in front, so Android no longer refuses it on some phones. Spanish texts for these and the save
  export/import.

- **New gameplay mods: faster ladders, faster sidling, sailing speed and automatic wind** (issues #95,
  #96; all off by default, Mods tab and the macOS Gameplay menu). Ladders and sidling play faster with
  the animation in step (1–3×); sailing speed has separate settings for the normal sail and the Swift
  Sail; *Automatic wind* makes the normal sail behave like the Swift Sail (the wind follows the boat).
  With the mods off the game is unchanged.
- **Fixed: ZL/ZR (LT/RT, L2/R2) prompts in dialogs showed as a white box** with the face buttons set
  to *by label* (issue #141). The shoulder labels in dialogs are now drawn as pictures like the
  game's own icons, in every language.
- **Button prompt options** (issue #143, Controls tab of the settings overlay and the macOS Controls
  window): *Button prompts* Automatic / Original / Xbox / PlayStation (Automatic shows PlayStation
  shapes on a PlayStation pad), *Shoulder names* Automatic / L R ZL ZR / L1 R1 L2 R2 / LB RB LT RT,
  and *Coloured face buttons* (on by default; off keeps the game's white buttons). The PlayStation
  shapes are drawn by the port, no images are included. Unassigned (dimmed) HUD buttons now keep
  their shape visible, and the prompt strokes are a little bolder.
## v0.2.13

- **Linux AppImage: a portable mode** (issue #55, idea by @missionfloyd). Create a folder named like the
  AppImage plus `.data` next to it (e.g. `WindWakerHD-…-linux-x86_64.AppImage.data`), and the AppImage keeps
  the game, its code, saves, settings and caches there instead of in `~/.local/share`, `~/.config` and
  `~/.cache`. Without that folder nothing changes.
- **Profiling on Windows on ARM64: a sampling profiler for the frame threads** (PR #147, thanks
  @rhemfur). Off unless `WWHD_SAMPLE_THREADS=<file prefix>` is set; `tools/bench/thread_profile.py`
  turns the samples into a report by module and function, including time inside the Vulkan driver,
  without administrator rights. See docs/performance.md.
- **Android: a friendlier setup screen, and the app icon starts the game** (PRs #128 and #129, thanks
  @rhemfur). Setup now guides you step by step in English, Portuguese or Spanish ("Choose your
  game", "Preparing the game for your phone… 20 of 80 · about 3 min left", "Your game is ready").
  Once a game is set up, the app icon starts it directly ("Game setup" stays available by
  long-pressing the icon), and the phone offers a home-screen game icon with the game's own picture,
  made from your game files.
- **Fixed: crash with Quick doors when leaving a room with spores** (issue #145), for example at
  the first door in the Forbidden Woods. Quick doors ran the spores' fade-out faster than the game
  draws, so their effect was removed while still queued for drawing. Doors now wait for the
  weather effect to finish fading (rain, stars, spores, fog and waves) and stay fast otherwise.

- **Windows, Intel UHD graphics: a workaround for a crash in Intel's Vulkan driver** a few seconds
  after start (issue #144). On Intel GPUs every render-target view now states its purpose explicitly;
  `WWHD_VK_ATTACHMENT_VIEW_USAGE=0` turns it off, and `WWHD_VK_TRACE_PASSES=1` logs each render
  pass once for crash reports.

- **Fixed: shadows switching between sharp and blurry at high internal resolutions** (issue #135).
  Above 1x, the sun-shadow pass rebuilt surface normals from rays one console pixel apart but depths
  one screen pixel apart, so depending on the camera angle shadows smeared and Link could get a dark
  outline. The pass now uses matching spacing, so shadows at 2x, 3x or 4K look like at 1x, only sharper.
- **Fixed: Android GPU crashes ("device lost") on some Adreno phones** (issue #104). The precise
  GPU barriers that v0.2.12 turned on for Android caused occasional crashes with Mesa Turnip on an
  Adreno 650 and gave no measurable speed-up, so they are off by default again on every platform
  (`WWHD_VK_NARROW_BARRIERS=1` still turns them on). Thanks to @rhemfur for the measurements.
- **Fixed: setup stopped with "the recompiler wrote no code"** (issue #136) when the install folder's
  path contains square brackets, for example `...\LoZ - The Wind Waker [WiiU]\data`. Setup and the
  recompiler treated the brackets as a search pattern and then found none of their own files.

- **Android setup: "Continue anyway" when it waits for the phone to cool down** (issue #142). The
  pause now shows the battery temperature and Android's thermal status, waits only at 45 °C battery
  temperature (42 °C if Android also reports the phone as warm) or when Android reports it as hot,
  and a **Continue anyway** button (also on the low-battery pause) lets you go on for this run. Only
  Android's critical heat level still stops setup.
- **Mods: experimental mods and save backups.** Mods marked *Experimental* (untested, may break the
  game or a save made while they are active; Call of the Sky is one) are hidden unless you turn on
  **Show experimental mods** in the Mods tab. Turning one on asks first and backs up your saves before
  it is enabled. **Mods → Save backups** lists the backups (the newest 10 automatic ones are kept;
  *Back up now* backups are never removed), can restore one at the next start, before the game loads
  any save (your current saves are backed up first, so a restore can be undone), or delete one.

- **Setup: "Preparing shaders" is much faster and shows real progress.** The release now includes the
  native decoder for the game's compressed archives (before, setup unpacked them in slow Python) and
  scans them on several cores: about 10 seconds instead of about 4 minutes on an Apple Silicon Mac,
  with an identical result. The bar now fills as it works ("400 of 818 game archives", then the
  shaders and pipelines compiled), and Vulkan compiles pipelines on several threads. On Android the
  app now ships the same native decoder, so preparation on the phone is much faster as well.

  shaders and pipelines compiled), and Vulkan compiles pipelines on several threads.

  On a Mac, setup now prepares both Metal and Vulkan, so either renderer starts without first-time
  shader stutter.
- **Controls: in-game button prompts follow your controller** (PR #110, thanks @mhbxyz). With Face
  buttons set to *by label* (or *Automatic* on an Xbox-style pad), dialog icons and HUD buttons use
  green A, red B, blue X and yellow Y, the HUD button cluster uses the Xbox positions, and shoulder
  prompts read R1/R2 and L1/L2 in the game's own lettering. *By position* keeps the original look.

- **Controls: a "Stick range" setting per stick** (issue #40). For a worn stick that can't reach full
  deflection: raise its range (100–150 %, default 100 %) in Settings → Controls or the macOS Controls
  window until the input reaches full tilt, for example the Wind Waker baton's directions. It's
  applied after the dead zone and keeps the stick's direction.

- **Mods: a "Restart required" popup.** Changes that only take effect after a restart (turning
  packages, graphics packs or code mods on or off, their settings, profiles, a finished one-click
  setup, a code-mod rebuild) now show a popup with **Restart now** and **Later**, and the Mods tab keeps
  a "Restart to apply" line until you restart.

- **Fixed: one-click mod setup stopped with "Package changed; refresh it and confirm its code again"**
  after a preparation step, e.g. for the GameCube sea minimap. The mod's Python tool left cache files
  in the package, which made the package look changed. Setup tools now run without writing them. If you
  already hit this, refresh the mod in the catalogue (or delete its `tools/__pycache__` folder) and
  press Try again.

- **Vulkan: choose your graphics card** in Settings → Graphics (issue #135), e.g. on laptops with an
  Intel and an NVIDIA GPU. The choice is remembered and applies after a restart; if the chosen card is
  no longer available, the game picks a usable one and says so. `WWHD_VK_DEVICE` (an index or part of
  the name) overrides it for one start.

- **Fixed: the 60, 120 and 240 fps settings dropped to about 30–50 fps on PCs that can't quite draw
  60 frames a second** (issue #125). A frame that misses its display refresh is now shown as soon as
  it's ready instead of waiting a whole extra refresh, so you get close to what Uncapped shows (e.g.
  56 instead of 30 fps). Frames that are on time are paced exactly as before.

- **Fixed: the Picto Box picture stayed blurry** (issue #134). The left stick zooms the Picto Box, and
  the game blurs the picture while zooming, so even a slightly drifting stick kept it blurry. Controller
  sticks now have a 15 % dead zone by default (Settings → Controls; a saved 0 from older versions
  becomes 15 %, an explicitly chosen 0 stays). On Metal, the photo's subject outline could also miss
  pixels the first time; that's fixed too.

- **Less stutter on first play: setup now prepares the shaders.** After building the game, setup runs
  **Preparing shaders**: from your own game files and a small, code-free list of the game's GPU states
  that comes with the release, it compiles the shaders and pipelines before you play (about 15–20 s on
  a recent Mac). In our tests the cold first-play hitches over 50 ms went from 5–10 to 0. You can skip
  it in setup, and Settings → Graphics → **Rebuild shader cache** prepares a fresh one. Areas that
  aren't covered can still stutter once. On Vulkan, shaders and pipelines are also compiled in the
  background while you play, and the pipelines you used are rebuilt at the title screen on the next
  start. Your existing caches are kept when you update.

- **macOS setup: works with mismatched Command Line Tools** (e.g. after a macOS beta update installed a
  newer SDK than the tools' linker understands: "unknown architecture arm64e.x1", "tapi error: malformed
  file"). Setup now links with an older installed SDK automatically, or explains how to update the
  Command Line Tools.

- **Audio: a master volume slider** (PR #137, thanks @mhbxyz, issue #124). Settings → Audio has a
  Master volume slider with Mute and Default buttons. It applies immediately and is remembered for the
  next start.

- **Fixed: Link flickered during some conversations at 60, 120 and 240 fps** (issue #126). When the
  camera looks over Link's shoulder, the game hides him for that shot, but the in-between frames drew
  him again. He now stays hidden on every frame, also in true 60. 30 fps is unchanged.

- **Faster game code: about a quarter less CPU time in the game's own code** (PR #83, thanks
  @depende3000). The recompiler now keeps the game's registers in local variables, stores only the
  condition bits that are read later, and uses cheaper float compares. Measured per game step: −28 % on
  an Apple Silicon Mac, −14.5 % on a Galaxy S25 Ultra. Setup takes about 20 seconds longer to
  generate the game code. With code mods switched on, the game code stays as before for now.

- **Fixed: Cemu graphics packs that write their title IDs without leading zeros were refused** (issue
  #123), e.g. the "Playstation UI" pack (`titleIds = 5000010143600`). The IDs are now compared as
  numbers, the way Cemu reads them.

- **Run/swim speed: a reworked boost** (PR #133, thanks @mhbxyz). Separate multipliers for running
  (1.5x by default) and swimming (1.25x), hold or toggle, and a stamina bar: a boost lasts 5 s by
  default and refills over a 3 s cooldown (set stamina to 0 for the old unlimited boost). A ring under
  the climb wheel shows it. The boost ramps in, and Link's legs keep up with the ground instead of
  skating (true 60 included). Options in Mods > Run/swim speed: use the dash clip instead of walking,
  or a sprint pose with a forward lean and wider arm swing. Boosted runs kick up dust, and a boosted
  surface swim becomes a crawl with splashes and foam, all with the game's own effects. Saved settings
  carry over.

- **Fixed: setup's last screen briefly asked about the shortcut again after Play** (PR #130, thanks
  @rhemfur). Once Play or Quit is pressed, the screen shows "Starting the game..." instead of the
  options; what you had chosen is still done.

- **Windows on ARM: a native `windows-arm64` release** (PR #131, thanks @rhemfur), for Snapdragon X
  laptops and other ARM PCs. 60 fps keeps the game at full speed there by default ("Keep game speed",
  as on Android). The x86-64 release still runs on these PCs too, emulated.

## v0.2.12

- **Android: the app is now part of every release and development build.** Download
  `WindWakerHD-<version>-android-arm64.apk` (x86_64 for emulators and Chromebooks), install it, choose
  your game, and setup builds the game on the phone. The APK contains no game code. It is signed with the
  project's key (certificate SHA-256 `7F:F6:D3:5E:…:B2:13`, full value in the release notes), so later
  versions install as updates.

- **Mods: one-click setup.** Tick a mod (or press **Set up**), confirm once, and its setup runs by
  itself: for example the GameCube sea minimap prepares its island maps and builds itself, then turns
  on. If the game code first needs code-mod support, the game rebuilds and restarts and the setup
  continues afterwards. If a step fails: **Show details** and **Try again**. Changed packages ask for
  confirmation again.

- **Menu and on-screen keyboard: confirm and cancel like in the game** (PR #118, thanks @rhemfur). With
  the default face-button preset (by position) the right button confirms and the bottom one goes back,
  as in the game; the on-screen keyboard types with the game's A and deletes with B. "By label" and
  "Automatic" are followed too.
- **Android player guide** in English, Portuguese and Spanish (PR #122, thanks @rhemfur):
  [docs/android.md](docs/android.md).

- **Diagnostics for menu input problems** (issue #111): `WWHD_OVERLAY_TRACE=1` logs what the settings
  menu receives from the controller and every scroll change; `WWHD_OVERLAY_MOUSE_HANDOFF=0` turns the
  mouse takeover off for such a test. Steps in [docs/overlay-controls.md](docs/overlay-controls.md).

- **Mods tab: installed catalogue mods show where their setup stands.** Each step reads "Done" or
  "To do" (for example the GameCube game step is done once you set it), with a **Go to setup** button
  that jumps to the mod's setup; "Up to date" replaces the greyed-out Update button.

- **Fixed: the game didn't start with a content mod (for example a translation) in the development
  builds** (issue #109). The mod manager switched the replacement files on twice at startup and stopped
  with "Content overrides already activated". Content mods and code mods now start together as they should.

- **Bug reports: the log now lists every connected controller** (name, vendor and product ID, type),
  on connect and disconnect. The game combines all controllers Windows/Linux report, so this shows
  when a second device (e.g. Steam Input's virtual controller) is also sending input.

- **Android: set up the game directly on the phone, no PC needed** (PR #98, tested by @rhemfur).
  Choose your game (an extracted folder, a WUA or a WUD/WUX), and the phone translates and compiles the
  game code itself (several minutes; up to 4 compiler workers depending on the phone), with a progress
  display. Setup pauses when the phone gets too warm or the battery is low, and resumes where it
  stopped. Also new: the GamePad picture on a second screen (foldables, external displays).

- **Mods: one setting for the GameCube version of the game.** Settings → Mods → **GameCube game for
  mods**: choose your GameCube Wind Waker disc image or folder once (it shows the recognised region),
  and every mod that needs it uses it. A mod whose copy is missing can't be enabled and offers a
  button to that setting. Changing the copy marks the affected mods for setup again (prepared files
  are kept).

- **Android: on-screen controls** (PR #88, thanks @rhemfur). Phones without a controller can now
  play: the 🎮 button under the view button (top left) shows or hides two sticks, the D-pad,
  A B X Y, L R, ZL ZR and + − (remembered). They act like a controller, so the button mapping and a
  physical controller keep working; with a controller connected they hide until you touch the screen.

- **Controls: an Automatic face-button preset** (PR #102, thanks @mhbxyz). It reads the labels
  printed on the pad that was plugged in first and follows them, so an Xbox or PlayStation pad plays
  by label and a Nintendo pad by position, without touching the setting.

- **Mods tab: a "Reset to default" button for the catalogue address.** It puts back the official
  mod catalogue if the address was changed. Download errors now also show the server's status code
  (for example "HTTP 404"), so a wrong address is easier to tell apart from a connection problem.

- **Setup can now build with code-mod support right away.** A new "Build with code-mod support"
  option (off by default) saves the second rebuild when you want code mods. Updates and repairs keep
  your choice, and Settings → Mods shows it immediately. Details:
  [docs/setup-code-mods.md](docs/setup-code-mods.md).

- **Fixed: the settings menu scrolled back up after the left stick had been used** (issue #111).
  A left stick that rests slightly off-centre kept scrolling the menu, even while you scrolled with
  the mouse. Now the mouse takes over as soon as you move, click, scroll or drag the scroll bar; the
  controller takes over again with its next new input. Controls:
  [docs/overlay-controls.md](docs/overlay-controls.md).

- **Fixed: in development builds every catalogue mod showed "Unavailable for this port version"**.
  Development builds now carry the last release's version plus the commit (for example
  `v0.2.11-devel.1a2b3c4d`), so the catalogue can check compatibility.

- **macOS: the game has its icon again.** Setup now gives the installed app the game's own icon,
  made from your game files (the release can't ship it), and the game shows it in the Dock while it
  runs. Existing installations get it with the next update or repair.
- **macOS: Vulkan is now included in the release.** Pick it in Graphics > Renderer; nothing to
  install. The Vulkan loader and MoltenVK come with the game and are always the ones it uses (never a
  Homebrew copy). Metal stays the default, and if Vulkan can't start, the game falls back to Metal
  and says why. This also makes Cemu graphics packs with GLSL shaders usable on the Mac.


- **5.1 surround sound** (issue #115). Settings → Audio → Speakers: **Surround 5.1** (restart after
  changing it) sends the game's six separate surround channels, as the Wii U does with its Surround
  TV setting. **Test speakers** plays a tone on each speaker in turn and names it, so the wiring is
  easy to check. Stereo stays the default; if the output can't do 5.1, the game stays in stereo and
  says so. Details: [docs/surround-audio.md](docs/surround-audio.md).
- **Fixed: text fields in the settings overlay didn't accept typing or pasting** (for example the
  catalogue address and the mod search; only deleting worked). Typed text, Ctrl+V / Cmd+V and copy
  now work on all platforms; on Android the on-screen keyboard opens for these fields.
- **Cemu graphics packs that conflict can no longer both be switched on** (issue #68). The Mods tab
  shows "Conflicts with …" before you enable a pack; enabling it asks whether to switch (the other
  pack is turned off). Each pack shows what is active now and what changes after a restart, with a
  **Restart now** button. Profiles that had two conflicting packs on are repaired once, with a note.
- **Fixed: with Fast scene changes on, Grandma kept her back to Link when handing over the shield**
  (issue #116, found and fixed by GreenNaugahyde). The mod no longer creates the new scene's
  characters ahead of time; fades and scene changes stay almost as fast.
- **Fixed: crash when entering the Puppet Ganon room** (issue #90, Vulkan). The room uses a colour
  texture for a depth comparison, which the Vulkan renderer didn't support, so it stopped with an error.
  It now handles it. Such internal errors are also no longer lost: they are written to the log and
  the crash log with their message before the game stops, also on Windows. After updating, setup
  compiles the game code once more.
- **The mouse pointer now hides when you don't use the mouse** (issue #109). After 2 seconds without
  mouse movement it disappears from the game window, in full screen and in a window, on Windows,
  Linux and macOS; moving the mouse shows it again. It stays visible while the settings overlay is open.
- **Fixed: the aspect ratio wasn't remembered** (issue #108). The choice in Settings → Graphics →
  Aspect ratio (or the macOS menu) now stays after a restart, like the other graphics options.
  `WWHD_ASPECT` still overrides it.
- **Mod SDK v2: audio streams.** Code mods can now play their own sound: up to four 48 kHz streams
  per mod, mixed into the game's audio and following its volume and mute (and fast forward). The
  dragon example mod uses it for its melody. Mods without audio don't change anything.

- **Fixed: the settings overlay scrolled by itself, and B closed it while assigning a button** (issue
  #111). A drifting controller stick no longer scrolls the menu: the right stick no longer scrolls
  it at all (the D-pad, left stick and mouse wheel do), and the left stick has a dead zone there.
  Assigning B to a control no longer also closes the overlay.
- **Mod SDK v2: more for code mods.** New public declarations (actor profiles, save inventory,
  animation, matrix emitters, flight position and lighting, song handling) and HUD clipping, used by
  the two example mods in the mod repository: a GameCube-style minimap and the Valoo dragon ride.
- **Setup now uses Python 3.14** (bundled on Windows, downloaded on Linux and macOS as before). Mod
  setup steps can now read GameCube disc images in RVZ format, not only ISO.

- **Setup: more reliable compiler download** (issue #113). If the download of the compiler (about
  190 MB on Windows) is interrupted, setup now retries and resumes where it stopped instead of failing.
  If it still can't download it, you can download the file in your browser and put it in the Wind Waker
  HD folder: setup checks it and uses it. On Windows, when the secure connection can't be verified
  ("unable to get local issuer certificate", usually a root certificate Windows hasn't fetched yet),
  setup now downloads with Windows' own curl instead.
- **Fixed: the boat's sail fluttered too fast at 60, 120 and 240 fps** (issue #68). The sail cloth was
  drawn with its exact pose against the in-between camera, which added an extra jump on every
  in-between frame. Its drawing is now interpolated, and so are the other cloth pieces drawn the same
  way: pirate sails and skull flags, fortress flags, buoy flags and their poles, and capes such as
  Phantom Ganon's. 30 fps is unchanged.
- **New Gameplay mod: fast forward cutscenes and dialogue** (off by default; Settings → Gameplay).
  Hold ZR during a cutscene or a conversation and the game runs 2×, 3× or 4× faster (your choice; the
  button can be changed). Nothing is skipped: the game plays every frame, only faster, so the story
  and events end exactly as without it. Questions still wait for your answer, holding the button in
  normal play does nothing, and letting go returns to your frame rate setting. Sound is muted while
  fast-forwarding (it would play sped up); that can be turned off. Idea and clock from
  GreenNaugahyde's Android fork.
- **Performance overlay: GPU, driver and per-thread timing.** Settings → Graphics → Performance
  overlay now also shows the GPU and its driver, the CPU time of the game and render threads and the
  GPU time per frame (each with its average), so you can see at a glance whether the CPU or the GPU
  is the limit. On Android it adds the system's thermal state and the battery temperature next to
  the GPU load and temperatures. **Copy performance report** includes all of it; please paste it into
  performance bug reports. Ideas and the Android battery handling come from GreenNaugahyde's Android
  fork.
- **Fixed: mini-game countdowns ran too fast at 60, 120 and 240 fps** (issue #105). The letter
  sorting on Dragon Roost could not be won at 60 fps or more; its 30-second limit ran out in 15 (at
  120 fps in about 8). The game's shared countdown (also used by the Windfall auction, the boat race and
  the timed challenges) now counts game steps, not displayed frames, and its display stays smooth.
  30 fps is unchanged.
- **The log file is now off by default.** Turn it on in Settings (F1) > Graphics > Bug reports >
  **Write a log file**; from the next start the game writes `captures/wwhd.log` in its data folder
  (the previous run's is kept as `wwhd-previous.log`), with your user paths removed as in crash logs.
  Please turn it on before reproducing a bug and attach the file to the report.
  `WWHD_LOG_FILE=1` turns it on for one run, `WWHD_LOG_FILE=<path>` writes it elsewhere,
  `WWHD_LOG_FILE=0` turns it off.
- **Mod SDK v2, phase 2: HUD drawing for code mods.** PowerPC code mods can now draw on screen
  (text, images, gauges) on both Metal and Vulkan, ship their own original images and content files
  in one package, and read port settings such as the resolution. See `examples/guest-mods/hud-demo`
  and `button-icons`. Code mods stay off unless you turn on **Enable code mods**.
- **Mods panel: Browse catalogue.** Search, install and update mods from a mod catalogue inside the
  game. It only downloads when you press Refresh, checks every package's size and SHA-256, and
  installs packages disabled. Setup steps (choosing your game dump, preparing files locally,
  building a code mod for your game version) run from the panel. The official mod catalogue is not
  public yet; `WWHD_MOD_CATALOGUE` points the panel at another index.

## v0.2.11

- **Linux: one-file AppImage** (issue #55, PR #101, thanks @mhbxyz), next to the zip. Download it,
  make it executable, run it. It keeps the game, its compiled code, saves and settings in your user
  folders (`$XDG_DATA_HOME/wwhd`, usually `~/.local/share/wwhd`); `--data-dir` picks another folder.
  On distributions without libfuse2 (e.g. Ubuntu 24.04+) start it with `--appimage-extract-and-run`.
  The zip stays as it is.

- **Face buttons by label (Xbox layout)** (issue #78, PR #97, thanks @mhbxyz): settings overlay →
  Controls → *Face buttons* (also the macOS Controls window and Input menu). *By position
  (Nintendo)* stays the default; *by label (Xbox)* makes the button named A act as A, so on an Xbox pad
  A accepts and B goes back.

- **Ultrawide and tall screens: menus fixed** (issue #76, building on PR #16 by @arcadematicas): at
  21:9, 32:9, 16:10 and 4:3 the pause menu, inventory grid, cursor, map and the tabs stay centred at 16:9
  and line up again; backgrounds and the sepia filter still fill the picture.

- **Fixed: black letter card in the Rito mail-sorting game** (issues #28, #69, PR #39, thanks
  @Sean13128): the GPU's "0 × anything = 0" multiply is emulated now (as in Cemu). The shader caches
  rebuild once after updating, so expect a brief stutter on the first start.

- **Fixed: Cemu graphics packs**
  - packs that replace pixel shaders (e.g. Contrasty, NoSSAO, RemoveHUD) partly didn't apply on Vulkan
    since v0.2.10 (PR #87, thanks @rhemfur);
  - packs for the **European** version were refused with "Cemu pack does not target WWHD USA"
    (issue #103). A pack is now accepted when its `titleIds` name the version you installed;
    SDCafiine-style folders named after the title ID follow the same rule.

- **Smoother in busy views on Windows and Android:** the Vulkan buffer cache is now on by default
  everywhere. It keeps unchanged vertex, index and uniform data on the GPU instead of copying them
  every frame: on an RX 6700 XT 13–19% less render-thread time and half the uploads (issue #91, thanks
  @darklinkpower), on a Galaxy S25 Ultra about 34 → 47 fps in heavy Outset views (issue #56, thanks
  @rhemfur). If you see broken or flickering geometry, start with `WWHD_VK_BUFFER_CACHE=0` and please
  report it.

- **Less CPU work:**
  - native versions of the game's two hottest audio loops (PR #81, thanks @depende3000): the audio
    thread uses about two thirds less CPU, with bit-identical sound (also on the European version);
  - the scheduler sleeps while nothing is waiting, and GPU context switches copy only the registers
    that changed;
  - the recompiler no longer emits signed overflow for `mulli`/`mullw`/`neg` (PR #82, thanks
    @depende3000), a latent bug a newer compiler could have turned into wrong behaviour.

- **Android:**
  - when the system driver is too old for the renderer, Adreno phones offer **Install GPU driver…**
    right in the error message (PR #92, thanks @rhemfur);
  - on one-screen views the **GamePad screen appears automatically while the game is paused** (map,
    menus, save prompt) and the TV picture comes back when you resume (PR #59, thanks @rhemfur);
  - precise Vulkan synchronization (barriers) is on by default, where tile-based GPUs are expected to
    gain the most (issue #104). On desktop it's opt-in for testing: `WWHD_VK_NARROW_BARRIERS=1`.

- **Save states remember the controller mode** (Pro Controller or GamePad) and restore it on load.

- **"Keep game speed" explained:** with it off, the whole game runs in slow motion whenever the frame
  target isn't reached (e.g. 120/240 fps at 2x). The setting says so now, is marked as recommended, and
  the performance overlay warns when it happens (issue #91).

- **A log file for every run:** `captures/wwhd.log` in the game's data folder (the previous run's is
  kept as `wwhd-previous.log`), with your user paths removed as in crash logs. Please attach it to bug
  reports. `WWHD_LOG_FILE=<path>` writes it elsewhere, `WWHD_LOG_FILE=0` turns it off.

- **Code mods (Mod SDK v2, off by default):** mods written in C for the console's CPU, translated and
  built on your machine when you install them, for the USA and the European game. Turn them on in
  Settings → Mods → *Enable code mods* (this rebuilds the game code once; with it off nothing changes).
  For modders: [docs/mod-sdk-v2.md](docs/mod-sdk-v2.md).

- **Smaller fixes:** `WWHD_SHADOW_FIX` is gone, use `WWHD_SHADOW_SCALE=1` for console-sized shadow maps
  (issue #67: since v0.2.9 both sizes look practically the same); the buffer cache's verify mode no
  longer reads GPU memory (it ran at ~1 fps on some Windows drivers); a crash at exit with SDL 3.4 on
  Linux is fixed.

## v0.2.10

- **Fixed: the cheats in v0.2.9 wrote to the wrong place in the save data** (Give all items, Master
  Sword + Mirror Shield, 20 hearts / double magic / 5000 rupees) and could damage the save. They write
  to the right place again.
- **Fixed: Medli missing on Dragon Roost after using the Master Sword cheat** (issue #85). The cheat
  gave the full-power Master Sword as *owned*, which the game treats as story progress, so Medli (and
  later Makar) stayed away and the story couldn't continue. The cheat now only **equips** the Master
  Sword and Mirror Shield until the next reload. Saves already affected can be repaired with
  `tools/savegame/wwsave.py repair-medli` (it keeps a backup; see the save tools README).
- **Vulkan:** pixel shaders are now linked to their vertex shader when they are translated, so
  drivers that refused some pipelines get correct shaders from the start (PR #54 by @rhemfur, the
  proper fix for #30).

## v0.2.9

- **Play the European version directly** (title 00050000-10143600): setup now also accepts the
  European game on its own, without the USA version, and builds the port from it through an address
  map derived from the two executables (every function and call matched; contributed by **@ElFDA**,
  PR #77, with ideas from GreenNaugahyde's Android fork). German, Italian, British English, French and
  Spanish are its own languages then. Hooks, mods and save states work as on the USA version.
- **Bloom, distance haze and the sun's glare are back:** the game builds its glow from smaller
  copies of the picture, which the port never made; now it does, on Metal and Vulkan, so the picture
  looks like on the Wii U again. The sun's corona and lens flare react to whether the sun is hidden
  (adapted from GreenNaugahyde's Android fork). New **Settings → Graphics → Effects → Bloom
  strength** (0–200%, default 100%). On Macs, colours now go through the display's colour profile, as
  with Vulkan.
- **Android:** phones whose GPU can't read the game's compressed textures (many Mali and PowerVR
  GPUs) now decode them on the GPU instead of showing black or broken textures; on Snapdragon phones
  you can install and select custom Vulkan drivers such as Turnip (**Settings → Graphics**; a driver
  that crashes or hangs in its first seconds falls back to the system driver on the next start). Both
  follow the approach of [GreenNaugahyde's Android fork](https://github.com/GreenNaugahyde/ZeldaWWHDRecompAndroid),
  rebuilt on our renderer. Not yet tested on real Mali/PowerVR/Snapdragon devices: reports welcome.
- **Run and swim faster** (optional, Mods tab, off by default): hold L3 (or toggle) to boost Link's
  running and swimming speed, 1.25x to 4x; works with true 60. The idea comes from GreenNaugahyde's
  Android fork.
- **Average frame rate** in the performance overlay (and GPU load and temperatures on Android where
  readable); **crash logs** now include the settings in use, with your user paths removed, and Android
  offers to share the log after a crash.
- **Vulkan:** the compressed-texture feature is now enabled as the Vulkan specification requires.
- **Screenshot key:** **F10** saves the TV picture as a PNG in a `screenshots` folder next to the save
  states (`~/Library/Application Support/wwhd/screenshots`, `%APPDATA%\WWHD\screenshots`,
  `~/.config/wwhd/screenshots`; `data/user/screenshots` in a release folder), named
  `WindWakerHD_YYYY-MM-DD_HH-MM-SS.png`. It is the frame shown when you press the key (also at 60/120/240
  fps), at the internal resolution and aspect ratio (2x at 21:9: 3414x1440), with the game's own effects
  and FXAA when on, but without the settings overlay or notices; "Screenshot saved" shows briefly. The
  key can be changed (or a controller button added) in Controls ("Photo"); the Saves tab has **Open
  screenshots folder** and an option to also save the GamePad screen (`..._GamePad.png`) while it is
  shown. Saving happens in the background: the game does not stutter. Both renderers, all platforms.

- **Frame interpolation fixes (60/120/240 fps and true 60):** the waving flags on Dragon Roost no
  longer turn into huge stretched polygons on the in-between frames (issues #36, #70); the boat's sail
  and yard and items Link carries (a bomb) no longer jump for single frames (issue #68); the stars in
  the night sky no longer wobble when the camera turns (issue #68). 30 fps is unchanged.
- **Fixed: the pause menu would not close at 120/240 fps** (issues #64, #74; probably also #73, no
  control after an item-get message). The HD screens (the TV pause screen and others) advanced on every
  drawn frame instead of once per game step, so the TV pause screen reopened itself right after
  closing. They now update once per step, which also gives their fades their 30 fps speed back at
  60/120/240 fps.

## v0.2.8

- **Fixed: the game could freeze at startup with 0 fps on some Macs** (issue #62, MacBook Air M1).
  Newer Apple compilers turned the game's spin-wait loops into endless loops that never saw the other
  core release the lock. Every loop in the game code now re-reads memory on each pass; no measurable
  speed cost.
- **Fixed: Android crashed when changing the aspect ratio or internal resolution on some phones**
  (issue #72, Adreno 830). Phones whose driver cannot blit depth buffers now copy them with a small
  draw instead; nothing aborts any more if a device can do neither. Thanks to @Blivii for the analysis
  and the patch.
- **Fixed: grid pattern in contact shadows at higher internal resolutions** (issue #66). The game's
  shadow and ambient-occlusion blur now covers the same area as on the console at every resolution;
  1x is unchanged and there is no measurable speed cost. Shadow maps still scale with the internal
  resolution for sharp shadows; `WWHD_SHADOW_FIX=1` keeps them at the console's 1024x1024 instead,
  for soft edges that never shimmer (issue #67).
- **More languages (experimental):** with your own dump of the European or Japanese game, the port can
  use its text, fonts and menus: German, Italian, British English, European French and Spanish, or
  Japanese. See [docs/language-packs.md](docs/language-packs.md).
- **Fan translations as content mods**, including **Arabic and Hebrew** drawn right to left (issue #60),
  see [docs/mod-manager.md](docs/mod-manager.md) and [docs/rtl-text.md](docs/rtl-text.md).
- **macOS: closing the TV window quits the game** (issue #65), as on Windows and Linux. During a game
  it asks first: **Quit**, **Cancel** or **Save State and Quit**. `WWHD_QUIT_PROMPT=0` turns the
  question off.
- **Faster on Linux and Steam Deck (Vulkan):** the guest buffer cache is now on by default on desktop
  Linux, as on macOS. It keeps unchanged vertex, index and uniform data on the GPU instead of copying it
  every frame, which removed a 20 fps lock in busy views on an RK3588 board (issue #50). If you see broken
  or flickering geometry, start with `WWHD_VK_BUFFER_CACHE=0` and please report it. Windows and Android
  stay opt-in (`WWHD_VK_BUFFER_CACHE=1`).
- **Save states are now small and can go into bug reports.** The **Save state** button (and
  Shift+F1–F5, the Save States menu) now writes a *portable* state, `slotN.wwstate`: a few KB with
  your progress (the same save data the game writes into `cking.sav`) and where Link stands (stage,
  room, position, facing, time of day). It contains no game code and no game data, so you can attach
  it to an issue; **Copy save for bug report** in the Saves tab copies the paths of the state and of
  your `cking.sav`. Loading one puts that progress into the running game and takes Link there; it is
  not an exact snapshot (enemies, a running cutscene and other actors start fresh). The old full
  states (the whole running game, ~300 MB, contain game data: never share them) are still there for
  debugging: Saves › *Full save states*, or `WWHD_FULL_SAVE_STATES=1`. Loading a slot loads either
  kind; an older full state in a slot is kept and the Saves tab says so. A portable state can only be
  saved while you control Link (not during a cutscene or dialogue); one saved on the boat puts Link
  back on the boat. See [docs/portable-save-states.md](docs/portable-save-states.md).
- **Fixed: "Quick doors" could crash the game going through a door** (issue #61, "PROGRAM HALT
  J3DPacket.cpp:157"; reported in Tingle's jail on Windfall). The extra game steps that make doors
  quicker also deleted actors (a pot, a rat, Tingle) faster than the game allows: an actor that
  removed itself while a door opened was freed before its last drawn frame was done with. Deleting
  now keeps its normal pace; doors are as quick as before.
- **Gyro aiming fixes** (issues #45 and #71): a new **Turn left/right by** setting (settings overlay →
  **Controls** → **Gyro…**) with the usual gyro conventions: **Player space** (default: turn the controller
  left or right about the real vertical, however you hold it), **Yaw** (its own vertical axis) or **Roll**
  (tilt it like a steering wheel). Before, rolling the controller turned the view and turning it depended
  on how you held it. The default sensitivity is lower (0.5x, about one to one with your controller; the
  range now goes down to 0.05x), and settings that still have the old default start at the new one.
  Gyro aiming now also works in **Pro Controller** mode. For reports that the gyro stops after a while:
  the port no longer stops when a controller's sensor timestamps stall, switches to the controller you
  move when several are connected, turns a controller's sensors on again when they fall silent, and logs
  `[gyro]` lines that say why motion stopped (including a drifting right stick, which makes the game
  ignore the gyro). "Recenter" is now **Recalibrate** (learns the gyro's offset anew).

## v0.2.7

- **Fixed: taking a picture with the Picto Box crashed the game (Vulkan)** (issue #53). Right after
  the shot the game renders small 3D colour-grading textures slice by slice, which the Vulkan renderer
  did not support; on Metal the preview was black. Both renderers now render into 3D textures, and the
  saved pictures show up in colour in the Picto Box album (they were black on both renderers before).
- **Fixed: black shadows on macOS (Metal)** (issue #47). When macOS had to compile the game's shaders
  from scratch (first start, or after a macOS update cleared its shader cache), the ambient-occlusion
  pass could be skipped at the title screen while its shader was still compiling; the light buffer was
  then created with the wrong layout and stayed wrong for the whole session, turning shadowed areas
  black until a restart. Render targets no longer depend on that timing, and draws whose result the
  game reuses are never skipped. A cold start now spends about 0.7 s more on the title screen once.
- **Windows setup without PowerShell** (issue #58): the setup no longer runs a PowerShell script or
  removes the "downloaded from the internet" mark, and `Wind Waker HD.exe` downloads nothing: the
  official, signed embeddable Python now ships in the release (the Windows zip grows to about 19 MB).
  The programs carry version information and a manifest. Some antivirus engines (BitDefender and
  engines using it) may still flag the unsigned exe; that is a false positive and has been reported.
- **120 and 240 fps** (settings overlay → **Graphics** → **Frame rate**, or the macOS Graphics
  menu): frame interpolation now also draws 3 or 7 blended frames between the game's 30 logic steps
  a second, for 120 Hz and 240 Hz displays. Camera, models, particles, sea and every other blended
  effect move at even steps between two game steps; input, sound and menus behave as at 30 fps.
  The game detects the display's refresh rate (ProMotion Macs: 120 Hz; Windows, Linux and Android:
  the monitor's or phone's current rate, and Android phones are asked for their fast mode) and the
  overlay shows it ("Your display: 120 Hz"). A rate the display cannot show is capped to it:
  240 fps on a 120 Hz display draws 120, and 120 fps on a 60 Hz display draws 60. **Keep game
  speed** is on by default at 120/240 fps: when the computer cannot draw every frame, the game
  still runs at full speed with fewer in-between frames. Measured on
  an M3 Max with its 120 Hz display (Outset Island): 120 fps draws 115 frames a second on screen
  with Vulkan and 108 with Metal, at 29.1–29.7 game steps a second; without presenting, 119.3
  frames and 29.9 steps. 240 fps is limited by the renderer on that machine (about 146 frames a
  second when not capped to the display), so on a 120 Hz screen it draws the same as 120 fps.
- **"Uncapped" debug switch** (settings overlay → **Graphics**; not saved): no frame limit and no
  vsync, to see how many frames a second your computer can draw (window title and performance
  overlay). The game counts frames, so it runs faster than normal while it is on: not for playing.
  Metal and Vulkan; `WWHD_UNCAPPED=1` turns it on at start.
- **Keep game speed recovers faster after a hitch** (all frame rates): one slow frame (a shader
  compile, a scene load) no longer turns the in-between frames off for several seconds.
- **Android:** full-size occlusion depth is off by default (it halved the worst GPU waits on an
  Adreno 830, issue #56); the settings overlay can still turn it on.
- **Smaller fixes:** cheaper reuse checks of upload memory on Macs and integrated GPUs (follow-up to
  the v0.2.5 fix for issue #44), time limits for the Android CI build, and "mouse as
  gyro" no longer loses part of a movement when a frame stalls.

## v0.2.6

- **Far fewer shader translations and pipelines, fewer stutters in new areas, less memory
  (Vulkan):** the renderer now keys a translated shader only on the state that actually changes its
  translation (for example, only the textures a shader samples and the vertex inputs and outputs it
  uses), so the same shader is no longer translated again and again for different render states.
  Starting from an empty shader cache, Outset Island needed 569 translations and 204 pipelines
  instead of about 6,100–6,700 and 3,200–3,500, and Windfall 829 and 236 instead of about 4,300–5,000
  and 2,300–2,700. That takes about 100–115 MB less memory, cuts the frames that take over 50 ms
  by about a third, and lowers render-thread CPU time by 4–12%. It supersedes PR #46 by rhemfur,
  whose idea (keys that translate to the same shader share it and its pipelines) is part of it.
- **Performance reports say which build and system they come from** (issue #44): **Copy performance
  report** now starts with the version and commit, the operating system and version, the graphics card
  with its driver and Vulkan version (or the Metal device), and the rendering switches that are not at
  their defaults (buffer cache, CPU paths turned off, lazy DrawDone / async present turned off, the
  gyro source). The log's first lines name the version and system too, so crash logs carry them.

## v0.2.5

- **Fixed: much lower frame rate on Windows and Linux PCs with a dedicated graphics card (Vulkan)**
  (issue #44). Three renderer shortcuts that v0.2.4 turned on for all platforms compared new vertex
  and uniform data against the previous copy in the GPU's upload memory; reading that memory back is
  very slow on AMD and NVIDIA cards (one report went from 30 fps in v0.2.1 to 12 fps). The renderer
  now keeps those comparison copies in normal memory and never reads GPU upload memory, which also
  speeds up an older index-data path when the buffer cache is off.
- **Gyro aiming** (issue #45; settings overlay → **Controls** → **Gyro…**): aim the bow, hookshot,
  boomerang, telescope, Picto Box and grappling hook in first person by moving your controller, as
  with the Wii U GamePad. Sources: the gyro of a **DualSense, DualShock 4, Switch Pro, Joy-Con or
  Steam Deck** controller, a **Cemuhook (DSU)** server (DS4Windows, BetterJoy, phone apps;
  127.0.0.1:26760 by default), or the **mouse** (for Steam Input's "gyro to mouse"). Sensitivity,
  invert and a recenter button are adjustable. Off by default; the game's own **Options → Gyro**
  switch still applies. See `docs/gyro.md`.

## v0.2.4

- **Smoother 60 fps on slower PCs (Vulkan):** the render thread no longer waits for the GPU after
  every frame on Windows, Linux and macOS (the way Android already worked), so CPU and GPU work in
  parallel. Where the render thread is the limit, this is the difference between slow motion and
  full speed: in our load tests the game went from 35–40 fps with only a third to half of the 60 fps
  in-between frames drawn to a steady ~59 fps with almost all of them, at full game speed. Without
  a frame limit it renders 13–53% more frames per second, depending on the scene. (Issues #7, #44)
- **Less CPU work per frame (Vulkan):** 15 renderer shortcuts that were Android-only are now on
  everywhere (8–14% less render-thread time), and on macOS vertex, index and uniform data the game
  does not change stay on the GPU instead of being copied again for every draw (another 6–17% less
  render-thread time and 43–64% less data uploaded per frame). Windows, Linux and Android players
  can try that cache with `WWHD_VK_BUFFER_CACHE=1`; `docs/vulkan.md` ("Guest buffer cache") says
  what to report.
- **Performance report** (settings overlay → **Graphics** → **Copy performance report**): copies a
  breakdown of the render thread's time per frame to the clipboard, for bug reports about speed.
- **macOS: setup works when the app is opened straight from the downloaded folder** (issue #48).
  Every setup error now says what failed, what to do, and where the log is.
- **Sound in GamePad-only mode** (Off-TV Play, the Minus button): the game's sound now plays through
  your speakers instead of going silent (issue #49).

## v0.2.3

- **Mod manager** (settings overlay → **Mods**): the built-in mods (direct and mouse camera,
  first-person shortcut, wall climbing, quick doors, fast scenes) in one searchable list, plus
  **installable mod packages** from a folder or a `.wwhdmod` ZIP, with profiles, dependencies and
  per-mod options. Everything starts off; nothing from a package loads until you enable it.
  - **Content mods** replace game files without touching your game folder.
  - **Cemu graphics packs** (`rules.txt`) can be imported, with their presets and resolution rules;
    shader packs need the Vulkan renderer. Code patches from Cemu packs are not supported.
  - **Native mods** (packages with their own compiled code) ask for a one-time confirmation before
    they are enabled, because they run with the game's full permissions; only enable mods from
    sources you trust.
  See `docs/mod-manager.md` for the package format and the mod SDK.

## v0.2.2

- **Controller rumble fixed** (issue #35): rumble now follows the game's patterns exactly and always
  stops: on quit, after a crash, when the game hangs, while the settings menu is open and when the
  window is in the background. Before, a controller could keep vibrating until it was switched off.
  New **Rumble** on/off option in the settings overlay (Controls tab).
- **Older graphics drivers** (issue #37): Windows/Linux builds no longer refuse to start with
  "Entry Point Not Found" on drivers without Vulkan 1.3; they use the `VK_KHR_dynamic_rendering`
  extension where the driver offers it, and otherwise show a clear message naming the GPU, its
  driver version and what is missing.
- **Language tab:** only the languages your game contains can be chosen (the USA version has
  English, French and Spanish), and a changed language says that it applies after a restart.
- **Textures update exactly:** textures the game changes in memory are now always re-uploaded (on
  Metal and Vulkan); before, a change could show up a few frames late.
- **Full screen is remembered on Windows and Linux too** (issue #43), as it always was on macOS:
  leave the game in full screen and it starts in full screen next time.
- **Better crash logs:** a crash outside the game code names the library it happened in (for
  example the graphics driver), and the log lists the Vulkan layers that overlays add, so crash
  reports can be answered much faster.

## v0.2.1

- **Cemu archives (`.wua`)** (issue #27): the setup now also takes a Cemu `.wua` file; it is
  already decrypted, so no keys are needed. Every source (disc image, `.wua`, extracted folder) is
  checked for the right game version first (USA, version 0), with a clear message if an update is
  merged in or the region is different.
- **Linux on arm64** (aarch64): a separate `linux-aarch64` download (Raspberry Pi 5, Asahi Linux, ARM
  laptops).
- **On-screen text entry** (issue #29): the name screen now shows a text window over the game, with an
  on-screen keyboard for controllers and the mouse; typing on the keyboard goes straight into it.
- **Boot crash fixed:** the rare crash right after start ("Prepare Thread", agl shader setup) is gone.
  GX2CopySurface now completes before it returns, as the game expects; before, a late render thread
  could write into memory the game had already reused (about every 15th start under load, every start
  on some phones).
- **GamePad / Pro Controller choice is saved** between launches (issue #26).
- **Cheats** now also work on saves with heart pieces (PR #25 by Sean13128).
- **Android** (rhemfur, PRs #30, #31): pipelines the Adreno driver refuses no longer close the game,
  the game threads use at least two fast cores, and arm64 builds treat `char` as signed, as on the
  console.

## v0.2.0

- **Portable releases.** Unzip anywhere and start **Wind Waker HD**: the first start prepares
  the game once from your own dump (releases never contain game code, so it is built on your computer);
  later starts launch the game directly. Everything — the built game, the game files, saves,
  settings, save states, shader caches, logs and the downloaded compiler — stays in the release
  folder; nothing goes to your user folders unless you ask for a shortcut. An extracted game folder is
  used where it is instead of being copied. Saves and settings can be copied over from an earlier
  installation. Hold Shift while starting (or `--setup`) to repair, update or change the game.
- **Settings overlay** (Dear ImGui): an in-game menu for everything in one place — save states and
  Crash Recovery, graphics (renderer, frame rate, resolution, aspect ratio, AO, filtering, FXAA,
  performance overlay), display, gameplay mods and cheats (Graphics also has the Vulkan presentation mode), controls and language. Open it with
  **F1** (Fn+F1 on most Mac keyboards), **Cmd+,** / *Settings…* on macOS, or hold **Select** / press
  **Home** on a controller; it works with mouse, keyboard and controller on every platform and
  renderer. The Controls tab shows the controller drawing with live feedback of pressed buttons.
  Shift+F1 still saves state slot 1; slot 1 now loads from the overlay.
- **GamePad screen modes on Windows/Linux** (overlay → Display): separate window, picture-in-picture,
  automatic overlay, off, or GamePad only, as on macOS; clicks on the GamePad picture reach the game.
- **Full screen is remembered on Windows/Linux too** (issue #43): the TV window starts as it was left,
  in full screen or in a window, as the macOS app always did. `WWHD_FULLSCREEN=0|1` overrides it for
  one start.
- **60 fps "Keep game speed"** (overlay → Graphics → Frame rate, PR #21 by rhemfur): skips in-between
  frames instead of slowing the game down when the machine can't draw 60 frames a second; off by
  default. The performance overlay shows the share of in-between frames drawn.
- **Android: build it yourself** (rhemfur's port): see
  [Android (build it yourself)](README.md#android-build-it-yourself). Also by rhemfur (PRs #19–#22, #24): the game's own icon for windows and shortcuts, name typing in every game window and optional
  Vulkan paths for slow devices.
- **Performance pass** (PR #15 by Sean13128): much less render-thread CPU on Metal (no more stutter
  while the shader cache warms up), a lighter vsync wait on Vulkan, and a fix for the both-renderer
  build crashing with Homebrew boost installed.
- **Cheats** (Gameplay menu / overlay, PR #15): all items, best sword and shield, 20 hearts, double
  magic, 5000 rupees, infinite health/magic/ammo, and story cheats (songs, Triforce shards, dungeon
  items, keys) — use a spare save file for those.
- **Graphics options are remembered** between launches (macOS since PR #15; Linux/Windows in
  `settings.ini`).
- **Controller rumble** (PR #13 by arcadematicas).
- **Linux/Windows**: GamePad touch with the mouse in the GamePad window, F11 / Alt+Enter full
  screen, closing the TV window quits (closing the GamePad window hides it), the name-entry text
  prompt works again (PR #14 by rhemfur), 1 ms timer resolution on Windows for smoother frame pacing
  (PR #12 by rhemfur), and a `--unwindlib=libgcc` build note for clang setups with libunwind.
- **Console language**: `WWHD_LANGUAGE=<code>` (or the overlay's Language tab) picks the game's
  language from those on the disc.
- **Native Windows LLVM builds** (PR #17 by resadent): build with clang and Visual Studio's Windows
  SDK, without MSYS2 (missing dependencies are built from pinned sources); smoother Vulkan frame
  pacing on Windows via SDL's high-resolution sleeps.
- **Vulkan presentation mode** (overlay → Graphics): *Vsync* (FIFO, default), *Low latency*
  (MAILBOX, where the driver offers it) or *Off* (IMMEDIATE); switches live and is remembered.
  `WWHD_VK_PRESENT_MODE` overrides it.
- **Faster Vulkan on Windows/Linux** (PR #18 by resadent): bounded draw batching and a higher
  game/render thread priority are now on by default, as on macOS.
- **GameCube save converter** (`tools/savegame`): bring your GameCube save file into HD — see
  [Optional: bring your GameCube save to HD](README.md#optional-bring-your-gamecube-save-to-hd).

## Before v0.2.0

- **Linux and Windows builds** (Vulkan renderer with an SDL3 host), with automatic CI builds for both.
  Fixes from the first Linux reports: game paths are resolved case-insensitively (the game asks for
  `Audiores`, the disc folder is `AudioRes`; this crashed the game right after startup), build fixes
  for newer compilers, `WWHD_NO_GAMEPAD` only hides the GamePad window (`WWHD_NO_CONTROLLERS` turns
  off controllers), and a hint where to type when the game asks for text.
- **Crash logs and Crash Recovery**: every crash writes `captures/crash-<time>.log`. Crash Recovery
  (Save States menu, off by default) keeps automatic save states plus the recorded input, so a crash
  can be reproduced with `WWHD_REPLAY=<n>`.
- **`wudextract.py`**: the disc key file can be 16 raw bytes or 32 hex digits, with clear errors for
  a missing or non-matching key.
- **True 60 (key 7, experimental)**: every 30 Hz step is now exactly the 30 fps game's step (game
  logic, saves and quests stay as in the original); hookshot crash fixed. For smooth 60 fps,
  interpolation (key 6) is the recommended mode.

- **Vulkan renderer** (by OpenAI Codex), built into the same app next to Metal. Pick one in
  **Graphics › Renderer**; the choice is saved and used from the next start ("Restart Now"
  relaunches right away). Both share the same windows, menus, display modes, controls and mods.
  If Vulkan can't start (no Vulkan loader or MoltenVK installed), the game falls back to Metal and
  says why. Details: [docs/vulkan.md](docs/vulkan.md).
- **Full screen and GamePad screen modes** (Display menu): full screen for the TV window (⌘F),
  picture scaling (smooth, sharp, integer), and the GamePad screen as its own window, a
  picture-in-picture overlay, an automatic overlay that pops up when the GamePad picture changes,
  or off (⌘G shows/hides it).
- **Aspect ratio** (Graphics › Aspect ratio): 16:9 (original), match the window, 16:10, 21:9 or
  32:9. Wider screens see more to the sides (same vertical view); the HUD stays at the edges and
  menus stay centred.
- **Fixes**: misplaced Yes/No cursor in text boxes at 16:10, quitting with ⌘Q could hang, garbled
  characters in the window title. Community fixes from pull requests #1 and #2 (Miiverse manager
  throttling, shared shader-cache memory) are included.

- **60, 120 and 240 fps.** Modes in the Graphics menu and the settings overlay (Graphics › Frame rate):
  - **60 fps (key 6), 120 fps, 240 fps**: frame interpolation. The game logic keeps its original
    30 steps per second; the frames in between (1, 3 or 7 per step) are drawn blended between two
    steps (camera, models, particles, sea, wave crests, grass and trees, cloth, weather, lighting).
    Input, sound and menus behave as at 30 fps. The frames reach the screen up to the display's
    refresh rate (the overlay shows it, e.g. "Your display: 120 Hz"). "Keep game speed" (on by
    default at 120/240 fps, off at 60) skips in-between frames the computer or display cannot show
    instead of slowing the game down.
  - **True 60 (key 7, experimental)**: Link and the follow camera run their logic at 60 steps per
    second (for the actions that have been converted and measured against the original); everything
    else runs at 30 and is interpolated.
- **Higher internal resolution** (1x / 1.5x / 2x / 3x, key R) and **edge smoothing** (FXAA, key 8).
- **Save states**: a Save States menu with 5 slots (Shift+F1–F5 save, F1–F5 load), kept across
  sessions in `~/Library/Application Support/wwhd/states/`.
- **Controls window** (Input › Controls…): a drawing of the Wii U GamePad or Pro Controller; click
  a button to remap it to a key or a controller input, live feedback of pressed buttons and stick
  positions, conflict warnings.
- **Optional gameplay mods** (Gameplay menu, all off by default): climb any wall, direct right-stick
  camera, mouse camera, first person on the mouse wheel, quick doors, fast scene changes.
- **Fixes**: shadow streaks, flicker after loading, doubled wave sounds at 60 fps, camera issues.
- **Tools**: function naming against the GameCube decompilation (`tools/decomp/`), a differential
  harness that verifies hand-written source against the recompiled original (`tools/verify/`), and
  the 60 fps conversion tools (`tools/true60/`). See "Optional: decompilation tools" below.
