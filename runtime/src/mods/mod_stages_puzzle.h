// SPDX-License-Identifier: MPL-2.0
// Mod stages: the puzzle kit and the room decoration (docs/mod-stages.md, "Switches and puzzles", "Decoration"):
// crystal switches, floor switches, torches, AND switches, area switches, the game's fire and lava flames, and the
// switches that wire them (by name, allocated per save group, or by number). Each kind is the game's own actor, its
// parameter words decoded from the decomp (wwhd_src d/actor): SW_HIT0 d_a_swhit0, Kbota_A d_a_obj_swpush, bonbori
// d_a_ep, AND_SW0 d_a_andsw0, SW_C00 d_a_swc00, Fire d_a_fire, Yfire00 d_a_obj_flame. Pure code, unit-tested in
// runtime/tools/mod_stages_test.cpp.
#pragma once
#include "game_item_names.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "mod_json.h"

namespace mod_stages {

// A stage switch as a manifest names it: a name ("library-door", allocated per save group) or a number (0..63).
struct SwitchRef {
    std::string name;
    int number = -1;     // the manifest's own number (-1: a name, or none)
    unsigned value = 0xFF;  // the switch the game reads (given by parse; 0xFF none)
    bool given() const { return !name.empty() || number >= 0; }
    std::string label() const { return !name.empty() ? "\"" + name + "\"" : number >= 0 ? std::to_string(number) : std::string("none"); }
    bool operator==(const SwitchRef&) const = default;
};
inline constexpr unsigned kPackageSwitches = 0x40;  // a package's named and numbered switches: 0..63
// a switch no actor of the game ever sets (the dungeon's temporary switches, 0x80..0xBF, start off on every visit
// and nothing in a mod stage sets them): a sealed door's bars stay down for good
inline constexpr unsigned kNeverSwitch = 0xBF;
// a searchlight's operator: the game's searchlight bokoblin (d_a_bk type 6, p & 0xF), linked when its home is within 600
// units of the lamp (d_a_bk s_s_sub)
inline constexpr unsigned kOperatorType = 6;
inline constexpr double kOperatorReach = 600;
// The switch the game's searchlight turns on as it starts (d_a_obj_search _execute: without its lookout Bokoblin, its
// child, it turns on mChildSwitch, which nothing sets: 0). In a save group with a searchlight no name gets it.
inline constexpr unsigned kSearchlightSwitch = 0;
// The death switch a Bokoblin or Darknut reads as "none" (d_a_bk, d_a_tn: they set it only when it is not 0): a switch
// one of them "sets" never gets this number, and Check refuses it given by number
inline constexpr unsigned kDeathSwitchNone = 0;

// A camera shot of the game's events ("camera"): the camera moves to `position` looking at `target` and stays for
// `seconds` (a room's water, mod_stages_water.h, and a crystal switch).
inline constexpr double kShotSecondsDefault = 3;  // the shot's hold after the camera arrives
struct CameraShot {
    bool given = false;
    std::array<double, 3> position{}, target{};
    double seconds = kShotSecondsDefault;
    bool operator==(const CameraShot&) const = default;
};

// The puzzle fields of a room actor (only the ones its kind takes are set).
struct PuzzleFields {
    SwitchRef sets;                // a producer's switch: crystal, floor and area switches, torches, AND
    SwitchRef hold;                // a timed crystal or torch stays on for good once this is on
    std::vector<SwitchRef> inputs;  // an AND's inputs
    SwitchRef appears_on, locked_until;  // a chest's appearing / opening switch
    SwitchRef stops_on;            // a fire that goes out while this switch is on (with the game's fire_off_cam shot)
    bool enemies = false;          // a chest that appears when the room's enemies are defeated
    unsigned enemies_switch = 0xFF;  // that chest's switch (given by parse: the game sets it, so it stays)
    double seconds = 0;            // a timed crystal switch, a torch that burns out (0: stays)
    CameraShot camera;             // a crystal switch's shot when it is struck (once per save)
    unsigned shown_switch = 0xFF;  // that shot's "it has been shown" (given by parse: one the game sets)
    std::string weight = "light";  // a floor switch: light or heavy
    bool stays_down = true;        // a floor switch latches (false: only while something stands on it)
    double plate_scale = 1;        // a floor switch's size (the manifest's "scale", 1 to 3): its plate and the area that counts a rider
    std::string style = "stand";   // a torch: stand, wooden or wall
    bool lit = true;               // a torch without "sets": lit (false: Link can light it, nothing reads it)
    std::string mode = "once";     // an AND: once (stays on) or while (off again when an input goes off)
    std::string timing = "a";      // a lava flame: a, b (the other beat) or steady
    double radius = 200, height = 200;  // an area switch's cylinder
    double brightness = 1;         // a light's strength (bonbori's light power follows its scale x: 0.5 to 3)
    bool once = true;              // an area switch stays on (false: only while Link is inside)
    // the enemies' fields (mod_stages_actors.h): an Armos's wake radius and the switch it sleeps until, a Peahat's
    // notice ranges and a Star Gyre's leash (metres; 0: the game's default), a Wizzrobe's room path (its star points)
    double wake_radius = 0, notice = 0, notice_height = 0, leash = 0;
    SwitchRef wakes_on;
    std::vector<std::array<double, 3>> path;
    // a Bokoblin's patrol: its room path goes round (the path's closed flag; else it turns round at the ends) and the
    // distance it sees Link at (metres; 0: the game's own)
    bool path_closed = false;
    double sight = 0;
    std::string operator_id;  // a searchlight's operator: a bokoblin of its room that works it (the game's type 6, d_a_bk stand2)
    // a searchlight that catches Link as the fortress's does (its "caught": the place its catch sends him; the manifest's
    // RoomActor keeps the place), instead of setting a switch ("sets")
    bool caught = false;
    // an enemy's group, or the group an enemies_dead_switch waits for ("": its whole room, as the game's ALLdie)
    std::string group;
    bool operator==(const PuzzleFields&) const = default;
};

// The kinds of the kit (beyond mod_stages_actors.h's)
inline bool puzzle_kind(const std::string& a) {
    static const std::set<std::string> kinds = {"crystal_switch", "floor_switch", "torch", "light", "and_switch", "area_switch", "fire", "lava_flame",
                                                "enemies_dead_switch"};
    return kinds.count(a) > 0;
}

// The game's ALLdie (d_a_alldie): it sets its switch (p >> 8) & 0xFF when no enemy of its room has been left for 65
// steps (fopAcM_myRoomSearchEnemy, then a timer). An enemies_dead_switch is one. With a group (the port's marker
// kGroupMarker in (p >> 16) & 0xFF, the game's 0xFF) the port runs it instead and counts only the group's enemies
// (mod_stages.cpp group_tick); the game keeps its switch, its timer and its action.
inline constexpr uint32_t kGroupMarker = 0x47;
// a one-enemy group's or a shutter's ALLdie stands this far above its owner (the enemy or the shutter it waits for)
inline constexpr double kAlldieLift = 10;
inline uint32_t alldie_params(unsigned sw, bool grouped) { return 0xFFu << 24 | (grouped ? kGroupMarker : 0xFFu) << 16 | (sw & 0xFFu) << 8 | 0xFFu; }
// The enemies without a death switch of their own (d_a_am2, d_a_cc, d_a_ks, d_a_ph read none; d_a_bk, d_a_tn and d_a_wz
// do): their "sets" is a one-enemy group, an ALLdie at the enemy's place that waits for it alone.
inline bool alldie_sets_kind(const std::string& a) { return a == "armos" || a == "chuchu" || a == "keese" || a == "peahat"; }
// The enemies that take "group" (and "sets")
inline bool group_enemy_kind(const std::string& a) {
    return alldie_sets_kind(a) || a == "bokoblin" || a == "darknut" || a == "wizzrobe";
}

// The chest items beyond the dungeon's: the game's own item numbers (TWWHD Randomizer's GameItem.hpp, MIT), and the
// chest each comes in by default (0 the small wooden chest, 1 the dungeon chest, 2 the big chest, 3 the boss key's).
// Equipment goes into the player's real save file, as the game's own chests do.
struct GameItem {
    const char* item;
    uint8_t number, shape;
};
inline constexpr GameItem kGameItems[] = {
    {"green_rupee", 0x01, 0},   {"blue_rupee", 0x02, 0},     {"yellow_rupee", 0x03, 0},   {"red_rupee", 0x04, 0},
    {"purple_rupee", 0x05, 0},  {"orange_rupee", 0x06, 1},   {"silver_rupee", 0x0F, 1},   {"heart_piece", 0x07, 0},
    {"small_magic", 0x09, 0},   {"large_magic", 0x0A, 0},    {"bombs_5", 0x0B, 0},        {"bombs_10", 0x0C, 0},
    {"bombs_20", 0x0D, 0},      {"bombs_30", 0x0E, 0},       {"arrows_10", 0x10, 0},      {"arrows_20", 0x11, 0},
    {"arrows_30", 0x12, 0},     {"fairy", 0x16, 0},          {"three_hearts", 0x1E, 0},   {"joy_pendant", 0x1F, 0},
    {"skull_necklace", 0x45, 0}, {"boko_baba_seed", 0x46, 0}, {"golden_feather", 0x47, 0}, {"knights_crest", 0x48, 0},
    {"red_chu_jelly", 0x49, 0}, {"green_chu_jelly", 0x4A, 0}, {"blue_chu_jelly", 0x4B, 0}, {"all_purpose_bait", 0x82, 0},
    {"hyoi_pear", 0x83, 0},     {"telescope", 0x20, 2},      {"spoils_bag", 0x24, 2},     {"grappling_hook", 0x25, 2},
    {"bow", 0x27, 2},           {"power_bracelets", 0x28, 2}, {"iron_boots", 0x29, 2},    {"bait_bag", 0x2C, 2},
    {"boomerang", 0x2D, 2},     {"hookshot", 0x2F, 2},       {"bombs", 0x31, 2},          {"skull_hammer", 0x33, 2},
    {"deku_leaf", 0x34, 2},     {"empty_bottle", 0x50, 2},
};
inline const GameItem* game_item(const std::string& given) {
    const std::string item = game_item_names::canonical(given);  // piece_of_heart, rupee_green: the same items
    for (const auto& g : kGameItems)
        if (item == g.item) return &g;
    return nullptr;
}
inline std::string game_item_names() {
    std::string s;
    for (const auto& g : kGameItems) s += (s.empty() ? "" : ", ") + std::string(g.item);
    return s;
}

namespace puzzle_detail {
using mods::json::Value;
inline bool name_ok(const std::string& t) {
    return !t.empty() && t.size() <= 32 &&
           std::all_of(t.begin(), t.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; });
}
}  // namespace puzzle_detail

// "sets": "library-door" | 12. False with a reason.
inline bool parse_switch(const mods::json::Value& v, SwitchRef& out, std::string& why, const std::string& field) {
    using mods::json::Value;
    out = SwitchRef{};
    if (v.type == Value::String && puzzle_detail::name_ok(v.text)) return out.name = v.text, true;
    if (v.type == Value::Number && std::isfinite(v.number) && std::floor(v.number) == v.number && v.number >= 0 && v.number < kPackageSwitches)
        return out.number = int(v.number), true;
    return why = "\"" + field + "\" is a switch: a name (lowercase letters, digits, -, _, .; up to 32) or a number 0.." + std::to_string(kPackageSwitches - 1), false;
}

// "camera": {"position", "target", "seconds"?} of `whose` ("the water's "). False with a reason.
inline bool parse_camera_shot(const mods::json::Value& c, const std::string& whose, CameraShot& out, std::string& why) {
    using mods::json::Value;
    out = CameraShot{};
    const std::string cam = whose + "\"camera\"";
    if (c.type != Value::Object) return why = cam + " is {\"position\", \"target\", \"seconds\"?}", false;
    for (const auto& [k, x] : c.object)
        if (k != "position" && k != "target" && k != "seconds") return why = cam + " has position, target and seconds (not \"" + k + "\")", false;
    auto point = [&](const char* key, std::array<double, 3>& to) {
        const Value& p = c.get(key);
        if (p.type != Value::Object || p.object.size() != 3) return false;
        int i = 0;
        for (const char* axis : {"x", "y", "z"}) {
            const Value& n = p.get(axis);
            if (n.type != Value::Number || !std::isfinite(n.number) || std::fabs(n.number) > 100000) return false;
            to[size_t(i++)] = n.number;
        }
        return true;
    };
    if (!point("position", out.position) || !point("target", out.target))
        return why = cam + " needs position and target: points {x, y, z} in the room (the camera stands at position and looks at target)", false;
    if (std::hypot(out.position[0] - out.target[0], out.position[1] - out.target[1], out.position[2] - out.target[2]) < 50)
        return why = cam + " position and target must be at least 50 units apart", false;
    if (c.get("seconds").type != Value::Null) {
        const Value& s = c.get("seconds");
        if (s.type != Value::Number || !std::isfinite(s.number) || s.number < 0.5 || s.number > 20) return why = cam + " seconds is 0.5 to 20", false;
        out.seconds = s.number;
    }
    out.given = true;
    return true;
}

// The puzzle fields of an actor of kind `actor` (the other fields are refused). False with a reason.
inline bool parse_puzzle(const std::string& actor, const mods::json::Value& av, PuzzleFields& p, std::string& why) {
    using mods::json::Value;
    p = PuzzleFields{};
    auto has = [&](const char* k) { return av.get(k).type != Value::Null; };
    auto sw = [&](const char* k, SwitchRef& r) { return !has(k) || parse_switch(av.get(k), r, why, k); };
    auto boolean = [&](const char* k, bool& b) {
        if (!has(k)) return true;
        if (av.get(k).type != Value::Bool) return why = "\"" + std::string(k) + "\" is true or false", false;
        b = av.get(k).boolean;
        return true;
    };
    auto text = [&](const char* k, std::string& s, std::initializer_list<const char*> allowed) {
        if (!has(k)) return true;
        s = av.get(k).string();
        std::string list;
        for (const char* a : allowed) {
            if (s == a) return true;
            list += (list.empty() ? "" : ", ") + std::string(a);
        }
        return why = "\"" + std::string(k) + "\" is " + list, false;
    };
    auto number = [&](const char* k, double lo, double hi, double& d) {
        if (!has(k)) return true;
        const Value& n = av.get(k);
        if (n.type != Value::Number || !std::isfinite(n.number) || n.number < lo || n.number > hi)
        {
            char b[64];
            std::snprintf(b, sizeof b, "\"%s\" is %g to %g", k, lo, hi);
            return why = b, false;
        }
        d = n.number;
        return true;
    };
    // the fields each kind takes
    static const std::map<std::string, std::set<std::string>> fields = {
        {"crystal_switch", {"sets", "seconds", "hold"}},  // and "camera" (a gate's field too: mod_stages_events.h refuses it elsewhere)
        {"floor_switch", {"sets", "weight", "stays_down"}},
        {"torch", {"sets", "seconds", "hold", "style", "lit"}},
        {"light", {"brightness"}},
        {"and_switch", {"inputs", "sets", "mode"}},
        {"area_switch", {"sets", "radius", "height", "once"}},
        {"fire", {"stops_on"}},
        {"lava_flame", {"timing"}},
        {"chest", {"appears_on_switch", "appears_when_enemies_dead", "locked_until_switch"}},
        // the enemies with fields of their own (mod_stages_actors.h)
        // every enemy: "sets" (its defeat turns the switch on) and "group" (an enemies_dead_switch or an earth shutter waits
        // for the group). Bokoblins, Darknuts and Wizzrobes have a death switch of their own (d_a_bk mDeathSwitch, d_a_tn's:
        // home angle z's low byte; d_a_wz (p >> 8) & 0xFF): on when it is defeated, and it stays defeated. The others' is a
        // one-enemy group (alldie_sets_kind)
        {"armos", {"wake_radius", "wakes_on_switch", "sets", "group"}},
        {"peahat", {"notice_m", "notice_height_m", "leash_m", "appears_on_switch", "sets", "group"}},
        {"wizzrobe", {"appears_on_switch", "path", "sets", "group"}},
        {"bokoblin", {"path", "path_closed", "sight_m", "sets", "group"}},
        {"darknut", {"sets", "group"}},
        {"chuchu", {"sets", "group"}},
        {"keese", {"sets", "group"}},
        {"enemies_dead_switch", {"sets", "group"}},
        {"searchlight", {"sets", "stops_on", "path", "path_closed", "operator"}},
    };
    static const std::set<std::string> all = {"stops_on", "sets", "seconds", "hold", "weight", "stays_down", "style", "lit", "inputs", "mode", "radius",
                                              "height", "once", "timing", "appears_on_switch",
                                              "appears_when_enemies_dead", "locked_until_switch",
                                              "wake_radius", "wakes_on_switch", "notice_m", "notice_height_m", "leash_m", "path", "brightness",
                                              "path_closed", "sight_m", "group", "operator"};
    const auto it = fields.find(actor);
    for (const auto& k : all)
        if (has(k.c_str()) && (it == fields.end() || !it->second.count(k)))
            return why = "\"" + k + "\" is not a field of a " + actor, false;
    if (it == fields.end()) return true;
    if (has("operator")) {  // the id of the bokoblin that works the lamp (checked against the room in mod_stages_manifest.h)
        const Value& o = av.get("operator");
        if (o.type != Value::String || o.text.empty() || o.text.size() > 64) return why = "\"operator\" is the id of a bokoblin of the lamp's room", false;
        p.operator_id = o.text;
    }
    if (!sw("sets", p.sets) || !sw("hold", p.hold) || !sw("appears_on_switch", p.appears_on) ||
        !sw("locked_until_switch", p.locked_until) || !sw("wakes_on_switch", p.wakes_on) || !sw("stops_on", p.stops_on))
        return false;
    if (has("group")) {
        if (av.get("group").type != Value::String || !puzzle_detail::name_ok(av.get("group").text))
            return why = "\"group\" is a name (lowercase letters, digits, -, _, .; up to 32): the enemies an enemies_dead_switch or an earth shutter waits for", false;
        p.group = av.get("group").text;
    }
    // the enemies' ranges (metres: the game's parameter bytes count 100 units, 1 m, each)
    if (!number("wake_radius", 1, 25, p.wake_radius) || !number("notice_m", 1, 25, p.notice) || !number("notice_height_m", 1, 25, p.notice_height) ||
        !number("leash_m", 1, 25, p.leash) || !number("sight_m", 1, 25, p.sight))
        return false;
    if (actor == "peahat" && av.get("variant").string() != "star_gyre")
        for (const char* k : {"leash_m", "appears_on_switch"})
            if (has(k)) return why = "\"" + std::string(k) + "\" is a star_gyre's (the guest mod that makes the Star Gyre reads it): a plain peahat has no leash or switch", false;
    if (has("path")) {
        const Value& pv = av.get("path");
        if (pv.type != Value::Array || pv.array.size() < 2 || pv.array.size() > 16) return why = "\"path\" is a list of 2 to 16 points {x, y, z} in the room", false;
        for (const auto& q : pv.array) {
            std::array<double, 3> pt{};
            int k = 0;
            bool good = q.type == Value::Object && q.object.size() == 3;
            for (const char* axis : {"x", "y", "z"}) {
                const Value& c = q.get(axis);
                good = good && c.type == Value::Number && std::isfinite(c.number) && std::fabs(c.number) <= 100000;
                if (good) pt[size_t(k)] = c.number;
                ++k;
            }
            if (!good) return why = "\"path\" is a list of 2 to 16 points {x, y, z} in the room", false;
            p.path.push_back(pt);
        }
    }
    if (has("path_closed") && !has("path")) return why = "\"path_closed\" closes a \"path\": give the path's points too", false;
    if (!boolean("stays_down", p.stays_down) || !boolean("lit", p.lit) || !boolean("once", p.once) || !boolean("path_closed", p.path_closed) ||
        !boolean("appears_when_enemies_dead", p.enemies))
        return false;
    if (!text("weight", p.weight, {"light", "heavy"}) || !text("style", p.style, {"stand", "wooden", "wall"}) || !text("mode", p.mode, {"once", "while"}) ||
        !text("timing", p.timing, {"a", "b", "steady"}))
        return false;
    if (actor == "crystal_switch" && !number("seconds", 0.5, 127, p.seconds)) return false;
    if (actor == "torch" && !number("seconds", 0.4, 84, p.seconds)) return false;
    if (actor == "crystal_switch" && has("camera")) {
        if (!parse_camera_shot(av.get("camera"), "a crystal switch's ", p.camera, why)) return false;
        if (!p.sets.given()) return why = "a crystal switch with a \"camera\" needs \"sets\": the shot shows what its switch does", false;
    }
    if (!number("brightness", 0.5, 3, p.brightness)) return false;
    if (!number("radius", 40, 2580, p.radius) || !number("height", 10, 2550, p.height)) return false;
    if (has("inputs")) {
        const Value& in = av.get("inputs");
        if (in.type != Value::Array || in.array.empty() || in.array.size() > 16) return why = "\"inputs\" is a list of 1 to 16 switches", false;
        for (const auto& v : in.array) {
            SwitchRef r;
            if (!parse_switch(v, r, why, "inputs")) return false;
            for (const auto& o : p.inputs)
                if (o.name == r.name && o.number == r.number) return why = "an AND's inputs name switch " + r.label() + " twice", false;
            p.inputs.push_back(r);
        }
    }
    // what each kind needs
    if ((actor == "floor_switch" || actor == "and_switch" || actor == "area_switch" || actor == "enemies_dead_switch") && !p.sets.given())
        return why = "a " + actor + " needs \"sets\": the switch it sets", false;
    if (actor == "and_switch" && p.inputs.empty()) return why = "an and_switch needs \"inputs\": the switches it waits for", false;
    if (actor == "floor_switch" && p.weight == "heavy" && !p.stays_down)
        return why = "a heavy floor switch always stays down (the game has no heavy one that springs back)", false;
    if (p.hold.given() && !(p.seconds > 0)) return why = "\"hold\" is for a timed switch or torch (with \"seconds\")", false;
    if (actor == "torch" && p.sets.given() && has("lit")) return why = "a torch with \"sets\" starts unlit: leave \"lit\" out", false;
    if (actor == "torch" && !p.sets.given() && p.seconds > 0) return why = "a torch that burns out needs \"sets\" (its switch goes off again)", false;
    if (actor == "chest" && int(p.appears_on.given()) + int(p.locked_until.given()) + int(p.enemies) > 1)
        return why = "a chest appears on a switch, appears when the enemies are defeated, or is locked until a switch: one of them", false;
    return true;
}

// Every switch reference of an actor, producers first (sets), for allocation and Check.
inline std::vector<SwitchRef*> switch_refs(PuzzleFields& p) {
    std::vector<SwitchRef*> out = {&p.sets, &p.hold, &p.appears_on, &p.locked_until, &p.wakes_on, &p.stops_on};
    for (auto& r : p.inputs) out.push_back(&r);
    return out;
}

// ---- the native words --------------------------------------------------------------------------------------------

// seconds -> the game's half-second steps (a crystal switch: 15 frames each at 30 frames a second)
inline unsigned half_seconds(double s) { return unsigned(std::clamp(std::lround(s * 2), 1L, 254L)); }
// seconds -> a torch's ten-frame steps
inline unsigned torch_steps(double s) { return unsigned(std::clamp(std::lround(s * 3), 1L, 254L)); }

// A crystal switch with a "camera" (decomp d_a_swhit0.cpp): the game's own type for it, TYPE_EVENT_DELAY (1). Struck, it
// waits 5 frames and until no other event runs, then orders its event again each frame until the game takes it. Its
// staff SWITCH turns the switch on when the camera has arrived (its cut CHANGE), and only when the event has ended does
// the crystal's own time start (TO_ON_DEMO, ON_WAIT, ON_TIMER). The shot plays once per save: when the event has started
// the port sets the shot's own "shown" switch, and while that is on the crystal has type 0 (it sets its switch at once;
// mod_stages.cpp crystal_tick). The game reads the type only while the crystal waits, off or on.
inline constexpr uint32_t kCrystalPlain = 0, kCrystalShot = 1;
inline constexpr uint8_t kCrystalDemo = 3;  // daSwhit0_c::mState TO_ON_DEMO: its event runs
inline uint32_t crystal_type(uint32_t params, bool shown) { return (params & ~(15u << 16)) | (shown ? kCrystalPlain : kCrystalShot) << 16; }
// The map event's name of a stage's `n`th crystal shot.
inline std::string crystal_event_name(unsigned n) {
    char name[16];
    std::snprintf(name, sizeof name, "MODCRYSTAL%02u", n % 100);
    return name;
}

// The parameter word and table entry of a puzzle kind, from its fields with their switches given (value). False with
// a reason. tag/name/params/angle words/scale as mod_stages_actors.h's NativeActor.
struct PuzzleNative {
    std::string tag = "ACTR", name;
    uint32_t params = 0;
    uint16_t angle_x = 0, angle_z = 0x00FF;
    bool scaled = false;
    uint8_t scale[3] = {10, 10, 10};
};
inline bool puzzle_native(const std::string& actor, const PuzzleFields& p, PuzzleNative& n, std::string& why) {
    n = PuzzleNative{};
    const uint32_t sets = p.sets.value & 0xFF, hold = p.hold.given() ? p.hold.value & 0xFF : 0xFF;
    if (actor == "crystal_switch") {
        // SW_HIT0: switch p & 0xFF (0xFF none), event (p >> 8) & 0xFF (none), type (p >> 16) & 15 (0: sets it at once; 1:
        // its event does), timer (p >> 20) & 0xFF in 15-frame steps (0xFF: stays on); the switch that keeps a timed one on,
        // angle z. With a shot the builder writes its map event's number in (evnt_shift 8)
        const uint32_t timer = p.seconds > 0 ? half_seconds(p.seconds) : 0xFF;
        n.name = "SW_HIT0";
        n.params = timer << 20 | (p.camera.given ? kCrystalShot : kCrystalPlain) << 16 | 0xFFu << 8 | sets;
        n.angle_z = uint16_t(hold);
        return true;
    }
    if (actor == "floor_switch") {
        // Kbota_A (daObjSwpush): type (p >> 24) & 7 (0 light, latches; 1 light, only while pressed; 3 heavy, latches),
        // switch (p >> 8) & 0xFF, event p & 0xFF (none)
        const uint32_t type = p.weight == "heavy" ? 3 : p.stays_down ? 0 : 1;
        n.name = "Kbota_A";
        n.params = type << 24 | sets << 8 | 0xFF;
        if (p.plate_scale > 1.001) {  // a larger plate: the scaled-actor table; daObjSwpush scales its model, its collision and
            // the square its ride callback counts a rider in by the actor's x and z scale (y stays: the plate's height)
            const auto s10 = uint8_t(std::clamp(std::lround(p.plate_scale * 10), 10L, 30L));
            n.tag = "SCOB", n.scaled = true;
            n.scale[0] = n.scale[2] = s10;
            n.scale[1] = 10;
        }
        return true;
    }
    if (actor == "torch" || actor == "light") {
        // bonbori (daEp): kind p & 0x3F (0 with the event, 1 a flame only, 2 its light only, 3 without the event), the
        // gravel (bit 6), the iron stand (bit 7, else the wooden one), burn time (p >> 8) & 0xFF in 10-frame steps (0xFF
        // for good), the switch that keeps it burning (p >> 16) & 0xFF, its switch (p >> 24) & 0xFF: unlit until it is on,
        // lighting it sets it (0xFF: always lit)
        uint32_t kind = actor == "light" ? 0x02 : p.style == "wall" ? 0xC1 : p.style == "wooden" ? 0x03 : 0xC3;
        const uint32_t burn = p.seconds > 0 ? torch_steps(p.seconds) : 0xFF;
        n.tag = "SCOB", n.name = "bonbori", n.scaled = true, n.angle_z = 0;
        n.params = sets << 24 | hold << 16 | burn << 8 | kind;
        if (actor == "light")  // its light power target is the actor's scale x (d_a_ep.cpp: mLightPowerTarget = scale.x)
            n.scale[0] = n.scale[1] = n.scale[2] = uint8_t(std::clamp(std::lround(p.brightness * 10), 5L, 30L));
        return true;
    }
    if (actor == "and_switch") {
        // AND_SW0: count p & 0xFF, behaviour (p >> 8) & 0xFF (0 once, 1 while), first input (p >> 16) & 0xFF (0: the
        // switch after its own), the switch it sets (p >> 24) & 0xFF; the inputs are that many switches in a row
        if (p.inputs.empty()) return why = "an and_switch needs inputs", false;
        const unsigned first = p.inputs[0].value;
        for (size_t i = 0; i < p.inputs.size(); ++i)
            if (p.inputs[i].value != first + i) return why = "an AND's inputs must be switches in a row", false;
        if (first == 0 && sets + 1 != 0) return why = "an AND's inputs can't start at switch 0 (the game reads 0 as \"the switch after its own\")", false;
        n.name = "AND_SW0";
        n.params = sets << 24 | (first & 0xFF) << 16 | (p.mode == "while" ? 1u : 0u) << 8 | uint32_t(p.inputs.size());
        n.angle_x = 0x00FF, n.angle_z = 0xFFFF;
        return true;
    }
    if (actor == "area_switch") {
        // SW_C00: switch p & 0xFF, the switch that enables it (p >> 8) & 0xFF (none), type (p >> 16) & 3 (0 while Link
        // is inside, else once); its cylinder: radius scale x * 100 + 30, height scale y * 100 (the scaled table's tenths)
        n.tag = "SCOB", n.name = "SW_C00", n.scaled = true, n.angle_z = 0;
        n.params = (p.once ? 3u : 0u) << 16 | 0xFFu << 8 | sets;
        const uint8_t r = uint8_t(std::clamp(std::lround((p.radius - 30) / 10), 1L, 255L));
        n.scale[0] = n.scale[2] = r;
        n.scale[1] = uint8_t(std::clamp(std::lround(p.height / 10), 1L, 255L));
        return true;
    }
    if (actor == "fire") {
        // Fire (daFire_c): switch p & 0xFF (0xFF: it burns for good), its shape (p >> 8) & 15 (15: the pedestal fire), a
        // chest bit (p >> 12) & 31 that puts it out (31: unused), type (p >> 17) & 7 (0: out while its switch is on), its
        // sound (p >> 20) & 15 (as Dragon Roost's). Going out and lighting again it orders the stage's fire_off_cam_ws and
        // fire_on_cam events, which every stage's event list has (the template's, kept by the builder): the camera looks
        // at the fire (RelActor @STARTER) for a moment, then play goes on.
        const uint32_t type = 0, sw = p.stops_on.given() ? p.stops_on.value & 0xFFu : 0xFFu;
        n.name = "Fire";
        n.params = 0xFu << 20 | type << 17 | 31u << 12 | 0xFu << 8 | sw;
        n.angle_z = 0;
        return true;
    }
    if (actor == "lava_flame") {
        // Yfire00 (daObjFlame): its beat p & 0xFF (bits of the game's eight-step clock: 0x55 and 0xAA alternate; 0 every
        // four seconds), no Fire Keese ((p >> 8) & 31 = 31), no switch ((p >> 16) & 0xFF), size 0 ((p >> 28) & 3), bit 31
        // as Dragon Roost's
        const uint32_t beat = p.timing == "steady" ? 0x00 : p.timing == "b" ? 0xAA : 0x55;
        n.name = "Yfire00";
        n.params = 0x80000000u | 0xFFu << 16 | 0x7Fu << 8 | beat;
        n.angle_z = 0;
        return true;
    }
    if (actor == "enemies_dead_switch") {
        // ALLdie (daAlldie_c): its switch (p >> 8) & 0xFF; the rest 0xFF as the game's (a group: the port's marker)
        n.name = "ALLdie";
        n.params = alldie_params(sets, !p.group.empty());
        n.angle_z = 0xFFFF;
        return true;
    }
    return why = actor + " is not a puzzle kind", false;
}

// A chest's opening rule into its parameter word: func p & 0x7F (0 normal, 1 appears on its switch, 2 appears when the
// room's enemies are defeated and sets its switch, 3 visible and locked until its switch), switch (p >> 12) & 0xFF.
inline uint32_t chest_rule(uint32_t params, const PuzzleFields& p) {
    uint32_t func = 0, sw = 0;
    if (p.appears_on.given()) func = 1, sw = p.appears_on.value;
    else if (p.enemies) func = 2, sw = p.enemies_switch;
    else if (p.locked_until.given()) func = 3, sw = p.locked_until.value;
    if (!func) return params;
    return (params & ~0x7Fu & ~(0xFFu << 12)) | func | (sw & 0xFF) << 12;
}

// ---- switch allocation ----------------------------------------------------------------------------------------

// The switches of one save group: names pinned to numbers ("switches" of its stages), the AND input groups (which
// must be in a row), every reference. allocate gives each name a number 0..63: pinned names keep theirs, each AND's
// inputs get a free row (never starting at 0), the other names the lowest free number. False with a reason.
struct SwitchPlan {
    std::map<std::string, unsigned> pinned;
    std::set<unsigned> reserved;  // numbers no name gets (switch 0 where a searchlight turns it on: kSearchlightSwitch)
    std::vector<std::vector<SwitchRef*>> rows;  // each AND's inputs
    std::vector<SwitchRef*> refs;
};
inline bool allocate_switches(SwitchPlan& plan, std::map<std::string, unsigned>& names, std::string& why) {
    names = plan.pinned;
    std::set<unsigned> used = plan.reserved;
    for (const auto& [n, v] : plan.pinned) used.insert(v);
    for (const SwitchRef* r : plan.refs)
        if (r->name.empty() && r->number >= 0) used.insert(unsigned(r->number));
    auto value = [&](const SwitchRef* r) -> int {
        if (r->name.empty()) return r->number;
        auto it = names.find(r->name);
        return it == names.end() ? -1 : int(it->second);
    };
    for (auto& row : plan.rows) {
        const int n = int(row.size());
        int base = -1;
        for (int i = 0; i < n; ++i)
            if (value(row[i]) >= 0) {
                const int b = value(row[i]) - i;
                if (base >= 0 && b != base) return why = "an and_switch's inputs must be switches in a row: give them names of their own, or numbers in a row", false;
                base = b;
            }
        auto fits = [&](int b) {
            if (b < 1 || b + n > int(kPackageSwitches)) return false;
            for (int i = 0; i < n; ++i)
                if (value(row[i]) < 0 && used.count(unsigned(b + i))) return false;
            return true;
        };
        if (base < 0) {
            for (int b = 1; b + n <= int(kPackageSwitches) && base < 0; ++b)
                if (fits(b)) base = b;
            if (base < 0) return why = "no room for an and_switch's inputs: the package's switches are 0.." + std::to_string(kPackageSwitches - 1), false;
        } else if (base == 0)
            return why = "an and_switch's inputs can't start at switch 0 (the game reads 0 as \"the switch after its own\")", false;
        else if (!fits(base))
            return why = "an and_switch's inputs must be switches in a row (starting above 0): switch " + std::to_string(base) + "'s row is taken", false;
        for (int i = 0; i < n; ++i)
            if (value(row[i]) < 0) {
                names[row[i]->name] = unsigned(base + i);
                used.insert(unsigned(base + i));
            }
    }
    for (const SwitchRef* r : plan.refs) {
        if (r->name.empty() || names.count(r->name)) continue;
        unsigned v = 0;
        while (v < kPackageSwitches && used.count(v)) ++v;
        if (v >= kPackageSwitches) return why = "too many switches: a save group has " + std::to_string(kPackageSwitches) + " (0.." + std::to_string(kPackageSwitches - 1) + ")", false;
        names[r->name] = v;
        used.insert(v);
    }
    for (SwitchRef* r : plan.refs)
        if (r->given()) r->value = unsigned(value(r));
    return true;
}

}  // namespace mod_stages
