# Button prompts

Choose a button style in **Controls → Prompts → Button prompts**. The setting works with the GameCube
controller layout, other controller layouts and custom button bindings.

| Style | What you see |
| --- | --- |
| **Automatic** | Prompts that match what you play with: the keyboard and mouse keycaps after you press a bound key or mouse button, the connected controller's style after a controller press. A recognized GameCube adapter uses the GameCube style. |
| **Original** | The game's usual buttons and colours. |
| **Nintendo** | The game's letters with A on the right, B at the bottom, X on top and Y on the left, in the colours you choose. |
| **Xbox** | Xbox-style letters and colours. |
| **PlayStation** | Cross, circle, square and triangle. |
| **GameCube** | A large teal A in a see-through ring, a small red-orange B, lavender X and Y, a purple Z bar, curved grey L/R, a yellow C-stick and a Start button. |
| **Keyboard / mouse** | The assigned keyboard or mouse inputs on HUD, item-menu and dialog face/shoulder prompts. |

**Face buttons** is a separate setting. It chooses which controller buttons perform the game's
A, B, X and Y actions. **Button prompts** chooses how those actions look on screen. You can use
GameCube prompts with any controller or binding. Putting **Jump anywhere**, the moon jump or
**Slow walk** on a face button does not change the prompts: they keep the chosen style and layout,
and the moved action's own prompt stays on that button, so it names the button that now carries
that input. This holds while one face button carries one of them. When two game actions have left
the faces (each of those inputs has a face button of its own, or one of them moves to another face
button), the original icons are used.

**Nintendo** is for pads and handhelds whose buttons are printed the Nintendo way, such as the Retroid
Pocket 5. It looks like Original, with the buttons in colour: choose *GameCube* under **Face button colours**
for a green A, a red B and grey X and Y, *Xbox* for green, red, blue and yellow, or *Off* for white buttons.
Automatic never picks it; choose it yourself. The prompts name the button to press when **Face buttons** fits
how your device reports its buttons:

- *By position* is right for pads that report where a button sits: Switch pads, and handhelds set to an
  Xbox layout in their own system settings.
- *By label* is right for handhelds that report the printed letter, as has been reported for Retroid handhelds in
  their "Retro" layout.

To check, press the button printed A during play. If it swings the sword (what the game shows on B), switch
to the other one. With your own (*custom*) face bindings the prompts read your buttons by position, so set a
handheld that reports printed letters to its Xbox layout first.

The GameCube style arranges the HUD buttons like a GameCube controller and spaces them like the
GameCube release's HUD: A is large, in a see-through ring, B is down-left, X is to the right of A, Y
is above A, Z (the R item button) sits between Y and X just outside A's ring, and the R plate sits
up and to the right with its action word across its left half. A keeps its ring where only A and B
show (file select, menus) or A alone, as on the GameCube. X and Y are lavender beans on dark discs,
with their letter on the side toward A. The letters come from the game's own HUD font, leaning like
the GameCube's. An action, its item and its word stay together when they move. The GameCube artwork
replaces the original button plates. A is drawn first, so the other buttons and their items lie over
its ring; B, X, Y and Z (R item) stay behind their item picture, as the original plates and the Xbox
and PlayStation looks do, so an equipped item is never covered (#669). The shoulder plate outside
the item buttons is drawn in front of the cluster. Action words keep the game's white with a blue
outline, as on the GameCube. Button icons inside message text use the GameCube's compact text badges
instead, as that release did: a mint A (a star for the parry prompt's, which is a mint star on the HUD too), a red B, grey X and Y beans, grey L and R squares, a lilac
Z, a yellow C-stick and a grey Start, each with a black outline and a black letter.
Other prompts, including the item menu, use the HUD buttons; outside the gameplay cluster the Z bar
lies level instead of tilted. The item menu's OK and Back prompts stay close together to fit its Wii
U layout, and the item ring keeps its existing layout.

**Face button colours** controls the button pictures: *Xbox* (green A, red B, blue X, yellow Y),
*GameCube* (the same letters and layout in the GameCube controller's colours: green A, red B, grey X and Y)
or *Off* (the game's white buttons, still in the chosen look's places). The choice is for the Xbox and Nintendo looks:
the PlayStation shapes keep their own colours with Xbox and GameCube (no pad has GameCube-coloured
shapes, and the settings say so), and the GameCube look always has its own colours.
**Coloured face button text** controls
the colours of action words such as “Roll” and “Attack” with the Xbox, Nintendo and PlayStation looks.
Turn the text option off to keep the game's usual word colours. Original and GameCube prompts
always keep the game's usual colours.

**Shoulder names** can follow the prompt style automatically or use Nintendo, numbered or Xbox
labels. Automatic gives L, R, ZL and ZR with Nintendo prompts and L, R and Z with GameCube prompts. Your
choices are saved.

## Where to change it

Open **Controls → Prompts** in Settings, then choose **Button prompts**. On macOS, the same choice
is available in the Controls window. Changes apply to messages and the HUD as well as menus.

## Keyboard and mouse bindings

Choose **Controls → Prompts → Button prompts → Keyboard / mouse** to replace A/B/X/Y and
L/R/ZL/ZR prompts in the HUD, item menu and dialog text with keycaps. Native
Plus/Minus and individual D-pad/stick direction icons show their mapped keys too.
Labelled left/right-stick and D-pad icons show the four directional keys in a cross.
The unlabelled stick glyph retains its native artwork because it does not identify a stick.
**Automatic** shows the same keycaps while you play with the keyboard and mouse (#731): a press of a
key or mouse button bound to a game action switches to them, a controller press (a button, a trigger,
or a stick pushed past half way) switches back. Keys that are not game bindings (the settings key,
screenshot, save states), mouse camera movement and a resting or drifting stick never switch. After a
switch the other device needs a fresh press, at the earliest 0.4 s later, so using both at once does
not make the prompts flicker. Before the first press the controller style is shown. Choose
**Keyboard / mouse** to keep the keycaps whatever you press. The first assigned
keyboard/mouse slot supplies the caption, with the second used if the first is empty.
Bindings update immediately. `M1`–`M5` identify mouse buttons and `Wh+`/`Wh-` the wheel;
`None` means the action has no keyboard or mouse binding. Key names use the same
physical-key identities as Controls. The game font supplies all lettering.

Keyboard prompts take priority over the item ring's A1/A2/A3 captions. Controller
colour/placement settings remain saved and apply again when a controller style is chosen.
Mouse camera, Direct right-stick camera and First-person shortcut now live in Controls,
along with camera speed and mouse sensitivity. Existing saved settings still apply.
The existing first-person mouse-wheel behavior is retained.

If the game font cannot supply a caption, that keycap shows a question mark (or a
crossed keycap if the question mark is also missing), and the runtime logs the font
and first unavailable caption. Other bindings still render. Text that would exceed
the game's eight texture batches retains its native icons until its contents or
bindings change; it does not rebuild every frame.
