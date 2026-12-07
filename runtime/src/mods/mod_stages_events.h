// SPDX-License-Identifier: MPL-2.0
// Mod stages: the gates that open on a switch with the game's camera shot (docs/mod-stages.md "Gates and camera
// shots"). Each kind is the game's own actor; its parameter word is decoded from the decomp (wwhd_src d/actor):
// Htobi1/Htobi2 d_a_shutter, Htobi3 d_a_shutter2, Htetu1 d_a_obj_htetu1, Mhsg d_a_obj_ladder, Msdan d_a_obj_msdan,
// Gbrg00 d_a_lbridge.
//
// These actors order a stage event when their switch changes (fopAcM_orderOtherEventId). The shutters, the big gate
// and the light bridge look their events up by fixed names (HYSDOOROPEN, R03DOOROPEN/CLOSE, R04DOOROPEN/CLOSE,
// htetu1_open, EFFAPPEAR/BRIDGE_DISAPPEAR) that only their own dungeon's event list has; without the event a shutter
// orders event -1 and never opens. The drop ladder and the stairs take a map event (their event byte indexes the
// stage.dzs EVNT table). The port writes the events (stage_events.py through the recipe's "events"): a camera that
// moves to a point relative to the gate (in the gate's frame: +z the side its angle faces), Link waiting, the gate's
// own cuts (a shutter moves only inside its event), a hold. Gates of one fixed-name kind share one event, so their
// shots must be the same relative to each gate (Check says when not); a ladder or stairs gets an event of its own.
// Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "mod_json.h"
#include "mod_stages_puzzle.h"

namespace mod_stages {

// A gate's fields (only gates set them).
struct GateFields {
    SwitchRef sw;             // "switch": the gate opens while (or once) it is on
    bool cutscene = true;     // "cutscene": false: no camera shot (a ladder or the stairs only)
    bool has_camera = false;  // "camera" given
    std::array<double, 3> camera_position{}, camera_target{};  // world units ("camera" {position, target})
    double seconds = 0;       // the shot's length after the camera arrives, a shutter's after it has moved (0: the kind's)
    double length_m = 6;      // a drop ladder: 4.5, 6, 9, 12 or 15
    bool tall = false;        // the stairs: 31 steps up 8 m (the game plays no shot for them) instead of 15 up 4 m
    bool enemies = false;     // "opens_when_enemies_dead": the earth shutter's own mode (no switch), shut while its room has enemies
    std::string group;        // "opens_when_enemies_dead": "<group>": it opens when that group's enemies are defeated
    unsigned group_switch = 0xFF;  // that group's switch (given by parse): an ALLdie for the group sets it, the shutter opens on it
    bool operator==(const GateFields&) const = default;
};

struct GateKind {
    const char* kind;
    const char* variant;   // "" the kind's only (or default) form
    const char* name;      // the actor's name in the room table
    const char* open_event, *close_event;  // fixed event names (nullptr: none, or a map event of its own)
    const char* staff;     // the gate's own staff in its event (nullptr: it moves by itself)
    double center[3], eye[3];  // the default shot, in the gate's frame
    double seconds;        // the default hold after the camera arrives
    unsigned priority, jingle;
    bool map_event;        // an event of its own per gate (its event byte), so its shot is its own
    bool optional_shot;    // "cutscene": false allowed
};
// The defaults follow the game's own shots (Siren's HYSDOOROPEN, M_Dai's R04DOOROPEN, Siren's htetu1_open and EFFAPPEAR),
// a little wider where the game's frame a door tightly. The stairs are seen from their side (M_Dai's Msdan looks from
// behind their foot, which in a smaller room is often inside a wall); their 15 steps run 7.5 m along the gate's +z.
inline constexpr GateKind kGateKinds[] = {
    {"shutter", "tower", "Htobi1", "HYSDOOROPEN", nullptr, "Htobi1", {0, 130, 0}, {260, 260, 640}, 1.0, 240, 1, false, false},
    {"shutter", "wind", "Htobi2", "R03DOOROPEN", "R03DOORCLOSE", "Htobi2", {0, 70, 0}, {150, 180, 360}, 0.7, 0, 0, false, false},
    {"shutter", "earth", "Htobi3", "R04DOOROPEN", "R04DOORCLOSE", "Htobi3", {0, 175, 0}, {150, 200, 600}, 0.7, 240, 0, false, false},
    {"big_gate", "", "Htetu1", "htetu1_open", nullptr, nullptr, {0, 800, 0}, {0, 650, 3000}, 6.0, 50, 0, false, false},
    {"drop_ladder", "", "Mhsg", nullptr, nullptr, nullptr, {0, -100, 0}, {250, 250, 1100}, 2.0, 0, 0, true, true},
    {"rising_stairs", "", "Msdan", nullptr, nullptr, nullptr, {0, 200, 350}, {900, 400, 350}, 3.0, 0, 0, true, true},
    {"light_bridge", "", "Gbrg00", "EFFAPPEAR", "BRIDGE_DISAPPEAR", nullptr, {-255, 267, 117}, {-538, 857, 250}, 2.0, 0, 0, false, false},
};
inline constexpr double kLadderLengths[] = {6, 9, 12, 15, 4.5};  // Mhsg's types 0..4 (d_a_obj_ladder L_attr_type)
inline constexpr const char* kLadderNames[] = {"Mhsg6", "Mhsg9", "Mhsg12", "Mhsg15", "Mhsg4h"};
inline constexpr unsigned kCameraFrames = 30;  // the camera's travel (frames, 30 a second)
inline constexpr double kGateSecondsMin = 0.5, kGateSecondsMax = 20;

inline bool gate_kind(const std::string& a) {
    return a == "shutter" || a == "big_gate" || a == "drop_ladder" || a == "rising_stairs" || a == "light_bridge";
}
inline const GateKind* gate_info(const std::string& kind, const std::string& variant) {
    for (const auto& k : kGateKinds)
        if (kind == k.kind && (variant == k.variant || (variant.empty() && kind == "shutter" && std::string(k.variant) == "tower")))
            return &k;
    return nullptr;
}

// The gate fields of an actor of kind `actor`. False with a reason.
inline bool parse_gate(const std::string& actor, const mods::json::Value& av, GateFields& g, std::string& why) {
    using mods::json::Value;
    g = GateFields{};
    auto has = [&](const char* k) { return av.get(k).type != Value::Null; };
    // ("switch" is also the moving platforms' field: the manifest refuses it on the other kinds)
    static const char* const own[] = {"camera", "cutscene", "length_m", "tall", "opens_when_enemies_dead"};
    if (!gate_kind(actor)) {
        for (const char* k : own)
            if (has(k) && !(actor == "crystal_switch" && std::string(k) == "camera"))  // a crystal switch's own shot: mod_stages_puzzle.h
                return why = "\"" + std::string(k) + "\" is a field of a gate (shutter, big_gate, drop_ladder, rising_stairs, light_bridge)" +
                             (std::string(k) == "camera" ? " or a crystal_switch" : ""), false;
        return true;
    }
    const std::string variant = av.get("variant").type == Value::String ? av.get("variant").text : "";
    const GateKind* k = gate_info(actor, variant);
    if (!k) return why = actor == "shutter" ? "a shutter's variant is tower (default), wind or earth" : "a " + actor + " has no variants", false;
    if (has("opens_when_enemies_dead")) {
        // Htobi3 (d_a_shutter2) with switch 0xFF: shut while fopAcM_myRoomSearchEnemy finds an enemy in its room, opened
        // (R04DOOROPEN) when none is left, shut again (R04DOORCLOSE) when one appears: the Earth Temple's way
        if (actor != "shutter" || std::string(k->variant) != "earth")
            return why = "\"opens_when_enemies_dead\" is the earth shutter's (variant \"earth\", the game's Htobi3)", false;
        const Value& oe = av.get("opens_when_enemies_dead");
        if (oe.type == Value::String) {
            // a group's enemies (their "group"): the game's ALLdie, counting only them (mod_stages_puzzle.h), sets a switch
            // of the shutter's own, and the shutter opens on it as on any switch
            const std::string& t = oe.text;
            const bool ok = !t.empty() && t.size() <= 32 &&
                            std::all_of(t.begin(), t.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; });
            if (!ok) return why = "\"opens_when_enemies_dead\" is true (the room's enemies) or a group's name (the enemies with that \"group\")", false;
            g.group = t;
        } else if (oe.type != Value::Bool || !oe.boolean)
            return why = "\"opens_when_enemies_dead\" is true (the room's enemies) or a group's name (or leave it out and give \"switch\")", false;
        if (has("switch")) return why = "a shutter that opens when the enemies are dead has no \"switch\"", false;
        g.enemies = true;
    } else if (!has("switch") || !parse_switch(av.get("switch"), g.sw, why, "switch")) {
        if (!has("switch")) why = "a " + actor + " needs \"switch\": the switch that opens it (an earth shutter can instead open when the room's enemies are dead: \"opens_when_enemies_dead\")";
        return false;
    }
    if (has("length_m") && actor != "drop_ladder") return why = "\"length_m\" is a drop ladder's", false;
    if (has("tall") && actor != "rising_stairs") return why = "\"tall\" is the rising stairs'", false;
    if (has("length_m")) {
        const Value& v = av.get("length_m");
        bool ok = false;
        for (double l : kLadderLengths) ok = ok || (v.type == Value::Number && v.number == l);
        if (!ok) return why = "a drop ladder's \"length_m\" is 4.5, 6, 9, 12 or 15", false;
        g.length_m = v.number;
    }
    if (has("tall")) {
        if (av.get("tall").type != Value::Bool) return why = "\"tall\" is true or false", false;
        g.tall = av.get("tall").boolean;
    }
    if (has("cutscene")) {
        if (av.get("cutscene").type != Value::Bool) return why = "\"cutscene\" is true or false", false;
        g.cutscene = av.get("cutscene").boolean;
        if (!g.cutscene && !k->optional_shot)
            return why = std::string("a ") + actor + " opens only inside its camera shot (the game's): it can't leave out \"cutscene\"", false;
    }
    if (g.tall && g.cutscene && has("cutscene")) return why = "the tall stairs rise without a camera shot (as the game's): leave out \"cutscene\"", false;
    if (g.tall) g.cutscene = false;
    if (has("camera")) {
        const Value& c = av.get("camera");
        if (c.type != Value::Object) return why = "\"camera\" is {\"position\", \"target\", \"seconds\"}", false;
        for (const auto& [key, v] : c.object)
            if (key != "position" && key != "target" && key != "seconds") return why = "\"camera\" has position, target and seconds (not \"" + key + "\")", false;
        if (!g.cutscene) return why = "a gate without its camera shot takes no \"camera\"", false;
        auto point = [&](const char* key, std::array<double, 3>& out) {
            const Value& p = c.get(key);
            if (p.type != Value::Object) return false;
            int i = 0;
            for (const char* axis : {"x", "y", "z"}) {
                const Value& n = p.get(axis);
                if (n.type != Value::Number || !std::isfinite(n.number) || std::fabs(n.number) > 100000) return false;
                out[size_t(i++)] = n.number;
            }
            return p.object.size() == 3;
        };
        const bool pos = c.get("position").type != Value::Null, tgt = c.get("target").type != Value::Null;
        if (pos != tgt) return why = "\"camera\" gives both position and target (or neither, with only seconds)", false;
        if (pos && (!point("position", g.camera_position) || !point("target", g.camera_target)))
            return why = "\"camera\" position and target are points {x, y, z} in the room", false;
        if (pos && std::hypot(g.camera_position[0] - g.camera_target[0], g.camera_position[1] - g.camera_target[1], g.camera_position[2] - g.camera_target[2]) < 50)
            return why = "\"camera\" position and target must be at least 50 units apart", false;
        g.has_camera = pos;
        if (c.get("seconds").type != Value::Null) {
            const Value& s = c.get("seconds");
            if (s.type != Value::Number || !std::isfinite(s.number) || s.number < kGateSecondsMin || s.number > kGateSecondsMax)
                return why = "\"camera\" seconds is 0.5 to 20", false;
            g.seconds = s.number;
        }
    }
    return true;
}

struct GateNative {
    std::string name;
    uint32_t params = 0;
    int evnt_shift = -1;  // the byte that takes its map event's number (-1: none)
};
// The room table entry of a gate (its switch's number given). False with a reason.
inline bool gate_native(const std::string& actor, const std::string& variant, const GateFields& g, GateNative& n, std::string& why) {
    const GateKind* k = gate_info(actor, variant);
    if (!k) return why = actor + ": unknown variant \"" + variant + "\"", false;
    const uint32_t sw = !g.group.empty() ? g.group_switch & 0xFFu : g.enemies ? 0xFFu : g.sw.value & 0xFFu;
    n = GateNative{};
    n.name = k->name;
    const std::string v = k->variant;
    if (actor == "shutter") {
        // Htobi1/Htobi2 (daShutter): switch p & 0xFF, type (p >> 8) & 15 (0 the Tower of the Gods' double shutter, 1 the
        // Wind Temple's); Htobi3 (daShutter2): switch p & 0xFF (0xFF: it opens when the room's enemies are gone)
        n.params = (v == "wind" ? 1u << 8 : 0u) | sw;
    } else if (actor == "big_gate") {
        n.params = sw;  // Htetu1: switch p & 0xFF
    } else if (actor == "light_bridge") {
        n.params = sw;  // Gbrg00: switch p & 0xFF (0xFF: there for good)
    } else if (actor == "drop_ladder") {
        // Mhsg (daObjLadder): type p & 7 (its length), the switch (p >> 8) & 0xFF it falls on, its map event (p >> 16) &
        // 0xFF (0xFF none: it falls without a shot); the room table names it by length (Mhsg6 ... Mhsg4h)
        unsigned type = 0;
        for (unsigned i = 0; i < 5; ++i)
            if (kLadderLengths[i] == g.length_m) type = i;
        n.name = kLadderNames[type];
        n.params = 0xFFu << 16 | sw << 8 | type;
        if (g.cutscene) n.evnt_shift = 16;
    } else if (actor == "rising_stairs") {
        // Msdan (daObjMsdan): switch p & 0xFF, tall (p >> 16) & 1 (31 steps up 8 m), no sound (p >> 18) & 1, its map event
        // (p >> 24) & 0xFF (0xFF: the stage's "Msdan" event). A tall one, or one with the sound bit, rises without a shot
        n.params = 0xFFu << 24 | (g.tall ? 1u << 16 : 0u) | (!g.cutscene && !g.tall ? 1u << 18 : 0u) | sw;
        if (g.cutscene) n.evnt_shift = 24;
    }
    return true;
}

// ---- the stage's events -------------------------------------------------------------------------------------

// A point in the gate's frame from one in the room: the game turns the frame's offsets by the gate's angle about the
// vertical axis (cameraUniformRelationalPos: x' = x cos a + z sin a, z' = -x sin a + z cos a) and adds its position
inline std::array<double, 3> to_gate_frame(const std::array<double, 3>& world, const std::array<double, 3>& gate, double angle_degrees) {
    const double a = angle_degrees * 3.14159265358979323846 / 180.0, c = std::cos(a), s = std::sin(a);
    const double dx = world[0] - gate[0], dz = world[2] - gate[2];
    return {std::round(dx * c - dz * s), std::round(world[1] - gate[1]), std::round(dx * s + dz * c)};
}
inline std::array<double, 3> from_gate_frame(const std::array<double, 3>& local, const std::array<double, 3>& gate, double angle_degrees) {
    const double a = angle_degrees * 3.14159265358979323846 / 180.0, c = std::cos(a), s = std::sin(a);
    return {gate[0] + local[0] * c + local[2] * s, gate[1] + local[1], gate[2] - local[0] * s + local[2] * c};
}

struct GateShot {
    std::array<double, 3> center{}, eye{};  // the gate's frame
    unsigned hold = 30;                     // frames after the camera arrives
    bool operator==(const GateShot& o) const {
        auto close_to = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
            return std::fabs(a[0] - b[0]) < 2 && std::fabs(a[1] - b[1]) < 2 && std::fabs(a[2] - b[2]) < 2;
        };
        return close_to(center, o.center) && close_to(eye, o.eye) && hold == o.hold;
    }
};
inline GateShot gate_shot(const GateKind& k, const GateFields& g, const std::array<double, 3>& position, double angle) {
    GateShot s;
    s.center = {k.center[0], k.center[1], k.center[2]};
    s.eye = {k.eye[0], k.eye[1], k.eye[2]};
    if (std::string(k.kind) == "drop_ladder") s.eye[1] = 150 + g.length_m * 25, s.eye[2] = 700 + g.length_m * 40;
    if (g.has_camera) {
        s.center = to_gate_frame(g.camera_target, position, angle);
        s.eye = to_gate_frame(g.camera_position, position, angle);
    }
    s.hold = unsigned(std::lround((g.seconds > 0 ? g.seconds : k.seconds) * 30));
    return s;
}

struct GateEvent {
    std::string name;
    GateShot shot;
    std::string staff;                  // the gate's own staff ("" none)
    std::vector<std::string> actions;   // its cuts (OPEN or CLOSE)
    std::vector<std::string> dummies;   // actors that run during it (the stairs' steps)
    unsigned priority = 0, jingle = 0;
    bool map = false;
    // where it came from: the first gate that uses it (room index, actor index)
    size_t room = 0, actor = 0;
};
struct GateConflict {
    size_t room, actor, first_room, first_actor;
    std::string event;
};
struct GatePlan {
    std::vector<GateEvent> events;
    std::map<std::pair<size_t, size_t>, std::string> map_event;  // (room index, actor index) -> its map event's name
    std::vector<GateConflict> conflicts;  // gates of a shared event whose shots differ
};
// The events a stage's gates need: one per fixed name (the first gate's shot; a later gate of the same kind with a
// different shot is a conflict), one map event per ladder or stairs with its shot. StageT: mod_stages::Stage.
template <class StageT>
inline GatePlan gate_plan(const StageT& s) {
    GatePlan p;
    unsigned own = 0;
    for (size_t ri = 0; ri < s.rooms.size(); ++ri)
        for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
            const auto& a = s.rooms[ri].actors[ai];
            if (!gate_kind(a.actor)) continue;
            const GateKind* k = gate_info(a.actor, a.variant);
            if (!k || !a.gate.cutscene) continue;
            const std::array<double, 3> pos = {a.position.x, a.position.y, a.position.z};
            const GateShot shot = gate_shot(*k, a.gate, pos, a.angle);
            if (k->map_event) {
                char name[16];
                std::snprintf(name, sizeof name, "MODGATE%02u", own++);
                GateEvent e;
                e.name = name, e.shot = shot, e.map = true, e.room = ri, e.actor = ai;
                if (std::string(k->kind) == "rising_stairs") e.dummies = {"MsdanSb"};
                p.events.push_back(e);
                p.map_event[{ri, ai}] = name;
                continue;
            }
            for (const char* ev : {k->open_event, k->close_event}) {
                if (!ev) continue;
                auto it = std::find_if(p.events.begin(), p.events.end(), [&](const GateEvent& e) { return e.name == ev; });
                if (it != p.events.end()) {
                    if (!(it->shot == shot)) p.conflicts.push_back({ri, ai, it->room, it->actor, ev});
                    continue;
                }
                GateEvent e;
                e.name = ev, e.shot = shot, e.priority = k->priority, e.jingle = ev == k->open_event ? k->jingle : 0, e.room = ri, e.actor = ai;
                if (k->staff) e.staff = k->staff, e.actions = {ev == k->open_event ? "OPEN" : "CLOSE"};
                p.events.push_back(e);
            }
        }
    return p;
}

// The recipe event of a shot of its own (a room's water, a crystal switch): a map event whose camera is seen from the
// actor at `origin`, turned by `angle`, that starts it.
inline mods::json::Value shot_event_value(const std::string& name, const std::array<double, 3>& origin, double angle,
                                          const std::array<double, 3>& position, const std::array<double, 3>& target, double seconds) {
    using mods::json::Value;
    auto vec = [](const std::array<double, 3>& v) {
        Value a;
        a.type = Value::Array;
        a.array = {Value(v[0]), Value(v[1]), Value(v[2])};
        return a;
    };
    Value e;
    e["name"] = name;
    e["center"] = vec(to_gate_frame(target, origin, angle));
    e["eye"] = vec(to_gate_frame(position, origin, angle));
    e["move"] = Value(double(kCameraFrames));
    e["hold"] = Value(double(std::max(1L, std::lround(seconds * 30))));
    e["priority"] = Value(0.0);
    e["jingle"] = Value(0.0);
    e["map"] = Value(true);
    return e;
}

// The recipe's "events" (stage_builder.py check_events / stage_events.gate_event)
inline mods::json::Value gate_events_value(const GatePlan& p) {
    using mods::json::Value;
    Value out;
    out.type = Value::Array;
    auto vec = [](const std::array<double, 3>& v) {
        Value a;
        a.type = Value::Array;
        a.array = {Value(v[0]), Value(v[1]), Value(v[2])};
        return a;
    };
    for (const auto& e : p.events) {
        Value v;
        v["name"] = e.name;
        v["center"] = vec(e.shot.center);
        v["eye"] = vec(e.shot.eye);
        v["move"] = Value(double(kCameraFrames));
        v["hold"] = Value(double(std::max(1u, e.shot.hold)));
        v["priority"] = Value(double(e.priority));
        v["jingle"] = Value(double(e.jingle));
        if (!e.staff.empty()) {
            v["staff"]["name"] = e.staff;
            Value& acts = v["staff"]["actions"];
            acts.type = Value::Array;
            for (const auto& a : e.actions) acts.array.push_back(Value(a));
        }
        if (!e.dummies.empty()) {
            Value& d = v["dummies"];
            d.type = Value::Array;
            for (const auto& n : e.dummies) d.array.push_back(Value(n));
        }
        if (e.map) v["map"] = Value(true);
        out.array.push_back(v);
    }
    return out;
}

// ---- a gate in front of a door ------------------------------------------------------------------------------
// The game's doors (d_a_door10) offer A whenever Link stands in front of them; they know nothing of a shutter or big
// gate placed before them. Behind a shut gate, A starts the door's scene: the door rises, Link is sent through and
// walks into the gate, and the scene waits for him for ever (a softlock). So a door with a gate standing before it
// (within kGateDoorAhead in front of or behind the door, kGateDoorSide to either side, kGateDoorHeight up or down)
// takes the gate's switch as its own bars on that side (door10: p & 0xFF the front's, room a's, for a door of type 0;
// (p >> 20) & 0xFF the back's, room b's): while the gate is shut the bars are down and the door offers nothing; when
// the switch comes on the gate opens with its shot and the bars rise behind it (DEFAULT_STOP_OPEN).
inline constexpr double kGateDoorAhead = 400, kGateDoorSide = 300, kGateDoorHeight = 300;
inline bool gate_blocks_doors(const std::string& actor) { return actor == "shutter" || actor == "big_gate"; }
struct GateBars {
    unsigned front = 0xFF, back = 0xFF;  // the switches of the gates before the door on room a's / room b's side
    std::string front_gate, back_gate;   // their ids
    std::string conflict;                // why a gate can't bar the door ("" none)
};
// lock, back_given/back_value: the door's own; a, b its rooms; position and angle its place.
template <class StageT, class DoorT>
inline GateBars gate_bars(const StageT& s, const DoorT& d) {
    GateBars g;
    const double a = d.angle * 3.14159265358979323846 / 180.0, fx = std::sin(a), fz = std::cos(a);
    for (size_t ri = 0; ri < s.rooms.size(); ++ri) {
        if (ri != d.a && ri != d.b) continue;
        for (const auto& act : s.rooms[ri].actors) {
            if (!gate_blocks_doors(act.actor)) continue;
            const double dx = act.position.x - d.position.x, dz = act.position.z - d.position.z;
            const double ahead = dx * fx + dz * fz, side = dx * fz - dz * fx;
            if (std::fabs(ahead) > kGateDoorAhead || std::fabs(side) > kGateDoorSide || std::fabs(act.position.y - d.position.y) > kGateDoorHeight)
                continue;
            // the side: the gate's room, or (a door within one room) where it stands
            const bool front = d.a != d.b ? ri == d.a : ahead >= 0;
            if (act.gate.enemies && act.gate.group.empty()) {  // no switch to give the door as bars (a group's shutter has its group's)
                g.conflict = act.actor + " " + act.id + " opens when the enemies are dead and has no switch the door (rooms " + std::to_string(d.a) + ", " +
                             std::to_string(d.b) + ") could take as bars: move it away from the door, or use an enemies door (\"lock\": \"enemies\")";
                continue;
            }
            const unsigned sw = (act.gate.group.empty() ? act.gate.sw.value : act.gate.group_switch) & 0xFFu;
            if (front) {
                if (d.lock == "shutter" || d.lock == "sealed") continue;  // barred on its own switch already
                if (d.lock != "none")
                    g.conflict = act.actor + " " + act.id + " stands before a " + d.lock + " door (rooms " + std::to_string(d.a) + ", " +
                                 std::to_string(d.b) + "), whose own lock holds that side: move the gate, or put it on the other side";
                else if (g.front != 0xFF && g.front != sw)
                    g.conflict = "two gates with different switches stand before the door (rooms " + std::to_string(d.a) + ", " + std::to_string(d.b) + ")";
                else
                    g.front = sw, g.front_gate = act.id;
            } else {
                if (d.lock == "boss" || d.lock == "sealed")
                    g.conflict = act.actor + " " + act.id + " stands behind a " + d.lock + " door (rooms " + std::to_string(d.a) + ", " +
                                 std::to_string(d.b) + "), which has no back bars: move the gate away from the door";
                else if (d.back.given() && (d.back.value & 0xFFu) != sw)
                    g.conflict = act.actor + " " + act.id + " stands behind the door (rooms " + std::to_string(d.a) + ", " + std::to_string(d.b) +
                                 ") whose back_switch is another: give the door the gate's switch or none";
                else if (g.back != 0xFF && g.back != sw)
                    g.conflict = "two gates with different switches stand behind the door (rooms " + std::to_string(d.a) + ", " + std::to_string(d.b) + ")";
                else if (!d.back.given())
                    g.back = sw, g.back_gate = act.id;
            }
        }
    }
    return g;
}

// The gate and the bars behind it each order an event of their own when the switch comes on. Ordered in the same step,
// the gate's goes first (its priority). But an actor that runs between the two in a step (an and_switch) can set the
// switch after the gate has looked and before the door does: then the bars' event would play alone first, behind the
// gate that is still shut. So the door waits while its gate has not begun: it hasn't seen the switch, or its order has
// not become its event. From the gate's event on the door orders its own as always, and it follows the gate's.
enum class GateActor { None, Shutter, EarthShutter, BigGate };
inline GateActor gate_actor(const std::string& actor, const std::string& variant) {
    if (actor == "big_gate") return GateActor::BigGate;
    if (actor != "shutter") return GateActor::None;
    return variant == "earth" ? GateActor::EarthShutter : GateActor::Shutter;
}
// What the gate's actor says (the HD layouts of daShutter_c, daShutter2_c, daObjHtetu1_c).
struct GateState {
    bool in_event = false;  // its event runs (eventInfo.mCommand 2)
    int order = 0;          // a shutter: 1 its opening is ordered
    bool seen = false;      // a shutter: it saw the switch on in its last step
    int settling = -1;      // Htobi1, Htobi2: the steps after its creation in which a change only counts as seen
    int phase = 0;          // the big gate: 0 shut, 1 opening, 2 open
};
// the gate's switch is on: whether its opening has still to begin
inline bool gate_opening_pending(GateActor kind, const GateState& g) {
    if (g.in_event) return false;
    switch (kind) {
        case GateActor::Shutter: return g.order == 1 || (!g.seen && g.settling <= 0);
        case GateActor::EarthShutter: return g.order == 1 || !g.seen;
        case GateActor::BigGate: return g.phase == 0;
        default: return false;
    }
}

// Check (mod_stages_check.h): gates of one shared event whose shots differ; a gate before a door that can't take its
// switch as bars. ProblemT: mod_stages::Problem.
template <class StageT, class ProblemT>
inline void gate_problems(const StageT& s, std::vector<ProblemT>& out) {
    for (size_t di = 0; di < s.doors.size(); ++di) {
        const GateBars g = gate_bars(s, s.doors[di]);
        if (!g.conflict.empty())
            out.push_back({"error", s.id, "doors/" + std::to_string(di),
                           g.conflict + " (A at a door behind a shut gate would walk Link into the gate: a softlock)"});
    }
    const GatePlan p = gate_plan(s);
    for (const auto& c : p.conflicts) {
        const auto& a = s.rooms[c.room].actors[c.actor];
        const auto& f = s.rooms[c.first_room].actors[c.first_actor];
        out.push_back({"error", s.id, "rooms/" + std::to_string(c.room) + "/actors/" + std::to_string(c.actor),
                       a.actor + " " + a.id + " and " + f.actor + " " + f.id + " play the game's one " + c.event +
                           " event, so their camera shots must be the same relative to each gate: give them the same \"camera\" offset from "
                           "their gates (or leave it out on both), and the same seconds"});
    }
}

}  // namespace mod_stages
