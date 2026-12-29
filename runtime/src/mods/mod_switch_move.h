// SPDX-License-Identifier: MPL-2.0
// A mod model that moves on a stage switch ("switch_move", docs/mod-sdk-v3.md "Models that move on a switch"): the
// court's bars that rise while the fight is on, a grate that sinks, a bridge that slides out. While its "switch" (of the
// mod stage it stands in) is on and its "off_switch" isn't, it moves to its place plus "move", at a steady pace over
// "seconds", as the game's gates and shutters move (Htobi1's and Mhsg's steady steps, with the gate's sound as it starts);
// otherwise back to its place. Its collision goes with it. Pure code here; story_actors.cpp runs it on the live actor.
#pragma once
#include "mod_json.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace mod_switch_move {

struct Spec {
    bool enabled = false;
    std::string on, off;            // the switch it moves on (a name of the mod stage it is in), the one that sends it back
    std::array<float, 3> move{};    // how far it moves (game units)
    float seconds = 1;              // how long the move takes
    uint32_t sound = 0;             // a game sound as it starts moving (0: none)
};

// "switch_move": {switch, move: {x, y, z}, seconds?, off_switch?, sound?}. False with a reason.
inline bool parse(const mods::json::Value& v, Spec& out, std::string& why) {
    using V = mods::json::Value;
    out = Spec{};
    if (v.type != V::Object) return why = "switch_move is {switch, move: {x, y, z}, seconds?, off_switch?, sound?}", false;
    for (const auto& [k, x] : v.object)
        if (k != "switch" && k != "move" && k != "seconds" && k != "off_switch" && k != "sound")
            return why = "switch_move takes switch, move, seconds, off_switch and sound (not \"" + k + "\")", false;
    auto name = [](const V& n) {
        if (n.type != V::String || n.text.empty() || n.text.size() > 32) return false;
        for (char c : n.text)
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
        return true;
    };
    if (!name(v.get("switch"))) return why = "switch_move switch is a switch name of the mod stage the model stands in", false;
    out.on = v.get("switch").text;
    if (v.get("off_switch").type != V::Null) {
        if (!name(v.get("off_switch")) || v.get("off_switch").text == out.on) return why = "switch_move off_switch is another switch name: it sends the model back", false;
        out.off = v.get("off_switch").text;
    }
    const V& m = v.get("move");
    if (m.type != V::Object || m.object.size() != 3) return why = "switch_move move is {x, y, z} (game units)", false;
    int i = 0;
    for (const char* a : {"x", "y", "z"}) {
        const V& n = m.get(a);
        if (n.type != V::Number || !std::isfinite(n.number) || std::fabs(n.number) > 20000) return why = "switch_move move is {x, y, z}, each within 20000", false;
        out.move[size_t(i++)] = float(n.number);
    }
    if (std::hypot(out.move[0], out.move[1], out.move[2]) < 1) return why = "switch_move move must move it", false;
    if (v.get("seconds").type != V::Null) {
        const V& s = v.get("seconds");
        if (s.type != V::Number || !(s.number >= 0.1 && s.number <= 30)) return why = "switch_move seconds is 0.1..30", false;
        out.seconds = float(s.number);
    }
    if (v.get("sound").type != V::Null) {
        const V& s = v.get("sound");
        if (s.type != V::Number || !(s.number >= 1 && s.number <= 0xFFFFF) || std::floor(s.number) != s.number) return why = "switch_move sound is a game sound's id", false;
        out.sound = uint32_t(s.number);
    }
    out.enabled = true;
    return true;
}

// One step (30 a second): `at` (0 home .. 1 moved) toward `moved` at the move's steady pace; true when it started moving
// this step (its sound)
inline bool step(float& at, bool moved, const Spec& s, bool& moving) {
    const float target = moved ? 1.f : 0.f, pace = 1.f / (s.seconds * 30.f);
    const bool was = moving;
    if (std::fabs(at - target) <= pace) at = target, moving = false;
    else at += at < target ? pace : -pace, moving = true;
    return moving && !was;
}

}  // namespace mod_switch_move
