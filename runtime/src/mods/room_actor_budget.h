// SPDX-License-Identifier: MPL-2.0
// How many actors a mod may put in one room, and in the rooms the game loads together: the one place that holds it. The
// manifest checks of mod stages (mod_stages_manifest.h), the stage check (mod_stages_check.h), SDK v3's actors
// (story_world_manifest.h, story_actors.cpp) and the editor read it; the stage builder has no limit of its own.
//
// The numbers are measured (docs/mod-stages.md "How many actors a room holds": Nintendo's rooms, what each kind costs, what
// breaks first; measure again with WWHD_ROOM_LOAD_TRACE, room_load_trace.h). In short:
// - one room: a budget of points, as many as Nintendo's fullest room places actors (Outset, 474, most of them grass and
//   flowers). A kind's points follow its CPU time in a logic step: about 25 us of the game thread on an M3 Max for one point
//   (a pot), up to 55 for two, about 100 to 300 for four; a kind nobody has measured counts four;
// - the rooms loaded together (a room and those behind its doors and joins) are what the game can break on: all their
//   actors run and share the game's actor heap (10 MiB: an actor made when it is full crashes the game), its object heap
//   ("zelda", 44 MB: trees and lava take it) and its fixed tables (256 attack shapes, 768 targets, 256 bodies, 1280
//   colliders, 256 collision models, 200 lights; one more is left out without a word). Each kind's share of them is
//   measured (Cost); the stage is refused when the rooms loaded together need more than Shared's limits.
#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace room_budget {

inline constexpr unsigned kRoomPoints = 474;  // what one room's actors may take together (Nintendo's fullest room: 474)
// SDK v3 actors a package places (story_world_manifest.h, story_actors.cpp): they go into rooms that have the game's own actors
// already (or a mod stage's room, beside its own), so they keep the budget from before the stage limits were raised
inline constexpr unsigned kSdkRoomPoints = 64;
inline constexpr unsigned kHeaviest = 4;      // a kind that isn't listed

struct Kind {
    const char* actor;  // the manifest's name (mod stages and SDK v3 use the same)
    unsigned points;
};
// clang-format off
inline constexpr Kind kKinds[] = {
    // pieces that wait for Link
    {"pot", 1}, {"big_pot", 1}, {"barrel", 1}, {"crate", 1}, {"tree", 1}, {"chest", 1}, {"light", 1}, {"heat_shimmer", 1},
    {"crystal_switch", 1}, {"floor_switch", 1}, {"area_switch", 1}, {"and_switch", 1}, {"enemies_dead_switch", 1},
    {"moving_platform", 1}, {"elevator", 1}, {"rotating_platform", 1}, {"spike_wall", 1}, {"blade_trap", 1},
    {"big_gate", 1}, {"drop_ladder", 1}, {"light_bridge", 1},
    // flames (an emitter and an attack shape each), what takes two collision models, and the small enemies
    {"torch", 2}, {"fire", 2}, {"lava_flame", 2}, {"floor_spikes", 2}, {"shutter", 2}, {"beamos", 2},
    {"chuchu", 2}, {"keese", 2}, {"peahat", 2}, {"armos", 2},
    // the rest counts kHeaviest: bokoblin, darknut, wizzrobe, rising_stairs (15 or 31 steps), lava and every kind not listed
};
// clang-format on

// one placed actor of this kind; the game's own static props (SDK v3 "game:...") are pieces
inline unsigned points(const std::string& actor) {
    for (const auto& k : kKinds)
        if (actor == k.actor) return k.points;
    return actor.rfind("game:", 0) == 0 ? 1 : kHeaviest;
}
// a decoration or ambient effect, for the rooms loaded together only (in its room they have a count of their own,
// mod_stages_decor.h): the ones with cloth, a big heap or two collision models take more than a jar
inline unsigned decoration_points(const std::string& variant) {
    return variant == "tapestry" ? 4 : variant == "pennant" || variant == "knight_statue" || variant == "pillar" || variant == "fence_tall" ? 2 : 1;
}

// A room's actors by kind, to say what a room's points went on
struct Room {
    std::map<std::string, unsigned> kinds;
    unsigned total = 0;
    unsigned limit = kSdkRoomPoints;  // a mod stage's room: kRoomPoints
    void add(const std::string& actor, unsigned count = 1) { kinds[actor] += count, total += points(actor) * count; }
    bool over() const { return total > limit; }
    // "66 points of the 64 a room holds (12 bokoblin x 4, 9 chuchu x 2)", the biggest first
    std::string text() const {
        std::string list;
        auto left = kinds;
        while (!left.empty()) {
            const auto best = std::max_element(left.begin(), left.end(), [](const auto& a, const auto& b) {
                return a.second * points(a.first) < b.second * points(b.first);
            });
            list += (list.empty() ? "" : ", ") + std::to_string(best->second) + " " + best->first + " x " + std::to_string(points(best->first));
            left.erase(best);
        }
        return std::to_string(total) + " points of the " + std::to_string(limit) + " a room holds (" + list + ")";
    }
};


// ---- the rooms loaded together: what each actor takes of the game's shared heaps and tables ----
// Measured per actor (2026-12-02/05, US game, M3 Max; actorlimit-runs: rooms of 8 to 256 of one kind, the trace's tables
// and heap use above an empty room's). heap: the actor heap (KiB), object: the "zelda" heap (KiB); the tables: attack
// shapes, targets, bodies, colliders, collision models, lights. A kind made of several actors (a Bokoblin and its weapon, a
// Darknut and its armour, a Wizzrobe's copies) counts them all; for the Darknut the Mighty one.
struct Cost {
    double heap = 0, object = 0;
    unsigned attack = 0, target = 0, body = 0, colliders = 0, collision = 0, lights = 0;
};
// clang-format off
struct KindCost { const char* actor; Cost cost; };
inline constexpr KindCost kCosts[] = {
    {"pot", {11, 2.3, 0, 1, 1, 1, 0, 0}}, {"big_pot", {11, 2.4, 0, 1, 1, 1, 0, 0}}, {"barrel", {14.5, 2.4, 0, 1, 1, 1, 0, 0}},
    {"crate", {12, 2, 0, 1, 0, 1, 1, 0}}, {"tree", {17, 20, 0, 0, 0, 0, 1, 0}}, {"chest", {31, 2.8, 0, 0, 0, 0, 1, 0}},
    {"light", {1, 2.9, 1, 1, 0, 1, 0, 1}}, {"heat_shimmer", {1, 1, 0, 0, 0, 0, 0, 0}},
    {"crystal_switch", {18.5, 1.9, 0, 1, 1, 2, 0, 0}}, {"floor_switch", {13.3, 1.2, 0, 0, 0, 0, 1, 0}},
    {"area_switch", {1, 1, 0, 0, 0, 0, 0, 0}}, {"and_switch", {1, 1, 0, 0, 0, 0, 0, 0}}, {"enemies_dead_switch", {1, 1, 0, 0, 0, 0, 0, 0}},
    {"moving_platform", {15.5, 1.4, 0, 0, 0, 0, 1, 0}}, {"elevator", {12, 1, 0, 0, 0, 0, 1, 0}},
    {"rotating_platform", {15.3, 1.4, 0, 0, 0, 0, 1, 0}}, {"spike_wall", {12, 1, 0, 0, 0, 0, 1, 0}},
    {"blade_trap", {15.8, 1.5, 1, 0, 1, 1, 1, 0}}, {"big_gate", {12, 1, 0, 0, 0, 0, 1, 0}}, {"drop_ladder", {12, 1, 0, 0, 0, 0, 1, 0}},
    {"light_bridge", {20, 1.3, 0, 0, 0, 0, 0, 0}}, {"torch", {32.8, 2.8, 1, 2, 1, 2, 0, 1}}, {"fire", {1, 2.5, 2, 2, 1, 3, 0, 0}},
    {"lava_flame", {27, 1.4, 1, 1, 0, 1, 0, 0}}, {"floor_spikes", {17.5, 1.4, 1, 0, 1, 1, 2, 0}}, {"shutter", {24, 1, 0, 0, 0, 0, 2, 0}},
    {"beamos", {44, 4.4, 1, 1, 1, 2, 0, 0}}, {"chuchu", {60.8, 3.8, 0, 0, 0, 1, 0, 0}}, {"keese", {21.3, 4.2, 1, 1, 1, 3, 0, 0}},
    {"peahat", {35.8, 4.7, 2, 2, 2, 3, 0, 0}}, {"armos", {22.8, 3.9, 0, 1, 1, 4, 0, 0}}, {"bokoblin", {66.3, 9, 0, 4, 1, 5, 0, 1}},
    {"darknut", {133, 58, 1, 13, 1, 14, 0, 0}}, {"wizzrobe", {180, 16, 3, 4, 0, 4, 0, 3}}, {"lava", {1, 118, 0, 0, 0, 0, 0, 0}},
};
// a rising staircase: per step (15 or 31 of them)
inline constexpr Cost kStairStep{11.7, 1.1, 0, 0, 0, 0, 1, 0};
// a kind nobody has measured (and SDK v3 "mod" actors in a stage's room): the worst measured of each
inline constexpr Cost kUnmeasured{180, 120, 3, 13, 2, 14, 2, 3};
struct VariantCost { const char* variant; Cost cost; };
inline constexpr VariantCost kDecorationCosts[] = {
    {"knight_statue", {72, 2.1, 0, 0, 0, 0, 0, 0}}, {"stone_tablet", {12, 1, 0, 0, 0, 0, 1, 0}}, {"pedestal", {22, 1.1, 0, 0, 0, 0, 1, 0}},
    {"pillar", {62, 3.8, 0, 1, 1, 1, 2, 0}}, {"tapestry", {12, 34, 0, 2, 0, 2, 1, 0}}, {"pennant", {88, 2.1, 0, 1, 1, 1, 0, 0}},
    {"table", {14, 1.5, 0, 0, 0, 0, 1, 0}}, {"long_table", {14, 1.5, 0, 0, 0, 0, 1, 0}}, {"fence", {25, 4, 0, 3, 0, 3, 1, 0}},
    {"fence_tall", {56, 4, 0, 6, 0, 6, 2, 0}}, {"crate", {12, 2, 0, 1, 0, 1, 1, 0}}, {"black_block", {12, 2, 0, 0, 0, 0, 1, 0}},
    {"golden_box", {12, 2, 0, 1, 0, 1, 1, 0}}, {"mossy_block", {12, 2, 0, 0, 0, 0, 1, 0}}, {"water_jar", {11, 2.4, 0, 1, 1, 1, 0, 0}},
    {"barrel", {14.5, 2.4, 0, 1, 1, 1, 0, 0}}, {"stool", {11, 2.4, 0, 1, 1, 1, 0, 0}}, {"skull", {11, 2.4, 0, 1, 1, 1, 0, 0}},
    {"bucket", {11, 2.4, 0, 1, 1, 1, 0, 0}}, {"rock", {11, 1.9, 0, 1, 1, 1, 0, 0}}, {"ice_block", {18.5, 1.5, 0, 1, 0, 1, 1, 0}},
    {"lamp", {11, 1.4, 0, 1, 0, 1, 0, 1}},
    // ambient effects: snow and dust are one weather tag; fireflies per firefly
    {"snow", {1, 1, 0, 0, 0, 0, 0, 0}}, {"dust", {1, 1, 0, 0, 0, 0, 0, 0}}, {"fireflies", {22.5, 1.4, 0, 1, 0, 1, 0, 1}},
};
inline constexpr Cost kUnmeasuredDecoration{88, 34, 0, 6, 1, 6, 2, 1};
// clang-format on
inline Cost cost(const std::string& actor) {
    for (const auto& k : kCosts)
        if (actor == k.actor) return k.cost;
    return kUnmeasured;
}
inline Cost decoration_cost(const std::string& variant) {
    for (const auto& k : kDecorationCosts)
        if (variant == k.variant) return k.cost;
    return kUnmeasuredDecoration;
}
// What the rooms loaded together may take: the actor heap's 10 MiB less what Link, his items, drops and effects need (4 rooms
// of 16 Darknuts, 8.3 MiB, ran; 6 crashed; the game's own fullest rooms take 2.7 MiB at most), half of the object heap's free
// 41 MB, and each table less 16 entries (8 lights) for Link, his items, bombs and drops.
inline constexpr double kHeapKiB = 8704, kObjectKiB = 20480;
inline constexpr unsigned kAttack = 240, kTarget = 752, kBody = 240, kColliders = 1264, kCollision = 240, kLights = 192;
struct Shared {
    Cost use;
    void add(const Cost& c, unsigned n = 1) {
        use.heap += c.heap * n, use.object += c.object * n, use.attack += c.attack * n, use.target += c.target * n, use.body += c.body * n;
        use.colliders += c.colliders * n, use.collision += c.collision * n, use.lights += c.lights * n;
    }
    // empty when it fits; else what is over, as "actor heap 9.1 of 8.5 MiB, bodies 251 of 240"
    std::string over() const {
        std::string out;
        auto add = [&](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
        char b[96];
        if (use.heap > kHeapKiB) std::snprintf(b, sizeof b, "actor heap %.1f of %.1f MiB", use.heap / 1024, kHeapKiB / 1024), add(b);
        if (use.object > kObjectKiB) std::snprintf(b, sizeof b, "object heap %.1f of %.1f MiB", use.object / 1024, kObjectKiB / 1024), add(b);
        const std::pair<const char*, std::pair<unsigned, unsigned>> tables[] = {
            {"attack shapes", {use.attack, kAttack}}, {"targets", {use.target, kTarget}}, {"bodies", {use.body, kBody}},
            {"colliders", {use.colliders, kColliders}}, {"collision models", {use.collision, kCollision}}, {"lights", {use.lights, kLights}}};
        for (const auto& [name, v] : tables)
            if (v.first > v.second) add(std::string(name) + " " + std::to_string(v.first) + " of " + std::to_string(v.second));
        return out;
    }
};

}  // namespace room_budget
