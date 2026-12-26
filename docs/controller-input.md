# Controller directions and Wind Waker controls

The physical controller layout and the emulated Wii U controller are separate
choices. Controls → Controller selects whether your inputs act as a Wii U GamePad or Pro
Controller. Select that controller in the game's Controller Selection screen too.
The face-button preset changes A/B/X/Y; it does not change D-pad or stick directions.

Settings → Controls is organised into five pages. **Bindings** opens first, with the
controller drawing or list, the controller profile selector and setup. **Controller**
has the Wii U controller choice, face-button layout, stick tuning, vibration, gyro
and menu behaviour. **Prompts** changes in-game button icons and names. **Camera**
contains camera mods and steering, and **Gameplay** contains the item ring and talk
options. L / R visits these pages before moving to the next Settings tab. Narrow
windows use the binding list automatically; resizing back restores your chosen view.

**Stick dead zone** defaults to **15%** for both controller sticks. This filters
small resting-stick drift, which can otherwise keep the Picto Box zooming and its
picture blurred. Older controls files with the former 0% default automatically
load as 15%; other saved values are kept. Saving controls writes an
`options.format` marker of `2`, so a deliberate 0% setting saved in the new format
is preserved on subsequent loads.

**Stick range** is set per stick (**Left stick range**, **Right stick range**),
from 100% to 150%; the default 100% changes nothing. Raise it if a stick can't
reach full deflection, for example when the Wind Waker baton's directions don't
register because the game needs an almost fully tilted stick. The range applies
after the dead zone: the stick's tilt is multiplied by the range and capped at
full deflection, keeping its direction, so diagonals keep their angle. A stick
that only reaches 90% needs about 112% to reach full deflection. Both sliders
sit below the dead zone in Controls → Controller and in the macOS Controls window, take
effect immediately and are saved as `left_stick_range` and `right_stick_range`
in the controls file's `options` (stored as factors, 1.0 to 1.5). Files without
these keys load at 100%; values outside the range are clamped.

**A stick that stops short of full tilt.** Some controllers and receivers deliver less than full tilt
in a direction even though the stick is pushed all the way (issue #854: a receiver in PC mode gave
about 91% up and down after a while, and full tilt again after the controller was switched off and on).
Link then walks more slowly in that direction, and the preview's dot still looks almost full. While a
stick is pushed, the preview in Controls → Controller (and the macOS Controls window) shows the numbers
below it: what the controller delivers in each direction it is pushed, then the stick's length the game
gets after the dead zone and the range. `↑0.91 · 0.89` means the controller gives 0.91 up and the game
gets 0.89; a full stick reads `↑1.00 · 1.00`. When a direction stays below about 0.95, raise **Left
stick range** (or Right) until the second number reaches 1.00: 112% for a stick that gives 0.91.

**Invert camera up/down** inverts the camera only: the follow camera, first-person
views and item aiming (bow, hookshot, boomerang, grappling hook, telescope, Picto
Box) and the mouse camera. It is applied where the game's camera reads the right
stick, so the stick itself is not changed: the Wind Waker baton, the Nintendo
Gallery figure viewer's zoom and any other right-stick control keep their normal
directions. The game also has its own setting for the vertical direction of
first-person aiming. With **Invert camera up/down** off, the game's setting works
as on the Wii U; with it on, first person and aiming are inverted whichever way
the game's setting is, so the two no longer cancel out (issue #1029). To invert
first person alone, use the game's setting only.

**Invert camera left/right** (issue #604) does the same for left and right, for
the same views and readers (the game's calls of `CPad_GET_SUBSTICK_POS_X`;
`runtime/src/camera_invert.h` lists them), including the Dragon Roost rope-swing
camera and the mouse and touch (swipe) camera. The baton keeps its directions and
the camera swing behind Link keeps turning the way it does. It is saved as
`invert_camera_x` in the controls file's `options`, written only when it is on,
so files without it load with it off.
The decomp build ([decomp-build.md](decomp-build.md)) shows it greyed out
("Recompiled version only for now") until the decompiled camera carries the port
points for those reads; the saved value is kept.

**Right stick up/down** (Controls → Camera, the item menu's settings page under
Camera, and the macOS Controls window; issue #661) chooses what the right stick's
vertical axis does in the third-person camera:

- **Zoom (original)**, the default: as in Wind Waker, up brings the camera closer
  and lower behind Link, down takes it further away and higher.
- **Look up and down**: the camera tilts around Link (its pitch) and keeps its
  distance, height and field of view, as in most current third-person games. Up
  looks up (the camera goes lower), down looks down; **Invert camera up/down**
  swaps them. The tilt stays where you leave it, as the original zoom does, until
  the game's camera takes over again (targeting, a cutscene or talk, first
  person, entering another area).

The option changes only the game's manual camera (on foot, swimming, crawling, the
Deku Leaf and the boat's free look), at the same rate and within the same
up/down limits the game uses for its zoom (on foot on Outset: 30 degrees either
way, 2.5 degrees per step, so about 0.8 s from one end to the other). First person, item aiming, targeting
and the event cameras keep their own use of the stick. The mouse and touch
camera's up/down follow the same choice. It is saved in the settings
(`cameraStickPitch`); `WWHD_CAM_STICK_PITCH=1` (or `0`) overrides it for a run.

**Zoom while holding** (right under it, only with Look up and down; issue #688)
switches the stick back to the original zoom while a button is held: up closer and
lower, down further and higher, at the game's speed and within its limits. Let go
and the stick looks up and down again; the camera keeps the zoom and the tilt it
has. The choice names a Wii U button, so it follows your bindings on every
controller and the keyboard:

- **L**, the default: L1 / LB, and Q on the keyboard. In play the game uses L only
  to turn the GamePad screen between Items and Map; the camera never reads it, so
  holding it changes neither the camera's mode nor targeting. While L is held in
  play the game doesn't get it, so zooming doesn't turn the page; let go without
  having zoomed and the game gets a short L press then: a tap of L still turns the
  page (when you let go). With Jump anywhere or the moon jump on the same input,
  that input jumps too: choose ZL, or give the jump another input.
- **ZL (targeting)**: the stick zooms while Link targets (ZL held), with or
  without something to target. ZL still reaches the game, so targeting is
  unchanged; as in the original, pushing the stick while targeting runs the free
  camera, and pressing ZL puts the camera behind Link.
- **Off**: the stick always looks up and down.

The mouse camera's up/down zooms too while the button is held. The mouse wheel
can zoom too, in either choice: **Mouse wheel: Zoom** (see Mouse and keyboard). Saved as
`cameraZoomHold` (0 Off, 1 L, 2 ZL); `WWHD_CAM_ZOOM_HOLD` overrides it for a run.

**First-person aiming** (Controls → Camera, the item menu's settings page under
Camera, and the macOS Controls window; issue #666) chooses which controller stick
aims in first person:

- **Right stick (HD)**, the default: as on the Wii U, the right stick aims and
  the left stick walks (HD lets Link walk while he aims) and zooms the telescope
  and the Picto Box.
- **Left stick (classic)**: as on the GameCube, the left stick aims, and the
  right stick does what the left one did: it walks, and it zooms the telescope
  and the Picto Box (the GameCube zoomed with the C stick).

It applies in first person (R3 look) and while Link aims the bow, hookshot,
boomerang, grappling hook, telescope or Picto Box, also from the boat. The aim
keeps the game's speed, response and limits (including the telescope's and the
Picto Box's slower turning while zoomed in); **Invert camera up/down** and the
game's own aiming inversion still apply. Outside first person nothing changes,
nor while targeting with the bow, hookshot or boomerang (that view uses the
targeting camera, and the left stick keeps walking), nor in the Picto Box's
album, in choices, talks, menus and cutscenes, nor with the boat cannon (it aims
with the left stick already). Only controllers swap, including the Android on-
screen sticks: the keyboard's movement keys still walk, and the mouse camera and
the gyro aim as before (the gyro aims while the aiming stick is at rest, so with
Left stick (classic) while the left stick is). The port swaps the two sticks as
read from the controller, before the keyboard is added, so the game itself is
unchanged. It is saved in the settings (`aimLeftStick`); `WWHD_AIM_LEFT_STICK=1`
(or `0`) overrides it for a run.

To change it while playing, bind the **Switch first-person aiming** shortcut
(Settings → Shortcuts, group Controls; unbound by default) to a key, a
controller button such as L3, or a hold-and-press combination (see App shortcuts
and extra buttons). Each press switches between the two choices, saves the
choice as Controls → Camera does and shows a short notice, such as "First-person
aiming: Left stick (classic)", in the game's language. It works in the middle of
an aim too: the sticks are swapped (or not) on each controller read, so the next
read uses the new choice and no stick value is held over. With
`WWHD_AIM_LEFT_STICK` set, the shortcut still switches for the run, but the
saved choice stays as it was.

While conducting, the **right stick supplies the notes**, including down. The
**left stick controls the meter**: hold left or right to change the beat count.
The D-pad does not substitute for the note stick in the original game. For example,
the Song of Passing uses right, left, down on the right stick in three-beat meter.

D-pad up/down can move the Quest Log cursor in File Selection in both controller
modes. D-pad directions also navigate the pause-menu sidebar and item grid in
both modes. In GamePad mode, the inventory appears on the GamePad screen. Other
screens have their own controls; follow the game's stick/button prompts. The port does not turn D-pad presses into stick movement automatically.
If down fails, check its binding in Controls and test D-pad down, Left Stick Down
and Right Stick Down separately.

## Setting up a controller, and buttons per controller

The first time a new controller is used, Settings opens with **New controller: Set up / Later /
Don't ask again**. **Controls > Bindings > Set up controller...** runs the same setup any time:

1. **Face buttons**: *by position*, as on the Wii U GamePad (the bottom button is the sword, the
   Wii U's B; the right one the action button, A), or *by the letters on the buttons* (the button
   marked A is the action button).
2. **Layout**: *Original* (every button as on the Wii U; Jump anywhere and the moon jump on L1);
   *Jump on an item button* (that item can't be used from the controller, the other two can); or
   *Jump on any button, its use moved to L1* (what the button did moves to L1, so nothing is lost).
   Both jump layouts switch Jump anywhere on.
3. **The jump button** (the two jump layouts): press it on the controller.
4. **Try it**: every press shows what it does in the game. Hold **Start** to finish, hold
   **Select** to change the setup, so the setup works without touching the screen.

The controller then keeps **its own buttons**. **Controls > Bindings > Bindings for** chooses which buttons the
drawing (or the list) edits: *All controllers* (the shared buttons every other controller uses) or
one controller, with **Give it its own buttons** / **Use the shared buttons**. The keyboard is always
shared. A controller is recognised by its SDL GUID and name, then by its GUID alone (the same model
under another name), then by its name alone (the same model on another connection, and the macOS
app, which has no GUIDs).

**Controls > Bindings > Controller details...** lists what the system reports about each connected controller:
vendor and product IDs, GUID, connection, battery, rumble motors, motion sensors, lights, buttons and
axes, which buttons it uses, and what is pressed right now. On Android some controllers have motion
sensors or rumble that apps only get with the right Linux kernel driver: a DualSense or DualShock 4
needs hid-playstation (Linux 5.12 or newer), Nintendo's Pro Controller and Joy-Cons hid-nintendo
(5.16 or newer). Without it they work as plain gamepads; the details page and the Controls tab say
so. No app can get past that; a system update or a kernel with the driver brings them.

**Rumble on** (Android): *Automatic* (default: this device while you play by touch, the controller's
motors otherwise), *Automatic, this device for a controller without rumble*, *This device*,
*Controller* or *Both*. The Gyro dialog's **Automatic** source uses the controller's gyro while you
play with it and this device's while you play by touch.

## Jump anywhere and the moon jump on inputs of their own

Jump anywhere and the moon jump cheat have their own inputs in Controls (the **Jump anywhere** and
**Moon jump** row): a controller input and a key each, L1 and Q by default. They never press a Wii U
button themselves. On one input the moon jump wins while it is on. On a touch screen each has a
button of its own while it is on, hidden in cutscenes, talks, menus, the Picto Box and the telescope
(and Jump also in water, on ladders and walls, where it does nothing).

Choosing a controller button the game uses asks what happens to that button's own use: **Move** (to
L1, else d-pad down: the game uses neither while you play), for an item button **Move to L1** or
**Move to d-pad down** (the item goes there), or **Take off** (no controller button presses it any
more; for an item button, that item can't be used from the controller). An item button on L1 counts
in menus too (L1 no longer turns the GamePad page); on d-pad down it is the item button only while
you play, d-pad down in menus. Binding Jump anywhere, the moon jump or Slow walk (hold) to a face
button leaves the button prompts alone: they keep the style, colours, letters and layout they had
before that remap. The moved action's prompt stays on that face button, which now carries that
input. This holds while one face button carries one of them; when two game actions have left the
faces (each of those inputs has a face button of its own, or one of them moves to another face
button), the original icons are used.

L turns the game's GamePad screen between Items and Map, in play too, as on the Wii U, whichever
game window (TV or GamePad) is in front. Only while Jump anywhere or the moon jump is on does an input
they share with L (L1 / Q by default) jump in play without turning the page.

**L turns the GamePad page** (Controls, off by default): on, that shared input jumps **and** turns the
page in play. It applies the same way with **Wii U Pro Controller** chosen in Controls.

Controls files from before these options (format 1) keep working: Jump anywhere and the moon jump
take the inputs that pressed the Wii U's L, and the old Jump anywhere button choice (R, ZL, ZR, L3,
R3) becomes the Jump input once. Saving writes `"version": 2` with `controllers` (each controller's
own buttons by `guid` and `name`), `controller_setup_declined`, and `l_turns_gamepad_page` (only
when on).

## Slow walk

**Slow walk (hold)** (#626) is a third input of its own in Controls, on its own line under Jump anywhere
and the moon jump: a controller input and a key, unbound by default (Left Shift, the usual walk key,
is the keyboard's ZL). While it is held, the left stick, from the movement keys or a controller, moves
Link at a share of its tilt: a full tilt (a keyboard diagonal too) walks instead of running. The share
is the **Speed** next to it, 10–90 %, 30 % by default; the settings page has it as **Controls › Slow
walk speed**. It is applied to the stick's final length, after the dead zone and the stick range, and
never presses a Wii U button. It shares no input with the jumps (holding it would also jump; the page
marks that as a conflict); on an input it shares with L (L1 / Q) it keeps L back in play while held, as
a jump does. Saved as `SlowWalk` in `keyboard` and `controller`, and `slow_walk_share` in `options`
(only when not 30 %); older files load with it unbound at 30 %.

## Menu confirm and Menu back

**Menu confirm** and **Menu back** (#858) are two inputs of their own on the Bindings page, on their own
lines under Slow walk: a controller input and a key each. They are the A and B that the menus read,
separate from the A and B that Link uses while you play. So the sword can sit on Y while the menus
still confirm with the bottom button and go back with the right one, as on an Xbox or a Switch.

They apply whenever Link is not under your control: the title screen and file select, the pause and item
menus, talks and message choices, shops, cutscenes, and the Settings overlay with its on-screen
keyboard. While you play, A and B stay as bound. Outside play, a bound Menu confirm input presses only A
there (it never also uses or assigns the item it carries in play), and the same goes for Menu back and
B. A game button that loses its input to them in menus moves to A's or B's play input, which the menus
no longer use, so the item menu can still assign every item button. A button held when the game switches
between play and a menu stays idle until you let go. Closing a message with the button that is your
sword in play does not also swing the sword.

Unbound (the default, shown as **as A** / **as B**), the menus read A's and B's own inputs as before,
so nothing changes until you bind one. If only one is bound and it sits on the other's button (Menu
confirm on the button that is B), the two swap: Menu back takes the button A had. The row shows that
as **(swap)**. Right-click or X clears a binding. The keyboard and the controller are set separately,
and a controller with its own bindings (Bindings for) has its own two. The GameCube preset leaves them
unbound.

Example with an Xbox controller and the default layout (by position: bottom = Wii U B, right = A,
top = X): bind Wii U **B** (the sword) to Y (top), Wii U **X** to A (bottom), **Menu confirm** to A
(bottom) and **Menu back** to B (right). In play the top button swings the sword and the bottom
button uses the X item. In menus the bottom button confirms, the right one goes back and the top one
is X.

The button pictures in the game (Controls › Button prompts) follow them too: in menus, talks and the
title, the A picture shows Menu confirm's button and the B picture Menu back's; in play they show the
play bindings again. Saved as `MenuConfirm` and `MenuBack` in `keyboard` and `controller` (and in each
controller's own bindings). Older files load with both unbound.

## The item ring

Hold **X**, **Y** or **R** while you play and a ring of your items opens. Tilt the left stick towards an
item (on a touch screen: slide the finger) and let go of the button: the item goes on that button, as
in the game's item screen. An item already on another button swaps places with the old one.

- **Bags** (spoils, bait, delivery) are not put on a button: rest on one for a moment and it opens as a
  ring of its contents; rest on the arrow to go back.
- The **Wind Waker** makes Link conduct at once (the game's d-pad up); it doesn't take the button.
- On the **boat** the ring also has the cannon (with bombs) and the salvage arm (with the grappling
  hook).
- The **empty** entry (a struck-through circle) leaves the button empty.
- Let go without pointing anywhere and nothing changes.
- A short press still uses the item, a moment (0.2 s) later, when you let go. While Link aims or uses
  an item (bow, hookshot, boomerang, telescope, Picto Box, Deku Leaf, conducting, the sail), and outside
  play, the buttons work at once and the ring doesn't open.

Controls → Gameplay → **Item ring**: **Touch only** (default: the on-screen X, Y and R), **Touch and controllers**,
or **Off**. It is off for controllers by default because of that short wait on every press.

**While the ring is open** the game runs on, runs in **slow motion** (default: a third of its speed) or
is **paused** (the game's own short pause, as when a strong hit lands; the music plays on).

**Item button names**: X Y R, A1 A2 A3, or **Automatic** (default: A1, A2, A3 while you play by touch).
The ring, the game's HUD buttons and the GamePad's item slots show them.

## Controllers and the window focus

Controllers play the game while either of the game's own windows is in front: the TV window or the
separate GamePad window. Clicking the GamePad window (for a touch, or to move it) does not stop the
controller.

## Controllers in the background

Controls → **Controller input in the background** keeps your controllers playing the game while
another app is in front, for example with the game on a second screen, while streaming or with
remote play. It is off by default and saved with your controls. The change takes effect at once.

- Only controllers are affected. Keyboard keys and mouse buttons are still released when the
  game loses the focus, and they reach the game only while it is focused again.
- Rumble keeps working in the background on Windows, Linux and macOS (macOS drives a controller's
  motors through GameController haptics, for any pad the framework reports haptics for).
- A controller press in the background never opens Settings. If Settings is already open, the
  controller can still navigate and close it. Other controller shortcuts work as they do with
  the focus.
- On macOS this needs macOS 11.3 or later.
- With Steam Input turned on for the game, Steam may still send controller input only to the
  focused window. Turn Steam Input off for the game if background input does not work.
- Android does not have this option: the app is either in front or paused. Handhelds with a
  built-in controller are not affected.

### Steam's menus in Gaming Mode (Steam Deck)

In Steam's Gaming Mode (Steam Deck, or any gamescope session) Steam draws its menus over the game and the
game window keeps its focus. The game therefore watches gamescope: while the **Steam menu** (Steam / Home
button), the **Quick Access menu** (`...` button) or Steam's overlay has the input, the controllers pause
as if the game were in the background (issue #757). Held buttons are let go at once, rumble stops, the
gyro pauses, and the button that closes Steam's menu (for example B) does not reach the game until it is
released. With **Controller input in the background** on, the controllers keep playing under Steam's
menus too.

The log shows it: `[input] Steam overlay: watching gamescope's focus on display :0`, then
`[input] Steam overlay open: controller input paused` and `[input] Steam overlay closed: controller input
resumed` (and `[input] Steam overlay: gamescope focus app ..., shown app ...` whenever gamescope's focus
changes). `WWHD_STEAM_OVERLAY=0` turns the watching off; `WWHD_GAMESCOPE_DISPLAY=:N` names gamescope's
first X display if it is not `:0`. Outside gamescope nothing changes.

The **Steam button** is Steam's in Gaming Mode, but Steam also passes it to the game as the controller's Home /
Guide button, which would open Settings over Steam's menu. The port therefore ignores the Home / Guide button in
Gaming Mode (issue #757; Gaming Mode is detected as above: `XDG_CURRENT_DESKTOP` or `WAYLAND_DISPLAY` naming
gamescope, or `GAMESCOPE_WAYLAND_DISPLAY` set, also under Proton). Settings opens there with:

- the **View** button (Select) held for half a second (a press closes it again);
- Esc or F1 on a keyboard;
- any other button or combination bound to **Settings** in **Settings → Shortcuts**;
- Start + D-pad right with the GameCube preset (its HOME binding).

**Controls → Controller → Home / Guide button** changes this: **Automatic** (the default) ignores the button in
Gaming Mode and reads it everywhere else (the Steam Deck's desktop mode included), **On** always reads it and
**Off** never does. While ignored, the button neither opens Settings nor reaches the game's HOME. It is saved
with your controls (`"home_button": "on"` / `"off"`); the log says `[input] Home / Guide button ignored: ...`
when the button is set aside.

## Mouse and keyboard

On Windows, Linux and macOS, click a key or alternate-key field in **Controls**,
then press a mouse button or scroll the wheel. The same slots accept keyboard
keys, so you can keep a keyboard alternative. Mouse inputs are unbound by default.
Their stable IDs in the `keyboard` section of `controls.json` are:

| Input | ID |
| --- | --- |
| Left mouse button | `Mouse1` |
| Right mouse button | `Mouse2` |
| Middle mouse button | `Mouse3` |
| Side buttons 4 and 5 | `Mouse4`, `Mouse5` |
| Wheel up and down | `WheelUp`, `WheelDown` |

For example, `"B": ["J", "Mouse1"]` keeps J and also binds left click to B.

A bound mouse button presses its game button in play with or without the mouse camera (#844):
- **Without the mouse camera** it works like a key, also in One screen. On the GamePad screen's game menus (the item
  menu's drags, the map) a left click stays a touch of the screen there.
- **With the mouse camera** the first click into the picture only captures the pointer; from then on the buttons press.
- The click that brings the game window to the front only focuses it, as a key pressed while another app is in front
  never reaches the game: click once more.
- A press that pressed nothing is said in the log once per reason (`[input] mouse button N is bound but pressed nothing:
  ...`), and each binding set in Controls is logged (`[controls] Attack: key 1 = Mouse 1`).
Existing keyboard/controller files load unchanged. Each wheel notch supplies one
short press, with a release between successive notches; fractional trackpad
scrolls accumulate to a notch.

In **Controls → Camera**, enable **Mouse camera** and click the TV picture to capture the pointer. Move the
mouse to look around on foot or while sailing, at the same mouse sensitivity. In first person (R3 look) and
whenever Link aims in first person (bow, hookshot, boomerang, grappling hook, telescope, Picto Box) the mouse
turns the view directly, as in a PC shooter: one mouse movement turns it by a fixed angle, the mouse
sensitivity's degrees per point, the same in every view and the same as on foot, with no acceleration and no
easing; the view follows in the same logic step. This holds at every frame rate (30, 60 and 120 fps, and the
decomp version's true 60 / 120 fps logic) and with every controller setup. Nothing needs setting up (no gyro source,
no game **Options → Gyro**).

**Mouse sensitivity** (0.08 to 1.00 degrees per point, 0.15 by default) is the turn per mouse point everywhere.
For a 400 or 800 DPI mouse, values from 0.3 up are common. **First-person sensitivity** (0.25x to 4x, 1.00x
by default) multiplies it in first person and while aiming only, for players who want aiming slower or faster
than looking around on foot. At 1.00x both turn the same. Both are in **Settings → Controls → Camera** (also on
the item menu's settings page and in the macOS Controls window) and are saved with the profile.
`WWHD_MOD_MOUSE_SENS` and `WWHD_MOD_MOUSE_FP` override them for a run. The game's own limits stay: how far you can look up and down, and the telescope's and
Picto Box's slower turning while zoomed in. Up/down follows **Invert camera up/down** and left/right **Invert camera left/right**, as on foot; the game's
own aiming inversion option is for the right stick (as with the gyro, it does not apply to the mouse). A right
stick pushed at the same time aims instead, as the game does with the gyro. With
the boat cannon equipped, mouse movement aims the cannon instead; WASD or a
controller's left stick takes priority while held. Mouse cannon aim also follows
**Invert camera up/down** and **Invert camera left/right**. The cannon is the one place where the game's own
aiming inversion applies to the mouse too: with either up/down setting on, or both, it is inverted once. The
port's settings do not change the left stick or WASD there. Firing keeps its existing button binding. The
first click only captures; release it and click again to use its binding. Bound
buttons work only in the TV window while the mouse camera has captured the
pointer. Escape releases it; with the pointer free, Escape opens Settings. A left
click in the GamePad window remains a touch;
settings and text prompts take priority over game bindings. A button held during
these transitions stays blocked until released, without blocking other buttons
or other SDL mice.

**Mouse wheel** (Controls → Camera, the item menu's settings page under Camera, and
the macOS Controls window; issue #696) chooses what the wheel does in the game window,
with or without the mouse camera:

- **First person**: forward enters first person, backward leaves it (a short R3
  press; R3 itself toggles first person in the game anyway). This is the former
  **First-person shortcut** switch turned on.
- **Zoom**: forward brings the camera closer, backward takes it further. **Wheel zoom**
  (right under it, with Zoom only) chooses how:
  - **Distance only** (the default): the camera only moves closer to Link or further
    away, along its line of sight, and keeps its height, its up/down angle and its field
    of view. It changes the game's own camera distance (manualCamera's radius), so the
    game's distance limits for the place stay (on Outset 150 to 700 units; less while
    swimming, for example), and the game still moves the drawn camera there with its own
    follow and pushes it in front of walls.
  - **Original**: the game's own zoom, the same thing the right stick's up/down does in
    the original (**Right stick up/down: Zoom (original)**): coming closer also lowers
    the camera and its angle and narrows the view, going further raises them, with the
    game's limits on how close and how far, and its wall checks.

  Saved as `wheelZoomStyle` (0 Original, 1 Distance only); `WWHD_WHEEL_ZOOM_STYLE`
  overrides it for a run. One notch moves the distance as far as the right stick held
  fully up or down for 4 logic steps (2/15 s) does (about 80 units on Outset); a
  trackpad's small scrolls add their share, so it zooms smoothly; scrolling the other
  way first stops the zoom. **Wheel zoom smoothing** (also with Zoom only) is how long
  the camera takes to catch up with the wheel, in either style: **Off** gives each
  notch's zoom at once, **0.15 s**, **0.3 s** (the default), **0.5 s** or **1 s** ease it
  out (it moves quickly at first and slows down as it arrives; the time is when 95 % of
  it is done). Either way the game still moves the drawn camera there with its own
  follow, as with the stick. Saved as `wheelZoomSmoothing` (0 Off, 1-4);
  `WWHD_WHEEL_ZOOM_SMOOTH` overrides it for a run. It works in either **Right stick
  up/down** choice (with Look up and down the stick looks and the wheel zooms; with
  Distance only the stick's own zoom, with **Zoom while holding**, is the original one)
  and at every frame rate (30, 60 and 120 fps, and the decomp version's true 60 / 120
  fps logic: a notch is the same zoom).
  It zooms the free camera: on foot, swimming and in the boat's free look, the styles
  where the right stick zooms in the game. In first person, while aiming, in events,
  menus and the other camera modes the wheel does nothing (nothing is kept for later).
  At the closest or furthest zoom, more scrolling that way does nothing (on Outset, for
  example, the distance goes from 150 to 700 units, and with Original the height angle
  from -30 to 30 degrees). Like the right stick, the wheel also ends the camera's
  rest after an event (a talk, a door, loading a state), and the camera keeps the zoom
  until the game's own camera rules end the free camera (Link targets, an event, and so on).
- **Bindings**, the default: the wheel is the `WheelUp` / `WheelDown` bindings
  (nothing by default). This is the former switch turned off.

First person and Zoom take priority over `WheelUp` and `WheelDown`. A saved
First-person shortcut switch becomes the choice (on: First person, off: Bindings).
Saved as `mod.mouse-wheel` (0 First person, 1 Zoom, 2 Bindings; the built-in mod
`first-person` stays on exactly with First person); `WWHD_MOUSE_WHEEL=0/1/2` (or
`first-person` / `zoom` / `bindings`) overrides it for a run, and
`WWHD_MOD_FIRST_PERSON=1` still starts with First person. When left click is bound, it replaces
the mouse camera's automatic “fire the aimed item” action. Middle click releases
the pointer only when `Mouse3` is unbound; with it bound, use Escape to release.
On macOS, unbound side buttons also retain their pointer-release behavior.
The mouse gyro still receives movement independently of button bindings (with the mouse camera off; with it
on, the mouse camera aims in first person itself and the **Mouse aiming** gyro source waits).

A useful manual setup is left click = B, right click = R, and middle click =
right-stick click (first person, with that mod enabled), with WASD and the remaining keyboard bindings.
No preset is applied automatically. A mouse input assigned to Screenshot keeps
the existing screenshot-shortcut priority over game actions sharing that input.

## Nintendo controllers on macOS

Switch Pro, paired Joy-Cons and SNES-style Nintendo controllers use physical
button positions for **By position (Nintendo)**. **Automatic** follows their
printed letters and keeps the original Nintendo prompts. Single Joy-Cons use
their sideways face-button positions.

If you previously swapped A/B and X/Y by hand to work around the macOS issue
(#181), select **Input > Face buttons > By position (Nintendo)** or **Automatic**
once after updating. The old workaround appears as **By label (Xbox)**; saved
manual bindings are preserved because that preset may be intentional or shared
with another controller. A connected Nintendo pad with that exact manual pattern
logs a reminder. Other custom bindings are kept.

## Generic HID gamepads on macOS

The macOS app also reads the recognised Steam Input virtual HID device through IOKit, which
GameController.framework does not surface. Unknown physical joysticks, flight sticks and
DirectInput pads are ignored because their axes and buttons need a device-specific mapping. That is what lets a Steam Controller work:
launched from Steam, Steam Input presents it as a virtual pad ("GamePad-1", with the
Xbox 360 vendor/product IDs 045E:028E) that GameController ignores.

- Launch from Steam so Steam Input keeps translating the controller. The IOKit fallback
  requires a software device with the IDs 045E:028E named "GamePad-<n>" (or
  "Microsoft GamePad-<n>"), so a second virtual pad or one renumbered after a reconnect
  also works; other HID devices are ignored. Each ignored device gets one `[input]` log
  line with its name, manufacturer, vendor/product IDs, whether it is virtual, and why.
- It maps as the standard Xbox layout with Xbox labels, so **Automatic** resolves to
  **By label (Xbox)**; Controls remap, dead zone and range, and camera invert apply.
- Pads GameController handles are excluded using its `supportsHIDDevice` query, as are
  synthetic GameController devices. Steam's virtual pad is recognised before that query,
  because GameController claims its Xbox 360 IDs without ever surfacing the pad. This avoids duplicate input and incorrect generic
  button numbering on supported physical pads.
- With one Steam Controller and one recognised Steam virtual pad, the virtual source takes
  over after reporting input. Other GameController pads remain usable. Ambiguous multiple-pad
  setups retain their physical sources rather than guessing a pairing. Disconnecting the
  virtual pad restores physical input; a newly connected virtual pad starts inactive.
- GameController remains available for motion and haptics. A generic HID pad itself supplies
  neither. Controller details shows its HID type and vendor/product IDs.

## Input diagnostics

For a reproducible controller report, these optional environment variables log
the packets written for the game:

- `WWHD_VPAD_TRACE=path`: GamePad reads.
- `WWHD_KPAD_TRACE=path`: Pro Controller reads on channel 0.

Each line contains `logic_step repeat hold trigger release lx ly rx ry`.
Button fields are hexadecimal; sticks are signed decimal values, with positive Y
pointing up. `repeat=1` identifies an interpolation/repeated input sample. The
existing four-column `WWHD_PAD_TRACE` format is unchanged.

D-pad down is `00000100` in VPAD and `00004000` in the Pro Controller's extended
button fields. In Pro Controller mode, the GamePad remains connected for its
screen and touch, but its buttons and sticks are idle. Read the KPAD trace for
controller input in that mode.

The game-free `sdl_input` test drives virtual Xbox and Switch Pro gamepads through
SDL polling and the configured bindings. `pad_delivery` checks the actual VPAD
and KPAD writers, including direction bits, press/release edges, both sticks,
interpolation repeats and fresh analog samples. Neither test reads game data or a save, or uses a physical controller. These
checks do not replace testing a particular physical device and its driver.

Controls → Controller → **Skip controller selection** is on by default. At the title screen it chooses the
configured Wii U GamePad or Pro Controller through the game's normal selection path; turn it off
to choose manually. Unavailable options and controller-disconnect prompts remain interactive.

## App shortcuts and extra buttons

Open **Settings → Shortcuts** to change app actions. **Settings** shows Home as its default
controller button (ignored in Steam's Gaming Mode, see
[Steam's menus in Gaming Mode](#steams-menus-in-gaming-mode-steam-deck)). You can replace it with another
button or a hold-and-press combination.
The key, alternate key and controller binding are saved together. Esc (or F1) opens Settings.
With a captured mouse, the first Esc frees the mouse and a second one opens Settings. Inside
Settings, Esc closes it when you are not recording an input. If you already changed the
Settings key, your choice is kept; if you move Settings away from Esc, Esc still frees the mouse.

Select a controller field, then tap a button or hold one button and press another. During
recording, L/R, Select and Home are captured without switching tabs or closing the menu.
Capture/Share, rear paddles, touchpad clicks and other extra buttons can be assigned in both
Controls and Shortcuts; they start unbound. Extra buttons without a standard name appear by
number. Availability depends on the controller and its driver.

Right-click a binding to clear it. Controller users can focus it and press the button mapped
to X; keyboard users can press Delete or Backspace. The right mouse button remains assignable
while a field is recording. A combination takes only its two buttons, and only while both
are held. A single-button shortcut takes that button while held.

**Switch first-person aiming** (group Controls) switches First-person aiming
between Right stick (HD) and Left stick (classic) and shows which one is on
(see First-person aiming above). Like picture-in-picture, the performance
overlay, mute and volume, it starts unbound. L3 suits it: the game itself does
not use the left stick click, and while L3 is held as a shortcut it reaches
neither the game nor a mod bound to it (for example the move-speed boost, which
holds L3 by default: bind one of them elsewhere).

**Show HUD** (group Screen (HUD), #453) brings every element the HUD fades
have hidden (hearts, rupees, magic meter, button icons) back for 5 seconds;
see Minimal HUD in the README. It starts unbound. The right-stick click is not
a good choice: the game uses R3 for first person, and while a shortcut's button
is held it does not reach the game. D-pad Down suits it, since the game does not
use it while Link plays, as do Capture/Share, a rear paddle or a hold-and-press
combination.

**Mark a spot (editor test mode)** (group General, F9) is for mod makers: in the
world editor's test mode it saves a mark of the spot the game shows, with a
one-line note, for an AI client to fix (docs/mod-editor.md, Marks). Elsewhere it
does nothing. It can get a controller button or combination here too.
