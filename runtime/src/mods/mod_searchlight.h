// SPDX-License-Identifier: MPL-2.0
// A mod lamp that works as the Forsaken Fortress's searchlight, from data (docs/mod-sdk-v3.md "Searchlights of your
// own"): a mod actor's "searchlight". Its spot sweeps a path at the game's pace, the lamp turns to it, the game's own
// light lights it (light_spot.h), a beam model of the mod's stretches from the lens to the spot, and Link found in it is
// caught as the fortress catches him (search_find.h, the fortress's catch event and camera) and sent to a place. The
// rules are d_a_obj_search's: the spot moves from point to point (dLib_pathMove, 20 units a step at the game's 30
// steps a second, about 6 m a second), it shines from 16:00 to 4:00, Link is found after 15 steps in its beam (its catch
// capsule: radius 460 from the lens to the spot, where the beam first hits collision) unless he is within 20 m of the lens
// or stands still in a barrel; then it follows him (modeFind) through the catch. Pure code here (the manifest's
// field and the sweep), unit-tested in story_world_manifest_test; story_actors.cpp runs it on the live actors.
#pragma once
#include "mod_json.h"
#include "light_spot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mod_searchlight {

inline constexpr float kStepUnits = 20;      // the spot's pace a step (d_a_obj_search: 20 units)
inline constexpr unsigned kFindSteps = 15;   // steps in the spot before Link is found
inline constexpr float kNearLamp = 2000;     // within this of the lamp he isn't found (the fortress's rule)
inline constexpr unsigned kRearmSteps = 150;  // after a catch, steps before the light finds again (5 s)
inline constexpr int kFadeStep = 20;          // its light comes and goes 20 of 255 a step (d_a_obj_search: cLib_chaseS(mAlpha, 255 or 0, 20))
// how the lamp turns (d_a_obj_search: cLib_addCalcAngleS2 on its head's angles): toward its path point at a 30th of the
// difference a step while it sweeps (modeSearchPath), toward Link + 1 m at a 10th once it has found him (modeFind), at most
// 0x400 (5.6 degrees) a step either way
inline constexpr int kSweepEase = 30, kTrackEase = 10, kEaseMax = 0x400;
inline constexpr float kTrackHeight = 100;    // it aims at Link's place + 1 m (modeFind's tracking offset)

struct Spec {
    bool enabled = false;
    std::vector<std::array<float, 3>> path;  // the points the spot sweeps (world)
    bool closed = true;                      // round and round (false: back and forth)
    float speed = kStepUnits;                // units a step
    std::array<float, 3> lens{};             // where the light leaves, in the lamp's frame (turned with it)
    float radius = 460, strength = 2;
    uint32_t rgb = 0xFFE6B4;
    bool night_only = true;                  // shines from `from` to `to` (false: always)
    float from = 16, to = 4;                 // its hours: the fortress's 16:00 to 4:00 (the game: time >= 240 or <= 60 degrees)
    std::string glass;                       // a material of the lamp's model that glows with its light (its glass)
    float glass_glow = 1;                    // that material's glow while it shines (0..4), faded with the light
    bool turn = true;                        // the lamp turns to the spot (its yaw and pitch)
    std::string head;                        // a bone of its skinned model that turns instead (its rest pose looking along +z); the body stays
    std::string yoke;                        // with head: a bone that takes the yaw (about its +y), the head then only the pitch (about its +x)
    bool catches = false;                    // "caught": Link is sent to the place
    std::string caught_stage;                // "" the stage the lamp is in; "stage:<id>" one of the mod's; a game stage
    unsigned caught_room = 0, caught_point = 0;
    std::string stops_switch, stops_flag;    // dark while this stage switch (the mod stage it is in) or mod flag is on
    std::string beam;                        // a mod actor of the same mod: the beam model, stretched from the lens to the spot
    float beam_length = 100;                 // that model's length along its +z (units at scale 1)
};

// "searchlight": {path, path_closed?, speed_m?, lens?, radius?, strength?, color?, hours?, turn?, caught?, stops_on?,
// beam?, beam_length?}. False with a reason.
inline bool parse(const mods::json::Value& v, Spec& out, std::string& why) {
    using V = mods::json::Value;
    out = Spec{};
    static const char* const keys[] = {"path", "path_closed", "speed_m", "lens", "radius", "strength", "color", "hours", "turn", "head", "yoke", "caught", "stops_on", "beam", "beam_length", "glass"};
    if (v.type != V::Object) return why = "searchlight is {path: [points], caught?, stops_on?, beam?, ...}", false;
    for (const auto& [k, x] : v.object)
        if (std::none_of(std::begin(keys), std::end(keys), [&](const char* n) { return k == n; }))
            return why = "searchlight takes path, path_closed, speed_m, lens, radius, strength, color, hours, turn, head, yoke, caught, stops_on, beam, beam_length and glass (not \"" + k + "\")", false;
    auto point = [](const V& p, std::array<float, 3>& to) {
        if (p.type != V::Object || p.object.size() != 3) return false;
        int i = 0;
        for (const char* a : {"x", "y", "z"}) {
            const V& n = p.get(a);
            if (n.type != V::Number || !std::isfinite(n.number) || std::fabs(n.number) > 1e7) return false;
            to[size_t(i++)] = float(n.number);
        }
        return true;
    };
    const V& path = v.get("path");
    if (path.type != V::Array || path.array.size() < 2 || path.array.size() > 16) return why = "searchlight path is 2 to 16 points {x, y, z} on the ground it sweeps", false;
    for (const auto& p : path.array) {
        std::array<float, 3> q{};
        if (!point(p, q)) return why = "searchlight path is 2 to 16 points {x, y, z} on the ground it sweeps", false;
        out.path.push_back(q);
    }
    if (v.get("path_closed").type != V::Null) {
        if (v.get("path_closed").type != V::Bool) return why = "searchlight path_closed is true or false", false;
        out.closed = v.get("path_closed").boolean;
    }
    if (v.get("speed_m").type != V::Null) {  // metres a second -> units a step (30 steps a second, 100 units a metre)
        const V& s = v.get("speed_m");
        if (s.type != V::Number || !(s.number >= 0.5 && s.number <= 30)) return why = "searchlight speed_m is 0.5..30 (metres a second; the fortress's 6)", false;
        out.speed = float(s.number * 100 / 30);
    }
    if (v.get("lens").type != V::Null && !point(v.get("lens"), out.lens)) return why = "searchlight lens is {x, y, z} in the lamp's frame", false;
    if (v.get("radius").type != V::Null) {
        const V& r = v.get("radius");
        if (r.type != V::Number || !(r.number >= light_spot::kMinRadius && r.number <= 2000)) return why = "searchlight radius is 20..2000 (the fortress's 460)", false;
        out.radius = float(r.number);
    }
    if (v.get("strength").type != V::Null) {
        const V& r = v.get("strength");
        if (r.type != V::Number || !(r.number >= light_spot::kMinStrength && r.number <= light_spot::kMaxStrength)) return why = "searchlight strength is 0.1..4", false;
        out.strength = float(r.number);
    }
    if (v.get("color").type != V::Null) {
        const std::string c = v.get("color").string();
        if (c.size() != 7 || c[0] != '#' || c.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return why = "searchlight color is \"#rrggbb\"", false;
        out.rgb = uint32_t(std::stoul(c.substr(1), nullptr, 16));
    }
    if (const V& h = v.get("hours"); h.type != V::Null) {
        // "night" (the fortress's 16:00 to 4:00), "always", or its own {from, to} (hours 0..24; from > to goes over midnight)
        if (h.type == V::Object) {
            const V &f = h.get("from"), &t = h.get("to");
            if (h.object.size() != 2 || f.type != V::Number || t.type != V::Number || !(f.number >= 0 && f.number <= 24) || !(t.number >= 0 && t.number <= 24) || f.number == t.number)
                return why = "searchlight hours is \"night\" (16:00 to 4:00, the fortress's), \"always\" or {from, to} (hours 0..24, not the same)", false;
            out.from = float(f.number), out.to = float(t.number);
        } else {
            const std::string s = h.string();
            if (s != "night" && s != "always") return why = "searchlight hours is \"night\" (16:00 to 4:00, the fortress's), \"always\" or {from, to} (hours 0..24, not the same)", false;
            out.night_only = s == "night";
        }
    }
    if (const V& g = v.get("glass"); g.type != V::Null) {  // its glass glows with its light (a material of its model)
        if (g.type != V::Object || g.get("material").type != V::String || g.get("material").text.empty() || g.get("material").text.size() > 64 ||
            (g.get("glow").type != V::Null && (g.get("glow").type != V::Number || !(g.get("glow").number >= 0 && g.get("glow").number <= 4))) ||
            g.object.size() > 2 || (g.object.size() == 2 && g.get("glow").type == V::Null))
            return why = "searchlight glass is {material: <a material of the lamp's model>, glow?: 0..4 (1)}: it glows while the light shines", false;
        out.glass = g.get("material").text;
        if (g.get("glow").type == V::Number) out.glass_glow = float(g.get("glow").number);
    }
    if (v.get("turn").type != V::Null) {
        if (v.get("turn").type != V::Bool) return why = "searchlight turn is true or false", false;
        out.turn = v.get("turn").boolean;
    }
    if (v.get("head").type != V::Null) {  // the bone that turns (the try-4 beacon's head), as the game's searchlight turns its head
        const std::string& h = v.get("head").text;
        if (v.get("head").type != V::String || h.empty() || h.size() > 32) return why = "searchlight head is the name of a bone of the lamp's skinned model", false;
        if (!out.turn) return why = "searchlight head turns: not with \"turn\": false", false;
        out.head = h;
    }
    if (v.get("yoke").type != V::Null) {  // the fortress's lamp: its yoke turns about the post, its head tilts in the yoke
        const std::string& y = v.get("yoke").text;
        if (v.get("yoke").type != V::String || y.empty() || y.size() > 32 || out.head.empty() || y == out.head)
            return why = "searchlight yoke is a bone of the lamp's skinned model that takes the yaw, with a head (another bone) that tilts", false;
        out.yoke = y;
    }
    if (const V& c = v.get("caught"); c.type != V::Null) {
        if (c.type != V::Object || c.get("room").type != V::Number || c.get("point").type != V::Number || c.get("room").number < 0 || c.get("room").number > 63 ||
            c.get("point").number < 0 || c.get("point").number > 255 || (c.get("stage").type != V::Null && c.get("stage").type != V::String))
            return why = "searchlight caught is {room, point, stage?}: where its catch sends Link (a spawn point; stage \"stage:<id>\" one of the mod's, or a game stage; default the lamp's stage)", false;
        for (const auto& [k, x] : c.object)
            if (k != "room" && k != "point" && k != "stage") return why = "searchlight caught takes room, point and stage", false;
        out.catches = true;
        out.caught_room = unsigned(c.get("room").number), out.caught_point = unsigned(c.get("point").number);
        out.caught_stage = c.get("stage").string();
    }
    if (const V& s = v.get("stops_on"); s.type != V::Null) {
        if (s.type != V::Object || s.object.size() != 1 || (s.get("switch").type != V::String && s.get("flag").type != V::String))
            return why = "searchlight stops_on is {switch: <a switch of the mod stage it is in>} or {flag: <a mod flag>}: dark while it is on (an operator's defeat switch, say)", false;
        out.stops_switch = s.get("switch").string(), out.stops_flag = s.get("flag").string();
    }
    if (v.get("beam").type != V::Null) {
        if (v.get("beam").type != V::String || v.get("beam").text.empty()) return why = "searchlight beam is the id of a mod actor (the beam's model)", false;
        out.beam = v.get("beam").text;
    }
    if (v.get("beam_length").type != V::Null) {
        const V& l = v.get("beam_length");
        if (l.type != V::Number || !(l.number >= 1 && l.number <= 10000)) return why = "searchlight beam_length is 1..10000 (the beam model's length along +z at scale 1)", false;
        out.beam_length = float(l.number);
    }
    out.enabled = true;
    return true;
}

// The sweep: the spot moves toward its point at `speed` a step; arriving, the next point (round, or back and forth)
struct Sweep {
    bool started = false;
    std::array<float, 3> at{};
    size_t next = 1;
    int dir = 1;
    unsigned in_light = 0, rearm = 0;
    int light = -1;            // its light 0..255 (the game's mAlpha); -1: not yet (set at once, as the game's create does)
    int mode = -1;             // what it does now (Mode); -1 not yet
    float glass = -1;          // the glass's glow last set
    bool catching = false;     // its catch runs (search_find)
    bool eye_inside = false;   // the camera's eye is inside its beam
    unsigned since_log = 0;
    // where the lamp looks (the game's head angles, s16 units: yaw from +z toward +x, pitch down positive), eased each
    // step toward its target (aim_step); the spot is where that look meets the target's ground (`spot`)
    bool aimed = false;
    int16_t yaw = 0, pitch = 0;
    std::array<float, 3> spot{};
    bool locked = false;       // it has found Link: it stops sweeping and follows him (modeFind) until its catch ends
};
// what a searchlight does (wwhd_searchlight_state): dark (its hours, stops_on, an event), sweeping, Link found in its spot
enum Mode { Dark = 0, Sweeping = 1, Found = 2 };
inline const char* mode_name(int m) { return m == Dark ? "dark" : m == Found ? "found" : "sweeping"; }
// a demo step's "searchlights": true (story_demo); the lights now stay lit through every event and demo, as the
// fortress's, so it changes nothing (kept for the manifests that have it)
inline bool g_demo_keeps_lights = false;
inline void step(Sweep& s, const Spec& spec) {
    const auto& p = spec.path;
    if (p.size() < 2) return;
    if (!s.started) s = Sweep{}, s.started = true, s.at = p[0];
    float left = spec.speed;
    for (int guard = 0; guard < 32 && left > 0; ++guard) {
        const auto& to = p[s.next];
        const float dx = to[0] - s.at[0], dy = to[1] - s.at[1], dz = to[2] - s.at[2], d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d > left) {
            s.at = {s.at[0] + dx / d * left, s.at[1] + dy / d * left, s.at[2] + dz / d * left};
            return;
        }
        s.at = to;
        left -= d;
        if (spec.closed) s.next = (s.next + 1) % p.size();
        else {
            if (int(s.next) + s.dir < 0 || int(s.next) + s.dir >= int(p.size())) s.dir = -s.dir;
            s.next = size_t(int(s.next) + s.dir);
        }
    }
}
// a head bone's turn in the lamp's own space (pose ActorSpace, rest pose along +z): `yaw` degrees about +y relative to the
// lamp's own heading, then `pitch` degrees about +x (down positive): a quaternion x, y, z, w
inline std::array<float, 4> head_turn(float yaw, float pitch) {
    const double y = yaw * 3.14159265358979323846 / 360, p = pitch * 3.14159265358979323846 / 360;  // half angles
    const double cy = std::cos(y), sy = std::sin(y), cp = std::cos(p), sp = std::sin(p);
    // qY(yaw) * qX(pitch)
    return {float(cy * sp), float(sy * cp), float(-sy * sp), float(cy * cp)};
}
// one bone's turn of `degrees` about its own +y (a yoke) or +x (a head tilting in it): a quaternion x, y, z, w
inline std::array<float, 4> about_y(float degrees) {
    const double h = degrees * 3.14159265358979323846 / 360;
    return {0, float(std::sin(h)), 0, float(std::cos(h))};
}
inline std::array<float, 4> about_x(float degrees) {
    const double h = degrees * 3.14159265358979323846 / 360;
    return {float(std::sin(h)), 0, 0, float(std::cos(h))};
}
// the lamp's turn to look from `from` at `to`: degrees, pitch (down positive, as the game's angle x) and yaw
inline std::array<float, 2> aim(const std::array<float, 3>& from, const std::array<float, 3>& to) {
    const float dx = to[0] - from[0], dy = to[1] - from[1], dz = to[2] - from[2];
    const float flat = std::sqrt(dx * dx + dz * dz);
    return {float(-std::atan2(dy, flat) * 180 / 3.14159265358979323846), float(std::atan2(dx, dz) * 180 / 3.14159265358979323846)};
}
// cLib_addCalcAngleS2: a step of the difference / scale toward `want`, at most `max_step`, the short way round
inline int16_t ease_angle(int16_t current, int16_t want, int scale, int max_step) {
    const int diff = int16_t(uint16_t(want) - uint16_t(current));
    int st = diff / scale;
    if (st > max_step) st = max_step;
    if (st < -max_step) st = -max_step;
    if (st == 0 && diff != 0) st = diff > 0 ? 1 : -1;
    return int16_t(uint16_t(current) + uint16_t(st));
}
// the lamp's look this step: its angles eased toward `target` (a 30th sweeping, a 10th tracking; at once the first
// time), and the spot where the look meets the target's height (its ground: the path point's, or Link's feet at
// `ground`), or at the target's distance when the look runs (nearly) level
inline void aim_step(Sweep& s, const std::array<float, 3>& lens, const std::array<float, 3>& target, float ground, bool tracking) {
    constexpr double kPi = 3.14159265358979323846;
    const double dx = target[0] - lens[0], dy = target[1] - lens[1], dz = target[2] - lens[2], flat = std::sqrt(dx * dx + dz * dz);
    const int16_t want_yaw = int16_t(std::lround(std::atan2(dx, dz) * 32768 / kPi)), want_pitch = int16_t(std::lround(-std::atan2(dy, flat) * 32768 / kPi));
    if (!s.aimed) s.yaw = want_yaw, s.pitch = want_pitch, s.aimed = true;
    else {
        const int scale = tracking ? kTrackEase : kSweepEase;
        s.yaw = ease_angle(s.yaw, want_yaw, scale, kEaseMax), s.pitch = ease_angle(s.pitch, want_pitch, scale, kEaseMax);
    }
    const double y = s.yaw * kPi / 32768, p = s.pitch * kPi / 32768;
    const double ux = std::sin(y) * std::cos(p), uy = -std::sin(p), uz = std::cos(y) * std::cos(p);
    double t = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (uy < -0.05 && ground < lens[1]) t = std::min((ground - lens[1]) / uy, 4 * t + 1000);
    s.spot = {float(lens[0] + ux * t), float(lens[1] + uy * t), float(lens[2] + uz * t)};
}
// the lamp's look in degrees (pitch down positive, yaw), as aim() gives them
inline std::array<float, 2> look_degrees(const Sweep& s) { return {float(s.pitch) * 180.f / 32768.f, float(s.yaw) * 180.f / 32768.f}; }
// Link in its beam this step, d_a_obj_search's player_check: its catch capsule (radius `radius`, the fortress's 460) runs
// from the lens to the spot, where the beam first hit the stage's collision, so a wall that stops the beam hides what
// is past it; Link (his place + 1 m) within it counts unless he is within 20 m of the lens, or stands still (speed under
// 0.1) inside a barrel
inline constexpr float kLinkMiddle = 100;     // where on Link the capsule is measured (the old island's and modeFind's 1 m)
inline constexpr float kStillSpeed = 0.1f;    // a barrel hides him only below this speed (player_check)
inline bool finds(const Spec& spec, const std::array<float, 3>& lens, const std::array<float, 3>& spot, const std::array<float, 3>& link,
                  bool still_in_barrel = false) {
    const float px = link[0] - lens[0], py = link[1] + kLinkMiddle - lens[1], pz = link[2] - lens[2];
    if (px * px + py * py + pz * pz < kNearLamp * kNearLamp || still_in_barrel) return false;
    const float bx = spot[0] - lens[0], by = spot[1] - lens[1], bz = spot[2] - lens[2], len2 = bx * bx + by * by + bz * bz;
    const float u = len2 > 1 ? std::clamp((px * bx + py * by + pz * bz) / len2, 0.f, 1.f) : 0.f;
    const float dx = px - bx * u, dy = py - by * u, dz = pz - bz * u;
    return dx * dx + dy * dy + dz * dz < spec.radius * spec.radius;
}
inline constexpr float kBeamReach = 16000;    // the beam's line: 160 m from the lens (light_matrix), cut at its first hit
inline constexpr float kLensFront = 100;      // it starts at the lens's front, 1 m out (the old island's; past the lamp's own model)
// the beam's line this step: from the lens front along the lamp's look, kBeamReach long
inline void beam_line(const Sweep& s, const std::array<float, 3>& lens, std::array<float, 3>& from, std::array<float, 3>& to) {
    constexpr double kPi = 3.14159265358979323846;
    const double y = s.yaw * kPi / 32768, p = s.pitch * kPi / 32768;
    const double u[3] = {std::sin(y) * std::cos(p), -std::sin(p), std::cos(y) * std::cos(p)};
    for (int k = 0; k < 3; ++k) from[size_t(k)] = float(lens[size_t(k)] + u[k] * kLensFront), to[size_t(k)] = float(lens[size_t(k)] + u[k] * kBeamReach);
}
// the hours it shines (the game's searchlight: 16:00 to 4:00, its time >= 240 or <= 60 degrees; a mod's own from..to)
inline bool shines(const Spec& spec, float hour) {
    if (!spec.night_only) return true;
    return spec.from > spec.to ? hour >= spec.from || hour <= spec.to : hour >= spec.from && hour <= spec.to;
}
// whether it shines this step: its hours and not stopped (d_a_obj_search _execute: the clock and its operator only; an
// event or a demo leaves it lit, as the fortress's lamps sweep through its cutscenes)
inline bool lit(const Spec& spec, float hour, bool stopped) { return shines(spec, hour) && !stopped; }
// whether it looks for Link this step: not while an event or a demo runs (the fortress's find is an event of its own,
// which can't start while another runs), except its own catch
inline bool watches(bool event_runs, bool catching) { return !event_runs || catching; }
// its light's strength 0..255 a step toward on or off (d_a_obj_search's mAlpha: cLib_chaseS by 20): a fade of 13 steps
inline int light_step(int light, bool on) { return on ? std::min(255, light + kFadeStep) : std::max(0, light - kFadeStep); }
// whether the camera's eye is inside the beam (a cone from the lens, `radius` wide at the spot, with a margin): the beam
// model then fills the view from inside, so it is put away while the eye is there
inline bool eye_in_beam(const std::array<float, 3>& lens, const std::array<float, 3>& spot, float radius, const std::array<float, 3>& eye, float margin = 150) {
    const float ax = spot[0] - lens[0], ay = spot[1] - lens[1], az = spot[2] - lens[2], len2 = ax * ax + ay * ay + az * az;
    if (len2 < 1) return false;
    const float ex = eye[0] - lens[0], ey = eye[1] - lens[1], ez = eye[2] - lens[2];
    const float t = (ex * ax + ey * ay + ez * az) / len2;  // 0 at the lens, 1 at the spot
    if (t < -0.05f || t > 1.05f) return false;
    const float px = ex - ax * t, py = ey - ay * t, pz = ez - az * t, r = std::max(t, 0.f) * radius + margin;
    return px * px + py * py + pz * pz < r * r;
}

}  // namespace mod_searchlight
