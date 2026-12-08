// A mod stage room's "surfaces": the game's collision attributes for the triangles of one of the ground model's
// materials (stage_builder.py check_surface / with_attrs writes them into the room's room.dzb). They are the info words
// the game's own rooms carry (d_bg_s.cpp): word 1 the wall code (bits 8-11, dBgS::GetWallCode), the special code
// (12-15, GetSpecialCode) and the ground code (21-25, GetGroundCode); word 0 the material sound (8-12, GetMtrlSndId)
// and the shadow-through bit (27, GetShdwThrough); word 3 what passes through (dBgW's GetPoly*Through bits).
// Names for the codes the game's player code reads (d_a_player_main.cpp): wall 1 climbs like the vines (col_climb),
// 2 is a wall whose top edge Link doesn't grab nor hang from (his ledge grab and hang-fall skip it), 4 a ladder;
// ground 4 is an abyss (falling onto it restarts the room, col_void). Other codes as numbers.
#pragma once
#include "mod_json.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mod_stages {

inline constexpr unsigned kMaxSurfaces = 64;  // stage_builder.py MAX_SURFACES

struct Surface {
    std::optional<unsigned> wall, ground, special, sound;  // codes 0..15, 0..31, 0..15, 0..31 (none: the surface's own)
    bool shadows = true;              // false: shadows pass through (drawn on what is below)
    std::vector<std::string> pass;    // "camera", "objects", "link", "arrows", "bombs", "boomerang", "rope"
    bool operator==(const Surface&) const = default;
};

namespace surfaces {
struct Name { const char* name; unsigned code; };
inline constexpr Name kWall[] = {{"normal", 0}, {"climb", 1}, {"no_grab", 2}, {"ladder", 4}};
inline constexpr Name kGround[] = {{"normal", 0}, {"abyss", 4}};
inline constexpr Name kPass[] = {{"camera", 0x01}, {"objects", 0x02}, {"link", 0x04}, {"arrows", 0x08},
                                 {"bombs", 0x20}, {"boomerang", 0x40}, {"rope", 0x80}};
inline constexpr const char* kRule =
    "{\"wall\": normal, climb, no_grab, ladder or 0..15, \"ground\": normal, abyss or 0..31, \"special\": 0..15, \"sound\": 0..31, "
    "\"shadows\": false, \"pass\": [camera, objects, link, arrows, bombs, boomerang, rope]}";

template <size_t N>
inline std::optional<unsigned> code(const mods::json::Value& v, const Name (&names)[N], unsigned top) {
    using mods::json::Value;
    if (v.type == Value::String) {
        for (const auto& n : names)
            if (v.text == n.name) return n.code;
        return std::nullopt;
    }
    if (v.type == Value::Number && v.number >= 0 && v.number <= top && v.number == double(unsigned(v.number))) return unsigned(v.number);
    return std::nullopt;
}
inline constexpr Name kNone[] = {{"", 0}};
// a surfaces entry; false when it has no field, a field of another name or a value out of its range
inline bool parse(const mods::json::Value& v, Surface& out) {
    using mods::json::Value;
    if (v.type != Value::Object || v.object.empty()) return false;
    out = {};
    for (const auto& [k, x] : v.object) {
        if (k == "wall") { if (!(out.wall = code(x, kWall, 15))) return false; }
        else if (k == "ground") { if (!(out.ground = code(x, kGround, 31))) return false; }
        else if (k == "special") { if (x.type != Value::Number || !(out.special = code(x, kNone, 15))) return false; }
        else if (k == "sound") { if (x.type != Value::Number || !(out.sound = code(x, kNone, 31))) return false; }
        else if (k == "shadows") { if (x.type != Value::Bool) return false; out.shadows = x.boolean; }
        else if (k == "pass") {
            if (x.type != Value::Array) return false;
            for (const auto& e : x.array) {
                bool known = false;
                for (const auto& n : kPass) known |= e.type == Value::String && e.text == n.name;
                if (!known) return false;
                for (const auto& had : out.pass) if (had == e.text) return false;
                out.pass.push_back(e.text);
            }
        } else
            return false;
    }
    return true;
}
}  // namespace surfaces

// the entry as the manifest and the recipe write it (names where the code has one)
inline mods::json::Value surface_value(const Surface& s) {
    using mods::json::Value;
    Value v;
    v.type = Value::Object;
    const auto named = [](const auto& names, unsigned c) {
        for (const auto& n : names)
            if (n.code == c) return Value(std::string(n.name));
        return Value(double(c));
    };
    if (s.wall) v["wall"] = named(surfaces::kWall, *s.wall);
    if (s.ground) v["ground"] = named(surfaces::kGround, *s.ground);
    if (s.special) v["special"] = Value(double(*s.special));
    if (s.sound) v["sound"] = Value(double(*s.sound));
    if (!s.shadows) v["shadows"] = Value(false);
    if (!s.pass.empty()) {
        Value& p = v["pass"];
        p.type = Value::Array;
        for (const auto& x : s.pass) p.array.push_back(Value(x));
    }
    return v;
}

}  // namespace mod_stages
