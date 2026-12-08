// SPDX-License-Identifier: MPL-2.0
// Per-actor overrides of a game enemy's own values (docs/mod-sdk-v3.md "Enemy health and speed", docs/mod-stages.md):
// "health" and "speed" on an enemy a mod places (an SDK v3 manifest actor, or a mod stage's room actor). The game's own
// create runs first and sets the enemy's values from its own table (daRd_c: l_HIO health, daTn: 15 or 30 by its armour,
// ...); then the override replaces them, so the game's values stay the default.
//  - health: fopAc_ac_c::health and max_health (+0x3A1, +0x3A0, signed bytes): the game's own units, the damage its hits
//    take off (a sword's slash 1 or 2, a parry 4, ...). 1..127.
//  - speed: a factor on the distance it covers each step (0.25..4): every step its own code moves it (its speedF, its
//    root motion, its jumps) and the port scales that step's ground move, measured around its execute, before its
//    collision runs again the next step. Teleports and launches (a step over 600 units) are left as they are.
// Pure code here; story_enemies runs it on the live actors.
#pragma once
#include "mod_json.h"

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace enemy_overrides {

inline constexpr float kMinSpeed = 0.25f, kMaxSpeed = 4.f, kLongStep = 600.f;
inline constexpr int kMaxHealth = 127;  // the game keeps health in a signed byte

struct Override {
    int health = -1;   // -1: the game's own
    float speed = 1;   // 1: the game's own
    bool any() const { return health >= 0 || speed != 1; }
    bool operator==(const Override&) const = default;
};

// the enemies that take them (mod stages' and SDK v3's names)
inline bool supported(const std::string& kind) {
    return kind == "redead" || kind == "bokoblin" || kind == "moblin" || kind == "darknut" || kind == "chuchu" || kind == "keese";
}
inline const char* supported_list() { return "redead, bokoblin, moblin, darknut, chuchu and keese"; }

// "health" and "speed" of an enemy's actor entry (absent: the game's own). False with a reason.
inline bool parse(const mods::json::Value& actor, const std::string& kind, Override& out, std::string& why) {
    using V = mods::json::Value;
    out = Override{};
    const bool h = actor.get("health").type != V::Null, s = actor.get("speed").type != V::Null;
    if (!h && !s) return true;
    if (!supported(kind)) return why = "\"health\" and \"speed\" are for a " + std::string(supported_list()) + " (not a " + kind + ")", false;
    if (h) {
        const V& v = actor.get("health");
        if (v.type != V::Number || std::floor(v.number) != v.number || v.number < 1 || v.number > kMaxHealth)
            return why = "\"health\" is 1..127: the game's own units, the damage its hits take off (a sword's slash 1 or 2)", false;
        out.health = int(v.number);
    }
    if (s) {
        const V& v = actor.get("speed");
        if (v.type != V::Number || !(v.number >= kMinSpeed && v.number <= kMaxSpeed))
            return why = "\"speed\" is a factor 0.25..4 on the distance it covers (1: its own)", false;
        out.speed = float(v.number);
    }
    return true;
}

// one step's ground move scaled: `after` from `before` by `speed` in x and z (its fall or jump in y stays its own); a
// teleport or launch (over kLongStep) is left as it is. True when it changed `after`.
inline bool scale_step(const std::array<float, 3>& before, std::array<float, 3>& after, float speed) {
    if (speed == 1) return false;
    const float dx = after[0] - before[0], dz = after[2] - before[2];
    if (dx * dx + dz * dz > kLongStep * kLongStep || (dx == 0 && dz == 0)) return false;
    after[0] = before[0] + dx * speed;
    after[2] = before[2] + dz * speed;
    return true;
}

// a mod stage's enemies with overrides: the game's actors its rooms create, known by their stage, room and place
struct StageEnemy {
    std::string stage;  // the stage's game name (7 letters)
    unsigned room = 0;
    std::array<float, 3> position{};
    std::string kind;
    Override values;
};
inline std::vector<StageEnemy>& stage_enemies() {
    static std::vector<StageEnemy> list;
    return list;
}
// the stage enemy placed here (its home), if any: within 2 units on the ground
inline const StageEnemy* stage_enemy(const std::string& stage, unsigned room, const std::array<float, 3>& home) {
    for (const auto& e : stage_enemies())
        if (e.stage == stage && e.room == room && std::fabs(e.position[0] - home[0]) < 2 && std::fabs(e.position[2] - home[2]) < 2) return &e;
    return nullptr;
}

}  // namespace enemy_overrides
