# tools/rando: the in-app randomizer

`wwhd-rando` is [TWWHD Randomizer](https://github.com/SuperDude88/TWWHD-Randomizer) 1.2.0 by SuperDude88 and
its contributors (MIT, `twwhd_rando/LICENSE.txt`), packaged as a command for the port's setup. The randomizer and
its region support come from GreenNaugahyde's
[ZeldaWWHDRecompAndroid](https://github.com/GreenNaugahyde/ZeldaWWHDRecompAndroid) (MPL-2.0, commit `db65d60`).
`twwhd_rando/WWHD.md` lists every change made to the randomizer.

The game build (the top-level `CMakeLists.txt`) does not include this folder.

```sh
cmake -S tools/rando -B build/rando -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/rando
build/rando/wwhd-rando --data build/rando/data --work WORK settings
python3 tools/rando/test_rando_cli.py build/rando
```

## Commands

Each command prints one JSON object (`{"ok": true, ...}` or `{"ok": false, "error": "..."}`) and runs
in a process of its own. The randomizer keeps global state, and a run needs about 1 GB of memory.
`WORK` holds the randomizer's own `config.yaml` and `preferences.yaml`, plus its `logs/`, `progress`
and `last.json`.

| Command | What it does |
|---|---|
| `version` | `1.2.0` |
| `settings` | every plain setting by its randomizer name: its value index, kind (bool, count, choice), range and choice names as the PC randomizer's window offers them, and whether it is in the permalink (`in_permalink`; the others are preferences: camera, HUD, ...); the two list settings: `starting_gear` (every item the starting gear can hold, with its `group`, `count` and `max`) and `locations` (every location that can be excluded, with its `group`, the place before " - ", and `excluded`; `other_excluded`: excluded ones no group offers); the seed, the permalink and the preset the settings are (`preset`, "" for custom; preferences don't count, the starting gear and the excluded locations do) |
| `set-gear ITEM COUNT`, `gear default\|none` | the starting gear: one item's count, 0 to its `max`, or all of it (the randomizer's default, or nothing). The items are those the randomizer accepts as starting gear (`getSupportedStartingItems`, at most as many as there) that a permalink can carry: not the Wind Waker and Wind's Requiem, which every game starts with. Swordless: no sword and no Hurricane Spin (their `max` is 0) |
| `exclude 1\|0 LOCATION...`, `exclusions default\|none` | excluded locations (they hold no progress item): exclude some, include them again, or all of them (the randomizer's default: Beedle's membership rewards and the Orca's 500 hits, or none). Defeat Ganondorf (always progress) and Old Man Ho Ho's hints (no item) are in no group |
| `get NAME`, `set NAME INDEX` | one setting, by the names `settings` gives (options.cpp's `settingToName`, plus `Required Boss Items` and `Pig Color`, which its tables can't round-trip; `PigColor` is accepted too); values outside that range are refused. Swordless (`Remove Swords` 1) also takes the sword and the Hurricane Spin out of the starting gear, as the PC randomizer's window does (the randomizer refuses to read such settings back otherwise) |
| `seed`, `set-seed TEXT`, `new-seed` | the seed name |
| `defaults`, `preset beginner\|standard\|everything` | the randomizer's defaults, optionally with a few changes; the seed name stays |
| `permalink`, `load-permalink TEXT` | the same permalink as the PC randomizer 1.2.0, the starting gear and the excluded locations included. A permalink whose starting gear the randomizer would not read back (a sword in a swordless game, more of an item than it allows) is refused |
| `generate --game GAME --out OUT` | one randomized game; only the changed files go to `OUT` |
| `locations` | every location with the game files and offsets it changes (for `places.py`; no `--work` needed) |

Refused:
- race-mode settings (no spoiler log). The official builds add a secret key to those seeds, so the same permalink would make a different game here.
- plandomizer settings.

The European and Japanese releases use the fork's port of the randomizer's patches (`twwhd_rando/asm_eur`,
`asm_jpn`). `test_ported_patches.py` checks every patched word and relocation against the USA patches through this
port's own address maps (`tools/recomp/builds/eu.json`, `jp.json`); the few sites in functions the Japanese build
changed were compared by hand and are listed there.

## Spoiler map places

`places.py --game GAME --out places.tsv --locations LOCATIONS.json` (the output of `locations`) reads the player's
own stage files and writes where each randomizer location is: its sea square, stage and position. Setup runs it on the player's machine.
Nothing game-derived ships with the port.

## Checks against the official randomizer

These need a USA game and run outside CI:
- The `code/cking.rpx` must hold the same code and data as the official 1.2.0 build makes from the same settings,
  section by section once inflated. The file's SHA-256 differs: the system zlib packs the sections differently from
  the official build's zlib-ng.
- With `-DWWHD_RANDO_UPSTREAM_ART=ON` and upstream's `assets/` in the data folder, every changed file must be the same. This build is for that test only and is never released.
