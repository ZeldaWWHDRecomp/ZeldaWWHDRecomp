# World editor (preview)

**Preview.** The world editor builds and changes mod content inside the running game: place game actors,
your own models and enemies, move and turn them with handles in the picture, import models, write
dialogue and what happens after it, warp around, play your quest as Link without touching your own save,
and export the finished package.

It works with mods that use [actors and scenes](mod-sdk-v3.md) (placed game actors and your own models),
scenes and quests ([SDK v2](mod-sdk-v2.md)). The examples
[sdk-v3-windfall](../examples/guest-mods/sdk-v3-windfall/manifest.json) and
[sdk-v3-creature](../examples/guest-mods/sdk-v3-creature/manifest.json) are good packages to try it on, or
[start a new mod](#starting-a-new-mod) of your own in the editor.

## Starting it

Start the game with `--editor`, for example from a terminal (`wwhd --editor`, on Windows `wwhd.exe --editor`)
or from a shortcut with that option added. The program in the release folder passes it on to the game, so this
works too:

- Windows: `"Wind Waker HD.exe" --editor`
- macOS: `open "Wind Waker HD.app" --args --editor`
- Linux: `./wind-waker-hd --editor`

A normal start has no editor at all: nothing that players see.

The game program (`bin/wwhd`, on Windows `bin\wwhd.exe`, in the game's data folder) can be started from
any folder: it finds its data folder from its own location and works there, as when the launcher starts
it. `--game`, `--save` and `WWHD_` settings with relative paths still mean the folder you started it in;
`--data-dir <folder>` names the data folder explicitly.

The game starts as usual: the title screen, then your file. As soon as Link is in the world, the
**editor view** begins: the camera flies freely, Link stands still, and the editor's own panels are over
the picture. The settings menu still opens with Esc (or F1) and has an **Editor** tab with the same
panels for quick changes. While you place a new actor, drag a handle or connect two quest steps, the first
Esc cancels that instead (as the first Esc frees a captured mouse); Esc with nothing to cancel opens
Settings.

## Starting a new mod

Press **New mod…** next to the mod list in the toolbar (or in the Editor tab of Settings). Fill in:

- **Id**: the mod's short name for the game and the mod manager, for example `harbor-quest`. Lower-case
  letters, digits, `-`, `_` and `.`; it can't be changed later and no other mod may use it.
- **Name**: what players see in the mod manager, for example "Harbor quest".
- **Author** (optional): you.

Press **Create**. If something is wrong (the id is taken, or has a character that isn't allowed), the
form says so under the fields and nothing is created. Otherwise the editor:

- makes a new, empty package for the mod in the mod manager's mods folder (only its `manifest.json`),
- turns it on in your current mod profile, so it also loads the next time you start the game,
- and opens it: everything you add (actors, models, quests, scenes, letters, charts and items) goes into it.

Nothing else changes: no other mod, no game file and no save. The new mod uses the Story Notebook, like
every mod with actors or quests; the game installs it with the story system.

Your work is in the package once you press **Save…**. After that it is a package like any other: export it
under **Export** to share it. Creating a mod is not an Undo step. To get rid of a mod you don't want, turn
it off in **Settings > Mods** and press **Remove** there (a mod the game has loaded since needs a restart
first).

## What it changes, and what it never changes

- It changes **only the mod you open**, in that mod's own folder: its `manifest.json` (only when you press
  **Save…** and confirm) and, when you import a model or an item's icon, the file it copies into the
  mod's `models` or `icons` folder.
- **New mod…** adds a new package folder of its own and turns that mod on; it never replaces a package.
- It never changes the game's files, your save, or another mod. An export never includes game files.
- Every change is checked by the same rules the mod manager uses. A change that breaks a rule is refused
  with the reason, and nothing changes.
- Every change can be undone (**Undo** / **Redo**), including a removed actor and a revert to the saved
  package.
- Removing an actor and replacing or reverting files ask for a confirmation first.
- Saving writes the manifest with its fields in alphabetical order and two-space indentation. The content
  is the same; only the order of the fields can differ from a hand-written file.

## The editor view

| | |
| --- | --- |
| **Toolbar** | the open mod, **New mod…**, Undo, Redo, Check, Save…, Revert…, **Add**, Move / Turn, grid and angle snapping, **Play**, Play from Link, Restore at Stop, Test mode, which panels show (also **Quests**, **Scenes**, **Flags** and **Search**), and **Reset layout** |
| **Outliner** | the open mod's actors, models, scenes and quests, its letters, charts and items (**Story**), and the warp destinations |
| **Inspector** | the selected actor: place, properties, its route, dialogue and actions |
| **Problems & export** | the check's problem list, and the export |
| **Camera & test** | reload the room, test mode, test states |
| **Status bar** | the stage and room, the camera's position and speed, Link's position, the last result, and the quest step the game is at ("Lighthouse quest: step 3 of 6") |
| **Quests** | the open mod's quests as a graph to edit, or as a list, with the step and transition inspector |
| **Scenes** | the open mod's scenes: the steps, the timeline, the step inspector, what starts the scene, its native version, and previews in the game |
| **Flags** | the open mod's flags and their values in the game |
| **Search** | everything of the open mod by name or text |

The panels are docked: the toolbar along the top, the Outliner at the left, the Inspector (with Flags and
Search as tabs) at the right, and Quests, Scenes, Problems & export, Camera & test and Log as tabs along the bottom;
the picture stays free in the middle. Drag a panel by its tab (or title) to another edge, onto another
panel to make them tabs of one place, or into the picture to let it float on its own; drag the borders
between panels to resize them. The layout is remembered. **Reset layout** in the toolbar puts every panel
back in its default place.

To select more than one actor, hold Ctrl (Cmd on a Mac) or Shift while clicking labels in the picture or
names in the Outliner. Dragging the handle then moves them all (one Undo step). **Ctrl+C** copies the
selected actors and **Ctrl+V** pastes them where the camera looks, with ids and flags of their own; that
also works in another room or on another island.

In the picture, every actor of the open mod has a label. Click a label to select the actor (or pick it in
the Outliner; a double click there flies the camera to it). The selected actor shows its collision
cylinder and handles: drag them to move it, or to turn it with **Turn** chosen in the toolbar. With grid
or angle snapping on, it moves in steps of 10, 50 or 100 units and turns in steps of 15, 45 or 90
degrees. While you drag, the actor moves with the handle in the game, smoothly and in place (all
selected actors when you move a group). Letting go is one change (one Undo step, one entry in the Log),
and Esc during the drag puts everything back. When you let go, the editor checks the actor in the game:
it keeps the one that moved when it stands where the package now says; switches, doors and chests (they
have solid ground the game builds when they are created) and an actor that wandered off are created
again at their new place instead. Actors that change only after a restart (see below) stay where they
are while you drag; the status bar says so, and letting go keeps the new place in the package as
before.

| Keyboard / mouse | Controller | |
| --- | --- | --- |
| W A S D | left stick | fly forward, back and sideways |
| E / Q | R / L | up / down |
| right mouse button held, arrow keys | right stick | look around |
| Shift / C | ZL / ZR | faster / slower while held |
| mouse wheel | | change the speed |
| click | | select an actor, or place the chosen new one |
| Esc | | cancel placing, a handle drag or a quest connection; with nothing to cancel: Settings |
| Ctrl+Z / Ctrl+Y (Cmd on a Mac) | | undo / redo |
| Ctrl+D | | duplicate the selected actor |
| Ctrl / Shift + click | | select more than one actor |
| Ctrl+C / Ctrl+V | | copy the selected actors / paste them where the camera looks (in the Quests window: the selected step; in the Scenes window: the selected steps) |
| F | | fly to the selected actor |
| Tab | View button | Play / Stop |

(These are the default keys; the camera follows your own key and button mapping.) While you type into a
field, the camera does not move.

## Placing new actors

Press **Add** and choose what to place, then click into the picture: the actor stands on the ground where
you clicked (the game's own collision decides where the ground is; a placed island ground or another world
object is ground too). On the sea, a click on open water places at the sea's surface. Hold Shift while clicking to place
more of the same; **Stop placing** in the toolbar or Esc ends it.

- **Game actors:** sign, resident, chest. **Resident** opens a list of who it is: one of the game's
  villagers (the man from the bar, the windmill keeper, the lookout sailor, a seated man, the three
  Goron merchants and more; the list is in [Actors and scenes](mod-sdk-v3.md)). A placed resident's **Type** in the Inspector
  changes it; the resident is then created again in its room.
- **Props:** pot, barrel, crate.
- **Switches:** switch, door (it opens with one of the mod's switches).
- **Enemies:** ChuChu (green, red, blue, yellow or black), Bokoblin (with a stick, a shield or a machete),
  Moblin, Keese (or a Fire Keese), Miniblin, Peahat (or a Seahat), Darknut (with a shield, a helmet, or the Mighty Darknut), Rat hole (rats,
  bomb rats or both), Boko Baba, Bubble (red or blue), Octorok, Stalfos, Redead,
  Mothula (on the ground or winged), Morth, Magtail, Poe, Armos, Armos Knight, Kargaroc, Wizzrobe, Warship, Gyorgs (one to five), Floormaster, Big Octo (a target only). The Inspector's **Variant** changes a placed one, and **Sets switch when defeated**
  picks one of the mod's switches to set once every enemy naming it is defeated.
- **Your models:** one of the mod's models (static or skinned), your own enemy (a skinned model with
  flinch, stun, death and idle clips), a prop Link can carry. A static model with collision of its own (a
  `<name>_col` mesh, see [World objects](world-objects.md#author-collision-in-the-glb)) is added as a
  static world object standing on that collision, so Link walks on it; without one it gets a small solid
  cylinder at its origin.
- **Game objects:** the game's own palm trees, trees, tables and more, and island buildings (see below).

Each new actor gets the flags it needs, named after it (for example `sign-read`, `pot-broken`,
`guard-defeated`). In the Inspector, **To Link**, **To camera** and **Snap to ground** move the selected
actor, **Duplicate** places a copy next to it with flags of its own, and **Remove…** takes it out (after
a confirmation; Undo brings it back).

### Game objects

**Add > Game objects** lists the game's own objects you can place: palm trees and other trees, tables, a shelf,
lamps, plants, a nest, flags, a sea lookout tower, grass and flowers, torches, flames, fire jets, lava bubbles,
bomb flowers, rocks, boulders and blocks and a trader's stall (docs/mod-sdk-v3.md, "The game's own objects"). Type in the search field or pick a
category, then click an object and click into the picture. An object your game files don't have is
greyed out with "not available in your game files". The first game object adds
`"requires": {"game_objects": 1}` to the manifest for you.

Grass, flowers and small trees appear at once too, but when you remove or move them they go only
when the room loads again: the status bar says so; **Reload room** (Camera & test) enters the room
again. A placed game object appears in the game at once. In the Inspector you choose its **Variant** (for
the table: table, stool, or a stool Link walks through), its **Turn** and, where the object allows
it, its **Scale**. Each change makes the object again in its place (one undo step). A game object
has no flags, drops or dialogue.

**Buildings** in the same list are the islands' own houses, towers and shelters
(docs/mod-sdk-v3.md, "Island buildings"); **Island parts** are smaller pieces of other islands made the
same way (Dragon Roost's shrine, torii, walkways and sea rocks, Windfall's windmill cap, shipwrecks); **Islands** are
the ground of islands, bare (Diamond Steppe and Mother & Child with their water), always at the sea's level: click the open sea where it goes, and it stays at
sea level when you move it (docs/mod-sdk-v3.md, "Island grounds"). Houses, villagers, enemies and other actors can be
placed on an island ground like on any island. The first time a mod places one, the editor makes it from
your game files: the list says "(preparing...)" and the building appears in the picture a moment
later, when it is ready. A building turns about the vertical axis only and keeps its size; it has no variants. While
a building (or any world object) is selected or dragged, its footprint shows in the picture: green where it may stand, red
with what is in the way (a villager, a villager route, a chest, a door, a cutscene area...) where it
may not, with a grid on its base. The label names the first thing ("In the way: a door of the island (and 2
more)"); hover it to see them all, with the game's own names, and when a single small thing is in the way it
says how far to move. What is in the way is drawn in the picture: a ring around a door, chest, villager or
start point, a line along a villager's route. You can place it anywhere: on a red spot it is kept (and saved)
as a see-through outline but isn't in the game; drag it until the grid turns green and it appears. The status
bar, Check and export say which placements aren't in the game yet. If your game files can't make it, the list
shows the reason.

### Routes: actors that walk

A resident that walks (the old man on the bench `uo1`, the man from the bar `uo2`, the well-dressed man
`uo3`, the windmill keeper `um1` or the young man `um2`) and an actor with one of your skinned models can
walk a route. Select it; the Inspector's **Route** section has:

- **Add point at Link** and **Add point at camera**: a new point on the ground there (after the selected
  point, or at the end). A resident starts where it stands, so its position is the route's start; to move
  the start, move the resident.
- The points, numbered as the picture shows them. Click one to select it: its handle in the picture moves
  it (letting go is one change). **Up**, **Down** and **Remove point** change the order or take it out;
  every change is one Undo step.
- **Speed** in game units per second. A resident walks at its own pace unless you set one (from half to
  twice its own pace). **Mode**: once (it stops at the end), loop (back to the start and round again) or
  back and forth. **Strolling pauses**: now and then it stands for a moment, as the game's own walkers do.
- For your models: the **Walk** and **Idle** clips and **Look at Link** (it turns its head bone to Link).
  A resident walks with its own walk and stands with its own idle; it stops and looks at Link when he is
  close in front of it, turns on the spot at corners and talks as usual, so its **Look at Link** is
  always on.

In the picture the selected actor's route shows as a green line with numbered points. The editor checks
the ground under every segment with the game's collision: a segment over no ground, a drop or a step too
high (a wall) is drawn red, and the Inspector says where. A walking resident's state in the game shows
under its route: walking, skipped a blocked point, stopped (blocked, or it left the ground of its route)
or finished. Route changes go to the game at once: the actor keeps walking, on the new route. Adding the
first point or removing the route creates a resident again in its room.

Residents that have no walking animation of their own (the women on the steps and the pier, the young
women, the sailors) and the seated villager can't walk a route; the Inspector says so.

### Paths: lines and areas in a room

A wall cannon is placed with a new firing area in front of it (a square of 1600 units, its id the
cannon's with `-area`), or on an area the mod has (`add_actor` `options.path`). A Wizzrobe summoner is placed with its path and that path's next path (its summon points, `<id>-route`
and `<id>-route-spots`); `set_path` `next` changes which path follows another. An actor that uses one of the mod's room paths (see "Room paths" in the SDK) has a **Path** section in
the Inspector: the mod's paths in its room to choose from, **New area in front** (a square area in front
of it, which it then uses), **Area (closed)**, the points (click one to select it, then drag its handle
in the picture), **Remove point** and **Add point at Link** / **at camera**. In the picture every path
of the mod on this stage shows as a thin blue line with its id; the selected actor's path is drawn
thicker with its numbered points. Path changes go to the game at once: an actor on the path uses the
changed points straight away. A path an actor uses can't be removed; the refusal names the actor.

### What shows at once, and what after a restart

Signs, residents, chests, pots, barrels and crates, switches and doors, ChuChus, Bokoblins, Moblins,
Keese, Miniblins, Peahats, Darknuts, Boko Babas, Bubbles and Octoroks, and actors with your models appear, change and disappear in the game at once, in the room you are
in. Their drops and broken or defeated flags count from then on, as they do after a start. A change to
one of them (another place, other drops, another flag) creates it again in the game.

These wait until the game starts again (the change is in the package; save it first):

- your own enemies and carried props, and a pot, barrel or crate with a texture of its own;
- the actors of a mod that had no actors at start-up;
- switching an actor between a game actor and one of your models, or between a pot, switch, door or
  enemy and another kind.

The status bar says which actors wait for a restart. A new kind of enemy loads its models from the game
when it first appears, so it may take a moment to show. **Reload room** (Camera & test) enters the room
again; it helps when an actor could not be created, for example a model over the room's memory budget.

## Models

Outliner → **Models** lists the mod's models and the actors that use them. To add one, choose a `.glb`
file (**Choose…**, or type its path). The editor checks it at once and says what it found or which limit
it breaks:

| | static model | skinned model |
| --- | --- | --- |
| file | glTF 2.0 binary (`.glb`), up to 64 MB | the same |
| mesh | one mesh, plain triangles in up to 32 primitives, up to 8192 triangles and 4096 vertices | the same, every primitive skinned by one skin |
| material | up to 16 materials, each with an embedded PNG base colour on UV0 (opaque or `MASK` cut-out), up to 512 × 512 pixels each and 1 MiB for all textures | the same |
| bones | none | 1 to 32, unit scale, one connected hierarchy |
| clips | none | up to 8, each up to 900 frames, distinct lower-case names |

A file over the vertex, triangle or texture limits but within those of a detailed model (24,576 vertices, 16,384
triangles, textures up to 2048 × 2048 and 23 MiB compressed) is accepted as one: the model gets `"detail": "high"`
([Detailed models](mod-sdk-v3.md#detailed-models)).

**Import into the package** copies the file into the mod's `models` folder and adds the model. The editor
prepares it for the game while you work; when the status bar says it is ready, actors can use it without
a restart.

### What the import fixes for you

A model straight from Blender often breaks one of the limits above in a way the editor can repair. The
check lists what the import will change, and the import changes it in the copy it puts into the package
(your own file stays as it is) and says so in the status bar:

- **Several mesh objects** (Blender's `name.001` copies, a model made of parts): merged into one model,
  each object's own position, rotation and scale applied. A mesh object named `<name>_col`, or one whose
  materials are all `col_*` surfaces, stays collision.
- **Faces that aren't plain triangles**: triangle strips and fans become triangles. Loose edges and loose
  vertices (lines and points) are left out; the game draws faces only.
- **Vertex colours, a second UV map, tangents**: left out. The model draws with its positions, normals and
  first UV map. A mesh without normals gets flat ones.
- **Normals pointing into the model** (against the way its faces are wound, as after flipping faces in
  Blender): kept, since they may be meant so, but said, because the model is then lit from the wrong side
  and looks dark where the light falls. In Blender: Edit Mode, select all, Mesh → Normals → Recalculate
  Outside, and export again.
- **Blended transparency** (`alphaMode` `BLEND`) is kept: the game draws it as its own soft glows (see
  mod-sdk-v3, "Soft glows, beams and light spots"). For cut-out leaves and fences use Blender's Alpha Clip
  (`MASK`), which writes depth.
- **Textures**: a JPEG, a 16-bit or palette PNG is converted to a plain PNG; a texture over 512 pixels, or
  of a size the game can't take (width a multiple of 64, height of 8), is scaled to the nearest size it
  takes; when all textures of the model together are over 1 MiB, the largest are halved until they fit.
  A file of up to 64 MB can be imported this way. The import makes a standard model; to keep larger textures, copy a
  file that fits a detailed model into the package as it is.
- Normal, occlusion, emissive and metal/roughness textures and optional glTF extensions (specular, IOR)
  are left out.

What it can't repair is said as it is: a visible face without a material or without a base colour texture,
shape keys, a required extension (Draco compression, WebP or KTX2 textures), more than 16 materials or
more than 4096 vertices and 8192 triangles. A file that already fits is kept byte for byte.

These Blender export settings (File → Export → glTF 2.0) give a file that needs no fixing: Format **glTF
Binary (.glb)**; Include: **Selected Objects** (or Visible Objects) so nothing else goes along; Transform:
**+Y Up**; Data → Mesh: **Apply Modifiers**, **UVs** and **Normals** on, **Tangents** off, vertex colours off
(Blender 4.2 and later: Use Vertex Color **None**), **Loose Edges** and **Loose Points**
off; Material: **Export**, Images **Automatic** or **PNG**; Shape Keys, Skinning and Animation off (on for an
animated model); Compression off.

### Models made on an island export

A model you build in Blender next to one of the game's islands (from `export_glb`, see [Export the game's
islands](world-objects.md#export-the-games-islands-for-reference)) keeps the export's coordinates: its
geometry lies far from its own origin, where the island's square has its centre. Added with **Your model**
at Link or the camera, such a model is placed at the origin of the room Link is in (a sea square's centre at
sea level, a stage's own origin), unturned, so it stands exactly where you modelled it; the status bar says
so and where its middle is. Its handle is that origin: move or turn it as a whole. Placed at a position you
give, it keeps the position and the note says where it is drawn. **Focus** on it frames the model, not its
origin. [Build next to a game island](world-objects.md#build-next-to-a-game-island) has the whole round trip.

**Collision.** Give the model a second mesh object named `<name>_col` (for example `windfall_ext_col`), a
simpler copy of what Link should walk on and bump into, with materials named `col_grass`, `col_stone`,
`col_wood` and so on ([the list](world-objects.md#author-collision-in-the-glb)). **Your model** then adds it
as a static world object standing on that collision: Link walks on it, its walls stop him, the ship runs
into it. Without a `_col` mesh it gets only a small solid cylinder at its origin. A world object keeps clear
of the island's own things (villagers and their routes, start points, doors); if your part covers one, it
says *can't stand here* with what is in the way, and the game leaves it out until it is moved or the model
leaves that spot free. Moving it to a clear spot (or moving what was in the way) puts it into the game at
once, also when it was left out when the game started.

### Using the game's own materials

A model can draw its surfaces with the game's own materials, Windfall's grass, Dragon Roost's rock, instead
of pictures of its own. It then looks exactly like the island next to it: the game's full-size textures,
its light through the day and its vertex-colour shading. A copy of the game's texture in your own material
doesn't: your own materials are lit as objects are (a barrel, a sign), at the texture's full brightness, so
they look brighter and flatter than the island's ground beside them.

**In the editor.** Outliner → **Models** → **Import a model (.glb)**:

1. Choose your `.glb` and tick **Use the game's materials (kit)**. The **Room** is the one Link stands in
   (for example *Windfall Island (sea 11)*); pick another from the list (type to filter) for another room's
   materials.
2. The room's materials are listed with their textures' names. Name each surface's material in Blender
   exactly as one of them (**Copy names** puts the list on the clipboard; Blender's `.001` suffix is ignored)
   and delete its Image Texture node, or keep it for Blender's preview: the import removes the picture of a
   game material by itself and says so ("Removed 2 preview textures from kit materials ..."), since a game
   material draws the game's own texture and a package never contains the game's pictures. Materials with
   pictures of your own (a new sign) keep their Image Texture; one model can mix both.
3. **Your model's materials** then shows what each of your materials becomes: green, a game material; blue,
   its own texture; red, a material without a texture that the room doesn't have. Rename a red one in
   Blender, or keep your own name and pick the game material it stands for in the list next to it (the
   import's name mapping). **Import into the package** waits until no material is red.
4. After the import the dialog lists which materials draw with the game's textures and which keep their
   own. The model is built from your game files, and Link can stand on its `_col` mesh as above.

To see the room's materials in Blender, export the room as a reference: `export_glb {"stage": "sea",
"room": 11}` writes it (here Windfall) as a GLB whose materials carry the game's names. Optionally add a
colour attribute (vertex colours, exported as `COLOR_0`) to shade your model as the game's ground is
(darker at the foot of cliffs); white draws at full brightness.

**With a tool client (MCP).** `list_kit_materials {"stage": "sea", "room": 11}` lists the room's materials
with their textures; `check_model {"file": "...", "kit": {"stage": "sea", "room": 11}}` says which of your
model's materials are the room's (`kit_report`); `import_model {"file": "...", "kit": {"stage": "sea",
"room": 11}}` imports it, with `"materials": {"my_grass": "<the game material>"}` to map your own names.
A material without a texture that is none of the room's is refused with the room's names. Game materials (the
room's names, the `materials` mapping, an `export_glb` material, or an image named after one of the room's
textures) lose their textures at the import: `fixes` and the note say how many, `preview_textures_removed`
names them (`check_model` says the same before). Replace from file, Watch file and `reload_model` do the same.

The details, limits and the costs are in [Game materials](world-objects.md#game-materials) and [Game materials on
your own sea models](world-objects.md#game-materials-on-your-own-sea-models).

### Replacing, watching and removing a model

Each model in Outliner → **Models** has three actions:

- **Replace from file…** imports a new version of the model under the same name (for example after you
  changed it in Blender). Every placement that uses it keeps its place and shows the new version as soon as
  it is prepared (the status bar says so), its own `_col` collision included. The new file is fixed and
  checked as an import is; a model with game materials keeps its room and its name mapping. When placements
  stand on the model's collision, the new file needs its `_col` mesh too, and a model that placements use
  stays static or animated as it was (import a new model to change that). The version before is kept as
  `models/.previous/<file>` in the package (hidden, never exported); Replace isn't an undo step, so replace
  again with the older file to go back.
- **Watch file** (off by default): while it is on, saving the file again (for example exporting from
  Blender over it) replaces the model by itself. The editor waits until the file has stayed the same for a
  second and is a whole `.glb` (one still being written is left alone), then replaces it once per change.
  It watches the file the model was imported or last replaced from in this editor session, and it is off
  again after a restart.
- **Remove** takes the model out of the mod. When placements use it, the confirmation lists them and offers
  **Remove those too** (the model and those placements go together) or **Cancel**; a model that an item
  holds (its held model) can't be removed until the item has another one. Removing is one undo step:
  **Undo** brings the model, its placements and its file back. The file waits in `models/.removed`
  (hidden, never exported).

With a tool client: `replace_model {"model": "windfall_ext", "file": "..."}`, `watch_model {"model":
"windfall_ext", "on": true}` and `remove_model {"model": "windfall_ext", "actors": true, "confirm": true}`;
`list_model_files` says where each model came from, whether it is watched and what uses it. The game asks
you before a tool client replaces a model or starts watching its file.

### When a model doesn't show

The status bar, and **Check** (as a warning), say why:

- *could not be prepared: …*: the model couldn't be converted on this computer, with the converter's
  reason. A restart prepares it the same way and fails again, so fix the cause (the reason names it) and
  import the file again.
- *is being prepared*: it appears by itself when it is ready.
- *can't stand here*: a world object in the way of something of the island; [Limits and
  placement](world-objects.md#limits-and-placement) lists what counts.
- *was modelled away from its origin*: it is drawn where the note says, not at its handle (above).

## Water: ponds, rivers and waterfalls

**Add → Water → Pond, River or Waterfall** (or the toolbar's **Water**) opens the Water window and starts
drawing: each click on the ground in the picture adds a point (Esc stops drawing; **Add points** goes on).
The points show in the picture, numbered; click one to select it and drag its handle to move it.

- **Pond:** click the shore's points in order round the pond (3 to 48). The water shows as a light fill at
  its level with a line down to each picked point; the blue handle in the middle moves the level up and
  down (or type it under **Level**; until you choose one it is the pond's **Depth** above the lowest ground along
  its shore, so Link can swim in it and its banks rise as a low mound round it). Set its
  **Depth** (the floor below the water), **Banks above the water** (how high its rim rises above the water
  before it slopes down to the ground), **Foam at the shore** and the **Floor colour** (used where your game
  files don't give the island's own ground texture). The outline's corners are rounded off.
  **Lava** makes it a lava pool instead: Fire Mountain's moving lava at the level, where Link burns as on
  the game's lava, with a rock floor and banks (see [Lava](world-objects.md#lava)). A lava pool has no foam,
  and it may stand higher than the square's island, for example in Fire Mountain's crater.
- **River:** click its middle from where it starts to where it flows (2 to 32 points): the order is the flow,
  and white arrows along the band show it (**Reverse flow** turns it round). It follows the ground and steps
  down where the ground drops; set its **Width**, its **Depth** (the water above its bed where Link swims)
  and, per section, **shallow** (water to wade through, shown in a lighter colour).
- **Waterfall:** click the two ends of the edge the water falls over; it falls to the lower side (or choose a
  side) down to the ground below. A river with a step has **Waterfall here** next to each step when you edit
  it: the waterfall then fills the step across the river's width.

Until it is made, the water shows in the picture as a light fill (a river's band in two colours: deep and
shallow water); once it is made the game's own water shows, and **Apply** after a change shows the new
water as soon as the game has prepared it (a few seconds).

The window checks the drawing as it changes and lists what is wrong in red (warnings in yellow): an
outline that crosses itself, too few or too many points, a pond whose water is above the highest ground of
its sea square (the game doesn't find water there; see [Water](world-objects.md#water)), too many
triangles for the water surface or the collision, a mod that would have more than 32 models (a body of water
takes two), and what it would be in the way of: the island's people and their routes, doors, chests, event
areas and other mods' objects (its floor and banks may meet the island's ground, and the ground of your mod's own
objects it lies on, such as an island ground or a terrace: of those only what rises through the water counts). The outline turns red in
the picture with the first error next to it. **Create** (one Undo step) is possible once nothing is red.

What it makes: two models in the package's `models/water/` folder (the water's ground, banks and
collision; the water surface, drawn with the game's own water from your game files: an island's calm
shallows with wave lines and coast foam for a pond, Forest Haven's streams and falls for a river and a
waterfall), and a static world object that uses them, placed like any other: move, turn, copy and remove it as
usual (removing it takes its two models along). The game prepares the models while you work; the water
appears when the status bar says they are ready. Selecting it shows **Water** in the Inspector: **Edit
shape…** loads its points and settings into the Water window, where **Apply** builds it again where it
stands (one Undo step; Undo brings the earlier models back). The generated files are the same on every
computer for the same drawing.

The banks are natural ones: a rim a little above the water, then a slope down to where it meets the island's
ground, painted with the island's own grass, sand or rock there (read from your game files when the models
are prepared). The island's ground can't be lowered, so water deep enough to swim in sits on top of it: a
pond on a slope gets a grassy mound round it on the downhill side. See
[Bodies of water made with the editor](world-objects.md#bodies-of-water-made-with-the-editor).

Bodies of water are made on the sea's islands (the `sea` stage). The same works through the commands
`check_water`, `add_pond`, `add_river`, `add_waterfall`, `edit_water` and `get_water` (below).

## Calm water

Select a static object on the sea (an island's ground) and tick **Calm water → Still sea around it** in
the Inspector: the waves die down as Link comes near, as at the game's own islands, so the boat can land
at a low pier (see [Calm water](world-objects.md#calm-water)). Set the **Radius** (still water inside),
the **fade** (how far out the waves are back in full; the game's islands use 12800) and the **Centre**
(from the object, for a landing at one side of the island). Each change is one Undo step. The zone shows in
the picture at the sea's level, drawn like a pond of the water tool: the still water filled in blue with
its outline, and a dashed ring where the waves are back in full; the selected object's zone is the bright
one. The same works with `set_world_object` (or `set_actor`) and `calm_water`; `null` removes it.

## Dialogue and actions

For signs, residents, chests and your own models, the Inspector has:

- **Dialogue:** up to three lines. **Preview in the game** shows them in the game's own message box, as
  players will see them; **Close preview** hides it.
- **Flag:** set when the actor was talked to or opened.
- **Chest holds** (chests only): a green, blue, yellow, red, purple, orange or silver rupee, a piece of
  heart, a heart container, or one of your items (an orange rupee when nothing is chosen). Link gets it
  with the game's item-get pose when he opens the chest; an item with **hold_up** shows your model.
  `set_actor` with `parameters` (`{"item": "rupee_red"}`, `{"item": "item:crystal"}`) does the same.
- **After the dialogue:** a list of actions: give or take one of the mod's items, set a quest step, set or
  clear a flag, start a scene. **Apply actions** checks and keeps them.

Pots, barrels, crates, enemies and your own enemies have **Drops** (up to eight of the mod's items) and
their broken or defeated flag.

## Quests

**Quests** (toolbar) opens the quest editor. A quest is a graph: **Start** on the left, one box per step,
**End** on the right, and arrows for what moves the quest on.

- **A step's box** shows its number and place name, its goal (what the notebook says to do next), its
  place on the sea chart, and small marks for its conditions and rewards (T a resident's talk, R a reward,
  E game progress it needs, t a time of day, C a chart to find, S a line of the King of Red Lions). Hover
  over a mark to read it.
- **An arrow** says what moves the quest on: the quest's letter being read, talking to an actor (reading a
  sign, opening a chest), using one of the mod's items, a scene ending, or a resident's talk, which
  finishes the quest (End). Its label shows **[if]** when it has conditions and **[+]** when it hands
  something out. When a step leads to two different steps, a yellow dot marks the branch.
- **Add a step** with the toolbar's **Add step**, or right-click into the graph and choose **Add step here**.
  Right-click a step for **Start at this step**, **Edit text**, **Duplicate**, **Add a step after it**,
  **Copy** and **Remove…**. A double click on a step edits its goal in place (Enter keeps it).
- **Connect two steps:** drag from a step's right-hand dot to another step (or from Start: "any time"),
  then choose the actor that moves the quest on (Esc drops the connection). The actor is then there only while the quest is at the
  first step, and talking to it (reading it, opening it) sets the second. Steps only go forward, so an
  arrow always points to a later step. A quest ends with a step's resident talk (**Talk** in the
  Inspector), or with an actor's or a scene's action that finishes it (`quest_done`, set in the actor's
  actions or talks). An actor with several talks shows one arrow per talk that moves the quest on, each
  with its own conditions (also flags and other quests); change those under **Conditions and talks** in
  the actor's Inspector.
- **Click an arrow** to see and change it: the item Link must carry and the time of day it needs, or
  remove it (also with Delete). Its actor's dialogue and other actions are in the actor's Inspector.
- **Drag a step's box** to arrange the graph; **Arrange all** (right-click) lays it out again. The places
  are kept in the mod's own `editor/quest-layout.json` when you save: the game never reads that file and
  the mod manager ignores it.
- **The Inspector** beside the graph edits the selected step: its goal, its place name, its place on the
  sea chart (from Link's place, the camera's, or a destination of the warp list; the sea chart only knows
  places at sea), its time of day, its transitions, its resident talk, and Earlier / Later / Duplicate /
  Remove. With nothing selected it edits the quest: its title, what the notebook says before step 1, its
  reward text, and whether the notebook shows it.
- **List** (instead of Graph) shows the steps as a compact table; the arrows move a step earlier or later.
  Moving or inserting steps gives them new numbers, and every actor and item that names them follows.
- Every change is one command: Undo and Redo work for all of them, arranging the graph included.

Problems show on the steps themselves: a red mark (hover over it to read them) and a red frame on a step
nothing leads to.

### A quest talk for one of the game's villagers

The game's own townspeople that quests can name (the NPC catalogue, for example the lighthouse keeper on
Windfall) have a teal name label in the picture while they are near. They are not part of your mod, so
you can't move or change them, but you can give them a line for your quest: hover over the label to see
who it is, then click it. **Add a quest talk for this villager…** offers:

- **New quest…**: a new quest (its title) whose first step is this villager's talk;
- **New step of a quest**: a new last step of one of your quests, with the talk;
- **A step of a quest**: the talk for a step you already have (one it had is replaced).

Write what the villager says (one message box) and press **Add the talk**. It is one change (one Undo
step), and the quest editor opens at that step, where you can change the line, add conditions or what the
talk hands out. While that step is the quest's current one, talking to the villager gives your line once
and finishes the quest (see Talking to residents in the [SDK v2 guide](mod-sdk-v2.md)); at any other time
the villager talks as in the game.

**The villager itself is never changed:** its own dialogue, its quests and the game's save flags stay as
they are. Your mod only adds a talk that the port plays while your step is current.

The talk works in the game at once, like every quest change (see [Story changes while the game
runs](#story-changes-while-the-game-runs)); change its line and the villager says the new one in the next
talk, remove it (or Undo) and the villager talks as in the game again. Save the package to keep it.
Something has to bring the quest to that step: its letter, an actor's action, an item, or, while testing,
**Start at this step**. The villager may first say a short greeting of its own; your line follows in
the same talk.

## Testing a quest step by step

- **Start at this step** (right-click a step, or its Inspector) turns test mode on, sets the quest to that
  step, sets the flags and gives the items the earlier steps would have (along the shortest way there,
  through the earlier steps), warps Link in front of the actor that moves the quest on (or to the step's
  place), and plays from there. It only changes this mod's own quest step, flags and items: never the
  game's own progress, events or save, and never another mod's.
- **While playing,** the status bar (and the small bar at the top) says where the quest is, for example
  "Lighthouse quest: step 2 of 3", and changes as you play. With **Show while playing** on in the Quests
  window, the graph stays over the game: the step the game is at has a yellow frame and "now", the steps
  before it say "done".
- **Flags** (toolbar) lists the open mod's flags (signs read, chests opened, switches, flag actions, broken
  props and defeated enemies), who uses each, and their values in the game. In test mode you can switch a
  flag on or off to try a later part of the quest; broken and defeated only show.
- Change the quest while you test: the game takes each change at the next calm moment (see [Story
  changes while the game runs](#story-changes-while-the-game-runs)), so there is no need to restart.

## Letters, charts and items

The Outliner's **Story** tab (also **Story** in the settings' Editor tab) holds the mod's letters on their
own, its treasure charts and its items, one tab each. Each tab lists them; click one to edit it, and the
form below adds a new one. Every change is one command, so Undo and Redo work for all of them.

- **Letters** are letters on their own: no quest and no notebook entry. Any Rito postbox hands them out
  while your mod is on (once Link has the Delivery Bag); once Link has read one, he gets what it encloses,
  once. Give it a sender (one line, the signature) and a text (about ten lines of 40 characters), and tick
  the charts and items it encloses. A letter can also wait: for a quest step, a done quest or one of
  your flags (`when`), and then some days of the game's calendar (`after_days`), for example a thank-you
  letter two days after the quest is done (set them in **JSON** or with `set_letter`; `advance_days`
  moves the calendar on in test mode). A letter that starts a quest is the quest's own letter (the quest's
  Inspector), not one of these. Up to 8 per mod.
- **Charts** are treasure charts. While Link owns one, the MAP screen's chart list shows it with an X at
  its place; salvaging the treasure there opens its chest. **Add with the X at Link** (or **at the
  camera**) puts the X where Link or the fly camera is on the Great Sea; **X at Link** / **X at the camera**
  moves it later. Choose what the chest holds: one of your items, a game item (purple, orange or silver
  rupee, a piece of heart, a heart container) or, by default, an orange rupee. A letter, a resident's talk,
  an actor's dialogue or a scene's end (**After the dialogue**: give `chart:<id>`) or a quest's reward
  gives the chart; a quest step's **find** or a scene's **salvage** trigger uses it. Up to 8 per mod.
- **Items** are kept in the Delivery Bag's extra pages. When Link gets one, its name and description show
  with the game's small get jingle. An item needs an icon: **Choose...** picks a `.png` (best 128 x 128
  with transparency, at most 2048 x 2048), which is copied into the package's `icons` folder. **How many
  Link can carry** is 1 to 254. **Use** says what using it on X, Y or R does: show its Info box, open the
  story notebook, move one of your quests to a step, or tell your mod's code; without a use it stays in
  the bag. With a model of your own as its held model and **hold_up** on (in **JSON**, or `set_item`), Link
  holds the model up over his head with the game's get message when he gets it, as he does with the
  game's items. Actors give or take items in their actions (**After the dialogue**), enemies and props drop
  them, and letters and charts can hold them. Up to 32 per mod.

Under each entry, **Used by** lists everything that names it. A chart or item that is still used can't be
removed: change or remove those first (**Remove…** says so). **JSON** shows the whole entry to edit by hand
(a field you take out is removed). Letters and charts change in the game at once, as quests do; of an item,
its name, description, how many, use and icon do, and a new item works at once (up to eight per start),
while a removed item, its held model and **hold_up** wait for a restart (see [Story changes while the game runs](#story-changes-while-the-game-runs)).

## Story changes while the game runs

Quests (their steps, places, conditions and texts), quest talks (also those for the game's villagers),
the quests' letters, letters on their own and charts change in the running game. Every change, and every
Undo and Redo, hands the open mod's new story to the game, which takes it at the next calm moment: at once
in the editor view, and while playing as soon as no talk, letter, message, menu, scene or stage change is
running (a talk that is running ends as it began). The status bar says when the game took it ("Story of
... updated in the game") or what it waits for. Only the open mod's story changes: other mods and the
game's own villagers, dialogue and quests stay as they are. A villager whose talk you remove talks as in
the game again. Save the package to keep your changes: the next start reads the package.

These wait for a restart (save, then start the game again); the status bar names them after the change:

- a removed item, and an item's held model and **hold_up**; its name, description, how many, use and icon
  change at once. A new item works at once too (its icon in the Delivery Bag, on the buttons and over Link's
  head when he gets it): the editor starts the game with eight spare icon places, so up to eight items can be
  added per start; the ninth waits for a restart. The Story tab says **Takes effect after a restart** next to
  an item whose change waits, with **Restart and return here**: the editor saves the changed packages, the
  game starts again and, once you choose your Quest Log on the title screen, Link is back where he was (in
  Play or test mode as before; a portable state, so enemies and running scenes start fresh);
- a removed chart: the chart list keeps it until a restart. A new or changed chart shows in the chart
  list at once; its treasure's salvage point is set up when Link enters the sea room, so it follows
  there after **Reload room** or the next visit;
- what the game did not run at start-up: the King of Red Lions' lines when no quest had one, items when
  the Story Notebook package was off (with it on, the editor starts the item and chest hooks even when no mod
  has items, so a chest that holds a new item appears at once), a chart's treasure when no mod had a chart, and all of the story when the Story
  Notebook package was not on;
- scenes (see [Scenes](#scenes)).

**Progress stays as it is.** A change never writes to the Quest Log: the step each quest is at, done
quests, quest flags, the letters Link got and the charts and items he has stay. A quest's progress is its
step number: editing a step keeps its number; adding, moving or removing steps gives the later steps new
numbers (every actor, item and letter that names them follows), and a Quest Log is then at the step
that has its number now, exactly as after a restart. When that is not the step it was at, the status bar
says so ("quest lamp is at step 3, which is step 4 now", or "which was removed"). A step number that no
step has any more shows no next step and no talk until something moves the quest on (in test mode,
**Start at this step**) or the step comes back (Undo). A removed quest or letter keeps its records in the
save, so Undo brings it back where it was.

**Save files and save states hold progress, never the story.** A save file, a full save state and the
editor's test states play with the story as the editor has it now, whenever they were made: a state taken
before an edit comes back with its old progress under the new quests, as a save of an earlier version of
a mod does after an update. Nothing of an older story comes back with it.

Without `--editor` none of this runs.

## Scenes

**Scenes** (toolbar) opens the scene editor: the scene at the top (**New scene…**, **Duplicate scene**,
**Remove scene…**; **Undo** brings a removed scene back), and below it three parts.

- **The steps** of the scene, in order. Steps that only one answer of a choice reaches are indented and
  say which choice and answer lead there. **Add step** adds one after the selected step (before the end):
  camera, camera path, a camera that follows an actor, say, choice, move, face, walk, animation, wait,
  fade, sound, music, particle, demo or end. New steps come with values that fit: a camera takes the fly
  camera's view, a say step the first resident, a walk two points by the actor. The arrows move a step,
  **Duplicate step** copies it, **Remove step** takes it out (not while another step leads to it); the
  buttons wrap onto a second line when the panel is narrow. Right-click a step for the same, or press
  **Delete** to remove the selected step.
- **The timeline**: each step as a bar on a time axis (60 frames a second), the way the scene plays when
  every choice takes its default answer; camera keys are small diamonds. Click or drag on the ruler to put
  the cursor at a time: with **Camera follows the cursor** on, the fly camera shows the scene's camera
  there, so you see each moment of a camera path from where it is seen. Drag a bar's end to make the step
  longer or shorter, or a key's diamond to change the time from the key before it. Each drag is one
  change (one Undo step). Ctrl and the mouse wheel zoom; **Fit** shows the whole scene.
- **The inspector** of the selected step: its id and the step it goes on to, its duration, and what the
  step needs:
  - **camera**: **View from the fly camera** takes the camera's view; **Pan to the fly camera's view**
    makes the camera move there while the step lasts; **Add a key** turns it into a camera path;
  - **camera path**: its keys, each with **from camera** and its time to the next key, and the easing
    (linear or smooth). **Add a key from the fly camera** adds the view after the selected key;
  - **say** and **choice**: who speaks and the text (lines separated by " / "); a choice's two answers,
    the step each leads to, and which answer the cursor starts on;
  - **move**, **face** and **particle**: the place, from where the camera looks or from Link;
  - **walk**: the speed and the points. Select a point to move it with the handle in the picture;
    **Add where the camera looks** and **Add at Link** add points;
  - **Fields (JSON)** shows the step as the package writes it, to change any field.

### Demo steps on the timeline

A **demo** step (Add step, then **demo**) plays keyframe tracks through the game's own cutscene system
(see "Demo steps" in [the SDK reference](mod-sdk-v3.md)). With a demo step selected, the timeline shows
its lanes under the step bars, on the demo's own frames (30 a second; the ruler stays in scene time):

- **Camera**: `eye`, `target`, `fovy` and `roll`, each key a diamond.
- **Each actor**: its `position`, `rotation` and `scale` keys, then a row of its **clips** as blocks
  (from their frame to the next clip), and for Link his **modes** the same way.
- **Events**: messages as points with their text, sounds, particles, attach and detach markers, and the
  time and weather keys.

Click a key to select it; drag it to another frame; **Delete** removes it. **Add key** on a lane adds a key
at the cursor: for the camera from the fly camera's view, for an actor where the selected key's handle is
or at Link (an actor's first position key goes to Link). The inspector shows the selected key's value, the lane's curve (linear, smooth, bspline,
step) and the selected event's fields. Every change is one Undo step.

**Actors** of the demo: under **Add an actor**, **What it is** picks the kind (the **(?)** says what each
one is):

- **game actor**: search the list by name (for example "helmaroc", "pig" or "pot"): characters, the mod
  catalogue's residents and game objects with readable names, then every other actor of the game by its
  own short name;
- **Link**: nothing more to choose;
- **model**: one of the game's object archives, then one of its models;
- **mod character**: one of the mod's placed actors.

**Name in this demo** is the id that keys and events use; the editor suggests one from the choice
("helmaroc", "link", ...), and you can change it. After **Add actor**, put the cursor on a time, select
the actor's position lane and press **Add key**.

**Add an event at the cursor**: choose the kind, then fill it in with its own controls. **sounds**: search
the game's sound effects by name and listen with **Play**, and pick the actor it comes from;
**particles**: search the particles, pick the actor and one of its joints (or the demo's origin);
**messages**: the text; **time**: the hour; **weather**: how much rain; **attach** / **detach**: the
carried actor, the one that carries it, its joint and **Blend** (frames to move it onto the joint smoothly); **clips**: an animation of the actor's archive (or
another archive, the game's cutscene archives `DemoNN` included), for a mod character one of its model's
clips, with **Play once** (it holds its last pose; otherwise it repeats); **modes**: one of Link's demo
modes (**clip**: one of his demo animations, with **Play once**, **His face too** when the cutscene has his
face animations, and **Blend**, the frames from his previous pose). **Advanced** shows the event as JSON, for fields the controls
don't cover. Names of sounds and particles come from the decompilation's source code; a sound or particle
without a name can still be entered by its number in Advanced.

With a demo step selected, the cursor reads as its time and the demo's own frame (for example "cursor 4.00s · demo frame 120"); new keys and events go to that frame. Moving the cursor previews the demo at that frame without starting it: with **Camera follows the cursor**
on, the fly camera shows the demo camera, and in the picture each actor appears as a marker at its place,
its position track as a curve with its keys as points. The selected position key has a handle to drag in
the picture.

What the game would refuse (a key past the end, rain above 1, an actor an attachment needs) is refused
when you make the change, with the reason in the status line; a step that is wrong already (for example
after editing its JSON) shows the reason in red above its lanes. What the game plays but the demo camera
would not show is named in yellow above the lanes, and in the status line when the scene plays: an actor
whose position keys never come into the camera's view, or Link without a position key (he then stays
where he stands).

**Camera key** (at the top) is the quickest way to film a scene: fly to a view, press it, fly on, press it
again. The first press adds a camera step; with that step selected, each further press adds a key to its
path.

In the picture, the shown scene's cameras appear as small boxes with a line where they look (the
selected step's in yellow), camera paths as lines from key to key, walking paths as green lines with
their points, and the camera at the timeline's cursor in orange.

**Scene: what starts it, native version** (under the timeline):

- **What starts it**: talking to an actor (reading a sign, opening a chest), a quest step, entering the
  room, entering an area around where Link is (with its radius), or salvaging a chart; none: only an
  actor's or another scene's action starts it.
- **The native version**: a scene of two placed uo2 residents that turn to places (face steps), a camera
  that holds a view and moves to another (camera steps), and waits can also play as the game's own event.
  **Make it from the steps** writes that version from the steps; the panel says whether it would play,
  and why not (for example a say step, which only the steps can play). The steps stay: they play wherever
  the native version can't.

**Play scene** plays the scene in the game, from the editor's view. Test mode turns on, the editor hides
but for a small bar with **Skip** (as Plus / Start does: the end's actions don't run) and **Stop / back to
editor**. When the scene ends, the world goes back to how it was before (Link, the actors, the progress
and the mod's flags), and the editor's view returns. **Play step** plays only the selected step, or the
steps from the selected one to the one selected with Shift, as a short scene of its own. An edited scene
plays its steps; its native version plays once the package is saved and the game starts again.

Scenes take effect for players after a restart: **Save…**, then start the game again. Ctrl+C and Ctrl+V in the Scenes window copy the selected steps and paste them after the selected
step, also into another scene; whole scenes are copied with the command `copy`.

## Search

**Search** (toolbar) finds the open mod's actors, quests and steps, scenes (also by their steps' text),
letters, charts, items and flags by their id or text. Searching for a chart or an item (`old-map`,
`item:lamp`) also finds what uses it: the actors that give, take, need or drop it, the quests and steps
that name it, the scenes its salvage starts, the letters and charts that hold it. Clicking a result selects that actor (and flies the camera to it), or
opens that quest step or scene step.

## Checking and exporting

**Check** (toolbar) checks every actor, model, scene, quest, letter, chart and item as the mod manager
does (and that each item's icon is a PNG in the package) and lists the problems in **Problems & export**,
each with what it is about. Clicking a problem selects that actor, flies the camera to it and marks the
field in the Inspector; for a letter, chart or item it opens it in the **Story** tab.

For quests it also warns (in yellow) about steps nothing leads to, steps nothing moves on from, steps
without a place on the sea chart, arrows that point backwards, items a condition needs that nothing in
the package gives, and flag actions on a prop's or enemy's own flag. These warnings don't stop saving or
exporting. Clicking one opens that step in the quest editor.

**Export…** checks the package and writes it into a new or empty folder: the manifest and the mod's own
files (models, textures, assets). Files in the game's own formats are never exported; if the package
holds any, the export says which and stops.

## Play and Stop

**Play** (or Tab, or the controller's View button) hides the editor and you play as Link, from the
camera's place (**Play**) or from where Link stands (**from Link**). Test mode turns on, so saving in the
game writes the test save, never your own. A small **Stop / back to editor** button stays at the top.

**Stop** (or Tab again) returns to the editor view with the camera where it was. With **Restore at Stop**
on (the default), the world goes back to how it was when you pressed Play: Link's place, the progress
and the mod's flags.

Over MCP the same holds for `stop`, and for `focus`, which stops Play to show its place: with `play`'s
`restore` (the default) everything that happened while playing is undone, the stage's switches, the defeated
enemies, a searchlight's catch and the hour with it. Their replies say so. Take a play test's screenshots and
readings (`screenshot`, `read_state`, the log) while it plays, or start it with `"restore": false` to keep the
result. `set_stage_switch` with Play stopped changes the switch, but gates, doors and shots answer only once
Play resumes (its reply says so).

A `warp` while a stage is loading (right after `rebuild_stage` or another warp) or while a game event runs (a
gate's shot) is refused with what is going on and `"retry_after_frames"`: ask again after that many frames, or
once `read_state` shows no `busy`.

## Warp, camera and test mode

- **Warp** (Outliner): the open mod's actors (Link lands in front of them) and its quest steps' places,
  all 49 squares of the Great Sea, and every stage and room of the game, read from your game files.
  **Back to last position** returns to where Link was before the last warp. The editor view comes back
  at the destination.
- **Test mode** (toolbar or Camera & test) protects your progress while you try your quest:
  - while it is on, saving in the game writes a separate test save, never your own;
  - **Reset this mod's quest…** erases the open mod's quest progress and flags from the loaded game, its
    letters, and the charts and items Link got from it, so you can play the quest from the start. Other
    mods and the game's own progress and items are not touched;
  - **Save test 1–3** / **Load test 1–3** keep test states: the game's progress, Link's place and the
    open mod's flags;
  - turning test mode off takes you back to your progress and place from before the test.

### Marks: point at what should change

While you play your mod in test mode (or in Play), press **F9** (**Mark a spot** in Settings > Controls, where it
can also get a controller button), or on the GamePad hold a finger still for a second in the picture's top right
corner. A one-line box asks what should change ("the wall has a gap here", "this rock floats"); **OK** saves a
**mark**: your note, the stage and room, Link's place and heading, the camera's eye, target and field of view, the
TV picture as it was when you pressed the key, the time, this build and the versions of the enabled mods. The game
says "Mark 3 saved". Cancel keeps nothing. Outside test mode the key does nothing but say so.

Marks belong to the open mod but stay out of its package: `Data/<mod>/editor-marks/` in the mod manager's folder,
`marks.json` and one `mark-<id>.png` each. An AI client (MCP) works through them:

- `list_marks` (`open: true` only those not done yet) and `get_mark {id}`: everything above, with the picture's full
  path to look at;
- `view_mark {id}` puts the editor's camera at the mark's exact view (eye, target, field of view) for a `screenshot`
  before and after the fix (Link has to be on the mark's stage: warp there first);
- `resolve_mark {id, note}` marks it done with what was changed (it stays in the list);
- `wait_marks {after, seconds}` waits until someone adds a mark newer than `after` and returns the new ones: an AI
  watching the session sees each mark as it is made. `add_mark {note}` makes a mark from MCP, of what the game shows.

Each mark also keeps the **world** it was made in: the time of day and date, the weather (the game's rain and
its colour state), the stage's switches (the stage's memory, the dungeon bits and the rooms' zone switches) and the
save's event bits, exactly as the game holds them.

**Checking marks again** (`check_marks`, optionally `ids` and `background: false`): for each mark on the stage the
game has loaded, the editor sets the mark's world (time, weather, switches, events), puts the camera at the mark's
view (the fly camera, HUD hidden; Link waits), takes a picture and compares it with the mark's **accepted** picture,
or with the find when it has none. Afterwards the player's world and camera are exactly as before. You see the camera
visit each mark for a second or two. Per mark the result has:

- `state`: `unchanged` or `changed` for a resolved mark (`score` above 0.04 is changed: 0 is the same picture, 1
  the opposite), `open` for one not resolved yet;
- `now` (the picture) and `sheet` (find | accepted | now side by side), under `editor-marks/checks/<time>/`.

Its `summary` reads "2 unchanged, 1 changed, 1 open, … checked in the background game, … on other stages (not
checked)". Marks of other stages go to a **background game**: the same build and mod files, hidden and muted, with
its own save, data and settings in `editor-marks/background/` (the player's save is copied, never written). It
warps to each mark, sets its world, takes the picture the same way and writes the results there; `check_results
{job}` reads them (the job is in `check_marks`'s answer). The background game stays up 5 minutes after its last
check for more (`set_mark_checks {keep_minutes}`), then quits.

`accept_mark_view {id}` takes the mark's latest check picture as its accepted one: after a fix meant to change the
view, later checks compare with it. `set_mark_checks {after_reload: true}` runs `check_marks` after each room reload
and stage rebuild (its summary goes to the log).

A mark's switches go back only on the stage they were made on, and actors already in the room keep what they did
with the switches when they were made (reload the room to see a switch's effect). The world does not stop during a
check: what moves (water, people) can make a picture differ a little, which the score allows for.

### The background game for agents

An AI client can work in a game of its own while you play: `background_game {action: "start"}` starts (or reuses)
the background game, the same game as for checking marks: hidden and muted, the same build and mod files, its own
save, data and settings (your save is copied, never written; its folder is `editor-marks/background` of the open
mod). It has an **MCP interface of its own** on a port near 47800 with a token of its own. `start` returns a
`claim`; call `background_game {action: "status", claim}` until `ready` is true: then it carries `url`, `port` and
`token`. Connect to that URL, and every editor command works there, as in your game: `warp_to`, `set_time`,
`set_stage_switch`, `view_mark`, `read_state`, `screenshot`, `refresh`, and these for pictures:

- `open_view {eye, target, fovy?, w?, h?}` gives a view id; `set_view {id, eye?, target?, fovy?}` moves it;
- `snapshot_view {id}` takes its picture (the editor's camera goes there and back) and answers the PNG's path;
- `close_view {id}`.

Your game and its picture do not change while the agent works there. One agent at a time holds the claim (each call
with it renews it for `seconds`, 300 by default); only that agent gets the port and token, and another agent's
`start` is refused until the claim runs out or is stopped. The background game stays up while an agent is
connected and `keep_minutes` after its last call (`set_mark_checks`), or until `background_game {action: "stop",
claim}`. Opening a mod whose marks are on other stages starts it ahead (a warm start), so checks and agents find it
up: its first start takes about a minute, a check while it runs about 10 seconds.

#### How to test the background game (Windows too)

**Camera & test > Test the background game** (MCP `test_background_game`) starts the background game fresh, sends it
to where Link is for one picture and quits it. Each step goes with its time to
`editor-marks/background/test-report.txt` in the open mod's data folder (and to the Log): the game's command line,
its folder, sharing the mod manager folder (on Windows directory junctions, no administrator rights needed), its Data
(on Windows hard links, a copy across drives: the report says how many files and MiB), the shader caches, the
player's progress, starting it (Windows: `CreateProcessW`, below normal priority), its boot until it is ready, the
picture, and its quit. The first FAILED line says what went wrong; send the report (and `background/wwhd.log`) with a
bug report. Where the background game cannot start, check_marks counts the marks of other stages as "on other stages
(not checked)" and says why.

Marks have no undo; resolving one again replaces its note.

Preview and Play report a completed restore only after the load finishes. If it is refused, the
status line and log show **The world could not be restored: …**, followed by the reason.
Test-state commands use portable states by default. Use `"kind":"full"` with `save_state` and
`load_state` for a full snapshot in the editor's test folder; it stays separate from regular player
state slots and the portable file for that test slot. A queued `load_state` returns a `state_load`
request ID with `pending:true`. Poll `read_state.state_load` for `pending:false`, `ok` and `reason`.

- **Log** shows the last commands the editor ran, with their parameters and results.

## Stages

The **Stages** tab builds new caves and dungeons from your own room models: a new stage from a `.glb`,
Rebuild, Warp in, Check, and placing spawns, exits, doors, chests, enemies and the puzzle kit (crystal and floor
switches, torches, ANDs, area switches, fire, lava flames, lights, wired by switch names), the game's props (statues,
flags, furniture, crates, jars, ice) and ambient effects (snow, dust motes, fireflies) where Link stands. See
[Mod stages](mod-stages.md#editor), and [Building a dungeon with an AI assistant](mod-stages-ai.md) for the
same with Claude and Blender.
It also places gates that open on a switch with the game's camera shot (shutters, the big gate, drop ladders, rising
stairs, the light bridge; [Gates and camera shots](mod-stages.md#gates-and-camera-shots)).

## Using Claude or another MCP client

Claude Code, Claude Desktop (or any other program that speaks MCP, the Model Context Protocol) can work the editor for you:
warp around, place and move actors, write their dialogue, check the package and look at the result
through screenshots. It uses the same commands as the editor's panels, so everything it does is checked,
can be undone and shows in the editor's **Log**.

### Turning it on

1. Start the game with `--editor --mcp`: Claude / MCP access is on from the start. (With `--editor` alone it is
   off; turn it on in **Settings → Editor → Claude / MCP** with **Claude / MCP access**. `--mcp` without
   `--editor` does nothing but say in the game's log that it needs `--editor`.)
2. Open **Settings → Editor → Claude / MCP**.
3. Press **Copy command** and run the copied line in a terminal. For Claude Code it looks like this:

   ```sh
   claude mcp add --transport http wwhd-editor http://127.0.0.1:47615/mcp --header "Authorization: Bearer <token>"
   ```

4. Start Claude Code and ask, for example: "Warp to the lantern sign, put a new sign next to Link and let
   it say hello."

The token is a long random password. It is made the first time you turn access on and then kept: it is saved
in the game's settings file, so the command (or the Claude Desktop config below) keeps working after a restart
and you add the server only once. **New token** next to it replaces it: the old one stops working at once, and
you copy the command or the config again. Other MCP clients need the address
(`http://127.0.0.1:<port>/mcp`, "Streamable HTTP") and the header `Authorization: Bearer <token>`; both are
shown in the same place, each with a **Copy** button. The port is 47615 unless another program uses it (the
game then takes the next free one, and the copied command and config say which).

### Claude Desktop

The Claude desktop app starts its MCP servers as programs, so it reaches the game through the small
[mcp-remote](https://www.npmjs.com/package/mcp-remote) bridge, which needs [Node.js](https://nodejs.org/) 18
or newer.

1. Start the game with `--editor --mcp` and open **Settings → Editor → Claude / MCP**.
2. Press **Copy config for Claude Desktop**.
3. In Claude Desktop open **Settings → Developer → Edit Config**. This opens `claude_desktop_config.json`
   (macOS: `~/Library/Application Support/Claude/`, Windows: `%APPDATA%\Claude\`). Paste the copied text
   as the whole file, or, if it has other servers already, add the `"wwhd-editor"` entry to its
   `"mcpServers"`:

   ```json
   {
     "mcpServers": {
       "wwhd-editor": {
         "command": "npx",
         "args": ["-y", "mcp-remote", "http://127.0.0.1:47615/mcp", "--transport", "http-only", "--header", "Authorization:${WWHD_EDITOR_AUTH}"],
         "env": {"WWHD_EDITOR_AUTH": "Bearer <token>"}
       }
     }
   }
   ```

4. Quit Claude Desktop completely and start it again. The editor's tools appear under its connectors.

The header is written as `Authorization:${WWHD_EDITOR_AUTH}` with the token in `env` on purpose: Claude
Desktop on Windows doesn't quote arguments with spaces, and the token stays out of the list of running
programs. Because the token is kept, this config keeps working across restarts until you press **New
token**.

The editor's status bar shows **MCP: off**, **MCP: on, port N** or **MCP: connected**.

### What it can do

- Every command in the [list below](#commands), with the same parameters.
- `screenshot`: a picture of the game as you see it (`screen`: `tv` or `gamepad`), without the editor's
  panels, at most 1280 pixels wide.
- `read_state`: where Link is, the camera, test mode, unsaved changes, and the open mod's quest steps and
  flags.

### Allow / Deny

Some commands remove or replace things, or write outside the open mod: `new_mod`, `remove_actor`, `remove_letter`, `remove_chart`, `remove_item`,
`revert_package`, `save_package`, `export_package`, `reset_quest`, `load_state`, `remove_model`, and `import_model` when it
replaces a file (`replace_model` and turning `watch_model` on ask without `"confirm"`). The client
must ask for them with `"confirm": true`, and then the game asks **you**: a window "Claude wants to: …"
with **Allow**, **Allow for this session** and **Deny**. Nothing happens until you press one of the Allow
buttons; without an answer within two minutes the request is refused. **Allow for this session** allows that
kind of command (for example every `remove_actor`) without asking again until you close the game; it is never
saved, and the next start asks again. A file outside the open mod is always asked for, each path on its own,
with Allow and Deny only. Undo works for these changes as in the editor.

### Safety rules

- Only programs on your own computer can connect (the game listens on 127.0.0.1 only), and only with
  the token. Web pages cannot use it.
- It exists only when the game was started with `--editor` and you turned it on (or started it with
  `--editor --mcp`). It is not available on Android.
- The token is saved in the game's settings file (so a client's setup survives restarts). Anyone who can read
  your settings file can use it while the game runs with access on; **New token** revokes it at once.
- Files: the client can read files inside the open mod's package and files you picked yourself in the
  editor (**Choose…** under Import or Export, or for an item's icon). For any other file (a model to
  import, an icon to copy in) the game asks you first and shows the full path.
- Exports over MCP go only into the `editor-exports` folder of the game's user data (the panel shows
  where), or into a folder you picked under **Export**. Nothing is ever written anywhere else, and game files are never
  included.
- Every call shows in the editor's **Log**, marked **[MCP]**, with its parameters and its result. The
  token never appears there, in the game's log or in crash reports.
- There is no permanent "allow everything": **Allow for this session** lasts until the game closes, because
  that window guards deleting and overwriting things.

## Frame rates

The editor and its camera work at 30 fps and with 40/60/120/240 fps interpolation. The camera
moves at the same speed in every mode.

## Commands

Everything the editor does is a command with named parameters and a JSON result. Claude and other MCP
clients use exactly these commands (see [Using Claude or another MCP client](#using-claude-or-another-mcp-client)). For scripted tests, `WWHD_EDITOR=1` starts a run in the editor mode, like
`--editor`, and `WWHD_EDITOR_SCRIPT` runs commands at given frames: `frame {"command": "...", "params": {...}}`
separated by `;`, or `@file` with one such line per row. Results go to the log.

A script that plays as Link needs these:

- **`play` after every warp.** A warp brings the editor view back at the destination: Link takes no input until
  `{"command": "play", "params": {"from": "link"}}` hands him the controls again (give it about 200 frames after
  the warp, once he has arrived), or the warp has `"play": true`, which does it once he is there.
- **The stick is camera-relative** (`WWHD_STICK=from-to:x:y`, as a player's): after a warp the camera is behind
  Link, so `0:1` walks the way he faces. Holding L (Z-targeting) does not lock on in a scripted run; turn Link with
  the warp's `angle` instead.
- `read_state` gives Link's place and his hearts (`link.life` and `link.max_life`, in quarter hearts): the evidence
  of a fall or a hit.
- Commands that change the game (`set_stage_switch`, `reset_stage_save`) run at once from a script: the script runs
  on the game thread.
- **Playing a build through from MCP** (a client has no controller): `press` holds the game's buttons and the left
  stick for some frames (60 a second), as a player would, including on the title screen and in its file select
  (`A` through them) and at a message or a choice (`A`; `up`/`down` then `A`). `touch` puts a finger on the
  GamePad's screen at a point of the GamePad screenshot (`screenshot` with `screen: gamepad`, 854 x 480) for some
  frames: the GamePad's chart, its item buttons, a mod's GamePad page. `walk_to` walks Link to a point with
  the stick, steered every step from his place and the camera's heading; `read_state.walk` says `walking`,
  `arrived` or `stopped` and why (a wall, a gap, out of time). `give_item` gives an item the game's own way
  (`execItemGet`, as a chest does): a small key for the stage he is in, rupees, a piece of heart, an inventory item.
  `defeat_enemies` defeats the enemies of Link's room the game's own way: each takes a light arrow's hit from Link
  and dies its light-arrow death (its drop, its death switch, the room's enemies-dead shutter or door). The hit
  reaches up to where a player's arrow flies, the enemy's lock-on point, so an Armos is struck on its eye; an
  Armos that sleeps until a switch takes no hit while that switch is off, as in the game;
  `read_state.defeat` says `striking`, `done` or `stopped` (bosses and enemies out of reach are left).
  `"how": "remove"` only deletes them (no drop, no death switch).

| Command | Parameters | What it does |
| --- | --- | --- |
| `help` | `command`? | the commands and their parameters |
| `list_mods` | | the active mods the editor can open; a code-only package (a guest or native mod with no actors, models, scenes or quests, such as a test bot) is listed with `code_only` and `editable: false` |
| `open_mod` | `mod` | open another mod; a code-only package opens for `check_package` only (the editor never opens one by itself) |
| `new_mod` | `id`, `name`, `author`?, `description`?, `stages`?, `confirm` | create a new, empty mod, turn it on in the current mod profile and open it (needs `"confirm": true`; refused when the id is taken); `"stages": true` makes a mod of stages only, which needs no Story Notebook |
| `list_actors`, `list_models`, `list_scenes`, `list_quests` | `mod`? | the open mod's content; `list_scenes` also lists the shots its stages play by their own code (`source` `stage_event`, id `stage:<stage>/<event>`: a gate's camera shot, a room's water shot, a crystal switch's), beside its data scenes (`source` `data`) |
| `get_actor`, `get_scene` | `id`, `mod`? | one entry as the manifest declares it; a stage scene read-only: what orders it, its camera in the world, its hold, its cuts and how it previews. The scene commands (`get_scene`, `set_scene`, `remove_scene`, `duplicate_scene`, `add_scene`) also take the scene as `scene`, as the step commands do; `set_scene_choice` takes `text` for `label` |
| `list_actor_types` | | what `add_actor` places, and what appears without a restart |
| `list_game_objects` | `category`?, `query`? | the game's own objects `add_actor` places as `game:<id>`, with variants, limits and whether your game files have them, and island buildings it places as `piece:<id>` (`state`: preparing, ready or the reason it failed) |
| `add_actor` | `type`, `id`?, `at`? (`link`, `camera`, `position`), `position`?, `stage`?, `room`?, `angle`?, `snap`?, `model`?, `options`?, `mod`? | place a new actor (on the ground unless `snap` is false); `type` `game:<id>` places a game object (`options.variant`), `piece:<id>` an island building (made from your game files first: `state`, `note`); a model made away from its origin goes to the room's origin ([Models made on an island export](#models-made-on-an-island-export)) An own mod stage is `"stage:<mod>/<id>"`, `"stage:<id>"` or the stage's id; an actor in one of the mod's stages is stored as `"stage:<id>"` (`list_actors` adds its `game_stage`), as are a room path's and a scene's room / area trigger's place: never the stage's game name, which can differ on another computer |
| `remove_actor` | `id`, `confirm`, `mod`? | remove an actor (needs `"confirm": true`) |
| `duplicate_actor` | `id`, `new_id`?, `offset`?, `mod`? | a copy next to it, with flags of its own |
| `place_actor` | `id`, `at` (`link`, `camera`, `ground`, `position`), `position`?, `snap`?, `mod`? | move an actor to Link, the camera, the ground below it or a position |
| `set_actor` | `id`, `property`, `value`, `mod`? | set one actor property (`null` removes it); `when` may name `quest` and `step`, `quests` (`[{quest, step}]`, all must hold), `item`, `time`, `flag` and `not_flag` (a flag id); `talks` is up to eight `{when, lines, then}`, the first that matches is said (one without `when` last; not together with `lines` or `then`) |
| `move_actor`, `rotate_actor`, `scale_actor` | `id`, `position` / `rotation` / `scale`, `mod`? | `{x, y, z}` |
| `set_dialogue` | `id`, `lines`, `mod`? | one to three lines |
| `add_route_point` | `id`, `at`? (`link`, `camera`, `position`), `position`?, `after`?, `snap`?, `mod`? | add a point to an actor's route (the first starts the route); `after` is the point it follows (0: first) |
| `move_route_point` | `id`, `point`, `position` or `at` (`link`, `camera`), `snap`?, `mod`? | move one route point (numbered from 1) |
| `remove_route_point` | `id`, `point`, `mod`? | take one point out (the route goes when too few are left) |
| `reorder_route_point` | `id`, `point`, `to`, `mod`? | give a route point another place in the order |
| `set_route` | `id`, `speed`?, `mode`? (`once`, `loop`, `back_and_forth`), `pauses`?, `walk`?, `idle`?, `mod`? | route settings; a resident's `speed` `null` is its own pace; `walk` and `idle` are a model's clips |
| `remove_route` | `id`, `mod`? | the actor stands where it is placed |
| `check_route` | `id`, `mod`? | the ground under each segment: no ground, a drop or a step too high marks it |
| `route_status` | `id`, `mod`? | a walking resident in the game: walking, skipped a blocked point, stopped or finished |
| `list_paths` | `mod`? | the mod's room paths, the actors that use each, and each one's state in the game (its number, whether its record is written) |
| `add_path` | `id`?, `closed`? (default `true`), `at`? (`link`, `camera`, `position`), `position`?, `stage`?, `room`?, `size`?, `points`?, `snap`?, `mod`? | a new room path: an area (a square of `size` units around the place, default 800) or a line (from the place ahead), or the `points` given |
| `add_path_point` | `id`, `at`?, `position`?, `stage`?, `room`?, `after`?, `snap`?, `mod`? | add a point to a path (after point `after`; 0: first; default: at the end) |
| `move_path_point` | `id`, `point`, `position` or `at`, `snap`?, `mod`? | move one point (numbered from 1) |
| `remove_path_point` | `id`, `point`, `mod`? | take one point out (an area keeps 3, a line 2) |
| `set_path_point` | `id`, `point`, `release`, `mod`? | mark a point: `release` (a Kargaroc lets its rider go there) |
| `set_path` | `id`, `closed`?, `new_id`?, `mod`? | an area or a line; a new id (the actors that use it follow) |
| `remove_path` | `id`, `mod`? | remove a path; refused while an actor uses it |
| `check_path` | `id`, `for`? (`warship`, `floormaster`), `mod`? | a warning check of a route: a warship's segments over land, a Floormaster's off the floor (never a refusal) |
| `path_inside` | `id`, `at`?, `position`?, `stage`?, `room`?, `mod`? | whether Link, the camera or a position is inside an area, by the game's own test |
| `model_clips` | `model`, `mod`? | a model's animation clips |
| `set_then` | `id`, `actions`, `mod`? | what happens after the dialogue (an empty list removes it): `give`, `take`, `quest_step`, `quest_done` (finishes a quest), `flag`, `scene`; `{"action": "give", "id": "chart:<id>"}` gives one of the mod's charts |
| `set_drops` | `id`, `drops`, `mod`? | what a prop or enemy drops |
| `preview_dialogue` | `id`?, `lines`?, `close`?, `mod`? | show lines in the game's message box (or hide it) |
| `pick` | `origin`, `direction`, `range`? | the first ground a ray meets |
| `ground` | `position` | the ground height below a point |
| `focus` | `id` or `position`, `distance`?, `yaw`?, `eye`?, `mod`? | fly the camera to an actor (a world object: its whole extent in view) or a place; `distance` back, looking along `yaw` degrees, or from `eye` (any height, below an island say) In Play it stops Play first (the answer's `note` says so) and the editor's view comes back looking there; during a scene preview it is refused (`stop_scene` first). |
| `check_model` | `file`, `kit`?, `materials`?, `material`?, `archive`?, `game_model`? | check a `.glb` file; `import_fixes` lists what the import would change ([What the import fixes](#what-the-import-fixes-for-you)); with `kit`, checked as a model with game materials and `kit_report` says which of its materials are the room's, which have their own texture and which are neither; with `archive`, checked as clips for that game character's model (kind `game_clips`: animations only, no meshes): `clips`, `joints` (the ones the clips move), and `joints_checked` with the game model's joints (`game_joints`), or `joints_note` when this computer can't read the game's model |
| `import_model` | `file`, `id`?, `confirm`?, `kit`?, `materials`?, `material`?, `mod`? | copy a `.glb` into the mod and add the model, fixed where it can be (`fixes`); with `kit`, a model with game materials ([Game materials](world-objects.md#game-materials)) |
| `set_model_kit` | `model`, `kit`?, `materials`?, `material`?, `mod`? | change a kit model's kit room and material names; built again, live |
| `set_model_materials` | `model`, `materials` ({name: {`glow`, `color`} or null}), `mod`? | a skinned model's look per material: `glow` 0..4 (it shines in the dark, the lamp's glass of a searchlight), `color` [r, g, b] 0..4; null removes one. `import_model` takes the same `materials` for a skinned model |
| `replace_model` | `model`, `file`?, `mod`? | a model's new version under the same id: its placements keep their places and show it, collision included, when it is prepared; the file before is kept as `models/.previous/<file>`; not an undo step ([Replacing, watching and removing a model](#replacing-watching-and-removing-a-model)) |
| `watch_model` | `model`, `on`, `file`?, `mod`? | watch the model's file for this session: a change that has settled replaces the model by itself |
| `remove_model` | `model`, `confirm`, `actors`?, `mod`? | remove a model (one undo step); refused while placements use it unless `actors` is true (they go with it) and while an item holds it |
| `list_model_files` | `mod`? | the open mod's models: the file each came from in this session, whether it is watched, its placements and the items that hold it |
| `reload_model` | `model`, `mod`? | a model's changed file in the package: the import's fixes applied to it; a kit model is built again and its actors take it live, another model at the next start |
| `place_world_object` | `id`, `model`, `collision`, `stage`, `room`, `position`, `behaviour`?, `buoyancy`?, `drift`?, `anchor`?, `grapple_points`?, `distant`?, `shoreline`?, `chart_marker`?, `arrival`?, `calm_water`?, `rotation`?, `scale`?, `mod`? | place a static, floating or drifting object of the mod with collision (one Undo step) |
| `set_world_object` | `id`, `collision`?, `behaviour`?, `buoyancy`?, `drift`?, `anchor`?, `grapple_points`?, `distant`?, `shoreline`?, `chart_marker`?, `arrival`?, `calm_water`?, `mod`? | change a world object's collision, behaviour and motion together (`null` removes one) |
| `preview_collision`, `placement_conflicts` | `id`, `mod`? | a world object's collision as a wireframe, and what its place conflicts with |
| `prepare_collision` | `model`, `mod`? | prepare a static model's collision for placing world objects while the game runs |
| `check_water` | `kind` (`pond`, `river`, `waterfall`), `points`?, `level`?, `depth`?, `rim`?, `foam`?, `lava`?, `floor`?, `width`?, `shallow`?, `top`?, `bottom`?, `side`?, `river`?, `step`?, `id`?, `mod`? | what a body of water would be and every problem with it (errors and warnings), without changing anything: its place, triangles, file size, a river's levels and steps; `id` a body being changed |
| `add_pond` | `points`, `level`?, `depth`?, `rim`?, `foam`?, `lava`?, `floor`?, `id`?, `mod`? | a pond: its outline (world `{x, z}` points), its water's height (default: `depth` above the lowest ground along its shore, deep enough to swim in), the floor `depth` below (20–480, default 200), its rim `rim` above the water (0–300), coast foam at the shore, `"lava": true` for a lava pool, the floor colour `"#rrggbb"` (one Undo step) |
| `add_river` | `points`, `width`?, `depth`?, `shallow`?, `floor`?, `id`?, `mod`? | a river: its centre line in the flow's order, `width` 100–2000 (default 400), deep water `depth` above the bed, `shallow` per section (or one for all) |
| `add_waterfall` | `points` or `river` and `step`?, `top`?, `bottom`?, `side`?, `floor`?, `id`?, `mod`? | a waterfall: its top edge (two points; or a river's step), the top's and the ground's height (default: the ground there), `side` 1 or -1 (default: the lower side) |
| `edit_water` | `id`, and what changes of the above, `mod`? | build a body of water made with the tool again with those changes (one Undo step) |
| `get_water` | `id`, `mod`? | a body of water's parameters in world units, a river's steps and levels |
| `set_scene` | `id`, `property` (`trigger`, `steps`, `native`), `value`, `mod`? | (`null` removes a trigger or the native version) |
| `set_quest_step` | `quest`, `step`, `property`, `value`, `mod`? | `place` is `{x, z}` at sea, or inside a building `{stage, room, sea: {x, z}, point}` (or `x`, `y`, `z` instead of `point`); `available` may use `flag` and `not_flag` (a flag id or a list) with its `text` |
| `batch` | `commands`, `mod`? | several changes of the open mod as one: `commands` is `[{command, params}]` (1 to 64) in order; each runs as on its own (its error stops the batch and names it: `commands[1] (set_stage_field): ...`), the package rules are checked once on the result, one undo step, and on any error nothing is kept. For states that only exist as a whole: a small-key door with its key chest, a switch and the gate it opens renamed together (`sets` and `switch` at once), a scene step that branches are pointed to. Only changes that need no confirmation and no file (those run on their own) |
| `undo`, `redo`, `history` | | |
| `validate` | `mod`? | the checks, with the first problem |
| `check_package` | `mod`? | every problem, each with what it is about; for a code-only package what applies to code: the manifest, the guest module (`mod.elf`) in the package, the mod manager's state (refused, build failed, not enabled, active after a restart, code not confirmed) and each dependency (installed, active); `cannot_edit` says why the editor can't change it. A note that only informs has `"severity"` `info` or `warning` and doesn't make it invalid |
| `restart_and_return` | `confirm` | save every changed package, start the game again with the same arguments and put Link back where he is (after you choose the Quest Log), in Play or test mode as before (needs `"confirm": true`; not on Android) |
| `save_package` | `confirm`, `mod`? | write `manifest.json` (needs `"confirm": true`) |
| `revert_package` | `confirm`, `mod`? | forget unsaved changes (needs `"confirm": true`) |
| `export_package` | `path`, `confirm`, `mod`? | check, then write the package into a new or empty folder Over MCP `path` may be left out (a new folder `<mod>-<date>` in the editor's export folder) or relative (inside that folder). |
| `reload_room` | `room`?, `stage`? | without `room`: enter the current room again; with `room` (a room of the mod stage Link is in; `stage` `stage:<mod>/<id>` or its game name): build the stage again from the open manifest and swap that room in where Link stands, without a warp ([Live rooms](mod-stages.md#live-rooms)); the answer has `built_seconds`, `rooms_changed` and `stage_changed` |
| `live_rooms` | `on`? | the file watch of [live rooms](mod-stages.md#live-rooms) (on with test mode) on or off; the answer (and `read_state`'s `live_rooms`): `watch`, `building`, `queued`, `last`, `last_swap_seconds`, `last_plan` |
| `list_locations` | `group`? | warp destinations (`Islands`, `Rooms`, `Mod stages`, `Quest`) |
| `warp` | `stage`, `room`, `point`?, `position`?, `angle`?, `play`? | warp to a room's entry point or a position; a package's stage is `"stage:<mod>/<id>"`; `"play": true` hands Link the controls once he has arrived |
| `import_ground` | `file`, `as`?, `confirm`?, `mod`? | copy a room's `.glb` into the package (`assets/<name>.glb`), with its parts, the parts without UVs and its material names |
| `import_texture` | `file`, `as`?, `confirm`?, `mod`? | copy a picture (an 8-bit RGB or RGBA `.png`, 64..1024 wide in steps of 64, 8..1024 high in steps of 8) into the package (`assets/<name>.png`) for a room's `textures`, which replace kit textures' pictures in that room only ([mod-stages.md](mod-stages.md#new-pictures-for-kit-textures)) |
| `place_in_stage` | `stage`, `what`, `at`?, `position`?, `room`?, `id`?, `point`?, `start`?, `door`?, `to`?, `to_room`?, `to_point`?, `lock`?, `switch`?, `back_switch`?, `item`?, `actor`?, `variant`?, `size`?, `style`?, `height`?, `after`?, `angle`?, the puzzle fields?, `mod`? | put a spawn (`start`: `stand`, `fall`, or `door` with `door` the door's index, default the room's nearest door: Link comes in through it into the room you stand in; the spawn goes to the room on the door's other side, which an exit or warp to it names, [mod stages](mod-stages.md)), an exit box, a door (`lock` `none`, `small_key`, `boss`, `shutter` with a `switch` name or number, `enemies`, or `sealed` with `to_room` the room Link is in; `back_switch` its back bars), a return warp, a chest (`item`, `appears_on_switch`, `appears_when_enemies_dead`, `locked_until_switch`), an enemy (`actor`, `variant`, and an Armos's `wake_radius` and `wakes_on_switch`, a Peahat's `notice_m`, `notice_height_m` and a Star Gyre's `leash_m` and `appears_on_switch`, a Wizzrobe's `appears_on_switch` and `path_points`, its `path`; [mod stages](mod-stages.md#enemies)), a pot, the game's lava floor (`"what": "lava"`, `size` `{x, z}` in game units, default 1000 by 1000, its surface at Link's feet) or the heat haze over it (`heat_shimmer`) of a stage where Link stands; a piece of the puzzle kit or decoration: `crystal_switch`, `floor_switch`, `torch`, `fire` or `lava_flame` 1.5 m ahead facing Link, `and_switch`, `area_switch` or `light` at his feet, with the manifest's fields (`sets`, `inputs`, `seconds`, `hold`, a crystal switch's `camera`, `weight`, `stays_down`, `style`, `lit`, `mode`, `radius`, `height`, `once`, `timing`, a light's `brightness`, a fire's `stops_on`; [mod stages](mod-stages.md#switches-and-puzzles)); one of the game's props (`"what": "decoration"` with its `variant` and `scale`) 1.5 m ahead facing Link, or an ambient effect (`"what": "ambient"` with its `variant`, a snow or dust area's `radius_m` and `height_m`, the fireflies' `count`) at his feet ([mod stages](mod-stages.md#decorations-and-ambient-effects)); a moving platform or trap: `moving_platform` (at Link's feet; without `path_points` it goes 5 m ahead and back), `elevator`, `rotating_platform`, `floor_spikes` or `spike_wall` at his feet, `blade_trap` (across his way, 6 m to each side, or `to` its far end) or `beamos` 3 m ahead, with the manifest's fields (`switch`, `speed`, `loop`, `smooth`, `dwell_s`, `starts`, `axis`, `range_m`, `sound`; [mod stages](mod-stages.md#moving-platforms-and-traps)); a gate (`shutter` with its `variant`, `big_gate`, `drop_ladder`, `rising_stairs`, `light_bridge`) 3 m ahead with its front towards Link, with its `switch` and optional `camera`, `cutscene`, `length_m`, `tall` ([mod stages](mod-stages.md#gates-and-camera-shots)); standing in a game room, its entry. A lava floor's size changes with `set_stage_field` (`rooms/<n>/actors/<i>/size`) With `"at": "position"` the thing stands exactly at `position` (not ahead of it); `angle` (degrees) is the way it faces, else as Link or the camera faces (a door without one says so in `angle_note`) |
| `notebook_page` | `open`?, `give`? | open (or close with `false`) the Story Notebook's page over the game, as the player opens it; `screenshot` shows it. In test mode `"give": true` first puts the notebook into the loaded save, as its letter would |
| `set_package_info` | `field` (`name`, `description`, `version`, `author`, `story_notebook`), `value`, `mod`? | the package's name, description, version or author; `story_notebook`: `required`, `optional` (the package plays without it, its story comes with it) or `none` |
| `list_kit_materials` | `stage`, `room` | a kit room's materials for `materials`: their textures' names, how many of its triangles use each and the texture coordinates the room gives them (a range inside 0..1 marks an atlas); `main` is the default |
| `export_glb` | `stage` and `room`, or `piece`; `name`?, `collision`?, `actors`?, `max_texture`? | a room of the game or a game piece as a `.glb` for Blender in your own exports folder: a reference only, never for sharing or for a mod ([Export the game's islands](world-objects.md#export-the-games-islands-for-reference)) |
| `list_stage_templates` | `sky`?, `door`? | the stages of your game files a stage can take as its template: rooms, sky, door kinds, whether their music can be borrowed |
| `get_stage` | `stage`, `mod`? | one stage as the manifest declares it, with `elements`: every spawn, actor, exit, camera zone, door, join, entry and warp with its `path` for `set_stage_field` (`rooms/0/actors/2`, `doors/1`) and its id, kind and position; each room's ground `bounds` (`min`, `max` in game units, the model's node transforms applied); `valid` and the `problem` while the stage doesn't pass its checks yet |
| `list_stages` | `mod`? | the mod's stages ([mod stages](mod-stages.md)); a stage that doesn't pass its checks yet (a room nothing leads to, say) is listed with `valid: false` and its `problem`, and the others as usual: rooms, grounds, kits, floors, spawn points, doors, entries, whether the game has it built, its `switches` (each name and its number), its `game_switches` (the switches the game sets itself: each door's and enemy's number, `field` and `what`, [Switch numbers](mod-stages.md#switch-numbers-the-game-sets)) and its `puzzle` pieces by kind (crystal switches, torches, ANDs, switch chests, enemies and back-bar doors, ...) |
| `add_stage` | `id`, `ground`, `template`?, `kind`?, `kit`?, `materials`?, `material`?, `spawn`?, `angle`?, `title`?, `music_like`?, `entrance`?, `entry`?, `mod`? | a new stage with one room whose ground is a `.glb` in the package; `kit` a room number of the template or `{"stage", "room"}` of any stage (as `add_room`) `light` `{stage, room}` lights it as that place of the game through the day (the sea's: `{"stage": "sea", "room": 44}`); without it the answer's `light_note` says it follows the template's light (often dark at night or inside). |
| `add_room` | `stage`, `ground` (a `.glb` or `kit`), `kit`?, `floor`?, `materials`?, `material`?, `spawn`?, `angle`?, `mod`? | one more room |
| `set_stage_field` | `stage`, `field`, `value`, `mod`? | one field of a stage by its path (`map`, `entrance`, `light`, `lights`, `doors`, `joins`, `entries`, `warps`, `rooms/1/exits`, `rooms/0/actors`, `rooms/2/light`, ...); an index one past a list's end adds, `null` removes. A room's light is the name of one of the stage's `lights` or a light of its own ([mod stages](mod-stages.md#light-per-room)); `list_stages` shows each room's (`"own"` for its own) and the stage's light names. A room's water that drains or fills on a switch is `rooms/<n>/water` (`{"switch", "level", "speed"?, "sound"?, "camera"?}`, [mod stages](mod-stages.md#water-that-drains-and-fills)). A room's camera zones are `rooms/<n>/cameras` (`[{"id", "box", "style", ...}]`, [mod stages](mod-stages.md#camera-zones)); `list_stages` shows each room's count |
| `remove_stage` | `stage`, `confirm`, `mod`? | remove a stage |
| `check_stage` | `stage`?, `mod`? | the stages' problems as a list (`severity`, `stage`, `field`, `message`) and each room's use of its [actor points](mod-stages.md#how-many-actors-a-room-holds) (`room_actors`): rules, rooms that can't be reached with the keys given before each locked door, missing ground files, ground models without UVs or named materials, one-sided collision walls with floor behind them ([Collision is one-sided](mod-stages.md#collision-is-one-sided)), rooms whose loaded rooms are estimated over the game's memory for room archives ([Memory](mod-stages.md#memory)) |
| `rebuild_stage` | `stage`?, `mod`? | build the stages again from the open manifest and the package's files (only the rooms whose inputs changed, in parallel: [mod-stages.md](mod-stages.md#building)); in the stage Link is in the changed rooms are swapped in where he stands (`rooms_swapped`), or the stage loads again there when its Stage archive changed ([Live rooms](mod-stages.md#live-rooms)) |
| `set_stage_switch` | `switch`, `on`?, `stage`?, `mod`? | test mode: turn one of the stage's switches on (default) or off, by its name (as `list_stages` shows) or number (a game-set one too: `game_switches`), in the stage Link is in: to try a puzzle's later part; the game's log names every switch of a mod stage that changes. From a script it is done at once; from MCP, when the game is busy (a scene, a load), the answer has `"queued": true` and the game sets it at its next step. The editor's view holds the game still, so the stage answers the switch (a door's bars rising, a gate opening) when Play resumes; the answer's `"playing"` says which, with a note when it is held |
| `reset_stage_save` | `stage`?, `confirm`, `mod`? | test mode: forget the stage flags of the loaded Quest Log (chests, doors, keys, map, compass) |
| `warp_to` | `location` | warp to a `list_locations` entry |
| `warp_back` | | back to before the last warp |
| `read_state` | | Link's place (with his hearts: `life`, `max_life` in quarter hearts), the camera, test mode, unsaved changes, the open mod's quest steps and flags |
| `press` | `buttons`? (`A`, `B`, `X`, `Y`, `L`, `R`, `ZL`, `ZR`, `plus`, `minus`, `up`, `down`, `left`, `right`), `stick`? (`{x, y}`, -1..1), `frames`? (1..600, 6) | holds the game's buttons and left stick, as a player |
| `touch` | `x` (0..854), `y` (0..480), `frames`? (1..600, 6) | a finger on the GamePad's screen at that point of the GamePad screenshot, as a player taps |
| `add_mark` | `note`, `mod`? | marks the spot the game shows now (as F9 in test mode): note, stage, room, Link's place, the camera's eye, target and fovy, the TV picture, time, build and mods |
| `list_marks` | `mod`?, `open`?, `after`? | the mod's marks: id, time, note, stage, room, resolved |
| `get_mark` | `id`, `mod`? | one mark in full, with its picture's full path |
| `resolve_mark` | `id`, `note`, `mod`? | marks it done with what was changed |
| `view_mark` | `id`, `mod`? | the editor's camera at the mark's view (eye, target, field of view); Link on the mark's stage |
| `wait_marks` | `after`? (0), `seconds`? (30, 1..120), `mod`? | waits for marks newer than `after` and returns them (over MCP; elsewhere at once) |
| `check_marks` | `ids`?, `background`? (true), `mod`? | each mark again in its world at its view: state, score, sheet; other stages in the background game (`job`) |
| `check_results` | `job`, `mod`? | the background game's results of a check (`done` false while it runs) |
| `accept_mark_view` | `id`, `mod`? | the mark's latest check picture becomes the one checks compare with |
| `set_mark_checks` | `after_reload`?, `keep_minutes`? (5) | check_marks after each room reload / stage rebuild; how long the background game waits |
| `test_background_game` | `mod`? | the background game on this computer, step by step (its report file) |
| `background_game` | `action` (start, status, stop), `claim`?, `seconds`? (300), `mod`? | the background game for agents: its MCP url, port and token (to the claim's holder), ready, stage |
| `open_view` | `eye`, `target`, `fovy`?, `w`? (1280), `h`? (720) | a view for pictures; its id |
| `set_view` | `id`, `eye`?, `target`?, `fovy`? | moves a view |
| `snapshot_view` | `id` | its picture now (the PNG's path) |
| `close_view` | `id` | forgets the view |
| `answer_scene` | `option`? | a previewed scene where it waits for the player: without option A (a line or a demo message goes on); with option n the choice's cursor right n - 1 times, then A; `scene_state` gives the step's `step_kind` and a choice's `options` |
| `walk_to` | `position`, `within`? (60), `seconds`? (20) | while playing: Link walks there; `read_state.walk` reports |
| `give_item` | `item` | gives an item the game's own way (`small_key`, `green_rupee`, `piece_of_heart` or `heart_piece`, `boomerang`, ...) |
| `defeat_enemies` | `radius`? (0: the room), `how`? (`defeat`, `remove`) | the room's enemies die the light arrow's death; `read_state.defeat` reports |
| `set_time` | `hour` (0..24: 0 midnight, 12 noon) | sets the time of day the game's own way (`dKy_instant_timechg`), to see a place at night or by day |
| `fly_camera` | `on`, `place_link`? | the free camera on or off |
| `play` | `from`? (`camera`, `link`), `restore`? | play as Link (test mode on) |
| `stop` | | back to the editor view |
| `test_mode` | `on` | test mode |
| `reset_quest` | `confirm`, `mod`? | test mode: reset the mod's quest progress and flags, its letters, and the charts and items Link got from it |
| `advance_days` | `days` (1–255) | test mode: move the game's calendar on, to try letters that wait some days |
| `save_state` | `slot` (1–3), `kind`? (`portable`, `full`) | test mode: save a test state |
| `load_state` | `slot` (1–3), `kind`? (`portable`, `full`), `confirm` | test mode: load a test state (replaces the current progress) |
| `command_log` | `count`? | the last commands |
| `get_quest` | `quest`, `mod`? | one quest as the manifest declares it |
| `quest_graph` | `quest`, `mod`? | the quest's nodes and edges, each node's problems, the graph's places, and the step the game is at |
| `add_quest` | `title`, `id`?, `text`?, `mod`? | a new quest with its first step |
| `remove_quest` | `quest`, `confirm`, `mod`? | remove a quest and the actor conditions and actions that name it |
| `set_quest` | `quest`, `property` (`title`, `journal`, `start`, `reward`, `letter`), `value`, `mod`? | |
| `add_quest_step` | `quest`, `after`?, `text`?, `where`?, `place`?, `mod`? | a step at the end, or after a step (later steps move up) |
| `edit_quest_step` | `quest`, `step`, `fields`, `mod`? | several step properties at once (`null` removes one), with the same `place` and `available` forms |
| `remove_quest_step` | `quest`, `step`, `confirm`, `mod`? | remove a step and what names it |
| `duplicate_quest_step` | `quest`, `step`, `mod`? | a copy as the new last step |
| `move_quest_step` | `quest`, `step`, `to`, `mod`? | move a step in the order; the numbers and references follow |
| `set_step_place` | `quest`, `step`, `from` (`link`, `camera`, `location`, `none`), `location`?, `mod`? | the step's place on the sea chart and its name |
| `connect_quest_steps` | `quest`, `from` (0: any time), `to`, `via`, `item`?, `time`?, `mod`? | an actor moves the quest on from one step to another |
| `disconnect_quest_steps` | `quest`, `from`, `to`, `via`, `mod`? | remove that |
| `set_quest_layout` | `quest`, `positions`, `mod`? | the graph's places (`start`, `end`, `step:N`: `{x, y}`) |
| `start_at_step` | `quest`, `step`, `warp`? (`next`, `place`, `none`), `play`?, `mod`? | test mode: start the quest at a step |
| `quest_state` | `mod`? | the step each quest is at in the game |
| `searchlight_state` | `id`?, `mod`? | the open mod's data searchlights now (read-only): spot, mode (`dark`, `sweeping`, `found`), light 0..1, whether the camera is inside the beam |
| `list_villagers` | | the game's own villagers loaded now that quest talks can name: catalogue id, name, place, position |
| `pick_villager` | `origin`, `direction`, `range`? | the villager a ray meets first (clicking into the picture) |
| `add_villager_talk` | `who`, `lines`, `quest`?, `step`?, `title`?, `id`?, `text`?, `mod`? | a villager's quest talk: a new quest with `title`, a new last step of `quest`, or the talk of `step` (one undo step; the villager itself is not changed) |
| `list_flags` | `mod`? | the mod's flags, who uses them, their values |
| `set_flag` | `id`, `value`, `mod`? | test mode: set one of the mod's flags |
| `search` | `text`, `mod`? | find actors, quests and steps, scenes, items and flags |
| `copy` | `ids`, or `quest` and `steps`, or `scenes`, or `scene` and `steps`, `mod`? | copy actors, quest steps, scenes or scene steps |
| `paste` | `at`? (`offset`, `link`, `camera`, `position`), `offset`?, `position`?, `quest`?, `scene`?, `before`?, `mod`? | paste them (actors get ids and flags of their own, scenes ids of their own; scene steps go before the scene's end or before `before`) |
| `move_actors` | `ids`, `offset`, `mod`? | move several actors (one Undo step) |
| `remove_actors` | `ids`, `confirm`, `mod`? | remove several actors (one Undo step) |
| `add_scene` | `id`?, `mod`? | a new scene (with its end step) |
| `remove_scene` | `id`, `confirm`, `mod`? | remove a scene (refused while an actor or another scene starts it) |
| `duplicate_scene` | `id`, `new_id`?, `mod`? | a copy of a scene, without its trigger |
| `set_scene_trigger` | `scene`, `type` (`none`, `talk`, `quest_step`, `room`, `area`, `salvage`, `code`: the mod's code plays it with `wwhd_scene_play`; `list_scenes` shows it `played_by` code), `actor`?, `quest`?, `step`?, `chart`?, `at`? (`link`, `camera`), `stage`?, `room`?, `position`?, `radius`?, `again`?, `mod`? | what starts the scene (`again`: an area scene plays again once Link has left the area) |
| `list_game_music` | `has`? | the game's own music tracks a scene's music step plays by name (`"bgm"`), as the game's events start them |
| `add_scene_step` | `scene`, `type`, `at`?, `fields`?, `mod`? | a step with defaults that fit (a camera takes the fly camera's view; a choice comes with its two branches) |
| `edit_scene_step` | `scene`, `step`, `fields`, `mod`? | several fields of a step at once (`null` removes one); a new id moves the links to it along |
| `remove_scene_step` | `scene`, `step`, `mod`? | remove a step (refused while another step leads to it) |
| `move_scene_step` | `scene`, `step`, `to`, `mod`? | move a step in the list |
| `duplicate_scene_step` | `scene`, `step`, `mod`? | a copy right after it |
| `add_camera_key` | `scene`, `step`?, `at`?, `frames`?, `eye`?, `target`?, `mod`? | the fly camera's view as a camera key: a new camera step, a camera step that becomes a path, or a new key of a path |
| `set_camera_key` | `scene`, `step`, `key`, `from`? (`camera`, `none`), `eye`?, `target`?, `frames`?, `mod`? | a key takes the fly camera's view, and its time to the next key |
| `remove_camera_key` | `scene`, `step`, `key`, `mod`? | remove a key (a path of two becomes a camera step) |
| `retime_scene_step` | `scene`, `step`, `frames`, `key`?, `mod`? | a step's duration, a path key's time to the next, or a whole path (scaled) |
| `scene_timeline` | `scene`, `mod`? | each step's start and duration on the default path, the branches, the camera keys |
| `scrub_scene` | `scene`, `time`, `move`?, `mod`? | the scene's camera at a time; the fly camera shows it |
| `demo_lanes` | `scene`, `step`, `mod`? | a demo step's lanes and their key frames, its events, its actors, and why the game would refuse it (`problem`) |
| `demo_pose` | `scene`, `step`, `frame`, `move`?, `mod`? | the demo at a frame (30 a second) without playing it: the camera and each actor's position, rotation and scale in the world; the fly camera shows the demo camera |
| `set_demo_key` | `scene`, `step`, `lane`, `frame`, `value`? or `from`? (`camera`, `link`), `curve`?, `mod`? | a key of a lane (`camera.eye`, `camera.target`, `camera.fovy`, `camera.roll`, `<actor>.position`, `<actor>.rotation`, `<actor>.scale`); added when none is at that frame |
| `set_demo_keys` | `scene`, `step`, `lanes` ({lane: [{`frame`, `value`}, ...]} or {lane: {`keys`, `curve`}}), `events`?, `replace`?, `mod`? | many keys of many lanes in one change and one undo step (up to 5000; all or nothing); `replace` clears each named lane first; with `events` (as `set_demo_events`) the events in the same change |
| `set_demo_events` | `scene`, `step`, `events` ([{`list`, `actor`?, `event`}, ...]), `replace`?, `mod`? | many events in one change and one undo step (up to 2000; all or nothing), each as `add_demo_event`'s; `replace` clears each named list (and actor) first |
| `import_demo_camera` | `scene`, `step`, `file` (a `.glb`), `camera`?, `start`?, `distance`?, `origin`?, `curve`?, `replace`?, `mod`? | a camera animated in Blender: the GLB's camera node (unparented) as `camera.eye` and `camera.target` keys at its keyframes (30 frames a second; GLB metres are 100 game units, `origin` moves them), the target `distance` units ahead along its view (default 1000), its field of view as `camera.fovy`. Export it with the camera selected and Cameras and Animation ticked; bake the animation if it is driven by constraints |
| `move_demo_key` | `scene`, `step`, `lane`, `frame`, `to`, `mod`? | move a key to another frame |
| `remove_demo_key` | `scene`, `step`, `lane`, `frame`, `mod`? | remove a key (the lane goes with its last key) |
| `set_demo_curve` | `scene`, `step`, `lane`, `curve`, `mod`? | a lane's curve: `linear`, `smooth`, `bspline` or `step` |
| `add_demo_event` | `scene`, `step`, `list`, `actor`?, `event`, `mod`? | an event in frame order: `clips`, `modes`, `faces` (Link's face while his clip runs on), `look_at` (Link's: an actor or a `position`), `data` (an actor's), `messages`, `sounds`, `particles` (with `frames`, `life`, `rate`, `fade_out`: the emitter the game's way), `attach`, `detach`, `time`, `weather`, `doors` (a room's door opened or closed at a frame) |
| `edit_demo_event` | `scene`, `step`, `list`, `actor`?, `index`, `fields`, `mod`? | fields of an event (`null` removes one) |
| `remove_demo_event` | `scene`, `step`, `list`, `actor`?, `index`, `mod`? | remove an event |
| `add_demo_actor` | `scene`, `step`, `actor`, `mod`? | an actor of the demo: `{"id", and "actor" (a game actor or Link), "model" {archive, file}, "character" (one of the mod's placed actors) or "resident" (the room's own game character by its stage name, Ho Ho is "Ah": taken over as it stands, back to its routine after)}` |
| `edit_demo_actor` | `scene`, `step`, `id`, `fields`, `mod`? | fields of an actor of the demo (`spawn`, `params`, `btp` a model's texture pattern animation, `moves_through_hold` its tracks go on while a demo message waits, ...; `null` removes one; its id stays) |
| `remove_demo_actor` | `scene`, `step`, `id`, `mod`? | remove an actor (refused while a sound, particle or attachment names it) |
| `demo_choices` | `what` (`sounds`, `particles`, `actors`, `link_modes`, `link_faces`, `archives`, `files`, `joints`), `query`?, `archive`? | names for a demo's pickers: sound effects and particles (id and a readable name), actors (the game's name, a readable name, its archive, a suggested id), Link's modes, the game's object archives, an archive's files or its models' joints |
| `play_sound` | `id` | play a sound effect with the game's own sound playback |
| `set_scene_choice` | `scene`, `step`, `option`?, `label`?, `next`?, `default`?, `mod`? | a choice's labels, where each option leads, the default answer |
| `add_walk_point`, `set_walk_point`, `remove_walk_point` | `scene`, `step`, `at`? / `point`, `from`? (`camera`, `link`, `position`), `position`?, `mod`? | the points of a walk |
| `native_scene` | `scene`, `from_steps`?, `value`?, `mod`? | the scene's native version: made from its steps, set or removed; whether it would play |
| `preview_scene` | `scene`, `from`?, `to`?, `restore`?, `mod`? | test mode: play the scene (or some of its steps) in the game; a stage scene (`stage:<stage>/<event>`, see `list_scenes`) plays as in play: the switch that makes its gate order it comes on (Link in the stage) and the game's event manager plays it |
| `skip_scene`, `stop_scene` | | skip the scene that plays; stop the preview and go back to the editor |
| `scene_state` | | whether a preview plays, which scene and step; `game`: whether the game runs an event of its own and its name (`event`: a stage scene, a door, a chest), and `camera` when a code mod holds the game's camera (`mod`, `call`: `dCamera_c::Stop` for a shot of its own, or `wwhd_actor_camera_frame` with its `actor`) |
| `list_letters`, `list_charts`, `list_items` | `mod`? | the mod's letters on their own, charts or items, each with what uses it (`used_by`) |
| `add_letter` | `sender`, `text`, `id`?, `encloses`?, `when`?, `after_days`?, `mod`? | a letter on its own; `encloses` lists `"chart:<id>"` and `"item:<id>"`; `when` waits for `{quest, step}`, `{quest, done: true}`, `quests`, `flag`, `not_flag`; `after_days` waits that many game days more |
| `set_letter` | `id`, `fields`, `mod`? | its `sender`, `text`, `encloses`, `when` or `after_days` (`null` removes `encloses`, `when` or `after_days`) |
| `add_chart` | `name`, `place`? or `at`? (`link`, `camera`), `id`?, `description`?, `item`?, `mod`? | a treasure chart; `place` is `{x, z}` at sea; `item` is `"item:<id>"` or `game:purple_rupee`, `game:orange_rupee`, `game:silver_rupee`, `game:heart_piece`, `game:heart_container` |
| `set_chart` | `id`, `fields`?, `at`?, `mod`? | its `name`, `description`, `place`, `item` (`null` removes `description` or `item`); `at` moves the X to Link or the camera |
| `add_item` | `name`, `description`, `icon`? or `icon_file`?, `id`?, `stack`?, `use`?, `held_model`?, `held_frames`?, `hold_up`?, `mod`? | an item; `icon` is a PNG in the package, `icon_file` a PNG copied into its `icons` folder; `use` is `{action: show}`, `{action: open_notebook}`, `{action: quest_step, quest, step}` or `{action: event}`; `hold_up: true` shows `held_model` over Link's head when he gets it |
| `set_item` | `id`, `fields`?, `icon_file`?, `mod`? | its fields (`null` removes the optional ones); `icon_file` copies a new icon in |
| `remove_letter`, `remove_chart`, `remove_item` | `id`, `confirm`, `mod`? | remove one (needs `"confirm": true`; a chart or item still in use is refused, with the list of uses) |
