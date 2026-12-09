# Mod stages

A mod stage is a new place for the game: a cave or a dungeon of its own, with its own rooms, that Link
walks into from a room of the game and leaves through an exit. Your package describes the stage and ships
the rooms' ground models; the port builds the stage on the player's machine from the player's own game
files when the game starts, and the game loads it like any of its own stages.

Mod stages are experimental. A stage has rooms built from your models or taken from the game's rooms,
spawn points, exits, doors (plain, small-key, boss, shutter, enemies and sealed doors, bars on the back side,
doors out of the stage), chests with small keys, the map, the compass, the boss key and the game's items,
chests that appear on a switch or when the enemies are defeated, enemies and pots, the puzzle kit (crystal
switches, floor switches, torches, AND switches, area switches, wired by switch names), gates that open on a switch
with the game's camera shot (shutters, the big gate, a drop ladder, rising stairs, the light bridge), the game's fire,
lava, lava flames and lights, return warps, ways in from the game's rooms, save flags of its own and a dungeon map.

A larger example, a three-room dungeon with a locked door, a key in a chest and an enemy, is
`examples/guest-mods/mod-stage-dungeon` in the repository.

## A first stage

This package adds a chamber behind a hidden passage of the lava cave on the Great Sea's square 34. Its exit
leads back to the sea outside the cave (`examples/guest-mods/mod-stage-cave` in the repository):

```json
{
  "format_version": 1,
  "id": "mod-stage-cave",
  "name": "A room behind the lava cave",
  "version": "0.1.0",
  "game_id": "wwhd",
  "kind": "content",
  "content_dir": "content",
  "experimental": true,
  "stages": [
    {
      "id": "chamber",
      "template": "Cave01",
      "kind": "cave",
      "music_like": "Cave01",
      "entrance": {"stage": "sea", "room": 34, "point": 1},
      "rooms": [
        {
          "room": 0,
          "kit": 0,
          "ground": "assets/room.glb",
          "material": "lambert2_v",
          "materials": {"wall": "E3mR02roomKB_v", "pillar": "E3mR02YK_v"},
          "spawns": [{"point": 0, "position": {"x": -1000, "y": 0, "z": 0}, "angle": 90}],
          "exits": [
            {
              "id": "to-sea",
              "box": {"min": {"x": 900, "y": -100, "z": -800}, "max": {"x": 1200, "y": 100, "z": 800}},
              "to": {"stage": "sea", "room": 34, "point": 1}
            }
          ]
        }
      ],
      "entries": [
        {
          "id": "hidden-passage",
          "stage": "Cave01",
          "room": 0,
          "position": {"x": -1300, "y": -200, "z": -900},
          "size": {"x": 200, "y": 200, "z": 200},
          "to": {"room": 0, "point": 0}
        }
      ]
    }
  ]
}
```

Link walks into the entry's box in the lava cave and arrives at spawn point 0 of the chamber. Walking onto
the floor at the chamber's far end takes him back to the sea.

A package with stages needs no other package: stages are not story content.

## The stage

| Field | |
|---|---|
| `id` | The package's name for the stage (lowercase letters, digits, `-`, `_`, `.`; up to 32). The game gets a name of its own for it from the port; you never need it. |
| `template` | A stage of the game the new stage takes its lighting, sky, camera, door models and room kits from. Its rooms are not part of the new stage. See [Choosing a template](#choosing-a-template). |
| `kind` | `cave` (the default) or `dungeon`. |
| `save_group` | Optional: stages with the same `save_group` share their save flags, keys and dungeon items (a dungeon and its boss stage, say). Default: the stage's own id. |
| `light` | Optional: `{"stage": "sea", "room": 44}` lights the stage as that place of the game is lit: its colours through the day, its sky colours and its lights, following the game's clock (see [Light](#light)). It can also set colours and fog distances (`"fog_far": 40`, [Light fields](#light-fields)) for every room without a light of its own. Without it the stage has the template's light. |
| `lights` | Optional: up to 16 named lights rooms share, `{"reservoir": {"fog_colour": "#003335", "fog_far": 45}}` (see [Light per room](#light-per-room)). |
| `music_like` | Optional: a stage of the game whose music and ambient sounds the stage plays. The boss rooms' music follows the story and can't be borrowed. Without it the stage is silent apart from battle music. |
| `entrance` | A place of the game: `stage`, `room` and spawn `point`. A save made in the stage continues here when the package is not installed (see [Saves](#saves)). Usually the spot in front of the way in. |
| `rooms` | 1 to 16 rooms, numbered 0, 1, 2, ... in order. |
| `doors` | Optional, up to 16: the game's doors between two rooms (see [Doors](#doors)). |
| `joins` | Optional, up to 32: pairs of rooms joined by an open passage without a door, `[[2, 3]]`. Both rooms are kept loaded and drawn while Link is in either (a room behind a door is loaded but not drawn until the door opens), so count their triangles together. |
| `entries` | Optional, up to 4: boxes in rooms of the game that take Link into the stage. |
| `warps` | Optional, up to 4: return warps (see [Return warps](#return-warps)). |
| `shaders` | Optional: a shader template (`.wwht`) in the package, so the stage's shaders are prepared before play (see [Shaders](#shaders)). |
| `map` | Optional: `{"title": "Hidden Keep"}` gives the stage a dungeon map (see [The dungeon map](#the-dungeon-map)); the title (up to 40 characters) shows above its floors. Without it the map screen shows the sea chart, as in the game's caves. |
| `switches` | Optional: switch names given a number of their own, `{"library-door": 12}` (0 to 63; see [Switches and puzzles](#switches-and-puzzles)). Without it the port numbers the names. |

Every room must be reachable: from where Link comes in (the entries' rooms, room 0 without entries) through
doors, joins and exits. Check names a room that can't be reached.

A package declares up to 4 stages.

### Choosing a template

The editor's `list_stage_templates` command (and the template list of **Stages > New stage**) lists the stages
of your own game files: their rooms, whether they have a **sky**, the kinds of door they have models of
(`knob`, `boss`, `small_key`, `shutter`) and whether their music can be borrowed. `"sky": true` lists the
open-air ones; `"door": "boss"` the ones with a boss door.

- **A stage in the open** (an island in the sky, a mountain top) needs a template with a sky. Its rooms show
  the sky wherever the ground model leaves it open. For the light of a place of the game (the sea's, through
  the day), add `"light"` (see [Light](#light)). The Tower of the Gods' outside stage (`GTower`) has a day
  sky and the knob and boss doors; Dragon Roost's mountain path (`Adanmae`) follows the time of day; the
  Forsaken Fortress tower (`M2tower`) is always night. Twenty-one stages have both a sky and a boss door.
- **A cave or dungeon** needs a template with the doors it uses: Cave01, M_NewD2, kindan and Siren have all
  four.
- A room's `kit` can be a room of any stage; the template's own rooms keep the template's lighting best.

### Light

A stage is lit as its template is: the template's colour sets for each time of day, its palettes and its sky
colours. Some templates have a light of their own whatever the hour (the Tower of the Gods' outside stage is
always a dusky blue). `"light"` takes the light from another place of the game instead: the stage's colour sets,
palettes, sky colours and lights are that stage's, and every room is lit as that stage's room `room` (a square
of the Great Sea: `{"stage": "sea", "room": 44}` is Outset Island's). The stage then follows the game's clock as
that place does: bright at noon, golden in the evening, dark at night. The template still gives the sky's models,
the camera and the doors.

A stage in the open reached from the sea (a hall under an island, a mountain top) can take `"light": {"stage":
"sea", "room": 44}`, so it has the same light as the sea round Outset that Link came from.

Each light comes with its stage's fog, which the game sets for that stage's rooms: an indoor light (a house, a
cave) fogs from a few metres, so a big room (30 m and more) fades into the fog colour at its far side. Set
`fog_near` and `fog_far` ([Light fields](#light-fields)) to fit the fog to the room, or try a few `light` stages and
keep the one whose fog the room fits (the Rime Observatory's 36 m hub kept Windfall's house `Orichh` room 0). A
stage without a light of its own can't lend one: the build says "the light stage has no light of its own" (the Rime
Observatory's tests met `kenroom`, `Hyroom`, `Ekaze` and `Edaichi`).

#### Light fields

A light (the stage's `light`, a named light of `lights`, or a room's own `light`) is an object of these fields, all
optional:

| Field | |
|---|---|
| `stage`, `room` | The row of a game stage's light it starts from: `{"stage": "M_NewD2", "room": 4}` is Dragon Roost's dark room. `room` alone (in `lights` or a room's light) is a room of the stage's own light (the `light` stage's, or the template's). Neither: the room's light as the stage gives it (for a named light: the light of the first room that names it, so all its rooms have the same palettes). |
| `actor_ambient` | `"#rrggbb"`: the ambient colour of Link, enemies and the other actors (the side the light doesn't reach). |
| `actor_light` | `"#rrggbb"`: the colour of the light on Link and the actors (the lit side: his hat's top, his shoulders). |
| `ambient` | `"#rrggbb"`: the room model's ambient colour (also the doors'). |
| `light_colour` | `"#rrggbb"`: the room model's light colour: the kit materials multiply the texture and the vertex colours by it. |
| `fog_colour` | `"#rrggbb"`: the fog's colour, which far surfaces fade into. |
| `water_colour` | `"#rrggbb"`: the colour of the room's water layer where it is solid (see [A colour for the water](#a-colour-for-the-water)), and of its splashes. |
| `fog_near`, `fog_far` | Metres from the camera where the fog starts (-500 to 5000) and where it is full (1 to 10000; above `fog_near`). |
| `light_from` | `{"x", "y", "z"}` (game units, in the room): where the room's main light comes from. Link, the actors and the room are lit from there (the game's light vector, `LGTV`; Nintendo's caves put it high above, Abesso's at (-1000, 20000, 0)). Without it a room has its kit room's, or the sun's and moon's when the kit room has none. |
| `light_power` | How strong that light is, 0 to 10 (Nintendo's rooms: 0.8 to 1). |
| `light_hd` | `[a, b]`, 0 to 10: two more numbers of the light vector the HD game reads; Nintendo's rooms set both to the power. In the test, 3 instead of 1 gave Link a longer, darker shadow. |
| `light_tint` | `"#rrggbb"`: the light vector's colour (white in all of Nintendo's rooms); a red one darkens a green tunic. |
| `light_flicker` | 0 to 255: how much the light wavers (0 in Nintendo's rooms). |

The fields replace those of every palette of the row it starts from (each time of day and weather); the rest of the
palette stays as the row has it. The `light_*` fields are the room's own whatever its palettes: a named or stage light gives them to each of its rooms. Dragon Roost's lower rooms, for comparison: actor ambient `#782900`, fog `#35481a`
from 0 to 55 m; its dark room is black with fog from 8 to 30 m; the outside face has 360 m of fog.

How much a room's colours show depends on the kit material: most take the light colour fully, but some glow by
themselves and hardly change (Cave01's lava-lit wall material `E3mR02roomKB_v` keeps its orange under any light; the
floor's `lambert2_v` takes it). Try the light on the materials the room uses. The kit room's own light vectors also stay (a lava kit's orange glow
from below): a room on a lava kit stays lit orange from below even with Dragon Roost's black dark-room light, while
Link and the actors go dark. The game's palette has more fields than
these (the lit side of the water, the room's third and fourth model, and the sky colours): they stay the row's.

### Point lights

A lantern by a door, a fire in a hearth, a glowing crystal: `"point_lights"` in a room places coloured lights that light
the room's model and the actors near them, as the game's lanterns and torches do (the game's own point lights; it holds 200
in all).

```json
{"room": 0, "point_lights": [
  {"id": "ledge-lantern", "position": {"x": 1200, "y": 180, "z": -400}, "colour": "#ffa040", "intensity": 1.5,
   "radius_m": 8, "flicker": 0.6, "night_only": true}
]}
```

| Field | |
|---|---|
| `id` | A name of your own (letters, digits, `_`, `-`). |
| `position` | Where the light is, in the room (game units). |
| `colour` | `"#rrggbb"`, default `#ffc878` (a warm lamp). |
| `intensity` | 0.1 to 4, default 1: how bright the colour shines (at 1 a full red is as bright as the red of the game's lanterns). |
| `radius_m` | 1 to 50 metres, default 6: how far it reaches. |
| `flicker` | 0 to 1, default 0: how much it wavers (a lantern's flame is 1). |
| `night_only` | `true`: lit from 18:00 to 6:00 only, as the game's town lamps. |

- A light shines while Link is in its room or a room loaded with it, as an actor there would.
- The HD game draws every point light in a pass of its own over the whole picture (the game's lanterns too), with a soft
  falloff of its own: there is no limit of lights per wall or floor piece, and no need to split the ground round them.
  Measured: 16 lights in one room at intensity 0.45 to 0.65 all draw as soft glows, on the floor and on a wall beside
  them. How far a glow shows is mostly its intensity's doing; `radius_m` 3 and 12 gave glows of about the same size.
- Up to 16 a room. The lights are the port's: no actor and no model. Put a lantern, a torch or a lamp (a decoration) at
  the same place for something to see; a `light` actor's own glow stays its own colour.

### Light per room

Nintendo's dungeons light every room: each room of Dragon Roost Cavern, the Forbidden Woods and the Tower of the Gods
has its own entry in the stage's light table, and the game changes to it when Link goes through a door: the colours
blend to the next room's as the door opens, so Link walks into the new light. The rooms come in families: the rooms of one wing
or purpose share the ambient, the fog colour and the light colour, the fog's distance follows the room's size, and a
few rooms get a palette of their own (a dark room, a room open to the sky, the boss door's room). The Tower of the
Gods' servant wing, for example, shares a teal fog and a blue light, its Armos rooms are warm and its big key room
purple-grey.

A mod stage does the same with `lights` and the rooms' `light`:

```json
"lights": {
  "hall":      {"ambient": "#3a3046", "light_colour": "#c8d8ff", "fog_colour": "#18202e", "fog_near": 0, "fog_far": 60},
  "reservoir": {"ambient": "#102a2c", "light_colour": "#5a8cff", "fog_colour": "#003335", "fog_near": 0, "fog_far": 45},
  "dark":      {"stage": "M_NewD2", "room": 4}
},
"rooms": [
  {"room": 0, "light": "hall", ...},
  {"room": 1, "light": "hall", ...},
  {"room": 2, "light": "reservoir", ...},
  {"room": 3, "light": {"fog_colour": "#000000", "fog_near": 5, "fog_far": 25}, ...}
]
```

- A room's `light` is the name of one of the stage's `lights`, or a light of its own (the fields above).
- Rooms naming the same light share one set of palettes, as a family of Nintendo's rooms does; every room still has
  its own entry, so the game blends when Link walks from one family into another.
- A room without `light` keeps the light it has without one (the stage's `light` and its fields, or the template's).
  A stage without any room light builds exactly as before.
- The game's tables count in bytes: a stage's lights may use up to 255 colour sets and 255 palettes, the template's
  own included (Dragon Roost has 25 and 40). A light that starts from a row with a palette per time of day copies
  them all: share named lights rather than giving every room a slightly different one. The lights may borrow rows
  from up to 4 stages of the game (the stage's `light` included).
- Check reports an unknown light name, a colour that isn't `"#rrggbb"`, fog distances out of range or `fog_near`
  not below `fog_far`.

### Rooms

| Field | |
|---|---|
| `room` | The room's number: 0 for the first, then 1, 2, ... |
| `kit` | A room of the game whose materials, textures and light the room uses: a room number of the template, or `{"stage": "M_NewD2", "room": 3}` for a room of any stage. Default: the template's room of the room's own number. |
| `ground` | The room's model: a `.glb` file of the package (see [The ground model](#the-ground-model)), or `"kit"`: the kit room itself, its models and its collision, as the game has it. |
| `material` | Optional: the kit room's material the model is drawn with. Default: the kit room's main material, the one most of its triangles use. |
| `materials` | Optional: the model's material names mapped to kit materials (up to 64), for a model with several materials. A model material that is also a kit material's name is drawn with that one. |
| `textures` | Optional: up to 8 kit textures whose pictures this room replaces with the package's own PNGs, `{"<kit texture>": "assets/<name>.png"}` (see [New pictures for kit textures](#new-pictures-for-kit-textures)). |
| `extra_materials` | Optional: up to 64 new materials of the room's own, each a copy of a kit material with new pictures, `{"<new material>": {"from": "<kit material>", "textures": {"<kit texture>": "stage-tex/<name>.png"}}}`, for more surfaces than the kit room has texture slots (see [Extra materials](#extra-materials)). |
| `packed_textures` | Optional: `true` stores all the room's own pictures the way the game stores its own, in about an eighth of the memory; a list (`["stage-tex/wall.png"]`) only those (see [Packed pictures](#packed-pictures)). Without it they are stored exactly. |
| `spawns` | 1 to 8 spawn points: `point` (0 to 99, unique in the stage), `position`, `angle` in degrees (0 faces +z, 90 faces +x) and `start`: `stand` (the default), `fall` (Link drops in from above) or `door` with `door`, the index of a door between the spawn's room and another room in the stage's `doors` (0 = the first): Link comes through that door out of the spawn's room into the room on its other side, as the game's dungeon rooms are entered (its `SHUTTER_START`): he appears in the doorway, the door opens, he dashes a step through and it closes behind him. So list a door spawn in the room he comes from; an exit or warp to it names that room and its point (`place_in_stage` does this for you: standing in the room he comes into). The port puts a door spawn in the doorway itself, facing the other room (the game looks for the door within 10 units of the spawn). The door must be plain (`lock` `none`, no `back_switch`): a lock or bars would stay shut. |
| `exits` | Up to 8 exits: an `id`, a `box` (`min` and `max` corners) and the place it leads `to`. |
| `actors` | The game's actors (see [Actors](#actors)), up to 474 points of them, as long as the rooms loaded together fit the game's heaps and tables ([How many actors a room holds](#how-many-actors-a-room-holds)), and on top of them up to 24 decorations and ambient effects (see [Decorations and ambient effects](#decorations-and-ambient-effects)). A chest or darknut can have `then` (see [A quest through the stage](#a-quest-through-the-stage)). |
| `floor` | Optional: the dungeon map's floor the room is on: 1 (1F, the default) to 5, or -1 (B1) to -5. |
| `map_image` | Optional: a PNG of the package drawn as the room on the dungeon map in place of the picture made from its floor (see [The dungeon map](#the-dungeon-map)). |
| `light` | Optional: the room's light: the name of one of the stage's `lights`, or a light of its own (see [Light per room](#light-per-room)). Default: the stage's light. |
| `cameras` | Optional: up to 8 camera zones, boxes of floor where the camera takes a set-up of its own: a fixed shot, an eye that follows Link, the tower camera or a closer follow camera (see [Camera zones](#camera-zones)). |

An exit's box marks floor: the ground's floor triangles whose middle lies in the box take Link to the exit's
place when he steps on them, the way the game's own caves are left. Walls and ceilings in the box don't
count, and an exit whose box covers no floor is an error. Make the box a little taller than the floor so
uneven ground stays inside.

A place `to` is:

- a place of the game: `{"stage": "sea", "room": 34, "point": 1}`;
- a spawn of the same stage: `{"room": 1, "point": 3}` (no `stage`);
- a spawn of another of the package's stages: `{"stage": "stage:<id>", "room": 0, "point": 0}`.

A kit room used as it is (`"ground": "kit"`) keeps its floors, walls and its surfaces (lava burns, water
is swimmable); its own ways out of its stage are removed, and the room's `exits` boxes work on its floor as
on a model's. Its actors are not taken over: place the ones you want with `actors`. A kit room of another
stage than the template is lit by the template's first room's light.

### Doors

```json
{"position": {"x": -1000, "y": 0, "z": 0}, "angle": 90, "rooms": [0, 1], "lock": "small_key"}
```

A door stands at `position`, turned by `angle`, between the two `rooms` it joins. Its front, the side `angle`
faces, is the first room's side. Leave an opening in both rooms' ground models where the door stands (the door
is 3 m wide and 3 m high). The port lists each room's door neighbours in the stage's room table, which the door
needs to open. `lock`:

- `none` (the default): the door opens when Link walks up to it and presses A.
- `small_key`: the door is locked; a small key opens it for good (the key is used up).
- `boss`: the boss door; the stage's boss key opens it.
- `shutter`: bars close the door until switch `switch` of the stage is on: a switch name or a number (see
  [Switches and puzzles](#switches-and-puzzles)).
- `enemies`: bars on the first room's side until that room's enemies are defeated, as the game's fight rooms
  do: Link comes in from the second room (that side is open), the bars close behind him, and they open for good
  when the last enemy falls. Put the enemies in the first room.
- `sealed`: bars that never open: a doorway that is closed for good (a door to nowhere, for the look).

`"back_switch": "shortcut"` puts bars on the second room's side until that switch is on, whatever the lock: a
one-way shortcut. From the first room the door opens as usual; from the second it stays barred until the switch
is on (an area switch on the first room's side, say, so the shortcut opens once Link has come round).

**A door in one room** (`"rooms": [0]`), as the game's doors out of a stage are: the room's model goes on behind
the door (a short passage). With an exit box on that passage's floor it is a door out: Link opens it, walks
through, steps on the exit and leaves the stage. With `"lock": "sealed"` it is a closed doorway (so a room's way
out doesn't end in the black fade of a tunnel). Its model shows the template's door (M_NewD2's stone door, say).
In the editor, `place_in_stage` with `"what": "door"` and `"to_room"` the room Link stands in places one (with its
`lock` and `switch`, a keep's door with a grille, say).

```json
"doors": [{"position": {"x": 0, "y": 0, "z": -500}, "angle": 270, "rooms": [1, 0], "lock": "enemies"},
          {"position": {"x": 0, "y": 0, "z": 500}, "angle": 270, "rooms": [1, 0], "back_switch": "shortcut"},
          {"position": {"x": 4250, "y": -100, "z": -3450}, "angle": 270, "rooms": [0]},
          {"position": {"x": 2000, "y": 0, "z": 0}, "angle": 270, "rooms": [0], "lock": "sealed"}]
```

The template's stage must have the door's model: Cave01, M_NewD2, kindan and Siren have all four; a stage with a door its template lacks is left out with a message.
A small-key door needs a small key in a chest of the stage's save group, and a boss door the boss key; Check
says so when one is missing. The key counter shows in a stage with small keys.

### Actors

```json
{"id": "key", "actor": "chest", "item": "small_key", "position": {"x": -300, "y": -200, "z": 0}, "angle": 270}
```

A room's `actors` are the game's own actors, created by the game when the room loads:

| `actor` | |
|---|---|
| `chest` | `item`: `small_key` (in a small chest), `map` or `compass` (in a larger one), `boss_key` or `heart_container` (in the big chest), or one of [the game's items](#chest-items). Link opens it from its front (the side `angle` faces). Each chest opens once per save. With `appears_on_switch`, `appears_when_enemies_dead` or `locked_until_switch` it waits (see [Switches and puzzles](#switches-and-puzzles)). |
| `chuchu` | `variant` `green` (default), `red`, `blue`, `yellow` or `black`; `rime` is a green ChuChu for a guest mod (see [Enemy variants for guest mods](#enemy-variants-for-guest-mods)). |
| `bokoblin` | `variant` `stick` (default), `shield` or `machete`. With a `path` it patrols (see [Patrolling Bokoblins](#patrolling-bokoblins)). |
| `searchlight` | The Forsaken Fortress's searchlight: see [Searchlights](#searchlights). |
| `keese` | `variant` `normal` (default) or `fire`. |
| `darknut` | `variant` `darknut` (default), `shield`, `helmet` or `mighty`. |
| `armos` | The stone Armos (`amos2`): it wakes when Link comes within `wake_radius` metres (1 to 25, default 6) and in its line of sight, hops after him, and is beaten from behind. `wakes_on_switch`: it sleeps until that switch is on (see [Enemies](#enemies)). |
| `peahat` | The Peahat (`p_hat`): it hovers where it is placed and dives at Link. `notice_m` (1 to 25, default 10) and `notice_height_m` (1 to 25, default 5): how near across and up or down Link must come. `variant` `star_gyre` is a Peahat for a guest mod. |
| `wizzrobe` | The red Wizzrobe (`wiz_r`): it appears and vanishes round where it is placed and casts fire at Link. `path`: 2 to 16 points `{x, y, z}` it blinks between instead; `appears_on_switch`: it is not there until that switch is on. `variant` `astromancer` is a red Wizzrobe for a guest mod. |
| `pot`, `big_pot` | A pot Link can lift and throw. `drops`: what is in it (default nothing, see [What pots hold](#what-pots-hold)). |
| `tree` | The game's own trees, with their own collision, sway and cutting: `variant` `small` (default; one small tree), `small_3` or `small_5` (a group), `bushy`, `large` (the big leafy tree; `"scale"` 0.5 to 1.5 sizes it) or `palm`. |
| `lava` | The game's lava: its glowing, moving surface, drawn at the actor's height over an area `size` (`{"x": ..., "z": ...}`, game units, 100 to 25500 each, centred on its position, along the x and z axes: the game ignores `angle`). It is only the picture: give the room's model a `col_lava` surface at the same height (see [Lava](#lava)). |
| `heat_shimmer` | The heat haze over the game's lava (Dragon Roost's): the picture shimmers while Link is in the room. One per room is enough. |
| `crystal_switch` | The game's crystal switch (`SW_HIT0`): a sword, an arrow, the boomerang or a bomb turns it on. `sets`: its switch. `seconds` (0.5 to 127): it goes off again after that long; without it, it stays on. `hold`: a switch that keeps a timed one on for good (default: the switch of an `and_switch` it feeds). `camera`: a camera shot of what it does, the first time it is struck ([A crystal switch's camera shot](#a-crystal-switchs-camera-shot)). Without `sets` it is a crystal that does nothing (a boomerang target). |
| `floor_switch` | The game's floor switch (Dragon Roost's, `Kbota_A`). `sets`: its switch. `weight`: `light` (default: Link, a pot) or `heavy` (Link in Iron Boots, or a push block: [Push blocks of any size](#push-blocks-of-any-size)). A plate's middle stands about 35 cm proud while it is up: a block pushed onto it steps up and sinks with it. `stays_down`: `true` (default: it latches) or `false` (only while something stands on it: the switch goes off when it springs back up; light only). `scale` (1 to 3): a larger plate (1.2 m square at 1, 3.6 m at 3). The game counts something as standing on it only when its middle is well inside the plate's top: measured with a big pot, within about 0.4 m of the middle at `scale` 1, 0.7 m at 2 and 1.1 m at 3. A pot set down by hand lands about half a metre in front of Link, so a plate that takes one should have `scale` 3. |
| `torch` | The game's torch (`bonbori`). `style`: `stand` (default, Dragon Roost's iron stand), `wooden` (the Tower of the Gods' wooden one) or `wall` (the flame alone: put it on a sconce or brazier of your model). Without `sets` it burns for good (`"lit": false`: it starts unlit and Link can light it; nothing reads it). With `sets` it starts unlit, and lighting it (a burning stick, a fire arrow) sets the switch. `seconds` (0.4 to 84): it goes out again after that long, and its switch goes off; `hold` as for a crystal switch. |
| `light` | A warm point light, the torches' light without a flame: for a lantern or a glowing crystal in your model. `brightness` (0.5 to 3, default 1): how strong and how far it lights (the game's light power follows the torch's size). Its colour is always the torches' warm one: the game's lights take no colour from their parameters (see [Decorations and ambient effects](#decorations-and-ambient-effects)). |
| `decoration` | One of the game's props: statues, flags, furniture, crates, jars, ice (`variant`, see [Decorations and ambient effects](#decorations-and-ambient-effects)). |
| `ambient` | One of the game's ambient effects: snow, dust motes, fireflies (`variant`, see [Decorations and ambient effects](#decorations-and-ambient-effects)). |
| `and_switch` | The game's AND (`AND_SW0`): when every switch of `inputs` (1 to 16) is on, it sets `sets`. `mode`: `once` (default: it stays on) or `while` (it goes off again when an input goes off). It runs while its room is loaded: put it in the room where its result is needed. |
| `area_switch` | An invisible cylinder (`SW_C00`): Link walking into it sets `sets`. `radius` (40 to 2580, default 200) and `height` (10 to 2550, default 200) in game units, its bottom at `position`. `once`: `true` (default: it stays on) or `false` (only while Link is inside). |
| `fire` | The game's pedestal fire (Dragon Roost's, `Fire`): it burns Link. `stops_on`: it goes out while that switch is on and lights again when it goes off, each time with the game's short camera shot of the fire (`fire_off_cam`, see [Gates and camera shots](#gates-and-camera-shots)); without it, it burns for good. |
| `shutter`, `big_gate`, `drop_ladder`, `rising_stairs`, `light_bridge` | Gates that open on a `switch`, with the game's camera shot: see [Gates and camera shots](#gates-and-camera-shots). |
| `moving_platform`, `elevator`, `rotating_platform`, `floor_spikes`, `blade_trap`, `spike_wall`, `beamos` | See [Moving platforms and traps](#moving-platforms-and-traps). |
| `lava_flame` | The game's lava flame (`Yfire00`): a pillar of fire that bursts from the lava every few seconds and burns Link. `timing`: `a` (default) or `b` (the other beat: two flames side by side take turns) or `steady` (on its own clock, every four seconds or so). Place it on the lava's surface. |

A heart container from a mod's chest raises Link's maximum hearts in the player's real save file, as the
game's own do, and turning the mod off does not take it back. Give one deliberately: one per boss room at
most, and say so in the package's description.

### What pots hold

`"drops"` says what comes out when a `pot`, a `big_pot` or one of these decorations breaks: `water_jar`, `barrel`, `stool`,
`skull`, `bucket`, `rock`, `crate`, `pillar`. Without it they are empty, as before the field existed.

```json
{"id": "pot-1", "actor": "pot", "position": {"x": 300, "y": 0, "z": -200}, "drops": "random"}
```

| `drops` | What comes out |
|---|---|
| `none` | Nothing (the default). |
| `random` | The game's table for Link's health (below): for pots between fights. |
| `supplies` | The game's mixed table, the same at any health. Of 16: 2 hearts, 2 small magic jars, 2 green rupees, 1 of 10 arrows, 1 of 5 bombs, 8 nothing. |
| `heart` | A heart, every time. |
| `rupee` | A green rupee. |
| `magic` | A small magic jar. |
| `arrows` | 10 arrows. |
| `bombs` | 5 bombs. |

`random`, of 16 pots on average:

| Link's health | Heart | Green rupee | Blue rupee | Nothing |
|---|---|---|---|---|
| above 80 % | 1 | 4 | | 11 |
| 41 to 80 % | 3 | 3 | | 10 |
| 21 to 40 % | 6 | 3 | | 7 |
| up to 20 % | 11 | | 1 | 4 |

These are the game's own rules, so they hold here too: at full health a heart is a green rupee, and so are magic, arrows and
bombs while Link has no magic meter, bow or bombs. The pots are full again when the room loads again. When a player must not
run out of something a puzzle needs, put in a fixed one.

### How many actors a room holds

A room has **474 points** for its actors, as many actors as Nintendo's fullest room places (Outset; most of them grass and
flowers), and up to 24 decorations and ambient effects on top (those have no points). What really limits a room is what the
game can hold: the rooms it loads together (see below) must fit its actor heap and its tables, or the stage is refused.

| Points | Actors |
|---|---|
| 1 | `pot`, `big_pot`, `tree`, `chest`, `light`, `heat_shimmer`, `crystal_switch`, `floor_switch`, `area_switch`, `and_switch`, `moving_platform`, `elevator`, `rotating_platform`, `spike_wall`, `blade_trap`, `big_gate`, `drop_ladder`, `light_bridge` |
| 2 | `chuchu`, `keese`, `peahat`, `armos`, `torch`, `fire`, `lava_flame`, `floor_spikes`, `shutter`, `beamos` |
| 4 | `bokoblin`, `darknut`, `wizzrobe`, `rising_stairs`, `lava` |

One point more is refused, with what the points went on: `room 3: the room's actors (its decorations aside) take 476 points
of the 474 a room holds (119 bokoblin x 4)`. `check_stage` gives each room's points (`room_actors`). A stage made for an
earlier limit (16 actors, then 64 points) keeps fitting.

**Rooms loaded together.** The game loads the rooms behind a room's doors and joins with it, and runs all their actors,
seen or not. They share the game's actor heap (10 MiB: when it is full the game **crashes** while it makes the next actor),
its object heap and its fixed tables, which leave out what they can't hold without a word. A stage is refused when the
actors of a room and its neighbours together would need more than:

| What | The game has | A stage may use | A pot | A light | A ChuChu | A Bokoblin | A Darknut | A Wizzrobe |
|---|---|---|---|---|---|---|---|---|
| actor heap | 10 MiB | 8.5 MiB | 11 KiB | 1 | 61 | 66 | 133 | 180 |
| bodies (what Link bumps into, cuts, lifts) | 256 | 240 | 1 | | | 1 | 1 | |
| attack shapes | 256 | 240 | | 1 | | | 1 | 3 |
| targets (what Link can lock on to, hit) | 768 | 752 | 1 | 1 | | 4 | 13 | 4 |
| colliders | 1280 | 1264 | 1 | 1 | 1 | 5 | 14 | 4 |
| collision models (platforms, chests, gates) | 256 | 240 | | | | | | |
| lights | 200 | 192 | | 1 | | 1 | | 3 |

and half of the object heap (20 MiB). The rest stays for Link, his items, bombs and drops. Every kind's share is in
`runtime/src/mods/room_actor_budget.h` (a moving platform or chest takes a collision model, a torch an attack shape, a
light and two targets; a Bokoblin and a Darknut count their weapon and armour; a rising staircase one collision model a
step); a kind nobody has measured counts as the worst of each. The refusal says what is over: `room 0: the game runs the
actors of every room loaded with it (rooms 0, 1, 2, 3) and they would need more than it has: bodies 244 of 240`.
`check_stage` gives what each room's neighbourhood uses (`room_actors[].loaded_use`). So a room alone holds, for example,
240 pots, 48 Wizzrobes or 57 Darknuts; 200 pots, 190 lights and 84 trees make a room of 474 points that fits.

Measured in such rooms (2026-12-05, a ground of 39,210 visible triangles, M3 Max, uncapped): 200 pots, 190 lights and 84 trees
take 11 ms more of the game thread than the empty room (17.3 ms a logic step; the lights most of it); 240 pots 4 ms more; 52
Wizzrobes used 9.2 of the actor heap's 10 MiB (so they count 180 KiB each and 48 is the most), 57 Darknuts 7.4. None of these
rooms crashed. A full room of real actors is much heavier than Nintendo's 474, which are mostly grass: expect a Steam Deck or
a phone to slow down in it.

Your own SDK v3 actors in a stage's room have 64 points of their own, all enabled packages together, as in the game's own
rooms, which already hold Nintendo's actors ([mod SDK v3](mod-sdk-v3.md)).

Where the numbers come from (measured 2026-12-02 in the port, US game, 30 fps, uncapped, Apple M3 Max; the code is
`runtime/src/mods/room_actor_budget.h`):

- **Nintendo's rooms.** The 95 rooms of the five dungeons place 19 actors in the middle, 43 in the fullest tenth and 72 at
  most (Dragon Roost's hub: 24 pots and stones, 8 torches, 17 invisible tags, 18 set pieces, 4 enemies), grass and flowers
  aside. 58 of the 95 have more than 16. Enemies are far fewer: up to 4 to 6 Darknuts and Moblins outside two special
  rooms (17 in Hyrule Castle), up to 30 ChuChus or 27 Keese.
- **CPU time** of the game thread in a logic step, per actor: a pot, switch, platform or spike tile 15 to 30 us, a torch or
  Beamos 40, a ChuChu, Keese, Armos or Peahat 25 to 55, a Bokoblin 100 to 150, a Darknut 95 to 130 (the Mighty one 260), a
  Wizzrobe 140 to 300. Full rooms of 64 points take 0.9 to 2.4 ms more than an empty one (pots, ChuChus, Bokoblins, Darknuts,
  a mix); Nintendo's fullest dungeon rooms take 3.6 ms more (Dragon Roost's hub, the Forbidden Woods' first hall). So a
  device that runs those at full speed should run a full room too. The exceptions are 16 Wizzrobes (up to 5 ms) and 16
  Mighty Darknuts (about 4 ms): the former limit allowed them, so they still fit, but use fewer. Only the Mac was measured:
  expect a Steam Deck or a phone to need several times as long for all of these.
- **What breaks first** is memory, not speed: actors live in a 10 MiB heap all loaded rooms share (a pot 11 KiB, a torch 34,
  a ChuChu 61, a Bokoblin 67, a Darknut 133, a Wizzrobe 170). When it is full, the game **crashes** while it makes the next
  actor. 6 rooms of 16 Darknuts loaded together do that (4 such rooms ran); so do 9 rooms of 32 mixed actors (9 rooms of 16
  ran). One full room takes at most 2.7 MiB.
- **The game's fixed tables** fail without a word: 256 collision models (of 270 platforms 255 appear; a spike tile and a
  shutter take two), 256 bodies (of 300 pots 44 can't be touched), 256 attack shapes and 200 lights, for everything loaded.

To measure again: `WWHD_ROOM_LOAD_TRACE=<file>` writes the live actors, these tables, the heaps and the CPU time per process
every 30 logic steps (`runtime/src/room_load_trace.cpp`).

### Decorations and ambient effects

```json
{"id": "pillar-w", "actor": "decoration", "variant": "pillar", "position": {"x": -600, "y": 0, "z": 900}, "angle": 180},
{"id": "banner", "actor": "decoration", "variant": "tapestry", "position": {"x": 0, "y": 650, "z": 980}, "angle": 180, "scale": 0.8},
{"id": "snowfall", "actor": "ambient", "variant": "snow", "position": {"x": 0, "y": 0, "z": 0}, "radius_m": 12, "height_m": 8}
```

Rooms can be dressed with the game's own props (`"actor": "decoration"`) and ambient effects (`"actor": "ambient"`).
Each is chosen by its `variant`. They are the game's actors with their models, collision and behaviour. Each one
works on its own: no switch, event, path or parent actor is needed, and each loads its own object archive.

A room holds up to 24 of them on top of its actors' points. At most 4 can be ambient effects (a `heat_shimmer` counts
as one): that is the port's particle budget. A room has at most one snow or dust area, because the game shows one
weather at a time.

`position` and `angle` place a decoration (props face the way `angle` points, like a chest). `scale` sizes the
variants that have a range below; the others keep the game's size, because their collision would not follow.
Collision is the game's own: *solid* means Link stands on it and can't walk through it, *body* means he bumps into
a cylinder, *none* means he walks through it.

| `variant` | | Collision | `scale` |
|---|---|---|---|
| `knight_statue` | Hyrule Castle's knight statue on its brick plinth. Without `scale` it is 0.5 (about 4 m tall); at 1 it is the castle's, taller than an 8 m room. | none | 0.2 to 1 |
| `stone_tablet` | The islands' stone tablet, about 1 m tall. | solid | |
| `pedestal` | The Tower of the Gods' statue pedestal, an octagonal drum (it never sinks or rises). | solid | |
| `pillar` | The Tower of the Gods' stone pillar with its golden top. A bomb or the Skull Hammer topples and breaks it. It takes `drops`. | solid | |
| `tapestry` | A hanging cloth on a golden rod. `position` is the rod, so hang it high (y 500 to 700 in an 8 m room). It sways, and fire (a fire arrow, a burning stick) burns it away. | solid | 0.5 to 2 |
| `pennant` | The small red flag on a pole (the flight platform's). It flutters. | body | 0.5 to 2 |
| `table`, `long_table` | Brown wooden tables. They drop onto the floor below. | solid | |
| `fence`, `fence_tall` | Dragon Roost's wooden barricade, one or two tiers. A sword cuts it and fire burns it. | solid | 0.5 to 2 |
| `crate` | A wooden crate. Link pushes and pulls it; a bomb breaks it. It takes `drops`. | solid | 0.4 to 2, or a size: [push blocks](#push-blocks-of-any-size) |
| `black_block` | Dragon Roost's carved black push block. | solid | 0.4 to 2, or a size |
| `golden_box` | The Tower of the Gods' carved golden block, pushed and pulled. | solid | 0.4 to 2, or a size |
| `mossy_block` | A carved stone block edged with moss (`Ecube`), pushed and pulled. Its picture has the sides and the top apart, so a package's own picture can give it a top of its own. | solid | 0.4 to 2, or a size |
| `water_jar`, `barrel`, `stool`, `skull`, `bucket` | Things Link lifts, throws and breaks, as the pots. They take `drops`. | body | |
| `rock` | A small rock Link lifts and throws. It takes `drops`. | body | |
| `ice_block` | A green block of ice. Fire melts it away. | solid | 0.5 to 2 |
| `lamp` | An oil lantern with a flame and its warm light. `position` is where it hangs from (it hangs about 1 m below), so place it high. A gust puts it out. | body | |

Ambient effects:

| `variant` | |
|---|---|
| `snow` | Snowflakes falling inside a cylinder while Link is in it: the game's weather tag. `radius_m` (1 to 120, default 10) and `height_m` (2 to 120, default 10) are measured from `position` (put it on the floor). |
| `dust` | Floating motes (the Forbidden Woods' spores, a soft cyan) while Link is in the room. The same cylinder fields as `snow`. |
| `fireflies` | Fireflies drifting round the spot, each with a small cyan point light. `count` sets how many (1 to 16, default 4). |

Things that move are the game's, with the game's rules:

- Link can push a crate or block onto a `floor_switch`, or carry a jar or barrel there, and it may hold the switch
  down as a pot does (a sized block too: [Push blocks of any size](#push-blocks-of-any-size)). Keep liftable and pushable decorations out of a room whose puzzle is a floor switch, unless
  they are the answer.
- They have no save flag, so a broken pillar, crate or fence, a burnt tapestry or a melted ice block is back the
  next time the room loads.

#### Push blocks of any size

```json
{"id": "stud-1", "actor": "decoration", "variant": "mossy_block", "position": {"x": -2400, "y": 0, "z": -300}, "width_m": 1.1, "height_m": 0.55},
{"id": "small-crate", "actor": "decoration", "variant": "crate", "position": {"x": 600, "y": 0, "z": 0}, "scale": 0.6}
```

The game's push blocks (`crate`, `black_block`, `golden_box`, `mossy_block`) are 1.5 m cubes that move 75 cm, half
their width, with each push or pull. In a mod stage they can be any size from 0.6 to 3 m wide and 0.35 to 3 m high:

- `scale` (0.4 to 2) sizes the whole cube: 0.6 is a 90 cm block.
- `width_m` and `height_m` give the width (on both sides) and the height in metres, each on its own: a 1.1 m wide,
  0.55 m high stud. A block takes `scale` or the two sizes, not both; a size left out is the game's 1.5 m.

The port sizes everything of the block by the same factors: its model, its collision (Link stands on it and bumps into
it), the game's checks for the floor under it and for walls in its way, and its push step. **A push moves it half its
width**: a 1.1 m stud moves 55 cm a push and stops when a wall is less than one of its own steps ahead. Link takes hold
of it and pushes and pulls it as he does the game's blocks (by the stick, holding A); the block has no save flag, so
it is back at its place the next time the room loads, while a latched floor switch it pressed stays down.

- **Height.** Link takes hold of a block only when it reaches his lowest wall check, 30 cm above his feet (the
  game's player code), so a block is at least 0.35 m high; a lower one would be a step he walks over without a grip.
  A wall from 27 to 75 cm high is a ledge he hops onto when he walks into it for a sixth of a second; a higher block
  he climbs only after about half a second, the game's delay that leaves time to press A. A sized push block lower
  than 75 cm (a stud) gets the same half second: Link walks into it, A takes hold of it, and only when he keeps
  walking into it does he hop onto it (and stands on it, as on any ledge).
- **Floor switches.** A push block (sized or not) standing on a `floor_switch` presses it, a light or a heavy one. The
  game itself counts only Link in Iron Boots on a heavy plate; in a mod stage the port counts a push block too, so a
  heavy plate is one that blocks hold down and Link alone does not. The game's blocks look for walls in their way with lines from their middle and their corners, the bottom ones
  1 cm over the floor, so the floor switch's rim (3 cm high) stops a block at the plate's edge; in a mod stage the port
  takes a floor switch for no wall, so any push block (sized or not) can be pushed or pulled onto a plate.
  A block pushed onto a plate steps up onto its raised middle and sinks with it as the plate goes down; the plate's
  own short moment when it latches makes Link let go, so he takes hold again to push or pull on. The plate counts what stands near its middle (`floor_switch` above), so put it a whole number of pushes from
  the block along its sides. Check takes a block's grid point within 0.3 m of the middle at `scale` 1 and 0.9 m at 3,
  a little inside what the game takes: a plate with `scale` 3 holds any block up to 2.5 m wide wherever its grid falls.
- **Check** warns of a floor switch that is off every push block's grid in its room (with the distance), and, with the
  room's collision, of a block that doesn't fit where it stands, has no floor under it, can't move at all (a wall
  within one push on all four sides), or whose grid reaches a floor switch only through a wall.
- **Pictures.** The push blocks are `actor_textures` targets (the decoration's variant or the game actor:
  [mod-sdk-v3.md](mod-sdk-v3.md#textures-on-the-moving-pieces-and-gates-of-mod-stages)). `mossy_block` has the
  picture split in two: the left half is the four sides (the top row along their top edge), the right half the top
  (its left edge is the top's middle line, mirrored to both sides) and the bottom; so stone sides and a brass cap are
  one picture. The other blocks show one picture on every face.
- A sized block keeps the game's weight (it sinks and floats as the game's block of its kind). Its size is given in the
  scaled-actor table in tenths (the stage builder's room file); the port takes the manifest's exact size when the block
  is created, and Nintendo's stages, and blocks without a size, run the game's code unchanged.

**Light colour.** No light of the game takes its colour from its placement. The `light` actor and the torches
(`bonbori`) and the `lamp` use the game's fixed warm colour. The fireflies' light is a fixed cyan. The goddess
statues' lights are red, green or blue, but they come with the statue. A cold light for an ice lantern has to come
from the room's light (the stage's `light`, see [Light](#light)) and the kit's pictures. `brightness` (0.5 to 3)
sets how strong and how far the `light` actor lights.

**Not offered, and why** (all tried in a test stage):

- The game's steam vents (`Ystm0`), fog and rain (the weather tag's other effects): nothing showed in a mod stage.
- The shelf (`Otana`): it lay flat on the floor.
- The Forsaken Fortress flags (`MjFlag`, `SieFlag`): their cloth is a plain orange without a picture, and with
  the Fortress flag's picture the room's actors were not created.
- The light shafts (`Yfrlt00`): their archive isn't in the HD game.
- The water gush (`Ygush00`): a swirl disc without water.
- The unused Darknut statue (`Itnak`): its model isn't in the HD game, and the game halts.
- Statues with events (the Tower of the Gods' Beamos, the goddess statues, Hyrule's Link statue) and anything that
  needs a switch or a save flag (the Tingle statues).
- Hanging chains and icicles: the game has no standalone actor for them. Model them in the room.

### Enemies

The enemies are the game's own actors, made by the game from the room's table as in its own rooms: they fight,
drop their items and count for an `enemies` door or chest as the game's do. Their parameter words are the
game's (decoded from the decomp: `d_a_cc`, `d_a_bk`, `d_a_ki`, `d_a_tn`, `d_a_am2`, `d_a_ph`, `d_a_wz`); a
manifest names only the kind, the variant and these fields:

| Kind | Field | The game's parameter |
|---|---|---|
| `armos` | `wake_radius` (m) | byte 1: the radius it wakes in, in 100 units (default 6 m) |
| `armos` | `wakes_on_switch` | byte 2 = 1 (starts asleep), byte 3 the switch: it wakes when the switch comes on (a floor switch, a crystal) |
| `peahat` | `notice_m`, `notice_height_m` | bytes 1 and 2: how near Link must come before it dives (defaults 10 m and 5 m); it flies home once Link is `notice_m` + 8 m from its place |
| `wizzrobe` | `appears_on_switch` | byte 2: it is not there until the switch is on |
| `wizzrobe` | `path` | byte 3: a room path the port writes from the points; it blinks to them at random |
| `bokoblin` | `path`, `path_closed` | byte 2: a room path the port writes from the points, and type 0: it walks the path (`d_a_bk`'s patrol) |
| `bokoblin` | `sight_m` | byte 1: how far it sees Link, in 10 units (1 to 25 m; default the game's own) |
| `searchlight` | `path`, `path_closed` | byte 2: a room path the port writes from the points; the spot sweeps it |
| `searchlight` | `sets` | angle x's high byte: the switch it turns on when it finds Link (instead of the fortress's catch and jail) |
| `searchlight` | `caught` | angle x 0xFFFF: the fortress's catch; the stage's event list gets the fortress's catch events (`Search_Light_Find`, `_With_Barrel`, `_Wall`) and its stage change goes to the place instead of the jail (`majroom`) |
| `searchlight` | `stops_on` | byte 3: a switch that keeps it still and dark (otherwise one never set) |
| every enemy | `sets` | the switch its defeat turns on, and it stays defeated: a bokoblin's and a darknut's own death switch (`d_a_bk`, `d_a_tn`: home angle z's low byte), a wizzrobe's (byte 1); an Armos, ChuChu, Keese or Peahat has none in the game, so the port places the game's `ALLdie` beside it that waits for it alone (see [Defeated enemies set a switch](#defeated-enemies-set-a-switch)) |
| every enemy | `group` | the group an `enemies_dead_switch` or an earth shutter waits for |

### Day and night

An enemy, a pot, a piece of the puzzle kit or a decoration can be there only by day or only by night: `"time": "day"`
(6:00 to 18:00) or `"time": "night"`. These are the game's own layers: as a stage loads, the game picks layer 0 by day
and layer 1 by night (`dComIfG_play_c::getLayerNo`) and creates the room's actors of that layer (its `ACT0` / `ACT1`
lists) beside the ones that are always there, as its islands do with their night guards. The time counts as the stage
is entered: a fight goes on through the evening once Link is in it.

```json
{"id": "day-guard", "actor": "bokoblin", "time": "day", "position": {"x": -600, "y": 600, "z": 3700}},
{"id": "night-guard", "actor": "bokoblin", "variant": "machete", "time": "night", "sight_m": 6, "position": {"x": 450, "y": 600, "z": 5050}}
```

A gate, a moving piece and a chest are there day and night (their shots and paths are the stage's). An
`enemies_dead_switch` that waits for night-only enemies finds none by day and sets its switch at once: give it the same
`time` (Check warns).

### Patrolling Bokoblins

A Bokoblin with a `path` (2 to 16 points `{x, y, z}` in the room, where it stands on the room's floor) patrols it with
the game's own patrol, as the guards of the Forsaken Fortress do: it walks from point to point and turns round at the
ends, or goes round when `path_closed` is true. When it sees Link it comes after him and fights, and when he is gone it
walks back to its path. `sight_m` sets how far it sees him; the Forsaken Fortress's guards see 5.5 m. The game's own
patrol ignores that distance while it walks its path: it notices Link at a fixed 10 m, and only a standing Bokoblin
uses its own. On a mod stage, a patrol that gives `sight_m` notices him at that distance while it patrols, too (the
port gives it its own distance for its turn; with `WWHD_PATROL_TRACE=1` the log tells the distance each patrol
noticed Link at). A patrol without `sight_m` and the game's own Bokoblins keep the game's 10 m.

```json
{"id": "wall-guard", "actor": "bokoblin", "variant": "machete", "position": {"x": -800, "y": 700, "z": 0}, "sight_m": 5.5,
 "path": [{"x": -800, "y": 700, "z": 0}, {"x": 800, "y": 700, "z": 0}]}
```

Put the points on the floor the Bokoblin walks, and keep its legs in mind on a narrow wall walk: it walks straight from
point to point, so a corner needs a point of its own.

### Searchlights

`searchlight` places the Forsaken Fortress's own searchlight (`Search`): its lamp, the beam and the lit spot, with
the game's sound, from the game's own files. Its `position` is the lamp: put it on a tower or a wall, high above the
ground it sweeps.

```json
{"id": "tower-light", "actor": "searchlight", "position": {"x": 0, "y": 2600, "z": 3000}, "caught": {"room": 0, "point": 7},
 "path_closed": true,
 "path": [{"x": 1500, "y": 0, "z": 4200}, {"x": -1500, "y": 0, "z": 4200}, {"x": -1500, "y": 0, "z": 2200}, {"x": 1500, "y": 0, "z": 2200}]}
```

- `path`: 2 to 16 points on the ground; the spot moves from point to point at the game's pace (about 6 m a
  second), round and round with `"path_closed": true`, as the fortress's lights do. Without a path it stands still.
- What it does when it finds Link, one of these two:
  - `caught`: it catches him as in the fortress. The game's own catch plays (the alarm music, the camera above
    Link while he looks round and gives up, the same three shots as the fortress's: one for a barrel, one with his
    back to a wall), and then he is sent to this place instead of the fortress's jail: `{"room": n, "point": n}`, a
    spawn point of the stage, or with `"stage"` another stage (`"stage:<id>"` one of the package's, or a game stage).
    Put him somewhere out of the light's reach, as the fortress's jail is.
  - `sets`: the switch it turns on when it finds Link, instead of catching him. Anything that reads a switch can
    react (a gate, a chest that appears, a scene). It keeps following Link for a while, then goes back to its path.
- `stops_on`: a switch that, when it is on as the room is entered, keeps the light still and dark.
- `operator`: the id of a `bokoblin` of the room that works the light, as the fortress's lookouts do. It becomes the
  game's searchlight Bokoblin: it stands at the lamp and turns it while it keeps its post; when it leaves its post (it
  saw Link, it is fighting) or is defeated, the light stops sweeping at once, without a room reload (as the fortress's
  lights do). Give the Bokoblin `"sets"` the lamp's `stops_on` switch and the light is also dark from the next time
  the room loads. Its home must
  be within 6 m (600 units) of the lamp, as the game links only a nearer one, it works one lamp, and it is in no
  `group` (the game moves a lookout's home to its post, which a group can't follow). It needs a `path`:
  its way from its post, which it runs along when it notices Link (as the fortress's lookouts climb down their ladders).
- The light shines only at night, from 16:00 to 4:00, as in the fortress; by day it is dark.
- It turns switch 0 of the save group on as it starts: the game's searchlight does, when no lookout Bokoblin works it
  (`d_a_obj_search`: the switch of its missing lookout, which is 0). So in a save group with a searchlight the switch
  names never get number 0, and Check reports anything else that uses switch 0 by number there.
- The fortress's story flags stay as they are: its lights read and set them only with a lookout Bokoblin working them
  in the fortress's own events (its lights that come on in a cutscene); a mod stage's `operator` works its light without them.
- The game's own rules for a catch: Link must stay in the beam for half a second; within 20 m of the lamp he is
  never caught (he is too close to be seen); walls between him and the lamp hide him; standing still inside a barrel
  hides him too.

An Armos standing on a light floor switch presses it, as Link does (the game's Armos counts as something riding the
switch): a sleeping Armos placed on one (`wakes_on_switch`) holds it down from the start. An awake Armos chasing
Link hops, and in the test it never stood on a switch long enough to press it; a heavy floor switch takes only Link
with the Iron Boots. Not offered
in mod stages: the Seahat (it attacks only while Link sails) and the Wizzrobe summoners (their summons are the
port's world-mod pools).

### Enemy variants for guest mods

A guest mod (a code mod of the [SDK](mod-sdk-v2.md)) can make a new enemy out of a game enemy: hook its
execute, change what it does, swap its textures. The variants `chuchu` `rime`, `wizzrobe` `astromancer` and
`peahat` `star_gyre` are placed for such a mod: the game sees a green ChuChu, a red Wizzrobe and a Peahat (a
Star Gyre's word carries the marker 0x47 in byte 3, which the game never reads), and without the mod they stay
those. Where the word has no free byte (the ChuChu, the Wizzrobe), the mod asks the port which actor of the
manifest it is looking at:

```c
#include "wwhd_guest.h"
static wwhd_stage_actor_tag_v1 tag;
WWHD_HOOK(0x0210DD3C, on_chuchu, (u32 actor)) {           /* daCC_Execute */
    if (wwhd_stage_actor_tag(actor, &tag) == 1 && tag.kind[0] == 'c' && !__builtin_strcmp(tag.variant, "rime")) {
        /* a Rime ChuChu of a mod stage */
    }
}
```

`wwhd_stage_actor_tag` returns 1 with the actor's package (`mod`), `stage`, `room`, manifest `id`, `kind`,
`variant` (the kind's default when the manifest names none), its `appears_on_switch` and `wakes_on_switch`
(0xFF none) and a Star Gyre's `leash_m` (a field the game doesn't read: the mod's); 0 for an actor no mod stage's
manifest places (the game's own, a spawned one) or outside a mod stage; -1 on an older port. The port finds the
actor by the room it was made in and its home, the place the room's table gave it, so a moving enemy keeps its
tag. Call it from the game thread (a hook); it reads the manifest of the stage Link is in.

### Your own models in your stage

The package's own SDK v3 actors ([mod SDK v3](mod-sdk-v3.md): static or skinned models, with their paths, combat,
talk and code-mod behaviour) and room paths can stand in one of the package's stages: name the stage as
`"stage:<stage id>"` instead of a game stage.

```json
"models": [{"id": "creature", "kind": "skinned", "source": "assets/creature.glb"}],
"actors": [
  {"id": "wanderer", "kind": "mod", "model": "creature", "stage": "stage:keep", "room": 0,
   "position": {"x": -600, "y": 0, "z": 800}, "collision": {"radius": 35, "height": 140, "mode": "solid"},
   "path": {"points": [{"x": -600, "y": 0, "z": 800}, {"x": 600, "y": 0, "z": 800}], "speed": 150, "mode": "back_and_forth"}}
]
```

When the package loads, the port changes `stage:<id>` to the stage's game name, and from then on the actor is like
one on a game stage: it is made when Link enters its room, walks its path against the room's collision (your
ground model's, as the stage was built: it stops at your walls), and a code mod finds it with `wwhd_actor_find`.
Only the declaring package's own stages can be named; a stage that is not built (the player's game files can't make
it) leaves the package's world content out, with "actor X: the package has no built stage Y" in the log. An
actor's `room` must be one of the stage's rooms: in a room the stage doesn't have (renumbered or removed) the actor
never appears, and the log and Check (`check_stage`) warn with "actor X is in room N of stage Y, which has no room
N". The editor's actor commands (`add_actor`, `place_actor`) still place actors on game stages only.

### Chest items

Besides `small_key`, `map`, `compass`, `boss_key` and `heart_container`, a chest can hold these items of the game
(the chest fits the item: rupees and small things in the small chest, equipment in the big one):

- rupees: `green_rupee`, `blue_rupee`, `yellow_rupee`, `red_rupee`, `purple_rupee`, `orange_rupee`, `silver_rupee`;
  `heart_piece` (`piece_of_heart` is read too), `three_hearts`, `fairy`, `small_magic`, `large_magic` (the rupees'
  `rupee_green`-style spelling of world chests is read as well);
- ammunition: `bombs_5`, `bombs_10`, `bombs_20`, `bombs_30`, `arrows_10`, `arrows_20`, `arrows_30`;
- spoils and bait: `joy_pendant`, `skull_necklace`, `boko_baba_seed`, `golden_feather`, `knights_crest`,
  `red_chu_jelly`, `green_chu_jelly`, `blue_chu_jelly`, `all_purpose_bait`, `hyoi_pear`;
- equipment: `telescope`, `spoils_bag`, `grappling_hook`, `bow`, `power_bracelets`, `iron_boots`, `bait_bag`,
  `boomerang`, `hookshot`, `bombs`, `skull_hammer`, `deku_leaf`, `empty_bottle`.

Like the heart container, equipment and pieces of heart go into the player's real save file and stay when the
mod is turned off: a Hookshot from your dungeon is the player's Hookshot. Say so in the package's description.
The bow is the game's next bow (the Hero's Bow, then its upgrades); ammunition needs its bag or quiver.

`id` names the actor in the manifest (unique in the room), `position` and `angle` (degrees about the vertical
axis) place it. The chests are numbered in the order they appear in the manifest, per save group, and a save
remembers them by number: when you change a released package, add new chests after the old ones.

### Switches and puzzles

A stage's puzzles are wired with **switches**: the game's stage switches, which a crystal switch, a floor
switch, a torch, an area switch or an AND turns on (`sets`), and which a door, a chest, an AND or a timed
switch waits for. Name a switch by what it does (`"library-door"`); the port gives every name of the save
group a number of its own (0 to 63), the same each time the package is built, and the game's log names each
switch as it goes on or off (`[mod-stages] kit-test/puzzle: switch 3 (chest-appears) on`). A number (0 to 63)
works too, where a switch must keep a number of its own; the stage's `switches` pins names to numbers. The
switches are kept in the save group's save, so a switch stays on across visits (a timed one goes off again).

| Producer (sets a switch) | Consumer (waits for one) |
|---|---|
| `crystal_switch`, `floor_switch`, `torch` (lit), `area_switch` (Link inside), `and_switch` (all its inputs on) | `and_switch` `inputs`, a door's `switch` (`shutter`) and `back_switch`, a chest's `appears_on_switch` and `locked_until_switch`, a timed piece's `hold`, the `switch` of a moving piece (`elevator`, `rotating_platform`, `floor_spikes`, `spike_wall`), a gate's `switch`, a fire's `stops_on`, a room's `water` |

A chest waits in one of three ways:

- `"appears_on_switch": "x"`: it is not there until switch `x` is on; then it appears, with the game's own little
  scene;
- `"appears_when_enemies_dead": true`: it appears when the room's enemies are defeated (and stays);
- `"locked_until_switch": "x"`: it is there but can't be opened until switch `x` is on.

This room's chest appears when the crystal switch has been struck and the torch lit (the timed crystal stays on
once the chest is there):

```json
"actors": [
  {"id": "crystal", "actor": "crystal_switch", "sets": "crystal-on", "seconds": 10, "position": {"x": 700, "y": 0, "z": -800}},
  {"id": "torch", "actor": "torch", "sets": "torch-lit", "position": {"x": 700, "y": 0, "z": 800}},
  {"id": "both", "actor": "and_switch", "inputs": ["crystal-on", "torch-lit"], "sets": "chest-appears", "position": {"x": 1000, "y": 0, "z": 0}},
  {"id": "prize", "actor": "chest", "item": "hookshot", "appears_on_switch": "chest-appears", "position": {"x": 1000, "y": 0, "z": 300}, "angle": 90}
]
```

Check (`check_stage`) reports a switch something waits for that nothing in the save group sets (a misspelt name,
say: it lists the names that are set), a switch set that nothing reads (a warning), one number under two names,
an enemies door or enemies chest in a room without enemies, and more than eight lava floors. The manifest's own
rules refuse a number out of range (0 to 63), two names pinned to one number, a field the kind doesn't take, a
heavy floor switch that springs back, and an AND whose inputs can't be numbered in a row (the game reads an
AND's inputs as consecutive switches: two ANDs can share an input only at the same place in their lists).

The doors and chests that set a switch of their own (a small-key door, an enemies door, a chest that appears when
the enemies are defeated, a darknut with `then`) take theirs from 64 to 127, so they never meet the package's.
The editor's `set_stage_switch` turns a switch on or off while you test (test mode), by name or by number.

#### Defeated enemies set a switch

The game turns a switch on when a fight is won with its `ALLdie` actor (`d_a_alldie`): when no enemy of its room
has been there for 65 steps (`fopAcM_myRoomSearchEnemy`, then a timer), it sets its switch and stays done.
`"actor": "enemies_dead_switch"` places one (`sets`: its switch). By itself it waits for every enemy of its room,
as the game's do; with `"group": "court"` it waits only for the enemies with `"group": "court"`, so a room can hold
other enemies (a lamp's operator on a wall, say) that don't count. A group can span the stage's loaded rooms.

```json
{"id": "w1", "actor": "armos", "group": "court", "wakes_on_switch": "dial", "position": {"x": -800, "y": 1800, "z": -1200}},
{"id": "w2", "actor": "armos", "group": "court", "wakes_on_switch": "dial", "position": {"x": 800, "y": 1800, "z": -1200}},
{"id": "clear", "actor": "enemies_dead_switch", "group": "court", "sets": "court-clear", "position": {"x": 0, "y": 1800, "z": 0}}
```

An enemy's own `sets` turns a switch on when that one enemy is defeated: a bokoblin, darknut or wizzrobe with the
game's own death switch (it stays defeated after that), an Armos, ChuChu, Keese or Peahat (which have none in the
game) with an `ALLdie` that waits for it alone, 10 units above it. Two Armos that wake a second pair when they are
defeated: give both `"group": "pair-1"` and an `enemies_dead_switch` for that group with `"sets": "pair-2"`.

How the port does it: an `enemies_dead_switch` with a group is the game's `ALLdie` with the port's mark (0x47) in
its parameter word's byte 2 (the game's 0xFF). The game keeps the actor, its switch, its action and its timer; the
port holds the game's own step at "wait" and runs the same rule each step with the group's enemies (an enemy counts
while the game has it, as `fopAcM_myRoomSearchEnemy` counts it). Enemies that are not the game's (a guest mod's own)
don't count. An Armos that `sets` a switch and sleeps (`wakes_on_switch`) comes back on a later visit, as the game's
Armos do; its switch stays on. Check (`check_stage`) reports a group an `enemies_dead_switch` or a shutter waits for
that no enemy is in (an error), and a group nothing waits for (a warning).

A Bokoblin's or Darknut's own death switch can't be switch 0: the game reads 0 as "none" (`d_a_bk`, `d_a_tn` set it only
when it isn't 0). So in a save group where one of them `sets` a switch, no name gets number 0, and Check refuses a `sets`
of 0 given by number.

A mod lamp's `"stops_on": {"switch": "<name>"}` (mod-sdk-v3.md, "Searchlights of your own") reads that switch of the
stage it stands in: Check counts it as read, and reports a lamp put out by a switch nothing in the stage sets.

#### Switch numbers the game sets

The port numbers the game-set switches per save group from 127 down, in this order: the small-key and boss
doors (in the order of `doors`), the enemies with `then`, the `enemies` doors, the chests with
`appears_when_enemies_dead` (in the order of the rooms and their actors), the earth shutters that wait for a group,
then the rooms' water shots (a `water`
with a `camera`, in the order of the rooms). After all of these, for every stage of the save group, come the crystal
switches with a `camera` (in the order of the stages, rooms and actors). A sealed door's bars read switch 191,
which never comes on. Slice B of the Rime Observatory, say: its small-key door D4 has 127, the enemies doors D1
and D3 (2 Red ChuChus, the Slide Gallery's ChuChus) 126 and 125. `list_stages` lists them under
`game_switches` (`{"switch": 126, "field": "doors/0", "what": "enemies door (rooms 0-1): room 0 cleared, its
bars open"}`); `set_stage_switch` with that number opens an enemies door by hand while you test. Keep the order
of a released package's doors, enemies and crystals with a `camera`: a save keeps these switches by number.

### A crystal switch's camera shot

```json
{"id": "c7", "actor": "crystal_switch", "sets": "alcove-chest", "seconds": 6, "position": {"x": 300, "y": 0, "z": -200},
 "camera": {"position": {"x": -900, "y": 320, "z": -900}, "target": {"x": -1350, "y": 60, "z": -1300}, "seconds": 3}},
{"id": "prize", "actor": "chest", "item": "red_rupee", "locked_until_switch": "alcove-chest", "position": {"x": -1350, "y": 0, "z": -1300}}
```

A crystal often unlocks something Link can't see from where he strikes it. With `camera`, the game shows it: Link
waits, the camera moves to `position` looking at `target` (one second), the crystal turns on and sets its switch, and
after `seconds` more (0.5 to 20, default 3) the camera returns to Link. What the switch does happens in the picture.

- The crystal's own `seconds` start when the shot has ended. A crystal with `"seconds": 6` gives the player the full six
  seconds after the shot.
- The shot plays once per save file, the first time the crystal is struck. After that the crystal sets its switch at
  once, as one without `camera` does. `reset_stage_save` (test mode) makes it play again.
- It plays from any distance and with everything that strikes a crystal: the sword, an arrow, the boomerang, a bomb.
  While another scene runs it waits for that to end, and two crystals struck at once show their shots one after the
  other. Any later scene uses up the time of a crystal that is already on, as in the game.
- `position` and `target` are places in the room, as in a gate's `camera`. A `position` inside a wall is moved in front
  of it. Look at the result in the game: nothing checks that the target is in sight.
- `camera` needs `sets`.
- Leave it out when the switch opens a gate with its shot, makes a chest appear, or moves a room's water with a
  `camera`: those have a shot of their own, and the two would play one after the other (Check warns).
- The shot takes a switch of the game-set numbers (see above): `list_stages` shows it as `crystal_switch c7: its camera
  shot shown`.

How it works: this is the game's own crystal with an event (`SW_HIT0`, type 1). It orders its event a few frames after
the strike. The port writes the event into the stage's event list, as it does for the gates, and gives the crystal the
plain type once its shot has been shown.

### Gates and camera shots

When a switch opens something out of Link's sight, the game shows it: the camera swings to the gate, the gate
opens, and play goes on. These gates do the same in a mod stage:

| `actor` | The game's | What it does on its `switch` |
|---|---|---|
| `shutter` | `variant` `tower` (default; the Tower of the Gods' double shutter, `Htobi1`) | Its two halves (2.2 m wide together) slide 2 m apart, once: it stays open. |
| `shutter` | `variant` `wind` (the Wind Temple's small shutter, `Htobi2`) | Opens; closes again (with its shot) when the switch goes off. |
| `shutter` | `variant` `earth` (the Earth Temple's shutter, `Htobi3`) | Rises 3.5 m; closes again (with its shot) when the switch goes off. Or, with `"opens_when_enemies_dead": true` instead of a `switch`: shut while its room has enemies, rising when the last is defeated (see below). |
| `big_gate` | The Tower of the Gods' iron gate (`Htetu1`, 19 m wide, 23 m high) | Shakes, then sinks 23 m into the floor. Only the camera shot holds Link; the gate goes on sinking after it. |
| `drop_ladder` | The Earth Temple's ladder (`Mhsg`) | Placed up on a ledge, it shakes and drops to the floor below. `length_m`: 4.5, 6 (default), 9, 12 or 15. |
| `rising_stairs` | The Earth Temple's stairs (`Msdan`) | 15 steps rise out of the floor in a row along the side its `angle` faces (7.5 m, up 4 m). `"tall": true`: 31 steps up 8 m, without a shot (as the game's). |
| `light_bridge` | The Tower of the Gods' light bridge (`Gbrg00`, 12 m) | Appears while its switch is on, fades while it is off. |

```json
"actors": [
  {"id": "plate", "actor": "floor_switch", "sets": "vault-open", "position": {"x": 2000, "y": 0, "z": -900}},
  {"id": "vault", "actor": "shutter", "switch": "vault-open", "position": {"x": 2000, "y": 0, "z": -1490}, "angle": 0},
  {"id": "ledge", "actor": "drop_ladder", "switch": 12, "length_m": 9, "position": {"x": 1500, "y": 900, "z": 1480}, "angle": 180,
   "camera": {"position": {"x": 1500, "y": 1100, "z": 300}, "target": {"x": 1500, "y": 500, "z": 1400}, "seconds": 2.5}}
]
```

An earth shutter can also guard a fight the way the Earth Temple's do: `"opens_when_enemies_dead": true` and no
`switch`. It stands shut while any enemy of its room is there (sleeping Armos count too), rises with its shot when the
last one is defeated, and shuts again with its shot if an enemy appears in the room later. Only its own room's enemies
count: put the fight's enemies in the gate's room and other enemies elsewhere. It can't stand before a door (it has no
switch the door could take as bars): an enemies door (`"lock": "enemies"`) does that job.

`"opens_when_enemies_dead": "court"` (a group's name) waits only for the enemies with `"group": "court"`: the port
places the game's `ALLdie` for that group beside it (see [Defeated enemies set a switch](#defeated-enemies-set-a-switch))
with a switch of its own (one the game sets, from 127 down after the enemies chests), and the shutter opens on that
switch with its shot and stays open. With that switch it can also stand before a door as its bars.

```json
{"id": "court-gate", "actor": "shutter", "variant": "earth", "opens_when_enemies_dead": true, "position": {"x": 0, "y": 1800, "z": 720}, "angle": 180}
```

`switch` is a switch name or number, as everywhere in the puzzle kit (a floor switch, a crystal, an AND, ...).
The camera looks at the gate from the side its `angle` faces, a little above and to one side, as the game's
shots do; Link waits; the gate moves; after the shot the camera returns to Link and he plays on. A gate whose
switch is already on when the room loads is open from the start, without a shot (after a save, a visit to another
room, or leaving the stage and coming back).

- `camera` (optional): `position` and `target`, places in the room (the camera stands at `position` and looks at
  `target`), and/or `seconds` (0.5 to 20): how long the shot stays after the camera arrives (for a shutter: after
  it has finished opening or closing). The defaults: the tower shutter 1, the other shutters 0.7, the big gate 6, the
  ladder 2, the stairs 3 and the bridge 2 seconds; the camera takes one second to get there.
- `"cutscene": false` (a `drop_ladder` or `rising_stairs` only): it moves without the shot. The shutters, the big
  gate and the bridge move only inside their shot (the game's own way), so they always have it.

How it works: these actors order a stage event when their switch changes, and wait for it. The game's events for
them are in their own dungeon's event list only, so in another stage a shutter would wait for ever. The port writes
the events into the stage's event list (the template's, which keeps its generic events: doors, chests, the fire's
shot): a camera that moves to a point relative to the gate, Link waiting, the gate's own steps and a pause, the
same shape as the game's. The shutters, the big gate and the bridge look their event up by the game's name, so
**gates of one kind in a stage share one event**: their camera shots are the same relative to each gate (Check says
when two of them give different `camera` offsets or seconds). A ladder or stairs gets an event of its own, so its
`camera` is its own.

A gate may stand in front of a door, as the Tower of the Gods' shutters stand in front of a passage. The game's doors
know nothing of gates: behind a shut gate, A at the door would start the door's scene and walk Link into the gate, and
the scene would never end. So a plain door (`"lock": "none"`) with a `shutter` or `big_gate` in front of it (in one of
its two rooms, up to 4 m in front of or behind the door and 3 m to either side) gets the gate's switch as its bars on
that side. While the gate is shut the door's bars are down behind it and the door can't be opened. When the switch
comes on the gate opens with its shot and the bars rise after it, whatever sets the switch (a crystal, a plate, an `and_switch`). On the side of room b this is the door's
`back_switch` (one given must be the gate's switch). A gate in front of a key, boss or enemies door, or behind a boss
door, can't bar the door this way: Check names it as an error.

Limits:

- A gate (and a fire with `stops_on`) notices its switch only from about a second after its room has loaded, as the
  game's do: a switch that changes in that first second (Link arriving on a floor switch, an area switch round a
  spawn point) leaves the gate as it was until the room loads again. Keep spawn points and doors' landings off the
  switches that drive gates.
- The light bridge's shot plays once per save file, as the game's: the game marks it seen in a story flag it
  shares with the Tower of the Gods' bridge (after the Tower of the Gods it never plays). The bridge itself always
  appears and fades with its switch.
- The big gate sinks through the floor; it needs nothing below it, but it is 23 m high: in a lower room it shows
  through the ceiling until it has sunk.
- The ladder drops to the first floor below its place (its foot 10 units in front of it): put it at the top edge of
  a ledge, its front (`angle`) facing away from the wall.
- The camera's place is checked against walls (as the game's shots are): a camera given inside a wall is moved in
  front of it.
- New pictures for the gates: the package's `actor_textures`
  ([Textures on the moving pieces and gates of mod stages](mod-sdk-v3.md#textures-on-the-moving-pieces-and-gates-of-mod-stages-preview)).
- The Wind Temple's hinged and sliding grates (`Hami2`, `Hami3`, `Hami4`) are not offered: they are the Wind Temple's
  big set pieces, 15 m and more across.

### Moving platforms and traps

```json
{"id": "ferry", "actor": "moving_platform", "position": {"x": 600, "y": 300, "z": -1400},
 "path": [{"x": 2600, "y": 300, "z": -1400}], "speed": 2},
{"id": "lift", "actor": "elevator", "switch": "lift-up", "position": {"x": 700, "y": 0, "z": 300}, "angle": 90}
```

The game's own moving pieces, chosen from Nintendo's dungeons because they move without a scene of their own (see
`dungeon-design/MOVING-NINTENDO.md` in the design notes for what each dungeon uses). The platforms are the game's
moving collision: Link stands on them and rides along, turns with a turning floor, and the camera follows him as in
the game's rooms. A piece driven by a switch takes the puzzle kit's switch (`"switch"`: a name or a number, see
[Switches and puzzles](#switches-and-puzzles)): a crystal switch, a floor switch, a torch, an area switch or an AND
sets it.

| `actor` | |
|---|---|
| `moving_platform` | The Tower of the Gods' floating platform (`Hmlif`, 3 m square). It starts at `position` and moves through the points of `path` (1 to 15 `{x, y, z}`) and back, for good; `"loop": true` goes round instead (back to `position` from the last point). `speed` 0.5 to 4.5 m/s in steps of 0.5 (default 2, the tower's). It slows at each point and goes straight on or back, as the tower's platforms do; `"dwell_s"` (0 to 10 seconds in steps of 0.1, default 0) makes it come to rest on each point, its `position` included, and wait there that long before it moves on, as a lift waits at its landings, so Link can walk on and off. `"smooth": true` glides through the points without slowing, turning to face its way (it takes no `dwell_s`). |
| `elevator` | The Wind Temple's lift (`Hbrf1`): the 3 m square top of a brick pillar, its top at `position` (the pillar goes on below the floor). `switch`: while it is on the lift rises 7.5 m (in about 2.5 s) and stays up; when it goes off it comes down. `"starts": "up"`: it waits 7.5 m above `position` and sinks while the switch is on. Also a block that rises out of a pit, or sinks to open a way. |
| `rotating_platform` | The Wind Temple's turning grate (`Hami1`, about 12 m square). Each time `switch` changes (on, and off again) it makes a quarter turn. `axis`: `vertical` (default: a floor that turns about its middle; it lies flat with heading 0, `angle` is not used) or `horizontal` (it stands as a wall facing `angle`, and the first turn lays it flat like a drawbridge, the next tips it on). |
| `floor_spikes` | One 1.5 m tile of the Wind Temple's floor spikes (`Htoge1`). While `switch` is off they stand, pulse up and down and hurt Link; while it is on they are down. A timed crystal switch (`seconds`) lowers them for that long. `"sound": false` silences a tile (the game gives one tile of a group the sound). |
| `blade_trap` | The Wind Temple's Blade Trap (`Trap`). It waits at `position`; when Link is within 4 m in front of it on its line it rushes to `to` (or to the first wall or block in the way) and goes back; it hurts Link. `speed`: `normal` (default: 15 m/s, a second's rest), `fast` (24 m/s) or `fastest` (30 m/s, no rest). |
| `spike_wall` | The Forsaken Fortress' spike barrier (`SMtoge`): a row of wooden spikes about 6 m wide and 1.5 m high, facing `angle` (the row runs across that direction). Hidden 3 m under the floor at `position` while `switch` is off; it rises (in about half a second) when the switch comes on and sinks when it goes off. Its collision moves with it. |
| `beamos` | The Tower of the Gods' Beamos (`Hmos1`): it turns and fires its laser at Link inside `range_m` metres in front of it (5 to 30, default 7). |

A platform Link has to board on foot (a tower's lift beside an empty shaft) needs a rest: without one it never
stands still at a landing.

```json
{"id": "tower-lift", "actor": "moving_platform", "position": {"x": 0, "y": 0, "z": 0},
 "path": [{"x": 0, "y": 1500, "z": 0}], "speed": 2, "dwell_s": 2.0}
```

The game's platform has no rest of its own (d_a_hmlif reads no wait from its path): the stage keeps the rest in the
fourth argument byte of each of the platform's path points, in tenths of a second, and the port's hook on the
platform's move (`daHmlif_c::lift_normal_move`) brings it onto the point at its slow speed, holds it there and lets
the game's move start it again from a standstill. The rest counts 30 Hz frames, so it is the same at every frame rate.

None of them takes `scale` (the game sizes their collision without it). A `floor_spikes` tile, a blade trap and a
Beamos count as actors like any other: a room of spikes uses two of its 474 points per 1.5 m tile (and an attack shape,
a body and two collision models of the rooms loaded together).

- A piece that moves takes room to move: leave the ground model open where a platform travels, an elevator rises or
  a spike wall comes up (the spike wall is under the floor while hidden: model no floor of your own there, or a thin
  one it pushes through).
- The pieces start where the switches say whenever the room loads: an elevator whose switch is on is up, a lowered
  spike wall stays down (a save state taken on a raised elevator loads with Link up there). A moving platform starts
  again at `position` each time the room loads; a rotating platform starts at its placed angle and, if its switch is on,
  makes one quarter turn (it doesn't keep count of earlier turns).
- `spike_wall`: if the switch numbered one above its own is on when the room loads, the game keeps the wall down for
  good. Check warns when that switch is in use; give the wall's switch a number of its own in `switches`.
- Check reports a piece whose `switch` nothing in the save group sets.
- The pieces keep their dungeons' pictures unless the package gives them its own: the package's `actor_textures`
  ([Textures on the moving pieces and gates of mod stages](mod-sdk-v3.md#textures-on-the-moving-pieces-and-gates-of-mod-stages-preview))
  retexture them in its stages only.

### Water that drains and fills

```json
{"room": 3, "ground": "assets/trench_hall.glb", "materials": {"water_shade": "SC_00_v_2_", "water_edge": "SC_00_v"},
 "actors": [{"id": "plate", "actor": "floor_switch", "sets": "trench-drain", "position": {"x": 600, "y": 0, "z": 0}}],
 "water": {"switch": "trench-drain", "level": -230, "speed": 1,
           "camera": {"position": {"x": 400, "y": 500, "z": 900}, "target": {"x": -400, "y": -150, "z": 0}, "seconds": 3}}}
```

A room's `water` makes its water move with a switch, as the Tower of the Gods' water rises and falls: while
`switch` is on, the surface goes to `level` (a height in the room, game units); when it goes off, it goes back to the
height it is modelled at. A `level` below the modelled water drains it (the classic "the water drains away and the
trench floor can be walked"), one above fills the room. The water is the room's own: its `col_water` faces (see
[Water](#water)) and everything the room draws with the kit's water layer, the kit room's `model1` (in MiniHyo room 0
the sea materials `SC_00_v` and `SC_00_v_2_`; `list_kit_materials` shows each material's model). Both move together;
Link swims while the surface is above the floor under him, and stands on the floor once it has drained (he climbs out
or drops to the floor as the water leaves him). The pool's floor and walls stay where they are: draw the drained
floor with a ground material (`lambert103_v`, the deep water's blue, is part of the room's `model` and stays).

The kit's surface is clear, so over a drained floor of another colour the water looks like glass. For blue water that
sinks as one, draw a second, solid sheet in the same layer and give it a colour:
[A colour for the water](#a-colour-for-the-water).

- `switch` (required): the switch name or number, as everywhere in the puzzle kit (a floor switch, a crystal switch,
  an AND, ...).
- `level` (required): where the surface goes while the switch is on. It moves 0.1 to 50 m from the modelled height.
  To drain a trench, give a level a little below its floor (the surface hides under the floor).
- `speed`: metres a second at most, 0.25 to 5 (default 1). The water speeds up and slows down at the ends, as the
  game's does.
- `sound` (default true): the Tower of the Gods' water sound while the level moves.
- `camera` (optional): the game's camera shot when the switch comes on: `position` and `target` (the camera stands at
  `position` and looks at `target`), and `seconds` (0.5 to 20, default 3) it holds after the camera arrives (one second's
  travel). Link waits during the shot, and the water starts moving when the camera has arrived. The shot plays once per
  save file (the switch going off and on again moves the water without it).

The water keeps its level across saves, visits to other rooms and save states: the switch is kept in the save group's
record, and a room that loads with its switch on has its water at `level` from the start (without the shot).

How it works: the port moves the water as the game's own moving water does (the Tower of the Gods' `daObjTide`): the
water's collision triangles, which carry the game's water bit (Link's swimming reads them each step), and its model.
The builder gives the water's triangles vertices of their own (a wall's corner at the waterline stays put) and draws the
kit's water layer as the room's model 1. The shot is the game's switch-gated event tag (`TagEv`, as Nintendo's
dungeons place one), with a map event of the stage written as the gates' are (see
[Gates and camera shots](#gates-and-camera-shots)).

- The shot plays when the switch comes on with Link within 25.5 m of the camera's `target` (across and up or down):
  the event tag's reach. Check warns when a piece in the room that sets the switch is farther away. Out of its reach
  the water moves without the shot. Like the game's tag, it also waits out the first moments after Link arrives in the
  room: a switch that comes on as he lands (a floor switch under a spawn point) moves the water without the shot, and
  the shot never plays later (the water has already moved).
- One water per room, and the room's water all moves together (every `col_water` face, the kit's water layer and the
  extra materials marked `"with_water": true`).
- Something else drawn on the water (a light layer of your own over the surface, a copy of the kit's lit pool
  material `lambert103_v` with your picture, `"blend": "add"`) moves with it when its extra material says
  `"with_water": true`. The builder draws those copies as the room's model 2, and the port moves models 1 and 2 by the same
  height, as the game moves a moving water's model with its collision. On a mod stage a room's models 2 and 3 are drawn
  over model 1 (the BG actor takes Omori's order: 0, 3, 2, 1), so a blended layer of model 2 lies over the water. The room's ground then uses
  one model more (a room has four at most: its ground's kit models, the water layer and this one); `rebuild_stage`
  notes `with_water_triangles` in the room's water. A stage built before this keeps them at the modelled height (the
  log says so): rebuild it.
- Not in a kit room used as it is (`"ground": "kit"`): its water is the game's own.
- Check reports a room's water without `col_water`, a `level` too close to (or too far from) the modelled height, and a
  switch nothing sets. `rebuild_stage` notes each room's water: its modelled height, its level and how far it
  moves.
- The shot's event tag sets a switch of the game-set numbers (see [Switch numbers the game sets](#switch-numbers-the-game-sets)):
  `list_stages` lists it as `room <n>'s water: its camera shot shown`.

### Camera zones

```json
"cameras": [
  {"id": "stair", "box": {"min": {"x": -260, "y": -1100, "z": -260}, "max": {"x": 260, "y": 50, "z": 260}},
   "style": "look_at_link", "stick_follows_camera": true,
   "path": [{"at": {"x": -117, "y": -21, "z": 86}, "eye": {"x": -2, "y": 206, "z": 168}},
            {"at": {"x": -142, "y": -63, "z": 30}, "eye": {"x": -112, "y": 165, "z": 167}}]},
  {"id": "vault", "box": {"min": {"x": -600, "y": -10, "z": 300}, "max": {"x": 600, "y": 10, "z": 1500}},
   "style": "fixed", "eye": {"x": 0, "y": 700, "z": 1500}, "target": {"x": 0, "y": 0, "z": 700}, "fov": 55}
]
```

The free follow camera stays a few metres behind Link. In a tight place (a spiral stair in a narrow shaft, a crawl
corridor, a small room) it pushes into the walls, and because Link walks relative to the camera, the stick drifts
with it. Nintendo's dungeons give such places a camera of their own, and so can a room of your stage: a camera zone is a
box of the room's floor, and while Link stands on floor inside it the camera takes the zone's set-up; when he steps
off, the stage's own camera comes back.

| Field | |
|---|---|
| `id` | The zone's name (lowercase letters, digits, `-`, `_`, `.`). |
| `box` | `min` and `max` corners: the ground's floor triangles whose middle lies in the box switch the camera, as an exit's box takes floor. |
| `style` | `fixed`, `look_at_link`, `tower` or `follow` (below). |
| `fov` | Optional, `fixed` and `look_at_link`: the field of view in degrees (20 to 120). Default: the camera type's own. |
| `blend_frames` | Optional, `fixed` and `look_at_link`: how long the camera takes to get there, in frames (30 a second, 1 to 254). Default: the type's own (by distance). |
| `stick_follows_camera` | Optional, `fixed` and `look_at_link`: `true` makes the stick always follow the camera Link sees (see [The stick in a camera zone](#the-stick-in-a-camera-zone)). Default `false`, the game's way. |

The styles:

- `fixed`: the camera stands at `eye` and looks at `target`, and stays: a set shot of a room or a stretch of corridor
  (the game's `FixdFrm`, as in most of Nintendo's small rooms). It looks along that line and moves along it only as far
  as keeps Link in view.
- `look_at_link`: the camera stands at `eye` and turns to follow Link. With a `path` instead of one `eye`, it has
  several eyes: `[{"at": ..., "eye": ...}, ...]` (2 to 32), and each floor triangle of the box takes the eye whose `at`
  (where Link stands for that eye) is nearest, so the camera moves from eye to eye as he walks: a spiral stair or a long
  shaft followed down. `"smooth": true` follows him more softly (the game's `SmoothFixdPosC`; plain is `FixdPos`).
- `tower`: the game's tower camera round a vertical line through `axis`: it keeps the line on one side and turns
  round it as Link walks round. `variant`: `inside` (default: from the far side of a round room's middle, as in the
  Forsaken Fortress tower, `MajTower`), `outside` (round a tower's outside, `Tower`) or `above` (higher and from
  farther, `TowerUp`). Their distances are the game's: 2.5 to 9 m from Link, for big round rooms, not narrow shafts.
- `follow`: one of the game's follow cameras with its own distance and height, `variant`: `corridor` (1.8 to 2.2 m
  behind, low), `passage`, `small_room`, `room`, `dungeon`, `wide`, `down` (from above, for a way down), `up`,
  `stairs` or `overlook`. The player can still turn these with the right stick.

A spiral stair in a narrow shaft (as the Rime Observatory's spine, 2.6 m round): a `look_at_link` path with an eye
every 30 degrees or so of the stair, each about 1.4 m behind its `at` along the way Link comes from (the tangent of his
walk, so the camera looks along the stair) and 1.5 to 2 m above the tread, inside the shaft; and
`"stick_follows_camera": true`. The camera never leaves the shaft, and a steady stick forward takes Link round and
down (or up) the stair. Keep each eye under the turn of the stair above it.

#### The stick in a camera zone

Link walks relative to the camera, in a zone as everywhere. When a fixed camera starts, or a `look_at_link` camera
moves to its next eye, while the stick is held, the game keeps Link's heading until the stick is let go or turned (so
a cut doesn't turn him round): a steady stick goes on in a straight line. That suits a straight stair or a corridor. On
a spiral it walks him into the outer wall at the first eye. With `"stick_follows_camera": true` the port lets go of that
hold every frame while the zone's camera is on, so the stick always means "away from the camera": with the eyes
behind him along the spiral, forward is along the stair.

How it works: a zone is the game's own camera data, written by the stage builder. The room's file gets a camera list
(`RCAM`: a camera type by name, its arrow, a field of view and a blend time) and arrows (`RARO`: the eye or axis and its
angles), and the floor triangles in the box name an entry of the list in their collision info. Each frame the game's
camera reads the ground under Link and takes that entry's type and arrow, as it does in Nintendo's dungeons.

- A zone whose box holds no floor is an error (Check and the builder say which). Check warns when two zones' boxes
  overlap (the floor in both takes the first zone's camera) and when a path eye's `at` is outside its box.
- Up to 8 zones a room, and 32 eyes in all (a zone counts one, a path one per eye).
- Water and lava keep the stage's camera (the game's swim camera reads another word).
- In a kit room used as it is (`"ground": "kit"`) the kit room's own camera areas are gone; give it zones of your own.
- The editor shows a zone as a violet box with its name and style, its eyes as violet marks, with move handles.

### Checkpoints

Where does Link come back after he falls off? The game keeps a restart point: the place he entered the stage, moved
on by each door he goes through (`dSv_restart_c::setRoom`). A stage's `"checkpoints"` move it as well: a box in a room
(its `position` the middle of its floor, `size` default 4 m square and 3 m high), and once Link has stood in it, a
fall brings him back to that place, facing `angle`, until he stands in another checkpoint or goes through a door.

```json
"checkpoints": [{"id": "landing", "room": 0, "position": {"x": -4200, "y": 0, "z": 6000}, "angle": 118},
                {"id": "court", "room": 0, "position": {"x": 0, "y": 1800, "z": -200}, "angle": 180}]
```

In the editor, `place_in_stage` with `"what": "checkpoint"` puts one at Link's feet, facing his way.

### Enemy health and speed

A stage's `bokoblin`, `darknut`, `chuchu` and `keese` take `"health"` (1 to 127, the game's units) and `"speed"` (a factor
0.25 to 4 on the distance they cover) over the game's own, as SDK v3's enemies do (docs/mod-sdk-v3.md "Enemy health and
speed"): `{"id": "guard", "actor": "bokoblin", "position": {...}, "health": 12, "speed": 1.5}`. `place_in_stage` takes
both for an enemy; `set_stage_field` sets them on a placed one (`rooms/0/actors/3/health`).

### Return warps

```json
"warps": [{"id": "home", "room": 2, "position": {"x": -2450, "y": -200, "z": 1500}, "size": {"x": 200, "y": 200, "z": 200}}]
```

A warp is a box in a room of the stage: when Link walks into it, the warp light takes him to `to` (a place,
as for an exit; by default the stage's `entrance`). Like an entry, it works once Link has been outside it.

`"after": "heart"` makes the warp wait for a chest of the stage (by its id): until that chest is open, walking
into the box does nothing. The game's log says when a warp waits. This is the boss room's way out (see
[Boss rooms](#boss-rooms)). The warp itself is invisible: give its spot a mark in the ground model (a
raised pad, a different material).

### Entries

An entry is a box in a room of the game: `stage`, `room`, `position` (the middle of the box's bottom) and
`size` (10 to 5000 units each way). When Link walks into it, the game takes him to the stage's spawn `to`
(`room` and `point`). An entry only works once Link has been outside its box since he came into the room, so
arriving inside one never sends him away again at once.

`"style": "updraft"` makes the entry a column of wind: the wind lifts Link `height` units (200 to 5000,
default 1500) before the stage takes over, with a fade. Use a tall box (`{"x": 400, "y": 800, "z": 400}`) at
a spot Link can walk or swim into: off an island's shore, at the foot of a waterfall, on your own island
(an entry can be in any room of the game, including a sea room your package builds on).

```json
{"id": "updraft", "stage": "sea", "room": 44, "style": "updraft", "height": 1500,
 "position": {"x": -194845, "y": 0, "z": 315400}, "size": {"x": 400, "y": 800, "z": 400}, "to": {"room": 0, "point": 0}}
```

`"style": "hole"` makes the entry a hole Link falls into, as into the game's holes into caves: its box is the
shaft under an opening in the ground (an opening in a world object's model and its collision, say), below the
ground Link walks on, so only a fall reaches it. The screen fades as he falls, and he arrives at a spawn with
`"start": "fall"`, dropping in from above (Check refuses a hole that leads to another spawn). Leave the shaft open
at the bottom: a fall that doesn't take the hole (the game busy with a scene) goes on through the dark and out
of the shaft rather than leaving Link stuck in it.

```json
{"id": "hole", "stage": "sea", "room": 44, "style": "hole", "position": {"x": -200300, "y": 6750, "z": 301900},
 "size": {"x": 150, "y": 220, "z": 150}, "to": {"room": 0, "point": 0}}
```

### Getting there by a scene

A talk's or a scene's `then` can take Link into one of the package's own stages:
`{"action": "stage", "id": "sky", "room": 0, "point": 0}` (`room` and `point` default to 0). With a scene's
demo step that carries Link (`attach`, [mod SDK v3](mod-sdk-v3.md)), the Helmaroc King can fly him there:
the scene's `end.then` holds the stage action.

A scene without words needs nothing else: a package of stages with a scene of camera, demo, fade and
wait steps, an `area` or `room` trigger and only `stage` and `scene` actions stands on its own. Text
(`say`, `choice`, a demo's `messages`), sounds, music, talks, quests and the other actions are story
content and need the Story Notebook.

For example, a scene can start when Link walks along a pier: the Helmaroc King swoops down, closes its
talons around him with the game's own grab animation (the attach's `blend` lifts him off the planks without a
jump) and climbs with him; the scene's end takes him into a stage spawn with `"start": "fall"`, so he drops
into it from above. Use `{"actor": "Dk", "spawn": "always", "params": 2}` for such a bird: the demo's own
Helmaroc King, without ground collision. Outset has a Helmaroc King of its own, waiting hidden for its story
event; without `"spawn": "always"` the demo would move that one, which doesn't show.

A far-off view of a place, such as an island in the sky, can be a world object of the package
([world objects](world-objects.md)) shown only until a flag is set (`"when": {"not_flag": "…"}`). World
objects are story content, so such a package needs the Story Notebook.

### Boss rooms

A boss room is a room behind the boss door, with something to beat, a reward and a way out:

1. **The boss door**: a door with `"lock": "boss"` into the room, and a chest with `boss_key` somewhere
   before it (Check says when the key comes after its door).
2. **The fight**: the game's enemies (a darknut is a strong one). There is no boss actor yet.
3. **The reward**: a chest with `heart_container` (see the note under [Actors](#actors)).
4. **The way out**: a return warp with `"after"` naming that chest, so it opens once the reward is taken.

Rooms can take materials from different kit rooms: a hall drawn with Hyrule Castle's stone and an open-air
arena with the Tower of the Gods' paving, say. Two rooms drawn as one place (a ground and the ruins on it, each
with its own kit) can be joined with `joins`, so both are drawn together; one of them can leave the collision
to the other (a small floor far below) so Link never leaves the first room there.

### A quest through the stage

A stage's chests, darknuts, bokoblins, entries and warps can move a quest of the package on, with `then`: the same
story actions as a talk's or a scene's (`quest_step`, `quest_done`, `flag`, `scene`):

| On | `then` runs when |
|---|---|
| a chest (`"actor": "chest"`) | Link opens it |
| a darknut or bokoblin (`"actor": "darknut"`, `"bokoblin"`) | it is defeated (by the sword, or falling off the stage) |
| an entry | Link takes it (an updraft: when the wind starts to lift him) |
| a return warp | Link steps into it, as the warp light takes him |

```json
{"id": "heart", "actor": "chest", "item": "heart_container", "position": {"x": 0, "y": 200, "z": 4400},
 "then": [{"action": "quest_step", "id": "sky", "step": 5}]}
```

Quest steps only go forward, so a chest opened before the step it belongs to (the heart container before
the guardian falls) moves the quest past the steps in between, and a step reached twice changes nothing.
A defeated darknut or bokoblin stays defeated: the port gives it one of the save group's switches, which the
game sets when it falls; the same numbers as the locked doors are used, up to 64 of both in a save group.

A darknut or bokoblin can instead set a switch of the stage when it is defeated, with `"sets"` (a name or a number,
as a puzzle piece's): the enemy's own death switch (d_a_bk's and d_a_tn's, their home angle z), which the game turns
on when it falls, and the enemy stays defeated. A lamp worked by a bokoblin operator goes out for good when its
operator falls, for example. `sets` and `then` are not used together.

A quest step's `place` can be inside one of the package's own stages: `{"stage": "stage:sky", "room": 1,
"sea": {"x": -194790, "z": 314530}, "x": 0, "y": 200, "z": 3600}`. The sea chart's ring goes to the `sea`
place (the way in), and the editor's Quest warp list takes Link into the stage there.

**The Story Notebook as an optional dependency.** A package of stages can bring its quest without needing
the Story Notebook: `"dependencies": [{"id": "story-notebook", "minimum_version": "0.0.0", "optional": true}]`
(the editor's `set_package_info` with `"field": "story_notebook", "value": "optional"`). With the
notebook installed, the quest, its letter and every story action work as in any story package. Without it,
the package's stages and its wordless scenes play just the same, its quest and letters stay out, and its
story actions are skipped (a line in the game's log says so); `stage` and `scene` actions still run. Only
the Story Notebook can be an optional dependency.

A package whose scene or quest uses world objects or story actions needs the Story Notebook (a plain
dependency, `set_package_info` `"value": "required"`). A quest through a stage might go: a letter sends Link
to a pier, a scene or a hole takes him into the stage, the boss key's chest moves the quest to the guardian,
the darknut's defeat to the heart container, the big chest to the way home, and the return warp finishes it
with its reward, given once.

## The ground model

A room's ground model is one `.glb` file (glTF 2.0, up to 16 MiB). As for [world objects](world-objects.md),
one metre in the file is 100 game units. The room's coordinates are the stage's: put the room where you
want it around the origin, and make the spawns, exits and doors fit it.

- **Visible meshes** are drawn with the kit room's materials and textures; your model's texture coordinates
  (and vertex colours, when it has them) are used, its own textures are not (a room can give kit textures new
  pictures: [New pictures for kit textures](#new-pictures-for-kit-textures), and have materials of its own:
  [Extra materials](#extra-materials)). Up to 40000 visible triangles per
  room (Nintendo's fullest room, Hyrule Castle's, has 34,584), with materials from up to four of the kit room's models.
- **Collision**: meshes or nodes whose name ends in `_col` are the room's collision and are not drawn. Their
  material names choose the surface, as for world objects: `col_stone`, `col_grass`, `col_wood`, `col_sand`,
  `col_metal`, `col_wall`, `col_objects`, `col_climb`, `col_hookshot`, `col_water` (swimmable), `col_shallow`,
  `col_waterfall`, `col_ice`, `col_void`, `col_lava` (see [Lava](#lava)). Without a `_col` mesh, the visible triangles are the collision, on
  stone (or on the surface a `col_` material name gives). Up to 20000 collision triangles per room (Nintendo's most is
  Windfall's 5,159): a room with more visible triangles than that needs a `_col` mesh of its own.
- Faces are seen from the side their normal points to; for a room seen from inside, the walls and ceiling
  face inwards.
- **Give each kind of surface its own named material** (`floor`, `wall`, `ceiling`, ...) and map the names to
  kit materials with `materials`. With one material, or materials without names, every surface is drawn
  the same.
- **Unwrap every visible mesh** (UVs; in Blender **UV → Smart UV Project** or **Cube Projection**). A surface
  without texture coordinates shows a single colour of its texture. The editor's `check_stage` reports both.

### Surfaces

A room's `surfaces` gives the triangles of one of its ground model's materials the game's own collision attributes,
as Nintendo's rooms carry them in their collision. The key is the material's name in the `.glb` (a `col_` name or a
visible material that is the collision); the value names what to change, the rest stays as the surface gives it:

```json
"surfaces": {
  "roof": {"wall": "no_grab"},
  "fence": {"pass": ["camera"], "shadows": false},
  "pit_floor": {"ground": "abyss"}
}
```

- `wall`: how Link takes the triangle as a wall. `no_grab`: he doesn't grab its top edge nor hang from it, as the
  game's walls that must not be climbed: a low roof he can walk on but not pull himself up onto from its edge,
  the rim of a pit. `climb`: he climbs it like the vines (as `col_climb`). `ladder`: the game's ladder code.
  `normal`, or the game's code as a number 0..15.
- `ground`: `abyss`: landing on it restarts the room, as the game's bottomless pits (as `col_void`); `normal`,
  or a number 0..31.
- `pass`: what goes through the triangle: `camera` (the camera doesn't stop at it: a thin fence, a pillar it
  would bump into), `objects`, `link`, `arrows`, `bombs`, `boomerang`, `rope` (the grappling hook).
- `shadows`: `false` draws no shadows on it (they fall through to what is below).
- `special` (0..15) and `sound` (0..31, the material sound some actors and the camera's ambience read) take the
  game's codes as numbers.

Water and lava keep the game's own attributes. A kit room used as it is (`"ground": "kit"`) keeps its collision.
In the editor: a room's **Surfaces** (the wall code, the camera passing, shadows), or `set_stage_field`
`rooms/<n>/surfaces/<material>`. Rebuild to see a change.

### Lava

A `col_lava` surface in the room's collision is lava, as in the game's lava rooms: Link burns, jumps out, loses
half a heart and starts again where he came into the room; a bomb that falls in explodes, a pot breaks, other
things are gone. Model it as upward-facing faces at the lava's level, lower than the floor around it, so that
Link walks off the edge into it. The surface is no ground: the lava gets a bottom 1 metre (100 units) below it,
where things sink to. Keep that space free, and count lava's triangles twice towards the room's 20000.

The game draws its lava with an actor of its own, not with the room's model. Place a `lava` actor at the
surface's height, as large as the pool (it may be larger: the room's floors and walls hide what reaches under
them), and add `heat_shimmer` for the heat haze. The lava is the game's: the dark, moving crust and its bright
yellow glow, the glowing domes that rise and sink through it all over the pool (the port gives each lava floor a
room path over its area, which the game scatters them along, as Dragon Roost's lava rooms have). A lava floor
lies along the x and z axes (the game doesn't turn it), and a stage has at most 8. `lava_flame` adds the pillars
of fire that burst from it:

```json
"actors": [
  {"id": "lava", "actor": "lava", "position": {"x": 0, "y": -50, "z": 400}, "size": {"x": 2000, "z": 1200}},
  {"id": "heat", "actor": "heat_shimmer", "position": {"x": 0, "y": 0, "z": 0}}
]
```

The room's lava faces can also be drawn with a lava material of a kit room (under the `lava` actor's surface, or
on their own for an even glow). These are the kit materials of the game's lava (the material name, and kit rooms
that have it):

| Material | Kit rooms | |
|---|---|---|
| `E3mYOGAN_v` | `Cave01` rooms 0 and 1 (the lava cave) | the lava cave's lava: an even orange glow |
| `R00_1015_3_lambert6_v` | `MiniKaz` room 0 (inside Fire Mountain) | Fire Mountain's lava: an even orange glow |
| `E3mYOGAN_v` | `M_NewD2` rooms 2, 7, 8, 10, 11, 12, 13 and 15 (Dragon Roost Cavern), `Adanmae` room 0 (Dragon Roost's mountain path) | the moving glow along the lava's rocks: the game lights it by where it stands, so on a model of your own it glows only in parts |

Map them with `materials`, for example `"materials": {"col_lava": "E3mYOGAN_v"}` for faces whose material is
`col_lava` (they are then drawn and are the lava's collision). A kit room used as it is (`"ground": "kit"`) keeps
its own lava; place `lava` and `heat_shimmer` actors in it as you would in a room of your own (its own are not
taken over).

### Water

`col_water` faces are swimmable water, as in the game: Link swims on the surface. Give the pool a floor of its own
under it (the Rime Observatory's is 2.6 m deep), and banks Link can climb out at: he climbs about 0.4 m from the
water, so a sheer bank 1.4 m over it keeps him in. The game draws its pools with the kit's sea materials, not with
a water actor; MiniHyo room 0 (Ice Ring Isle's cave) has the recipe the Rime Observatory uses:

| Layer | Kit material (MiniHyo room 0) | Vertex colour |
|---|---|---|
| the surface's shade (the sea colour, its wavy edge) | `SC_00_v_2_` | **black** (0, 0, 0): the shader adds the sea colour itself; grey vertex colour draws the water as flat dark ink |
| foam along each bank (a band about 1.2 m wide, its texture repeated about every 3.8 m) | `SC_00_v` | black |
| the pool's floor and walls under the surface | `lambert103_v` | a strong blue, darker with depth |

Draw the foam over the shade, and put the `col_water` collision face at the surface's height in a `_col` mesh. Water whose
level moves on a switch (a trench that drains): see [Water that drains and fills](#water-that-drains-and-fills). Map the GLB's materials with `materials` (`{"water_shade": "SC_00_v_2_",
"water_edge": "SC_00_v", "water_deep": "lambert103_v"}`). Other kits' sea materials have names of their own:
`list_kit_materials` shows them (`SC_` names).

#### A colour for the water

The kit's surface is clear: what one sees as the water's blue is the pool's floor under it. That is right for water that
stays. Water that [drains](#water-that-drains-and-fills) leaves the floor behind, so its blue has to sink with it. Draw a second
sheet under the surface, solid, in the same layer, and give it a colour with the light field `water_colour`:

```json
"lights": {"ice_gallery": {"stage": "MiniHyo", "room": 0, "water_colour": "#002455"}}
```

- **The sheet:** a flat face of the surface's outline, about 45 units under it, with the same material (`SC_00_v` in MiniHyo room
  0), all its texture coordinates where the material's picture is white (there v = 0.05). White is solid and shows the colour; the
  rest of the picture is clear. Both sheets belong to the water layer (the kit room's `model1`), so they sink together. Let the
  sheet reach a few centimetres into the walls, so that no slit opens while it sinks. The pool's floor and walls can then have
  any material.
- **The colour** is the water where the light reaches it; in the shadow it is darker. It counts as light, not as a picture's
  colour, so it looks brighter on the screen than the same number in a picture: `#002455` shows as about `#01699b`. For a
  colour you picked from a picture, take each part as (value / 255)^2.2 x 255.
- **Without the field** the water has the colour of the light's row: in MiniHyo room 0 a milky grey.
- **What else takes it:** the rings and splashes on the room's water, which then fit it. The game uses it as the colour of the sea,
  so it also reaches the few things it lights as water (a spring, a tornado, the water round a big octo). Strictly it is
  the base colour of the room's second model, which is the kit's water layer where the room has one. In a room without it that can
  be another part of the kit, so set the field only where there is water.
- The other rooms that share the light get it too. A room's own `light` can have it alone: `{"water_colour": "#002455"}`.

### Collision is one-sided

The game's collision stops Link only on a face's front (the side its normal points to). A wall Link can reach from
both sides needs two faces, back to back (**Solidify** in Blender, or a `_col` copy with flipped normals): with
one, he walks through it from behind, and a low one (a 1 m parapet of one outward face and a top) he walks into
from the back and climbs over. A rail Link must not cross needs about **1.8 m of collision** even where it is drawn
lower (he climbs 1.7 m). Check (`check_stage`) warns about wall faces that are open behind (no solid there) with
floor behind them that the face stands at least 50 cm over, with up to three places in the room.

**Doors and speed.** The game's door collision is a slab in the doorway with a front and a back but no sides, so
Link sliding along the wall into a closed door's end (on ice, or running along the wall) got in at its side and out
through its back, past the bars (the Rime Observatory's slice A playtest saw it three times). The port gives every
door the two missing sides at the doorway's edges (both faces; 3 m apart for a knob door, 5 m for the boss door), so
an open door's passage stays free, and a sealed door also an invisible wall in its plane. Make the hole in the
room's collision the door's width (3 m; 5 m for the boss door) or a little narrower.

**Keep the doorway clear.** A door's scene walks Link through on his own, from where he pressed A (up to about 1.1 m
in front of the door) to about 2.5 m past it, and waits until he gets there. Collision in his way (a post, the end of
a rail, a wall of the room's model across the doorway) stops him, and the scene never ends: the game is stuck in it,
and the editor reports "a cutscene or event is running" for good. The Rime Observatory's D5 had a gallery post
(collision 30 cm round) 32 cm in front of the door on room 8's side: A at D5 from room 8 never ended. Check
(`check_stage`) warns about a door whose rooms' collision has a wall face within 0.7 m of the door's centre line,
2 m in front of or behind it, between 40 cm and 1.5 m over its foot (either room's ground; a sealed door is left
out).

### Kit materials

The materials are the kit room's own: their names are those of the kit room's model. The editor's
`list_kit_materials` command lists them for any room of the game (`{"stage": "sea", "room": 44}` is
Outset Island): each one's textures, how many of the room's triangles use it and the texture coordinates
the room gives it. When a name is wrong, the game's log also says which ones the kit room has (`the kit
room has no material "..." (it has: ...)`).

Pick materials by what their textures show, not by their names: a name like `test_lambert8_v` says nothing,
and a kit room has backdrop materials (distant mountains, clouds) that look smeared and cut out on the
ground. Without `material` and `materials`, the model is drawn with the kit room's main material, the one
most of its triangles use.

**Atlases.** Many of the game's textures hold several surfaces in bands: Outset's ground texture has grass
at the top, a round clearing, an earth path strip and sand, one under the other. The room's own models
give such a material texture coordinates that repeat along one axis (`uv_min` and `uv_max` beyond 0..1)
and stay inside one band along the other (inside 0..1). A ground model that tiles the whole texture shows
all the bands at once. Keep each surface's coordinates inside its band on that axis, and repeat only along
the other; where a surface must repeat both ways, walk the band forwards and back (0 to 1 to 0) with
vertices closer together than one band.

A kit material keeps the game's drawing of it: an opaque one stays opaque, a cut-out stays a cut-out and a blended
one stays see-through (`list_kit_materials` does not show which is which; the export tool's GLB marks it in each
material's `alphaMode`). The game's falling water (Forest Haven's, the castle's, the sea's islands') is a cut-out,
drawn white with moving streaks; for water that shows the sky through it, use a blended water material of the kit,
such as Forest Haven's spray (`SC_00_m_2_`) or coast foam (`SC_00_m`). A waterfall can be a thin stream of the falling water
with a curtain of the spray over it.

Give the model **vertex colours** (glTF `COLOR_0`) to shade it as the game's rooms are: the kit materials
multiply their texture by them, and the game's own rooms darken corners, the foot of cliffs and the
undersides this way. Without vertex colours every surface is drawn at full brightness.

### New pictures for kit textures

A room can draw its kit materials with **new pictures**: `textures` names kit textures (the names
`list_kit_materials` shows for each material) and the package's PNG that replaces each one:

```json
{"room": 0, "kit": {"stage": "MiniHyo", "room": 0}, "ground": "assets/library.glb",
 "materials": {"floor": "Y_keyitem_boots_dragon3_lambert108_v", "wall": "lambert5_v"},
 "textures": {"Txy_koori8": "assets/ice_floor.png", "Txy_koori6": "assets/frost_wall.png"}}
```

- The picture goes into **this room's own archive** (in the stage cache, built on the player's machine). The game's
  kit room, and every other room and stage, keep their pictures. A texture none of the room's materials samples
  is left out of the room, with its picture (the build's metadata lists it under `unused_textures`).
- The texture keeps its name, so **every kit material that samples it** shows the new picture, with the
  material's shader, its samplers (repeat or clamp) and its texture animations as they are. Your model's UVs
  decide where the picture lands; the size of the kit's texture doesn't matter.
- A picture is an 8-bit RGB or RGBA PNG, 64 to 1024 pixels wide (a multiple of 64) and 8 to 1024 high (a
  multiple of 8), up to 8 MiB. It is stored as it is (RGBA8, sRGB when the kit's texture is) with a full
  mip chain down to 1 x 1 that the builder makes for you (each level the mean of four texels, in linear
  light for sRGB), like the kit's own textures, so a picture far away doesn't shimmer. Don't make it larger
  than the room needs (about 64 to 128 pixels per metre): a 1024 x 1024 picture takes 5.6 MiB of the room, a
  512 x 512 one 1.4 MiB, and every room that uses it carries its own copy (see [Memory](#memory)).
- Colour textures can be replaced (BC1, BC2, BC3 and RGBA8 in the kit), and the grey ones of blended and scrolling materials
  (BC4 and BC5: drifting mist, glows, falling snow, the sea's foam mask). A grey texture's picture is read as numbers, not as
  colour (no sRGB): the material gets its red, green and blue where the kit's had its grey, and its alpha where the kit's had
  its mask (BC4: the grey again; BC5: its second channel). For a soft mask, paint the picture white with the mask in its alpha.
  The packed form of such a picture is BC1 or BC3 without sRGB.
- Pick a kit material that behaves as the surface should: opaque, cut out or see-through is the material's,
  not the picture's.
- `import_texture` copies a PNG into the package (`assets/<name>.png`) and checks its size; `check_stage`
  reports a missing picture or a size the builder refuses; the builder reports a name the kit room doesn't have.

### Extra materials

A texture override changes a kit texture everywhere in the room: all of the room's walls drawn with the kit's wall
material show the one new wall picture. The game's dungeon rooms use 8 to 15 colour textures each (a lower wall
course, a floor border, pillars, door frames); a kit room often has one wall material. `extra_materials` gives a room
**materials of its own**: each one a copy of a kit material that samples new pictures in place of some of its kit
textures.

```json
{"room": 0, "kit": {"stage": "MiniHyo", "room": 0}, "ground": "stage-tex/hall.glb",
 "materials": {"floor": "Y_keyitem_boots_dragon3_lambert108_v", "wall": "lambert5_v", "plinth": "wall_lower"},
 "textures": {"Txy_koori6": "stage-tex/frost_wall.png"},
 "extra_materials": {
   "wall_lower":   {"from": "lambert5_v", "textures": {"Txy_koori6": "stage-tex/wall_lower.png"}},
   "pillar":       {"from": "lambert5_v", "textures": {"Txy_koori6": "stage-tex/pillar.png"}},
   "floor_border": {"from": "Y_keyitem_boots_dragon3_lambert108_v", "textures": {"Txy_koori8": "stage-tex/border.png"}}}}
```

- The key is the new material's name (letters, digits, `_`, `.`, `-`; not a name the kit room's materials have). The
  ground model's material of that name is drawn with it, as a kit material's name is; `materials` can also map other
  model materials to it (`"plinth": "wall_lower"` above).
- `from` is a kit material of the room's kit room (`list_kit_materials`). The copy keeps everything of it: its
  shader, its samplers (repeat or clamp), its render state (opaque, cut out or see-through), its light and its
  texture animations. So the new surface is lit and shaded exactly as the kit's surface is; only the picture differs.
- `textures` maps 1 to 4 of the textures `from` samples to the package's PNGs (the same pictures as for
  [New pictures for kit textures](#new-pictures-for-kit-textures): colour textures only, 64 to 1024 wide, 8 to 1024
  high, a full mip chain made for you). The textures it doesn't name stay the kit's.
- The copy's pictures are textures of their own: the room's `textures` overrides don't change them, and they don't
  change the kit material or its other copies. In the example the walls show `frost_wall.png`, the plinth
  `wall_lower.png` and the pillars `pillar.png`, all three with the kit's wall shader.
- Up to 64 extra materials per room, with up to 64 different pictures among them (a picture several of them use counts
  once), on top of the 8 `textures` overrides. Nintendo's fullest room has 57 materials (the Earth Temple's).
- `"blend": "alpha"` draws the copy blended over what is behind it by its picture's alpha (a veil, a stained window, a
  light shaft), `"blend": "add"` adds its light (a glow, a beam). The copy is then drawn as the game's glows are: after the
  solid world, with blending on and without writing depth or testing alpha, and over the other translucent surfaces of
  its model (a model's blended copies come first in it: the game draws a model's translucent materials in the reverse of
  their order, the room's models likewise, model 0's last). For `"alpha"`, take a `from` whose shader passes
  the picture's alpha on (a cut-out or see-through kit material); a solid one's shader gives alpha 1, so the copy covers.
  Up to 30 blended extra materials a room (Windfall has 30 blended materials).
- `"moves_like": "<kit material>"` plays that kit material's texture animation on the copy (the lava's flow, falling
  water, a scrolling glow) instead of its own kit material's. It must be a material of the same kit model with a texture
  animation (the builder says when it isn't). Up to 8 a room (Nintendo's most: 8 scrolling materials). A copy the ground model doesn't use is left out (the build's metadata
  lists it under `unused_extra_materials`).
- `"scroll"` moves the copy's picture on its own: `{"u": 0, "v": 0.4}` is 0.4 repeats of the picture a second along its
  V (flowing water, drifting fog, a conveyor), -10 to 10 on each axis. `"wobble": {"u": 0.06, "seconds": 3}` adds a sway
  of up to one repeat on each axis (`u`, `v`, 0 to 1; `v` a quarter turn behind `u`) with that period (0.5 to 20 s): the
  slow shimmer of water. The port writes the copy a texture animation of its own, as the game's lava and waterfalls have
  (a translation of its first picture): into the kit model's animation when it has one, so the speed is rounded to a
  whole number of repeats over its length (Dragon Roost's cavern rooms: 14 s, steps of 0.07 a second), else into one of
  20 s (steps of 0.05). The kit material's shader must apply the texture matrix, and not all do: Dragon Roost Cavern's
  floor (`M_NewD2` room 12, `E3mR00jimen1_v`) flows, the Earth Temple's (`M_Dai` room 3, `GDR03yuka_v`) stays still with
  the same scroll. Try the `from` material in the game; a kit material the game itself scrolls (its lava, its waterfalls)
  always moves.
  Up to 8 a room (Nintendo's most). Example:
  `"water": {"from": "E3mR00jimen1_v", "textures": {"Txm_DDR00jm01": "assets/water.png"}, "scroll": {"v": 0.4, "wobble": {"u": 0.06, "seconds": 3}}}`.
- `"with_water": true` makes the copy part of the room's moving water (see
  [Water that drains and fills](#water-that-drains-and-fills)): a light layer, foam or reflections drawn on the water
  go down and up with it. Only in a room with `water`, and for a copy of a material of another kit model than the
  water layer's (a copy of the water layer's own material moves with it anyway); all of a room's `with_water` copies
  come from one kit model.
- Not for `"ground": "kit"` (the kit room as it is has no ground model of yours).
- Keep the pictures out of `assets/` and `textures/` if the package must also run on a port older than this
  feature: there, a code mod's package counts every PNG in those folders as a HUD texture (see the
  [HUD texture budget](mod-sdk-v2.md#packages-with-content-and-images)). Since this update stage pictures don't count.

### Packed pictures

A picture of the package is stored exactly, as 4 bytes per texel. The game stores its own pictures in blocks of 4 x 4 texels
(BC1): an eighth of the memory, with a small loss. `packed_textures` does the same with the room's own pictures,
`textures` and `extra_materials` alike:

```json
{"room": 1, "kit": {"stage": "MiniHyo", "room": 0}, "ground": "stage-tex/hub.glb",
 "textures": {"Txy_koori6": "stage-tex/wall.png", "Txy_koori8": "stage-tex/starmap.png"},
 "packed_textures": ["stage-tex/wall.png"]}
```

`true` packs all the room's pictures; a list names those to pack, and the others stay exact. Each room has its own setting,
also for a picture that several rooms use. Without the field a room is the same bytes as before.

| Picture with its smaller sizes | exact | packed | packed, with transparent parts |
|---|---|---|---|
| 1024 x 1024 | 5.4 MiB | 0.67 MiB | 1.34 MiB |
| 512 x 512 | 1.4 MiB | 0.17 MiB | 0.34 MiB |
| 256 x 256 | 0.36 MiB | 0.04 MiB | 0.09 MiB |
| 2048 x 2048 | — | 2.7 MiB | 5.3 MiB |
| 4096 x 4096 | — | 10.7 MiB | 21.3 MiB |

- **Sizes.** A packed picture may be up to 4096 x 4096 (the game's own room pictures reach 4096, at Windfall and in Ganon's
  Tower), one stored exactly up to 1024. The packed pictures of a room may take 16 MiB together (Windfall's take 14.2 MB):
  one 4096 x 4096 picture and some smaller ones. A picture's PNG may be up to 32 MiB. Packing a 4096 x 4096 picture takes the
  port a while once, when the stage is first built.

- **What it costs.** A block has two colours of its own and two between them. Walls, stone, wood, soft shades and single lines
  on one colour come out very close to the picture. A block with three different colours (a two-coloured gold line on
  blue) can't keep them all: the line's edge changes a little, which shows from close up. Make such lines at least four texels
  wide, use a larger picture, or leave that one out of the list.
- **The report.** The port packs a picture once, when the stage is built, and keeps it with the stage. The log then has each
  picture of the room with its size before and after and its error, and each room's loaded rooms with and without packing:
  `dB` is the overall closeness (above 40 hard to tell apart, below 35 worth a look), `texel` the colour difference that one
  texel in a hundred exceeds and `block` the same for the average of a block. A picture over 5 (`texel`: fine
  lines) or 1.5 (`block`: steps in soft shades) is named in the result's notes too ("loses visibly when packed"). The notes are
  a hint where to look; judge it in the game.
- `check_stage` counts packed pictures with their packed size.
- The format is the game's own (BC1, or BC3 for a picture with transparent parts, in its tiling), so it looks the same on every
  graphics card. A phone without support for it unpacks the pictures as it does the game's: a 4096 x 4096 one becomes 85 MiB
  of texture memory there.
- Versions of the port from before this field refuse a package that has it.

### Memory

The game keeps the room Link is in **and every room its room table lists** (each room behind one of its doors,
and each room joined to it) loaded at once, each room archive whole, next to the stage archive. A hub with many
doors loads many rooms. They share the game's memory for room archives: when they don't fit, a room's load fails
and the game halts (`d_s_room.cpp:637 "fileList != (0)"`).

- A room archive holds only what the room draws: its ground model, the kit materials it uses, the kit textures
  those sample (or their new pictures), its extra materials' pictures and the kit's shader archives. So its size
  follows the room: a small room with the kit's own pictures takes 1 to 2 MiB; new pictures (texture overrides and
  extra materials' pictures alike) take 5.6 MiB (1024 x 1024) or 1.4 MiB (512 x 512) each, in every room that uses
  them, or an eighth of that [packed](#packed-pictures) (each room archive is separate: a picture several rooms share is in each; inside one room a picture several
  extra materials use is stored once).
- **Keep each room's loaded rooms under 96 MiB** together with the stage archive (about 6 MiB). The guideline:
  rooms loaded together x their typical size. Nine rooms of 10 MiB (six 512 x 512 and two 1024 x 1024 pictures
  each) fit; nine rooms with six 1024 x 1024 pictures each (35 MiB) do not.
- `check_stage` warns about a room whose loaded rooms are estimated over the limit (the pictures exactly, texture
  overrides and extra materials' pictures, the ground model and the kit by estimate). `rebuild_stage` gives the built sizes: the game's log has each room's
  archive and what it loads with its rooms, and the result's notes name a room over the limit.
- Over the limit: [pack the pictures](#packed-pictures), give the hub fewer doors and joins (a corridor room between the hub and a far room loads only
  its two neighbours), use smaller pictures where they are seen from afar, or the kit's own textures in some rooms.

## The dungeon map

A stage with `map` has a dungeon map on the map screen (the GamePad's MAP, or the menu's MAP tab with the
Pro Controller). It looks like the maps of Nintendo's dungeons: the page is the game's own dungeon map page, set to
the stage, and the port draws the plan of the floor shown in the style of the game's plans, with the game's map
icons:

- the banner shows the stage's title in the game's font;
- a floor button per floor (the game's buttons, labelled in the game's font and its own words for the floors,
  such as "B2" or "1F"); Link's face sits beside the button of his floor, and with the compass the boss skull
  beside the boss door's floor;
- the rooms Link has been in, and the room he is in: sand with a brown edge, as the game draws its rooms; his face
  with the arrow of the way he faces;
- with the stage's dungeon map (a chest with `"item": "map"`): every room, the ones he hasn't been in faint grey;
- the doors of the rooms on the map (the game's grey door mark), and the stairs: where a door or a `joins` passage
  leads to another floor, that floor's label on a blue plate with an arrow up or down;
- with the compass: the chests still closed (the game's chest icon; opened chests leave the map, as in the game)
  and the boss skull at the boss door.

The floors are the rooms' `floor` fields (1F to 5F, B1 to B5): a floor gets a button once the map shows a room on
it (with the dungeon map every floor; without it, the floors Link has been on), the lowest at the bottom. When a
stage has more than five floors, the buttons show the highest five, as the game's page has five. A stage with one
floor shows one button. Floors the game has no text for (B3 to B5, 5F) take the game's word with their number.

The floor buttons switch floors, as in Nintendo's dungeons: touch a button on the GamePad (or, on the TV's map
page with the Pro Controller, press up or down on the D-pad), and the map shows that floor's rooms; the floor
shown has the larger yellow button. Link's face on the plan shows only on his own floor. The map opens on Link's
floor and goes back to it whenever he goes into another room or onto another floor.

The rooms' shapes come from their floors, seen from above. A room can have a picture of its own instead: its
`map_image` (a PNG of the package, up to 2048 x 2048 and 4 MiB) is drawn over the area of the room's floor as it
is (faint while only the dungeon map shows the room), for a mod maker who draws the stage's map. Draw it in the
game's style to match: sand rooms with a brown edge on a transparent background, the room's floor filling the
picture's area.

## Saves

The game's save file never names a mod stage. When the player saves in the stage, the save file stores the
stage's `entrance`, so the file always loads, with or without the package. Where in the stage the save was
made is kept in the port's save area for mods (with story progress, after the game's own bytes): loading
that Quest Log while the package is installed continues in the stage, at the spawn Link came in by.
Without the package, or when the stage has changed so that spawn is gone, it continues at the entrance.
Continuing inside the stage needs the game built with code-mod support (the same as story progress);
otherwise the Quest Log continues at the entrance.

Each save group keeps its own flags, as each of the game's dungeons does: which chests are open and which
doors unlocked, the switches, the rooms Link has seen, the small keys and the map, compass and boss key. They
are kept in the port's save area for mods and saved with the game's saves; the save file's own table of
stage flags is never written for a mod stage. Without code-mod support they are kept until the game is
closed. A save state made in the stage carries them; a portable save state (the editor's) keeps the stage
flags the game has when it is loaded.

A **Game Over** in the stage works as in the game's dungeons. **Continue** starts Link again at the
stage's start (the spawn he came in by). **Save** on the Game Over screen writes the save file with the
stage's `entrance` and keeps the stage's flags, and loading that Quest Log later continues in the stage, as
any save made there. **To Title Screen** without saving leaves the save file as it was.

## Save states

Save states made in a mod stage load only while the package that makes it is installed; otherwise the
state is refused with a message and nothing changes. The slot list names the stage by its id and package.

## Building

The port builds each stage when the game starts, from the player's game files (the template's stage
archive and the kit rooms) and your models, and keeps the result in the mod manager's data folder. A stage
is built again only when the package, the player's game files or the port's builder change; otherwise the
kept one is used. A stage the player's game can't make (another game version without the template, a
wrong kit material, an exit box that covers no floor) is left out with the reason in the game's log; the
rest of the package works.

The first start after a package is installed or updated doesn't wait for its stages:

- **In the background.** The build starts before the code mods compile and goes on while the game starts. The
  title screen comes up at once, and a line at the bottom of the picture says how far the build is ("Building
  The Rime Observatory: room 5 of 14", then "The Rime Observatory is ready"). Only going into the stage (an
  entry, a warp, a Quest Log or save state saved in it) waits for its files: the game's loading screen stays
  until they are written, and the line adds "the stage opens once it is built". A stage the builder fails on is
  left out once the build ends (the line and the log say why). `WWHD_MOD_STAGES_SYNC=1` builds every stage
  before the game starts, as earlier versions did.
- **Room by room.** Each room's archive is kept with the key of everything it is made of (its entry in the
  recipe, its ground model and pictures, the stage's doors, the kit room of the player's game and the builder's
  version). An update that changes one room rebuilds that room only; a change of the stage's own parts (events,
  lights, the entrance) rebuilds the stage archive only, which takes a moment.
- **In parallel.** The rooms that need building build at the same time (one worker process per core, up to
  eight; `WWHD_STAGE_JOBS=n` sets the number, `1` builds them one after another), and each picture is decoded
  and given its mip chain once however many rooms use it. The archives are the same bytes whichever way they
  are built.

The Rime Observatory (14 rooms) on an M3 Max: the stage built from nothing in about 3 to 5 seconds instead of
about 30, ready before the title screen; an update that changes one room, about 2 seconds.

Nothing from the game goes into a package: ship your models, the manifest and your own files only.

## Editor

With `--editor`, the warp list (`list_locations`) has a group **Mod stages** with every room of the
installed packages' stages, named by the stage's id and package. The `warp` command takes a package's stage
as `"stage": "stage:<package id>/<stage id>"`, for example
`{"command": "warp", "params": {"stage": "stage:mod-stage-cave/chamber", "room": 0, "point": 0}}`.

The editor's **Stages** tab (in the Outliner and under **Settings → Editor**) works on the open mod's stages:

- **New stage**: a room model (`.glb`), a template and an optional map title; **Create, build and warp in**
  copies the model into the mod, adds the stage, builds it and takes Link to its first spawn.
- Each stage's rooms, **Add room** (another model), **Rebuild**, **Warp in** and **Check** (the problems, as
  a list).
- **Switches and puzzles**: a **Switch** name (what the next piece sets, or a shutter or chest waits for),
  **Seconds** (a timed one), then **Crystal switch ahead**, **Floor switch ahead**, **Area switch here**, **Torch ahead
  (sets the switch)**, **Lit torch ahead** (with its style) and **AND here** (its inputs: names, comma-separated; it
  sets the Switch). The door's lock list has `enemies` and `sealed` (a sealed door to the room's own number stands
  in that room), and **Back bars switch** gives the next door back bars; the chest's list makes it appear on the
  switch, appear when the enemies are defeated or wait locked for the switch.
- **Decoration**: **Fire ahead**, **Lava flame ahead**, **Light here** (its **Brightness** next to it). Below them
  a list of the game's props and ambient effects ([Decorations and ambient effects](#decorations-and-ambient-effects),
  each with its help as a tooltip), its **Size** where the variant has one, a weather area's **Radius, height (m)**
  or the fireflies' **Count**, and **Prop ahead** (1.5 m in front of Link, facing him) or **Effect here** (at his
  feet).
- **Lava**: **Lava floor here** puts the game's lava floor at Link's feet (its size in the fields next to the
  button) and **Heat shimmer here** the heat haze. In the picture a lava floor shows as an orange outline with
  two round marks: the middle one moves it, the corner one sizes it (letting go is one undo step). Selecting it
  shows its size in the Stages tab, and **Remove this lava floor**. Give the room's model a `col_lava` surface at
  the same height and **Rebuild**.
- **Gates (open on the Switch, with a camera shot)**: **Shutter**, **Small shutter**, **Rising shutter**, **Big gate**,
  **Drop ladder**, **Rising stairs** and **Light bridge**, 3 m ahead of Link with their front towards him, opening
  on the **Switch** of the puzzle section.
- **Where Link stands**: inside the stage, a spawn, a return warp, an exit (to the sea outside the lava cave
  or to a spawn of the stage), a door to another room with its lock, a chest with its item, an enemy or a
  pot. In a room of the game, the stage's entry.
- In the editor view, the stage's spawns, exits, doors, chests and warps show as boxes with their names. A
  click on an item's round mark shows its move handle; letting go of the handle moves it (one undo step).
  **Rebuild** shows the change in the game.

The same steps are commands, for scripts and MCP clients: `list_stages` (with each stage's switch names and
numbers and its puzzle pieces), `import_ground`, `import_texture`, `add_stage`, `add_room`, `set_stage_field`,
`place_in_stage`, `remove_stage`, `check_stage`, `rebuild_stage`, `set_stage_switch` and `reset_stage_save`
([the list](mod-editor.md#commands)). `rebuild_stage` while Link is in the stage swaps its changed rooms in
where he stands ([Live rooms](#live-rooms)); when the stage's own archive changed too (its room table, lights,
events) it loads the stage again there. [Building a dungeon with an AI assistant](mod-stages-ai.md) goes through a
whole stage built this way, with Blender.

### Live rooms

In the editor's test mode a room of the stage Link is in can change while you play it: save the room's `.glb` in
Blender (or a picture, or the manifest) and within a second or two the room is built again and swapped into the
running game, without a restart, a warp or a loading screen. The game's log says what happened:

```
[mod-stages] live rooms: the files of Z5xp70w changed: built again in 1.0 s, rooms changed: 0
[mod-stages] live rooms: Z5xp70w room 0 (rebuilt): Link is held and set on the new floor (from y 1200 to 1200; its floor read in 20 ms)
[mod-stages] live rooms: Z5xp70w room 0 swapped in, 0.59 s after it was asked for (Link is held and set on the new floor; steps 0/3/12/3)
```

How it works, the game's own way: the port watches the files the stage is built from (the manifest, the rooms'
ground models and pictures) while Link is in it. When one changes, the stage is built again in the background
(only the rooms whose inputs changed: the builder's room cache), and each room whose archive changed is swapped as
the game swaps rooms on a room change: the room gets the game's "delete" flag, its room scene removes the room's
model, collision and actors, and the game's `loadRoom` makes the room again from the new archive, actors and all.

- **Link is never left without a floor.** When he stands in the room being swapped, the new room's floor under
  him is looked up first. If there is one within 3 m above or 5 m below his feet, he is held where he is during
  the swap and then set on it ("Link is held and set on the new floor"). If there is none, the swap waits until
  he is in another room ("the swap waits until Link is in another room").
- **The rest of the world waits.** For the few steps the room is gone (about half a second) every actor made
  before the swap, Link and the camera wait: the other rooms' actors stay where they are, the stage's doors don't
  see the room without its enemies, and the camera keeps its view. The room's own actors are made again from
  its new layout (an enemy you beat in it comes back, as when the game reloads a room).
- **What a swap can't bring:** the stage's own archive (its room table, lights, events, a new room). When that
  changed too, the rooms are swapped in all the same and the log says that the rest takes effect the next time
  Link enters the stage (`rebuild_stage` loads the stage again in that case).
- A room the game hasn't loaded (not in the list of rooms around Link) isn't swapped: it loads rebuilt when he
  comes near. A file that fails to build leaves the room as it was, and the log says why.

The watch is on while test mode is; `live_rooms` turns it off and on and says what it did last (also in
`read_state` as `live_rooms`). `reload_room` with a `room` does the same for one room on request, whether or not
its files changed:

```json
{"command": "reload_room", "params": {"stage": "stage:sky-island/isle", "room": 0}}
```

The **Settings → Editor** panel has **Swap this room in, rebuilt** and the **Live rooms** switch next to
**Reload room**.

A guest mod that counts an enemy as beaten when its actor is deleted should check that its room isn't being
deleted: the room's status flags (`dStage_roomStatus_c`, HD `0x1047E8E8 + room * 0x22C`) have the delete flag `4`
while a room goes, on a swap as on the game's own room changes.

## Shaders

Your stage's rooms draw the kit's materials with your models, which the game draws with shader variants of
their own. The game compiles each the first time it draws it, so the first visit to a stage stutters a
little, unless the stage ships a **shader template** that setup prepares with the game's own shaders:

1. Play through the stage once (the editor's warp is enough), so every room has been drawn.
2. Close the game and run `python3 tools/shaderprep.py stage-template assets/stage.wwht` in the game's
   folder: it reads your shader caches (as `export` does; `--from DIR` names their folder) and keeps only what
   they have beyond the release's template. Play with a fresh cache, or with a cache from vanilla play only,
   so the file holds the stage's shaders and little else.
3. Name it in the stage: `"shaders": "assets/stage.wwht"`.

The file holds only hashes and render settings: no shader code and nothing of the game's files, so it may be
part of a package. Setup's shader preparation includes the templates of the enabled packages. For a package
installed after setup, run setup and choose **Repair** (the game's **Rebuild shader cache** asks for the same);
until then the stage's shaders compile during play. The game's log says whether a stage's template is
prepared yet.

## Limits

- The dungeon map can't be zoomed or moved by touch, and has at most five floors (the highest five). The stairs'
  plate is the port's (in the game's font and colours); the game draws its own from a layout the port can't place.
- Gates of one kind in a stage share their camera shot relative to the gate (see
  [Gates and camera shots](#gates-and-camera-shots)).
- Only the actors listed under [Actors](#actors) and your own SDK v3 actors ([Your own models in your stage](#your-own-models-in-your-stage)); no boss actor yet, and no actors of a kit room's own. A mod's own
  items (`item:<id>`) can't be in a stage's chest yet.
- A torch is lit by the game's fire (a burning stick, a fire arrow): a stage whose torch puzzle needs a stick has
  to give Link one the game's way (a Bokoblin's), or use a lit torch next to the unlit ones.
- The stage's rooms are lit by the template (or by the stage `light` names), changed by the light fields and the rooms'
  own lights (see [Light](#light)); a sky only comes with a template that has one. A light's fields change the room's
  main model, the actors and the fog; the sky colours and the colours of the kit's water, lava and sea models stay
  the row's.
- A stage has at most 16 rooms, 16 doors, 32 joins, 8 spawns, 8 exits and 8 camera zones (32 eyes) per room, 4 entries and 4 warps; a room at
  most 474 points of actors, within what the rooms loaded together may take ([How many actors a room holds](#how-many-actors-a-room-holds)) and 24 decorations and ambient effects (4 of them ambient effects), and a save group 32 chests and 64 game-set switches (doors and enemies, from 127 down to 64).
- A return warp has no light of its own; mark its spot in the ground model.
- The rooms loaded together (a room and its doors' and joins' rooms) share about 96 MiB of room archives with
  the stage archive; see [Memory](#memory).
- Ballad of Gales and the blue warp don't lead to or from a mod stage.

Corner-map guest mods can reuse a mod dungeon's current-room image, world bounds
and compass markers through `wwhd_dungeon_room_get`; see
[the SDK guide](mod-sdk-v2.md#current-room-maps-for-mod-dungeons). It uses the map
already supplied by the stage, so stage authors need no additional artwork.
