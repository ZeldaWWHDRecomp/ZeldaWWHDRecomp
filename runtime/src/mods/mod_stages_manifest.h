// SPDX-License-Identifier: MPL-2.0
// Mod stages: the manifest's "stages" section (docs/mod-stages.md), the stage names the port gives them and
// the recipe the stage builder (tools/story_mods/stage_builder.py) builds a stage from. Pure code, unit-tested
// in runtime/tools/mod_stages_test.cpp; the running game's side is mod_stages.h.
//
// A mod stage is a stage of its own name that the game loads through its own stage code. The package names
// it by its id; the port gives it a seven-character game name ("Z" and six letters or digits from the
// package and stage ids), which the package never sees. Its rooms are the package's ground models drawn with
// the materials of a room of the template stage (the "kit"), its lighting, camera and door models are the
// template's, and the game's save file only ever stores the stage's entrance, a place of the game.
#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "mod_json.h"
#include "mod_stages_actors.h"
#include "enemy_overrides.h"
#include "mod_stages_moving.h"
#include "mod_stages_decor.h"
#include "mod_stages_drops.h"
#include "room_actor_budget.h"
#include "story_world_manifest.h"
#include "mod_stages_events.h"
#include "mod_stages_water.h"
#include "mod_stages_cameras.h"
#include "mod_stages_surfaces.h"
#include "picture_packer.h"

namespace mod_stages {

using mods::json::Value;

inline constexpr unsigned kMaxPointLights = 16;  // a room's point_lights (the game holds 200 point lights; a lantern takes one)
inline constexpr unsigned kMaxTextures = 8;  // texture overrides per room (stage_builder.py MAX_TEXTURES)
inline constexpr unsigned kMaxExtraMaterials = 64;  // extra materials per room (stage_builder.py MAX_EXTRA_MATERIALS; Nintendo's most: 57)
inline constexpr unsigned kMaxMappedMaterials = 64;  // a room's "materials" map (stage_builder.py takes any number; Nintendo's fullest room: 57 materials)
inline constexpr unsigned kMaxExtraPictures = 64;   // distinct pictures of a room's extra materials (MAX_EXTRA_PICTURES)
inline constexpr unsigned kMaxBlended = 30;         // extra materials drawn blended (MAX_BLENDED; Windfall's 30)
inline constexpr unsigned kMaxMoving = 8;           // extra materials moving like another kit material (MAX_MOVING; Nintendo's most: 8)
inline constexpr unsigned kMaxExtraTextures = 4;   // textures one extra material gives pictures (MAX_EXTRA_TEXTURES)
inline constexpr unsigned kMaxScrolling = 8;       // extra materials with a scroll of their own (MAX_SCROLLING; Nintendo's most: 8)
inline constexpr unsigned kMaxStagesPerMod = 4, kMaxRooms = 16, kMaxSpawns = 8, kMaxExits = 8, kMaxDoors = 16, kMaxEntries = 4, kMaxWarps = 4,
                          kMaxChests = 32;
// the dungeon switches doors are given, from the top down (a package's own switch numbers stay below)
inline constexpr unsigned kFirstDoorSwitch = 0x7F, kOwnSwitches = 0x40;
inline constexpr double kMaxCoordinate = 100000;  // room coordinates (game units)
inline constexpr double kMaxWorld = 350000;       // entry positions in the game's rooms (the sea is large)

struct Point {
    double x = 0, y = 0, z = 0;
    bool operator==(const Point&) const = default;
};
// A place: a stage, room and spawn point. In a manifest, "stage" is a stage of the game, "stage:<id>" one of
// the package's stages, or left out for the stage it is written in.
struct Place {
    std::string stage;   // a game stage name, or (own == true) the package's stage id
    bool own = false;
    unsigned room = 0, point = 0;
    bool operator==(const Place&) const = default;
};
struct Spawn {
    unsigned point = 0;
    Point position;
    double angle = 0;          // degrees about the vertical axis (0: towards +z, 90: towards +x)
    // "stand", "fall" (he drops in from above) or "door": he comes through door `door` of the stage (its index) out
    // of this room into the room on its other side, as the game's dungeon rooms are entered (spawn mode 6, the stage
    // event SHUTTER_START: the door opens, he dashes a step through, it closes behind him). The game finds the door
    // within 10 units of the spawn, so parse puts a door spawn in the doorway, facing the other room.
    std::string start = "stand";
    int door = -1;
    bool operator==(const Spawn&) const = default;
};
struct Exit {
    std::string id;
    Point min, max;  // the box: floor triangles inside it take this exit
    Place to;
    bool operator==(const Exit&) const = default;
};
// An actor of the game placed in a room of the stage (mod_stages_actors.h: the kinds a stage may hold). A
// chest's flag (which of the stage's 32 chest bits it uses) is given by parse, in the order chests are declared.
struct RoomActor {
    std::string id, actor, variant, item;
    std::string drops;  // what a pot or another thing that breaks holds (mod_stages_drops.h; "" nothing)
    Point position;
    Point size;  // lava: the area of its surface (x and z, game units)
    double angle = 0;
    double scale = 1;   // a large tree's size (0.5 to 1.5)
    unsigned flag = 0;  // a chest's flag (0..31)
    // "time": "day" or "night": there only by day (6:00 to 18:00) or by night, the game's layers 0 and 1 (its stages'
    // ACT0 / ACT1: dComIfG_play_c::getLayerNo picks one as the stage loads); "" always (ACTR)
    std::string time;
    GateFields gate;    // a gate's switch and camera shot (mod_stages_events.h)
    std::string then;   // story actions (JSON) when the chest is opened or the enemy defeated ("" none)
    enemy_overrides::Override overrides;  // an enemy's "health" and "speed" over the game's own
    unsigned defeat_switch = 0;  // an enemy with "then": the stage switch its defeat sets (given by parse)
    PuzzleFields puzzle;         // the puzzle kit's fields (mod_stages_puzzle.h), a chest's opening rule
    MovingFields moving;         // a moving platform's or trap's fields (mod_stages_moving.h)
    DecorFields decor;           // a decoration's or ambient effect's fields (mod_stages_decor.h)
    Place caught;                // a searchlight's "caught": where its catch sends Link (puzzle.caught says it has one)
    bool operator==(const RoomActor&) const = default;
};
// A light (docs/mod-stages.md "Light"): a row of a game stage's light ("stage", "room") and/or palette fields
// that replace that row's (stage_builder.py PALE_COLOURS / PALE_FOG): colours "#rrggbb", fog distances in metres.
struct Light {
    std::string stage;  // a stage of the game whose light row it takes ("" the stage's own light)
    int room = -1;      // that light's room (-1: the stage light's room, or the room's own row)
    std::map<std::string, std::string> colours;  // actor_ambient, actor_light, ambient, light_colour, fog_colour, water_colour -> "#rrggbb"
    std::optional<double> fog_near, fog_far;     // metres
    // the room's light vector (the room file's LGTV, stage_builder.py light_vector): where its main light comes from (game
    // units), its power (0..10; Nintendo's 0.8 to 1), two more floats (0..10), a tint and a flicker (0..255)
    std::optional<std::array<double, 3>> from;
    std::optional<double> power;
    std::optional<std::array<double, 2>> hd;
    std::string tint;
    std::optional<unsigned> flicker;
    bool vector() const { return from || power || hd || !tint.empty() || flicker; }
    bool empty() const { return stage.empty() && room < 0 && colours.empty() && !fog_near && !fog_far && !vector(); }
    bool fields() const { return !colours.empty() || fog_near || fog_far; }
    bool operator==(const Light&) const = default;
};
inline constexpr unsigned kMaxLights = 16, kMaxLightStages = 4;  // stage_builder.py MAX_LIGHTS, MAX_LIGHT_STAGES
inline constexpr double kFogNear[2] = {-500, 5000}, kFogFar[2] = {1, 10000};  // metres (stage_builder.py FOG_NEAR, FOG_FAR)

struct Room {
    unsigned room = 0, kit = 0;
    std::string kit_stage;  // the kit room's stage ("" the template)
    bool kit_ground = false;  // "ground": "kit": the kit room's own models and collision
    std::string ground;    // the package's GLB (a path in the package)
    std::string material;  // the kit material the ground is drawn with ("" the kit's first)
    std::map<std::string, std::string> materials;  // GLB material name -> kit material
    std::map<std::string, Surface> surfaces;       // GLB material name -> the game's collision attributes (mod_stages_surfaces.h)
    std::map<std::string, std::string> textures;   // kit texture name -> the package's PNG that replaces its picture
    // "extra_materials": new materials of the room, each a copy of a kit material ("from") sampling package PNGs in
    // place of some of its kit textures (stage_builder.py extra_materials)
    struct ExtraMaterial {
        std::string from;
        std::map<std::string, std::string> textures;  // kit texture the copy samples -> the package's PNG
        // "scroll": its picture moves on its own (stage_builder.py check_scroll): u, v repeats a second (-10..10), and a
        // wobble of up to one repeat on each axis with a period in seconds (0.5..20); scrolls() when it is given
        double scroll_u = 0, scroll_v = 0, wobble_u = 0, wobble_v = 0, wobble_seconds = 0;
        bool scroll = false;
        std::string blend;       // "alpha" or "add": drawn blended over what is behind ("" as its kit material)
        std::string moves_like;  // a kit material whose texture animation the copy plays ("" its own kit material's)
        bool with_water = false; // "with_water": part of the room's moving water: drawn by the model the port moves with it
        bool operator==(const ExtraMaterial&) const = default;
    };
    std::map<std::string, ExtraMaterial> extra_materials;
    // the room's pictures stored packed, as the game's own (docs/mod-stages.md, "Packed pictures"): all of them, or these files
    bool pack_all = false;
    std::set<std::string> packed;
    // "point_lights": coloured lights the port places in the room (mod_stages_lights.h): the game's point lights, as a
    // lantern's or a torch's, lighting the room's model and the actors near them
    struct PointLight {
        std::string id;
        Point position;
        std::array<uint8_t, 3> colour{255, 200, 120};
        double intensity = 1, radius_m = 6, flicker = 0;
        bool night_only = false;
        bool operator==(const PointLight&) const = default;
    };
    std::vector<PointLight> point_lights;
    bool packs(const std::string& png) const { return pack_all || packed.count(png) > 0; }
    std::vector<Spawn> spawns;
    std::vector<Exit> exits;
    std::vector<RoomActor> actors;
    int floor = 1;  // the map's floor: 1 (1F) and up, -1 (B1) and down
    std::string map_image;   // "map_image": the package's own picture of the room for the dungeon map ("" generated)
    std::string light_name;  // "light": one of the stage's named lights ("" none)
    Light light;             // "light": a light of its own (empty: light_name's, or the stage's)
    WaterFields water;       // "water": its water's level on a switch (mod_stages_water.h; given false: none)
    std::vector<CameraZone> cameras;  // "cameras": floor boxes where the camera takes a set-up of its own (mod_stages_cameras.h)
    bool operator==(const Room&) const = default;
};
struct Door {
    Point position;
    double angle = 0;
    unsigned a = 0, b = 0;  // the rooms on its two sides (a door in one room: both the same)
    std::string lock = "none";  // none, small_key, boss, shutter, enemies or sealed
    unsigned switch_no = 0xFF;  // the switch a locked door keeps unlocked (given by parse) or a shutter opens on
    SwitchRef shutter;          // a shutter's switch, as the manifest names it
    SwitchRef back;             // "back_switch": bars on room b's side until this switch is on
    bool operator==(const Door&) const = default;
};
// An entry: a box in a room of the game that takes Link into this stage (the stage's way in).
struct Entry {
    std::string id, stage;
    unsigned room = 0;
    Point position, size;  // the box: its centre bottom and full size
    unsigned to_room = 0, to_point = 0;
    // "walk": the fade as he steps in; "updraft": the wind lifts him first; "hole": the box is the shaft under an
    // opening Link falls into (as into the game's holes into caves), and he arrives falling (a "fall" spawn)
    std::string style = "walk";
    double height = 1500;        // an updraft's lift (units) before the stage takes over
    std::string then;            // story actions (JSON) when Link takes it ("" none)
    bool operator==(const Entry&) const = default;
};
// A return warp: a box in a room of the stage that takes Link to a place (by default the stage's entrance)
// with the game's warp light.
struct Warp {
    std::string id;
    unsigned room = 0;
    Point position, size;
    Place to;  // the entrance when "to" is left out
    std::string after;    // a chest of the stage (its id) that must be open first ("" always open)
    int after_flag = -1;  // that chest's flag
    std::string then;     // story actions (JSON) when Link takes it ("" none)
    bool operator==(const Warp&) const = default;
};
// A checkpoint ("checkpoints"): a box in a room; Link standing in it makes its place where he comes back after a fall
// (the game's restart: dSv_restart_c::setRoom, as its doors and his own arrival set it)
struct Checkpoint {
    std::string id;
    unsigned room = 0;
    Point position, size;  // the box (its position the centre of its floor): also where he comes back, facing angle
    double angle = 0;
    bool operator==(const Checkpoint&) const = default;
};
inline constexpr size_t kMaxCheckpoints = 32;
struct Stage {
    std::string id, template_stage, kind = "cave", music_like;
    bool search_events = false;  // "search_events": the fortress's searchlight catch events in its list (wwhd_search_find)
    // the switches the package's mod lamps in this stage read ("searchlight" "stops_on": {"switch"}; mod_searchlight.h), with
    // the lamp's id: Check counts them as read, and as waiting for a setter
    std::vector<std::pair<std::string, std::string>> lamp_stops;
    // the switches the package's moving models in this stage read ("switch_move": its switch and off_switch), with the
    // model's id
    std::vector<std::pair<std::string, std::string>> model_switches;
    std::string light_stage;  // "light": a stage of the game whose light, sky colours and clock the stage takes ("" the template's)
    unsigned light_room = 0;  // ... as that stage's room light_room has them
    Light light_fields;       // the stage light's colour and fog fields (every room without a light of its own)
    std::map<std::string, Light> lights;  // "lights": named lights rooms share by name (a family of rooms)
    std::string shaders;  // a code-free shader template (.wwht) in the package: setup prepares its render states
    std::string save_group;  // stages of one group share their save record and dungeon switches (default: the id)
    Place entrance;
    std::vector<Room> rooms;
    std::vector<Door> doors;
    std::vector<std::pair<unsigned, unsigned>> joins;  // rooms joined by an open passage (no door)
    std::vector<Entry> entries;
    std::vector<Warp> warps;
    std::vector<Checkpoint> checkpoints;
    bool keys = false;  // the key counter shows (a small-key door or a small key in the stage)
    bool map = false;   // the stage has a dungeon map (the map screen's dungeon view, drawn by the port)
    std::string map_title;  // its title on the map screen ("" none)
    std::map<std::string, unsigned> pinned_switches;  // "switches": names given a number of their own
    std::map<std::string, unsigned> switches;         // every switch name of its save group and its number (given by parse)
    bool operator==(const Stage&) const = default;
};

// The rooms the game loads with `room`: it, and those behind its doors and joins (their actors all run)
inline std::vector<unsigned> loaded_rooms(const Stage& s, unsigned room) {
    std::set<unsigned> out{room};
    for (const auto& d : s.doors) {
        if (d.a == room) out.insert(d.b);
        if (d.b == room) out.insert(d.a);
    }
    for (const auto& [a, b] : s.joins) {
        if (a == room) out.insert(b);
        if (b == room) out.insert(a);
    }
    return {out.begin(), out.end()};
}
// What one placed actor takes of the game's shared heaps and tables (room_actor_budget.h Cost): its kind's, a decoration's
// by its variant, the rising stairs' by their steps, fireflies' by their count
inline room_budget::Cost shared_cost(const RoomActor& a, unsigned& times) {
    times = 1;
    if (a.actor == "rising_stairs") return times = a.gate.tall ? 31 : 15, room_budget::kStairStep;
    if (a.actor == "ambient" && a.variant == "fireflies") times = std::max(1u, a.decor.count);
    return decor_kind(a.actor) ? room_budget::decoration_cost(a.variant) : room_budget::cost(a.actor);
}
// The rooms loaded together with each room, against the game's shared heaps and tables: the first that is over, as a
// refusal ("" when all fit). SDK v3 actors of the stage's rooms are kept by the runtime's own budget (mod_actor_budget.h).
inline std::string loaded_actor_problem(const Stage& s) {
    for (const auto& here : s.rooms) {
        room_budget::Shared shared;
        std::string list;
        for (const unsigned number : loaded_rooms(s, here.room))
            for (const auto& r : s.rooms)
                if (r.room == number) {
                    for (const auto& a : r.actors) {
                        unsigned times = 1;
                        const auto c = shared_cost(a, times);
                        shared.add(c, times);
                    }
                    list += (list.empty() ? "" : ", ") + std::to_string(number);
                }
        if (const auto over = shared.over(); !over.empty())
            return "room " + std::to_string(here.room) + ": the game runs the actors of every room loaded with it (rooms " + list +
                   ") and they would need more than it has: " + over +
                   ". The game crashes when its actor heap is full and leaves out what its tables can't hold. Give the room fewer doors and "
                   "joins, or it and its neighbours fewer actors (docs/mod-stages.md \"How many actors a room holds\")";
    }
    return {};
}

namespace detail {
inline bool keys(const Value& v, std::initializer_list<const char*> allowed) {
    if (v.type != Value::Object) return false;
    for (const auto& [key, value] : v.object)
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* a) { return key == a; })) return false;
    return true;
}
inline bool integer(const Value& v, double lo, double hi, unsigned& out) {
    if (v.type != Value::Number || !std::isfinite(v.number) || v.number < lo || v.number > hi || std::floor(v.number) != v.number) return false;
    out = unsigned(v.number);
    return true;
}
inline bool number(const Value& v, double lo, double hi, double& out) {
    if (v.type != Value::Number || !std::isfinite(v.number) || v.number < lo || v.number > hi) return false;
    out = v.number;
    return true;
}
inline bool point(const Value& v, double limit, Point& p) {
    return keys(v, {"x", "y", "z"}) && number(v.get("x"), -limit, limit, p.x) && number(v.get("y"), -limit, limit, p.y) &&
           number(v.get("z"), -limit, limit, p.z);
}
inline bool id(const Value& v) {
    if (v.type != Value::String || v.text.empty() || v.text.size() > 32) return false;
    return std::all_of(v.text.begin(), v.text.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; });
}
// why `v` is not an id, for the message of `what` ("an actor", "a warp"): the rule it breaks, by name
inline std::string id_problem(const std::string& what, const Value& v) {
    const std::string rule = "lowercase letters, digits, - _ . (1 to 32)";
    if (v.type == Value::Null) return what + " needs an \"id\" (" + rule + ")";
    if (v.type != Value::String) return what + "'s \"id\" is text (" + rule + ")";
    const bool upper = std::any_of(v.text.begin(), v.text.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
    std::string lower = v.text;
    for (char& c : lower) c = (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    return what + " id \"" + v.text + "\": " + rule + (upper ? "; uppercase letters aren't allowed (\"" + lower + "\" is)" : std::string());
}
// the first key of `v` that isn't one of `allowed`, for a message
inline std::string unknown_key(const Value& v, std::initializer_list<const char*> allowed) {
    if (v.type != Value::Object) return "is not an object";
    for (const auto& [key, value] : v.object)
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* a) { return key == a; })) return "unknown field \"" + key + "\"";
    return "invalid";
}
}  // namespace detail

// A stage name of the game: 1..7 letters, digits or underscores (the game copies names into 8 bytes).
inline bool game_stage_name(const std::string& s) {
    return !s.empty() && s.size() <= 7 &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; });
}
// a light object (stage_builder.py check_light): false and `why` set when it isn't one
inline bool parse_light(const Value& v, Light& l, std::string& why) {
    using namespace detail;
    const std::string rule = "a light has \"stage\" (a stage of the game), \"room\" (0..63), colours \"#rrggbb\" (actor_ambient, actor_light, ambient, "
                             "light_colour, fog_colour, water_colour) and fog_near (-500..5000 m) below fog_far (1..10000 m)";
    l = Light{};
    if (!keys(v, {"stage", "room", "actor_ambient", "actor_light", "ambient", "light_colour", "fog_colour", "water_colour", "fog_near", "fog_far", "light_from", "light_power", "light_hd", "light_tint", "light_flicker"}))
        return why = rule + " (" + unknown_key(v, {"stage", "room", "actor_ambient", "actor_light", "ambient", "light_colour", "fog_colour", "water_colour", "fog_near", "fog_far", "light_from", "light_power", "light_hd", "light_tint", "light_flicker"}) + ")", false;
    if (v.get("stage").type != Value::Null) {
        if (v.get("stage").type != Value::String || !game_stage_name(v.get("stage").text)) return why = rule, false;
        l.stage = v.get("stage").text;
    }
    unsigned room = 0;
    if (v.get("room").type != Value::Null) {
        if (!integer(v.get("room"), 0, 63, room)) return why = rule, false;
        l.room = int(room);
    }
    for (const char* k : {"actor_ambient", "actor_light", "ambient", "light_colour", "fog_colour", "water_colour"}) {
        const Value& c = v.get(k);
        if (c.type == Value::Null) continue;
        const bool ok = c.type == Value::String && c.text.size() == 7 && c.text[0] == '#' &&
                        std::all_of(c.text.begin() + 1, c.text.end(), [](char x) { return std::isxdigit(static_cast<unsigned char>(x)) != 0; });
        if (!ok) return why = std::string(k) + " is a colour \"#rrggbb\"", false;
        l.colours[k] = c.text;
    }
    double d = 0;
    if (v.get("fog_near").type != Value::Null) {
        if (!number(v.get("fog_near"), kFogNear[0], kFogNear[1], d)) return why = "fog_near is -500..5000 (metres)", false;
        l.fog_near = d;
    }
    if (v.get("fog_far").type != Value::Null) {
        if (!number(v.get("fog_far"), kFogFar[0], kFogFar[1], d)) return why = "fog_far is 1..10000 (metres)", false;
        l.fog_far = d;
    }
    if (l.fog_near && l.fog_far && *l.fog_near >= *l.fog_far) return why = "fog_near must be below fog_far", false;
    if (const Value& f = v.get("light_from"); f.type != Value::Null) {
        std::array<double, 3> p{};
        if (!keys(f, {"x", "y", "z"}) || !number(f.get("x"), -1e6, 1e6, p[0]) || !number(f.get("y"), -1e6, 1e6, p[1]) || !number(f.get("z"), -1e6, 1e6, p[2]))
            return why = "light_from is {\"x\", \"y\", \"z\"}: where the room's light comes from (game units)", false;
        l.from = p;
    }
    if (v.get("light_power").type != Value::Null) {
        if (!number(v.get("light_power"), 0, 10, d)) return why = "light_power is 0..10 (Nintendo's rooms: 0.8 to 1)", false;
        l.power = d;
    }
    if (const Value& h = v.get("light_hd"); h.type != Value::Null) {
        std::array<double, 2> p{};
        if (h.type != Value::Array || h.array.size() != 2 || !number(h.array[0], 0, 10, p[0]) || !number(h.array[1], 0, 10, p[1]))
            return why = "light_hd is two numbers 0..10", false;
        l.hd = p;
    }
    if (const Value& c = v.get("light_tint"); c.type != Value::Null) {
        if (c.type != Value::String || c.text.size() != 7 || c.text[0] != '#' ||
            !std::all_of(c.text.begin() + 1, c.text.end(), [](char x) { return std::isxdigit(static_cast<unsigned char>(x)) != 0; }))
            return why = "light_tint is a colour \"#rrggbb\"", false;
        l.tint = c.text;
    }
    unsigned flicker = 0;
    if (v.get("light_flicker").type != Value::Null) {
        if (!integer(v.get("light_flicker"), 0, 255, flicker)) return why = "light_flicker is 0..255", false;
        l.flicker = flicker;
    }
    return true;
}
inline Value light_value(const Light& l) {
    Value v;
    v.type = Value::Object;
    if (!l.stage.empty()) v["stage"] = l.stage;
    if (l.room >= 0) v["room"] = Value(double(l.room));
    for (const auto& [k, c] : l.colours) v[k] = c;
    if (l.fog_near) v["fog_near"] = Value(*l.fog_near);
    if (l.fog_far) v["fog_far"] = Value(*l.fog_far);
    if (l.from) {
        Value& f = v["light_from"];
        f["x"] = Value((*l.from)[0]), f["y"] = Value((*l.from)[1]), f["z"] = Value((*l.from)[2]);
    }
    if (l.power) v["light_power"] = Value(*l.power);
    if (l.hd) {
        Value& h = v["light_hd"];
        h.type = Value::Array;
        h.array = {Value((*l.hd)[0]), Value((*l.hd)[1])};
    }
    if (!l.tint.empty()) v["light_tint"] = l.tint;
    if (l.flicker) v["light_flicker"] = Value(double(*l.flicker));
    return v;
}
// A path in the package: relative, "/"-separated, no "." or ".." parts, ending in `ext` (".glb").
inline bool package_file(const std::string& s, const char* ext) {
    if (s.empty() || s.size() > 240 || s.front() == '/' || s.size() < 5 || s.substr(s.size() - 4) != ext) return false;
    size_t start = 0;
    while (start <= s.size()) {
        const size_t end = s.find('/', start);
        const std::string part = s.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        for (char c : part)
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}
inline bool package_glb(const std::string& s) { return package_file(s, ".glb"); }
inline bool package_png(const std::string& s) { return package_file(s, ".png"); }
// A kit texture's name as the room's BFRES has it (stage_builder.py TEXTURE_NAME): 1..64 letters, digits, '_', '.', '-'.
inline bool texture_name(const std::string& s) {
    return !s.empty() && s.size() <= 64 &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-'; });
}

// {"stage": ..., "room": n, "point": n}: "stage" a game stage, "stage:<id>" one of the package's, or left out
// (allow_self) for the stage being declared.
inline bool parse_place(const Value& v, bool allow_self, Place& p) {
    using namespace detail;
    if (!keys(v, {"stage", "room", "point"}) || !integer(v.get("room"), 0, 63, p.room) || !integer(v.get("point"), 0, 255, p.point)) return false;
    const Value& s = v.get("stage");
    if (s.type == Value::Null) {
        if (!allow_self) return false;
        p.stage.clear();
        p.own = true;
        return true;
    }
    if (s.type != Value::String) return false;
    if (s.text.rfind("stage:", 0) == 0) {
        Value idv(s.text.substr(6));
        if (!id(idv)) return false;
        p.stage = idv.text;
        p.own = true;
        return true;
    }
    if (!game_stage_name(s.text)) return false;
    p.stage = s.text;
    p.own = false;
    return true;
}

// Stages whose music follows the story: for the boss rooms (Dragon Roost, Forbidden Woods, Tower of the
// Gods, Earth and Wind Temple bosses) the game's audio reads the dungeon's save bits (its boss beaten) when it
// sets the scene, so a mod stage that borrowed their music would follow that dungeon's state. The runtime
// refuses any name whose scene is one of those too (mod_stages.cpp kStoryScenes).
inline bool music_allowed(const std::string& stage) {
    static const std::set<std::string> refused = {"M_DragB", "kinBOSS", "kazeB", "SirenB", "M_DaiB"};
    return game_stage_name(stage) && !refused.count(stage);
}

// The "stages" section. Checks what can be checked without the game files: ids, places, rooms numbered 0, 1,
// ... in order, every room with a spawn, spawn points unique in the stage, exits into the stage reaching a
// spawn of it, doors joining two rooms of the stage, entries into a spawn of the stage, and references to the
// package's other stages. The builder checks the rest against the player's files (the template, the kit
// rooms and their materials, each exit box covering floor). Without `require_reachable` a room nothing leads
// to yet passes (the editor keeps it while a stage is being made; its Check and export list it).
// a "then" of a stage's chest, enemy, entry or warp: the story actions of the package (quest steps, quest done,
// flags, a scene; story_world_manifest.h), kept as JSON for the game to run when it happens
inline bool parse_then(const Value& m, const Value& v, std::string& out, std::string& why) {
    if (v.type == Value::Null) return true;
    std::vector<story_notebook::StoryAction> list;
    if (!story_notebook::world_manifest::actions(m, v, list, why)) return false;
    if (list.empty()) return true;
    out = mods::json::dump(v);
    return true;
}
inline bool parse(const Value& m, std::vector<Stage>& out, std::string& why, bool require_reachable = true) {
    using namespace detail;
    out.clear();
    const Value& list = m.get("stages");
    if (list.type == Value::Null) return true;
    if (list.type != Value::Array || list.array.size() > kMaxStagesPerMod) return why = "stages must be a list of up to " + std::to_string(kMaxStagesPerMod), false;
    for (const auto& v : list.array) {
        Stage s;
        if (!keys(v, {"id", "template", "kind", "music_like", "search_events", "light", "lights", "save_group", "entrance", "rooms", "doors", "joins", "entries", "warps", "checkpoints", "map", "shaders",
                      "switches"}))
            return why = "unknown stage field", false;
        if (!id(v.get("id"))) return why = id_problem("a stage", v.get("id")), false;
        s.id = v.get("id").text;
        const std::string at = "stage " + s.id + ": ";
        for (const auto& old : out)
            if (old.id == s.id) return why = at + "duplicate stage id", false;
        if (v.get("template").type != Value::String || !game_stage_name(v.get("template").text)) return why = at + "template names a stage of the game", false;
        s.template_stage = v.get("template").text;
        s.save_group = s.id;
        if (v.get("map").type != Value::Null) {
            const Value& mv = v.get("map");
            if (!keys(mv, {"title"}) || (mv.get("title").type != Value::Null && (mv.get("title").type != Value::String || mv.get("title").text.size() > 40)))
                return why = at + "map is {\"title\": up to 40 characters}", false;
            s.map = true;
            s.map_title = mv.get("title").string();
        }
        if (v.get("save_group").type != Value::Null) {
            if (!id(v.get("save_group"))) return why = at + "invalid save_group", false;
            s.save_group = v.get("save_group").text;
        }
        if (v.get("switches").type != Value::Null) {
            // names pinned to switch numbers (the escape hatch: a switch another package's stage or a save expects)
            const Value& sv = v.get("switches");
            if (sv.type != Value::Object || sv.object.size() > kPackageSwitches) return why = at + "switches maps switch names to numbers 0.." + std::to_string(kPackageSwitches - 1), false;
            std::map<unsigned, std::string> by_number;
            for (const auto& [k, n] : sv.object) {
                SwitchRef name, number;
                std::string w;
                if (!parse_switch(Value(k), name, w, "switches") || name.name.empty() || !parse_switch(n, number, w, "switches") || number.number < 0)
                    return why = at + "switches maps switch names to numbers 0.." + std::to_string(kPackageSwitches - 1) + " (\"" + k + "\")", false;
                if (by_number.count(unsigned(number.number)))
                    return why = at + "switches: \"" + k + "\" and \"" + by_number[unsigned(number.number)] + "\" have the same number " + std::to_string(number.number), false;
                by_number[unsigned(number.number)] = k;
                s.pinned_switches[k] = unsigned(number.number);
            }
        }
        if (v.get("kind").type != Value::Null) {
            s.kind = v.get("kind").string();
            if (s.kind != "cave" && s.kind != "dungeon") return why = at + "kind is cave or dungeon", false;
        }
        if (v.get("shaders").type != Value::Null) {
            s.shaders = v.get("shaders").string();
            const bool ok = s.shaders.size() > 5 && s.shaders.size() <= 200 && s.shaders.substr(s.shaders.size() - 5) == ".wwht" &&
                            s.shaders.front() != '/' && s.shaders.find('\\') == std::string::npos && s.shaders.find("..") == std::string::npos;
            if (!ok) return why = at + "\"shaders\" is a .wwht file in the package (assets/stage.wwht)", false;
        }
        if (v.get("light").type != Value::Null) {
            Light l;
            std::string w;
            if (!parse_light(v.get("light"), l, w)) return why = at + "light: " + w, false;
            if (l.stage.empty() && (l.room >= 0 || !(l.fields() || l.vector())))
                return why = at + "light is {\"stage\": a stage of the game, \"room\": its room (default 0)} and/or colour, fog and light_* fields", false;
            s.light_stage = l.stage;
            s.light_room = l.room < 0 ? 0 : unsigned(l.room);
            s.light_fields = l;
            s.light_fields.stage.clear();
            s.light_fields.room = -1;
        }
        if (v.get("lights").type != Value::Null) {
            const Value& lv = v.get("lights");
            if (lv.type != Value::Object || lv.object.size() > kMaxLights) return why = at + "lights maps up to " + std::to_string(kMaxLights) + " names to lights", false;
            for (const auto& [k, l] : lv.object) {
                std::string w;
                if (!id(Value(k))) return why = at + "lights: \"" + k + "\" is not a name (lowercase letters, digits, - _ . (1 to 32))", false;
                if (!parse_light(l, s.lights[k], w)) return why = at + "light \"" + k + "\": " + w, false;
            }
        }
        if (v.get("search_events").type != Value::Null) {
            if (v.get("search_events").type != Value::Bool) return why = at + "search_events is true or false", false;
            s.search_events = v.get("search_events").boolean;
        }
        // a mod lamp of the package that catches in this stage (an actor's "searchlight" with "caught", mod_searchlight.h):
        // the stage gets the fortress's catch events, as with "search_events"
        for (const auto& av : m.get("actors").array)
            if (av.get("stage").string() == "stage:" + s.id) {
                if (av.get("searchlight").get("caught").type == Value::Object) s.search_events = true;
                if (av.get("searchlight").get("stops_on").get("switch").type == Value::String)
                    s.lamp_stops.push_back({av.get("id").string(), av.get("searchlight").get("stops_on").get("switch").text});
                for (const char* k : {"switch", "off_switch"})
                    if (av.get("switch_move").get(k).type == Value::String) s.model_switches.push_back({av.get("id").string(), av.get("switch_move").get(k).text});
            }
        if (v.get("music_like").type != Value::Null) {
            s.music_like = v.get("music_like").string();
            if (!music_allowed(s.music_like)) return why = at + "music_like names a stage whose music has no story state (a cave, a house, ...)", false;
        }
        if (!parse_place(v.get("entrance"), false, s.entrance) || s.entrance.own)
            return why = at + "entrance is a stage, room and point of the game (where a save made in the stage continues)", false;
        const Value& rooms = v.get("rooms");
        if (rooms.type != Value::Array || rooms.array.empty() || rooms.array.size() > kMaxRooms) return why = at + "rooms must be a list of 1 to " + std::to_string(kMaxRooms), false;
        std::set<unsigned> points;
        for (const auto& rv : rooms.array) {
            Room r;
            if (!keys(rv, {"room", "kit", "ground", "material", "materials", "textures", "extra_materials", "packed_textures", "spawns", "exits", "actors", "floor", "light", "map_image", "water", "cameras", "point_lights", "surfaces"}))
                return why = at + "unknown room field", false;
            if (!integer(rv.get("room"), 0, 63, r.room) || r.room != s.rooms.size()) return why = at + "rooms are numbered 0, 1, ... in order", false;
            const std::string rat = at + "room " + std::to_string(r.room) + ": ";
            if (rv.get("floor").type != Value::Null) {
                const Value& f = rv.get("floor");
                if (f.type != Value::Number || std::floor(f.number) != f.number || f.number < -5 || f.number > 5 || f.number == 0)
                    return why = rat + "floor is 1..5 (1F..5F) or -1..-5 (B1..B5)", false;
                r.floor = int(f.number);
            }
            if (rv.get("light").type == Value::String) {
                r.light_name = rv.get("light").text;
                if (!s.lights.count(r.light_name)) {
                    std::string names;
                    for (const auto& [k, l] : s.lights) names += (names.empty() ? "" : ", ") + k;
                    return why = rat + "light \"" + r.light_name + "\" is none of the stage's lights (" + (names.empty() ? std::string("it has none") : names) + ")", false;
                }
            } else if (rv.get("light").type != Value::Null) {
                std::string w;
                if (!parse_light(rv.get("light"), r.light, w)) return why = rat + "light: " + w, false;
                if (r.light.empty()) return why = rat + "light is the name of one of the stage's lights or a light", false;
            }
            const Value& kit = rv.get("kit");
            if (kit.type == Value::Object) {  // a room of any stage of the game
                if (!keys(kit, {"stage", "room"}) || kit.get("stage").type != Value::String || !game_stage_name(kit.get("stage").text) || !integer(kit.get("room"), 0, 63, r.kit))
                    return why = rat + "kit is a room of the template, or {\"stage\", \"room\"} of any stage", false;
                r.kit_stage = kit.get("stage").text == s.template_stage ? "" : kit.get("stage").text;
            } else if (kit.type != Value::Null && !integer(kit, 0, 63, r.kit))
                return why = rat + "kit is a room of the template, or {\"stage\", \"room\"} of any stage", false;
            if (kit.type == Value::Null) r.kit = r.room;
            if (rv.get("ground").type == Value::String && rv.get("ground").text == "kit")
                r.kit_ground = true;  // the kit room as it is: its models and collision
            else if (rv.get("ground").type != Value::String || !package_glb(rv.get("ground").text))
                return why = rat + "ground is a .glb file of the package, or \"kit\"", false;
            else
                r.ground = rv.get("ground").text;
            if (rv.get("material").type != Value::Null) {
                if (rv.get("material").type != Value::String || rv.get("material").text.empty() || rv.get("material").text.size() > 64) return why = rat + "invalid material", false;
                r.material = rv.get("material").text;
            }
            if (rv.get("materials").type != Value::Null) {
                if (rv.get("materials").type != Value::Object || rv.get("materials").object.size() > kMaxMappedMaterials)
                    return why = rat + "materials maps up to " + std::to_string(kMaxMappedMaterials) + " model materials to kit materials", false;
                for (const auto& [k, mv] : rv.get("materials").object) {
                    if (k.empty() || k.size() > 64 || mv.type != Value::String || mv.text.empty() || mv.text.size() > 64) return why = rat + "invalid materials entry", false;
                    r.materials[k] = mv.text;
                }
            }
            if (const Value& sv = rv.get("surfaces"); sv.type != Value::Null) {  // stage_builder.py check_surface
                if (sv.type != Value::Object || sv.object.size() > kMaxSurfaces)
                    return why = rat + "surfaces maps up to " + std::to_string(kMaxSurfaces) + " material names to the game's collision attributes", false;
                if (r.kit_ground && !sv.object.empty()) return why = rat + "a kit room used as it is keeps its own collision (no surfaces)", false;
                for (const auto& [k, x] : sv.object) {
                    Surface surface;
                    if (k.empty() || k.size() > 64 || !surfaces::parse(x, surface))
                        return why = rat + "surfaces \"" + k + "\": " + surfaces::kRule, false;
                    r.surfaces[k] = surface;
                }
            }
            if (const Value& pl = rv.get("point_lights"); pl.type != Value::Null) {
                const std::string rule = "point_lights is a list of up to " + std::to_string(kMaxPointLights) +
                                         " lights: {\"id\", \"position\", and optionally \"colour\" (\"#rrggbb\"), \"intensity\" (0.1..4), \"radius_m\" (1..50), "
                                         "\"flicker\" (0..1), \"night_only\" (true: lit from 18:00 to 6:00)}";
                if (pl.type != Value::Array || pl.array.size() > kMaxPointLights) return why = rat + rule, false;
                for (const auto& lv : pl.array) {
                    Room::PointLight l;
                    if (!keys(lv, {"id", "position", "colour", "intensity", "radius_m", "flicker", "night_only"}) || !id(lv.get("id")) ||
                        !point(lv.get("position"), kMaxCoordinate, l.position))
                        return why = rat + rule, false;
                    l.id = lv.get("id").text;
                    for (const auto& o : r.point_lights)
                        if (o.id == l.id) return why = rat + "point light " + l.id + " twice", false;
                    if (const Value& c = lv.get("colour"); c.type != Value::Null) {
                        if (c.type != Value::String || c.text.size() != 7 || c.text[0] != '#' ||
                            !std::all_of(c.text.begin() + 1, c.text.end(), [](char x) { return std::isxdigit(static_cast<unsigned char>(x)) != 0; }))
                            return why = rat + "point light " + l.id + ": colour is \"#rrggbb\"", false;
                        for (int k = 0; k < 3; ++k) l.colour[k] = uint8_t(std::stoul(c.text.substr(1 + 2 * k, 2), nullptr, 16));
                    }
                    if ((lv.get("intensity").type != Value::Null && !number(lv.get("intensity"), 0.1, 4, l.intensity)) ||
                        (lv.get("radius_m").type != Value::Null && !number(lv.get("radius_m"), 1, 50, l.radius_m)) ||
                        (lv.get("flicker").type != Value::Null && !number(lv.get("flicker"), 0, 1, l.flicker)))
                        return why = rat + "point light " + l.id + ": " + rule, false;
                    if (const Value& n = lv.get("night_only"); n.type != Value::Null) {
                        if (n.type != Value::Bool) return why = rat + "point light " + l.id + ": night_only is true or false", false;
                        l.night_only = n.boolean;
                    }
                    r.point_lights.push_back(l);
                }
            }
            if (rv.get("map_image").type != Value::Null) {  // the dungeon map's picture of the room, drawn over its floor's area
                if (rv.get("map_image").type != Value::String || !package_png(rv.get("map_image").text))
                    return why = rat + "map_image is a .png file of the package (the room's picture on the dungeon map)", false;
                r.map_image = rv.get("map_image").text;
            }
            if (rv.get("textures").type != Value::Null) {  // stage_builder.py override_textures: this room's kit copy only
                if (rv.get("textures").type != Value::Object || rv.get("textures").object.size() > kMaxTextures)
                    return why = rat + "textures maps up to " + std::to_string(kMaxTextures) + " kit texture names to .png files of the package", false;
                for (const auto& [k, tv] : rv.get("textures").object) {
                    if (!texture_name(k) || tv.type != Value::String || !package_png(tv.text))
                        return why = rat + "textures maps a kit texture name (as list_kit_materials shows it) to a .png file of the package", false;
                    r.textures[k] = tv.text;
                }
            }
            if (rv.get("extra_materials").type != Value::Null) {  // stage_builder.py extra_materials
                const Value& xs = rv.get("extra_materials");
                const std::string shape = "extra_materials maps up to " + std::to_string(kMaxExtraMaterials) +
                                          " new material names to {\"from\": \"<kit material>\", \"textures\": {\"<kit texture>\": \"<.png of the package>\"}} (1 to " +
                                          std::to_string(kMaxExtraTextures) + " textures; optional \"blend\": \"alpha\" or \"add\", \"moves_like\": \"<kit material>\")";
                if (xs.type != Value::Object || xs.object.size() > kMaxExtraMaterials) return why = rat + shape, false;
                if (r.kit_ground) return why = rat + "a kit room used as it is (\"ground\": \"kit\") has no extra materials", false;
                std::set<std::string> pictures;
                for (const auto& [name, xv] : xs.object) {
                    Room::ExtraMaterial x;
                    if (!texture_name(name) || xv.type != Value::Object || !keys(xv, {"from", "textures", "blend", "moves_like", "scroll", "with_water"}) || xv.get("from").type != Value::String ||
                        xv.get("from").text.empty() || xv.get("from").text.size() > 64 || xv.get("textures").type != Value::Object ||
                        xv.get("textures").object.empty() || xv.get("textures").object.size() > kMaxExtraTextures)
                        return why = rat + shape, false;
                    x.from = xv.get("from").text;
                    if (const Value& b = xv.get("blend"); b.type != Value::Null) {
                        if (b.type != Value::String || (b.text != "alpha" && b.text != "add")) return why = rat + "extra material " + name + ": blend is \"alpha\" or \"add\"", false;
                        x.blend = b.text;
                    }
                    if (const Value& ww = xv.get("with_water"); ww.type != Value::Null) {
                        if (ww.type != Value::Bool) return why = rat + "extra material " + name + ": with_water is true or false", false;
                        x.with_water = ww.boolean;
                    }
                    if (const Value& m = xv.get("moves_like"); m.type != Value::Null) {
                        if (m.type != Value::String || m.text.empty() || m.text.size() > 64) return why = rat + "extra material " + name + ": moves_like names a kit material", false;
                        x.moves_like = m.text;
                    }
                    if (const Value& sv = xv.get("scroll"); sv.type != Value::Null) {
                        const std::string rule = "extra material " + name + ": scroll is {\"u\", \"v\"} (repeats of its picture a second, -10..10) and "
                                                 "optionally \"wobble\": {\"u\", \"v\" (0..1 repeats), \"seconds\" (0.5..20)}; something has to move";
                        if (!keys(sv, {"u", "v", "wobble"})) return why = rat + rule, false;
                        if ((sv.get("u").type != Value::Null && !number(sv.get("u"), -10, 10, x.scroll_u)) ||
                            (sv.get("v").type != Value::Null && !number(sv.get("v"), -10, 10, x.scroll_v)))
                            return why = rat + rule, false;
                        if (const Value& wv = sv.get("wobble"); wv.type != Value::Null) {
                            if (!keys(wv, {"u", "v", "seconds"}) || !number(wv.get("seconds"), 0.5, 20, x.wobble_seconds) ||
                                (wv.get("u").type != Value::Null && !number(wv.get("u"), 0, 1, x.wobble_u)) ||
                                (wv.get("v").type != Value::Null && !number(wv.get("v"), 0, 1, x.wobble_v)) || (!x.wobble_u && !x.wobble_v))
                                return why = rat + rule, false;
                        }
                        if (!x.scroll_u && !x.scroll_v && !x.wobble_seconds) return why = rat + rule, false;
                        x.scroll = true;
                    }
                    for (const auto& [k, tv] : xv.get("textures").object) {
                        if (!texture_name(k) || tv.type != Value::String || !package_png(tv.text))
                            return why = rat + "extra material " + name + ": textures maps a texture of its kit material (as list_kit_materials shows it) to a .png file of the package", false;
                        x.textures[k] = tv.text;
                        pictures.insert(tv.text);
                    }
                    r.extra_materials[name] = x;
                }
                if (pictures.size() > kMaxExtraPictures)
                    return why = rat + "the extra materials use up to " + std::to_string(kMaxExtraPictures) + " different pictures", false;
                if (std::count_if(r.extra_materials.begin(), r.extra_materials.end(), [](const auto& x) { return x.second.scroll; }) > long(kMaxScrolling))
                    return why = rat + "up to " + std::to_string(kMaxScrolling) + " extra materials of a room scroll", false;
                unsigned blended = 0, moving = 0;
                for (const auto& [k, x] : r.extra_materials) blended += !x.blend.empty(), moving += !x.moves_like.empty();
                if (blended > kMaxBlended) return why = rat + "up to " + std::to_string(kMaxBlended) + " extra materials of a room are blended", false;
                if (moving > kMaxMoving) return why = rat + "up to " + std::to_string(kMaxMoving) + " extra materials of a room move like another", false;
            }
            if (const Value& pv = rv.get("packed_textures"); pv.type != Value::Null) {
                std::set<std::string> used;
                for (const auto& [k, png] : r.textures) used.insert(png);
                for (const auto& [k, x] : r.extra_materials)
                    for (const auto& [t, png] : x.textures) used.insert(png);
                if (pv.type == Value::Bool) r.pack_all = pv.boolean;
                else if (pv.type == Value::Array && !pv.array.empty()) {
                    for (const auto& v : pv.array) {
                        if (v.type != Value::String || !used.count(v.text)) return why = rat + "packed_textures names the .png files to pack, each used by the room's textures or extra_materials", false;
                        if (!r.packed.insert(v.text).second) return why = rat + "packed_textures names " + v.text + " twice", false;
                    }
                } else
                    return why = rat + "packed_textures is true (all the room's pictures) or a list of some of its .png files", false;
            }
            const Value& spawns = rv.get("spawns");
            if (spawns.type != Value::Array || spawns.array.empty() || spawns.array.size() > kMaxSpawns) return why = rat + "spawns must be a list of 1 to " + std::to_string(kMaxSpawns), false;
            for (const auto& sv : spawns.array) {
                Spawn sp;
                if (!keys(sv, {"point", "position", "angle", "start", "door"}) || !integer(sv.get("point"), 0, 99, sp.point) || !point(sv.get("position"), kMaxCoordinate, sp.position))
                    return why = rat + "a spawn has a point (0..99) and a position", false;
                if (sv.get("angle").type != Value::Null && !number(sv.get("angle"), -360, 360, sp.angle)) return why = rat + "invalid spawn angle", false;
                if (sv.get("start").type != Value::Null) {
                    sp.start = sv.get("start").string();
                    if (sp.start != "stand" && sp.start != "fall" && sp.start != "door") return why = rat + "a spawn's start is stand, fall or door", false;
                }
                unsigned door_index = 0;
                if ((sp.start == "door") != (sv.get("door").type != Value::Null) || (sp.start == "door" && !integer(sv.get("door"), 0, 63, door_index)))
                    return why = rat + "a door spawn (\"start\": \"door\") names the stage's door it comes in through: \"door\" its index in doors (0 = the first)", false;
                if (sp.start == "door") sp.door = int(door_index);
                if (!points.insert(sp.point).second) return why = rat + "spawn point " + std::to_string(sp.point) + " is used twice in the stage", false;
                r.spawns.push_back(sp);
            }
            const Value& exits = rv.get("exits");
            if (exits.type != Value::Null && (exits.type != Value::Array || exits.array.size() > kMaxExits)) return why = rat + "exits must be a list of up to " + std::to_string(kMaxExits), false;
            for (const auto& ev : exits.array) {
                Exit e;
                if (!keys(ev, {"id", "box", "to"})) return why = rat + "an exit has an id, a box and a place it leads to (" + unknown_key(ev, {"id", "box", "to"}) + ")", false;
                if (!id(ev.get("id"))) return why = rat + id_problem("an exit", ev.get("id")), false;
                e.id = ev.get("id").text;
                for (const auto& old : r.exits)
                    if (old.id == e.id) return why = rat + "duplicate exit id", false;
                const Value& box = ev.get("box");
                if (!keys(box, {"min", "max"}) || !point(box.get("min"), kMaxCoordinate, e.min) || !point(box.get("max"), kMaxCoordinate, e.max) ||
                    !(e.min.x < e.max.x && e.min.y < e.max.y && e.min.z < e.max.z))
                    return why = rat + "exit " + e.id + ": the box needs min below max", false;
                if (!parse_place(ev.get("to"), true, e.to)) return why = rat + "exit " + e.id + ": invalid place it leads to", false;
                r.exits.push_back(e);
            }
            const Value& actors = rv.get("actors");
            if (actors.type != Value::Null && (actors.type != Value::Array || actors.array.size() > room_budget::kRoomPoints + kMaxRoomDecorations))
                return why = rat + "actors must be a list of up to " + std::to_string(room_budget::kRoomPoints) + " actors (the room's points) and " +
                             std::to_string(kMaxRoomDecorations) + " decorations and ambient effects", false;
            room_budget::Room points;  // the room's actors besides its decorations (room_actor_budget.h)
            points.limit = room_budget::kRoomPoints;
            unsigned n_decor = 0, n_ambient = 0, n_weather = 0;
            for (const auto& av : actors.array) {
                RoomActor a;
                const auto actor_keys = {"camera", "cutscene", "length_m", "tall", "stops_on",  // a gate's (mod_stages_events.h), a fire's
                                         "opens_when_enemies_dead",  // an earth shutter's
                                         "id", "actor", "variant", "item", "drops", "position", "angle", "scale", "then", "size", "sets", "seconds", "hold", "weight",
                                         "stays_down", "style", "lit", "inputs", "mode", "radius", "height", "once", "timing", "appears_on_switch",
                                         "appears_when_enemies_dead", "locked_until_switch", "wake_radius", "wakes_on_switch", "notice_m", "notice_height_m",
                                         "leash_m", "path", "switch", "speed", "loop", "smooth", "dwell_s", "starts", "axis", "to", "range_m", "sound", "radius_m", "height_m", "width_m", "count", "brightness",
                                         "path_closed", "sight_m", "operator",  // a patrolling Bokoblin's; a searchlight's bokoblin
                                         "caught",                   // a searchlight's
                                         "group",                    // an enemy's group, the group an enemies_dead_switch waits for
                                         "time",                     // by day or by night only (the game's layers 0 and 1)
                                         "health"};                  // an enemy's own values over the game's (enemy_overrides.h; and "speed")
                if (!keys(av, actor_keys)) return why = rat + "actor " + av.get("id").string() + ": " + detail::unknown_key(av, actor_keys), false;
                if (!id(av.get("id"))) return why = rat + detail::id_problem("an actor", av.get("id")), false;
                if (av.get("actor").type != Value::String || !point(av.get("position"), kMaxCoordinate, a.position))
                    return why = rat + "actor " + av.get("id").text + ": an actor has an actor kind (\"actor\") and a position {x, y, z}", false;
                a.id = av.get("id").text;
                a.actor = av.get("actor").text;
                for (const auto& old : r.actors)
                    if (old.id == a.id) return why = rat + "duplicate actor id " + a.id, false;
                if (av.get("variant").type != Value::Null) {
                    if (av.get("variant").type != Value::String) return why = rat + "actor " + a.id + ": invalid variant", false;
                    a.variant = av.get("variant").text;
                }
                if (av.get("item").type != Value::Null) {
                    if (a.actor != "chest" || av.get("item").type != Value::String) return why = rat + "actor " + a.id + ": only a chest holds an item", false;
                    a.item = av.get("item").text;
                }
                if (av.get("drops").type != Value::Null) {
                    if (!can_hold(a.actor, a.variant)) {
                        std::string list;
                        for (const char* d : kDropDecorations) list += std::string(list.empty() ? "" : ", ") + d;
                        return why = rat + "actor " + a.id + ": \"drops\" is for a pot, a big_pot or a decoration that breaks (" + list + ")", false;
                    }
                    if (av.get("drops").type != Value::String || !drop(av.get("drops").text)) return why = rat + "actor " + a.id + ": \"drops\" is " + drop_names(), false;
                    a.drops = av.get("drops").text;
                }
                if (av.get("angle").type != Value::Null && !number(av.get("angle"), -360, 360, a.angle)) return why = rat + "actor " + a.id + ": invalid angle", false;
                if (av.get("time").type != Value::Null) {
                    // the game's layers: a gate's or a moving piece's map event and room path are the stage's, not a layer's
                    if (av.get("time").type != Value::String || (av.get("time").text != "day" && av.get("time").text != "night"))
                        return why = rat + "actor " + a.id + ": \"time\" is \"day\" (6:00 to 18:00) or \"night\"", false;
                    if (gate_kind(a.actor) || moving_kind(a.actor) || a.actor == "chest")
                        return why = rat + "actor " + a.id + ": a " + a.actor + " is there day and night (\"time\" is for enemies, pots, decorations and the puzzle kit)", false;
                    a.time = av.get("time").text;
                }
                if (av.get("size").type != Value::Null) {
                    const Value& sv = av.get("size");
                    if (a.actor != "lava") return why = rat + "actor " + a.id + ": only lava has a size", false;
                    if (!keys(sv, {"x", "z"}) || !number(sv.get("x"), kLavaStep, 255 * kLavaStep, a.size.x) || !number(sv.get("z"), kLavaStep, 255 * kLavaStep, a.size.z))
                        return why = rat + "actor " + a.id + ": lava's size is {\"x\", \"z\"}, " + std::to_string(int(kLavaStep)) + " to " + std::to_string(int(255 * kLavaStep)) + " game units each", false;
                }
                if (av.get("then").type != Value::Null) {
                    if (a.actor != "chest" && a.actor != "darknut" && a.actor != "bokoblin")
                        return why = rat + "actor " + a.id + ": \"then\" is for a chest (when it is opened) or a darknut or bokoblin (when it is defeated)", false;
                    if (av.get("sets").type != Value::Null && a.actor != "chest")
                        return why = rat + "actor " + a.id + ": a defeated enemy sets its own switch (\"sets\") or runs \"then\", not both", false;
                    std::string w;
                    if (!parse_then(m, av.get("then"), a.then, w)) return why = rat + "actor " + a.id + ": then: " + w, false;
                }
                if (av.get("caught").type != Value::Null && a.actor != "searchlight") return why = rat + "actor " + a.id + ": \"caught\" is a searchlight's", false;
                if (std::string w; !parse_gate(a.actor, av, a.gate, w)) return why = rat + "actor " + a.id + ": " + w, false;
                if (gate_kind(a.actor)) {  // the gates with their camera shots (mod_stages_events.h)
                    if (std::string w; !parse_puzzle(a.actor, av, a.puzzle, w)) return why = rat + "actor " + a.id + ": " + w, false;
                    if (av.get("scale").type != Value::Null) return why = rat + "actor " + a.id + ": a " + a.actor + " has no \"scale\"", false;
                    for (const char* k : {"speed", "loop", "smooth", "dwell_s", "starts", "axis", "to", "range_m", "sound"})
                        if (av.get(k).type != Value::Null)
                            return why = rat + "actor " + a.id + ": \"" + k + "\" is a field of the moving platforms and traps (" + kMovingKinds + ")", false;
                    points.add(a.actor);
                    r.actors.push_back(a);
                    continue;
                }
                if (moving_kind(a.actor)) {  // the moving platforms and traps (mod_stages_moving.h)
                    if (std::string w; !parse_moving(a.actor, av, a.moving, w)) return why = rat + "actor " + a.id + ": " + w, false;
                    points.add(a.actor);
                    r.actors.push_back(a);
                    continue;
                }
                // an enemy's health and speed over the game's own (enemy_overrides.h)
                if (stage_enemy(a.actor) || av.get("health").type != Value::Null) {
                    std::string w;
                    if (!enemy_overrides::parse(av, a.actor, a.overrides, w)) return why = rat + "actor " + a.id + ": " + w, false;
                }
                for (const char* k : {"switch", "speed", "loop", "smooth", "dwell_s", "starts", "axis", "to", "range_m", "sound"})
                    if (av.get(k).type != Value::Null && !(std::string(k) == "speed" && stage_enemy(a.actor)))
                        return why = rat + "actor " + a.id + ": \"" + k + "\" is a field of the moving platforms and traps (" + kMovingKinds + ")" +
                                     (std::string(k) == "switch" ? " and the gates (shutter, big_gate, drop_ladder, rising_stairs, light_bridge)" : ""), false;
                if (std::string w; !parse_puzzle(a.actor, av, a.puzzle, w)) return why = rat + "actor " + a.id + ": " + w, false;
                if (av.get("caught").type != Value::Null) {  // a searchlight's catch: the place it sends Link (mod_stages_actors.h)
                    if (!parse_place(av.get("caught"), true, a.caught))
                        return why = rat + "actor " + a.id + ": \"caught\" is a place {\"room\", \"point\"} of the stage, or with \"stage\" (a game stage, or \"stage:<id>\")", false;
                    a.puzzle.caught = true;
                }
                for (const char* k : {"radius_m", "height_m", "count"})
                    if (av.get(k).type != Value::Null && a.actor != "ambient" && !(std::strcmp(k, "height_m") == 0 && a.actor == "decoration"))
                        return why = rat + "actor " + a.id + ": \"" + k + "\" is a field of an ambient effect", false;
                if (av.get("width_m").type != Value::Null && a.actor != "decoration")
                    return why = rat + "actor " + a.id + ": \"width_m\" is a push block's (a crate, black_block, golden_box or mossy_block decoration)", false;
                NativeActor n;
                std::string reason;
                if (decor_kind(a.actor)) {
                    // the game's decorative props and ambient effects (mod_stages_decor.h)
                    if (a.variant.empty()) return why = rat + "actor " + a.id + ": a " + a.actor + " needs \"variant\" (" + decor_variant_names(a.actor) + ")", false;
                    const DecorVariant* d = decor_variant(a.actor, a.variant);
                    if (!d) return why = rat + "actor " + a.id + ": " + a.actor + ": unknown variant \"" + a.variant + "\" (" + decor_variant_names(a.actor) + ")", false;
                    const bool weather = a.actor == "ambient" && decor_weather(a.variant);
                    if ((av.get("radius_m").type != Value::Null || (av.get("height_m").type != Value::Null && !d->push)) && !weather)
                        return why = rat + "actor " + a.id + ": \"radius_m\" and \"height_m\" are a snow or dust area's (\"width_m\" and \"height_m\": a push block's size)", false;
                    if (av.get("width_m").type != Value::Null && !d->push)
                        return why = rat + "actor " + a.id + ": \"width_m\" is a push block's (a crate, black_block, golden_box or mossy_block decoration)", false;
                    if (av.get("count").type != Value::Null && a.variant != "fireflies") return why = rat + "actor " + a.id + ": \"count\" is for fireflies", false;
                    if (av.get("radius_m").type != Value::Null && !number(av.get("radius_m"), kWeatherRadiusMin, kWeatherRadiusMax, a.decor.radius))
                        return why = rat + "actor " + a.id + ": \"radius_m\" is 1 to 120 (metres)", false;
                    if (weather && av.get("height_m").type != Value::Null && !number(av.get("height_m"), kWeatherHeightMin, kWeatherHeightMax, a.decor.height))
                        return why = rat + "actor " + a.id + ": \"height_m\" is 2 to 120 (metres)", false;
                    if (av.get("count").type != Value::Null) {
                        double c = 0;
                        if (!number(av.get("count"), 1, kFirefliesMax, c) || c != std::floor(c)) return why = rat + "actor " + a.id + ": \"count\" is 1 to 16", false;
                        a.decor.count = unsigned(c);
                    }
                    a.decor.scale = d->scale_default;
                    if (d->push && (av.get("width_m").type != Value::Null || av.get("height_m").type != Value::Null)) {
                        // a push block's size in metres: width (x and z) and height, each its own scale of the game's 1.5 m cube
                        if (av.get("scale").type != Value::Null) return why = rat + "actor " + a.id + ": a push block takes \"scale\" or \"width_m\" and \"height_m\", not both", false;
                        double width = kPushBlockUnits / 100, height = kPushBlockUnits / 100;
                        if (av.get("width_m").type != Value::Null && !number(av.get("width_m"), kPushWidthMin, kPushWidthMax, width))
                            return why = rat + "actor " + a.id + ": a push block's \"width_m\" is 0.6 to 3 (metres)", false;
                        if (av.get("height_m").type != Value::Null && !number(av.get("height_m"), kPushHeightMin, kPushHeightMax, height))
                            return why = rat + "actor " + a.id + ": a push block's \"height_m\" is 0.35 to 3 (metres): Link takes hold of a block only when it reaches his lowest wall check, 30 cm above his feet", false;
                        a.decor.scale = width * 100 / kPushBlockUnits;
                        a.decor.scale_y = height * 100 / kPushBlockUnits;
                    }
                    if (av.get("scale").type != Value::Null) {
                        if (!(d->scale_max > 0)) return why = rat + "actor " + a.id + ": a " + a.variant + " has no \"scale\" (its collision would not follow)", false;
                        if (!number(av.get("scale"), d->scale_min, d->scale_max, a.decor.scale)) {
                            char b[96];
                            std::snprintf(b, sizeof b, "\"scale\" of a %s is %g to %g", d->variant, d->scale_min, d->scale_max);
                            return why = rat + "actor " + a.id + ": " + b, false;
                        }
                    }
                    ++n_decor;
                    n_ambient += a.actor == "ambient";
                    n_weather += weather;
                    if (n_decor > kMaxRoomDecorations) return why = rat + "a room holds up to " + std::to_string(kMaxRoomDecorations) + " decorations and ambient effects", false;
                    if (n_ambient > kMaxRoomAmbient)
                        return why = rat + "a room holds up to " + std::to_string(kMaxRoomAmbient) + " ambient effects (the port's particle budget)", false;
                    if (n_weather > 1) return why = rat + "a room holds one snow or dust area (the game shows one weather at a time)", false;
                    r.actors.push_back(a);
                    continue;
                }
                if (a.actor == "heat_shimmer" && ++n_ambient > kMaxRoomAmbient)
                    return why = rat + "a room holds up to " + std::to_string(kMaxRoomAmbient) + " ambient effects (the port's particle budget)", false;
                points.add(a.actor);
                if (puzzle_kind(a.actor)) {
                    if (!a.variant.empty()) return why = rat + "actor " + a.id + ": a " + a.actor + " has no variants", false;
                    PuzzleNative pn;
                    PuzzleFields probe = a.puzzle;
                    for (size_t i = 0; i < probe.inputs.size(); ++i) probe.inputs[i].value = unsigned(1 + i);  // a row, for the check
                    if (!puzzle_native(a.actor, probe, pn, reason)) return why = rat + "actor " + a.id + ": " + reason, false;
                } else if (!native_actor(a.actor, a.variant, a.item, 0, n, reason, a.size.x, a.size.z, &a.puzzle))
                    return why = rat + "actor " + a.id + ": " + reason, false;
                if (a.actor == "floor_switch" && av.get("scale").type != Value::Null) {  // a larger plate (1 to 3 times the game's)
                    if (!number(av.get("scale"), 1, 3, a.puzzle.plate_scale))
                        return why = rat + "actor " + a.id + ": a floor switch's \"scale\" is 1 to 3 (its plate's size)", false;
                } else if (av.get("scale").type != Value::Null &&
                    (!n.scalable || !number(av.get("scale"), kTreeScaleMin, kTreeScaleMax, a.scale)))
                    return why = rat + "actor " + a.id + ": \"scale\" (0.5 to 1.5) is for a large tree", false;
                r.actors.push_back(a);
            }
            if (points.over()) return why = rat + "the room's actors (its decorations aside) take " + points.text(), false;
            // a searchlight's operator (d_a_bk type 6, stand2): a bokoblin of the room whose home is within 600 units of the
            // lamp; the game links it each step (s_s_sub finds the nearest lamp within 600 of the bokoblin's home, setChildId)
            // and it works the lamp while it stands at its post (setBkControl): when it leaves its post or is defeated the lamp
            // goes still. One lamp each. When it notices Link it runs along its room path (stand2 modes 50..60, the fortress's
            // lookouts' way down from their posts), so it needs one.
            for (const auto& lamp : r.actors) {
                if (lamp.actor != "searchlight" || lamp.puzzle.operator_id.empty()) continue;
                const auto op = std::find_if(r.actors.begin(), r.actors.end(), [&](const RoomActor& b) { return b.id == lamp.puzzle.operator_id; });
                if (op == r.actors.end() || op->actor != "bokoblin")
                    return why = rat + "searchlight " + lamp.id + ": its operator \"" + lamp.puzzle.operator_id + "\" is not a bokoblin of the room", false;
                if (op->puzzle.path.empty())
                    return why = rat + "searchlight " + lamp.id + ": its operator " + op->id + " needs a \"path\": its way from its post, which it runs along when it notices Link (as the fortress's lookouts climb down)", false;
                const double dx = op->position.x - lamp.position.x, dy = op->position.y - lamp.position.y, dz = op->position.z - lamp.position.z;
                if (std::sqrt(dx * dx + dy * dy + dz * dz) >= kOperatorReach)
                    return why = rat + "searchlight " + lamp.id + ": its operator " + op->id + " is more than 6 m (600 units) from the lamp; the game links only a nearer one", false;
                for (const auto& other : r.actors)
                    if (&other != &lamp && other.actor == "searchlight" && other.puzzle.operator_id == lamp.puzzle.operator_id)
                        return why = rat + "bokoblin " + op->id + " works one searchlight", false;
                // the game moves a lookout's home to its post each step (stand2), and a group finds its enemies by their homes
                // (mod_stages.cpp group_tick): an operator in a group would count as gone from the start
                if (!op->puzzle.group.empty())
                    return why = rat + "searchlight " + lamp.id + ": its operator " + op->id + " stands at the lamp and can't be counted in a \"group\" (the game moves its home to its post)", false;
            }
            if (rv.get("water").type != Value::Null) {  // its water's level on a switch (mod_stages_water.h)
                if (r.kit_ground) return why = rat + "a kit room used as it is (\"ground\": \"kit\") has no \"water\": the water must be the ground model's col_water", false;
                if (std::string w; !parse_water(rv.get("water"), r.water, w)) return why = rat + w, false;
            }
            for (const auto& [k, x] : r.extra_materials)  // a light layer on the water moves with it: only where the room's water moves
                if (x.with_water && !r.water.given) return why = rat + "extra material " + k + ": with_water needs the room's \"water\" (water that moves on a switch)", false;
            if (const Value& cams = rv.get("cameras"); cams.type != Value::Null) {  // camera zones (mod_stages_cameras.h)
                if (cams.type != Value::Array || cams.array.size() > kMaxCameraZones)
                    return why = rat + "cameras must be a list of up to " + std::to_string(kMaxCameraZones) + " camera zones", false;
                unsigned shots = 0;
                for (const auto& cv : cams.array) {
                    CameraZone z;
                    if (std::string w; !parse_camera_zone(cv, z, w)) return why = rat + w, false;
                    for (const auto& old : r.cameras)
                        if (old.id == z.id) return why = rat + "duplicate camera zone id " + z.id, false;
                    shots += camera_shot_count(z);
                    r.cameras.push_back(std::move(z));
                }
                if (shots > kMaxCameraShots) return why = rat + "the camera zones have more than " + std::to_string(kMaxCameraShots) + " eyes in all", false;
            }
            s.rooms.push_back(std::move(r));
        }
        const Value& doors = v.get("doors");
        if (doors.type != Value::Null && (doors.type != Value::Array || doors.array.size() > kMaxDoors)) return why = at + "doors must be a list of up to " + std::to_string(kMaxDoors), false;
        for (const auto& dv : doors.array) {
            Door d;
            const Value& rr = dv.get("rooms");
            // a door in one room (as the game's doors out of a stage): the room's model goes on behind it, with an exit box
            // on that floor (a door out), or it is sealed
            const bool one_room = rr.type == Value::Array && rr.array.size() == 1;
            if (!keys(dv, {"position", "angle", "rooms", "lock", "switch", "back_switch"}) || !point(dv.get("position"), kMaxCoordinate, d.position) ||
                rr.type != Value::Array || (rr.array.size() != 2 && !one_room) || !integer(rr.array[0], 0, 63, d.a) ||
                !integer(rr.array[one_room ? 0 : 1], 0, 63, d.b))
                return why = at + "a door has a position and the two rooms it joins", false;
            if (dv.get("angle").type != Value::Null && !number(dv.get("angle"), -360, 360, d.angle)) return why = at + "invalid door angle", false;
            if (dv.get("lock").type != Value::Null) {
                d.lock = dv.get("lock").string();
                if (d.lock != "none" && d.lock != "small_key" && d.lock != "boss" && d.lock != "shutter" && d.lock != "enemies" && d.lock != "sealed")
                    return why = at + "a door's lock is none, small_key, boss, shutter, enemies or sealed", false;
            }
            if ((d.a == d.b && !one_room) || d.a >= s.rooms.size() || d.b >= s.rooms.size()) return why = at + "a door joins two different rooms of the stage", false;
            if (d.lock == "shutter") {
                std::string w;
                if (!parse_switch(dv.get("switch"), d.shutter, w, "switch"))
                    return why = at + "a shutter opens on a switch: \"switch\" a switch name or 0.." + std::to_string(kOwnSwitches - 1), false;
            } else if (dv.get("switch").type != Value::Null)
                return why = at + "only a shutter takes a switch", false;
            if (dv.get("back_switch").type != Value::Null) {
                std::string w;
                if (d.lock == "sealed" || d.lock == "boss") return why = at + "a " + d.lock + " door has no back bars", false;
                if (!parse_switch(dv.get("back_switch"), d.back, w, "back_switch")) return why = at + w, false;
            }
            s.doors.push_back(d);
        }
        // door spawns: Link starts in the doorway of a plain door of the spawn's room and comes through it into the
        // room on its other side. Measured in the game: the door's event takes him to the room on the door's other side
        // from the spawn's room (facing the other way he dashed into the spawn's own room, which then was no longer his,
        // and fell through it); in the doorway itself, as Nintendo's spawns stand (on the seam 8 units off he slipped).
        for (auto& r : s.rooms)
            for (auto& sp : r.spawns) {
                if (sp.start != "door") continue;
                const std::string sat = at + "spawn " + std::to_string(sp.point) + ": ";
                if (sp.door < 0 || size_t(sp.door) >= s.doors.size()) return why = sat + "the stage has no door " + std::to_string(sp.door) + " (doors 0.." + std::to_string(int(s.doors.size()) - 1) + ")", false;
                const Door& d = s.doors[size_t(sp.door)];
                if ((d.a != r.room && d.b != r.room) || d.a == d.b)
                    return why = sat + "door " + std::to_string(sp.door) + " is not a door between room " + std::to_string(r.room) + " and another room", false;
                if (d.lock != "none" || d.back.given())
                    return why = sat + "Link comes in through a plain door (lock none, no back bars): the game's door opens for him, a lock or bars would stay shut", false;
                // he faces the other room: from room a (the door's front, the side `angle` faces) he faces its back
                sp.angle = std::fmod(d.angle + (d.a == r.room ? 180.0 : 0.0) + 360.0, 360.0);
                if (sp.angle > 180) sp.angle -= 360;
                sp.position = d.position;
            }
        const Value& entries = v.get("entries");
        if (entries.type != Value::Null && (entries.type != Value::Array || entries.array.size() > kMaxEntries)) return why = at + "entries must be a list of up to " + std::to_string(kMaxEntries), false;
        for (const auto& nv : entries.array) {
            Entry n;
            const Value& to = nv.get("to");
            if (!keys(nv, {"id", "stage", "room", "position", "size", "to", "style", "height", "then"}))
                return why = at + "an entry has an id, a place in the game and the spawn it leads to (" + unknown_key(nv, {"id", "stage", "room", "position", "size", "to", "style", "height", "then"}) + ")", false;
            if (!id(nv.get("id"))) return why = at + id_problem("an entry", nv.get("id")), false;
            n.id = nv.get("id").text;
            if (nv.get("stage").type != Value::String || !game_stage_name(nv.get("stage").text) || !integer(nv.get("room"), 0, 63, n.room))
                return why = at + "entry " + n.id + ": stage and room name a room of the game", false;
            n.stage = nv.get("stage").text;
            if (!point(nv.get("position"), kMaxWorld, n.position) || !point(nv.get("size"), 5000, n.size) || n.size.x < 10 || n.size.y < 10 || n.size.z < 10)
                return why = at + "entry " + n.id + ": a position and a size (10..5000 units each way)", false;
            if (!keys(to, {"room", "point"}) || !integer(to.get("room"), 0, 63, n.to_room) || !integer(to.get("point"), 0, 99, n.to_point))
                return why = at + "entry " + n.id + ": \"to\" is a room and spawn point of the stage", false;
            if (nv.get("style").type != Value::Null) {
                n.style = nv.get("style").string();
                if (n.style != "walk" && n.style != "updraft" && n.style != "hole") return why = at + "entry " + n.id + ": style is walk, updraft or hole", false;
            }
            if (nv.get("height").type != Value::Null) {
                const Value& h = nv.get("height");
                if (n.style != "updraft") return why = at + "entry " + n.id + ": only an updraft has a height", false;
                if (h.type != Value::Number || !(h.number >= 200 && h.number <= 5000)) return why = at + "entry " + n.id + ": height is 200..5000 units", false;
                n.height = h.number;
            }
            if (std::string w; !parse_then(m, nv.get("then"), n.then, w)) return why = at + "entry " + n.id + ": then: " + w, false;
            for (const auto& old : s.entries)
                if (old.id == n.id) return why = at + "duplicate entry id", false;
            s.entries.push_back(n);
        }
        const Value& joins = v.get("joins");
        if (joins.type != Value::Null && (joins.type != Value::Array || joins.array.size() > 32)) return why = at + "joins must be a list of up to 32 room pairs", false;
        for (const auto& jv : joins.array) {
            unsigned a = 0, b = 0;
            if (jv.type != Value::Array || jv.array.size() != 2 || !integer(jv.array[0], 0, 63, a) || !integer(jv.array[1], 0, 63, b) || a == b || a >= s.rooms.size() ||
                b >= s.rooms.size())
                return why = at + "a join is two different rooms of the stage", false;
            s.joins.push_back({a, b});
        }
        if (const auto problem = loaded_actor_problem(s); !problem.empty()) return why = at + problem, false;
        const Value& warps = v.get("warps");
        if (warps.type != Value::Null && (warps.type != Value::Array || warps.array.size() > kMaxWarps)) return why = at + "warps must be a list of up to " + std::to_string(kMaxWarps), false;
        for (const auto& wv : warps.array) {
            Warp w;
            if (!keys(wv, {"id", "room", "position", "size", "to", "after", "then"}))
                return why = at + "warp " + wv.get("id").string() + ": " + unknown_key(wv, {"id", "room", "position", "size", "to", "after", "then"}), false;
            if (!id(wv.get("id"))) return why = at + id_problem("a warp", wv.get("id")), false;
            if (!integer(wv.get("room"), 0, 63, w.room) || w.room >= s.rooms.size())
                return why = at + "warp " + wv.get("id").text + ": \"room\" is a room of the stage", false;
            w.id = wv.get("id").text;
            if (!point(wv.get("position"), kMaxCoordinate, w.position) || !point(wv.get("size"), 5000, w.size) || w.size.x < 10 || w.size.y < 10 || w.size.z < 10)
                return why = at + "warp " + w.id + ": a position and a size (10..5000 units each way)", false;
            w.to = s.entrance;
            if (wv.get("to").type != Value::Null && !parse_place(wv.get("to"), true, w.to)) return why = at + "warp " + w.id + ": invalid place it leads to", false;
            if (wv.get("after").type != Value::Null) {
                w.after = wv.get("after").string();
                bool chest = false;
                for (const auto& r : s.rooms)
                    for (const auto& a : r.actors) chest |= a.id == w.after && a.actor == "chest";
                if (!chest) return why = at + "warp " + w.id + ": \"after\" names a chest of the stage (its id)", false;
            }
            if (std::string t; !parse_then(m, wv.get("then"), w.then, t)) return why = at + "warp " + w.id + ": then: " + t, false;
            for (const auto& old : s.warps)
                if (old.id == w.id) return why = at + "duplicate warp id", false;
            s.warps.push_back(w);
        }
        const Value& checkpoints = v.get("checkpoints");
        if (checkpoints.type != Value::Null && (checkpoints.type != Value::Array || checkpoints.array.size() > kMaxCheckpoints))
            return why = at + "checkpoints must be a list of up to " + std::to_string(kMaxCheckpoints), false;
        for (const auto& cv : checkpoints.array) {
            Checkpoint c;
            if (!keys(cv, {"id", "room", "position", "size", "angle"}))
                return why = at + "checkpoint " + cv.get("id").string() + ": " + unknown_key(cv, {"id", "room", "position", "size", "angle"}), false;
            if (!id(cv.get("id"))) return why = at + id_problem("a checkpoint", cv.get("id")), false;
            c.id = cv.get("id").text;
            if (!integer(cv.get("room"), 0, 63, c.room) || c.room >= s.rooms.size()) return why = at + "checkpoint " + c.id + ": \"room\" is a room of the stage", false;
            if (!point(cv.get("position"), kMaxCoordinate, c.position)) return why = at + "checkpoint " + c.id + ": a position {x, y, z}", false;
            c.size = {400, 300, 400};
            if (cv.get("size").type != Value::Null && (!point(cv.get("size"), 5000, c.size) || c.size.x < 50 || c.size.y < 50 || c.size.z < 50))
                return why = at + "checkpoint " + c.id + ": its size is 50..5000 units each way", false;
            if (cv.get("angle").type != Value::Null && !number(cv.get("angle"), -360, 360, c.angle)) return why = at + "checkpoint " + c.id + ": invalid angle", false;
            for (const auto& old : s.checkpoints)
                if (old.id == c.id) return why = at + "duplicate checkpoint id", false;
            s.checkpoints.push_back(c);
        }
        {  // the game stages the lights borrow rows from (each one's stage file is read at build time)
            std::set<std::string> borrowed;
            if (!s.light_stage.empty()) borrowed.insert(s.light_stage);
            for (const auto& [k, l] : s.lights)
                if (!l.stage.empty()) borrowed.insert(l.stage);
            for (const auto& r : s.rooms)
                if (!r.light.stage.empty()) borrowed.insert(r.light.stage);
            if (borrowed.size() > kMaxLightStages) return why = at + "the lights borrow from more than " + std::to_string(kMaxLightStages) + " stages of the game", false;
        }
        out.push_back(std::move(s));
    }
    // chests and doors take their flags and switches per save group, in the order they are declared (a save
    // keeps them by number: keep the order when a package changes)
    {
        std::map<std::string, unsigned> chests, switches;
        for (auto& s : out) {
            unsigned& chest = chests[s.save_group];
            unsigned& sw = switches.emplace(s.save_group, kFirstDoorSwitch).first->second;
            for (auto& r : s.rooms)
                for (auto& a : r.actors)
                    if (a.actor == "chest") {
                        if (chest >= kMaxChests) return why = "save group " + s.save_group + ": more than 32 chests", false;
                        a.flag = chest++;
                    }
            for (auto& w : s.warps)
                for (const auto& r : s.rooms)
                    for (const auto& a : r.actors)
                        if (!w.after.empty() && a.id == w.after) w.after_flag = int(a.flag);
            for (auto& d : s.doors)
                if (d.lock == "small_key" || d.lock == "boss") {
                    if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors", false;
                    d.switch_no = sw--;
                }
            // an enemy whose defeat runs story actions: the game's own defeat switch (the enemy sets it when it
            // falls and stays gone afterwards), from the same numbers as the locked doors
            for (auto& r : s.rooms)
                for (auto& a : r.actors)
                    if (a.actor != "chest" && !a.then.empty()) {
                        if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors and enemies with \"then\"", false;
                        a.defeat_switch = sw--;
                    }
            // the switches the game sets for itself: an enemies door's (its bars stay open once the room is cleared) and a
            // chest's that appears when the enemies are defeated, from the same numbers; a sealed door's never comes on
            for (auto& d : s.doors)
                if (d.lock == "enemies") {
                    if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors, enemies doors and enemies chests", false;
                    d.switch_no = sw--;
                } else if (d.lock == "sealed")
                    d.switch_no = kNeverSwitch;
            for (auto& r : s.rooms)
                for (auto& a : r.actors)
                    if (a.actor == "chest" && a.puzzle.enemies) {
                        if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors, enemies doors and enemies chests", false;
                        a.puzzle.enemies_switch = sw--;
                    }
            // an earth shutter that waits for a group's enemies: the switch the group's ALLdie sets (the game sets it)
            for (auto& r : s.rooms)
                for (auto& a : r.actors)
                    if (gate_kind(a.actor) && !a.gate.group.empty()) {
                        if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors, enemies doors, enemies chests and group shutters", false;
                        a.gate.group_switch = sw--;
                    }
            // a water's camera shot: the event tag's own switch (it plays once; mod_stages_water.h), after the others
            for (auto& r : s.rooms)
                if (r.water.given && r.water.has_camera) {
                    if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors, enemies doors, enemies chests and water shots", false;
                    r.water.shown_switch = sw--;
                }
        }
        // the crystal switches' shots, after all the others: a "camera" added to a crystal moves no other number
        for (auto& s : out)
            for (auto& r : s.rooms)
                for (auto& a : r.actors)
                    if (a.puzzle.camera.given) {
                        unsigned& sw = switches.at(s.save_group);
                        if (sw < kOwnSwitches) return why = "save group " + s.save_group + ": too many locked doors, enemies doors, enemies chests, water shots and crystal shots", false;
                        a.puzzle.shown_switch = sw--;
                    }
    }
    // the package's own switches: names and numbers 0..63, per save group (switch_plan)
    {
        std::set<std::string> groups;
        for (const auto& s : out) groups.insert(s.save_group);
        for (const auto& g : groups) {
            SwitchPlan plan;
            for (auto& s : out) {
                if (s.save_group != g) continue;
                for (const auto& [k, n] : s.pinned_switches) {
                    auto it = plan.pinned.find(k);
                    if (it != plan.pinned.end() && it->second != n) return why = "save group " + g + ": switch \"" + k + "\" has two numbers in \"switches\"", false;
                    for (const auto& [k2, n2] : plan.pinned)
                        if (k2 != k && n2 == n) return why = "save group " + g + ": switches \"" + k + "\" and \"" + k2 + "\" have the same number " + std::to_string(n), false;
                    plan.pinned[k] = n;
                }
                for (auto& r : s.rooms)
                    for (auto& a : r.actors) {
                        if (a.actor == "searchlight") plan.reserved.insert(kSearchlightSwitch);  // it turns switch 0 on
                        // a Bokoblin's or Darknut's own death switch: the game reads 0 as none (d_a_bk, d_a_tn: "!= 0"), so
                        // a switch it sets never gets 0
                        if ((a.actor == "bokoblin" || a.actor == "darknut") && a.puzzle.sets.given()) plan.reserved.insert(kDeathSwitchNone);
                        for (SwitchRef* ref : switch_refs(a.puzzle)) plan.refs.push_back(ref);
                        if (gate_kind(a.actor)) plan.refs.push_back(&a.gate.sw);
                        for (SwitchRef* ref : moving_switch_refs(a.moving)) plan.refs.push_back(ref);
                        if (a.actor == "and_switch") {
                            std::vector<SwitchRef*> row;
                            for (auto& in : a.puzzle.inputs) row.push_back(&in);
                            plan.rows.push_back(row);
                        }
                    }
                for (auto& d : s.doors) plan.refs.push_back(&d.shutter), plan.refs.push_back(&d.back);
                for (auto& r : s.rooms)
                    if (r.water.given) plan.refs.push_back(&r.water.sw);
            }
            std::map<std::string, unsigned> names;
            if (std::string w; !allocate_switches(plan, names, w)) return why = "save group " + g + ": " + w, false;
            for (auto& s : out) {
                if (s.save_group != g) continue;
                s.switches = names;
                for (auto& d : s.doors)
                    if (d.lock == "shutter") d.switch_no = d.shutter.value;
                // a timed crystal switch or torch that feeds an AND stays on for good once the AND is done, unless "hold" says
                for (auto& r : s.rooms)
                    for (auto& a : r.actors) {
                        if (!(a.puzzle.seconds > 0) || a.puzzle.hold.given() || !a.puzzle.sets.given()) continue;
                        for (const auto& o : out)
                            if (o.save_group == g)
                                for (const auto& orr : o.rooms)
                                    for (const auto& b : orr.actors)
                                        if (b.actor == "and_switch" && !a.puzzle.hold.given())
                                            for (const auto& in : b.puzzle.inputs)
                                                if (in.value == a.puzzle.sets.value) a.puzzle.hold = b.puzzle.sets;
                    }
                // an AND's inputs in a row (numbers the package gave)
                for (auto& r : s.rooms)
                    for (auto& a : r.actors)
                        if (a.actor == "and_switch") {
                            PuzzleNative pn;
                            if (std::string w; !puzzle_native(a.actor, a.puzzle, pn, w)) return why = "stage " + s.id + ": actor " + a.id + ": " + w, false;
                        }
            }
        }
    }
    // keys: a small-key door needs a small key, a boss door the boss key, somewhere in the save group
    for (auto& s : out) {
        auto items = [&](const std::string& item) {
            unsigned n = 0;
            for (const auto& o : out)
                if (o.save_group == s.save_group)
                    for (const auto& r : o.rooms)
                        for (const auto& a : r.actors) n += a.actor == "chest" && a.item == item;
            return n;
        };
        unsigned small_doors = 0;
        for (const auto& d : s.doors) {
            small_doors += d.lock == "small_key";
            if (d.lock == "boss" && !items("boss_key")) return why = "stage " + s.id + ": a boss door needs a boss key in a chest of the save group", false;
        }
        if (small_doors && !items("small_key")) return why = "stage " + s.id + ": a small-key door needs a small key in a chest of the save group", false;
        s.keys = small_doors || items("small_key");
    }
    // places inside the package: rooms and spawns that exist
    auto spawn_of = [&](const Stage& s, unsigned room, unsigned point) {
        return room < s.rooms.size() && std::any_of(s.rooms[room].spawns.begin(), s.rooms[room].spawns.end(), [&](const Spawn& sp) { return sp.point == point; });
    };
    for (const auto& s : out) {
        for (const auto& r : s.rooms)
            for (const auto& e : r.exits) {
                if (!e.to.own) continue;
                const Stage* target = &s;
                if (!e.to.stage.empty()) {
                    auto it = std::find_if(out.begin(), out.end(), [&](const Stage& o) { return o.id == e.to.stage; });
                    if (it == out.end()) return why = "stage " + s.id + ": exit " + e.id + " leads to a stage the package does not declare", false;
                    target = &*it;
                }
                if (!spawn_of(*target, e.to.room, e.to.point)) return why = "stage " + s.id + ": exit " + e.id + " leads to a spawn its stage does not have", false;
            }
        for (const auto& r : s.rooms)  // a searchlight's catch: where it sends Link
            for (const auto& a : r.actors) {
                if (!a.puzzle.caught || !a.caught.own) continue;
                const Stage* target = &s;
                if (!a.caught.stage.empty()) {
                    auto it = std::find_if(out.begin(), out.end(), [&](const Stage& o) { return o.id == a.caught.stage; });
                    if (it == out.end()) return why = "stage " + s.id + ": searchlight " + a.id + " sends Link to a stage the package does not declare", false;
                    target = &*it;
                }
                if (!spawn_of(*target, a.caught.room, a.caught.point))
                    return why = "stage " + s.id + ": searchlight " + a.id + " sends Link to a spawn its stage does not have", false;
            }
        for (const auto& n : s.entries) {
            if (!spawn_of(s, n.to_room, n.to_point)) return why = "stage " + s.id + ": entry " + n.id + " leads to a spawn the stage does not have", false;
            // a hole: Link falls in, so he arrives falling from above, as from the game's own holes
            if (n.style == "hole")
                for (const auto& sp : s.rooms[n.to_room].spawns)
                    if (sp.point == n.to_point && sp.start != "fall") return why = "stage " + s.id + ": hole " + n.id + " leads to a spawn that isn't a \"fall\" spawn", false;
        }
        for (const auto& w : s.warps)
            if (w.to.own) {
                const Stage* target = &s;
                if (!w.to.stage.empty()) {
                    auto it = std::find_if(out.begin(), out.end(), [&](const Stage& o) { return o.id == w.to.stage; });
                    if (it == out.end()) return why = "stage " + s.id + ": warp " + w.id + " leads to a stage the package does not declare", false;
                    target = &*it;
                }
                if (!spawn_of(*target, w.to.room, w.to.point)) return why = "stage " + s.id + ": warp " + w.id + " leads to a spawn its stage does not have", false;
            }
        // every room can be reached: from where Link comes in (the entries' rooms, room 0 without entries, the
        // rooms the package's other stages lead to), through doors, joins and exits inside the stage
        std::vector<bool> reached(s.rooms.size(), false);
        std::vector<unsigned> todo;
        auto reach = [&](unsigned room) {
            if (room < reached.size() && !reached[room]) reached[room] = true, todo.push_back(room);
        };
        if (s.entries.empty()) reach(0);
        for (const auto& n : s.entries) reach(n.to_room);
        for (const auto& o : out)
            for (const auto& r : o.rooms)
                for (const auto& e : r.exits)
                    if (&o != &s && e.to.own && e.to.stage == s.id) reach(e.to.room);
        while (!todo.empty()) {
            const unsigned room = todo.back();
            todo.pop_back();
            for (const auto& d : s.doors) {
                if (d.a == room) reach(d.b);
                if (d.b == room) reach(d.a);
            }
            for (const auto& [a, b] : s.joins) {
                if (a == room) reach(b);
                if (b == room) reach(a);
            }
            for (const auto& e : s.rooms[room].exits)
                if (e.to.own && e.to.stage.empty()) reach(e.to.room);
        }
        for (unsigned room = 0; room < reached.size(); ++room)
            if (require_reachable && !reached[room])
                return why = "stage " + s.id + ": room " + std::to_string(room) + " can't be reached (no door, join, exit or entry leads to it)", false;
    }
    return true;
}

// The switches the game sets for itself in a stage (parse gives them, from 127 down, per save group): what owns each,
// for list_stages and the docs' "Switch numbers" (an author testing by hand turns them with set_stage_switch). A
// small-key or boss door's (it stays unlocked), an enemy's with "then" (its defeat), an enemies door's (its bars stay
// open once the room is cleared), an enemies chest's (it stays), a sealed door's (0xBF, never on).
struct GameSwitch {
    unsigned number = 0;
    std::string owner, what;  // "doors/3", "rooms/1/actors/2"; plain words
};
inline std::vector<GameSwitch> game_switches(const Stage& s) {
    std::vector<GameSwitch> out;
    for (size_t d = 0; d < s.doors.size(); ++d) {
        const Door& door = s.doors[d];
        const std::string rooms = door.a == door.b ? "room " + std::to_string(door.a) : "rooms " + std::to_string(door.a) + "-" + std::to_string(door.b);
        if (door.lock == "small_key") out.push_back({door.switch_no, "doors/" + std::to_string(d), "small-key door (" + rooms + "): unlocked"});
        else if (door.lock == "boss") out.push_back({door.switch_no, "doors/" + std::to_string(d), "boss door (" + rooms + "): unlocked"});
        else if (door.lock == "enemies") out.push_back({door.switch_no, "doors/" + std::to_string(d), "enemies door (" + rooms + "): room " + std::to_string(door.a) + " cleared, its bars open"});
        else if (door.lock == "sealed") out.push_back({door.switch_no, "doors/" + std::to_string(d), "sealed door (" + rooms + "): never on"});
    }
    for (size_t r = 0; r < s.rooms.size(); ++r)
        for (size_t i = 0; i < s.rooms[r].actors.size(); ++i) {
            const RoomActor& a = s.rooms[r].actors[i];
            const std::string field = "rooms/" + std::to_string(r) + "/actors/" + std::to_string(i);
            if (a.defeat_switch) out.push_back({a.defeat_switch, field, a.actor + " " + a.id + ": defeated (its \"then\")"});
            if (a.actor == "chest" && a.puzzle.enemies) out.push_back({a.puzzle.enemies_switch, field, "chest " + a.id + ": appeared (room " + std::to_string(r) + "'s enemies defeated)"});
            if (gate_kind(a.actor) && !a.gate.group.empty())
                out.push_back({a.gate.group_switch, field, a.actor + " " + a.id + ": open (group " + a.gate.group + "'s enemies defeated)"});
            if (a.puzzle.camera.given) out.push_back({a.puzzle.shown_switch, field, "crystal_switch " + a.id + ": its camera shot shown"});
        }
    for (size_t r = 0; r < s.rooms.size(); ++r)
        if (s.rooms[r].water.given && s.rooms[r].water.has_camera)
            out.push_back({s.rooms[r].water.shown_switch, "rooms/" + std::to_string(r) + "/water", "room " + std::to_string(r) + "'s water: its camera shot shown"});
    std::sort(out.begin(), out.end(), [](const GameSwitch& x, const GameSwitch& y) { return x.number > y.number; });
    return out;
}

// The placed actor of a stage's room that the game made at (x, y, z): the actor's home is the place its room table gives
// it, so an actor of the manifest is found by its room and that place (within 2 units: the table stores floats). The
// guest mods' tag (mod_stages.h actor_tag). An enemy wins over another actor at the same place (an Armos standing on a
// floor switch: the hooks that ask are an enemy's). nullptr when none is there.
// A patrolling Bokoblin of a mod stage that gives "sight_m": its patrol notices Link at its own sight distance. The
// game's patrol (d_a_bk jyunkai / path_run, in Bk_move) reads the shared l_bkHIO notice distance (10 m) and not the
// actor's sight byte, which only a standing one uses; the port puts the byte's distance there for this actor's
// execute (mod_stages::PatrolSight). A patrol without "sight_m" and the game's own Bokoblins keep the game's 10 m.
inline bool patrol_sight(const RoomActor& a) { return a.actor == "bokoblin" && !a.puzzle.path.empty() && a.puzzle.sight > 0; }
// the notice distance (game units) a Bokoblin's sight byte gives (tens of units), 0 for 0xFF (the game's own)
inline float sight_distance(uint8_t byte) { return byte == 0xFF ? 0.f : float(byte) * 10.f; }

inline const RoomActor* placed_actor(const Stage& s, unsigned room, double x, double y, double z) {
    if (room >= s.rooms.size()) return nullptr;
    const RoomActor* best = nullptr;
    double best_d = 2.0 * 2.0;
    bool best_enemy = false;
    for (const auto& a : s.rooms[room].actors) {
        const double dx = a.position.x - x, dy = a.position.y - y, dz = a.position.z - z, d = dx * dx + dy * dy + dz * dz;
        if (d > 2.0 * 2.0) continue;
        const bool enemy = stage_enemy(a.actor);
        if (!best || (enemy && !best_enemy) || (enemy == best_enemy && d < best_d)) best = &a, best_d = d, best_enemy = enemy;
    }
    return best;
}

// The stage's game name: "Z" and six base-36 digits of a hash of the package and stage ids; on the rare
// collision with a stage that exists (taken), the next of a sequence. The same package and stage get the
// same name on every machine and in every session (saves and save states name it).
inline uint64_t fnv1a(const std::string& s, uint64_t h = 1469598103934665603ull) {
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}
inline std::string allocate_name(const std::string& mod, const std::string& stage, const std::function<bool(const std::string&)>& taken) {
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    for (unsigned attempt = 0; attempt < 1000; ++attempt) {
        uint64_t h = fnv1a(mod + std::string(1, '\0') + stage + (attempt ? std::string(1, '\0') + std::to_string(attempt) : std::string()));
        std::string name = "Z";
        for (int i = 0; i < 6; ++i) {
            name += digits[h % 36];
            h /= 36;
        }
        if (!taken(name)) return name;
    }
    return {};
}
inline bool allocated_name(const std::string& s) {
    return s.size() == 7 && s[0] == 'Z' && std::all_of(s.begin() + 1, s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
}

// The key of a stage in the mod save area (story_mail::Book records): a 16-bit hash of the package and stage ids.
inline uint16_t save_key(const std::string& mod, const std::string& stage) {
    const uint64_t h = fnv1a(mod + std::string(1, '\0') + stage + std::string(1, '\0') + "stage");
    return uint16_t((h >> 48) ^ (h >> 32) ^ (h >> 16) ^ h);
}

// The builder's recipe (stage_builder.py, format 1). names: the package's stage ids -> their game names;
// ground: a package file's path (the ground model, a texture's PNG) -> its file on this machine.
inline Value recipe(const Stage& s, const std::string& name, const std::map<std::string, std::string>& names,
                    const std::function<std::string(const std::string&)>& ground) {
    auto vec = [](const Point& p) {
        Value v;
        v.type = Value::Array;
        v.array = {Value(p.x), Value(p.y), Value(p.z)};
        return v;
    };
    // the game's ALLdie for a group (mod_stages_puzzle.h alldie_params): kAlldieLift above `at` (its owner's place: the
    // enemy or the shutter it waits for; not on it, so the port never takes it for its owner), setting switch `sw`
    auto alldie_entry = [&](const Point& at, unsigned sw) {
        Value e;
        e["tag"] = "ACTR";
        e["name"] = "ALLdie";
        e["params"] = Value(double(alldie_params(sw, true)));
        e["position"] = vec(Point{at.x, at.y + kAlldieLift, at.z});
        e["angle"] = Value(0.0);
        e["angle_x"] = Value(0.0);
        e["angle_z"] = Value(65535.0);
        return e;
    };
    auto place = [&](const Place& p) {
        Value v;
        v["stage"] = !p.own ? p.stage : p.stage.empty() ? name : names.at(p.stage);
        v["room"] = Value(double(p.room));
        v["point"] = Value(double(p.point));
        return v;
    };
    Value r;
    r["format"] = Value(1);
    r["name"] = name;
    r["template"] = s.template_stage;
    if (!s.light_stage.empty() || s.light_fields.fields() || s.light_fields.vector()) {
        r["light"] = light_value(s.light_fields);
        if (!s.light_stage.empty()) {
            r["light"]["stage"] = s.light_stage;
            r["light"]["room"] = Value(double(s.light_room));
        }
    }
    if (!s.lights.empty()) {
        Value& lights = r["lights"];
        lights.type = Value::Object;
        for (const auto& [k, l] : s.lights) lights[k] = light_value(l);
    }
    r["kind"] = s.kind;
    r["entrance"] = place(s.entrance);
    r["keys"] = Value(s.keys);
    r["map_mode"] = Value(s.map ? 1 : 0);
    const GatePlan gates = gate_plan(s);
    if (!gates.events.empty()) r["events"] = gate_events_value(gates);
    for (const auto& room : s.rooms) {  // the water shots (mod_stages_water.h): a map event each, seen from the tag at the target
        if (!room.water.given || !room.water.has_camera) continue;
        const WaterFields& w = room.water;
        if (r.get("events").type != Value::Array) r["events"].type = Value::Array;
        r["events"].array.push_back(shot_event_value(water_event_name(room.room), w.camera_target, 0, w.camera_position, w.camera_target, w.seconds));
    }
    // a searchlight that catches Link orders the fortress's catch events by name (stage_events.search_event)
    // (or the stage asks for them: a mod's own lamp plays the catch through wwhd_search_find)
    if (s.search_events || std::any_of(s.rooms.begin(), s.rooms.end(), [](const auto& room) {
            return std::any_of(room.actors.begin(), room.actors.end(), [](const RoomActor& a) { return a.actor == "searchlight" && a.puzzle.caught; });
        })) {
        if (r.get("events").type != Value::Array) r["events"].type = Value::Array;
        for (const auto& [kind, name] : kSearchCatchEvents) {
            Value e;
            e["name"] = name;
            e["search"] = kind;
            r["events"].array.push_back(e);
        }
    }
    std::map<const RoomActor*, std::string> crystal_events;  // the crystal switches' shots (mod_stages_puzzle.h): a map event each
    for (const auto& room : s.rooms)
        for (const auto& a : room.actors) {
            if (!a.puzzle.camera.given) continue;
            const CameraShot& shot = a.puzzle.camera;
            const std::string event = crystal_event_name(unsigned(crystal_events.size()));
            crystal_events[&a] = event;
            Value e = shot_event_value(event, {a.position.x, a.position.y, a.position.z}, a.angle, shot.position, shot.target, shot.seconds);
            e["staff"]["name"] = "SWITCH";  // the crystal's own cuts: it turns on when the camera has arrived
            e["staff"]["type"] = Value(10.0);
            Value& acts = e["staff"]["actions"];
            acts.type = Value::Array;
            acts.array.push_back(Value("CHANGE"));
            if (r.get("events").type != Value::Array) r["events"].type = Value::Array;
            r["events"].array.push_back(e);
        }
    Value& rooms = r["rooms"];
    rooms.type = Value::Array;
    for (const auto& room : s.rooms) {
        Value v;
        v["room"] = Value(double(room.room));
        Value& kit = v["kit"];
        kit["stage"] = room.kit_stage.empty() ? s.template_stage : room.kit_stage;
        kit["room"] = Value(double(room.kit));
        v["ground"] = room.kit_ground ? std::string() : ground(room.ground);
        v["kit_ground"] = Value(room.kit_ground);
        v["floor"] = Value(double(room.floor));
        if (!room.light_name.empty()) v["light"] = room.light_name;
        else if (!room.light.empty()) v["light"] = light_value(room.light);
        if (!room.material.empty()) v["material"] = room.material;
        Value& mats = v["materials"];
        mats.type = Value::Object;
        for (const auto& [k, m] : room.materials) mats[k] = m;
        if (!room.surfaces.empty()) {
            Value& sf = v["surfaces"];
            sf.type = Value::Object;
            for (const auto& [k, x] : room.surfaces) sf[k] = surface_value(x);
        }
        if (!room.textures.empty()) {
            Value& tex = v["textures"];
            tex.type = Value::Object;
            for (const auto& [k, png] : room.textures) tex[k] = ground(png);  // the package file on this machine
        }
        if (!room.extra_materials.empty()) {
            Value& xs = v["extra_materials"];
            xs.type = Value::Object;
            for (const auto& [name, x] : room.extra_materials) {
                Value e;
                e["from"] = x.from;
                Value& tex = e["textures"];
                tex.type = Value::Object;
                for (const auto& [k, png] : x.textures) tex[k] = ground(png);
                if (x.scroll) {
                    Value& sc = e["scroll"];
                    sc.type = Value::Object;
                    if (x.scroll_u) sc["u"] = Value(x.scroll_u);
                    if (x.scroll_v) sc["v"] = Value(x.scroll_v);
                    if (x.wobble_seconds) {
                        Value& wb = sc["wobble"];
                        wb["seconds"] = Value(x.wobble_seconds);
                        if (x.wobble_u) wb["u"] = Value(x.wobble_u);
                        if (x.wobble_v) wb["v"] = Value(x.wobble_v);
                    }
                }
                if (!x.blend.empty()) e["blend"] = x.blend;
                if (!x.moves_like.empty()) e["moves_like"] = x.moves_like;
                if (x.with_water) e["with_water"] = Value(true);  // (only when set: other rooms' recipes stay the same bytes)
                xs[name] = e;
            }
        }
        if ((room.pack_all && !(room.textures.empty() && room.extra_materials.empty())) || !room.packed.empty()) {
            Value& packed = v["packed_textures"];
            packed["version"] = Value(double(picture_packer::kVersion));
            if (room.pack_all) packed["pictures"] = Value(true);
            else {
                Value& files = packed["pictures"];
                files.type = Value::Array;
                for (const auto& png : room.packed) files.array.push_back(Value(ground(png)));
            }
        }
        Value& spawns = v["spawns"];
        spawns.type = Value::Array;
        for (const auto& sp : room.spawns) {
            Value e;
            e["point"] = Value(double(sp.point));
            e["position"] = vec(sp.position);
            e["angle"] = Value(sp.angle);
            e["start"] = sp.start;
            spawns.array.push_back(e);
        }
        Value& exits = v["exits"];
        exits.type = Value::Array;
        for (const auto& x : room.exits) {
            Value e;
            e["min"] = vec(x.min);
            e["max"] = vec(x.max);
            e["to"] = place(x.to);
            exits.array.push_back(e);
        }
        Value& actors = v["actors"];
        actors.type = Value::Array;
        for (const auto& a : room.actors) {
            if (gate_kind(a.actor)) {  // a gate (mod_stages_events.h): its map event's number goes in by the builder
                const size_t ai = size_t(&a - room.actors.data());
                std::string why;
                GateNative g;
                if (!gate_native(a.actor, a.variant, a.gate, g, why)) continue;  // parse checked it
                Value e;
                e["tag"] = "ACTR";
                e["name"] = g.name;
                e["params"] = Value(double(g.params));
                e["position"] = vec(a.position);
                e["angle"] = Value(a.angle);
                e["angle_x"] = Value(0.0);
                e["angle_z"] = Value(0.0);  // as the game places them (rotation x and z 0)
                const auto it = gates.map_event.find({size_t(&room - s.rooms.data()), ai});
                if (g.evnt_shift >= 0 && it != gates.map_event.end()) {
                    e["evnt"] = it->second;
                    e["evnt_shift"] = Value(double(g.evnt_shift));
                }
                actors.array.push_back(e);
                if (!a.gate.group.empty()) actors.array.push_back(alldie_entry(a.position, a.gate.group_switch));  // its group's ALLdie
                continue;
            }
            NativeActor n;
            std::string why;
            if (moving_kind(a.actor)) {  // the moving platforms and traps (mod_stages_moving.h)
                MovingNative mn;
                if (!moving_native(a.actor, a.moving, {a.position.x, a.position.y, a.position.z}, mn, why)) continue;  // parse checked it
                Value e;
                e["tag"] = "ACTR";
                e["name"] = mn.name;
                e["params"] = Value(double(mn.params));
                e["position"] = vec(a.position);
                e["angle"] = Value(mn.keep_angle ? a.angle : 0.0);
                e["angle_x"] = Value(double(mn.angle_x));
                e["angle_z"] = Value(double(mn.angle_z));
                if (!mn.path.empty()) {  // its room path, absolute points
                    Value& path = e["path"];
                    path.type = Value::Array;
                    for (const auto& pt : mn.path) {
                        Value q;
                        q.type = Value::Array;
                        q.array = {Value(std::round(pt[0])), Value(std::round(pt[1])), Value(std::round(pt[2])), Value(pt[3])};
                        path.array.push_back(q);
                    }
                    e["path_byte"] = Value(double(mn.path_byte));
                    if (mn.path_loop) e["path_loop"] = Value(true);
                }
                actors.array.push_back(e);
                continue;
            }
            if (decor_kind(a.actor)) {  // the decorations and ambient effects (mod_stages_decor.h)
                DecorNative dn;
                if (!decor_native(a.actor, a.variant, a.decor, dn, why)) continue;  // parse checked it
                n.tag = dn.tag, n.name = dn.name, n.params = dn.params, n.angle_x = dn.angle_x, n.angle_z = dn.angle_z, n.scaled = dn.scaled;
                std::copy(dn.scale, dn.scale + 3, n.scale);
            } else if (puzzle_kind(a.actor)) {  // the puzzle kit and the decoration (mod_stages_puzzle.h)
                PuzzleNative pn;
                if (!puzzle_native(a.actor, a.puzzle, pn, why)) continue;  // parse checked it
                n.tag = pn.tag, n.name = pn.name, n.params = pn.params, n.angle_x = pn.angle_x, n.angle_z = pn.angle_z, n.scaled = pn.scaled;
                std::copy(pn.scale, pn.scale + 3, n.scale);
            } else if (!native_actor(a.actor, a.variant, a.item, a.flag, n, why, a.size.x, a.size.z, &a.puzzle))
                continue;  // parse checked it
            if (a.actor == "chest") {
                n.params = chest_rule(n.params, a.puzzle);
                if ((n.params & 0x7F) && ((n.params >> 20) & 15) == 3)  // an appearing chest: the big chest (the boss key's has no appearing)
                    n.params = (n.params & ~(15u << 20)) | 2u << 20, n.name = "takara3";
            }
            n.params = with_drop(n.params, a.drops);
            // a searchlight's operator: the game's type 6 (p & 0xF; d_a_bk stand2 at its lamp)
            if (a.actor == "bokoblin" && std::any_of(room.actors.begin(), room.actors.end(), [&](const RoomActor& l) { return l.actor == "searchlight" && l.puzzle.operator_id == a.id; }))
                n.params = (n.params & ~0xFu) | kOperatorType;
            // the enemy's own death switch (d_a_bk / d_a_tn: home angle z's low byte): its "then"'s, or the switch it "sets"
            if (a.defeat_switch) n.angle_z = uint16_t((n.angle_z & 0xFF00u) | a.defeat_switch);
            else if ((a.actor == "bokoblin" || a.actor == "darknut") && a.puzzle.sets.given() && a.puzzle.sets.value < 0xFF)
                n.angle_z = uint16_t((n.angle_z & 0xFF00u) | a.puzzle.sets.value);
            Value e;
            e["tag"] = n.tag;
            e["name"] = n.name;
            e["params"] = Value(double(n.params));
            e["position"] = vec(a.position);
            e["angle"] = Value(a.angle);
            e["angle_x"] = Value(double(n.angle_x));
            e["angle_z"] = Value(double(n.angle_z));
            if (const auto it = crystal_events.find(&a); it != crystal_events.end()) {  // a crystal's shot: its event byte, (p >> 8) & 0xFF
                e["evnt"] = it->second;
                e["evnt_shift"] = Value(8.0);
            }
            if (n.scalable) {  // the scaled-actor table, with its size
                e["tag"] = "SCOB";
                e["scale"] = Value(a.scale);
            } else if (n.scaled) {  // the game's lava floor: its own three scale steps
                Value& sc = e["scale"];
                sc.type = Value::Array;
                for (uint8_t b : n.scale) sc.array.push_back(Value(double(b)));
            }
            if (!n.path.empty()) {  // the room path it reads: the lava's glow round its position; a Wizzrobe's points as given
                const bool around = n.path_byte < 0;
                Value& path = e["path"];
                path.type = Value::Array;
                for (const auto& pt : n.path) {
                    Value q;
                    q.type = Value::Array;
                    q.array = {Value(std::round((around ? a.position.x : 0) + pt[0])), Value(std::round((around ? a.position.y : 0) + pt[1])),
                               Value(std::round((around ? a.position.z : 0) + pt[2])), Value(pt[3])};
                    path.array.push_back(q);
                }
                if (!around) e["path_byte"] = Value(double(n.path_byte));
                if (n.path_loop) e["path_loop"] = Value(true);
            }
            if (!a.time.empty()) e["layer"] = Value(a.time == "day" ? 0.0 : 1.0);  // the game's layer 0 (day) or 1 (night)
            actors.array.push_back(e);
            // an enemy without a death switch of its own that "sets" one: a one-enemy group, the game's ALLdie at its place
            // waiting for it alone (mod_stages.cpp group_tick finds the enemy there), in the enemy's layer
            if (alldie_sets_kind(a.actor) && a.puzzle.sets.given() && a.puzzle.sets.value < 0xFF) {
                Value d = alldie_entry(a.position, a.puzzle.sets.value);
                if (!a.time.empty()) d["layer"] = e.get("layer");
                actors.array.push_back(d);
            }
        }
        if (!room.cameras.empty()) {  // the camera zones as the game's camera list (stage_builder.py camera_chunks)
            Value& cams = v["cameras"];
            cams.type = Value::Array;
            for (const auto& z : room.cameras) cams.array.push_back(camera_recipe(z));
        }
        if (room.water.given) {  // the level the builder checks against its col_water, and the shot's event tag
            v["water"]["level"] = Value(room.water.level);
            if (room.water.has_camera) {
                Value e;
                e["tag"] = "SCOB";
                e["name"] = "TagEv";
                e["params"] = Value(double(water_tag_params(room.water)));
                e["position"] = vec(Point{room.water.camera_target[0], room.water.camera_target[1], room.water.camera_target[2]});
                e["angle"] = Value(0.0);
                e["angle_x"] = Value(0.0);
                e["angle_z"] = Value(65535.0);  // no event bit to wait for
                Value& sc = e["scale"];
                sc.type = Value::Array;
                for (int i = 0; i < 3; ++i) sc.array.push_back(Value(double(kWaterTagScale)));
                e["evnt"] = water_event_name(room.room);
                e["evnt_shift"] = Value(24.0);
                actors.array.push_back(e);
            }
        }
        rooms.array.push_back(v);
    }
    Value& doors = r["doors"];
    doors.type = Value::Array;
    for (const auto& d : s.doors) {
        Value v;
        v["position"] = vec(d.position);
        v["angle"] = Value(d.angle);
        Value& rr = v["rooms"];
        rr.type = Value::Array;
        rr.array = {Value(double(d.a)), Value(double(d.b))};
        // the game's knob door (door10, d_a_door10.cpp): type (p >> 8) & 15: 4 a small-key lock, 1 the boss door (its
        // own model, door20), 2 bars on the front side (room a's) until room a's enemies are defeated (then it sets its
        // switch), 0 with a switch the stop bars of a shutter (a sealed door: a switch that never comes on); the switch
        // p & 0xFF keeps a locked door open once unlocked; (p >> 20) & 0xFF the bars on the back side (room b's) until
        // that switch is on, 0xFF none; (p >> 12) & 0xFF its event (none)
        // a shutter or big gate before the door: its switch bars the door on that side (mod_stages_events.h gate_bars)
        const GateBars gb = gate_bars(s, d);
        const uint32_t sw = d.lock == "none" ? gb.front : d.switch_no & 0xFF;
        const uint32_t back = d.back.given() ? d.back.value & 0xFF : gb.back;
        const uint32_t type = d.lock == "small_key" ? 4 : d.lock == "boss" ? 1 : d.lock == "enemies" ? 2 : 0;
        v["name"] = d.lock == "boss" ? "door20" : "door10";
        v["params"] = Value(double(back << 20 | 0xFFu << 12 | type << 8 | sw));
        doors.array.push_back(v);
    }
    Value& joins = r["joins"];
    joins.type = Value::Array;
    for (const auto& [a, b] : s.joins) {
        Value j;
        j.type = Value::Array;
        j.array = {Value(double(a)), Value(double(b))};
        joins.array.push_back(j);
    }
    return r;
}

// A box (its position is its centre bottom) holds a point.
inline bool inside_box(const Point& position, const Point& size, double x, double y, double z) {
    return std::fabs(x - position.x) <= size.x / 2 && std::fabs(z - position.z) <= size.z / 2 && y >= position.y - 1 && y <= position.y + size.y;
}
inline bool inside(const Entry& e, double x, double y, double z) { return inside_box(e.position, e.size, x, y, z); }
inline bool inside(const Warp& w, double x, double y, double z) { return inside_box(w.position, w.size, x, y, z); }
inline bool inside(const Checkpoint& c, double x, double y, double z) { return inside_box(c.position, c.size, x, y, z); }

}  // namespace mod_stages
