# Portable save states

Save states come in two kinds that share the five slots:

| | Portable (default) | Full (debugging) |
|---|---|---|
| File | `slotN.wwstate` | `slotN.bin` |
| Size | a few KB (refused above 64 KB) | about 270–300 MB |
| Holds | the save data of the current Quest Log, Link's place, a header; beside it the mod progress (`slotN.wwstate.records`) | all guest memory (game code, decompressed assets), threads, HLE state |
| Shareable | yes, attach it to bug reports | **never**: it contains game code and data |
| Loads into | any session of the same game, any build | only the same build, exactly where it was saved |
| Exact | no (see below) | yes |

Both live in the states folder (its path is shown in the Saves tab; releases keep it in `data/user`, builds from source
use `~/Library/Application Support/wwhd/states/` on macOS and the configuration folder elsewhere; `WWHD_STATE_DIR` overrides it). Loading a slot loads whichever kind it holds (the newer file if it
holds both). Crash Recovery's automatic states are always full states.

Full states also record which kind of build made them: the normal game, the decomp version's plain build or its fast
mode ([decomp-build.md](decomp-build.md)). Each loads only full states of its own kind and says so for the others
("full state of the normal game; it loads only there (use a portable state)"); portable states load in all of them.
Scripted comparisons that load one full state into builds of different kinds (`WWHD_STATE_LOAD_AT`, `WWHD_TEST_LOAD`,
or `WWHD_STATE_ANY_BUILD=1`) are allowed to.

## Cloud sync (chosen save folder)

With a save folder chosen in **Settings → Saves → Save folder**, **Save states sync** can keep portable
states in `<save folder>/states/` too. The choice is per install and applies at the next start:

- **No sync** (default): states stay in the local states folder.
- **Manual save slots only**: slots 1-5 (`slotN.wwstate` and its `slotN.wwstate.records`).
- **Manual and autosaved states**: also Last session (`last_session.wwstate`) and Auto save 1-3
  (`autosave/autosaveN.wwstate`), with their `.records`.

Only the portable kinds above move to the chosen folder. Full states (`slotN.bin`), Crash Recovery,
screenshots (`slotN.png`), slot names (`slot_names.cfg`) and settings (`save_options.cfg`,
`full_save_states.cfg`, `full_save_path.cfg`) stay in the local states folder; with **Manual save slots only**, Last session
and Auto saves stay local as well. A chosen save folder's sync uses the same `wwhd-playing.lock` as
the save files.

At the next start, cloud-app copies of a synced state (`slot1-PC.wwstate`,
`slot1 (conflicted copy ...).wwstate`, `slot1 2.wwstate`; likewise under `autosave/` and for
`last_session`) are resolved per slot, with the same choice as `cking*.sav`: the state folder is
backed up to the local `state-backups` folder first, the chosen state and its matching `.records`
become the slot, and the other offered copies are removed (still in `state-backups`). Without an
answer nothing is removed; the only copy of a slot without a canonical file becomes the slot without
a question. Writes go to a temporary file and are renamed into place. A mod's own save profile
(`save_profile`) follows its isolated cloud save folder and its own `state-backups-<namespace>`
folder.

When sync is turned on for a chosen folder that has no save states yet, the first start copies the
local synced portable states (and their `.records`, for the selected mode) into `<chosen>/states`.
This is a copy, never a move: the local files stay in the local states folder. If the chosen folder
already contains any state files, nothing is copied, so two computers' states are not mixed. A
partially failed copy keeps retrying missing files at the next start. Changing to another chosen
folder while sync is on copies the states from the previous chosen folder's `states/`, not the older
local ones.

Changing from **Manual save slots only** to **Manual and autosaved states** copies the newly synced
kinds (Last session and Auto save 1-3) from the local states folder into `<chosen>/states` when
missing there. Turning sync off, going back to **No sync**, or narrowing the mode copies the synced
slots that are no longer synced back into the local states folder when the synced copy is newer or
the local one is missing; the local state files replaced are backed up into `state-backups` first.
Conflicting cloud copies are resolved before that copy-back, so the newer copy is the one kept.

## Choosing the kind

- **Save** (Saves tab of the settings overlay, Shift+F1–F5, the macOS Save States menu) makes a
  portable state, **only while you control Link** (see below).
- *Full save states (large, contain game data, don't share) – for debugging* in the Saves tab (or
  the Save States menu on macOS) switches Save to full states; the choice is kept in
  `states/full_save_states.cfg`.
- `WWHD_FULL_SAVE_STATES=1` / `=0` decides for one start. The scripted-test variables
  `WWHD_STATE_SAVE_AT`, `WWHD_STATE_LOAD_AT`, `WWHD_TEST_SAVE` and `WWHD_TEST_LOAD` keep using full
  states (unless `WWHD_FULL_SAVE_STATES=0`).

A slot can hold both kinds: saving one kind never deletes the other. The slot loads (and shows) the
newer one; when a portable state is the newer one and an older full state (`slotN.bin`) is still
there, the Saves tab says so under the slot ("also holds an older full state (slotN.bin, 273 MB)")
and the log notes it when saving, so the large file is not forgotten (delete it in the states
folder if you no longer need it).

## Slot names

**Rename**, left of **Save** in the Saves tab, gives slot 1-5 a name of up to 32 characters (emoji count as
two; an empty name removes it). An empty slot can't be renamed; Last session, auto saves and Crash Recovery have no names.

A name belongs to the slot, not to the state in it: saving over the slot keeps the name, and it shows for
whichever kind the slot holds. The names are in one text file, `slot_names.cfg` (`slot1=Before the fight`), in the
local states folder. The state files are unchanged, so older versions load them as before, and a
missing or damaged names file only means no names. The names stay on this computer: **Save states sync**
does not copy them, and a state shared for a bug report does not carry its slot's name
(`runtime/src/state_names.h`, tested by `runtime/tools/state_names_test.cpp`).

## When a portable state can be saved

Only while the player controls Link: the conditions under which the game itself opens its pause
menu (`dMw_c` in `d_menu_window.cpp`): no event or cutscene running (`dComIfGp_event_runCheck`,
and not for 5 frames after one, like the game), no message or dialogue box (`dComIfGp_getMesgStatus`,
the telescope's message status), no game menu open (`dMenu_flag`), no stage change or wipe in
progress (`dComIfGp_isEnableNextStage`, `fopOvlpM_IsDoingReq`), Link is the controlled actor
(not, e.g., a possessed Moblin or the Seagull), and Link is not on a rope: the play state's player
status 0 (HD play+0x5CD8) bit 0x00800000, tww `daPyStts0_UNK800000_e`, which only Link's rope
procedures set (`procRopeReady/Swing/HangWait/Up/Down_init`): on a rope or swinging from the
Grappling Hook (he would restart in mid-air). The menu's Telescope / Picto Box aiming checks
(`dCamAttnStts_TELESCOPE_LOOK_e`, `dCamAttnStts_PICTO_BOX_AIM_e`) are left out: Link restarts
standing at the same spot, which is harmless. Otherwise nothing is written; the screen shows
"can't save during a cutscene or dialogue - try again when you have control of Link" and the log
names the reason (`[savestate] slot N: portable state refused: ...`). This covers the Save button
and Shift+F1–F5. Full save states and Crash Recovery's automatic states can be made at any time.
Loading is not affected.

A state saved while crawling loads with Link still crawling, so loading inside a low tunnel
no longer puts him standing in its ceiling. This works with existing portable states too.
Standing and boat states load as before.

## Last session, auto saves and At start

The Saves tab's **Last session and auto saves** section holds portable states in their own slots;
slots 1–5 and Crash Recovery's automatic states are not touched.

- **Last session** is taken when you quit the game, and on Android also when the app goes to the
  background. If a cutscene or dialogue is running at that moment, the previous last session stays.
  It is stored as `last_session.wwstate` in the states folder.
- **Auto save every** Off (default), 2, 5 or 10 minutes writes Auto save 1 to 3 in turn
  (`autosave/autosave1.wwstate` ...), the oldest first. During a cutscene or dialogue it tries
  again a few seconds later. Auto saves are quiet: no message on screen.
- **At start**: *Intro as usual* (default), *Continue last session* or a slot. A portable state is
  loaded on the title screen itself: once the title has faded in, the game goes straight into the
  saved place, in the Quest Log the state was made in (saving in game writes to that log), with no
  file select or intro. A full state (`slotN.bin`) still waits until you continue a Quest Log. An
  empty slot starts the game as usual. A portable state loaded on the title screen by its hotkey or
  the menu goes straight in the same way. While a Quest Log is being played, a state always goes into
  that Quest Log (with a notice when it was made in another one).

Test switches: `WWHD_LAST_SESSION=0|1` (scripted runs with `WWHD_NO_HOST_INPUT` take no last
session unless it is 1), `WWHD_AT_START=intro|last|slotN` for one start, `WWHD_DIRECT_START=0`
to load a portable state asked for on the title screen the old way (once a Quest Log is being played).

## Bug reports

The Saves tab's **Copy save for bug report** copies the paths of the newest portable state, of its
mod progress file when there is one (see [Mod progress](#mod-progress)) and of `cking.sav`. The issue
template asks for the state and the save file. A developer loads a received state by copying it
into the states folder as `slotN.wwstate` and loading slot N, or with
`WWHD_PORTABLE_LOAD=<file>` (applied as soon as a Quest Log is being played). `tools/savegame/wwstate.py info <file>`
shows what a state holds (place, hearts, items, songs, ...) and `wwstate.py to-sav <file> -o <dir>`
turns it into a `cking.sav`.

## What a portable state holds

A UTF-8 text file of `key = value` lines (`runtime/src/portable_state.h`):

- header: `format` (1), `title_id` and `title_version` (from `meta/meta.xml`), `game_hash` (a hash
  of `cking.rpx`, to tell executables apart; not its contents), `runtime` (version and commit),
  `created`, `file_slot` (Quest Log 0–2), `player_name`;
- place: `stage`, `start_point`, `start_room`, `layer` (how the stage was entered), `room` (Link's
  room), `link_pos`, `link_angle_y` (shape angle), `link_proc`, `on_ship` (Link rides the boat),
  `has_ship`, `ship_pos`, `ship_angle_y` (the boat, when it is in the stage), `time_of_day` and
  `date` (day counter; day of week = date % 7);
- `savedata`: the Quest Log's block of `cking.sav` (0xA94 bytes: 0x768 bytes of save data, zeros, the
  game's byte sum and complement sum), made by the game's own save functions: `dSv_info_c::putSave`
  for the current stage and `dComIfGs_setGameStartStage` as the in-game save does before writing
  (both undone afterwards, so making a state changes nothing in the game), then
  `dSv_info_c::memory_to_card` (025BA9FC). Inventory, flags, progress, dungeon memory, time of day;
- `hd_player`, `hd_status`, `hd_event`, `hd_map`: the HD per-file sections of `cking.sav` (16, 4, 20
  and 220 bytes), the stored ones with the live data copied over by the SaveMgr's own copy functions;
- `checksum`: CRC-32 of everything before it.

Weather is not recorded: it follows from the progress, the place and the time of day.

## Mod progress

Story mods keep their progress per Quest Log in the story block of `cking.sav`
([mod-sdk-v2.md](mod-sdk-v2.md#where-story-progress-is-saved)): mod items (how many, their place in the
Delivery Bag, their buttons), quests, letters, charts, actor flags, a mod stage's save group record
(opened chests, doors, switches, small keys, map, compass and big key) and where the Quest Log continues
in a mod stage. A portable state keeps all of it as it is at that moment, saved or not, in a second file
beside the state: `slotN.wwstate.records` (also `last_session.wwstate.records`,
`autosave/autosaveN.wwstate.records`). The state file itself keeps its format, so older builds still load
it (without the mod progress).

- **Writing** (`runtime/src/portable_mod_progress.h`): the state is made after the game's `putSave` of
  the current stage, so in a mod stage its live working record (`dSv_info_c` +0x778: what Link opened in
  the room he is in) is already in the loaded Quest Log's story area. Every record of that area goes into
  the file except the save file's own (its long name, Link's look). Records keep their keys (16-bit hashes
  of the package id and the item, stage or save group id; versions are not part of them) and are listed
  under the installed package that owns them (from its manifest: `runtime/src/mods/story_record_keys.h`);
  records of no installed package go under `other`. The file names the CRC-32 of the state's text, so a
  file left beside another state is not used. Both files are written to temporary files first: if either
  fails, the slot keeps its previous pair. In a session without story mods no file is written (an old one
  beside the slot is removed).
- **Loading**: after the state's `card_to_memory` and before `getSave` of the current stage, the loaded
  Quest Log's story area becomes the file's records (the save file's own records stay). A mod stage's
  working record, the mod items and quests are then those of the moment of the save; the log says
  `[savestate] portable load: mod progress loaded (<mod> <version>: N records, ...)` and, entering the
  stage, `[mod-stages] <stage>: record of save group <group> loaded (chests ..., keys ..., dungeon items ...)`.
- **The Quest Log on the card** is not written: the story areas the game saves (`memory_to_card`) only
  take the progress with the next in-game save, exactly as the game's own progress from a portable state.
  Quitting without saving leaves `cking.sav` as it was.
- **A mod that isn't installed**: its records are kept in the Quest Log's area (as a Quest Log keeps them
  for a removed mod) and the notice says "Mod progress of <mod> is kept aside: that mod isn't installed".
  Saving in game keeps them in the Quest Log; they work again once the mod is installed.
- **No file** (a state made before this, or in a session without story mods): the state still loads,
  and the mod progress is the Quest Log's as last saved (also when the state is loaded on the title
  screen). Once per session the notice says "This state has no mod progress (made by an older version):
  mod progress is as last saved in Quest Log N". A file of another state, or one that can't be read, is
  not used either, with its own notice.

`runtime/tools/portable_mod_progress_test.cpp` tests the file (owners, round trip, the guard, the area a
state makes); `runtime/tools/story_mail_test.cpp` makes the round trip with the story areas (a save group
record and a mod item set, written, cleared, loaded, compared; the saved copy untouched; a state without
the file).

**Guard**: the writer and the reader accept only these fields, the binary ones at exactly these
sizes, text values up to 128 characters and files up to 64 KB; a file that breaks any of this is
not written, and not read. A state can therefore never carry a memory dump.
`runtime/tools/portable_state_test.cpp` tests the format (round trip, version mismatch, both
checksums, the size guard, unknown or repeated fields).

## Loading

At the frame boundary on the game's main thread, once a Quest Log is being played (the title
screen and file select wait; a portable load asked for on the title screen is the exception: it is
applied there, in the state's own Quest Log, the title's static sound waves are loaded
(`JAIZelBasic::loadStaticWaves`, which the title's create phase normally does) and the title then
changes to the play scene with `fopScnM_ChangeReq` as the file select does):

1. `dSv_info_c::card_to_memory` (025BA7B0) puts the save data into the game, then the mod progress
   beside the state goes into the loaded Quest Log's story area ([Mod progress](#mod-progress));
   `dSv_info_c::getSave` of the current stage makes the stage memory the loaded one (the stage
   change puts it back), the dungeon bits (`dSv_danBit_c::init(-1)`) and temporary flags start
   fresh, the HD sections are copied in, and the SaveMgr's refresh (02721880) sets the item buttons
   and equipment from the loaded data;
2. Link's room, position and angle go into `dSv_restart_c` (as when the game restarts a room after a
   fall), and the next stage is the recorded one with spawn point -1, the recorded room and layer:
   `dStage_playerInit` creates Link at that position.
   With the boat in the stage (on it, or beside it on an island), the restart the Song of Passing
   uses instead (`daPy_lk_c` tact, `dStage_turnRestart`): `dSv_turnRestart_c::set` (025B998C) gets
   Link's and the boat's position and heading, spawn point -3; `dStage_setShipPos` puts the boat
   back, and Link starts on it (start mode 2, as `getDayNightParamData` sets it when he rides) or
   standing beside it. The sail is down after the load. As with the Song of Passing, the game puts the
   boat where Link sat (`daPy_lk_c` create: `initStartPos` with Link's position), a few tens of units
   from where the boat itself was (35 in the test); the heading is the saved one.

The log then says `[savestate] portable load: arrived in <stage> room <n> at x y z (distance d from
the saved position)` (with the boat also where the boat is and whether Link is on it).

The state goes into the Quest Log being played. When it was made in another Quest Log, the screen
shows "This state is from Quest Log N; it is loaded into Quest Log M (saving in game will write it
there)" for a few seconds (and the log notes it); loading goes ahead.

Save-state notices (saved, refused, loaded, this one) show at the bottom of the picture for a few
seconds and in the macOS window title.

**Not restored** (it is not a snapshot): enemies, items lying around, moving platforms and other
actor state start as the stage starts them; a running cutscene, dialogue or minigame is not resumed;
Link starts standing, or sitting in the boat with the sail down; the camera starts behind Link;
the file is loaded into the current Quest Log of the session (saving in game afterwards writes it
there; `file_slot` only drives the notice above).

## Scenario test

`runtime/tools/portable_state_scenario.py <wwhd> <game> <save> <workdir> [--boat-save <dir>]
[--event-save <dir>]` (headless, copies of the saves only): from a copy of a save, warps into
Link's house (and, second case, stays on Outset), walks, saves a portable state; cold boot, changes
the rupees, loads the state, saves again once Link has arrived, and compares stage, room, position,
angle, the save data field by field (`tools/savegame/wwsave.py`) and the HD sections. Further cases:
the house state loaded while Quest Log 2 is played (notice, data in Quest Log 2); with a save that
has the boat (gametest `ghost`): swim to the boat, climb aboard, set sail, save at sea, cold boot,
load, Link is on the boat and the boat at its place and heading; with gametest `helm`: a portable
save while the King of Red Lions talks is refused and writes nothing, a full save at the same
moment works, a portable save after the dialogue works. Last, full save states still save and load.

`tools/gametest/state_load_music.sh <wwhd> <game> <state.wwstate> <out>` checks the music after a load from the title screen:
the state is loaded there and once more from the running game, and both times the place's own music must run. The title is no
play scene, so the loader starts the play scene itself and has to tell the sound the next stage, as the file select does
(`mDoAud_setSceneName`); a load from the running game gets that from the play scene. Without it many places, for example Dragon
Roost and Windfall, stayed without music; a state at sea had its music all the same.

## Repeatable comparison runs

Two runs of the same build do not end up in the same game state, even from the same save state:
the game's two random generators (`cM_rnd`'s seeds and the particle system's emitter seed) carry
over from before a load, and `g_Counter.mCounter0`, which also counts loading-screen frames and
which the game reads (wind lines, tree sway), depends on how many frames the boot took on that
computer. Scripted input timed in TV frames also lands at other game moments when the boot is
shorter or longer, and what happened before a load (wind lines in the sky, for example) carries
into the new stage. Clouds, wind and other random effects then differ, as they would on the console.

For side-by-side tests (renderer against renderer, build A against build B), set
`WWHD_TEST_FIXED_SEED=1`:

- the seeds are set to fixed values and `mCounter0` to `mTimer` plus a fixed offset at the first
  gameplay frame after boot, right after a full state load, and twice for a portable state (when the
  old stage is gone and the new one is about to be created, and at the new stage's first frame);
- the TV-frame test aids (`WWHD_PRESS`, `WWHD_KEYS`, `WWHD_STICK`, `WWHD_RSTICK`, `WWHD_TEST_ORIGIN`,
  `WWHD_STATE_SAVE_AT`/`LOAD_AT`, `WWHD_PORTABLE_SAVE_AT`/`LOAD_AT`, `WWHD_DUMP_FRAMES`) count from
  the first gameplay frame, which counts as frame 96; `WWHD_EXIT_AT_FRAME` stays a TV frame.

The log says `[test] WWHD_TEST_FIXED_SEED: ...` each time (`runtime/src/fixed_seed.h`). Unset, the
game and the test aids are untouched. `WWHD_DTRACE=<file>` writes one line per frame with both
counters, the seeds, the time of day, the wind lines, the particle count and a digest of the sky
clouds, to find the first frame where two runs differ. `runtime/tools/fixed_seed_test.cpp` tests
what is written and when.

Controller metadata: format 1 accepts optional `controller = 1` (GamePad) or `controller = 2` (Pro Controller). It is shown in the slot label only: loading never changes the controller the player has chosen (Input menu / Controls). After any load, full or progress, the game itself is switched to that controller if it is in the other mode, through its own Options controller change (see `runtime/src/controller_reapply.h`). Missing metadata or `0` is accepted. Unknown values are refused; the existing field and total-size guards still apply.
