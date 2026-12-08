// SPDX-License-Identifier: MPL-2.0
// Mod stages: moving puzzles and traps (docs/mod-stages.md, "Moving platforms and traps"). Each kind is the game's own
// actor from the Tower of the Gods, the Wind Temple or the Forsaken Fortress, chosen because it moves without ordering
// a stage event (dungeon-design/MOVING-NINTENDO.md) and loads its archive from the permanent pack szs_permanent2. Their
// parameter words are decoded from the decomp (wwhd_src d/actor): Hmlif d_a_hmlif, Hbrf1 d_a_obj_hbrf1, Hami1
// d_a_amiprop, Htoge1 d_a_toge, Trap d_a_obj_trap, SMtoge d_a_mtoge, Hmos1 d_a_obj_bemos. The names are the stage
// actor names of the RPX's dStage_objectNameInf table (not the archives'). The platforms are the game's
// moving collision (dBgS_MoveBgActor / dBgW MOVE_BG): Link rides them as he rides the game's.
// Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
#pragma once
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
#include "mod_stages_puzzle.h"

namespace mod_stages {

// The fields of a moving kind (only the ones its kind takes are set).
struct MovingFields {
    SwitchRef sw;                               // "switch": the switch that drives it
    std::vector<std::array<double, 3>> path;    // a moving platform's points after its position
    double speed = 2;                           // a moving platform's speed (m/s, 0.5 to 4.5 in steps of 0.5)
    bool loop = false;                          // its path closes (back to its position) instead of going back and forth
    bool smooth = false;                        // it glides through the points and turns to face its way, without stopping
    double dwell = 0;                           // a moving platform's rest at each stop (s, 0 to 10 in steps of 0.1; 0 none)
    std::string starts = "down";                // an elevator: down (rises while the switch is on) or up (sinks)
    std::string axis = "vertical";              // a rotating platform's axis
    std::array<double, 3> to{};                 // a blade trap's far end
    bool has_to = false;
    std::string pace = "normal";                // a blade trap's speed: normal, fast or fastest
    double range = 7;                           // a beamos's sight (m, 5 to 30)
    bool sound = true;                          // floor spikes: their sound (the game gives it to one tile of a group)
    bool operator==(const MovingFields&) const = default;
};

inline bool moving_kind(const std::string& a) {
    static const std::set<std::string> kinds = {"moving_platform", "elevator", "rotating_platform", "floor_spikes", "blade_trap", "spike_wall", "beamos"};
    return kinds.count(a) > 0;
}
// the moving kinds, for messages
inline constexpr const char* kMovingKinds = "moving_platform, elevator, rotating_platform, floor_spikes, blade_trap, spike_wall or beamos";

// The manifest keys only the moving kinds take (the manifest's actor_keys lists them too).
inline constexpr const char* kMovingKeys[] = {"switch", "path", "speed", "loop", "smooth", "dwell_s", "starts", "axis", "to", "range_m", "sound"};

// Hmlif's speed table (d_a_hmlif.cpp hmlifSpeeds): index i moves (i + 1) * 5/3 units a frame, 0.5 m/s steps at 30
// frames a second; the actor caps the index at 8.
inline unsigned platform_speed_index(double metres_per_second) {
    return unsigned(std::clamp(std::lround(metres_per_second / 0.5) - 1, 0L, 8L));
}
// A moving platform's rest at its stops ("dwell_s"): tenths of a second in the fourth argument byte of each of its room
// path's points (d_a_hmlif reads none of them), which the port's hook on daHmlif_c::lift_normal_move waits out at 30
// frames a second (mod_stages.cpp). 0: no rest, the game's own move.
inline constexpr double kMaxPlatformDwell = 10;
inline uint8_t platform_dwell_tenths(double seconds) { return uint8_t(std::clamp(std::lround(seconds * 10), 0L, long(kMaxPlatformDwell * 10))); }
inline unsigned platform_dwell_frames(uint8_t tenths) { return unsigned(tenths) * 3; }
// One step of a platform coming to rest on its stop at the game's slow speed (cLib_addCalcPos2 with scale 1, as the
// game's own move): true when it is there.
inline bool platform_arrive(float pos[3], const float target[3], float speed) {
    const float d[3] = {target[0] - pos[0], target[1] - pos[1], target[2] - pos[2]};
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len <= speed || len < 0.01f) return std::copy(target, target + 3, pos), true;
    if (!(speed > 0)) return false;
    for (int k = 0; k < 3; ++k) pos[k] += d[k] * (speed / len);
    return false;
}
inline constexpr double kElevatorTravel = 750;  // Hbrf1: 7.5 m at 10 units a frame
inline constexpr double kSpikeWallTravel = 300;  // Mtoge: hidden 3 m below its position

// The fields of a moving kind from its manifest entry (the other moving keys are refused). False with a reason.
inline bool parse_moving(const std::string& actor, const mods::json::Value& av, MovingFields& m, std::string& why) {
    using mods::json::Value;
    m = MovingFields{};
    auto has = [&](const char* k) { return av.get(k).type != Value::Null; };
    static const std::map<std::string, std::set<std::string>> fields = {
        {"moving_platform", {"path", "speed", "loop", "smooth", "dwell_s"}},
        {"elevator", {"switch", "starts"}},
        {"rotating_platform", {"switch", "axis"}},
        {"floor_spikes", {"switch", "sound"}},
        {"blade_trap", {"to", "speed"}},
        {"spike_wall", {"switch"}},
        {"beamos", {"range_m"}},
    };
    const auto& own = fields.at(actor);
    for (const char* k : kMovingKeys)
        if (has(k) && !own.count(k)) return why = "\"" + std::string(k) + "\" is not a field of a " + actor, false;
    // the puzzle kit's and the enemies' fields are not theirs either
    for (const char* k : {"sets", "seconds", "hold", "weight", "stays_down", "style", "lit", "inputs", "mode", "radius", "height", "once", "timing",
                          "appears_on_switch", "appears_when_enemies_dead", "locked_until_switch", "wake_radius", "wakes_on_switch", "notice_m",
                          "notice_height_m", "leash_m", "scale", "variant", "radius_m", "height_m", "width_m", "count", "brightness"})
        if (has(k)) return why = "\"" + std::string(k) + "\" is not a field of a " + actor, false;
    auto boolean = [&](const char* k, bool& b) {
        if (!has(k)) return true;
        if (av.get(k).type != Value::Bool) return why = "\"" + std::string(k) + "\" is true or false", false;
        return b = av.get(k).boolean, true;
    };
    auto text = [&](const char* k, std::string& s, std::initializer_list<const char*> allowed) {
        if (!has(k)) return true;
        const std::string v = av.get(k).type == Value::String ? av.get(k).text : std::string();
        std::string list;
        for (const char* a : allowed) {
            if (v == a) return s = v, true;
            list += (list.empty() ? "" : ", ") + std::string(a);
        }
        return why = "\"" + std::string(k) + "\" is " + list, false;
    };
    auto xyz = [&](const Value& q, std::array<double, 3>& pt) {
        if (q.type != Value::Object || q.object.size() != 3) return false;
        int k = 0;
        for (const char* axis : {"x", "y", "z"}) {
            const Value& c = q.get(axis);
            if (c.type != Value::Number || !std::isfinite(c.number) || std::fabs(c.number) > 100000) return false;
            pt[size_t(k++)] = c.number;
        }
        return true;
    };
    if (has("switch") && !parse_switch(av.get("switch"), m.sw, why, "switch")) return false;
    if (own.count("switch") && !m.sw.given())
        return why = "a " + actor + " needs \"switch\": the switch that drives it" +
                     (actor == "floor_spikes" ? std::string(" (without one the game's spikes follow a wind tag)") : std::string()), false;
    if (actor == "moving_platform") {
        const Value& pv = av.get("path");
        if (pv.type != Value::Array || pv.array.empty() || pv.array.size() > 15)
            return why = "a moving_platform needs \"path\": 1 to 15 points {x, y, z} it moves to after its position", false;
        for (const auto& q : pv.array) {
            std::array<double, 3> pt{};
            if (!xyz(q, pt)) return why = "\"path\" is a list of 1 to 15 points {x, y, z} in the room", false;
            m.path.push_back(pt);
        }
        if (has("speed")) {
            const Value& s = av.get("speed");
            if (s.type != Value::Number || !(s.number >= 0.5 && s.number <= 4.5))
                return why = "a moving_platform's \"speed\" is 0.5 to 4.5 (metres a second, in steps of 0.5)", false;
            m.speed = s.number;
        }
        if (!boolean("loop", m.loop) || !boolean("smooth", m.smooth)) return false;
        if (m.loop && m.path.size() < 2) return why = "a looping moving_platform needs at least 2 points in \"path\" (with its position, a triangle)", false;
        if (has("dwell_s")) {
            const Value& d = av.get("dwell_s");
            if (d.type != Value::Number || !(d.number >= 0 && d.number <= kMaxPlatformDwell) || std::fabs(d.number * 10 - std::round(d.number * 10)) > 1e-6)
                return why = "a moving_platform's \"dwell_s\" is 0 to 10 (seconds it rests at each stop, in steps of 0.1)", false;
            m.dwell = d.number;
            if (m.smooth && m.dwell > 0) return why = "a smooth moving_platform glides through its points without stopping: it has no \"dwell_s\"", false;
        }
    }
    if (!text("starts", m.starts, {"down", "up"}) || !text("axis", m.axis, {"vertical", "horizontal"}) || !boolean("sound", m.sound)) return false;
    if (actor == "blade_trap") {
        if (!has("to") || !xyz(av.get("to"), m.to)) return why = "a blade_trap needs \"to\": the far end {x, y, z} of the line it rushes along", false;
        m.has_to = true;
        if (!text("speed", m.pace, {"normal", "fast", "fastest"})) return false;
    }
    if (has("range_m")) {
        const Value& r = av.get("range_m");
        if (r.type != Value::Number || !(r.number >= 5 && r.number <= 30) || std::floor(r.number) != r.number)
            return why = "a beamos's \"range_m\" is 5 to 30 (whole metres)", false;
        m.range = r.number;
    }
    return true;
}

// The native entry of a moving kind, with its switch given (sw.value). position is the actor's (x, y, z): a moving
// platform's and a blade trap's room path starts there. False with a reason.
struct MovingNative {
    std::string name;
    uint32_t params = 0;
    uint16_t angle_x = 0, angle_z = 0;
    bool keep_angle = true;                    // false: the heading is 0 whatever the manifest's angle (the rotating floor)
    std::vector<std::array<double, 4>> path;   // a room path (absolute points, fourth byte 0xFF... as the builder writes)
    int path_byte = -1;                         // the parameter byte its number goes into
    bool path_loop = false;                     // the path's closed flag
};
inline bool moving_native(const std::string& actor, const MovingFields& m, const std::array<double, 3>& position, MovingNative& n, std::string& why) {
    n = MovingNative{};
    const uint32_t sw = m.sw.given() ? m.sw.value & 0xFF : 0xFF;
    if (actor == "moving_platform") {
        // Hmlif (daHmlif_c::Create): its path switch p & 0xFF (0xFF none: the path never changes), room path (p >> 8) & 0xFF,
        // speed index (p >> 16) & 15, direction (p >> 20) & 3 (0 forwards), start point (p >> 22) & 31 (0: its position),
        // type (p >> 27) & 15 (0 the platform; 1 and 2 the tall ones with an eye), smooth bit 31. It always moves: an open
        // path back and forth, a closed one round; it slows at each point unless smooth, and turns back or on without a
        // rest (Nintendo's tower platforms never wait). Its rest (dwell_s) goes into each point's fourth byte, in tenths of a
        // second, for the port's hook (platform_dwell_tenths).
        n.name = "Hmlif";
        n.params = (m.smooth ? 1u : 0u) << 31 | uint32_t(platform_speed_index(m.speed)) << 16 | 0xFFu;
        const double rest = platform_dwell_tenths(m.dwell);
        n.path.push_back({position[0], position[1], position[2], rest});
        for (const auto& q : m.path) n.path.push_back({q[0], q[1], q[2], rest});
        n.path_byte = 1, n.path_loop = m.loop;
        return true;
    }
    if (actor == "elevator") {
        // Hbrf1 (daObjHbrf1::Act_c): switch p & 0xFF, type (p >> 8) & 1, event (p >> 16) & 0xFF. Type 1 waits at its
        // position until the switch is on, then rises 750 units (10 a frame), and sinks back when it goes off; type 0 is
        // the other way round (up while off). Event 0 and 1 order the Wind Temple's LiftMove camera event and its event
        // bits: 0xFF orders none.
        n.name = "Hbrf1";
        n.params = 0xFFu << 16 | (m.starts == "down" ? 1u : 0u) << 8 | sw;
        return true;
    }
    if (actor == "rotating_platform") {
        // Hami1 (daAmiProp_c): switch p & 0xFF, axis (p >> 8) & 15 (0 x, 1 y). Each time its switch changes it turns a
        // quarter turn about that axis to angle x + 0x4000 (then a further quarter), rideable (TypicalRotY carry). Its
        // vertical turns aim at angle x + 0x4000 too, so the floor lies flat (angle x 0) with heading 0: a quarter turn
        // per change. The horizontal one stands up as a wall (angle x -0x4000, as the Wind Temple's) and the first
        // change lays it flat.
        n.name = "Hami1";
        if (m.axis == "vertical") n.params = 1u << 8 | sw, n.keep_angle = false;
        else n.params = sw, n.angle_x = 0xC000;
        return true;
    }
    if (actor == "floor_spikes") {
        // Htoge1 (daToge_c): switch p & 0xFF (0xFF: a wind tag drives it), sound (p >> 8) & 15. While the switch is off the
        // spikes stand and pulse up and down (0 to -60 units) and hurt; when it comes on they sink 150 units.
        n.name = "Htoge1";
        n.params = (m.sound ? 1u : 0u) << 8 | sw;
        return true;
    }
    if (actor == "blade_trap") {
        // Trap (daObjTrap_c): room path p & 0xFF (its first two points: x and z; it keeps its own height), speed type
        // (p >> 8) & 15 (0, 1, 2: 50, 80, 100 units a frame, waiting 30, 10, 0 frames; 15 the default 50). It waits at its
        // end until Link is within 4 m in front of it along the line, rushes to the other end (or a wall, or a block), and
        // goes back.
        n.name = "Trap";
        n.params = uint32_t(m.pace == "fastest" ? 2 : m.pace == "fast" ? 1 : 0) << 8;
        n.path = {{position[0], position[1], position[2], 0}, {m.to[0], position[1], m.to[2], 0}};
        n.path_byte = 0;
        return true;
    }
    if (actor == "spike_wall") {
        // Mtoge (daMtoge_c): switch p & 0xFF. Hidden 300 units below its position while the switch is off; it rises when the
        // switch comes on and sinks when it goes off. If the next switch (number + 1) is on when the room loads it stays
        // down for good (Check warns).
        n.name = "SMtoge";  // its stage actor name (the archive is Mtoge)
        n.params = sw;
        return true;
    }
    if (actor == "beamos") {
        // Hmos (daBemos_c) type (p >> 28) 0, the blue-eyed Beamos: it turns, and fires its laser at Link inside 500 + 100 * (p
        // & 0xFF) units in front of it. Angle z: its drop table & 63 and save bit >> 6 (0x1FFF: none).
        n.name = "Hmos1";  // its stage actor name (Hmos2 and Hmos3 are the other types; the archive is Hmos)
        n.params = uint32_t(std::lround(m.range - 5));
        n.angle_z = 0x1FFF;
        return true;
    }
    return why = actor + " is not a moving kind", false;
}

// Every switch reference of a moving kind (all are read, none set), for allocation and Check.
inline std::vector<SwitchRef*> moving_switch_refs(MovingFields& m) { return {&m.sw}; }

}  // namespace mod_stages
