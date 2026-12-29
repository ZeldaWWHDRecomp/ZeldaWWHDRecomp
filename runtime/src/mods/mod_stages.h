// SPDX-License-Identifier: MPL-2.0
// Mod stages in the running game (docs/mod-stages.md; the manifest, names and recipe are mod_stages_manifest.h).
//
// At start-up a package's stages are built (tools/story_mods/stage_builder.py) from the player's own game
// files into the player's stage cache (<manager>/Data/.mod-stages/<name>; in the background while the game
// starts, see declare), or reused from it when nothing changed (each room by itself: the builder's room cache), and
// the game's file reads of Stage/<name>_Stage.szs and Stage/<name>_Room<n>.szs are served from
// there (hle/fs.cpp). A stage the player's files can't make is left out with a line in the log; the rest of
// the package works.
//
// While the game runs (hooks_mod_stages.txt):
//   - an entry's box in a room of the game takes Link into the stage (the game's own stage change);
//   - the stage's music and scene sound banks are those of its music_like stage (spotNameToId);
//   - saving in the stage stores the stage's entrance, a place of the game, in the save file
//     (setGameStartStage), so the file loads with or without the package; the mod save area (story_store)
//     keeps where in the stage the save was made, and loading that Quest Log while the package is
//     installed continues there (gameStart);
//   - a game assertion is logged with the stage.
// Save states made in a mod stage are refused when the package that makes it is not installed.
#pragma once
#include "story_world_manifest.h"
#include <functional>
#include <cstdint>
#include <string>
#include <vector>

#include <memory>
#include "mod_stages_corner.h"
#include "mod_json.h"
#include "mod_stages_files.h"
#include "mod_stages_manifest.h"

struct Cpu;

namespace mod_stages {

// A package's stages: checked, named, built (or taken from the cache) and served. Throws with a player-facing
// reason when the manifest's "stages" section is invalid; a stage the player's files can't make is logged and
// left out. game_dir: the player's game folder; python and tool: the builder.
// A stage the stage cache can't give (the package is new or changed) is registered at once and built in the
// background while the game starts (WWHD_MOD_STAGES_SYNC=1: before, as it was): the overlay shows how far the
// build is ("Building <package>: room 5 of 14"), and a read of its files waits until they are written. A stage
// the builder then fails on is left out (logged, and said over the game).
void declare(const std::string& mod, const Value& manifest, const std::string& package_dir, const std::string& data_dir,
             const std::vector<std::string>& python, const std::string& tool, const std::string& game_dir);
// Before the packages load (guest_mods init, while code mods compile): a package's stages that the stage cache
// can't give start building in the background, so its declare finds them built or nearly. Nothing is registered.
void prebuild(const std::string& mod, const Value& manifest, const std::string& package_dir, const std::string& data_dir,
              const std::vector<std::string>& python, const std::string& tool, const std::string& game_dir);
bool declared();  // any stage was built this session

// The editor's rebuild: a package's stages (or the one with id `only`) built again from its manifest (unsaved
// changes included) and its files; each takes effect on the game thread at the next logic pass. When Link is in one,
// its changed rooms are swapped in where he stands (live rooms, below) while its Stage archive is the same; when that
// changed too the editor loads the stage again where he stands (stage_changed). swap_rooms: the changed rooms are
// swapped in all the same (the live rooms' own rebuilds). Any thread except the game's (it runs the builder).
struct BuildResult {
    std::string id, name, error;
    bool ok = false;
    unsigned rooms = 0;
    std::vector<std::string> notes;  // the builder's remarks (a spawn moved onto the floor, ...)
    bool stage_changed = false;           // its Stage archive differs from the one it replaces
    std::vector<unsigned> rooms_changed;  // the rooms whose archives differ
};
std::vector<BuildResult> rebuild(const std::string& mod, const Value& manifest, const std::string& package_dir, const std::string& data_dir,
                                 const std::string& game_dir, const std::string& only = {}, bool swap_rooms = false);

// ---- live rooms (mod_stages_live.cpp, mod_stages_live.h; docs/mod-stages.md "Live rooms") ----
// A built stage's source: its package, and the package files it is built from (the manifest, the rooms' ground models
// and pictures). False when `name` (a game name) is no built stage.
struct LiveSource {
    std::string mod, id, name, package_dir;
    std::vector<std::string> inputs;
};
bool live_source(const std::string& name, LiveSource& out);
// Game thread: the stay room's room list made again with the game's loadRoom (a deleted room comes back); `listed`:
// whether `room` is in it. room_listed: only the answer.
void load_rooms_again(Cpu* c, unsigned room, bool& listed);
bool room_listed(Cpu* c, unsigned room);
namespace live {
// The file watch (the editor turns it on and off with its test mode): while Link is in a mod stage, a change of the
// files it is built from rebuilds it in the background and swaps its changed rooms in where he is.
void set_watch(bool on);
bool watching();
// A room of the mod stage `stage` (a game name; Link must be in it) swapped in: the game part's queue (any thread);
// `why` goes into the log. False with a reason when it can't be.
bool queue(const std::string& stage, unsigned room, const std::string& why);
// The editor's reload_room with a room: the stage built again from `manifest` (the package's on disk when null)
// and that room swapped in whether or not its archive changed. Any thread but the game's (it runs the builder).
// The answer: {stage, room, built_seconds, rooms_changed, stage_changed, notes}; false with a reason.
bool reload(const std::string& stage, unsigned room, const Value* manifest, Value& answer, std::string& why);
// what the live rooms did last (read_state's "live_rooms"): the watch, the swap under way, the last swap's line
Value state();
// game thread, once per logic pass (logic())
void tick(Cpu* c);
// fpcM_Execute's hook (game_hooks.cpp), before a process runs: true = it waits this step (a room being swapped: every
// actor but the room's new ones, Link and the camera wait)
void note(uint32_t proc);  // every process's execute: the highest process id so far (the actors made before a swap)
bool holding();            // a swap holds the world this step (cheap: the hook asks this first)
// (every actor made before the swap began waits: the other rooms', the stage's own as its doors, Link; the camera too)
bool holds(uint32_t proc, bool camera);
}  // namespace live


struct Info {
    std::string mod, id, name;  // the package, its stage id, the game name
    std::vector<unsigned> rooms;
    Place entrance;
    struct SpawnPoint {
        unsigned room = 0, point = 0;
        Point position;
        double angle = 0;
    };
    std::vector<SpawnPoint> spawns;
};
std::vector<Info> stages();
// the stage named `name` (a game name), or false
bool find(const std::string& name, Info& out);
// "stage:<mod>/<id>" or a game name -> the game name ("" when unknown)
std::string resolve(const std::string& reference);
// the game's stage request (dComIfGp_setNextStage's, made this step) sent to `name` (a game name) room / point instead;
// the layer, the wipe and the request stay the game's (as a stage searchlight's catch: SearchCatch)
void rewrite_next_stage(const std::string& name, unsigned room, unsigned point);
// Test mode (game thread): what the loaded Quest Log keeps of the package's save group (its stage record) is
// erased, and the working record too when Link is in one of the group's stages.
bool reset_save(const std::string& mod, const std::string& group, std::string& why);
// a switch (0..127) of the stage Link is in, which must be one of `mod`'s, on or off (the editor's set_stage_switch)
bool set_switch(const std::string& mod, unsigned no, bool on, std::string& why);
// A scene's switch step (story_scenes): a switch of the mod stage Link is in, by its manifest name or number.
bool scene_switch(const std::string& mod, const std::string& name, int number, bool on, std::string& why);
// A scene's branch step: whether that switch of the mod stage Link is in is on.
bool switch_state(const std::string& mod, const std::string& name, int number, bool& on, std::string& why);
// A stage name a save state names that can't be loaded now: a mod stage's name (by its form) that no
// installed package makes and the game files don't have.
bool missing(const std::string& stage);
// a stage this game can load: a mod stage, or one its content has (a name another game sent: online co-op's join)
bool exists(const std::string& stage);

// The stages of the player's game files a mod stage can take as its template (the stage builder's --templates:
// {stage, rooms, sky, doors}), read once; empty with `why` when the builder can't run.
Value templates(const std::string& game_dir, std::string& why);
// A kit room's materials (the stage builder's --kit-materials): {materials: [{material, textures, triangles,
// uv_min, uv_max}], main}, names and numbers only.
Value kit_materials(const std::string& game_dir, const std::string& stage, unsigned room, std::string& why);
// A room of the game or a game piece as a GLB file for Blender (tools/story_mods/export_glb.py): `what` is the
// tool's selection (--stage S --room N, or --piece ID --recipe FILE) and options; the result is the tool's summary
// {file, bytes, triangles, vertices, materials, textures, texture_names, collision_triangles, surfaces, actors,
// warnings}. The file is the player's own copy of game content: it goes to their exports folder only.
Value export_glb(const std::string& game_dir, const std::string& out, const std::vector<std::string>& what, std::string& why);
// once per game logic pass (guest_mods logic_service): the entries' boxes
void logic(Cpu* c);
// fpcM_Execute's hook (game_hooks.cpp), before a process runs: true = a door whose bars hang on a gate's switch waits this
// step, as the gate has yet to begin its opening (mod_stages_events.h gate_opening_pending)
bool door_waits_for_gate(Cpu* c, uint32_t proc);
// The "stage" action of a mod's talk or scene: Link goes into the mod's own stage `id` (room, spawn point) with
// a fade. False (and logged) when the stage isn't built or has no such spawn.
bool enter_stage(const std::string& mod, const std::string& id, unsigned room, unsigned point);
// The package's story actions (story_actors::actions) for a stage's "then": a chest opened, a darknut defeated,
// an entry or a warp taken.
void set_story_actions(std::function<bool(const std::string& mod, const std::vector<story_notebook::StoryAction>&)> run);
// daPy_lk_c::execute, before and after the game's own (climb.cpp's hook): an updraft entry lifting Link
void link_step(Cpu* c, uint32_t link, bool before);
// Current room's existing map pixels and world bounds, for read-only corner maps.
// Called on the game thread; shared pixels survive an editor rebuild.
struct CornerMap {
    uint32_t revision = 0, width = 0, height = 0;
    int floor = 1;
    float bounds[4] = {};
    std::shared_ptr<std::vector<uint8_t>> rgba;
    std::vector<CornerMarker> markers;
};
bool corner_map(CornerMap& out);
// The game's dungeon map page (hdDungeonMap_c, mod_stages_map.cpp) on a mod stage with a map: its floor buttons,
// Link's face, the boss icon and the banner are the game's own, set to the stage's floors and title. Game thread;
// false when Link is not on a mod stage with a map.
struct DungeonMapFloors {
    std::vector<int> floors;  // the floors with a button, lowest first (1..5 = 1F..5F, -1..-5 = B1..B5), at most five
    int link_floor = 1, link_room = -1;
    int boss_floor = 0;       // the boss door's floor (with the compass, 0 none)
    std::string title;
};
bool dungeon_map_floors(DungeonMapFloors& out);
// a floor's label as the game's page words it (its own text for B2..4F in the game's language, mod_stages_map_floors.h)
std::string map_floor_label(int floor);
// whether the chest with that flag of the stage Link is in is open (its working record)
bool chest_open(unsigned flag);
// The mod stage Link is in (its package and stage id; game thread): false in the game's own stages.
bool current(std::string& mod, std::string& id);
// Enemy variants for guest mods (docs/mod-stages.md): which actor of a mod stage's manifest the game's actor at `actor`
// (its fopAc_ac_c address) is, found by the stage Link is in, the actor's home room and place. Game thread. False when
// it is no actor of a mod stage's manifest (or the address is not one).
struct ActorTag {
    std::string mod, stage, id, kind, variant;  // variant: the manifest's, or the kind's default
    unsigned room = 0;
    unsigned appears_on_switch = 0xFF;  // its "appears_on_switch" (0xFF none)
    unsigned wakes_on_switch = 0xFF;    // an Armos's "wakes_on_switch"
    double leash_m = 0;                 // a Star Gyre's "leash_m" (0 none)
};
bool actor_tag(uint32_t actor, ActorTag& out);
// For an execute of the process `proc` (its execute function `execute_fn`): when it is a patrolling Bokoblin of the mod
// stage Link is in with "sight_m" (mod_stages_actors.h patrol_sight), the game's shared patrol notice distance is
// its own sight for that execute and back to the game's when this goes. Game thread.
class PatrolSight {
public:
    PatrolSight(uint32_t proc, uint32_t execute_fn);
    ~PatrolSight();
    PatrolSight(const PatrolSight&) = delete;
    PatrolSight& operator=(const PatrolSight&) = delete;
private:
    uint32_t saved_ = 0, proc_ = 0;  // proc_: traced (WWHD_PATROL_TRACE)
    int16_t action_ = -1;
    bool active_ = false;
    std::string id_;
};

// For an execute of the process `proc` (its execute function `execute_fn`): when it is a searchlight of a mod stage
// with "caught" (mod_stages_actors.h), the stage change its catch asks for at the end of the fortress's catch event (the
// jail, majroom: d_a_obj_search modeFind) goes to its "caught" place instead, when this goes. Game thread.
class SearchCatch {
public:
    SearchCatch(uint32_t proc, uint32_t execute_fn);
    ~SearchCatch();
    SearchCatch(const SearchCatch&) = delete;
    SearchCatch& operator=(const SearchCatch&) = delete;
private:
    std::string stage_, id_;
    unsigned room_ = 0, point_ = 0;
    bool active_ = false;
};

}  // namespace mod_stages
