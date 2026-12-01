// SPDX-License-Identifier: MPL-2.0
// Mod stages: water whose level moves on a switch (docs/mod-stages.md, "Water that drains and fills"). A room's
// "water" entry names a switch and the height its water goes to while that switch is on: the water drains (a lower
// level) or fills (a higher one), and goes back when the switch goes off.
//
// The game's own moving water (decomp wwhd_src d/actor): the Tower of the Gods' trial rooms (daObjTide, d_a_obj_tide.cpp)
// raise and lower a water surface by moving a background collision whose triangles carry the game's water bit, together
// with its model; daTagWaterlevel (d_a_tag_waterlevel.cpp) eases the level towards its target (cLib_addCalc, a step
// that grows each frame) and daObjTide plays JA_SE_ATM_SHIREN_SEA_DOWN / _UP while it moves. Link's swimming follows
// by itself: his water check (dBgS_SplGrpChk) reads the water group's triangles where they are each frame. A mod
// stage's water is already the game's water: the col_water triangles in the room's own collision (stage_builder.py
// build_dzb: a group with the water bit, 0x100) and its surface drawn by the room's BG model 1 (the game's water layer:
// the kit's sea materials). The port moves both: the water triangles' vertices (the builder gives them vertices of
// their own) and their planes, then the game's own cBgW::MakeNodeTree (what a moving BG's Move does each frame), and
// the BG model's base matrix (daBg_c::draw calculates the model from it each frame).
//
// The camera shot is the game's switch-gated event tag (TagEv, d_a_tag_event.cpp), as Nintendo's dungeons place it:
// while its arrival switch (p >> 16 & 0xFF) is off it waits; when it comes on and Link is within its cylinder (radius
// scale x * 100, height scale y * 100) it orders its map event (p >> 24 & 0xFF, the stage.dzs EVNT entry) and sets its
// own switch (p >> 8 & 0xFF), which keeps it from playing again. The event (stage_events.py gate_event) moves the camera
// to the manifest's place looking at its target, holds Link and keeps the shot for its seconds.
// Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "mod_json.h"
#include "mod_stages_puzzle.h"

namespace mod_stages {

inline constexpr double kWaterSpeedMin = 0.25, kWaterSpeedMax = 5, kWaterSpeedDefault = 1;  // metres a second
inline constexpr double kWaterTravelMax = 5000;   // the most the water moves (game units; the builder checks it)
inline constexpr double kWaterTravelMin = 10;     // the least (a level at the modelled height moves nothing)
inline constexpr double kWaterSecondsDefault = 3;  // the shot's hold after the camera arrives
inline constexpr unsigned kWaterCameraWait = 30;   // frames the water waits for the camera to arrive (kCameraFrames)
inline constexpr uint8_t kWaterTagScale = 255;     // TagEv's cylinder: 25.5 m round its place and 25.5 m up and down
inline constexpr uint32_t kWaterSoundDown = 0x701C, kWaterSoundUp = 0x701B;  // JA_SE_ATM_SHIREN_SEA_DOWN / _UP (d_a_obj_tide.h)

struct WaterFields {
    bool given = false;
    SwitchRef sw;              // "switch": while it is on the water is at `level`
    double level = 0;          // "level": the height of the surface while the switch is on (game units)
    double speed = kWaterSpeedDefault;  // "speed": metres a second at most
    bool sound = true;         // "sound": the Tower of the Gods' water sound while it moves
    bool has_camera = false;   // "camera" given: the shot when the switch comes on
    std::array<double, 3> camera_position{}, camera_target{};
    double seconds = kWaterSecondsDefault;
    unsigned shown_switch = 0xFF;  // the event tag's own switch (given by parse: one the game sets)
    bool operator==(const WaterFields&) const = default;
};

// A room's "water" entry. False with a reason.
inline bool parse_water(const mods::json::Value& v, WaterFields& w, std::string& why) {
    using mods::json::Value;
    w = WaterFields{};
    if (v.type != Value::Object) return why = "\"water\" is {\"switch\", \"level\", \"speed\"?, \"sound\"?, \"camera\"?}", false;
    for (const auto& [k, x] : v.object)
        if (k != "switch" && k != "level" && k != "speed" && k != "sound" && k != "camera")
            return why = "\"water\" has switch, level, speed, sound and camera (not \"" + k + "\")", false;
    if (v.get("switch").type == Value::Null) return why = "\"water\" needs \"switch\": while it is on the water is at \"level\"", false;
    if (!parse_switch(v.get("switch"), w.sw, why, "switch")) return why = "water: " + why, false;
    const Value& level = v.get("level");
    if (level.type != Value::Number || !std::isfinite(level.number) || std::fabs(level.number) > 100000)
        return why = "\"water\" needs \"level\": the height (game units) its surface goes to while the switch is on", false;
    w.level = level.number;
    if (v.get("speed").type != Value::Null) {
        const Value& s = v.get("speed");
        if (s.type != Value::Number || !(s.number >= kWaterSpeedMin && s.number <= kWaterSpeedMax))
            return why = "the water's \"speed\" is 0.25 to 5 (metres a second)", false;
        w.speed = s.number;
    }
    if (v.get("sound").type != Value::Null) {
        if (v.get("sound").type != Value::Bool) return why = "the water's \"sound\" is true or false", false;
        w.sound = v.get("sound").boolean;
    }
    if (v.get("camera").type != Value::Null) {
        const Value& c = v.get("camera");
        if (c.type != Value::Object) return why = "the water's \"camera\" is {\"position\", \"target\", \"seconds\"?}", false;
        for (const auto& [k, x] : c.object)
            if (k != "position" && k != "target" && k != "seconds") return why = "the water's \"camera\" has position, target and seconds (not \"" + k + "\")", false;
        auto point = [&](const char* key, std::array<double, 3>& out) {
            const Value& p = c.get(key);
            if (p.type != Value::Object || p.object.size() != 3) return false;
            int i = 0;
            for (const char* axis : {"x", "y", "z"}) {
                const Value& n = p.get(axis);
                if (n.type != Value::Number || !std::isfinite(n.number) || std::fabs(n.number) > 100000) return false;
                out[size_t(i++)] = n.number;
            }
            return true;
        };
        if (!point("position", w.camera_position) || !point("target", w.camera_target))
            return why = "the water's \"camera\" needs position and target: points {x, y, z} in the room (the camera stands at position and looks at target)", false;
        if (std::hypot(w.camera_position[0] - w.camera_target[0], w.camera_position[1] - w.camera_target[1], w.camera_position[2] - w.camera_target[2]) < 50)
            return why = "the water's \"camera\" position and target must be at least 50 units apart", false;
        if (c.get("seconds").type != Value::Null) {
            const Value& s = c.get("seconds");
            if (s.type != Value::Number || !std::isfinite(s.number) || s.number < 0.5 || s.number > 20) return why = "the water's \"camera\" seconds is 0.5 to 20", false;
            w.seconds = s.number;
        }
        w.has_camera = true;
    }
    w.given = true;
    return true;
}

// The level's motion, one 30 Hz step: `offset` (from the modelled height) moves towards `target` at up to `speed`
// metres a second, speeding up over half a second and slowing to a stop at the target, as daTagWaterlevel's eased
// level does. True while it still moves.
struct WaterMotion {
    double offset = 0, velocity = 0;  // game units, units a step
};
inline bool water_step(WaterMotion& m, double target, double speed) {
    const double top = std::clamp(speed, kWaterSpeedMin, kWaterSpeedMax) * 100.0 / 30.0, accel = top / 15.0;
    const double dist = target - m.offset;
    if (std::fabs(dist) <= std::max(0.05, accel * 0.5)) {
        m.offset = target, m.velocity = 0;
        return false;
    }
    const double want = std::copysign(std::min(top, std::sqrt(2 * accel * std::fabs(dist))), dist);
    m.velocity += std::clamp(want - m.velocity, -accel, accel);
    if (m.velocity == 0) m.velocity = std::copysign(accel, dist);
    if ((m.velocity > 0) == (dist > 0) && std::fabs(m.velocity) >= std::fabs(dist)) {
        m.offset = target, m.velocity = 0;
        return false;
    }
    m.offset += m.velocity;
    return true;
}

// The event tag of a room's water shot (TagEv): type 0xFF (Link in its cylinder orders the event), its own switch
// (p >> 8: set when the shot starts), the water's switch (p >> 16: it waits until that is on), its map event
// (p >> 24: the builder writes the number in, evnt_shift 24). Its angle z (the event bit it waits for) is 0xFFFF: none.
inline uint32_t water_tag_params(const WaterFields& w) {
    return 0xFFu << 24 | (w.sw.value & 0xFFu) << 16 | (w.shown_switch & 0xFFu) << 8 | 0xFFu;
}
// The map event's name of room `room`'s water shot.
inline std::string water_event_name(unsigned room) {
    char name[16];
    std::snprintf(name, sizeof name, "MODWATER%02u", room % 100);
    return name;
}

}  // namespace mod_stages
