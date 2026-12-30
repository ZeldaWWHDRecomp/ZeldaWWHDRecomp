# GamePad screen modes

Choose **View** in Settings → Picture → GamePad screen (or set `WWHD_DRC_MODE` for one launch):

| Mode | Behavior |
| --- | --- |
| `window` | GamePad picture in a separate window. If that display is unavailable, it appears in the TV window. |
| `pip` | GamePad picture in a corner of the TV window. |
| `auto` | GamePad menus, and the song list while Link conducts with the Wind Waker (unless *Song list while conducting* is Hide), appear in PiP while open and disappear about 250 ms after closing. The game’s Off-TV Play switches the main picture to the GamePad; returning to TV restores automatic menus. |
| `off` | GamePad picture hidden; the game continues drawing it. |
| `gamepad` | GamePad picture fills the main window. Use the game’s Minus button for Off-TV Play. |

Auto follows the game’s item, collection/pause, map/sea-chart, bag and prompt state. Normal gameplay
and ordinary cutscenes do not open PiP. Menus routed to the TV in Pro Controller mode do not open it
on the GamePad. The port only reads this state and does not open, close or alter the game’s menus.

Cmd+G (Ctrl+G with the SDL host), or the **GamePad picture-in-picture** shortcut, toggles the **pin** in auto, including while a menu is already open.
The pin keeps PiP visible after closing a menu. During an Off-TV transition the pin is retained;
the full-size GamePad picture takes precedence until the game returns to TV. In other modes the
shortcut keeps its usual show/hide behavior. PiP corner, size, opacity and touch mapping are shared
with manual PiP.

On a dual-screen handheld (AYN Thor style), the second screen shows the GamePad picture and the main
screen the TV picture. **Settings → Picture → GamePad screen → One screen (handheld)** is off by default there, so the
game starts in normal TV play and Minus (Select) is the game's own Off-TV Play switch, as on the Wii U.
If you turn the option on yourself, the game starts in Off-TV Play as on a one-screen device.

An iPhone with a controller attached can also be the GamePad: it shows the GamePad picture, and its
controller, touch screen and gyro drive the game. See [ios/README.md](../ios/README.md).

## Song list while conducting

**Settings → Picture → GamePad screen → Song list while conducting: Show / Hide** (also on the item menu's
Screen settings page, and as a check mark in the macOS Display menu) decides whether Automatic opens PiP while Link
conducts with the Wind Waker. **Show** (the default) is the behaviour above. With **Hide** the menus
(items, map, pause/collection, bag, prompts) still open PiP, but conducting does not, so the song list
no longer covers the main picture while you learn or play a song. The choice is saved;
`WWHD_AUTO_PIP_BATON=0` (Hide) or `1` (Show) overrides it for one launch. Mods can read it as
`settings.screen.auto-pip-song-list` (0 Show, 1 Hide).

With Hide, the PiP shortcut (Cmd+G / Ctrl+G, or the controller combination or key bound to
**GamePad picture-in-picture** in Settings → Controls → Shortcuts) shows the song list while Link conducts, and
pressing it again hides it. This is a short look rather than a pin: it ends when Link stops
conducting, so PiP does not stay open after the song. A pin you set before conducting still stays a
pin. It shows the song list throughout, stays after the song, and the shortcut clears it. The
*Pin GamePad picture-in-picture* box in Settings works the same way as the shortcut. In Show, the
shortcut pins as before.

The option only applies to the picture-in-picture of Automatic. A separate GamePad window, an
Android second screen and the other views keep showing the GamePad picture, song list included,
as the GamePad itself would: there the song list does not cover the main picture. Pro Controller
mode and Off-TV Play are unchanged: conducting never opens PiP with the Pro Controller, and in
Off-TV Play the GamePad picture is the main picture anyway. Start (Plus) stays the game's pause menu.

## Picture-in-picture placement

Use **Settings → Picture → GamePad screen** to adjust the position, size and opacity of the GamePad
picture. The game picture shows each change while this section is open.

- **Position:** pick one of nine spots (or Custom) from the list, or use the small screen diagram.
  Drag the picture in the diagram, or the outlined picture over the game, to put it anywhere; it
  doesn't jump to a spot while you drag. To use one of the nine spots, click or tap its circle in
  the diagram. With a controller, focus the diagram and move the picture with the D-pad.
- **Size:** 5 to 100 % of the TV picture's width. At 100 % it covers the whole TV picture; at the
  top-left, top-right and bottom-right spots it may stay a little smaller so the game's buttons
  and rupee counter remain visible.
- **Opacity:** 10 to 100 %. To hide the picture, turn off *Show GamePad screen* instead.

Use the sliders for both; Ctrl+click a slider to type a number. Settings saved by an older
version keep their values.

The optional `WWHD_DRC_PAUSE=1` view (default on Android) still shows a paused menu full size after
Plus in `pip` or `off`, then restores the previous view when that menu closes. It now reads menu
state too. Auto always uses PiP for menus. Choosing a view manually cancels a temporary pause view.

Auto no longer measures brightness or picture changes. `WWHD_DRC_AUTO` and `WWHD_DRC_AUTO_LOG`
have been removed. No GPU sampling, signature textures or signature readback is used. Screenshots
and present dumps retain their own capture path.

## Background around the GamePad picture

**Settings → Picture → GamePad screen → Fill GamePad bars with background** fills the space around
the centred GamePad picture on displays with a different aspect ratio, including
the AYN Thor's 31:27 bottom screen. It is on by default and remembers your choice;
the same toggle is available on the in-game Screen settings page.

Item and map menus extend their background pattern into the bars. Other screens
use colours from the picture's edges. The menu content keeps its original size
and proportions, and touch positions stay the same. Turn the option off to keep
black bars. A 16:9 output needs no extra background.

## Native tall GamePad layout (31:27)

**Settings → Picture → Native tall GamePad layout (31:27)** (also on the in-game
Screen settings page; `WWHD_GAMEPAD_NATIVE_LAYOUT=0|1` overrides it for one launch)
adapts the GamePad menus, maps, file select and touch input at runtime to fill
tall ~31:27 secondary screens (such as the AYN Thor's `1240×1080` bottom display)
without letterboxing or stretching.

- It activates automatically only on secondary screens whose aspect ratio falls
  in the ~31:27 class (`ky` in `1.45..1.65`; `16:9`, `16:10`, `4:3` and portrait
  screens are unaffected). On desktop, `WWHD_DRC_SIZE=620x540` can be used to
  preview the layout in a GamePad window.
- When active, the GamePad projection uses Vert+ scaling (expanding the layout
  canvas vertically from `720` to `720 * ky` units so circular icons keep 1:1
  proportions), menus and maps use the extra vertical space, touch coordinates
  and `N_Scissor_00` map/scroll clipping match the expanded canvas, and the TV
  output stays completely unchanged.
- Off-TV Play, non-layout frames (title screen, cutscenes), and swapped Android
  dual displays automatically fall back to centred 16:9 presentation (with
  *Fill GamePad bars with background* if enabled). Turning the option off reverts
  immediately to the centred 16:9 GamePad picture.

## Steam Deck Gaming Mode

In Gaming Mode, the GamePad screen defaults to **Picture-in-picture** and the game starts
in **Full screen**, unless you already saved a choice or supplied a launch override.
This also applies to the Windows build through Proton when the gamescope session is detected.
Desktop Mode keeps its existing defaults.

Change **View** under **Settings → Picture → GamePad screen**, or change **Full screen**
under **Settings → Picture → Window**. Your choices are remembered. A separate GamePad window is still available,
but Gaming Mode shows one window at a time and may scale the game picture, making it blurry.

The old launch-option workaround to hide the GamePad and force full screen is no longer
needed for a fresh configuration. Remove those launch options to use picture-in-picture;
existing launch overrides still take precedence. The aspect default is unchanged: choose
**Match window** or **16:10** to use the Deck screen's shape.

## State source and implementation

The reader runs on the guest thread at `GX2SwapScanBuffers`, before the frame is queued. Addresses
below are canonical USA addresses and are translated through `GD()` for regional builds:

- `101F8344`: SCENE-ingame_ui singleton. Its state machine at `+10` has a current state object at
  `+8`, whose descriptor is at `+8`; without a current object, the pending descriptor is at `+4`.
  This mirrors the read-only getter `02006478` without calling guest code.
- The scene’s item screen at `+17C` has a bag window selector at `+54`: `0..2` are the bag
  windows and `3` is closed. This covers bags opened inside the ordinary Play state too, in TV play,
  where the GamePad shows the item screen through play. In Off-TV Play (and One screen) the game shows its
  item screen only in its menu state, and leaving the menu from inside a bag leaves the selector where it
  was, so there an open bag counts only with the menu state (#958): back in play, the mouse camera
  captures again. The host HUDs' and touch controls' menu signal (`hud_gate.cpp`, `hud_visibility.h`
  `bag_counts_as_menu`) follows the same rule: a stale bag outside TV play no longer holds the Flexible touch
  layout on the full pad (#1051).
- `101F8348`: the UI manager’s screen routing status. `2` denotes the DRC menu overlay; `4` also
  occurs in cutscenes and must not, by itself, trigger PiP.
- `101F5088`: hdInputManager singleton; `+1D0` is controller routing. `1` is GamePad with TV
  gameplay, `2` is alternate GamePad / Off-TV, and `0` is Pro Controller / TV UI.
- Scene descriptors `1049EC84/1049ECB0/1049ECDC` cover menu entry, menu and subwindow, including
  items, collection, map and Delivery Bag. Save/options, song lists, photo lists, Fishman
  hints and password entry have explicit descriptors listed in `runtime/src/gfx/auto_pip.h`.
- The Ballad of Gales warp chart (`1049EEEC` ToWarp, `1049EF18` Warp) is drawn on the TV in TV play
  (`drawInputScreens` `02716494`) while the GamePad keeps the song guide (`drawOverlayScreens` `02716DA4`
  skips the menus in these states), so it opens no PiP (#1047). In Off-TV Play the GamePad shows that TV
  picture, so it still counts as a touch menu there.
- Wind Waker: play object `1046F0B0` (`dComIfGp_get`) byte `+5BD1` is the metronome flag that
  `daPy_lk_c::procTactWait_init` (`023E92A0`) sets while Link conducts and the song's end or a
  cancel clears; scene descriptors `1049EDB8/1049EDE4` are the GamePad song list opening and open
  (it trails the flag by a few frames on both ends). Either one shows PiP with GamePad routing `1`,
  unless *Song list while conducting* is Hide; then the same state only limits how long the
  shortcut's look at the song list lasts.
- `1049F498`, `1049F4C4`, `1049F4F0` identify TV, DRC and Pro mode exchanges. These clear the closing
  delay and suppress PiP while routing changes; the pin survives.
- Game Over reuses the save/options window (`1049ED08`/`1049ED34`) with routing `4`: the TV shows it
  and the GamePad is black, so it opens no PiP (the same window from the pause menu, routing `2`, does).

The state is published as atomic host-only flags. The renderer does not read guest memory. There
are no guest writes or injected inputs. Outside auto, the reader exits before guest reads unless
the existing optional Plus pause view is pending or active. The former GPU sampling and waits are
gone from both Metal and Vulkan. The luma functions used by FXAA remain part of antialiasing.

Unit tests: `auto_pip`, `auto_pip_pause`, `auto_pip_eu`, `gamepad_ui_state`, `display_fallback`, and `stereo_pointer`.
The policy tests use both the identity map and the shipped EU map. The reader test maps a synthetic
regional guest heap read-only, with shifts changing inside the descriptor table, and exercises every
menu and switch descriptor with routing shortcuts disabled, as well as cutscene,
Off-TV, transitions, scene destruction and inactive modes; a guest write would fault.

For scripted capture diagnostics, `WWHD_TEST_GAMEPAD_UI_TRACE=1` logs changes to the scene descriptor,
screen routing and Off-TV mode. It does not measure the pictures.
