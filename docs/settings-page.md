# The Settings page in the item menu

The common settings have a page of their own in the game's item menu, drawn like the game's
menus. Its letters, paper and buttons are read from your game files while the game runs, and its
sounds are the menu sounds of your game. The full Settings window (Esc, F1, or hold Select on a
controller) stays for every other option.

The idea comes from the GreenNaugahyde Android fork, whose options page slides in left of the
item page. This port has its own implementation, which works the same on the desktop, the Steam Deck
and Android.

## Opening it

Press **+** to open the item menu. On the items page:

- **Controller or keyboard:** move the menu's cursor to the left column (Items, Save, Options) and
  press **Left**, or press **ZL**.
- **Touch or mouse:** tap or click the page arrow at the left edge, or drag it to the right. The
  page follows your finger. Let go past a quarter of the screen and it opens; otherwise it slides
  back.
- **Pro Controller:** the item menu is on the TV, so the mouse works on the TV picture.

The page is only offered on the items page, not on the second page or while a bag is open.

## Using it

| | Controller / keyboard | Touch / mouse |
|---|---|---|
| Tabs | L / R | Tap a tab |
| Choose a setting | Up / Down (or the stick) | Tap its row |
| Change it | Left / Right, or A | Tap its value. On numbers and choices, the left half steps down and the right half steps up |
| Back to the items | B or + | The arrow at the right edge, or **Back** |

The buttons follow your **Face buttons** setting, and the button pictures follow **Button
prompts**. Changes apply at once and are saved, the same as in the Settings window. Both show the
same values.

## What is on it

- **Camera:** invert up/down, right stick up/down (Zoom (original) / Look up and down; `camera.stick-pitch`, #661) and
  zoom while holding (Off / L / ZL; `camera.zoom-hold`, #688, dimmed with Zoom),
  first-person aiming (Right stick (HD) / Left stick (classic); `camera.aim-stick`, #666), direct camera and its
  speed, mouse camera and its sensitivity, mouse wheel (First person / Zoom / Bindings; `camera.mouse-wheel`, #696),
  wheel zoom (Original / Distance only; `camera.wheel-zoom`, dimmed unless Zoom) and
  wheel zoom smoothing (Off / 0.15 s / 0.3 s / 0.5 s / 1 s; `camera.wheel-smoothing`, dimmed unless Zoom),
  letterbox while targeting.
- **Controls:** face buttons, button prompts (Nintendo is the last choice, so the values of the others stay as
  they were; #584), shoulder names, face button colours (Off / Xbox / GameCube, for the Xbox and Nintendo looks;
  `controls.prompt-colours`, a choice whose values 0 and 1 are the former toggle's off and on) and coloured face
  button text, rumble, stick dead zone, slow walk speed (#626), skip controller selection.
- **Screen:** gameplay field of view, the boost bar, song list while conducting (Show / Hide;
  `screen.auto-pip-song-list`, #694, dimmed unless the GamePad screen is Automatic picture-in-picture),
  Minimal HUD (`screen.minimal-hud`, #453: all HUD fades at once) and the fades one by one
  (`screen.hud-fade-hearts`, `screen.hud-fade-rupees`, `screen.hud-fade-magic`, `screen.hud-fade-buttons`).
  On Android also the touch buttons and the on-screen controls.
- **Graphics:** internal resolution, frame rate (30, 40, 60, 90, 120 or 240 fps), dynamic
  resolution, bloom, depth of field, anti-aliasing (Original: the game's own FXAA, the default; Off: none at all; FXAA, SMAA or Temporal (experimental) instead of the game's), sharpening (CAS), colour saturation, sharper text, anisotropic filtering, clouds, cloud shadows and
  full-size torchlight. They apply at once. The rest (renderer, aspect ratio, HDR, ambient occlusion
  and more) is in the Settings window's Graphics tab.
- **Game:** *Change Link's name* gives the save file being played a new name of up to 16 characters.
  The game itself keeps 8: the file select shows the first 8, and so does a copy of the save in the
  original game. The whole name is kept with the save (in the port's part of `cking.sav`, which
  backups, the save folder and save exports carry along) and the game's texts use it. (Idea from
  the GreenNaugahyde Android fork.)
- **Game:** the built-in gameplay mods that apply while the game runs: quick doors, fast scene
  changes, fast forward, instant text, no pauses in texts, jump anywhere, Deku Leaf: wave to rise, climbing, run/swim speed, enemy lock-on, quick-use items,
  ladders, sidling, ivy, ledges, sailing speed, automatic wind. Their finer options (speeds, buttons)
  are in the Settings window's Mods tab.
  - *Quick doors*: Off, Faster or Walk through. Faster runs every door scene four times as fast.
    Walk through: dungeon shutters and house doors open as Link walks up, he walks through without the
    door scene and the door shuts behind him; leaving a house is quicker too. Locked doors, boss doors
    and doors with bars keep their scene, sped up as with Faster. *Walk-through doors open with A*
    makes those doors wait for A on their Open prompt instead. (From the GreenNaugahyde Android fork.)
  - *Instant text*: message boxes show their whole text at once instead of letter by letter; each box
    still waits for A. *No pauses in texts*: the short pauses written into some texts are left out.
    (Ideas from the GreenNaugahyde Android fork.)
  - *Deku Leaf: wave to rise*: while Link glides on the Deku Leaf, each wave of the leaf (its button
    again) lifts him a little; holding the button waves on. The height of one wave (50 %, 100 %,
    150 % or 200 %) is in the Mods tab. The glide still uses magic. (Idea from the GreenNaugahyde
    Android fork.)
- **Mods:** options of your enabled mods that their authors put on the page. An option that only
  applies at the next start says so.

The page uses the game's language for its own texts in English, French, German, Italian and
Spanish. Other languages show English. Mod options show their mods' own texts.

## For mod authors

To put an option on the page, add `"menu": true` to it in your manifest. See
[mod-sdk-v2.md](mod-sdk-v2.md#package-and-install) for the optional `"section"` and `"live"` fields. Mods
can read the page's port settings with `wwhd_setting_get("settings.<id>")`.
