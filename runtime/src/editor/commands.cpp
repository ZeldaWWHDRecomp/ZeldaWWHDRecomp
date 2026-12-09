// World editor command layer (commands.h). No game dependencies.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#include "commands.h"
#include "marks.h"
#include "../mods/mod_stages_scenes.h"
#include "../test_input.h"
#include "../mods/mod_stages_puzzle.h"
#include "../mods/mod_stages_manifest.h"


#include "../mods/story_items_core.h"
#include "../mods/story_mail_book.h"
#include "../mods/story_record_keys.h"
#include "../mods/story_manifest.h"
#include "../mods/story_reload.h"

namespace editor {
namespace {
namespace fs = std::filesystem;
using story_notebook::ManifestActor;

// ---------------------------------------------------------------- the command list
const std::vector<CommandInfo> kCommands = {
    {"help", "The command list with each command's parameters, or one command.", {{"command", "string", "a command name"}}},
    {"list_mods", "The active mods the editor can open (each with placed actors, models, scenes or quests); a code-only package (a guest or native mod without world content) is listed with code_only: it opens for check_package, the editor can't change it.", {}},
    {"open_mod", "Opens a mod: later commands without \"mod\" act on it.", {{"mod", "string", "the mod's id", true}}},
    {"new_mod", "Creates a new, empty mod (a package of its own in the mod manager's mods folder), turns it on in the current mod profile and opens it. Refused when a mod with that id exists; other mods are not touched. Not an undo step: remove a mod you don't want in Settings > Mods (turn it off, then Remove).",
     {{"id", "string", "the new mod's id: up to 64 of a-z, 0-9, '-', '_' and '.' (not starting with '.')", true}, {"name", "string", "the name players see (up to 128 characters)", true},
      {"author", "string", "who made it"}, {"description", "string", "one or two sentences about it"}, {"stages", "boolean", "a mod of stages only (no story content: it needs no Story Notebook)"},
      {"confirm", "boolean", "must be true: a new package folder is written and the mod is turned on", true}},
     false, true},
    {"list_actors", "The open mod's placed actors (game actors and mod models).", {{"mod", "string", "another mod than the open one"}}},
    {"get_actor", "One placed actor as the manifest declares it.", {{"id", "string", "the actor's id", true}, {"mod", "string", ""}}},
    {"set_actor", "Sets one property of a placed actor (null removes it): light_spot (a lamp's lit spot each step, a mod lamp's or a game object's such as game:lamp, the game's own light: {spot: {x,y,z} in the actor's frame, lens, radius 20..5000, strength 0.1..4, color \"#rrggbb\"}; a lamp that turns sweeps it), searchlight (a mod lamp that works as the Forsaken Fortress's: {path: [points it sweeps], path_closed, speed_m, lens, radius, strength, color, hours night|always, turn, caught: {room, point, stage?} where its catch sends Link, stops_on: {switch | flag}, beam: a mod actor stretched from the lens to the spot, beam_length}), emitter (a mod model's continuous game particle effect: {effect: smoke, torch-flame, fire or sparks; offset {x,y,z} in the actor's frame; rate 0.1..4 times the effect's own; scale 0.1..8; direction {x,y,z} where it blows; alpha 0..255}), switch_move (a mod model that moves while a switch of its mod stage is on: {switch, move: {x, y, z}, seconds, off_switch (sends it back), sound}; the court's bars, a grate, a bridge), health and speed (a native redead, bokoblin, moblin, darknut, chuchu or keese: its health in the game's units, 1..127, and a factor 0.25..4 on the distance it covers; null: its own), cull_far (a mod model's draw distance, 1..64 in the game's cull units of about 50 m; the game's windmill 3, its ferris wheel 10; default 1, an animated mod actor 4), position, rotation, scale, model, lines, collision, behaviour, buoyancy, drift, anchor, grapple_points, distant, shoreline, chart_marker, arrival, calm_water, attention, animation, flag, stage, room, when, then, talks, look_at, path, parameters, defeated_flag, broken_flag, drops, native_drops, combat, carry, switch_flag, switch, texture, variant (a game object's). when: {quest, step, quests: [{quest, step}] (all must hold), item, time, flag, not_flag (a flag id)}. talks: up to 8 [{when?, lines, then?}], the first that matches is said (one without when last; not with lines or then). A chest's parameters: {item: green_rupee (1), blue_rupee (5), yellow_rupee (10), red_rupee (20), purple_rupee (50), orange_rupee (100, the default), silver_rupee (200), heart_piece (rupee_green ... and piece_of_heart are read too), heart_container, or item:<id> (one of the mod's items; with hold_up Link holds its model up)}.",
     {{"id", "string", "the actor's id", true}, {"property", "string", "the manifest field", true}, {"value", "any", "the new value; null removes the field", true}, {"mod", "string", ""}},
     true},
    {"move_actor", "Moves a placed actor.", {{"id", "string", "", true}, {"position", "point", "{x, y, z} in world units", true}, {"mod", "string", ""}}, true},
    {"rotate_actor", "Turns a placed actor.", {{"id", "string", "", true}, {"rotation", "point", "{x, y, z} in degrees", true}, {"mod", "string", ""}}, true},
    {"scale_actor", "Scales a placed actor.", {{"id", "string", "", true}, {"scale", "point", "{x, y, z}, each above 0 and up to 25.5", true}, {"mod", "string", ""}}, true},
    {"set_dialogue", "Sets what a placed actor says (up to three lines).", {{"id", "string", "", true}, {"lines", "any", "a string or a list of up to three strings", true}, {"mod", "string", ""}}, true},
    {"list_models", "The open mod's models and the actors that use them.", {{"mod", "string", ""}}},
    {"list_scenes", "The open mod's scenes: its data scenes (source data) and the shots its stages play by their own code (source stage_event: a gate's, the water's, a crystal's; read-only, get_scene shows one, preview_scene plays one through what orders it).", {{"mod", "string", ""}}},
    {"get_scene", "One scene as the manifest declares it.", {{"id", "string", "the scene's id (or give it as scene)"}, {"scene", "string", "the same as id"}, {"mod", "string", ""}}},
    {"set_scene", "Sets one property of a scene (trigger, steps or native; null removes trigger or native).", {{"id", "string", "the scene (or give it as scene)"}, {"scene", "string", "the same as id"}, {"property", "string", "trigger, steps or native", true}, {"value", "any", "", true}, {"mod", "string", ""}}, true},
    {"list_quests", "The open mod's quests and their steps.", {{"mod", "string", ""}}},
    {"set_quest_step", "Sets one property of a quest step (text, where, place, npc, available, sail_line, find...). place: {x, z} at sea, or inside {stage, room, sea: {x, z}, point} (or x, y, z instead of point). available may use flag / not_flag (a flag id or a list) and needs a text.",
     {{"quest", "string", "the quest's id", true}, {"step", "integer", "the step's n", true}, {"property", "string", "", true}, {"value", "any", "null removes the field", true}, {"mod", "string", ""}},
     true},
    {"batch", "Runs several changes of the open mod as one: each command as on its own, the package's rules checked once on the result, one undo step; on any error nothing is kept. For states that only exist as a whole: a small-key door and its key chest, a switch and the gate it opens renamed together (several fields at once), a scene step that branches are pointed to. Only changes that need no confirmation and no file.",
     {{"commands", "array", "[{command, params}] in order, 1 to 64", true}, {"mod", "string", ""}}, true},
    {"undo", "Takes back the last change.", {}},
    {"redo", "Does the last undone change again.", {}},
    {"history", "The undo and redo steps.", {}},
    {"validate", "Checks the open mod as the mod manager does.", {{"mod", "string", ""}}},
    {"save_package", "Writes the open mod's manifest into its package folder (replaces manifest.json).", {{"mod", "string", ""}, {"confirm", "boolean", "must be true: the file is replaced", true}}, false, true},
    {"restart_and_return", "Saves every changed package, then starts the game again with the same arguments and puts Link back where he is now (after the Quest Log is picked on the title screen), in Play or test mode as before: for changes that take effect only after a restart.",
     {{"confirm", "boolean", "must be true: the game restarts", true}}, false, true},
    {"revert_package", "Forgets the unsaved changes (an undo step).", {{"mod", "string", ""}, {"confirm", "boolean", "must be true", true}}, true, true},
    {"reload_room", "Without a room: leaves and enters the current room again (Link stays where he is): every actor of the room is created again. "
                    "With a room of the mod stage Link is in (live rooms): builds the stage again from the package's files (the open manifest, unsaved changes "
                    "included) and swaps that room in where Link is, without a warp: its model, collision and actors are made again, the other rooms' actors and "
                    "the camera stay. Where Link stands in it he is set on its new floor, or the swap waits until he is in another room (the log says which).",
     {{"stage", "string", "with room: the mod stage (stage:<mod>/<id> or its game name); default the one Link is in"}, {"room", "integer", "0..63: swap this room in (live rooms)"}}},
    {"live_rooms", "Live rooms' file watch (on with test mode): while Link is in a mod stage, a change of a file it is built from (the manifest, a room's GLB, "
                   "a picture) builds it again and swaps the changed rooms in where he is. Without \"on\": what it did last.",
     {{"on", "boolean", "turn the watch on or off"}}},
    {"list_locations", "Warp destinations: the islands, the game's stages and rooms, the installed packages' stages, and the open mod's actors and quest places.", {{"group", "string", "Islands, Rooms, Mod stages or Quest"}}},
    {"warp", "Warps Link with the game's own stage change. Not during a cutscene, dialogue or menu.",
     {{"stage", "string", "the stage name (sea, M_NewD2, ...), or a package's stage: stage:<mod>/<id>", true}, {"room", "integer", "0..63", true}, {"point", "integer", "a spawn point; without it: the room's first spawn point, or \"position\""},
      {"position", "point", "stand here instead of at a spawn point"}, {"angle", "integer", "heading with position, the game's 16-bit angle"}, {"play", "boolean", "hand Link the controls once he has arrived (Play), as a script's walk needs"}}},
    {"warp_to", "Warps to an entry of list_locations.", {{"location", "string", "the location's id", true}}},
    {"warp_back", "Back to where Link was before the last warp.", {}},
    {"read_state", "Link's stage, room and position (and his hearts: life and max_life in quarter hearts), the fly camera, test mode and the open mod's state.", {}},
    {"set_time", "Play-testing: sets the time of day the game's own way (dKy_instant_timechg), to see a place at night or by day.", {{"hour", "number", "0..24 (0 midnight, 12 noon)", true}}},
    {"press", "Play-testing: holds the game's controller buttons and/or the left stick for some TV frames (60 a second), as a player would: the title screen and its menus, a message's A, a choice (up/down then A), sword (B), items (X, Y, R). Answers at once; the presses run in the game's next frames.",
     {{"buttons", "any", "a button or a list: A, B, X, Y, L, R, ZL, ZR, plus, minus, up, down, left, right"}, {"stick", "object", "the left stick {x, y}, each -1..1 (y 1: away from the camera)"},
      {"frames", "integer", "how long it is held (1..600, default 6)"}}},
    {"touch", "Play-testing: a finger on the GamePad's screen at a point of the GamePad picture (screenshot with screen gamepad: 854 x 480, the GamePad's own screen) for some TV frames, as a player taps: the GamePad's chart, the item buttons, a mod's GamePad page. Answers at once; the touch runs in the game's next frames.",
     {{"x", "number", "0..854 from the picture's left", true}, {"y", "number", "0..480 from its top", true}, {"frames", "integer", "how long the finger stays (1..600, default 6)"}}},
    {"add_mark", "Marks the spot the game shows now for later work (as the Mark shortcut does while you play in test mode): a one-line note with the stage, room, Link's place, the camera's view (eye, target, field of view), the TV picture, the time, this build and the enabled mods' versions. Stored with the mod's data, not in its package.",
     {{"note", "string", "what should change here (one line)", true}, {"mod", "string", "default: the open mod"},
      {"pending", "boolean", "the view the Mark shortcut took before its note box (in the game), not a new one"}}},
    {"list_marks", "The marks of a mod (newest last): id, time, note, stage, room, whether resolved. get_mark gives one in full.",
     {{"mod", "string", "default: the open mod"}, {"open", "boolean", "true: only those not resolved yet"}, {"after", "integer", "only marks with a higher id"}}},
    {"get_mark", "One mark in full: its note, stage and room, Link's place and heading, the camera's eye, target and fovy, the picture's full path, the time, build and mods, and its resolution.",
     {{"id", "integer", "", true}, {"mod", "string", "default: the open mod"}}},
    {"resolve_mark", "Marks a mark done with a note on what was changed (again: the note is replaced). The mark stays in the list.",
     {{"id", "integer", "", true}, {"note", "string", "what was done (one line)", true}, {"mod", "string", "default: the open mod"}}},
    {"view_mark", "Puts the camera at a mark's view (its eye, target and field of view) in the editor's view, for a before/after screenshot. Link must be on the mark's stage (warp there first).",
     {{"id", "integer", "", true}, {"mod", "string", "default: the open mod"}}},
    {"wait_marks", "Waits until a mark newer than `after` is added (the Mark shortcut while someone plays, or add_mark), up to `seconds`; returns the newer marks (none: the time ran out). Over MCP the call waits; elsewhere it answers at once.",
     {{"after", "integer", "the highest mark id already seen (0: all)"}, {"seconds", "number", "how long to wait (1..120, default 30)"}, {"mod", "string", "default: the open mod"}}},
    {"check_marks", "Checks marks again (all, or ids): each mark on the stage the game has loaded gets its world back (time of day, weather, the stage's switches and event bits as they were at the mark), the camera at its view, a picture, compared with its accepted picture (accept_mark_view) or the find; then the player's world and camera exactly as before. Marks of other stages go to a background game (hidden, muted, its own save and data; check_results reads them). Per mark: state (unchanged, changed, open: not resolved yet), score (0 the same .. 1), the picture and a sheet (find | accepted | now); and a summary line.",
     {{"ids", "array", "mark ids (default: all)"}, {"mod", "string", "default: the open mod"}, {"background", "boolean", "false: no background game for other stages (default true)"}}},
    {"check_results", "The background game's results of a check_marks job (its \"job\"): done or still running; done, the marks' states, scores and sheets and the summary.",
     {{"job", "string", "", true}, {"mod", "string", "default: the open mod"}}},
    {"accept_mark_view", "Takes a mark's latest check picture as its accepted picture: later checks compare with it (a fix that was meant to change the view). Without one a check compares with the find.",
     {{"id", "integer", "", true}, {"mod", "string", "default: the open mod"}}},
    {"set_mark_checks", "Whether check_marks runs by itself after each room reload and stage rebuild (its summary goes to the log), and how long the background game waits for more checks.",
     {{"after_reload", "boolean", ""}, {"keep_minutes", "integer", "minutes the background game stays up after its last check (1..60, default 5)"}}},
    {"background_game", "The background game for agents (the same build and mod files, hidden and muted, its own save, data and settings; the player's game and saves are never touched): start (or reuse) it, its status, stop. It has an MCP interface of its own: start answers with its url, port and token once it is ready, and every editor command works there (warp, set_time, set_stage_switch, view_mark, screenshot, read_state, open_view/snapshot_view, refresh). One agent at a time holds a claim (renewed by each call that gives it, for `seconds`); only it gets the port and token. The game stays up keep_minutes after the last agent call.",
     {{"action", "string", "start, status or stop", true}, {"claim", "string", "the claim start gave you (status renews it, stop needs it)"},
      {"seconds", "number", "how long the claim lasts without a call (30..3600, default 300)"}, {"mod", "string", "default: the open mod"}}},
    {"test_background_game", "Tests the background game on this computer (Windows too): starts it fresh, sends it to where Link is for one picture, and quits it; each step (OK or FAILED, its time and what it said) goes into a report file (the answer's \"report\") and the log. Answers at once; the report fills in within a minute or two.",
     {{"mod", "string", "default: the open mod"}}},
    {"open_view", "A view for pictures (an agent's camera): eye, target, field of view and picture size; snapshot_view takes its picture (the editor's camera goes there and comes back). Meant for the background game (background_game), where nobody watches the screen.",
     {{"eye", "point", "", true}, {"target", "point", "", true}, {"fovy", "number", "degrees (default: the camera's own)"}, {"w", "integer", "picture width (default 1280)"}, {"h", "integer", "picture height (default 720)"}}},
    {"set_view", "Changes a view's eye, target or field of view.", {{"id", "integer", "", true}, {"eye", "point", ""}, {"target", "point", ""}, {"fovy", "number", ""}}},
    {"snapshot_view", "A picture of a view now: the path of its PNG.", {{"id", "integer", "", true}}},
    {"close_view", "Forgets a view.", {{"id", "integer", "", true}}},
    {"walk_to", "Play-testing: Link walks to a point with the left stick, steered every frame from his place and the camera's heading, until he is within reach or the time runs out (he does not jump gaps or climb; walls stop him). read_state's walk says walking, arrived or stopped and why. While playing.",
     {{"position", "point", "{x, y, z}", true}, {"within", "number", "how close counts as there (20..2000, default 60)"}, {"seconds", "number", "how long it may take (1..120, default 20)"}}},
    {"defeat_enemies", "Play-testing: the enemies in Link's room (within radius of him, or all of them) are defeated the game's own way: each takes a light arrow's hit from Link and dies its light-arrow death (its item drop, its death switch, the room's enemies-dead shutter or door). Bosses and enemies out of reach (burrowed, under water) are left; read_state's defeat says how it went. how: remove only deletes them (no drop, no death switch).",
     {{"radius", "number", "around Link (0 or none: his whole room)"}, {"how", "string", "defeat (default) or remove"}}},
    {"give_item", "Play-testing: gives Link an item the game's own way (execItemGet), as a chest or a shop would: rupees, hearts, a piece of heart, ammo, the small key of the stage he is in, an inventory item.",
     {{"item", "string", "the item's name (small_key, green_rupee, piece_of_heart or heart_piece, boomerang, ...)", true}}},
    {"fly_camera", "The free camera: Link stays where he is and gets no input; fly with the mouse, WASD, Q/E, Shift (faster), or the controller's sticks and shoulder buttons.",
     {{"on", "boolean", "", true}, {"place_link", "boolean", "when turning it off: Link moves to the camera's position"}}},
    {"test_mode", "Test mode: in-game saves go to a separate test save, and the test commands are allowed.", {{"on", "boolean", "", true}}},
    {"reset_quest", "Test mode: erases the open mod's story progress from the loaded Quest Log: its quests, flags, letters, the charts and items Link got from it (never another mod's, never the game's own).", {{"mod", "string", ""}, {"confirm", "boolean", "must be true", true}}, false, true},
    {"save_state", "Test mode: saves a test state (the game's progress, Link's place and the open mod's flags).", {{"slot", "integer", "1..3", true}, {"kind", "string", "portable (default) or full"}}},
    {"load_state", "Test mode: loads a test state (the game's current progress is replaced).",
     {{"slot", "integer", "1..3", true}, {"kind", "string", "portable (default) or full"}, {"confirm", "boolean", "must be true: the current progress is replaced", true}}, false, true},
    {"command_log", "The last commands with their parameters and results.", {{"count", "integer", "how many (default 20)"}}},
    // building new content
    {"list_actor_types", "The kinds of actor add_actor places, and which appear without a restart; a kind's variants are the choices of its option (who a resident is).", {}},
    {"add_actor", "Places a new actor of the open mod at Link, at the fly camera or at a position (snapped to the ground).",
     {{"type", "string", "a list_actor_types type: sign, resident, chest, pot, barrel, crate, switch, door, chuchu, bokoblin, moblin, keese, miniblin, peahat, darknut, rat_hole, bokobaba, bubble, octorok, stalfos, redead, mothula, morth, magtail, poe, armos, armos_knight, kargaroc, wizzrobe, warship, gyorg, floormaster, big_octo, wall_cannon, model, model_enemy, model_carry; or a game object \"game:<id>\" or an island building \"piece:<id>\" (list_game_objects)", true},
      {"id", "string", "the new id (default: from the type)"}, {"at", "string", "link (default), camera or position"},
      {"position", "point", "with at = position"}, {"stage", "string", "with at = position (default: Link's)"}, {"room", "integer", "with at = position (default: Link's or the sea square's)"},
      {"angle", "number", "heading in degrees (default: facing like Link or the camera)"}, {"snap", "boolean", "onto the ground below (default true)"},
      {"model", "string", "the model for model types"}, {"options", "object", "resident (who: a list_actor_types variant such as uo2, um1, sa2 or the seated ym1), variant (an enemy's: chuchu green, red, blue, yellow or black; bokoblin stick, shield or machete; keese normal or fire; peahat peahat or seahat; bubble red or blue), switch (a door's switch id), path (a wall cannon's firing area: one of the mod's area paths; without it a new area in front is added), lines; variant also for a game object (list_game_objects)"}, {"mod", "string", ""}},
     true},
    {"list_game_objects", "The game's own objects and island buildings a mod places by reference (add_actor type \"game:<id>\" or \"piece:<id>\"; a building is prepared from the player's game files when first placed: state preparing, ready or failed), by category, with their variants, turn and scale limits and whether the player's game files have them.",
     {{"category", "string", "only this category"}, {"query", "string", "only those whose id, label or description contains this"}}},
    // ---- an actor's route (commands_route.cpp): a placed resident who walks (uo1, uo2, uo3, um1, um2) or a skinned model
    {"add_route_point", "Adds a point to an actor's route (its first point starts the route) at Link, the fly camera or a position, snapped to the ground. A resident starts at its position and walks to its points with its own walk (ub, uw and sa: a walk borrowed from another villager, fitted to them); a model's route lists every point, its position first.",
     {{"id", "string", "the actor", true}, {"at", "string", "link (default), camera or position"}, {"position", "point", "with at = position"},
      {"after", "integer", "insert after this point number (0: first; default: at the end)"}, {"snap", "boolean", "onto the ground (default true)"}, {"mod", "string", ""}},
     true},
    {"move_route_point", "Moves one point of an actor's route.",
     {{"id", "string", "", true}, {"point", "integer", "the point number (1 = the first after a resident's position)", true}, {"position", "point", "where to"},
      {"at", "string", "link or camera instead of position"}, {"snap", "boolean", "with at: onto the ground (default true)"}, {"mod", "string", ""}},
     true},
    {"remove_route_point", "Removes one point of an actor's route (the route goes when too few points are left).",
     {{"id", "string", "", true}, {"point", "integer", "the point number", true}, {"mod", "string", ""}}, true},
    {"reorder_route_point", "Moves a route point to another place in the order.",
     {{"id", "string", "", true}, {"point", "integer", "the point number", true}, {"to", "integer", "its new number", true}, {"mod", "string", ""}}, true},
    {"set_route", "Sets an actor's route settings: speed (game units per second; a resident: 0.5 to 2 times its own pace, null for its own), mode (once, loop or back_and_forth), pauses (short strolling pauses), and for a model its walk and idle clips.",
     {{"id", "string", "", true}, {"speed", "number|null", "units per second"}, {"mode", "string", "once, loop or back_and_forth"}, {"pauses", "boolean", "short strolling pauses on the way"},
      {"walk", "string|null", "a model's walk clip (default walk)"}, {"idle", "string|null", "a model's idle clip (default idle)"}, {"mod", "string", ""}},
     true},
    {"remove_route", "Removes an actor's route: it stands where it is placed.", {{"id", "string", "", true}, {"mod", "string", ""}}, true},
    // ---- the mod's stages (commands_stages.cpp, docs/mod-stages.md): new places built from the package's models
    {"import_ground", "Copies a room's .glb (from Blender, say) into the package (assets/<name>.glb, or \"as\") for add_stage, add_room or a rebuild; reports its parts, the parts without UVs and its material names.",
     {{"file", "string", "the .glb", true}, {"as", "string", "its path in the package"}, {"confirm", "boolean", "replace a different file of that name"}, {"mod", "string", ""}}},
    {"import_texture", "Copies a picture (an 8-bit RGB or RGBA .png, 64..1024 texels wide in steps of 64, 8..1024 high in steps of 8) into the package (assets/<name>.png, or \"as\") for a room's \"textures\" (set_stage_field rooms/<n>/textures {\"<kit texture>\": \"assets/<name>.png\"}): it replaces that kit texture's picture in this stage's room only; or for a room's \"extra_materials\" (a copy of a kit material that samples the picture, for a surface of its own).",
     {{"file", "string", "the .png", true}, {"as", "string", "its path in the package"}, {"confirm", "boolean", "replace a different file of that name"}, {"mod", "string", ""}}},
    {"place_in_stage", "Places something of a stage where Link (or the fly camera, or a position) is: a spawn (\"point\" moves one), an exit box on the floor (\"to\": where it leads), a door facing his way (\"to_room\", \"lock\"), a return warp, a checkpoint (where a fall brings Link back once he has stood in it), a chest 1.5 m ahead facing him (\"item\"), an enemy (\"actor\", \"variant\"), a pot (\"drops\": what is in it), the game's lava floor at his feet (\"size\" {x, z}, default 10 m square) or the heat haze over it, a piece of the puzzle kit or decoration (crystal_switch, floor_switch, torch, fire, lava_flame 1.5 m ahead; and_switch, area_switch, enemies_dead_switch (the game's ALLdie: \"sets\" its switch when the room's enemies, or a \"group\"'s, are defeated), light at his feet; their fields as in the manifest: sets, inputs, seconds, brightness, ...); one of the game's decorative props (\"what\": \"decoration\", \"variant\": knight_statue, tapestry, crate, water_jar, ice_block, ..., \"scale\") 1.5 m ahead or an ambient effect (\"what\": \"ambient\", \"variant\": snow, dust or fireflies; \"radius_m\", \"height_m\", \"count\") at his feet; a moving platform or trap (moving_platform, elevator, rotating_platform, floor_spikes, spike_wall at his feet; blade_trap, beamos 3 m ahead; their fields as in the manifest: switch, path_points, speed, ...); a gate that opens on a \"switch\" with the game's camera shot (shutter, big_gate, drop_ladder, rising_stairs, light_bridge) 3 m ahead, its front towards him (\"variant\", \"camera\", \"cutscene\", \"length_m\", \"tall\"); or, standing in a game room, an entry (the way in, \"to_room\", \"to_point\").",
     {{"stage", "string", "", true}, {"what", "string", "spawn, exit, door, warp, checkpoint, entry, chest, enemy, pot, big_pot, lava, heat_shimmer, crystal_switch, floor_switch, torch, light, and_switch, area_switch, enemies_dead_switch, fire, lava_flame, decoration, ambient, moving_platform, elevator, rotating_platform, floor_spikes, blade_trap, spike_wall, beamos, shutter, big_gate, drop_ladder, rising_stairs or light_bridge", true}, {"at", "string", "link (default), camera or position: with position the thing stands exactly there (not ahead)"}, {"angle", "number", "the way it faces, in degrees (default: as Link or the camera faces)"},
      {"position", "point", "with at = position"}, {"room", "integer", "with at = position"}, {"id", "string", "its id"}, {"point", "integer", "a spawn's point"},
      {"start", "string", "a spawn's arrival: stand (default), fall (from above) or door (through a door into this room: he dashes in from its doorway; the spawn is the other room's)"},
      {"door", "integer", "a door spawn's door (its index in the stage's doors; default: the room's nearest)"},
      {"to", "object", "an exit's or warp's place; a blade_trap's far end {x, y, z}"}, {"to_room", "integer", "a door's other room (its own room: a door of one room, as a keep's way in or a sealed door), an entry's room"}, {"to_point", "integer", "an entry's spawn point"},
      {"lock", "string", "none, small_key, boss, shutter, enemies or sealed (to_room: this room)"}, {"switch", "any", "a shutter's switch, or the switch that drives an elevator, rotating_platform, floor_spikes or spike_wall (a name or 0..63); a gate's (shutter, big_gate, drop_ladder, rising_stairs, light_bridge)"},
      {"camera", "object", "a gate's shot: {position, target} in the room and/or seconds; a crystal_switch's, when it is struck (once per save): {position, target, seconds}"}, {"cutscene", "boolean", "false: a ladder or the stairs without the shot"},
      {"length_m", "number", "a drop ladder's: 4.5, 6, 9, 12 or 15"}, {"tall", "boolean", "the rising stairs: 31 steps up 8 m"}, {"opens_when_enemies_dead", "boolean|string", "an earth shutter (variant earth): shut while its room has enemies (true) or a group's (its name), open when they are defeated, without a switch"}, {"caught", "object", "a searchlight's (enemy, actor searchlight): the place {room, point[, stage]} its catch sends Link (the game's catch shot first)"},
      {"path_closed", "boolean", "an enemy's path_points go round (a patrol, a searchlight's sweep)"}, {"sight_m", "number", "a patrolling Bokoblin's sight (1 to 25 m)"}, {"stops_on", "any", "a fire's switch that puts it out; a searchlight's that keeps it still and dark"}, {"operator", "string", "a searchlight's bokoblin: the id of one of its room within 6 m, with path_points (its way from its post), that works it (the lamp goes still when it leaves its post or is defeated)"},
      {"speed", "any", "a moving_platform's (m/s, 0.5 to 4.5) or a blade_trap's (normal, fast, fastest); an enemy's: a factor 0.25..4 on the distance it covers"}, {"loop", "boolean", "a moving_platform goes round its path"},
      {"smooth", "boolean", "a moving_platform glides through its points"}, {"dwell_s", "number", "a moving_platform's rest at each stop (seconds, 0 to 10)"}, {"starts", "string", "an elevator's: down or up"}, {"axis", "string", "a rotating_platform's: vertical or horizontal"},
      {"range_m", "number", "a beamos's sight, 5 to 30 m"}, {"sound", "boolean", "floor spikes' sound"},
      {"back_switch", "any", "a door's back bars: the switch that opens them"}, {"item", "string", "a chest's: small_key, map, compass, boss_key, heart_container or a game item (docs/mod-stages.md)"},
      {"appears_on_switch", "any", "a chest's, a wizzrobe's or a star_gyre's"}, {"appears_when_enemies_dead", "boolean", "a chest's"}, {"locked_until_switch", "any", "a chest's"},
      {"health", "integer", "an enemy's health over the game's (bokoblin, darknut, chuchu, keese: 1..127, the game's units)"}, {"sets", "any", "the switch a puzzle piece sets; an enemy's: its defeat turns it on; a searchlight's (enemy, actor searchlight) it turns on when it finds Link, instead of caught"}, {"group", "string", "an enemy's group, or the group an enemies_dead_switch waits for (default: its whole room)"}, {"time", "string", "day or night: there only by day (6:00 to 18:00) or by night, the game's layers (an enemy, pot, piece of the puzzle kit or decoration)"}, {"inputs", "array", "an and_switch's switches"}, {"seconds", "number", "a timed crystal switch or torch"},
      {"hold", "any", ""}, {"weight", "string", "a floor switch: light or heavy"}, {"stays_down", "boolean", ""}, {"lit", "boolean", ""}, {"mode", "string", "an and_switch: once or while"},
      {"radius", "number", "an area switch's"}, {"once", "boolean", ""}, {"timing", "string", "a lava flame's: a, b or steady"},
      {"scale", "number", "a decoration's size (its variant's range)"}, {"radius_m", "number", "a snow or dust area's radius (m)"},
      {"height_m", "number", "that area's height (m); a push block's height (m)"}, {"width_m", "number", "a push block's width (m)"}, {"count", "integer", "fireflies: 1 to 16"}, {"drops", "string", "what a pot or a decoration that breaks holds: none, random (by Link's health), supplies, heart, rupee, magic, arrows or bombs"}, {"brightness", "number", "a light's: 0.5 to 3"},
      {"actor", "string", "an enemy: chuchu, bokoblin, keese, darknut, armos, peahat or wizzrobe"}, {"variant", "string", "an enemy's (rime, star_gyre and astromancer: for a guest mod); a shutter's: tower, wind or earth"},
      {"wake_radius", "number", "an armos's, metres"}, {"wakes_on_switch", "any", "an armos sleeps until this switch"}, {"notice_m", "number", "a peahat's, metres across"},
      {"notice_height_m", "number", "a peahat's, metres up or down"}, {"leash_m", "number", "a star_gyre's (its guest mod)"}, {"path_points", "array", "a wizzrobe's or moving_platform's path: points {x, y, z} (the manifest's \"path\")"}, {"size", "object", "a box's size {x, y, z}; lava's area {x, z}"},
      {"style", "string", "an entry's: walk (default), updraft (the wind lifts Link first) or hole (Link falls in; the spawn is a fall spawn)"}, {"height", "number", "an updraft's lift in units (200..5000, default 1500)"}, {"after", "string", "a warp's: the chest (its id) that must be open first"}, {"angle", "number", ""}, {"mod", "string", ""}},
     true},
    {"notebook_page", "Opens (or closes) the Story Notebook's page over the game, as the player opens it from the Delivery Bag: the quests, their steps and where; take a screenshot to see it.",
     {{"open", "boolean", "true (default) opens it, false closes it"}, {"give", "boolean", "test mode: the notebook goes into the loaded save first, as its letter would put it"}}},
    {"set_package_info", "Sets the open mod's name, description, version or author (as the mod manager shows them), or how it needs the Story Notebook (story_notebook: required, optional or none).",
     {{"field", "string", "name, description, version, author or story_notebook", true}, {"value", "string", "", true}, {"mod", "string", ""}}, true},
    {"list_kit_materials", "A kit room's materials, for a stage room's \"materials\": each one's textures (names), how many of the room's triangles use it and the texture coordinates the room itself gives it (an atlas shows as a range inside 0..1); the main one is the default.",
     {{"stage", "string", "the game's stage (GTower, sea, M_NewD2...)", true}, {"room", "integer", "its room", true}}},
    {"export_glb", "Exports a room of the game (stage, room: every model of the room in place) or a game piece (piece: a building, island part or island) as a .glb for Blender into your own exports folder (<mod manager>/Exports, never a package): a reference for scale, style and material names. Metres (100 game units each), Y up; materials named as the game's (kit materials); collision: a <name>_col object by ground type; actors: an empty per placed actor. The file is your own copy of game content: never share it or put it into a mod.",
     {{"stage", "string", "a stage of the game (sea for the Great Sea)"}, {"room", "integer", "its room (sea 44 is Outset, 11 Windfall)"},
      {"piece", "string", "a game piece id instead (list_game_objects)"}, {"name", "string", "the file's name without .glb (default stage_roomN or the piece id)"},
      {"collision", "boolean", "add the collision, tagged by ground type"}, {"actors", "boolean", "a room: add an empty per placed actor"},
      {"max_texture", "integer", "halve textures larger than this (128..2048; default: full size)"}}},
    {"list_stage_templates", "The stages of the player's game files a mod stage can take as its template: their rooms (kit rooms), whether they have a sky (an open-air stage), the kinds of door they have models of (knob, boss, small_key, shutter), and whether their music can be borrowed (music_like). Filter with sky and door.",
     {{"sky", "boolean", "only stages with (true) or without (false) a sky"}, {"door", "string", "only stages with this kind of door: knob, boss, small_key, shutter"}}},
    {"get_stage", "One of the mod's stages as the manifest declares it, with every element (spawns, actors, exits, cameras, doors, joins, entries, warps) and its path for set_stage_field (rooms/0/actors/2, doors/1), each room's ground bounds (game units) and whether the stage passes its checks now (problem).",
     {{"stage", "string", "the stage's id", true}, {"mod", "string", ""}}},
    {"list_stages", "The mod's stages: id, template, kind, map, save group, rooms (ground, kit, floor, spawn points, exits, actors), doors, entries, whether the game has it built, its switches by name, the switches the game sets itself (game_switches: doors and enemies, by number) and how to warp in.",
     {{"mod", "string", ""}}},
    {"add_stage", "Adds a stage with one room whose ground is a .glb in the package (named materials and UVs, see the docs). The spawn is the model's middle on its lowest point unless \"spawn\" is given. Then rebuild_stage and warp in.",
     {{"id", "string", "the stage's id", true}, {"ground", "string", "the room's .glb in the package (assets/hall.glb)", true}, {"template", "string", "the game stage it takes its light, camera, doors and kit room from (default Cave01)"},
      {"kind", "string", "cave or dungeon (default dungeon)"}, {"kit", "integer|object", "the template's room whose materials the ground uses (default 0), or {stage, room} of any stage"},
      {"materials", "object", "the model's material names -> kit materials"}, {"material", "string", "the kit material for the rest"},
      {"spawn", "point", "where Link stands in the room"}, {"angle", "number", "the way he faces (degrees)"}, {"title", "string", "the dungeon map's title (gives the stage a map)"},
      {"music_like", "string", "a game stage whose music it plays"}, {"light", "object", "{stage, room}: lit as that place of the game is, through the day (the sea's: {stage: sea, room: 44}); default the template's light"}, {"entrance", "object", "{stage, room, point}: where a save made in it continues without the package (default sea 34 point 1)"},
      {"entry", "object", "a way in: {stage, room, position} of a box in a game room (size 200, into room 0 point 0)"}, {"mod", "string", ""}},
     true},
    {"add_room", "Adds a room to a stage: ground a .glb in the package (or \"kit\" with \"kit\": a game room as it is); join it with a door or a join.",
     {{"stage", "string", "", true}, {"ground", "string", "a .glb in the package, or kit", true}, {"kit", "integer|object", "the template's room number, or {stage, room}"},
      {"floor", "integer", "its floor on the map (1, 2, -1, ...)"}, {"materials", "object", ""}, {"material", "string", ""}, {"spawn", "point", "where Link stands in it"},
      {"angle", "number", ""}, {"mod", "string", ""}},
     true},
    {"set_stage_field", "Sets one field of a stage by its path, e.g. map, entrance, music_like, search_events (true: the Forsaken Fortress's searchlight catch events in its list, for wwhd_search_find), light, lights, doors, joins, entries, warps, rooms/1/exits, rooms/0/actors, rooms/0/spawns/0/position, rooms/2/materials, rooms/2/surfaces/<material> (the game's collision attributes for that material's triangles: {\"wall\": \"no_grab\"} for a wall or roof edge Link doesn't grab, \"climb\", \"ladder\", \"ground\": \"abyss\", \"pass\": [\"camera\", ...], \"shadows\": false, docs/mod-stages.md \"Surfaces\"), rooms/2/light (a name of the stage's lights or a light of its own); a list index one past the end adds, null removes. The value follows the manifest's format (docs/mod-stages.md).",
     {{"stage", "string", "", true}, {"field", "string", "the path in the stage", true}, {"value", "any", "the new value (null removes)"}, {"mod", "string", ""}},
     true},
    {"remove_stage", "Removes a stage from the mod.", {{"stage", "string", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"check_stage", "Checks the mod's stages (or one): the manifest's rules, rooms that can't be reached in play with the keys the stage gives before each locked door, missing ground files, ground models without UVs or with one material for everything. Problems: {severity, stage, field, message}.",
     {{"stage", "string", ""}, {"mod", "string", ""}}},
    {"rebuild_stage", "Builds the mod's stages (or one) again from the open manifest and the package's files, in the player's stage cache. In the stage Link is in its changed rooms are swapped in where he stands (or the stage loads again there when its Stage archive changed); others from their next way in. Reports each stage's problems from the builder.",
     {{"stage", "string", ""}, {"mod", "string", ""}}},
    {"set_stage_switch", "Test mode: turns one of the stage's switches on or off (its name in the manifest, as list_stages shows them, or its number), in the stage Link is in: to try a puzzle's later part. The game's log names every switch of a mod stage that changes. In the editor's view the game is held still: the stage answers the switch (a door's bars rising, a gate opening) when Play resumes; the result says whether it is playing.",
     {{"switch", "any", "a switch name or number", true}, {"on", "boolean", "default true"}, {"stage", "string", "the stage the name is in"}, {"mod", "string", ""}}},
    {"reset_stage_save", "Test mode: forgets what the loaded Quest Log keeps of the mod's stages (opened chests and doors, keys, map, compass) for a fresh run.",
     {{"stage", "string", "only its save group"}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, false, true},
    // ---- the mod's room paths (commands_paths.cpp): lines and areas its actors name by id ("path": "<id>")
    {"list_paths", "The mod's room paths: id, stage, room, closed, points, the actors that use each and its state in the game (its number and whether its record is written).",
     {{"mod", "string", ""}}},
    {"add_path", "Adds a room path in the room of Link, the fly camera or a position: an area (closed, the default: a square of \"size\" units around the place) or a line (closed false: from the place ahead along the heading), or the given points. A wall cannon's firing area is an area.",
     {{"id", "string", "the new id (default area or path)"}, {"closed", "boolean", "an area (default true) or a line"}, {"at", "string", "link (default), camera or position"},
      {"position", "point", "with at = position"}, {"stage", "string", "with at = position"}, {"room", "integer", "with at = position"}, {"size", "number", "the default shape's size (50..20000, default 800)"},
      {"points", "array", "the points instead of the default shape ({x, y, z}, 2 to 32)"}, {"snap", "boolean", "the place onto the ground (default true)"}, {"mod", "string", ""}},
     true},
    {"add_path_point", "Adds a point to a room path at Link, the fly camera or a position (snapped to the ground).",
     {{"id", "string", "the path", true}, {"at", "string", "link (default), camera or position"}, {"position", "point", "with at = position"},
      {"after", "integer", "insert after this point number (0: first; default: at the end)"}, {"snap", "boolean", "onto the ground (default true)"}, {"mod", "string", ""}},
     true},
    {"move_path_point", "Moves one point of a room path.",
     {{"id", "string", "", true}, {"point", "integer", "the point number (1 = the first)", true}, {"position", "point", "where to"},
      {"at", "string", "link or camera instead of position"}, {"snap", "boolean", "with at: onto the ground (default true)"}, {"mod", "string", ""}},
     true},
    {"remove_path_point", "Removes one point of a room path (an area keeps 3, a line 2).", {{"id", "string", "", true}, {"point", "integer", "the point number", true}, {"mod", "string", ""}}, true},
    {"set_path_point", "Marks a point of a room path: release (a Kargaroc lets its rider go there).",
     {{"id", "string", "", true}, {"point", "integer", "the point number", true}, {"release", "boolean", "", true}, {"mod", "string", ""}}, true},
    {"set_path", "Changes a room path: closed (an area) or open (a line), its next path, or its id (the actors and paths that name it follow).",
     {{"id", "string", "", true}, {"closed", "boolean", ""}, {"new_id", "string", "a new id"}, {"next", "string|null", "the path that follows it (a Wizzrobe summoner's summon points)"}, {"mod", "string", ""}}, true},
    {"remove_path", "Removes a room path; refused while an actor uses it (the reason names them).", {{"id", "string", "", true}, {"mod", "string", ""}}, true},
    {"check_path", "A warning check of a route (never a refusal): for a warship, segments over land; for a Floormaster, segments off the floor. Sampled along the route, closed as they move it.",
     {{"id", "string", "", true}, {"for", "string", "warship or floormaster (default: the actor that uses the path)"}, {"mod", "string", ""}}},
    {"path_inside", "Whether Link, the fly camera or a position is inside an area path, by the game's own area test (the one a wall cannon uses).",
     {{"id", "string", "", true}, {"at", "string", "link (default), camera or position"}, {"position", "point", "with at = position"},
      {"stage", "string", "with at = position (default: Link's)"}, {"room", "integer", "with at = position (default: Link's)"}, {"snap", "boolean", "default true"}, {"mod", "string", ""}}},
    {"check_route", "Checks the ground under each segment of an actor's route (the game's collision): no ground, a drop or a step too high (a wall) marks it.",
     {{"id", "string", "", true}, {"mod", "string", ""}}},
    {"route_status", "A walking resident's route in the game: whether its copy follows it, and walking, skipped a blocked point, stopped (blocked or off its ground) or finished.",
     {{"id", "string", "", true}, {"mod", "string", ""}}},
    {"remove_actor", "Removes a placed actor (an undo step).", {{"id", "string", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"duplicate_actor", "Copies a placed actor next to it under a new id, with flags of its own.",
     {{"id", "string", "", true}, {"new_id", "string", "default: from the id"}, {"offset", "point", "default {x: 100, y: 0, z: 0}"}, {"mod", "string", ""}}, true},
    {"place_actor", "Moves a placed actor to Link, the fly camera, the ground below it or a position, snapped to the ground.",
     {{"id", "string", "", true}, {"at", "string", "link, camera, ground or position", true}, {"position", "point", "with at = position"},
      {"snap", "boolean", "onto the ground (default true)"}, {"mod", "string", ""}},
     true},
    {"place_world_object", "Places a static, floating or drifting mod object with collision in one undoable change.",
     {{"id", "string", "new actor id", true}, {"model", "string", "render model id", true}, {"collision", "object", "{mesh: model} or a simple shape", true},
      {"behaviour", "string", "static (default), floating or drifting"}, {"buoyancy", "object", "draft, damping seconds and max_tilt degrees"},
      {"drift", "object", "wind_speed, current {x,z}, max_speed in units per second"}, {"anchor", "object", "world point and tether radius; drifting only"}, {"grapple_points", "array|null", "up to eight local grapple points {id,position,yaw}; null clears"},
      {"distant", "object|null", "{model}: original low-detail model for adjacent sea squares"}, {"shoreline", "object|null", "{model, material?}: original coast foam model, or with material \"water\" a still-water surface"},
      {"chart_marker", "object|null", "{label,when_flag?}: mod island marker"}, {"arrival", "object|null", "{name,radius,flag}: mod-owned arrival notice"}, {"calm_water", "object|null", "{radius, falloff?, offset?: {x, z}}: still sea around the island (waves fade out over falloff, default 12800)"}, {"stage", "string", "stage name", true}, {"room", "integer", "room number", true},
      {"position", "point", "world position", true}, {"rotation", "point", "degrees"}, {"scale", "point", "positive scale"}, {"mod", "string", ""}}, true},
    {"set_world_object", "Changes world-object collision, behaviour and motion parameters atomically.",
     {{"id", "string", "placed actor id", true}, {"collision", "object", "mesh reference or simple shape; unchanged when omitted"}, {"behaviour", "string", "static, floating or drifting; unchanged when omitted"},
      {"buoyancy", "object|null", "draft, damping seconds and max_tilt degrees"}, {"drift", "object|null", "wind_speed, current {x,z}, max_speed in units per second"}, {"anchor", "object|null", "world point and tether radius; null removes it"}, {"grapple_points", "array|null", "local grapple points; omitted preserves, null clears"},
      {"distant", "object|null", "low-detail model; null removes it"}, {"shoreline", "object|null", "coast foam or water surface model; null removes it"},
      {"chart_marker", "object|null", "island marker; null removes it"}, {"arrival", "object|null", "arrival notice; null removes it"}, {"calm_water", "object|null", "{radius, falloff?, offset?}: still sea around it; null removes it"}, {"mod", "string", ""}}, true},
    {"preview_collision", "Returns world-space collision vertices and edges for a wireframe preview, with placement findings.",
     {{"id", "string", "placed world object", true}, {"position", "point", "a trial position (default: its own)"}, {"yaw", "number", "a trial turn in degrees"}, {"mod", "string", ""}}},
    {"placement_conflicts", "Returns placement conflicts and collision budget findings for a world object; a conflict caused by the model's own faces lists them (triangles: collision mesh indices, faces: their world corners).",
     {{"id", "string", "placed world object", true}, {"position", "point", "a trial position (default: its own)"}, {"yaw", "number", "a trial turn in degrees"}, {"mod", "string", ""}}},
    {"prepare_collision", "Prepares a static model's collision for live world-object placement.",
     {{"model", "string", "declared static model id", true}, {"mod", "string", ""}}},
    {"check_water", "What a pond, river or waterfall would be (the water tool), and every problem with it (errors and warnings), without changing anything: its place, triangles, memory, a river's steps and levels.",
     {{"kind", "string", "pond, river or waterfall", true}, {"points", "array", "pond: the outline; river: the centre line, in the flow's order; waterfall: the top edge's 2 points (or \"river\" and \"step\"). Each {x, z} (or {x, y, z}) in world units"},
      {"level", "number", "pond: the water's height (world); default: depth above the lowest ground along the shore (swimmable)"}, {"depth", "number", "pond: floor below the level; river: water above the bed (20 to 480; default 200)"},
      {"rim", "number", "pond: banks above the water (0 to 300; default 0)"}, {"foam", "boolean", "pond: a foam ring at the shore"}, {"lava", "boolean", "pond: a lava pool instead of water (Link burns in it)"},
      {"floor", "string", "the floor's (river bed's, rock's) colour \"#rrggbb\""},
      {"width", "number", "river: 100 to 2000 (default 400)"}, {"shallow", "any", "river: true / false per section (point i to i+1), or one for all: wading water"},
      {"top", "number", "waterfall: the top edge's height (default: the ground there)"}, {"bottom", "number", "waterfall: the ground below (default: the ground in front of the edge)"},
      {"side", "integer", "waterfall: 1 or -1, the side it falls to (default: the lower one)"}, {"river", "string", "waterfall: at this river's step (instead of points)"}, {"step", "integer", "waterfall: the river's step (1-based)"},
      {"id", "string", "a body of water being changed: its own models and place don't count against it"}, {"mod", "string", ""}}},
    {"add_pond", "Makes a pond (the water tool): its outline at the water's level, with a floor, banks and optional foam; the water surface and swimmable collision as two generated models; one undo step.",
     {{"id", "string", "the new actor's id (default pond, pond-2...)"}, {"points", "array", "the outline: 3 to 48 world points {x, z}", true}, {"level", "number", "the water's height (default: depth above the lowest ground along the shore, swimmable)"},
      {"depth", "number", "floor below the level (20 to 480, default 200)"}, {"rim", "number", "banks above the water (0 to 300)"}, {"foam", "boolean", "a foam ring at the shore"},
      {"lava", "boolean", "a lava pool instead of water: the game's lava (Link burns in it), rock floor and banks"}, {"floor", "string", "the floor's colour \"#rrggbb\""}, {"mod", "string", ""}}, true},
    {"add_river", "Makes a river (the water tool): a centre line (the flow goes from the first point to the last) with a width; it follows the ground and steps down where the ground drops; shallow sections are for wading; one undo step.",
     {{"id", "string", "the new actor's id (default river...)"}, {"points", "array", "the centre line: 2 to 32 world points {x, z}", true}, {"width", "number", "100 to 2000 (default 400)"},
      {"depth", "number", "water above the bed in deep sections (default 200)"}, {"shallow", "any", "true / false per section, or one for all"}, {"floor", "string", "the bed's colour \"#rrggbb\""}, {"mod", "string", ""}}, true},
    {"add_waterfall", "Makes a waterfall (the water tool): a falling sheet from a top edge (two points, or a river's step) down to the ground, with its splash ground below; one undo step.",
     {{"id", "string", "the new actor's id (default waterfall...)"}, {"points", "array", "the top edge: 2 world points {x, z}"}, {"river", "string", "at this river's step instead"},
      {"step", "integer", "the river's step (1-based, default 1)"}, {"top", "number", "the top edge's height"}, {"bottom", "number", "the ground below"}, {"side", "integer", "1 or -1: the side it falls to"},
      {"floor", "string", "the rock's colour \"#rrggbb\""}, {"mod", "string", ""}}, true},
    {"edit_water", "Changes a pond, river or waterfall made with the water tool: give the parameters that change (as for add_pond, add_river, add_waterfall); it is built again where it stands; one undo step.",
     {{"id", "string", "the body of water's actor", true}, {"points", "array", "the new outline, centre line or top edge"}, {"level", "number", "pond"}, {"depth", "number", ""}, {"rim", "number", "pond"},
      {"foam", "boolean", "pond"}, {"lava", "boolean", "pond"}, {"floor", "string", "\"#rrggbb\""}, {"width", "number", "river"}, {"shallow", "any", "river"}, {"top", "number", "waterfall"}, {"bottom", "number", "waterfall"},
      {"side", "integer", "waterfall"}, {"mod", "string", ""}}, true},
    {"get_water", "A body of water's parameters as the water tool keeps them (world points, level, depth...), and a river's steps and levels.",
     {{"id", "string", "the body of water's actor", true}, {"mod", "string", ""}}},
    {"pick", "The first ground a ray meets (the game's collision), for placing by clicking into the picture.",
     {{"origin", "point", "where the ray starts", true}, {"direction", "point", "its direction", true}, {"range", "number", "default 20000"}}},
    {"ground", "The ground height below a point (the game's collision).", {{"position", "point", "", true}}},
    {"set_then", "Sets what happens after an actor's dialogue: give / take an item, give a chart (once; it shows in the MAP screen's chart list as a letter's chart does), a quest step, finish a quest (quest_done), a flag, a scene. The same actions work in talks' then and a scene's end step.",
     {{"id", "string", "", true}, {"actions", "array", "[{action: give|take, id: item:<id>, count}, {action: give, id: chart:<id>}, {action: quest_step, id, step}, {action: quest_done, id}, {action: flag, id, value}, {action: scene, id}]", true}, {"mod", "string", ""}},
     true},
    {"set_drops", "Sets what an enemy or prop drops: up to eight of the mod's items.", {{"id", "string", "", true}, {"drops", "array", "[{item: item:<id>, quantity}]", true}, {"mod", "string", ""}}, true},
    {"preview_dialogue", "Shows an actor's dialogue (or given lines) in the game's own message box; close hides it.",
     {{"id", "string", "the actor"}, {"lines", "any", "lines instead of the actor's"}, {"close", "boolean", "hide the box"}, {"mod", "string", ""}}},
    {"check_model", "Checks a .glb file for the game: size, triangles, texture, bones, clips and material; import_fixes lists what the import changes to make it fit (several objects merged, strips and loose edges, vertex colours, blended materials, texture sizes). With kit, it is checked as import_model with kit checks it and kit_report says which of its materials are the room's (game), have their own texture (own) or are neither (unknown: import_model refuses those).",
     {{"file", "string", "the .glb file", true},
      {"kit", "object", "{stage, room}: check it as a model with that room's materials"},
      {"archive", "string", "check it as clips for this game character's model (kind game_clips: no meshes; the joints against the game's model)"},
      {"game_model", "string", "with archive: the archive's model, when it has several"},
      {"materials", "object", "a kit model's material names -> the kit room's materials"},
      {"material", "string", "the kit room's material for a texture-free material that names none"}}},
    {"import_model", "Copies a .glb file into the open mod's models folder (fixed where it breaks a rule the editor can repair; fixes says what changed), adds it to the package and prepares it for the game. A model made away from its origin (on an island export) is placed at the room's origin by add_actor. With kit, its texture-free materials are game materials of that room (docs/world-objects.md#game-materials), built from your game files. With kind game_clips (and archive), the file is clips for a game character (a demo's model actor with archive <archive>M plays them), copied as it is.",
     {{"file", "string", "the .glb file", true}, {"id", "string", "the model's id (default: the file name)"}, {"confirm", "boolean", "replace a different file of the same name"},
      {"kit", "object", "{stage, room}: the room of the game whose materials the model's texture-free materials name (a kit model)"},
      {"materials", "object", "a kit model's material names -> the kit room's materials (default: a material's own name); a skinned model's look per material {name: {glow 0..4, color [r, g, b] 0..4}} (a lamp's glass that glows)"},
      {"material", "string", "a kit model's kit material for its other texture-free materials"},
      {"kind", "string", "game_clips: clips (animations only) for a game character's model, which a demo's model actor with archive <archive>M plays; checked like check_model with archive"},
      {"archive", "string", "kind game_clips: the game character's archive (\"Ah\")"},
      {"game_model", "string", "kind game_clips: the archive's model when it has several (\"ah\")"}, {"mod", "string", ""}},
     true},
    {"set_model_materials", "Sets a skinned model's look per material: {name: {glow 0..4 (it shines in the dark), color [r, g, b] 0..4, 1 as painted}}, null removes one; the lamp's glass of a searchlight, a beam that glows.",
     {{"model", "string", "the model's id", true}, {"materials", "object", "{name: {glow, color} or null}", true}, {"mod", "string", ""}}, true},
    {"set_model_kit", "Changes a kit model's kit room and material names, and builds it again from your game files; the actors drawing it take it while the game runs.",
     {{"model", "string", "the model's id", true}, {"kit", "object", "{stage, room}"}, {"materials", "object", "material names -> kit materials (null: none)"},
      {"material", "string", "the kit material for its other texture-free materials (\"\": none)"}, {"mod", "string", ""}},
     true},
    {"reload_model", "Takes a model's changed file in the package (after you exported it again from Blender): the import's fixes are applied to it; a kit model is built again from your game files and the actors drawing it take it while the game runs, another model at the next start.",
     {{"model", "string", "the model's id", true}, {"mod", "string", ""}}},
    {"replace_model", "Replaces an imported model's file with a new .glb under the same id (fixed as import_model fixes it; a kit model keeps its room and names): every placement using it keeps its place and shows the new version, its collision included, as soon as it is prepared. The file before is kept as models/.previous/<file>. Not an undo step (replace it again to go back). Without file: the file it was last imported or replaced from.",
     {{"model", "string", "the model's id", true}, {"file", "string", "the new .glb file"}, {"mod", "string", ""}}},
    {"remove_model", "Removes an imported model from the mod (an undo step). Refused while placements use it (the error lists them) unless actors is true, which removes those placements in the same step; refused while an item holds it. Its file goes to models/.removed and an undo brings it back.",
     {{"model", "string", "the model's id", true}, {"actors", "boolean", "also remove the placements that use it"}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"watch_model", "Watches an imported model's file (for this editor session; off by default): when the file changes on disk and has stayed the same for a second, replace_model runs by itself. Without file: the file it was last imported or replaced from.",
     {{"model", "string", "the model's id", true}, {"on", "boolean", "true watches, false stops", true}, {"file", "string", "the .glb file to watch"}, {"mod", "string", ""}}},
    {"list_model_files", "The open mod's models: the file each was imported or replaced from in this session, whether it is watched, the placements that use it and the items that hold it.", {{"mod", "string", ""}}},
    {"model_clips", "A model's animation clips (for a route's walk and idle clips).", {{"model", "string", "the model's id", true}, {"mod", "string", ""}}},
    {"check_package", "Every problem of the open mod's package, each with the actor, model, scene or quest it is about.", {{"mod", "string", ""}}},
    {"export_package", "Checks the open mod and writes its package (manifest and its own files) into a new or empty folder.",
     {{"path", "string", "the folder (over MCP: default a new folder <mod>-<date> in the editor's export folder; a relative path is inside it)"}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, false, true},
    {"focus", "Points the fly camera at a placed actor (a world object: its whole extent), or at a place.",
     {{"id", "string", "the actor (or give position instead)"}, {"position", "point", "a place to look at instead of an actor"}, {"distance", "number", "how far back the camera goes (default: the object's size, at least 700)"},
      {"yaw", "number", "the direction it looks, degrees (0: towards +z; default: its own)"},
      {"eye", "point", "look from this place instead (any height: from below an island, say); distance and yaw are then not used"}, {"mod", "string", ""}}},
    {"play", "Play: the editor hides and Link plays (test mode on: saves go to the test save) from the camera's place or his own.",
     {{"from", "string", "camera (default) or link"}, {"restore", "boolean", "Stop returns to the world as it was before Play (default true)"}}},
    {"stop", "Stop: back to the editor's camera view (restoring the world from before Play when asked).", {}},
    // ---- quests, flags, search, copy and paste (commands_quest.cpp)
    {"get_quest", "One quest as the manifest declares it.", {{"quest", "string", "the quest's id", true}, {"mod", "string", ""}}},
    {"quest_graph", "A quest as a graph: Start, its steps and End as nodes; what moves the quest on (a letter, an actor, an item, a scene, a resident's talk) as edges; each node's problems, the editor's node places and the step the loaded game is at.",
     {{"quest", "string", "the quest's id", true}, {"mod", "string", ""}}},
    {"add_quest", "Adds a quest to the open mod (with its first step).",
     {{"id", "string", "the quest's id (default: from the title)"}, {"title", "string", "the title the notebook shows", true}, {"text", "string", "the first step's text"}, {"mod", "string", ""}},
     true},
    {"remove_quest", "Removes a quest and every actor condition and action that names it (an undo step).", {{"quest", "string", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"set_quest", "Sets one property of a quest: title, journal, start, reward, letter (null removes it).",
     {{"quest", "string", "", true}, {"property", "string", "title, journal, start, reward or letter", true}, {"value", "any", "", true}, {"mod", "string", ""}}, true},
    {"add_quest_step", "Adds a step to a quest: after a step (later steps move up by one) or at the end.",
     {{"quest", "string", "", true}, {"after", "integer", "the step it follows (default: the last)"}, {"text", "string", "what to do next"}, {"where", "string", "the place's name"},
      {"place", "object", "{x, z} on the sea chart"}, {"mod", "string", ""}},
     true},
    {"edit_quest_step", "Sets several properties of a quest step at once: text, where, place, npc, available, sail_line, find (null removes one). place: {x, z} at sea, or inside {stage, room, sea: {x, z}, point} (or x, y, z instead of point); available may use flag / not_flag (a flag id or a list) and needs a text.",
     {{"quest", "string", "", true}, {"step", "integer", "the step's n", true}, {"fields", "object", "{property: value}", true}, {"mod", "string", ""}}, true},
    {"remove_quest_step", "Removes a quest step and the actor conditions and actions that name it.",
     {{"quest", "string", "", true}, {"step", "integer", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"duplicate_quest_step", "Copies a quest step as a new last step.", {{"quest", "string", "", true}, {"step", "integer", "", true}, {"mod", "string", ""}}, true},
    {"move_quest_step", "Moves a step to another place in the order: the steps get new numbers and every actor and item that names them follows.",
     {{"quest", "string", "", true}, {"step", "integer", "", true}, {"to", "integer", "its new place, 1 = first", true}, {"mod", "string", ""}}, true},
    {"set_step_place", "Sets a step's place on the sea chart (and its name) from Link's place, the camera's or a warp destination.",
     {{"quest", "string", "", true}, {"step", "integer", "", true}, {"from", "string", "link, camera, location or none (removes it)", true},
      {"location", "string", "a list_locations id with from = location"}, {"mod", "string", ""}},
     true},
    {"connect_quest_steps", "Makes an actor move the quest on: while the quest is at step \"from\" (0: any time) talking to it, reading or opening it sets step \"to\". Also changes the edge's conditions (item, time).",
     {{"quest", "string", "", true}, {"from", "integer", "the step (0: any time)", true}, {"to", "integer", "the step it sets", true}, {"via", "string", "the actor's id", true},
      {"item", "string", "a mod item Link must carry (item:<id>; \"-\" removes)"}, {"time", "string", "day or night (\"-\" removes)"}, {"mod", "string", ""}},
     true},
    {"disconnect_quest_steps", "Removes an actor's action that sets a step.",
     {{"quest", "string", "", true}, {"from", "integer", "", true}, {"to", "integer", "", true}, {"via", "string", "the actor's id", true}, {"mod", "string", ""}}, true},
    {"set_quest_layout", "Places of a quest's graph nodes in the editor (its own file in the package, never the manifest; the game ignores it).",
     {{"quest", "string", "", true}, {"positions", "object", "{node id: {x, y}}, node ids start, end, step:N", true}, {"mod", "string", ""}}, true},
    {"start_at_step", "Test mode (turned on first): starts the quest at a step. Sets this mod's quest step and the mod flags and items the earlier steps hand out, warps there and plays from Link. Never sets the game's own event or save bits.",
     {{"quest", "string", "", true}, {"step", "integer", "", true}, {"warp", "string", "next (in front of the actor that moves it on, the default), place or none"},
      {"play", "boolean", "play from Link afterwards (default true)"}, {"mod", "string", ""}}},
    {"searchlight_state", "The open mod's data searchlights now (read-only): each one's spot, mode (dark: out of its hours, stopped, or an event or a demo runs; sweeping; found: Link in its spot or its catch), light 0..1 (it fades in and out) and whether the camera is inside its beam.",
     {{"id", "string", "only this actor"}, {"mod", "string", ""}}},
    {"list_villagers", "The game's own villagers the NPC catalogue knows that are loaded now, each with its catalogue id (for a quest step's npc talk), name and place. Read-only.", {}},
    {"pick_villager", "The game villager a ray meets first (for clicking into the picture): its catalogue id, name and place.",
     {{"origin", "point", "where the ray starts", true}, {"direction", "point", "its direction", true}, {"range", "number", "default 20000"}}},
    {"add_villager_talk", "Gives one of the game's villagers a quest talk in the open mod (one undo step): a new quest (title) with this talk as its first step, a new last step of a quest, or a step's talk (step). The villager's own dialogue, quests and save flags are not changed.",
     {{"who", "string", "the villager's catalogue id (list_villagers)", true}, {"lines", "any", "what the villager says: a string or up to three strings", true},
      {"quest", "string", "an existing quest of the open mod (without it: a new quest)"}, {"step", "integer", "with quest: that step gets the talk (without it: a new last step)"},
      {"title", "string", "a new quest's title"}, {"id", "string", "a new quest's id (default: from the title)"}, {"text", "string", "a new step's text (default: Talk to <name>.)"},
      {"mod", "string", ""}},
     true},
    {"quest_state", "The step each of the open mod's quests is at in the loaded game, as the status bar says it (\"Lighthouse quest: step 3 of 6\").", {{"mod", "string", ""}}},
    {"list_flags", "The open mod's flags (actors, switches, flag actions, props, enemies), who uses each, and their values in the loaded game.", {{"mod", "string", ""}}},
    {"set_flag", "Test mode: sets one of the open mod's flags in the loaded game (never a game flag).",
     {{"id", "string", "the flag's id", true}, {"value", "boolean", "", true}, {"mod", "string", ""}}},
    {"advance_days", "Test mode: moves the game's calendar on by some days (as the clock passing midnight does), to test letters that wait (after_days).",
     {{"days", "integer", "1..255", true}}},
    {"search", "Everything of the open mod whose id or text contains the text: actors, quests and steps, scenes, items, flags.", {{"text", "string", "", true}, {"mod", "string", ""}}},
    {"copy", "Copies actors, quest steps, scenes or scene steps for paste.",
     {{"ids", "array", "actor ids"}, {"quest", "string", "with steps: the quest"}, {"steps", "array", "step numbers of that quest (or of the scene)"},
      {"scenes", "array", "scene ids"}, {"scene", "string", "with steps: the scene (steps by number or id)"}, {"mod", "string", ""}},
     },
    {"paste", "Pastes what copy took: actors (new ids and flags of their own) offset, at Link, at the camera or at a position (into the room there); quest steps as new last steps of a quest; scenes under new ids; scene steps before a scene's end (or before a step).",
     {{"at", "string", "actors: offset (default), link, camera or position (in the room Link is in)"}, {"offset", "point", "with at = offset (default {x: 100, y: 0, z: 0})"},
      {"position", "point", "with at = position: where the first one goes (the others keep their places around it)"},
      {"quest", "string", "steps: the quest (default: the one they came from)"}, {"scene", "string", "scene steps: the scene (default: the one they came from)"},
      {"before", "any", "scene steps: the step they go before (number or id; default: the scene's last step)"}, {"mod", "string", ""}},
     true},
    {"move_actors", "Moves several actors by an offset (one undo step).", {{"ids", "array", "", true}, {"offset", "point", "", true}, {"mod", "string", ""}}, true},
    {"remove_actors", "Removes several actors (one undo step).", {{"ids", "array", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    // ---- scenes: steps, camera keys, timeline, preview (commands_scene.cpp)
    {"add_scene", "Adds a scene to the open mod (with its end step).", {{"id", "string", "the scene's id (default: scene, scene-2...)"}, {"scene", "string", "the same as id"}, {"mod", "string", ""}}, true},
    {"remove_scene", "Removes a scene (refused while an actor or another scene starts it).", {{"id", "string", "the scene (or give it as scene)"}, {"scene", "string", "the same as id"}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"duplicate_scene", "Copies a scene under a new id (without its trigger).", {{"id", "string", "the scene (or give it as scene)"}, {"scene", "string", "the same as id"}, {"new_id", "string", "default: from the id"}, {"mod", "string", ""}}, true},
    {"set_scene_trigger", "Sets what starts a scene: none, talk (an actor), quest_step, room or area (where Link or the camera is, or a given place), salvage (a chart) or code (the mod's code plays it with wwhd_scene_play).",
     {{"scene", "string", "", true}, {"type", "string", "none, talk, quest_step, room, area, salvage or code (the mod's code plays it: wwhd_scene_play)", true}, {"actor", "string", "talk: the actor"},
      {"quest", "string", "quest_step: the quest"}, {"step", "integer", "quest_step: the step"}, {"chart", "string", "salvage: the chart"},
      {"at", "string", "room / area: link (default) or camera"}, {"stage", "string", "room / area"}, {"room", "integer", "room / area"},
      {"position", "point", "area: its centre"}, {"radius", "number", "area: its radius (default 500)"}, {"again", "boolean", "area: plays again once Link has left the area"}, {"mod", "string", ""}},
     true},
    {"list_game_music", "The game's own music tracks a scene's music step can play by name (its \"bgm\"), as the game's events start them: name and id.",
     {{"has", "string", "only names containing this, e.g. BATTLE"}}},
    {"add_scene_step", "Adds a step to a scene, with defaults that fit (a camera takes the fly camera's view; a choice comes with its two branches).",
     {{"scene", "string", "", true}, {"type", "string", "camera, say, move, face, wait, sound, fade, end, camera_path, camera_follow, animation, walk, choice, music (fields: bgm, a game track by name from list_game_music, or the mod's cue), particle, demo or switch (a stage switch on or off: the game's actors watching it react, a gate orders its own shot when the scene ends); or branch (on to its \"on\" or \"off\" step by a stage switch or a mod flag, no box; it comes with its two steps)", true},
      {"at", "integer", "the place it takes (1 = first; default: before the scene's last step)"}, {"fields", "object", "fields to set over the defaults (null removes one)"}, {"mod", "string", ""}},
     true},
    {"edit_scene_step", "Sets several fields of a scene step at once (null removes one). A demo's fades: fade_in {frames, hold, color [r, g, b] 0..1} and fade_out {frame, frames, color}. A camera, camera_path or camera_follow's fovy: its field of view, 5 to 120 degrees. A camera's target_ease (with target_actor): the fraction of the way to the moving actor its target moves each game step. A camera's target_joint (a camera_follow's joint): a bone of its skinned mod actor to aim at or follow.",
     {{"scene", "string", "", true}, {"step", "any", "the step's number (1 = first) or id", true}, {"fields", "object", "{field: value}", true}, {"mod", "string", ""}}, true},
    {"remove_scene_step", "Removes a scene step (refused while another step leads to it).", {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"mod", "string", ""}}, true},
    {"move_scene_step", "Moves a scene step to another place in the list.", {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"to", "integer", "its new place, 1 = first", true}, {"mod", "string", ""}}, true},
    {"duplicate_scene_step", "Copies a scene step right after it.", {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"mod", "string", ""}}, true},
    {"add_camera_key", "Takes a camera key from the fly camera's view (or an eye and target): without step a new camera step; on a camera step it becomes a camera path; on a camera path a new key.",
     {{"scene", "string", "", true}, {"step", "any", "a camera or camera_path step (number or id)"}, {"at", "integer", "the key's place in the path (1 = first; default: the end)"},
      {"frames", "integer", "frames from the key before it (60 a second; default 60)"}, {"eye", "point", "instead of the fly camera's view"}, {"target", "point", "with eye"}, {"mod", "string", ""}},
     true},
    {"set_camera_key", "Sets a camera key to the fly camera's view (or an eye and target) and its time to the next key.",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"key", "integer", "1 = first", true}, {"from", "string", "camera (default) or none (keep the view)"},
      {"eye", "point", ""}, {"target", "point", ""}, {"frames", "integer", "frames to the next key"}, {"mod", "string", ""}},
     true},
    {"remove_camera_key", "Removes a key of a camera path (a path of two keys becomes a camera step).",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"key", "integer", "1 = first", true}, {"mod", "string", ""}}, true},
    {"retime_scene_step", "Changes a step's duration on the timeline (frames, 60 a second): a timed step, one key of a camera path, or the whole path (scaled).",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"frames", "integer", "the new duration", true}, {"key", "integer", "a camera path's key: the time from it to the next"}, {"mod", "string", ""}},
     true},
    {"scene_timeline", "A scene on a time axis: each step's start and duration on the default path (each choice's default answer), branches, camera keys.",
     {{"scene", "string", "", true}, {"mod", "string", ""}}},
    {"demo_lanes", "A demo step's timeline: its lanes (camera and each actor's position, rotation, scale) with their key frames, its events (clips, modes, messages, sounds, particles, attach, detach, time, weather), its actors, and why the game would refuse it. \"warnings\": for each message with a \"speaker\" (a demo actor), the speaker out of the camera's view, turned away from it, or Link not facing them.",
     {{"scene", "string", "", true}, {"step", "any", "the demo step (number or id)", true}, {"mod", "string", ""}}},
    {"demo_pose", "The demo at a frame (30 a second) without playing it: the camera and every actor's position, rotation and scale in the world (an origin \"link\" demo is placed at Link, and Link's keys with position_relative from where he stands), and whom Link looks at (look_at); the fly camera shows the demo camera unless move is false.",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"frame", "number", "frames from the demo's start", true}, {"move", "boolean", "move the fly camera (default true)"}, {"mod", "string", ""}}},
    {"set_demo_key", "Sets a key of a demo lane (added when the lane has none at that frame): lanes camera.eye, camera.target, camera.fovy, camera.roll, <actor>.position, <actor>.rotation, <actor>.scale.",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"lane", "string", "", true}, {"frame", "integer", "0..the demo's frames", true},
      {"value", "any", "{x, y, z} in the demo's own coordinates, or a number (fovy, roll)"}, {"from", "string", "camera (the fly camera's eye for camera.eye, its target for camera.target) or link (Link's position): instead of value (given both, value is used when that isn't available)"},
      {"curve", "string", "linear, smooth, bspline or step"}, {"mod", "string", ""}},
     true},
    {"set_demo_keys", "Sets many keys of a demo's lanes in one change (one undo step): {lanes: {lane: [{frame, value}, ...] or {keys: [...], curve}}}; lanes as set_demo_key's (camera.eye, camera.target, camera.fovy, camera.roll, <actor>.position, .rotation, .scale). replace: each named lane's old keys go first. All or nothing; up to 5000 keys.",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"lanes", "object", "{lane: [{frame, value}, ...]} or {lane: {keys, curve}}"}, {"events", "array", "events too, as set_demo_events's [{list, actor?, event}]"},
      {"replace", "boolean", "clear each named lane first (default false: keys are added or replaced at their frames)"}, {"mod", "string", ""}},
     true},
    {"set_demo_events", "Adds many events to a demo in one change (one undo step): [{list, actor?, event}, ...], each as add_demo_event's (clips, modes, data with their actor; messages, sounds, particles, attach, detach, time, weather, doors). replace: each list (and actor) named loses its old events first. All or nothing; up to 2000.",
     {{"scene", "string", "", true}, {"step", "any", "number or id", true}, {"events", "array", "[{list, actor?, event}]", true}, {"replace", "boolean", "clear each named list first (default false)"}, {"mod", "string", ""}},
     true},
    {"import_demo_camera", "Imports a camera animated in Blender (or another glTF tool) into a demo step: the GLB's camera node (unparented), its animated place and turn as camera.eye and camera.target keys at its keyframes (30 frames a second; GLB metres are 100 game units), the target \"distance\" ahead along its view, and its field of view as camera.fovy. One undo step; the camera lanes' old keys go (replace false keeps them).",
     {{"scene", "string", "", true}, {"step", "any", "the demo step (number or id)", true}, {"file", "string", "the .glb (export with the camera selected, Cameras and Animation ticked)", true},
      {"camera", "string", "the camera node's name (default: the first camera)"}, {"start", "integer", "the demo frame its time 0 lands on (default 0)"},
      {"distance", "number", "how far ahead of the eye the target is (10..100000 game units, default 1000)"},
      {"origin", "point", "where the GLB's origin is in the demo's coordinates (default 0, 0, 0)"},
      {"curve", "string", "the lanes' curve: linear (default), smooth, bspline or step"}, {"replace", "boolean", "default true"}, {"mod", "string", ""}},
     true},
    {"move_demo_key", "Moves a demo key to another frame.", {{"scene", "string", "", true}, {"step", "any", "", true}, {"lane", "string", "", true}, {"frame", "integer", "", true}, {"to", "integer", "", true}, {"mod", "string", ""}}, true},
    {"remove_demo_key", "Removes a demo key (a lane goes with its last key).", {{"scene", "string", "", true}, {"step", "any", "", true}, {"lane", "string", "", true}, {"frame", "integer", "", true}, {"mod", "string", ""}}, true},
    {"set_demo_curve", "A demo lane's curve: linear, smooth (through the keys), bspline (rounder) or step.",
     {{"scene", "string", "", true}, {"step", "any", "", true}, {"lane", "string", "", true}, {"curve", "string", "", true}, {"mod", "string", ""}}, true},
    {"add_demo_event", "Adds an event to a demo list in frame order: clips, modes, data, look_at, faces (an actor's: give actor; look_at is Link's: {frame, actor} or {frame, position}, whom or where his head and eyes turn, also during his clips, null: ahead; faces are Link's: {frame, btp, btk} his cutscene face, or {frame, face: n} one of his own faces (demo_choices link_faces) or \"own\", while his clip runs on), messages ({frame, text, voice, speaker: the demo actor who says it}), sounds, particles (a particle's emitter the game's way: frames how long it emits, 1..600, a one-shot; life each particle's, 1..600; rate particles a frame; fade_out {frame, frames}: it fades out and ends there), attach, detach, time, weather, doors (a room's door10 opened or closed at a demo frame: {frame, actor, params?, action: open | close}).",
     {{"scene", "string", "", true}, {"step", "any", "", true}, {"list", "string", "", true}, {"actor", "string", "the actor (clips, modes, data)"}, {"event", "object", "the event's fields, with frame", true}, {"mod", "string", ""}},
     true},
    {"edit_demo_event", "Sets fields of a demo event (null removes one).",
     {{"scene", "string", "", true}, {"step", "any", "", true}, {"list", "string", "", true}, {"actor", "string", ""}, {"index", "integer", "0-based, as demo_lanes lists them", true}, {"fields", "object", "", true}, {"mod", "string", ""}},
     true},
    {"remove_demo_event", "Removes a demo event.", {{"scene", "string", "", true}, {"step", "any", "", true}, {"list", "string", "", true}, {"actor", "string", ""}, {"index", "integer", "", true}, {"mod", "string", ""}}, true},
    {"add_demo_actor", "Adds an actor to a demo: {id, and actor (a game actor's stage name or Link), model {archive, file}, character (one of the mod's placed actors) or resident (the room's own game character by its stage name, Ho Ho is \"Ah\": the demo takes it over as it stands, its clips play on its own model (its archive's, or a game_clips copy's: {archive: \"AhM\", file: \"arms_out.bck\"}), and it goes back to its routine after)}.",
     {{"scene", "string", "", true}, {"step", "any", "", true}, {"actor", "object", "", true}, {"mod", "string", ""}}, true},
    {"edit_demo_actor", "Sets fields of a demo actor (spawn, params, model, character, ground (a character kept on the floor under its position track), btp (a model actor's texture pattern animation from its archive, {archive, file}: Ho Ho's blink is AhM maba.btp), moves_through_hold (true: its position, rotation and scale tracks go on while a demo message waits for the press), ...; null removes one; its id stays).",
     {{"scene", "string", "", true}, {"step", "any", "", true}, {"id", "string", "the actor's id in the demo", true}, {"fields", "object", "{field: value}", true}, {"mod", "string", ""}}, true},
    {"remove_demo_actor", "Removes an actor from a demo (refused while a sound, particle or attachment names it).",
     {{"scene", "string", "", true}, {"step", "any", "", true}, {"id", "string", "", true}, {"mod", "string", ""}}, true},
    {"scrub_scene", "The scene's camera at a time (frames on the default path); the fly camera shows it unless move is false.",
     {{"scene", "string", "", true}, {"time", "number", "frames from the start", true}, {"move", "boolean", "move the fly camera there (default true)"}, {"mod", "string", ""}}},
    {"set_scene_choice", "Changes a choice step: an option's label and the step it leads to, or the default answer.",
     {{"scene", "string", "", true}, {"step", "any", "the choice step (number or id)", true}, {"option", "integer", "1 or 2"}, {"label", "string", "the option's text (up to 32 characters)"}, {"text", "string", "the same as label"},
      {"next", "any", "the step the option leads to (a later step's number or id)"}, {"default", "integer", "the answer the cursor starts on: 1 or 2"}, {"mod", "string", ""}},
     true},
    {"add_walk_point", "Adds a point to a walk step's path: where the fly camera looks (on the ground), at Link, or at a position.",
     {{"scene", "string", "", true}, {"step", "any", "a walk step (number or id)", true}, {"at", "integer", "the point's place (1 = first; default: the end)"},
      {"from", "string", "camera (default: the ground where it looks), link or position"}, {"position", "point", "with from = position"}, {"mod", "string", ""}},
     true},
    {"set_walk_point", "Moves a point of a walk step's path.", {{"scene", "string", "", true}, {"step", "any", "", true}, {"point", "integer", "1 = first", true}, {"position", "point", "", true}, {"mod", "string", ""}}, true},
    {"remove_walk_point", "Removes a point of a walk step's path (two stay at least).", {{"scene", "string", "", true}, {"step", "any", "", true}, {"point", "integer", "1 = first", true}, {"mod", "string", ""}}, true},
    {"native_scene", "The scene's native version (the game's own event: two uo2 residents turn, the camera holds and moves): made from its steps, set, or removed; says whether it would play.",
     {{"scene", "string", "", true}, {"from_steps", "boolean", "make it from the scene's face, camera and wait steps"}, {"value", "any", "the native block to set (null removes it)"}, {"mod", "string", ""}},
     true},
    {"answer_scene", "Test mode: answers a previewed scene where it waits for the player, as a player does: without option, A (a line or a demo message goes on); with option n, the choice's cursor right n - 1 times (the options stand side by side), then A. scene_state says the step's kind and a choice's options.",
     {{"option", "integer", "a choice's option (1 = first)"}}},
    {"preview_scene", "Test mode: plays a scene (or steps from..to of it) in the game from the editor's view; the editor's view comes back when it ends. Not while playing. A scene whose trigger names a stage (and room) is refused while Link is elsewhere, with the warp to use.",
     {{"scene", "string", "", true}, {"from", "any", "the first step (number or id)"}, {"to", "any", "the last step (default: from, or the scene's end)"},
      {"restore", "boolean", "afterwards the world goes back to how it was (default true)"}, {"mod", "string", ""}}},
    {"skip_scene", "Skips the scene that plays (as Plus / Start does): its end actions don't run.", {}},
    {"stop_scene", "Stops the scene preview at once and goes back to the editor's view.", {}},
    {"scene_state", "Whether a scene preview plays, which scene and step.", {}},
    {"demo_choices", "Names for a demo step's pickers: sound effects or particles (id and a readable name), actors (stage actor name, a readable name, its archive, a suggested id), Link's demo modes, Link's own faces (link_faces: their daPyFace numbers for a demo's faces), the game's object archives, an archive's files or its models' joints.",
     {{"what", "string", "sounds, particles, actors, link_modes, link_faces, archives, files or joints", true}, {"query", "string", "only those whose name contains these words"}, {"archive", "string", "with files and joints: the object archive"}}},
    {"play_sound", "Plays a sound effect with the game's own sound playback (a demo sound's preview).", {{"id", "number", "the sound effect id", true}}},
    // ---- letters on their own, treasure charts, items (commands_story.cpp)
    {"list_letters", "The open mod's letters on their own (not a quest's letter): id, sender, text, encloses, when, after_days. The Rito postbox hands each out while the mod is on; once read, Link has what it encloses.",
     {{"mod", "string", ""}}},
    {"add_letter", "Adds a letter on its own: no quest, no notebook entry. The Rito postbox hands it out while the mod is on (once Link has the Delivery Bag), or only once its when holds and after_days days have passed; once it is read, Link gets what it encloses, once. Up to 8 per mod; for a letter that starts a quest use set_quest letter.",
     {{"id", "string", "1..32 of a-z 0-9 - _ . (default: letter, letter-2...); not a quest letter's id"}, {"sender", "string", "one line, up to 48 bytes: the signature", true},
      {"text", "string", "up to 1200 bytes; \\n breaks a line (keep to about ten lines of 40 characters)", true},
      {"encloses", "array", "[\"chart:<id>\", \"item:<id>\"]: the mod's charts and items it gives"},
      {"when", "object", "send it only once all hold: {quest, step} (the quest reached the step or went past it), {quest, done: true}, quests: [{quest, step} or {quest, done: true}], flag, not_flag (the mod's flags). E.g. {quest: lighthouse, done: true}"},
      {"after_days", "integer", "1..255: game days (the game's clock passing midnight) after when first holds, or after the mod is on without when"},
      {"mod", "string", ""}},
     true},
    {"set_letter", "Sets fields of a letter on its own: sender, text, encloses, when, after_days (null removes encloses, when or after_days).",
     {{"id", "string", "the letter's id", true}, {"fields", "object", "{field: value}", true}, {"mod", "string", ""}}, true},
    {"remove_letter", "Removes a letter on its own (saves that got it keep it).", {{"id", "string", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"list_charts", "The open mod's treasure charts: name, description, place (the X), what the chest holds, the sea square, and what gives, finds or salvages each (used_by).",
     {{"mod", "string", ""}}},
    {"add_chart", "Adds a treasure chart: while Link owns it the MAP screen's chart list shows it with an X at its place; salvaging there opens its chest. Up to 8 per mod. A letter (encloses chart:<id>), a resident's talk (then give), a quest reward or the mod's code gives it; a quest step's find: chart:<id> or a scene's salvage trigger uses it.",
     {{"id", "string", "1..32 of a-z 0-9 - _ . (default: from the name)"}, {"name", "string", "up to 40 bytes: the chart list's caption", true},
      {"description", "string", "up to 200 bytes"}, {"place", "object", "{x, z}: the X on the Great Sea (world units)"},
      {"at", "string", "link or camera: the X where Link or the fly camera is at sea (instead of place)"},
      {"item", "string", "what its chest holds: item:<id> (one of the mod's items) or game:purple_rupee, game:orange_rupee, game:silver_rupee, game:heart_piece, game:heart_container (default: an orange rupee)"},
      {"mod", "string", ""}},
     true},
    {"set_chart", "Sets fields of a chart: name, description, place {x, z}, item (null removes description or item); at = link or camera moves the X there.",
     {{"id", "string", "the chart's id", true}, {"fields", "object", "{field: value}"}, {"at", "string", "link or camera"}, {"mod", "string", ""}}, true},
    {"remove_chart", "Removes a chart; refused while a letter, quest, talk or scene names it (the error lists them).",
     {{"id", "string", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
    {"list_items", "The open mod's items (kept in the Delivery Bag's extra pages) and what gives, takes, drops or needs each (used_by).", {{"mod", "string", ""}}},
    {"add_item", "Adds an item: when Link gets one, its name and description show with the get jingle; it is kept in the Delivery Bag. Up to 32 per mod. Actors give or take it (set_then), enemies and props drop it (set_drops), a letter or chart can hold it, an actor can need it (when item).",
     {{"id", "string", "1..32 of a-z 0-9 - _ . (default: from the name)"}, {"name", "string", "up to 40 bytes", true},
      {"description", "string", "up to 200 bytes, \\n allowed: its Info box", true}, {"icon", "string", "a PNG in the package (its path inside it, e.g. icons/key.png)"},
      {"icon_file", "string", "a PNG file copied into the package's icons folder instead (best 128 x 128 with transparency; up to 2048 x 2048)"},
      {"stack", "integer", "how many Link can carry, 1..254 (default 1)"},
      {"use", "object", "what using it on X, Y or R does: {action: show} (its Info box), {action: open_notebook}, {action: quest_step, quest, step}, {action: event} (the mod's code is told); without it, it can't go on a button"},
      {"held_model", "string", "a static model of the mod Link holds in his hand when using it (needs use, or hold_up)"},
      {"held_frames", "integer", "how long he holds it when using it, 1..300 frames at 30 a second (default 90; needs held_model)"},
      {"hold_up", "boolean", "true: getting the item (a give, a letter, a chest, a quest reward) plays the game's item-get pose: Link holds held_model up over his head with the get message (\"You got <name>!\" and the description); needs held_model"},
      {"mod", "string", ""}},
     true},
    {"set_item", "Sets fields of an item: name, description, icon, stack, use, held_model, held_frames, hold_up (null removes the optional ones); icon_file copies a new PNG in.",
     {{"id", "string", "the item's id", true}, {"fields", "object", "{field: value}"}, {"icon_file", "string", "a PNG file to copy in as its icon"}, {"mod", "string", ""}}, true},
    {"remove_item", "Removes an item; refused while an actor, drop, letter, chart, quest or scene names it (the error lists them).",
     {{"id", "string", "", true}, {"confirm", "boolean", "must be true", true}, {"mod", "string", ""}}, true, true},
};

// ---------------------------------------------------------------- JSON helpers
bool is_point(const Value& v) {
    if (v.type != Value::Object || v.object.size() != 3) return false;
    for (const char* k : {"x", "y", "z"})
        if (v.get(k).type != Value::Number || !std::isfinite(v.get(k).number)) return false;
    return true;
}
bool type_ok(const std::string& type, const Value& v) {
    if (type == "any") return true;
    if (type == "null") return v.type == Value::Null;  // a part of a union ("object|null")
    if (const size_t bar = type.find('|'); bar != std::string::npos)  // a union: any of its types ("integer|object")
        return type_ok(type.substr(0, bar), v) || type_ok(type.substr(bar + 1), v);
    if (type == "string") return v.type == Value::String;
    if (type == "boolean") return v.type == Value::Bool;
    if (type == "number") return v.type == Value::Number;
    if (type == "integer") return v.type == Value::Number && std::floor(v.number) == v.number && std::fabs(v.number) < 1e9;
    if (type == "point") return is_point(v);
    if (type == "object") return v.type == Value::Object;
    if (type == "object|null") return v.type == Value::Object || v.type == Value::Null;
    if (type == "array") return v.type == Value::Array;
    if (type == "array|null") return v.type == Value::Array || v.type == Value::Null;
    if (type == "number|null") return v.type == Value::Number || v.type == Value::Null;
    if (type == "string|null") return v.type == Value::String || v.type == Value::Null;
    return false;
}
bool check_params(const CommandInfo& c, const Value& p, std::string& why) {
    if (p.type != Value::Null && p.type != Value::Object) return why = "parameters must be an object", false;
    for (const auto& [key, value] : p.object) {
        auto it = std::find_if(c.params.begin(), c.params.end(), [&](const Param& q) { return q.name == key; });
        if (it == c.params.end()) return why = "unknown parameter \"" + key + "\" for " + c.name, false;
        if (!type_ok(it->type, value)) return why = "parameter \"" + key + "\" must be " + it->type, false;
    }
    for (const auto& q : c.params)
        if (q.required && !p.object.contains(q.name)) return why = "missing parameter \"" + q.name + "\"", false;
    return true;
}
std::string text(const Value& p, const char* key) { return p.get(key).string(); }
Value place_value(const Place& p) {
    Value v;
    v["valid"] = p.valid;
    if (!p.valid) return v;
    v["stage"] = p.stage;
    v["room"] = p.room;
    v["position"] = point_value(p.position);
    v["angle"] = p.angle;
    return v;
}
Value location_value(const Location& l) {
    Value v;
    v["id"] = l.id;
    v["label"] = l.label;
    v["group"] = l.group;
    v["stage"] = l.stage;
    v["room"] = l.room;
    if (l.point >= 0) v["point"] = l.point;
    if (l.point == kAtPosition) {
        v["position"] = point_value(l.position);
        v["angle"] = l.angle;
    }
    return v;
}
Value* find_by_id(Value& list, const std::string& id) {
    if (list.type != Value::Array) return nullptr;
    for (auto& v : list.array)
        if (v.get("id").type == Value::String && v.get("id").text == id) return &v;
    return nullptr;
}
const Value* find_by_id(const Value& list, const std::string& id) { return find_by_id(const_cast<Value&>(list), id); }

void number_text(std::string& out, double n) {
    if (std::floor(n) == n && std::fabs(n) < 1e15) {
        char b[32];
        snprintf(b, sizeof b, "%.0f", n);
        out += strcmp(b, "-0") == 0 ? "0" : b;
        return;
    }
    char b[40];
    for (int precision = 1; precision <= 17; precision++) {
        snprintf(b, sizeof b, "%.*g", precision, n);
        if (std::strtod(b, nullptr) == n) break;
    }
    out += b;
}
void pretty_into(std::string& out, const Value& v, int depth) {
    auto indent = [&](int d) { out += '\n'; out.append(size_t(d) * 2, ' '); };
    switch (v.type) {
    case Value::Null: out += "null"; break;
    case Value::Bool: out += v.boolean ? "true" : "false"; break;
    case Value::Number:
        if (!std::isfinite(v.number)) exception_report::raise("Nonfinite JSON number");
        number_text(out, v.number);
        break;
    case Value::String: out += mods::json::quote(v.text); break;
    case Value::Array: {
        if (v.array.empty()) { out += "[]"; break; }
        // short lists of scalars stay on one line ("lines": ["...", "..."] reads better)
        bool flat = v.array.size() <= 4;
        for (const auto& a : v.array) flat = flat && a.type != Value::Array && a.type != Value::Object;
        out += '[';
        for (size_t i = 0; i < v.array.size(); i++) {
            if (i) out += flat ? ", " : ",";
            if (!flat) indent(depth + 1);
            pretty_into(out, v.array[i], depth + 1);
        }
        if (!flat) indent(depth);
        out += ']';
        break;
    }
    case Value::Object: {
        if (v.object.empty()) { out += "{}"; break; }
        out += '{';
        bool first = true;
        for (const auto& [k, a] : v.object) {
            if (!first) out += ',';
            first = false;
            indent(depth + 1);
            out += mods::json::quote(k) + ": ";
            pretty_into(out, a, depth + 1);
        }
        indent(depth);
        out += '}';
        break;
    }
    }
}

bool read_point(const Value& v, WorldPoint& p) {
    if (!is_point(v)) return false;
    p = {float(v.get("x").number), float(v.get("y").number), float(v.get("z").number)};
    return true;
}

// Model sources must be files of the package itself (never outside it: a link could reach game files).
bool model_files(const std::string& dir, const Value& manifest, std::string& why) {
    if (dir.empty()) return true;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(dir, ec);
    for (const auto& m : manifest.get("models").array) {
        const fs::path file = fs::weakly_canonical(fs::path(dir) / m.get("source").string(), ec);
        const auto rel = file.lexically_relative(root);
        if (ec || rel.empty() || rel.begin()->string() == "..") return why = "model " + m.get("id").string() + ": its source is outside the package", false;
        if (!fs::is_regular_file(file, ec)) return why = "model " + m.get("id").string() + ": " + m.get("source").string() + " is not in the package", false;
    }
    return true;
}

// What the change left out of the game: listed in the result (MCP) and said in its note.
void note_held(const std::vector<std::string>& held, Value& result) {
    if (held.empty()) return;
    result["not_active"].type = Value::Array;
    for (const auto& h : held) result["not_active"].array.push_back(Value(h));
    std::string text;
    for (const auto& h : held) text += (text.empty() ? "" : " ") + h + ".";
    const std::string note = text + " It isn't in the game until it stands where it fits; Check lists it.";
    result["note"] = result.get("note").string().empty() ? note : result.get("note").string() + " " + note;
}
// A world object (or island building) where it can't stand: with `held`, it is listed there ("house-a can't stand here:
// in the way: ...") and the change goes ahead (the editor keeps it as a preview, the game leaves it out until it is
// moved where it fits); without, it is the refusal. A query that can't be made is always a refusal.
bool world_placements(Host* host, const std::string& mod, const Value& before, const Value& next, bool all, std::string& why,
                      std::vector<std::string>* held = nullptr) {
    if (!host) return true;
    std::vector<ManifestActor> actors;
    if (!story_notebook::parse_actors(next, actors, why)) return false;
    for (const auto& actor : actors) {
        if (!actor.world_object()) continue;
        const auto* old = find_by_id(before.get("actors"), actor.id);
        const auto* now = find_by_id(next.get("actors"), actor.id);
        bool changed = !old || !now || !(*old == *now);
        for (const auto& model : {actor.model, actor.collision_mesh}) {
            if (model.empty()) continue;
            const auto* previous = find_by_id(before.get("models"), model);
            const auto* current = find_by_id(next.get("models"), model);
            changed = changed || !previous || !current || !(*previous == *current);
        }
        if (!all && !changed) continue;
        // an island building that is still being made from the game files: the game checks its place when
        // it is ready (mod_actor::declare runs the same query), and the placement appears then
        if (actor.game_piece() && host->piece_state(mod, actor.piece) != "ready") continue;
        Value query;
        if (!host->world_object_query(mod, actor, false, query, why)) {
            // a body of water from the water tool whose models are still being prepared: check_water cleared its
            // place already, and the game checks it again when they are ready (mod_actor::declare)
            if (actor.water_body()) {
                why.clear();
                continue;
            }
            // a model whose collision is still being prepared ("Your model" with its own _col meshes, issue #280): the
            // game checks its place when the collision is ready (mod_actor::declare), as above
            if (!actor.collision_mesh.empty() && host->collision_preparing(mod, actor.collision_mesh)) {
                why.clear();
                continue;
            }
            why = "world object " + actor.id + ": " + (why.empty() ? "placement coverage or collision is unavailable" : why);
            return false;
        }
        if (query.get("clear").type != Value::Bool || !query.get("clear").boolean) {
            const auto& conflicts = query.get("conflicts").array;
            // every reason, with the game's own names (MCP errors carry the whole list; the editor shows the first)
            std::string list;
            for (const auto& c : conflicts) list += (list.empty() ? "" : "; ") + conflict_words(c);
            // a single small thing: how far to move
            if (conflicts.size() == 1 && conflicts[0].get("move").number > 0) list += " (move it about " + std::to_string(int(conflicts[0].get("move").number)) + " units away)";
            const std::string problem = actor.id + " can't stand here: " + (list.empty() ? std::string("placement could not be cleared") : "in the way: " + list);
            if (held) {
                held->push_back(problem);
                continue;
            }
            why = "world object " + problem;
            return false;
        }
    }
    return true;
}

const std::map<std::string, std::string>& stage_names() {
    static const std::map<std::string, std::string> names = {
        {"sea", "Great Sea"}, {"LinkRM", "Link's House"}, {"MajyuE", "Forsaken Fortress"}, {"M_NewD2", "Dragon Roost Cavern"},
        {"kindan", "Forbidden Woods"}, {"Siren", "Tower of the Gods"}, {"Asoko", "Tetra's Ship"}, {"M_Dai", "Earth Temple"},
        {"kaze", "Wind Temple"}, {"GanonK", "Ganon's Tower"}, {"Hyroom", "Hyrule Castle"}, {"Obombh", "Bomb-Master Cannon's house"},
    };
    return names;
}

}  // namespace

std::vector<Problem> placement_problems(Host* host, const std::string& mod, const Value& manifest) {
    std::vector<Problem> out;
    std::vector<std::string> held;
    std::string why;
    std::vector<ManifestActor> actors;
    if (!story_notebook::parse_actors(manifest, actors, why)) return out;  // package_problems names that
    if (!world_placements(host, mod, manifest, manifest, true, why, &held)) {
        out.push_back({why, "package", "", "", ""});
        return out;
    }
    for (const auto& h : held) out.push_back({h, "actor", h.substr(0, h.find(" can't stand here")), "position", ""});
    return out;
}

const std::vector<CommandInfo>& command_list() { return kCommands; }
const CommandInfo* find_command(const std::string& name) {
    for (const auto& c : kCommands)
        if (c.name == name) return &c;
    return nullptr;
}

Value point_value(const WorldPoint& p) {
    Value v;
    v["x"] = double(p.x);
    v["y"] = double(p.y);
    v["z"] = double(p.z);
    return v;
}

std::string pretty(const Value& v) {
    std::string out;
    pretty_into(out, v, 0);
    return out + '\n';
}

// ---------------------------------------------------------------- new mods
bool package_id_valid(const std::string& id) {
    return !id.empty() && id.size() <= 64 && id[0] != '.' && std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

bool new_package_manifest(const Value& params, Value& out, std::string& why) {
    const std::string id = params.get("id").string(), name = params.get("name").string();
    const std::string author = params.get("author").string(), description = params.get("description").string();
    if (!package_id_valid(id))
        return why = "the id \"" + id + "\" is not a valid mod id: use 1 to 64 of a-z, 0-9, '-', '_' and '.' (not starting with '.')", false;
    if (id == story_notebook::kNotebookPackage) return why = "the id \"" + id + "\" belongs to the Story Notebook", false;
    auto has_nul = [](const std::string& s) { return s.find('\0') != std::string::npos; };
    if (name.find_first_not_of(" \t") == std::string::npos) return why = "the new mod needs a name", false;
    if (name.size() > 128 || has_nul(name)) return why = "the name is longer than 128 characters", false;
    if (author.size() > 256 || has_nul(author)) return why = "the author is longer than 256 characters", false;
    if (description.size() > 8192 || has_nul(description)) return why = "the description is longer than 8192 characters", false;
    Value m;
    m["format_version"] = 1;
    m["id"] = id;
    m["name"] = name;
    m["version"] = "0.1.0";
    if (!author.empty()) m["author"] = author;
    if (!description.empty()) m["description"] = description;
    m["game_id"] = "wwhd";
    m["minimum_manager_version"] = "1.5.0";
    m["kind"] = "content";
    if (params.get("stages").boolean) {  // a mod of stages only (docs/mod-stages.md): no story content, no Story Notebook
        m["stages"].type = Value::Array;
        out = m;
        return true;
    }
    // the story content (actors, quests, letters...) runs on the Story Notebook package
    Value dep;
    dep["id"] = story_notebook::kNotebookPackage;
    dep["minimum_version"] = "0.0.0";
    m["dependencies"].type = Value::Array;
    m["dependencies"].array.push_back(dep);
    m["actors"].type = Value::Array;  // a story section, empty: the editor fills it
    out = m;
    return true;
}

bool write_package_folder(const std::string& parent, const Value& manifest, std::string& dir, std::string& why) {
    const std::string id = manifest.get("id").string();
    if (!package_id_valid(id)) return why = "the manifest has no valid id", false;
    std::error_code ec;
    const fs::path root(parent), target = root / id;
    if (parent.empty() || !fs::is_directory(root, ec) || fs::is_symlink(root, ec)) return why = "the mods folder is not there", false;
    if (fs::exists(fs::symlink_status(target, ec))) return why = "a folder \"" + id + "\" exists in the mods folder already", false;
    // the folder first: creating it is the claim (false when someone else made it in the meantime)
    if (!fs::create_directory(target, ec) || ec) return why = "cannot create the folder \"" + id + "\" in the mods folder", false;
    const fs::path tmp = target / "manifest.json.editor-tmp", file = target / "manifest.json";
    bool written = false;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << pretty(manifest);
        f.close();
        written = f.good();
    }
    if (written) {
        fs::rename(tmp, file, ec);
        written = !ec;
    }
    if (!written) {  // only what this call made: the file and the (still otherwise empty) folder
        fs::remove(tmp, ec);
        fs::remove(file, ec);
        fs::remove(target, ec);
        return why = "cannot write the new package's manifest.json", false;
    }
    dir = target.string();
    return true;
}

// ---------------------------------------------------------------- validation
bool validate_package(const std::string& mod, const Value& manifest, const std::vector<std::pair<std::string, Value>>& all,
                      std::string& why) {
    if (manifest.type != Value::Object) return why = "the manifest is not an object", false;
    std::vector<story_notebook::ManifestModel> models;
    std::vector<ManifestActor> actors;
    std::vector<story_notebook::ManifestScene> scenes;
    std::vector<story_notebook::ManifestQuest> quests;
    std::vector<story_notebook::ManifestItem> items;
    std::vector<story_notebook::ManifestChart> charts;
    std::vector<story_notebook::ManifestLetter> letters;
    if (!story_notebook::parse_models(manifest, models, why) || !story_notebook::parse_actors(manifest, actors, why) ||
        !story_notebook::parse_scenes(manifest, scenes, why) || !story_notebook::parse_items(manifest, items, why) ||
        !story_notebook::parse_quests(manifest, quests, why) || !story_notebook::parse_charts(manifest, charts, why) ||
        !story_notebook::parse_letters(manifest, letters, why))
        return false;
    // the package's stages (mod_stages_manifest.h). A room nothing leads to yet is kept while editing (a new room
    // before its door): Check and export list it (package_problems), the game does not build that stage
    std::vector<mod_stages::Stage> stages;
    if (!mod_stages::parse(manifest, stages, why, false)) return why = "stages: " + why, false;
    std::vector<std::pair<std::string, Value>> world;
    for (const auto& [id, m] : all)
        if (id != mod && (m.get("actors").type != Value::Null || m.get("scenes").type != Value::Null)) world.push_back({id, m});
    world.push_back({mod, manifest});
    return story_notebook::world_manifest::validate_world_packages(world, why);
}

// ---------------------------------------------------------------- the sea and locations
std::string conflict_words(const Value& c) {
    std::string one = c.get("message").string("placement conflicts with protected space");
    const std::string native = c.get("native").string();
    if (!native.empty() && one.find(native) == std::string::npos) one += " [" + native + "]";
    const Value& at = c.get("at");
    if (at.type == Value::Object)
        one += " at x " + std::to_string(int(std::lround(at.get("x").number))) + ", y " + std::to_string(int(std::lround(at.get("y").number))) + ", z " +
               std::to_string(int(std::lround(at.get("z").number)));
    return one;
}
int sea_room(float x, float z) {
    if (!(std::fabs(x) < 350000 && std::fabs(z) < 350000)) return 0;
    const int col = int(std::floor((double(x) + 350000) / 100000)), row = int(std::floor((double(z) + 350000) / 100000));
    return row * 7 + col + 1;
}
WorldPoint sea_room_centre(int room) {
    if (room < 1 || room > 49) return {};
    const int col = (room - 1) % 7, row = (room - 1) / 7;
    return {float(-350000 + col * 100000 + 50000), 0, float(-350000 + row * 100000 + 50000)};
}
const char* island_name(int room) {
    static const char* const names[49] = {
        "Forsaken Fortress", "Star Island", "Northern Fairy Island", "Gale Isle", "Crescent Moon Island", "Seven-Star Isles",
        "Overlook Island", "Four-Eye Reef", "Mother and Child Isles", "Spectacle Island", "Windfall Island", "Pawprint Isle",
        "Dragon Roost Island", "Flight Control Platform", "Western Fairy Island", "Rock Spire Isle", "Tingle Island",
        "Northern Triangle Island", "Eastern Fairy Island", "Fire Mountain", "Star Belt Archipelago", "Three-Eye Reef",
        "Greatfish Isle", "Cyclops Reef", "Six-Eye Reef", "Tower of the Gods", "Eastern Triangle Island", "Thorned Fairy Island",
        "Needle Rock Isle", "Islet of Steel", "Stone Watcher Island", "Southern Triangle Island", "Private Oasis", "Bomb Island",
        "Bird's Peak Rock", "Diamond Steppe Island", "Five-Eye Reef", "Shark Island", "Southern Fairy Island", "Ice Ring Isle",
        "Forest Haven", "Cliff Plateau Isles", "Horseshoe Island", "Outset Island", "Headstone Island", "Two-Eye Reef",
        "Angular Isles", "Boating Course", "Five-Star Isles"};
    return room >= 1 && room <= 49 ? names[room - 1] : nullptr;
}

std::vector<Location> build_locations(const std::vector<std::pair<std::string, std::vector<int>>>& stage_rooms,
                                      const std::vector<std::pair<std::string, Value>>& packages, const std::vector<Host::ModStage>& mod_stages) {
    std::vector<Location> out;
    for (int room = 1; room <= 49; room++) {
        Location l;
        l.id = "island:" + std::to_string(room);
        l.label = std::to_string(room) + "  " + island_name(room);
        l.group = "Islands";
        l.stage = "sea";
        l.room = room;
        l.position = sea_room_centre(room);  // the game's fallback when the room has no spawn point
        out.push_back(l);
    }
    for (const auto& [stage, rooms] : stage_rooms) {
        if (stage == "sea") continue;
        auto named = stage_names().find(stage);
        for (int room : rooms) {
            Location l;
            l.id = "room:" + stage + ":" + std::to_string(room);
            l.label = (named == stage_names().end() ? stage : named->second + " (" + stage + ")") + "  room " + std::to_string(room);
            l.group = "Rooms";
            l.stage = stage;
            l.room = room;
            out.push_back(l);
        }
    }
    // the packages' stages, by the package's own id (the game name is the port's)
    for (const auto& ms : mod_stages)
        for (int room : ms.rooms) {
            Location l;
            l.id = "stage:" + ms.mod + "/" + ms.id + ":" + std::to_string(room);
            l.label = ms.id + " (" + ms.mod + ")  room " + std::to_string(room);
            l.group = "Mod stages";
            l.stage = ms.name;
            l.room = room;
            out.push_back(l);
        }
    for (const auto& [mod, m] : packages) {
        std::vector<ManifestActor> actors;
        std::string why;
        if (story_notebook::parse_actors(m, actors, why))
            for (const auto& a : actors) {
                Location l;
                l.id = "actor:" + mod + ":" + a.id;
                l.label = a.id + "  (" + a.stage + " room " + std::to_string(a.room) + ")";
                l.group = "Quest";
                l.stage = a.stage;
                if (a.stage.rfind("stage:", 0) == 0)  // an own mod stage ("stage:<id>"): its game name
                    for (const auto& ms : mod_stages)
                        if (ms.mod == mod && a.stage == "stage:" + ms.id) l.stage = ms.name;
                l.room = int(a.room);
                l.point = kAtPosition;
                // two metres in front of it, facing it
                const double yaw = double(a.rotation.y) * 3.14159265358979323846 / 180;
                l.position = {float(a.position.x + 200 * std::sin(yaw)), a.position.y + 20, float(a.position.z + 200 * std::cos(yaw))};
                l.angle = int(std::lround((double(a.rotation.y) + 180) * 32768 / 180)) & 0xFFFF;
                out.push_back(l);
            }
        for (const auto& q : m.get("quests").array)
            for (const auto& s : q.get("steps").array) {
                const auto& place = s.get("place");
                story_notebook::QuestDestination destination;std::string place_why;
                if(!story_notebook::parse_quest_destination(place,destination,place_why))continue;
                Location l;
                const int n = int(s.get("n").number);
                l.id = "step:" + mod + ":" + q.get("id").string() + ":" + std::to_string(n);
                l.label = q.get("id").string() + " step " + std::to_string(n) + "  (" + destination.stage + " room " + std::to_string(destination.room) + ")";
                l.group = "Quest";
                l.stage = destination.stage;
                // a place in one of the package's own stages: the warp names it with the package
                if (l.stage.rfind("stage:", 0) == 0 && l.stage.find('/') == std::string::npos) l.stage = "stage:" + mod + "/" + l.stage.substr(6);
                l.room = int(destination.room);
                l.point = destination.point;
                l.position = destination.position;
                out.push_back(l);
            }
    }
    return out;
}

// ---------------------------------------------------------------- story records
std::vector<Record> mod_records(const std::string& mod, const Value& manifest) {
    std::vector<Record> out;
    for (const auto& k : story_record_keys::story_keys(mod, manifest)) out.push_back(Record{k.kind, k.key});
    return out;
}

unsigned reset_records(story_mail::Book& book, const std::vector<Record>& own, const std::vector<Record>& shared, unsigned& skipped) {
    unsigned erased = 0;
    skipped = 0;
    for (const auto& r : own) {
        if (std::find(shared.begin(), shared.end(), r) != shared.end()) {
            skipped += book.has(r.kind, r.key);
            continue;
        }
        erased += book.erase(r.kind, r.key);
    }
    return erased;
}

// ---------------------------------------------------------------- session
bool code_only_manifest(const Value& manifest) {
    const std::string kind = manifest.get("kind").string();
    if (kind != "guest" && kind != "native") return false;
    for (const char* k : {"actors", "models", "scenes", "quests", "letters", "charts", "items", "paths", "stages"})
        if (manifest.get(k).type != Value::Null) return false;
    return true;
}

void Session::add_package(const std::string& mod, const std::string& name, const std::string& dir, const Value& manifest) {
    if (find(mod)) return;
    packages_.push_back({mod, name, dir, manifest, manifest, manifest});
    packages_.back().code_only = code_only_manifest(manifest);
    // the editor's own sidecar in the package (quest graph places); the game never reads it
    if (!dir.empty()) {
        std::ifstream f(fs::path(dir) / "editor" / "quest-layout.json", std::ios::binary);
        if (f) {
            std::stringstream text;
            text << f.rdbuf();
            try {
                packages_.back().layout = packages_.back().layout_saved = mods::json::parse(text.str());
            } catch (const std::exception&) {
            }
        }
    }
    // open the first mod that places actors (a quest-only package like a shared notebook comes first otherwise)
    // (never a code-only package on its own: open_mod opens one)
    const Package* current = find(open_);
    if (!packages_.back().code_only &&
        (open_.empty() || (current && (current->code_only || (current->manifest.get("actors").array.empty() && !manifest.get("actors").array.empty())))))
        open_ = mod;
}
const Session::Package* Session::find(const std::string& mod) const {
    for (const auto& p : packages_)
        if (p.mod == mod) return &p;
    return nullptr;
}
Session::Package* Session::package(const Value& params, std::string& why) {
    const std::string mod = params.get("mod").type == Value::String ? params.get("mod").text : open_;
    if (mod.empty()) return why = "no mod is open (none of the active mods places actors or declares quests)", nullptr;
    auto* p = const_cast<Package*>(find(mod));
    if (!p) why = "no active mod \"" + mod + "\"";
    return p;
}
const Value* Session::manifest(const std::string& mod) const {
    auto* p = find(mod);
    return p ? &p->manifest : nullptr;
}
const Value* Session::started(const std::string& mod) const {
    auto* p = find(mod);
    return p ? &p->started : nullptr;
}
std::string Session::package_dir(const std::string& mod) const {
    auto* p = find(mod);
    return p ? p->dir : std::string();
}
bool Session::dirty(const std::string& mod) const {
    auto* p = find(mod);
    return p && (!(p->manifest == p->saved) || !(p->layout == p->layout_saved));
}
std::vector<std::string> Session::mods() const {
    std::vector<std::string> out;
    for (const auto& p : packages_) out.push_back(p.mod);
    return out;
}
std::vector<std::pair<std::string, Value>> Session::all_manifests() const {
    std::vector<std::pair<std::string, Value>> out;
    for (const auto& p : packages_) out.push_back({p.mod, p.manifest});
    return out;
}

// Other names a parameter is given by (editor MCP gap 7): the scene commands that name their scene "id" also take
// "scene", as the step and trigger commands call it; a choice's "label" is the step's "text". The command's own name
// wins when both are given.
const std::vector<std::pair<std::string, std::string>>* param_aliases(const std::string& command) {
    static const std::map<std::string, std::vector<std::pair<std::string, std::string>>> kAliases = {
        {"get_scene", {{"scene", "id"}}},    {"set_scene", {{"scene", "id"}}},       {"remove_scene", {{"scene", "id"}}},
        {"duplicate_scene", {{"scene", "id"}}}, {"add_scene", {{"scene", "id"}}}, {"set_scene_choice", {{"text", "label"}}},
    };
    const auto it = kAliases.find(command);
    return it == kAliases.end() ? nullptr : &it->second;
}

// A code-only package (a guest or native mod with no world content: its game code is a module built from its source)
// opens for check_package; the commands that would change it or its files are refused, saying what to do instead.
std::string Session::code_only_refusal(const std::string& command, const CommandInfo& info, const Value& params) const {
    static const std::set<std::string> writes = {"import_model", "reload_model", "replace_model", "watch_model", "save_package",
                                                 "revert_package", "export_package", "prepare_collision"};
    if (!info.changes_package && !writes.contains(command)) return {};
    const std::string mod = params.get("mod").type == Value::String ? params.get("mod").text : open_;
    const Package* p = find(mod);
    if (!p || !p->code_only) return {};
    return mod + " is a code-only package (a " + p->manifest.get("kind").string() +
           " mod: its game code is a module built from its source, no actors, models, scenes or quests): the editor checks it "
           "(check_package: its manifest, its module and its dependencies) but can't change it. Edit its source and manifest "
           "in its own folder and rebuild it; " + command + " works on a content mod (new_mod makes one).";
}

Value Session::run(const std::string& command, const Value& given, bool log, const std::string& source) {
    Value out;
    std::string why;
    bool ok = false;
    Value params = given;
    if (const auto* aliases = param_aliases(command); aliases && params.type == Value::Object)
        for (const auto& [alias, name] : *aliases)
            if (params.object.contains(alias) && !params.object.contains(name)) {
                params[name] = params.get(alias);
                params.object.erase(alias);
            }
    if ((command == "get_scene" || command == "set_scene" || command == "remove_scene" || command == "duplicate_scene") &&
        (params.type != Value::Object || !params.object.contains("id"))) {
        out["ok"] = false;
        out["error"] = "missing parameter \"scene\" (or \"id\"): the scene";
        if (log) note(command, params, out, source);
        return out;
    }
    try {
        const CommandInfo* info = find_command(command);
        if (!info) why = "unknown command \"" + command + "\"";
        else if (check_params(*info, params, why)) {
            if (info->destructive && !params.get("confirm").boolean) why = command + " needs \"confirm\": true";
            else if (const std::string refused = code_only_refusal(command, *info, params); !refused.empty()) why = refused;
            else {
                Value result = dispatch(command, params, why, ok);
                if (ok) out["result"] = result;
                else if (result.get("retry_after_frames").type == Value::Number) out["retry_after_frames"] = result.get("retry_after_frames");  // try again then
            }
        }
    } catch (const std::exception& e) {
        ok = false;
        why = e.what();
    }
    out["ok"] = ok;
    if (!ok) out["error"] = why.empty() ? std::string("failed") : why;
    if (!log) return out;
    if (ok && host_ && (command == "reload_room" || command == "rebuild_stages")) host_->after_reload(open_);
    if (ok && host_ && command == "open_mod") host_->mod_opened(open_);
    // wait_marks over MCP looks every quarter second: only an answer with marks (or a failure) goes into the log
    if (command == "wait_marks" && ok && out.get("result").get("marks").array.empty()) return out;
    note(command, params, out, source);
    return out;
}

// read_state: the open mod's quest steps and flags as the loaded Quest Log holds them (the game's last look)
Value Session::progress(const std::string& mod, const Value& manifest) {
    using namespace story_mail;
    Value out;
    std::vector<Record> want;
    std::vector<std::string> flag_ids;
    auto flag = [&](const std::string& id) {
        if (id.empty() || std::find(flag_ids.begin(), flag_ids.end(), id) != flag_ids.end()) return;
        flag_ids.push_back(id);
        want.push_back({kRecordActorFlag, letter_key(mod, "actor-flag:" + id)});
    };
    auto actions = [&](const Value& then) {
        for (const auto& a : then.array)
            if (a.get("action").string() == "flag") flag(a.get("id").string());
    };
    for (const auto& a : manifest.get("actors").array) {
        flag(a.get("flag").string());
        actions(a.get("then"));
        for (const auto& talk : a.get("talks").array) actions(talk.get("then"));
    }
    for (const auto& sc : manifest.get("scenes").array)
        for (const auto& st : sc.get("steps").array) actions(st.get("then"));
    const size_t quests_at = want.size();
    for (const auto& q : manifest.get("quests").array) {
        const uint16_t key = letter_key(mod, q.get("id").string());
        want.push_back({kRecordQuest, key});
        want.push_back({kRecordQuestFlags, key});
    }
    std::vector<int> values;
    std::string unknown;
    if (want.empty() || !host_ || !host_->read_records(want, values, unknown) || values.size() != want.size()) {
        out["known"] = false;
        return out;
    }
    out["known"] = true;
    Value flags;
    flags.type = Value::Object;
    for (size_t i = 0; i < flag_ids.size(); i++) flags[flag_ids[i]] = values[i] < 0 ? Value(false) : Value(values[i]);
    out["flags"] = flags;
    Value quests;
    quests.type = Value::Array;
    size_t i = quests_at;
    for (const auto& q : manifest.get("quests").array) {
        Value v;
        v["id"] = q.get("id").string();
        const int step = values[i++], bits = values[i++];
        if (step < 0 || step == 0) v["step"] = "not started";
        else if (step == 255) v["step"] = "done";
        else v["step"] = step;
        Value set;
        set.type = Value::Array;
        for (int b = 0; b < 8; b++)
            if (bits > 0 && (bits >> b) & 1) set.array.push_back(b + 1);
        v["flags"] = set;
        quests.array.push_back(v);
    }
    out["quests"] = quests;
    return out;
}

void Session::note(const std::string& command, const Value& params, const Value& result, const std::string& source) {
    LogEntry e{++seq_, command, params, result, source};
    log_.push_back(std::move(e));
    while (log_.size() > kLogSize) log_.pop_front();
}

std::string Session::run_json(const std::string& request) {
    Value out;
    try {
        const Value r = mods::json::parse(request);
        if (r.get("command").type != Value::String) {
            out["ok"] = false;
            out["error"] = "a request is {\"command\": \"...\", \"params\": {...}}";
        } else
            out = run(r.get("command").text, r.get("params"));
    } catch (const std::exception& e) {
        out["ok"] = false;
        out["error"] = std::string("invalid request: ") + e.what();
    }
    return mods::json::dump(out);
}

namespace {
// a result's note: one more sentence after what it says already
void add_note(Value& result, const std::string& text) {
    const std::string had = result.get("note").type == Value::String ? result.get("note").text : std::string();
    result["note"] = had.empty() ? text : had + " " + text;
}
}  // namespace

void Session::apply_live(const Package& p, const Value& before, Value& result) {
    std::vector<std::string> changed;
    for (const auto& a : p.manifest.get("actors").array) {
        const Value* old = find_by_id(before.get("actors"), a.get("id").string());
        bool differs = !old || !(*old == a);
        // an actor of a changed model shows the new model only when created again
        if (!differs && a.get("model").type == Value::String) {
            const Value *now = find_by_id(p.manifest.get("models"), a.get("model").text), *then = find_by_id(before.get("models"), a.get("model").text);
            differs = !now || !then || !(*now == *then);
        }
        if (differs) changed.push_back(a.get("id").string());
    }
    result["changed_actors"].type = Value::Array;
    for (const auto& id : changed) result["changed_actors"].array.push_back(Value(id));
    std::vector<ManifestActor> actors;
    std::string why, note;
    if (!story_notebook::parse_actors(p.manifest, actors, why)) {
        result["live"] = false;
        result["note"] = why;
        return;
    }
    if (!host_) {
        result["live"] = false;
        return;
    }
    // a changed placement drawing a model the game started without (no placement used it then): the model is prepared
    // now, and the placement takes it when it is ready (issue #281: a model chosen in the properties waited for a
    // restart). A model that failed to prepare is not asked for again: its placements say why.
    std::string preparing;
    std::set<std::string> asked;
    for (const auto& a : actors) {
        if (a.kind != "mod" || a.model.empty() || std::find(changed.begin(), changed.end(), a.id) == changed.end()) continue;
        if (asked.contains(a.model) || host_->model_ready(p.mod, a.model) || !host_->model_failure(p.mod, a.model).empty()) continue;
        const Value* model = find_by_id(p.manifest.get("models"), a.model);
        if (!model) continue;
        asked.insert(a.model);
        Value request = *model;
        // with its collision when a world object stands on it (a preparation option, never a manifest field)
        if (request.get("kind").string("static") == "static")
            for (const auto& other : actors)
                if (other.collision_mesh == a.model) request["collision"] = true;
        std::string prepared, w;
        preparing += (preparing.empty() ? "" : " ") +
                     (host_->prepare_model(p.mod, p.dir, request, prepared, w) ? "Model " + a.model + " is being prepared; " + a.id + " shows it when it is ready."
                                                                             : "Model " + a.model + " is prepared when the game starts (" + w + ").");
    }
    const bool live = host_->apply_actors(p.mod, actors, changed, note, why);
    result["live"] = live;
    if (!live) result["note"] = why;
    else if (!note.empty()) result["note"] = note;
    if (!preparing.empty()) add_note(result, preparing);
}

void Session::apply_paths(const Package& p, Value& result) {
    std::vector<story_room_path::Path> paths;
    std::string why;
    if (!story_notebook::parse_room_paths(p.manifest, paths, why) || !host_) {
        result["paths_live"] = false;
        return;
    }
    for (auto& path : paths)  // an own mod stage ("stage:<id>"): the game knows it by its game name now
        if (const std::string game = own_stage_game_name(p.mod, path.stage); !game.empty()) path.stage = game;
    const bool live = host_->apply_paths(p.mod, paths, why);
    result["paths_live"] = live;
    if (!live) add_note(result, "Path changes take effect when the game starts again (save the package first)" + (why.empty() ? std::string(".") : ": " + why + "."));
}

bool Session::drag_preview(const std::string& mod, const Value& poses, std::vector<std::string>& later, std::string& why,
                           std::vector<std::string>* in_place) {
    later.clear();
    if (in_place) in_place->clear();
    const Package* p = find(mod);
    if (!p) return why = "no active mod \"" + mod + "\"", false;
    if (!host_) return why = "the game is not running", false;
    if (poses.type != Value::Array || poses.array.empty()) return why = "nothing is dragged", false;
    Value shown = p->manifest;  // a copy: the package itself never changes here
    Value placed;               // the poses with every place filled in (a pose without one: the package's)
    placed.type = Value::Array;
    for (const auto& pose : poses.array) {
        const std::string id = pose.get("id").string();
        Value* a = find_by_id(shown["actors"], id);
        if (!a) return why = "no placed actor \"" + id + "\" in " + mod, false;
        for (const char* field : {"position", "rotation"})
            if (pose.get(field).type == Value::Object) (*a)[field] = pose.get(field);
        Value full;
        full["id"] = id;
        for (const char* field : {"position", "rotation"})
            if (a->get(field).type != Value::Null) full[field] = a->get(field);
        placed.array.push_back(full);
    }
    // in place first: the actors that exist in the game move where they are (no new actor, every step)
    std::vector<std::string> moved;
    std::string ignore;
    host_->pose_actors(mod, placed, moved, ignore);
    if (in_place) *in_place = moved;
    std::vector<std::string> changed;
    for (const auto& pose : placed.array)
        if (std::find(moved.begin(), moved.end(), pose.get("id").string()) == moved.end()) changed.push_back(pose.get("id").string());
    if (changed.empty()) return true;
    // the others (not created yet, or kinds that can't move in place): created again at the new place
    std::vector<ManifestActor> actors;
    if (!story_notebook::parse_actors(shown, actors, why)) return false;
    return host_->preview_actors(mod, actors, changed, later, why);
}

bool Session::change(Package& p, const std::string& label, const std::function<bool(Value&, std::string&)>& edit, Value& result,
                     std::string& why) {
    Value next = p.manifest;
    if (!edit(next, why)) return false;
    if (next == p.manifest) {
        result["changed"] = false;
        return true;
    }
    // an actor in one of the mod's own built stages is stored as "stage:<id>": its game name ("Z8xsp0m") comes from a
    // hash that another installed mod's stage can push aside, so it isn't the same on every computer
    // (the same for room paths and a scene's room or area trigger: their readers take "stage:<id>" as the actors' do)
    std::function<void(Value&)> stable = [&](Value& v) {
        if (v.type == Value::Object) {
            for (auto& [k, child] : v.object) {
                if (k == "stage" && child.type == Value::String) {
                    const std::string ref = own_stage_reference_of(p.mod, child.text);
                    if (!ref.empty()) child = Value(ref);
                } else
                    stable(child);
            }
        } else if (v.type == Value::Array)
            for (auto& child : v.array) stable(child);
    };
    for (const char* list : {"actors", "paths"})
        if (next.get(list).type == Value::Array) stable(next[list]);
    if (next.get("scenes").type == Value::Array)
        for (auto& scene : next["scenes"].array)  // a room or area trigger's place
            if (scene.get("trigger").type == Value::Object) stable(scene["trigger"]);
    if (batching_ && p.mod == batch_mod_) {  // in a batch: checked once at its end (batch_command)
        p.manifest = std::move(next);
        result["changed"] = true;
        result["batched"] = true;
        return true;
    }
    auto all = all_manifests();
    std::vector<std::string> held;
    if (!validate_package(p.mod, next, all, why) || !model_files(p.dir, next, why) || !world_placements(host_, p.mod, p.manifest, next, false, why, &held)) return false;
    const bool actors_changed = !(next.get("actors") == p.manifest.get("actors")) || !(next.get("models") == p.manifest.get("models"));
    const bool story_changed = story_reload::story_changed(p.manifest, next);
    const bool paths_changed = !(next.get("paths") == p.manifest.get("paths"));
    const bool scenes_changed = !(next.get("scenes") == p.manifest.get("scenes"));  // read when the game starts
    undo_.push_back({p.mod, label, p.manifest, next});
    if (undo_.size() > kUndoSize) undo_.erase(undo_.begin());
    redo_.clear();
    const Value before = std::move(p.manifest);
    p.manifest = std::move(next);
    result["changed"] = true;
    if (paths_changed) apply_paths(p, result);  // before the actors: an actor on a new path finds it
    if (actors_changed) apply_live(p, before, result);
    note_held(held, result);
    if (story_changed) apply_story(p, result);
    if (scenes_changed) {
        result["live"] = false;
        add_note(result, "Scene changes take effect when the game starts again (save the package first).");
    }
    return true;
}

void Session::apply_story(const Package& p, Value& result) {
    std::string note, why;
    const bool live = host_ && host_->apply_story(p.mod, p.name, p.dir, p.started, p.manifest, note, why);
    result["story_live"] = live;
    if (!live) {
        result["live"] = false;
        add_note(result, "Quest, letter, chart and item changes take effect when the game starts again (save the package first)" +
                             (why.empty() ? std::string(".") : ": " + why + "."));
    } else if (!note.empty())
        add_note(result, note);
}

bool Session::restore(const std::string& mod, const Value& manifest, Value& result, std::string& why) {
    auto* p = const_cast<Package*>(find(mod));
    if (!p) return why = "the mod of this step is gone", false;
    std::vector<std::string> held;
    if (!world_placements(host_, mod, p->manifest, manifest, false, why, &held)) return false;
    const bool actors_changed = !(manifest.get("actors") == p->manifest.get("actors")) || !(manifest.get("models") == p->manifest.get("models"));
    const bool paths_changed = !(manifest.get("paths") == p->manifest.get("paths"));
    const bool story_changed = story_reload::story_changed(p->manifest, manifest);
    const Value before = p->manifest;
    p->manifest = manifest;
    sync_model_files(*p, before);  // a removed model's file back (undo), or aside again (redo)
    result["mod"] = mod;
    if (paths_changed) apply_paths(*p, result);
    if (actors_changed) apply_live(*p, before, result);
    note_held(held, result);
    if (story_changed) apply_story(*p, result);  // undo and redo: the same live update
    return true;
}

std::vector<Location> Session::locations() const {
    if (stage_rooms_.empty() && host_) stage_rooms_ = host_->stage_rooms();
    std::vector<std::pair<std::string, Value>> open;
    if (auto* p = find(open_)) open.push_back({p->mod, p->manifest});
    return build_locations(stage_rooms_, open, host_ ? host_->mod_stages() : std::vector<Host::ModStage>{});
}

bool resolve_warp_stage(Location& to, const std::vector<Host::ModStage>& mod_stages, std::string& why) {
    const Host::ModStage* stage = nullptr;
    if (to.stage.rfind("stage:", 0) == 0) {  // a package's stage, by the package's own ids
        const std::string rest = to.stage.substr(6);
        const size_t slash = rest.find('/');
        unsigned matches = 0;
        for (const auto& ms : mod_stages)
            if (slash == std::string::npos ? ms.id == rest : (ms.mod == rest.substr(0, slash) && ms.id == rest.substr(slash + 1))) stage = &ms, ++matches;
        if (matches > 1) return why = "more than one package has a stage \"" + rest + "\": name it as stage:<mod>/" + rest, false;
        if (!stage) return why = "no installed package makes the stage \"" + to.stage + "\" (list_locations, group Mod stages)", false;
        to.stage = stage->name;
    } else {
        for (const auto& ms : mod_stages)
            if (ms.name == to.stage) stage = &ms;
    }
    if (to.stage.empty() || to.stage.size() > 7 || to.stage.find_first_of(":/") != std::string::npos)
        return why = "\"" + to.stage + "\" is not a stage name (up to 7 characters, or stage:<mod>/<id>)", false;
    if (to.room < 0 || to.room > 63) return why = "a room is 0..63", false;
    if (stage && std::find(stage->rooms.begin(), stage->rooms.end(), to.room) == stage->rooms.end())
        return why = "the stage " + stage->id + " (" + stage->mod + ") has no room " + std::to_string(to.room), false;
    return true;
}

bool Session::warp_to(const Location& place, std::string& why) {
    if (!host_) return why = "the game is not running", false;
    // every editor warp (warp, warp_to, warp_back) names its stage as the game does
    Location to = place;
    if (!resolve_warp_stage(to, host_->mod_stages(), why)) return false;
    if (host_->busy(why)) return false;
    const Place from = host_->link();
    if (!host_->warp(to, why)) return false;
    if (from.valid) last_place_ = from;
    return true;
}

std::string Session::own_stage_game_name(const std::string& mod, const std::string& stage) const {
    if (!host_ || stage.empty()) return {};
    for (const auto& b : host_->mod_stages()) {
        if (stage == "stage:" + b.mod + "/" + b.id) return b.name;
        if (b.mod == mod && (stage == "stage:" + b.id || stage == b.id)) return b.name;
    }
    return {};
}
std::string Session::own_stage_reference_of(const std::string& mod, const std::string& game_name) const {
    if (!host_ || game_name.empty()) return {};
    for (const auto& b : host_->mod_stages())
        if (b.mod == mod && b.name == game_name) return "stage:" + b.id;
    return {};
}

// batch: several changes of one mod checked together at the end (editor MCP gap 4). Some states only exist as a whole:
// a small-key door and its key chest, a switch and the gate it opens renamed together, a
// scene step that branches lead to. Each command runs as on its own (its own errors stop the batch); the package
// rules run once on the result. One undo step; on any error the mod is as it was.
Value Session::batch_command(const Value& p, std::string& why, bool& ok) {
    Value r;
    ok = false;
    if (batching_) return why = "a batch can't hold a batch", r;
    Package* pkg = package(p, why);
    if (!pkg) return r;
    const Value& list = p.get("commands");
    if (list.type != Value::Array || list.array.empty() || list.array.size() > 64) return why = "\"commands\" is a list of 1 to 64 {command, params}", r;
    // only changes of the package that need no confirmation and no file outside it (an MCP client's Allow / Deny
    // and file checks stay with the commands on their own)
    for (size_t i = 0; i < list.array.size(); ++i) {
        const Value& c = list.array[i];
        const std::string name = c.get("command").string(), at = "commands[" + std::to_string(i) + "]";
        const CommandInfo* info = find_command(name);
        if (!info) return why = at + ": unknown command \"" + name + "\"", r;
        if (!info->changes_package || info->destructive)
            return why = at + ": " + name + " can't be in a batch (only changes of the package that need no confirmation: run it on its own)", r;
        if (c.get("params").type != Value::Null && c.get("params").type != Value::Object) return why = at + ": \"params\" is an object", r;
        for (const char* k : {"file", "icon_file", "path"})
            if (c.get("params").get(k).type != Value::Null) return why = at + ": " + name + " with \"" + k + "\" can't be in a batch (a file: run it on its own)", r;
        const Value& mod = c.get("params").get("mod");
        if (mod.type == Value::String && mod.text != pkg->mod) return why = at + ": a batch changes one mod (" + pkg->mod + ")", r;
    }
    const Value start = pkg->manifest;
    batching_ = true;
    batch_mod_ = pkg->mod;
    Value results;
    results.type = Value::Array;
    for (size_t i = 0; i < list.array.size(); ++i) {
        const Value& c = list.array[i];
        Value params = c.get("params").type == Value::Object ? c.get("params") : Value();
        if (params.type != Value::Object) params.type = Value::Object;
        params["mod"] = pkg->mod;
        const Value sub = run(c.get("command").string(), params, false);
        if (!sub.get("ok").boolean) {
            batching_ = false;
            pkg->manifest = start;
            r["done"] = double(i);
            return why = "commands[" + std::to_string(i) + "] (" + c.get("command").string() + "): " + sub.get("error").string() +
                         "; nothing of the batch was kept", r;
        }
        results.array.push_back(sub.get("result"));
    }
    batching_ = false;
    Value result = pkg->manifest;
    pkg->manifest = start;
    std::string label = "Batch of " + std::to_string(list.array.size()) + " (" + list.array[0].get("command").string() + ", ...)";
    ok = change(*pkg, label, [&](Value& m, std::string&) { m = result; return true; }, r, why);
    if (!ok) {
        why = "the batch's result doesn't pass the package rules: " + why + "; nothing of the batch was kept";
        return r;
    }
    r["results"] = results;
    r["count"] = double(list.array.size());
    return r;
}

Value Session::dispatch(const std::string& command, const Value& p, std::string& why, bool& ok) {
    Value r;
    ok = false;
    if (command == "batch") return batch_command(p, why, ok);
    auto actor_edit = [&](const std::string& label, const std::function<bool(Value&, std::string&)>& set) -> Value {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string id = text(p, "id");
        ok = change(*pkg, label, [&](Value& m, std::string& w) {
            Value* a = find_by_id(m["actors"], id);
            if (!a) return w = "no placed actor \"" + id + "\" in " + pkg->mod, false;
            return set(*a, w);
        }, r, why);
        if (ok) r["id"] = id;
        return r;
    };
    if (command == "help") {
        Value list;
        list.type = Value::Array;
        for (const auto& c : kCommands) {
            if (p.get("command").type == Value::String && c.name != p.get("command").text) continue;
            Value v;
            v["name"] = c.name;
            v["help"] = c.help;
            v["changes_package"] = c.changes_package;
            v["destructive"] = c.destructive;
            v["params"].type = Value::Array;
            for (const auto& q : c.params) {
                Value pv;
                pv["name"] = q.name;
                pv["type"] = q.type;
                pv["required"] = q.required;
                if (!q.help.empty()) pv["help"] = q.help;
                v["params"].array.push_back(pv);
            }
            list.array.push_back(v);
        }
        if (list.array.empty()) return why = "unknown command", r;
        ok = true;
        return list;
    }
    if (command == "list_mods") {
        r.type = Value::Array;
        for (const auto& pk : packages_) {
            Value v;
            v["id"] = pk.mod;
            v["name"] = pk.name;
            v["open"] = pk.mod == open_;
            v["dirty"] = !(pk.manifest == pk.saved);
            for (const char* k : {"actors", "models", "scenes", "quests", "letters", "charts", "items"}) v[k] = int(pk.manifest.get(k).array.size());
            if (pk.code_only) {
                v["code_only"] = true;
                v["editable"] = false;  // check_package only (code_only_refusal)
            }
            r.array.push_back(v);
        }
        ok = true;
        return r;
    }
    if (command == "open_mod") {
        if (!find(text(p, "mod"))) return why = "no active mod \"" + text(p, "mod") + "\"", r;
        open_ = text(p, "mod");
        r["mod"] = open_;
        if (find(open_)->code_only) {
            r["code_only"] = true;
            r["note"] = "a code-only package: check_package checks its manifest, its module and its dependencies; the editor can't change it";
        }
        ok = true;
        return r;
    }
    if (command == "new_mod") {
        Value m;
        if (!new_package_manifest(p, m, why)) return r;
        const std::string id = m.get("id").text;
        if (find(id)) return why = "a mod with the id \"" + id + "\" exists already", r;
        std::string problem;
        if (!validate_package(id, m, all_manifests(), problem)) return why = "the new manifest is not valid: " + problem, r;
        if (!host_) return why = "the game is not running", r;
        std::string dir;
        if (!host_->create_package(m, dir, why)) return r;
        add_package(id, m.get("name").text, dir, m);
        open_ = id;
        r["mod"] = id;
        r["name"] = m.get("name");
        r["dir"] = dir;
        r["open"] = true;
        r["note"] = "Created " + id + ", turned on in the current mod profile and opened. Add actors, quests or story items, then save.";
        ok = true;
        return r;
    }
    if (command == "list_actors" || command == "list_models" || command == "list_scenes" || command == "list_quests") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const Value& m = pkg->manifest;
        r.type = Value::Array;
        if (command == "list_actors")
            for (const auto& a : m.get("actors").array) {
                Value v;
                v["id"] = a.get("id");
                v["kind"] = a.get("kind").string() == "mod" ? "mod" : "game";
                v["actor"] = a.get("kind").string() == "mod" ? Value(std::string("mod")) : a.get("actor");
                if (a.get("model").type == Value::String) v["model"] = a.get("model");
                v["stage"] = a.get("stage");
                {  // an own mod stage ("stage:<id>"): its game name now (warp takes either)
                    const std::string game = own_stage_game_name(pkg->mod, a.get("stage").string());
                    if (!game.empty()) v["game_stage"] = game;
                }
                v["room"] = a.get("room");
                v["position"] = a.get("position");
                r.array.push_back(v);
            }
        else if (command == "list_models")
            for (const auto& md : m.get("models").array) {
                Value v = md;
                v["used_by"].type = Value::Array;
                for (const auto& a : m.get("actors").array)
                    if (a.get("model") == md.get("id")) v["used_by"].array.push_back(a.get("id"));
                r.array.push_back(v);
            }
        else if (command == "list_scenes") {
            for (const auto& s : m.get("scenes").array) {
                Value v;
                v["id"] = s.get("id");
                v["source"] = "data";
                v["trigger"] = s.get("trigger");
                if (s.get("trigger").get("type").string() == "code") v["played_by"] = "code";  // wwhd_scene_play
                v["steps"] = int(s.get("steps").array.size());
                r.array.push_back(v);
            }
            // the shots the mod's stages play by their own code (a gate's, the water's, a crystal's: the game's event
            // manager plays them from the stage's event list): read-only, previewed through what orders them
            std::vector<mod_stages::Stage> stages;
            std::string ignored;
            if (m.get("stages").type == Value::Array && mod_stages::parse(m, stages, ignored))
                for (const auto& st : stages)
                    for (const auto& sc : mod_stages::stage_scenes(st)) r.array.push_back(mod_stages::stage_scene_value(sc, false));
        }
        else
            for (const auto& q : m.get("quests").array) {
                Value v;
                v["id"] = q.get("id");
                v["title"] = q.get("title");
                v["steps"].type = Value::Array;
                for (const auto& s : q.get("steps").array) {
                    Value sv;
                    for (const char* k : {"n", "text", "where", "place"})
                        if (s.get(k).type != Value::Null) sv[k] = s.get(k);
                    v["steps"].array.push_back(sv);
                }
                r.array.push_back(v);
            }
        ok = true;
        return r;
    }
    if (command == "get_actor" || command == "get_scene") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        if (command == "get_scene" && text(p, "id").rfind("stage:", 0) == 0) {  // a stage's own shot (list_scenes)
            std::vector<mod_stages::Stage> stages;
            if (!mod_stages::parse(pkg->manifest, stages, why)) return r;
            for (const auto& st : stages)
                for (const auto& sc : mod_stages::stage_scenes(st))
                    if (sc.id == text(p, "id")) return ok = true, mod_stages::stage_scene_value(sc, true);
            return why = "no stage scene \"" + text(p, "id") + "\" (list_scenes lists them)", r;
        }
        const Value* v = find_by_id(pkg->manifest.get(command == "get_actor" ? "actors" : "scenes"), text(p, "id"));
        if (!v) return why = "no " + std::string(command == "get_actor" ? "placed actor" : "scene") + " \"" + text(p, "id") + "\"", r;
        ok = true;
        return *v;
    }
    if (command == "set_actor") {
        static const std::set<std::string> allowed = {"actor", "kind", "model", "animation", "look_at", "path", "collision", "attention",
                                                      "stage", "room", "position", "rotation", "scale", "params", "parameters", "flag",
                                                      "when", "lines", "then", "talks", "defeated_flag", "broken_flag", "drops",
                                                      "native_drops", "combat", "carry", "switch_flag", "switch", "defeat_switch", "texture", "variant", "behaviour", "health", "speed", "buoyancy", "drift", "anchor", "grapple_points", "distant", "shoreline", "chart_marker", "arrival", "calm_water", "light_spot", "searchlight", "switch_move", "cull_far", "emitter"};
        const std::string property = text(p, "property");
        if (!allowed.contains(property)) return why = "\"" + property + "\" is not an actor property the editor sets", r;
        if (property == "model" && p.get("value").type == Value::String) {
            // A placement standing on its model's own collision (a "<name>_col" mesh, or a kit model, whose collision is
            // always its own) stands on the new model's when the model changes (issue #281: a kit placement's model
            // could not be changed at all, "collision mesh must name a declared static model"; a static one kept the
            // old model's collision under the new model).
            Package* pkg = package(p, why);
            if (!pkg) return r;
            const Value* actor = find_by_id(pkg->manifest.get("actors"), text(p, "id"));
            const std::string to = p.get("value").text;
            const Value* model = find_by_id(pkg->manifest.get("models"), to);
            if (actor && model && actor->get("model").type == Value::String && actor->get("model").text != to &&
                actor->get("collision").get("mesh").type == Value::String && actor->get("collision").get("mesh").text == actor->get("model").text) {
                const std::string kind = model->get("kind").string("static"), old = actor->get("model").text;
                const bool own = kind == "kit" || (kind == "static" && model_has_collision_mesh(pkg->dir, pkg->manifest, to));
                const Value* before = find_by_id(pkg->manifest.get("models"), old);
                if (!own && before && before->get("kind").string() == "kit")
                    return why = text(p, "id") + " stands on its kit model's own collision; model " + to +
                                 " has no collision of its own (a \"<name>_col\" mesh): give it one in Blender, or place it as a new object", r;
                if (own) {
                    // its collision prepared first, as add_actor does: the game checks the place when it is ready
                    if (host_ && kind == "static") {
                        Value request = *model;
                        request["collision"] = true;  // a preparation option, never a manifest field
                        std::string prepared, w;
                        host_->prepare_model(pkg->mod, pkg->dir, request, prepared, w);
                    } else if (host_ && kind == "kit" && !host_->model_ready(pkg->mod, to) && host_->model_failure(pkg->mod, to).empty()) {
                        std::string prepared, w;  // a kit model the game started without: built (with its collision) first
                        host_->prepare_model(pkg->mod, pkg->dir, *model, prepared, w);
                    }
                    actor_edit("Set model of " + text(p, "id"), [&](Value& a, std::string&) {
                        a["model"] = p.get("value");
                        a["collision"]["mesh"] = p.get("value");
                        return true;
                    });
                    if (ok) r["note"] = (r.get("note").string().empty() ? std::string() : r.get("note").string() + " ") + "It stands on " + to + "'s own collision now.";
                    return r;
                }
            }
        }
        return actor_edit("Set " + property + " of " + text(p, "id"), [&](Value& a, std::string&) {
            if (p.get("value").type == Value::Null) a.object.erase(property);
            else a[property] = p.get("value");
            return true;
        });
    }
    if (command == "move_actor" || command == "rotate_actor" || command == "scale_actor") {
        const char* field = command == "move_actor" ? "position" : command == "rotate_actor" ? "rotation" : "scale";
        const char* verb = command == "move_actor" ? "Move " : command == "rotate_actor" ? "Turn " : "Scale ";
        return actor_edit(verb + text(p, "id"), [&](Value& a, std::string&) {
            a[field] = p.get(field);
            if (command == "move_actor" && sea_level_piece(a) && a[field].type == Value::Object) a[field]["y"] = 0.0;
            return true;
        });
    }
    if (command == "set_dialogue") {
        return actor_edit("Dialogue of " + text(p, "id"), [&](Value& a, std::string&) {
            a["lines"] = p.get("lines");
            return true;
        });
    }
    if (command == "set_scene") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string property = text(p, "property"), id = text(p, "id");
        if (property != "trigger" && property != "steps" && property != "native") return why = "a scene's properties are trigger, steps and native", r;
        if (property == "steps" && p.get("value").type == Value::Null) return why = "a scene keeps its steps", r;
        ok = change(*pkg, "Set " + property + " of scene " + id, [&](Value& m, std::string& w) {
            Value* s = find_by_id(m["scenes"], id);
            if (!s) return w = "no scene \"" + id + "\"", false;
            if (p.get("value").type == Value::Null) s->object.erase(property);
            else (*s)[property] = p.get("value");
            return true;
        }, r, why);
        return r;
    }
    if (command == "set_quest_step") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string property = text(p, "property"), quest = text(p, "quest");
        const double n = p.get("step").number;
        if (property == "n") return why = "the step number is not changed here", r;
        ok = change(*pkg, "Quest " + quest + " step " + std::to_string(int(n)) + ": " + property, [&](Value& m, std::string& w) {
            Value* q = find_by_id(m["quests"], quest);
            if (!q) return w = "no quest \"" + quest + "\"", false;
            for (auto& s : (*q)["steps"].array)
                if (s.get("n").type == Value::Number && s.get("n").number == n) {
                    if (p.get("value").type == Value::Null) s.object.erase(property);
                    else s[property] = p.get("value");
                    return true;
                }
            return w = "quest " + quest + " has no step " + std::to_string(int(n)), false;
        }, r, why);
        return r;
    }
    if (command == "undo" || command == "redo") {
        auto& from = command == "undo" ? undo_ : redo_;
        auto& to = command == "undo" ? redo_ : undo_;
        if (from.empty()) return why = std::string("nothing to ") + command, r;
        Step s = from.back();
        if (s.layout) {  // the quest graph's node places
            auto* lp = const_cast<Package*>(find(s.mod));
            if (!lp) return why = "the mod of this step is gone", r;
            lp->layout = command == "undo" ? s.before : s.after;
            r["mod"] = s.mod;
        } else if (!restore(s.mod, command == "undo" ? s.before : s.after, r, why))
            return r;
        from.pop_back();
        to.push_back(s);
        r["step"] = s.label;
        ok = true;
        return r;
    }
    if (command == "history") {
        r["undo"].type = Value::Array;
        r["redo"].type = Value::Array;
        for (const auto& s : undo_) r["undo"].array.push_back(Value(s.mod + ": " + s.label));
        for (const auto& s : redo_) r["redo"].array.push_back(Value(s.mod + ": " + s.label));
        ok = true;
        return r;
    }
    if (command == "validate") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        std::string problem;
        const bool valid = validate_package(pkg->mod, pkg->manifest, all_manifests(), problem) && model_files(pkg->dir, pkg->manifest, problem) && world_placements(host_, pkg->mod, pkg->manifest, pkg->manifest, true, problem);
        r["valid"] = valid;
        if (!valid) r["problem"] = problem;
        ok = true;
        return r;
    }
    if (command == "restart_and_return") {
        if (!host_) return why = "the game is not running", r;
        if (!p.get("confirm").boolean) return why = "needs \"confirm\": true (the game restarts)", r;
        // the changes that wait for a restart are in the packages: saved first
        Value saved;
        saved.type = Value::Array;
        for (const auto& pkg : packages_) {
            if (!dirty(pkg.mod)) continue;
            Value sp;
            sp["mod"] = pkg.mod, sp["confirm"] = true;
            std::string w;
            bool sok = false;
            dispatch("save_package", sp, w, sok);
            if (!sok) return why = "not restarted: " + pkg.mod + " could not be saved (" + w + ")", r;
            saved.array.push_back(Value(pkg.mod));
        }
        if (!host_->restart_and_return(why)) return r;
        r["saved"] = saved;
        r["requested"] = true;
        ok = true;
        return r;
    }
    if (command == "save_package") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        std::string problem;
        // a placement where it can't stand is saved (the work is kept) and listed as a problem (Check and export refuse it)
        std::vector<std::string> held;
        if (!validate_package(pkg->mod, pkg->manifest, all_manifests(), problem) || !model_files(pkg->dir, pkg->manifest, problem) || !world_placements(host_, pkg->mod, pkg->manifest, pkg->manifest, true, problem, &held))
            return why = "not saved: " + problem, r;
        note_held(held, r);
        const fs::path file = fs::path(pkg->dir) / "manifest.json";
        std::error_code ec;
        if (pkg->dir.empty() || !fs::is_regular_file(file, ec) || fs::is_symlink(file, ec)) return why = "the package has no manifest.json to replace", r;
        const fs::path tmp = fs::path(pkg->dir) / "manifest.json.editor-tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            f << pretty(pkg->manifest);
            if (!f.good()) return why = "cannot write the package", r;
        }
        fs::rename(tmp, file, ec);
        if (ec) {
            fs::remove(tmp, ec);
            return why = "cannot replace manifest.json", r;
        }
        pkg->saved = pkg->manifest;
        r["file"] = file.string();
        // the quest graph's node places, next to it in the package's editor folder
        if (!(pkg->layout == pkg->layout_saved) && pkg->layout.type == Value::Object) {
            const fs::path dir = fs::path(pkg->dir) / "editor";
            fs::create_directories(dir, ec);
            std::ofstream f(dir / "quest-layout.json", std::ios::binary | std::ios::trunc);
            f << pretty(pkg->layout);
            if (f.good()) {
                pkg->layout_saved = pkg->layout;
                r["layout"] = (dir / "quest-layout.json").string();
            } else
                r["note"] = "the quest graph's node places could not be written";
        }
        ok = true;
        return r;
    }
    if (command == "revert_package") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        pkg->layout = pkg->layout_saved;  // the quest graph's node places too
        if (pkg->manifest == pkg->saved) {
            r["changed"] = false;
            ok = true;
            return r;
        }
        undo_.push_back({pkg->mod, "Revert to the saved package", pkg->manifest, pkg->saved});
        redo_.clear();
        ok = restore(pkg->mod, pkg->saved, r, why);
        return r;
    }
    if (command == "reload_room") {
        if (!host_) return why = "the game is not running", r;
        if (p.get("room").type != Value::Null) {
            const Value& room = p.get("room");
            if (room.type != Value::Number || room.number < 0 || room.number > 63 || std::floor(room.number) != room.number) return why = "room is 0..63", r;
            const auto open_manifest = [this](const std::string& mod) -> const Value* {
                const Package* pkg = find(mod);
                return pkg ? &pkg->manifest : nullptr;
            };
            if (!host_->reload_room_live(text(p, "stage"), unsigned(room.number), open_manifest, r, why)) return r;
            r["requested"] = true;
            r["note"] = "the room is swapped in at the game's next steps; read_state's live_rooms (and the log) say how it went";
            ok = true;
            return r;
        }
        if (host_->busy(why) || !host_->reload_room(why)) return r;
        r["requested"] = true;
        ok = true;
        return r;
    }
    if (command == "live_rooms") {
        if (!host_) return why = "the game is not running", r;
        if (p.get("on").type == Value::Bool && !host_->set_live_rooms(p.get("on").boolean, why)) return r;
        r = host_->live_rooms();
        if (r.type != Value::Object) r = Value(), r["watch"] = false;
        ok = true;
        return r;
    }
    if (command == "list_locations") {
        r.type = Value::Array;
        for (const auto& l : locations())
            if (p.get("group").type != Value::String || p.get("group").text == l.group) r.array.push_back(location_value(l));
        ok = true;
        return r;
    }
    if (command == "warp" || command == "warp_to" || command == "warp_back") {
        Location to;
        if (command == "warp") {
            to.id = "manual";
            to.stage = text(p, "stage");
            to.room = int(p.get("room").number);
            // a package's stage ("stage:<mod>/<id>") by its game name; warp_to checks it again
            if (!host_) return why = "the game is not running", r;
            if (!resolve_warp_stage(to, host_->mod_stages(), why)) return r;
            if (p.get("point").type == Value::Number) to.point = int(p.get("point").number);
            if (p.get("position").type != Value::Null) {
                read_point(p.get("position"), to.position);
                to.point = kAtPosition;
                to.angle = int(p.get("angle").number) & 0xFFFF;
            }
        } else if (command == "warp_to") {
            bool found = false;
            for (const auto& l : locations())
                if (l.id == text(p, "location")) to = l, found = true;
            if (!found) return why = "no location \"" + text(p, "location") + "\" (list_locations)", r;
        } else {
            if (!last_place_.valid) return why = "no warp yet", r;
            to.id = "back";
            to.stage = last_place_.stage;
            to.room = last_place_.room;
            to.point = kAtPosition;
            to.position = last_place_.position;
            to.angle = last_place_.angle;
        }
        to.play = p.get("play").type == Value::Bool && p.get("play").boolean;
        if (!warp_to(to, why)) {  // warp_back twice: back and forth between the two places
            // what the game is doing: when it has finished, the warp goes (a script waits and asks again)
            if (why.find("a stage change is in progress") != std::string::npos) {
                why += ": a stage is loading (a rebuild_stage, a warp or a door): retry after about 60 frames (1 second), or once read_state has no \"busy\"";
                r["retry_after_frames"] = 60;
            } else if (why.find("a cutscene or event is running") != std::string::npos) {
                why += ": wait until it ends (read_state's \"busy\"; a gate's or door's shot takes a few seconds), or end a previewed scene with stop_scene";
                r["retry_after_frames"] = 120;
            }
            return r;
        }
        r["requested"] = true;
        r["to"] = location_value(to);
        ok = true;
        return r;
    }
    if (command == "read_state") {
        r["open_mod"] = open_;
        r["dirty"] = dirty(open_);
        r["undo"] = int(undo_.size());
        r["redo"] = int(redo_.size());
        r["last_place"] = place_value(last_place_);
        if (host_) {
            r["link"] = place_value(host_->link());
            if (unsigned life = 0, max = 0; host_->link_life(life, max)) r["link"]["life"] = double(life), r["link"]["max_life"] = double(max);  // quarter hearts
            r["fly"] = host_->fly_state();
            r["test_mode"] = host_->test_mode();
            const auto loaded=host_->load_state_result();
            if(loaded.type!=Value::Null)r["state_load"]=loaded;
            std::string busy;
            if (host_->busy(busy)) r["busy"] = busy;
            if (const Value w = host_->walk_state(); w.type != Value::Null) r["walk"] = w;
            if (const Value d = host_->defeat_state(); d.type != Value::Null) r["defeat"] = d;
            if (const Value l = host_->live_rooms(); l.type != Value::Null) r["live_rooms"] = l;
            if (const Package* pkg = find(open_)) r["progress"] = progress(pkg->mod, pkg->manifest);
        }
        ok = true;
        return r;
    }
    if (command == "set_time") {
        if (!host_) return why = "the game is not running", r;
        const Value& h = p.get("hour");
        if (h.type != Value::Number || !(h.number >= 0 && h.number < 24)) return why = "hour is 0..24 (0: midnight, 12: noon; the game's night is from 18 to 6)", r;
        if (!host_->set_time(float(h.number), why)) return r;
        r["hour"] = h.number;
        ok = true;
        return r;
    }
    if (command == "press") {
        // the game's controller from MCP: buttons and the left stick held for some frames (title screen, menus, play)
        if (!host_) return why = "the game is not running", r;
        uint32_t bits = 0;
        const Value& b = p.get("buttons");
        if (b.type == Value::String) {
            uint32_t bit;
            if (!test_input::button_bit(b.string(), bit)) return why = "unknown button \"" + b.string() + "\" (" + test_input::kButtonNames + ")", r;
            bits |= bit;
        } else if (b.type == Value::Array) {
            for (const auto& n : b.array) {
                uint32_t bit;
                if (n.type != Value::String || !test_input::button_bit(n.string(), bit)) return why = "unknown button " + mods::json::dump(n) + " (" + test_input::kButtonNames + ")", r;
                bits |= bit;
            }
        } else if (b.type != Value::Null)
            return why = "buttons is a name or a list of names (" + std::string(test_input::kButtonNames) + ")", r;
        float lx = 0, ly = 0;
        if (const Value& st = p.get("stick"); st.type != Value::Null) {
            const Value &x = st.get("x"), &y = st.get("y");
            if (st.type != Value::Object || x.type != Value::Number || y.type != Value::Number || std::fabs(x.number) > 1 || std::fabs(y.number) > 1)
                return why = "stick is {x, y}, each -1..1 (y 1: up, forward from the camera)", r;
            lx = float(x.number), ly = float(y.number);
        }
        if (!bits && !lx && !ly) return why = "press needs buttons or a stick", r;
        const double frames = p.get("frames").type == Value::Number ? p.get("frames").number : 6;
        if (!(frames >= 1 && frames <= 600)) return why = "frames is 1..600 (TV frames, 60 a second)", r;
        if (!host_->press(bits, lx, ly, unsigned(frames), why)) return r;
        r["requested"] = true;
        r["frames"] = frames;
        ok = true;
        return r;
    }
    if (command == "background_game") {
        if (!host_) return why = "the game is not running", r;
        const std::string mod = p.get("mod").type == Value::String ? p.get("mod").text : open_;
        if (mod.empty()) return why = "no mod is open (open_mod, or give mod)", r;
        const double seconds = p.get("seconds").type == Value::Number ? p.get("seconds").number : 300;
        if (!(seconds >= 30 && seconds <= 3600)) return why = "seconds is 30..3600", r;
        if (!host_->background_game(mod, p.get("action").string(), p.get("claim").string(), seconds, r, why)) return r;
        ok = true;
        return r;
    }
    if (command == "test_background_game") {
        if (!host_) return why = "the game is not running", r;
        const std::string mod = p.get("mod").type == Value::String ? p.get("mod").text : open_;
        if (mod.empty()) return why = "no mod is open (open_mod, or give mod)", r;
        if (!host_->test_background(mod, r, why)) return r;
        ok = true;
        return r;
    }
    if (command == "open_view" || command == "set_view" || command == "snapshot_view" || command == "close_view") {
        auto point = [](const Value& v, WorldPoint& w) {
            if (v.get("x").type != Value::Number || v.get("y").type != Value::Number || v.get("z").type != Value::Number) return false;
            w = {float(v.get("x").number), float(v.get("y").number), float(v.get("z").number)};
            return true;
        };
        WorldPoint e, t;
        if (command == "open_view") {
            if (!point(p.get("eye"), e) || !point(p.get("target"), t)) return why = "eye and target are points {x, y, z}", r;
            const double w = p.get("w").type == Value::Number ? p.get("w").number : 1280, h = p.get("h").type == Value::Number ? p.get("h").number : 720;
            if (!(w >= 16 && w <= 3840 && h >= 16 && h <= 2160)) return why = "w is 16..3840 and h 16..2160", r;
            Value v;
            v["eye"] = p.get("eye"), v["target"] = p.get("target"), v["fovy"] = p.get("fovy").type == Value::Number ? p.get("fovy").number : 0.0;
            v["w"] = w, v["h"] = h, v["shots"] = 0;
            const int id = next_view_++;
            views_[id] = v;
            r["id"] = id;
            r["view"] = v;
            ok = true;
            return r;
        }
        const int id = int(p.get("id").number);
        auto it = views_.find(id);
        if (it == views_.end()) return why = "no view " + std::to_string(id) + " (open_view)", r;
        Value& v = it->second;
        if (command == "close_view") {
            views_.erase(it);
            ok = true;
            return r;
        }
        if (command == "set_view") {
            if (p.get("eye").type != Value::Null) {
                if (!point(p.get("eye"), e)) return why = "eye is a point {x, y, z}", r;
                v["eye"] = p.get("eye");
            }
            if (p.get("target").type != Value::Null) {
                if (!point(p.get("target"), t)) return why = "target is a point {x, y, z}", r;
                v["target"] = p.get("target");
            }
            if (p.get("fovy").type == Value::Number) v["fovy"] = p.get("fovy").number;
            r["view"] = v;
            ok = true;
            return r;
        }
        // snapshot_view
        if (!host_) return why = "the game is not running", r;
        point(v.get("eye"), e), point(v.get("target"), t);
        const std::string dir = open_.empty() ? std::string() : host_->marks_dir(open_);
        if (dir.empty()) return why = "open a mod first (the pictures go into its data folder)", r;
        const int n = int(v.get("shots").number) + 1;
        const std::string path = (fs::path(dir) / "views" / ("view-" + std::to_string(id) + "-" + std::to_string(n) + ".png")).string();
        if (!host_->snapshot(e, t, float(v.get("fovy").number), unsigned(v.get("w").number), unsigned(v.get("h").number), path, why)) return r;
        v["shots"] = n;
        r["picture"] = path;
        const Place link = host_->link();
        r["stage"] = link.stage, r["room"] = link.room;
        ok = true;
        return r;
    }
    if (command == "set_mark_checks") {
        if (!host_) return why = "the game is not running", r;
        if (p.get("after_reload").type == Value::Bool) host_->set_auto_check(p.get("after_reload").boolean);
        if (p.get("keep_minutes").type == Value::Number) {
            const double k = p.get("keep_minutes").number;
            if (!(k >= 1 && k <= 60)) return why = "keep_minutes is 1..60", r;
            host_->set_check_keep(int(k));
            mark_keep_ = int(k);
        }
        r["after_reload"] = host_->auto_check();
        r["keep_minutes"] = mark_keep_;
        ok = true;
        return r;
    }
    if (command == "add_mark" || command == "list_marks" || command == "get_mark" || command == "resolve_mark" ||
        command == "view_mark" || command == "wait_marks" || command == "check_marks" || command == "check_results" || command == "accept_mark_view") {
        const std::string mod = p.get("mod").type == Value::String ? p.get("mod").text : open_;
        if (mod.empty()) return why = "no mod is open (open_mod, or give mod)", r;
        if (!host_) return why = "the game is not running", r;
        const std::string dir = host_->marks_dir(mod);
        if (dir.empty()) return why = "no data folder for mod " + mod + " (is it installed in the mod manager?)", r;
        const Value& idv = p.get("id");
        const int id = idv.type == Value::Number ? int(idv.number) : 0;
        if ((command == "get_mark" || command == "resolve_mark" || command == "view_mark" || command == "accept_mark_view") && (idv.type != Value::Number || id < 1))
            return why = "id is a mark's number (list_marks)", r;
        r["mod"] = mod;
        if (command == "add_mark") {
            const std::string note = marks::clean_note(p.get("note").string());
            if (note.empty()) return why = "note is what should change here, one line", r;
            Value snap;
            std::string png;
            if (!host_->mark_snapshot(p.get("pending").boolean, snap, png, why)) return r;
            snap["note"] = note;
            Value stored;
            if (!marks::add(dir, snap, png, marks::now_utc(), stored, why)) return r;
            r["mark"] = stored;
            if (stored.get("picture").type == Value::String) r["mark"]["picture"] = (fs::path(dir) / stored.get("picture").text).string();
            ok = true;
            return r;
        }
        Value list;
        if (!marks::read(dir, list, why)) return r;
        // a check's results into each mark (last_check) and the summary of them
        auto merge = [&](const Value& results, int pending, int not_checked) {
            int counts[3] = {0, 0, 0};
            for (const Value& res : results.array) {
                const int mid = int(res.get("id").number);
                Value last = res;
                last.object.erase("id");
                last["time"] = marks::now_utc();
                Value stored;
                std::string fail;
                marks::set_field(dir, mid, "last_check", last, stored, fail);
                const std::string st = res.get("state").string();
                if (st == "unchanged") counts[0]++;
                else if (st == "changed") counts[1]++;
                else if (st == "open") counts[2]++;
            }
            return marks::summary(counts[0], counts[1], counts[2], pending, not_checked);
        };
        if (command == "check_marks") {
            std::vector<Value> here, elsewhere;
            const Place link = host_->link();
            std::set<int> want;
            for (const Value& v : p.get("ids").array) want.insert(int(v.number));
            int not_checked = 0;
            const bool background = p.get("background").type != Value::Bool || p.get("background").boolean;
            for (const Value& m : list.get("marks").array) {
                if (!want.empty() && !want.count(int(m.get("id").number))) continue;
                if (link.valid && m.get("stage").string() == link.stage) here.push_back(m);
                else if (background) elsewhere.push_back(m);
                else not_checked++;
            }
            if (here.empty() && elsewhere.empty() && !not_checked) return why = want.empty() ? "the mod has no marks" : "no such marks", r;
            const std::string stamp = marks::now_utc();
            std::string folder = stamp;
            for (char& ch : folder)
                if (ch == ':') ch = '-';
            Value out;
            if (!host_->check_marks(mod, dir, (fs::path(dir) / "checks" / folder).string(), here, elsewhere, out, why)) return r;
            const int pending = out.get("job").type == Value::String ? int(elsewhere.size()) : 0;
            if (!pending) not_checked += int(elsewhere.size());
            r["results"] = out.get("results");
            r["summary"] = merge(out.get("results"), 0, not_checked);
            if (pending) {
                r["job"] = out.get("job");
                r["background"] = pending;
                r["summary"] = r.get("summary").string() + "; " + std::to_string(pending) + " in the background game (check_results with this job)";
            }
            if (out.get("background_failed").type == Value::String) r["background_failed"] = out.get("background_failed");
            ok = true;
            return r;
        }
        if (command == "check_results") {
            const std::string job = p.get("job").string();
            if (job.empty()) return why = "job is check_marks's \"job\"", r;
            Value out;
            if (!host_->check_results(mod, job, out, why)) return r;
            r["done"] = out.get("done");
            if (!out.get("done").boolean) {
                r["running"] = out.get("running");
                if (out.get("note").type == Value::String) r["note"] = out.get("note");
                ok = true;
                return r;
            }
            r["results"] = out.get("results");
            int failed = 0, checked = 0;
            for (const Value& res : out.get("results").array) (res.get("state").string() == "failed" ? failed : checked)++;
            r["summary"] = merge(out.get("results"), checked, failed);
            ok = true;
            return r;
        }
        if (command == "accept_mark_view") {
            const Value* m = marks::find(list, id);
            if (!m) return why = "mod " + mod + " has no mark " + std::to_string(id), r;
            const std::string now = m->get("last_check").get("now").string();
            std::error_code ec;
            if (now.empty() || !fs::exists(now, ec)) return why = "mark " + std::to_string(id) + " has no check picture yet: check_marks first", r;
            const std::string name = "mark-" + std::to_string(id) + "-accepted.png";
            fs::copy_file(now, fs::path(dir) / name, fs::copy_options::overwrite_existing, ec);
            if (ec) return why = "cannot copy " + now, r;
            Value acc, stored;
            acc["picture"] = name;
            acc["time"] = marks::now_utc();
            if (!marks::set_field(dir, id, "accepted", acc, stored, why)) return r;
            r["mark"] = stored;
            ok = true;
            return r;
        }
        auto full = [&](Value m) {
            if (m.get("picture").type == Value::String) m["picture"] = (fs::path(dir) / m.get("picture").text).string();
            return m;
        };
        if (command == "list_marks" || command == "wait_marks") {
            const int after = p.get("after").type == Value::Number ? int(p.get("after").number) : 0;
            const bool open_only = p.get("open").boolean;
            Value& out = r["marks"];
            out.type = Value::Array;
            for (const Value& m : list.get("marks").array) {
                if (int(m.get("id").number) <= after || (open_only && m.get("resolved").type != Value::Null)) continue;
                Value row;
                for (const char* k : {"id", "time", "note", "stage", "room"}) row[k] = m.get(k);
                row["resolved"] = m.get("resolved").type != Value::Null;
                out.array.push_back(row);
            }
            r["folder"] = dir;
            ok = true;
            return r;
        }
        const Value* m = marks::find(list, id);
        if (!m) return why = "mod " + mod + " has no mark " + std::to_string(id), r;
        if (command == "get_mark") {
            r["mark"] = full(*m);
            ok = true;
            return r;
        }
        if (command == "resolve_mark") {
            const std::string note = marks::clean_note(p.get("note").string());
            if (note.empty()) return why = "note says what was done, one line", r;
            Value stored;
            if (!marks::resolve(dir, id, note, marks::now_utc(), stored, why)) return r;
            r["mark"] = full(stored);
            ok = true;
            return r;
        }
        // view_mark: the camera as it was, on the mark's stage
        const Value& cam = m->get("camera");
        auto point = [](const Value& v, WorldPoint& w) {
            if (v.get("x").type != Value::Number || v.get("y").type != Value::Number || v.get("z").type != Value::Number) return false;
            w = {float(v.get("x").number), float(v.get("y").number), float(v.get("z").number)};
            return true;
        };
        WorldPoint eye, target;
        if (!point(cam.get("eye"), eye) || !point(cam.get("target"), target)) return why = "mark " + std::to_string(id) + " has no camera view", r;
        const Place here = host_->link();
        const std::string stage = m->get("stage").string();
        if (!here.valid || here.stage != stage)
            return why = "the mark is on stage " + stage + " (room " + std::to_string(int(m->get("room").number)) + "); Link is on " +
                         (here.valid ? here.stage : std::string("no stage")) + ": warp there first", r;
        if (!host_->view(eye, target, float(cam.get("fovy").number), why)) return r;
        r["mark"] = full(*m);
        r["next"] = "screenshot shows the view; read_state's fly camera says where it is";
        ok = true;
        return r;
    }
    if (command == "touch") {
        constexpr double kPadW = 854, kPadH = 480;  // the GamePad picture (its screen), as screenshot gives it
        // a tap on the GamePad's screen from MCP, at a point of the GamePad screenshot (854 x 480)
        if (!host_) return why = "the game is not running", r;
        const Value &x = p.get("x"), &y = p.get("y");
        if (x.type != Value::Number || y.type != Value::Number || !(x.number >= 0 && x.number <= kPadW) || !(y.number >= 0 && y.number <= kPadH))
            return why = "x is 0..854 and y 0..480: a point of the GamePad picture (screenshot with screen gamepad)", r;
        const double frames = p.get("frames").type == Value::Number ? p.get("frames").number : 6;
        if (!(frames >= 1 && frames <= 600)) return why = "frames is 1..600 (TV frames, 60 a second)", r;
        if (!host_->touch(float(x.number / kPadW), float(y.number / kPadH), unsigned(frames), why)) return r;
        r["requested"] = true;
        r["frames"] = frames;
        ok = true;
        return r;
    }
    if (command == "walk_to") {
        if (!host_) return why = "the game is not running", r;
        if (!host_->playing()) return why = "walk_to plays Link: start playing first (play, or warp with play: true)", r;
        WorldPoint to;
        {
            const Value& v = p.get("position");
            const Value &x = v.get("x"), &y = v.get("y"), &z = v.get("z");
            if (v.type != Value::Object || x.type != Value::Number || y.type != Value::Number || z.type != Value::Number) return why = "position is {x, y, z}", r;
            to = {float(x.number), float(y.number), float(z.number)};
        }
        const double within = p.get("within").type == Value::Number ? p.get("within").number : 60;
        const double seconds = p.get("seconds").type == Value::Number ? p.get("seconds").number : 20;
        if (!(within >= 20 && within <= 2000)) return why = "within is 20..2000 units", r;
        if (!(seconds >= 1 && seconds <= 120)) return why = "seconds is 1..120", r;
        if (!host_->walk_to(to, float(within), unsigned(seconds * 60), why)) return r;
        r["requested"] = true;
        r["next"] = "read_state: its \"walk\" says walking, arrived or stopped (and why)";
        ok = true;
        return r;
    }
    if (command == "defeat_enemies") {
        if (!host_) return why = "the game is not running", r;
        const double radius = p.get("radius").type == Value::Number ? p.get("radius").number : 0;
        if (!(radius >= 0 && radius <= 100000)) return why = "radius is 0..100000 units (0: Link's whole room)", r;
        const std::string how = p.get("how").string("defeat");
        if (how != "defeat" && how != "remove") return why = "how is defeat (the game's own death: drops, death switch, the room's enemies-dead check) or remove (deleted only)", r;
        unsigned count = 0;
        if (!host_->defeat_enemies(float(radius), how == "remove", count, why)) return r;
        r["enemies"] = int(count);
        r["how"] = how;
        if (!count) r["note"] = "no enemy in Link's room" + std::string(radius > 0 ? " within that radius" : "");
        else if (how == "defeat") r["next"] = "read_state: its \"defeat\" says striking, done or stopped (each dies the light arrow's death, about 3 s)";
        ok = true;
        return r;
    }
    if (command == "give_item") {
        if (!host_) return why = "the game is not running", r;
        std::string name = text(p, "item");
        if (name == "heart_piece") name = "piece_of_heart";
        uint8_t number = 0;
        if (name == "small_key") number = 0x15;
        else if (const auto* g = ::mod_stages::game_item(name)) number = g->number;
        if (!number) return why = "unknown item \"" + name + "\" (small_key, " + ::mod_stages::game_item_names() + ")", r;
        if (!host_->give_item(number, why)) return r;
        r["given"] = name;
        ok = true;
        return r;
    }
    if (command == "fly_camera") {
        if (!host_) return why = "the game is not running", r;
        const bool on = p.get("on").boolean;
        if (on && host_->busy(why)) return r;
        if (!host_->fly(on, p.get("place_link").boolean, why)) return r;
        r["requested"] = true;
        ok = true;
        return r;
    }
    if (command == "test_mode") {
        if (!host_) return why = "the game is not running", r;
        if (!host_->set_test_mode(p.get("on").boolean, why)) return r;
        r["test_mode"] = p.get("on").boolean;
        ok = true;
        return r;
    }
    if (command == "reset_quest" || command == "save_state" || command == "load_state") {
        if (!host_) return why = "the game is not running", r;
        if (!host_->test_mode()) return why = command + " works in test mode only (test_mode on)", r;
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const auto own = mod_records(pkg->mod, pkg->manifest);
        if (command == "reset_quest") {
            std::vector<Record> shared;
            for (const auto& other : packages_)
                if (other.mod != pkg->mod)
                    for (const auto& rec : mod_records(other.mod, other.manifest)) shared.push_back(rec);
            unsigned erased = 0;
            if (!host_->reset_records(pkg->mod, own, shared, erased, why)) return r;
            r["requested"] = true;
            ok = true;
            return r;
        }
        const int slot = int(p.get("slot").number);
        if (slot < 1 || slot > kTestSlots) return why = "test slots are 1.." + std::to_string(kTestSlots), r;
        const auto&kind=p.get("kind");
        if(kind.type!=Value::Null&&(kind.type!=Value::String||(kind.string()!="portable"&&kind.string()!="full")))return why="kind must be portable or full",r;
        if (!host_->test_state_format(command == "save_state", slot, pkg->mod, own, kind.string()=="full", why)) return r;
        r["requested"] = true;
        r["slot"] = slot;
        if(command=="load_state"){
            const auto loaded=host_->load_state_result();
            if(loaded.type!=Value::Null)r["state_load"]=loaded;
        }
        ok = true;
        return r;
    }
    if (command == "command_log") {
        const size_t count = p.get("count").type == Value::Number ? size_t(std::clamp(p.get("count").number, 1.0, double(kLogSize))) : 20;
        r.type = Value::Array;
        for (size_t i = log_.size() > count ? log_.size() - count : 0; i < log_.size(); i++) {
            Value v;
            v["seq"] = double(log_[i].seq);
            v["command"] = log_[i].command;
            v["params"] = log_[i].params;
            v["result"] = log_[i].result;
            if (!log_[i].source.empty()) v["source"] = log_[i].source;
            r.array.push_back(v);
        }
        ok = true;
        return r;
    }
    bool handled = false;
    r = dispatch_build(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_scene(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_game_objects(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_quest(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_story(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_route(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_paths(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_water(command, p, why, ok, handled);
    if (handled) return r;
    r = dispatch_stages(command, p, why, ok, handled);
    if (handled) return r;
    why = "command \"" + command + "\" is not implemented";
    return r;
}

}  // namespace editor
