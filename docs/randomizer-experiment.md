# Randomized games

The port includes TWWHD Randomizer 1.2.0 by SuperDude88 and its contributors (MIT). The game
(Settings > Randomizer) and setup make randomized games from your installed game and build them; you
don't need the PC randomizer or a full copy of the game per seed. A seed made with the official TWWHD Randomizer 1.2.0 can be played
too (see [A seed from the official randomizer](#a-seed-from-the-official-randomizer)).

Install the game as it is (the USA, European or Japanese release) first. Seeds made with the official
randomizer are USA only.

## Make a randomized game in the game

In the game, open **Settings > Randomizer** (Esc opens Settings on a computer):
- **New randomized game**: choose **Beginner**, **Standard** or **Everything** (**Settings for a
  new game**: they apply to the game made next, not to the one you play), type a seed name (or leave
  it empty for a new random one), or paste a **Permalink** instead: it brings all its settings
  (entrance randomizer included) and its seed, and the preset is not used.
- **Customize...** (on a computer) shows every setting, on the same eight pages as the setup window
  (where items can be, dungeons, entrances, hints, hearts and spoils, convenience, starting gear,
  excluded locations): checkboxes, sliders
  and lists, with the mouse, the keyboard or a controller. A preset fills them all; any change makes
  them "custom"; the entrance randomizer is summed up above the pages. **Permalink of these
  settings** is the randomizer's own permalink of them (**Copy this permalink**), and a permalink
  pasted there with **Use this permalink** fills the settings and the seed name. **New seed** picks a
  new seed name. The settings are kept for the next start (in `randomizer/game-settings` of the data
  folder: the game's own, separate from the setup window's). Settings marked "yours: not in the
  permalink" (camera, HUD and the like) are your preferences: they don't change the game a permalink
  makes. **Starting gear** is what every game starts with: a checkbox per item, a count for the
  progressive items and the small keys (Progressive Sword 0 to 4, bow, bombs, shield, sail, songs,
  pearls, Triforce shards, dungeon items...), with **The randomizer's default** (the Hero's Sword, a
  shield, magic, the Swift Sail, the Ballad of Gales and the Song of Passing) and **None**. Every
  game also starts with the Wind Waker and Wind's Requiem; Swordless takes the sword and the
  Hurricane Spin out, and a swordless game can't start with them. **Excluded locations** lists every
  location by place (dungeons first), with a search and **Exclude all** / **Exclude none** per
  place: an excluded location holds no item the game needs. Both are part of the permalink, as in
  the PC randomizer, and the line above the pages sums them up. **Presets only** goes back to the presets. On Android the presets and a pasted permalink
  stay the choices; the setup window has every setting too (see [In the setup window](#in-the-setup-window)).
- **Make this game**: setup makes it from your installed game in the background while you keep
  playing, checks it and builds it. The page shows what it is doing; **Cancel** stops it (on a
  computer). If it can't be made, the page says why; the game you play stays as it is.
- **Import seed...** adds a seed made with the official randomizer (see below) the same way.
- When it is ready: **Restart now** plays it (on Android: close the app and open it again). It has
  its own saves; **Later** keeps playing what you play now, and the next start plays the new game.

The same page shows:
- this game's seed hash words and permalink, and what its settings are: the preset they are, or
  "custom" with the closest preset, the entrance randomizer (for example "Entrances: dungeons, caves;
  mixed") and the other settings that differ from that preset. Setup reads them from the seed's own
  settings when it makes it (for a game made with an earlier release: when it makes the next one or
  its Randomized games page opens; until then the page says they are the permalink's);
- every randomized game: the ones already built can be played from the next start, as can the
  game as it is, and **Remove...** deletes one you don't want any more, also one whose files are missing or that was never
  built (**Remove all ... whose files are missing...** when there are several). It asks first and says what goes: the
  game's files and its spoiler log. Its saves and save states stay; to play them again, the same game has to be
  made (or imported) again, so the question can copy its permalink. The game you are playing can't be removed. If it
  was the game the next start plays, the game as it is plays instead. A file that can't be deleted (another
  program has it open) is named, and the game stays in the list to remove again;
- the spoiler log, after a question: the way to the end, every location, entrances, hints,
  charts, and a map of the sea chart's squares with the places of the locations. Setup reads
  those places from your own game files.

Making a seed takes about 10 s. The first seed's build takes about as long as the game's first
build; later seeds build much faster (on a Mac: 94 s for the first seed, 24 s for the next).
Switching between games that were built before needs no new build. Each seed takes about 500 MB.

The decomp version can't make randomized games; start the normal game for them.

## In the setup window

The setup window opens when the game is not prepared yet, or when you hold **Shift** while starting
Wind Waker HD (Windows, macOS) or start it with `--setup` (any computer, the way on Linux; for example
`./wind-waker-hd --setup`). Choose **Randomized games (TWWHD Randomizer)...**.

**Randomized games (TWWHD Randomizer)** has the same, and more:
- **New game** has the presets, the seed name, the permalink (copy, or paste one), and every
  setting on eight pages, the starting gear and the excluded locations among them. **Make this game** makes and builds it; the game plays it from its next
  start.
- **Games** lists the game as it is and every randomized game made or imported, each with
  **Play this**, **Copy permalink**, **Spoiler log...** (it asks first) and **Delete...** (asks
  first; the saves stay). **Import seed...** adds a seed made with the official randomizer.

## Android

The game's **Settings > Randomizer** works the same on a game set up on the phone: the phone's
setup makes and builds the randomized game in the background while you play (its notification
shows the progress and can pause it, for example when the phone gets hot). The first randomized
game takes about as long as the first setup. When it is ready, close the app and open it again.

The page has the same list of games, with **Remove...** and its question (Android's Back closes only the question). The
phone keeps fewer builds than a computer: the game the next start plays, the one before it and the game as it is.
Those have **Play from the next start**; for an older game the row says that its build is gone, and
**Copy its permalink** there helps to make it again (an imported seed is imported again). While the phone's setup is
working, nothing can be removed.

An app update (or the code-mod switch) builds the game again that the next start plays, the game as it is or a randomized
game, and that game stays chosen. A randomized game keeps its files then, and so its saves. The game played before
it keeps its files and saves too, but its build goes: the list says so. A randomized game that is still being made
during an update is finished and then becomes the chosen one, as without the update.

The setup screen has **Randomized game...** too, once the game is set up:
- choose a preset and a seed name, or paste a permalink;
- **Make it**: setup makes the randomized game from the installed one, checks it and builds it,
  and the game plays it from its next start;
- **Import a seed...** in the same dialog adds a seed made with the official randomizer (see
  below);
- **Play the game as it is** in the same dialog goes back to the normal game.

A game built on a computer and copied to the phone makes its randomized games on the computer.

## Saves

Every randomized game has its own saves, backups and save states, kept beside the normal game's
(`save-randomizer-<the game code's SHA-256>`). Settings and controls are shared. Deleting a seed keeps its saves.
Saves don't move between seeds, and copying a save or a state by hand between seeds is not
supported. A seed made in setup and the same seed made with the official randomizer have
different game files, so each has its own saves.

If you choose a cloud save folder, the seed's saves stay inside it. A `--save DIR` start uses
exactly that folder (except the install's own `save` folder, which Play and the shortcuts pass).

If an older experimental build left randomized saves inside the normal save folder, the
randomized game stops before touching saves and shows the old and new paths. Move that data
while the game is closed; never merge or overwrite an existing folder.

## A seed from the official randomizer

Make a USA game with the official TWWHD Randomizer 1.2.0 (the official randomizer supports the
USA release only), then:
- in the game: **Settings > Randomizer**, **Import seed...**, and choose its output folder (the
  one with `code`, `content` and `meta`);
- in the setup window: **Randomized games (TWWHD Randomizer)**, **Games**, **Import seed...**,
  and choose that folder;
- on Android: the game's **Import seed...**, or the setup screen's **Randomized game...**,
  **Import a seed...**, and choose that folder.

Setup runs the same check as for every randomized game, keeps only the seed's files that differ
from your installed game (the installed game must be the USA one, as it is) and builds it. The
game plays it from its next start, with its own saves. You can delete the output folder
afterwards. Imported seeds have no permalink, and their spoiler log stays in the official
randomizer's `logs` folder.

Setup no longer installs a randomized output folder as the game: choosing one as the game (in
the setup window, on Android, or with `setup --game-dir`) is refused with a pointer to Import
seed (`setup --import-seed PATH` in a terminal).

If an earlier setup installed a randomized output folder as the game, it still plays, updates
and repairs as before, with its saves. To use the Randomizer page, install the game as it is
(**Change the game**); importing that same output folder again then plays it with the same
saves.

Use the official randomizer for race seeds ("do not generate spoiler log"); the included one
refuses those settings.

## Permalinks and limits

Permalinks match the PC randomizer 1.2.0, with these exceptions:
- Race-mode settings are refused: the official randomizer adds a secret key to those seeds, so
  the same permalink would make a different game.
- Plandomizer settings are refused.
- The randomizer's title logo, icons and key-chest texture are left out: they are edited game
  art, which the port doesn't ship.

While a randomized game is played, a language source from another region is not used: the
randomizer changes only the installed game's own texts.

Before anything is built, setup checks the randomized game code against the port: every changed
function the port hooks must be a reviewed change. A seed that fails the check is refused. The
check covers TWWHD Randomizer 1.2.0 with every option that changes game code; older releases
(1.1.1 and earlier) are refused. Passing it is not a full playthrough guarantee: so far seeds
were played up to their starting island on macOS. Windows gameplay is untested.

European and Japanese randomized games use GreenNaugahyde's port of the randomizer's patches to those
releases (ZeldaWWHDRecompAndroid, MPL-2.0). Japanese randomized games are new: they pass the same check,
but have been played less than the others (see [randomizer-maintainers.md](randomizer-maintainers.md)).

## In a terminal

```sh
python3 tools/installer/setup.py --randomize --rando-preset standard   # or beginner, everything
python3 tools/installer/setup.py --randomize --rando-permalink PERMALINK
python3 tools/installer/setup.py --randomize --rando-new-seed          # same settings, new seed
python3 tools/installer/setup.py --list-seeds
python3 tools/installer/setup.py --play-seed 2                         # or vanilla
python3 tools/installer/setup.py --delete-seed 2 --yes
python3 tools/installer/setup.py --import-seed /path/to/official-output  # a seed from the official randomizer
```

Seeds are kept in `data/randomizer/seeds/<id>/` with their spoiler logs. Delete them in the game (Settings >
Randomizer, Remove...) or in setup (Randomized games, Delete..., or `--delete-seed`), not by hand: a seed
whose folder was deleted anyway is listed as missing (`--list-seeds`: `"missing": true`), the game starts the
normal game in its place, and Remove..., Delete... and `--delete-seed` forget it (also when it was the one
being played). Its saves stay.

Maintainers: the compatibility profiles and how a new randomizer variant is reviewed are in
[randomizer-maintainers.md](randomizer-maintainers.md).
