// SPDX-License-Identifier: MPL-2.0
// How many actors a mod may put in one room: a budget of points, the one place that holds it. The manifest checks of mod
// stages (mod_stages_manifest.h), the stage check (mod_stages_check.h), SDK v3's actors (story_world_manifest.h,
// story_actors.cpp) and the editor read it; the stage builder has no limit of its own.
//
// The numbers are measured (docs/mod-stages.md "How many actors a room holds": Nintendo's rooms, what each kind costs, what
// breaks first; measure again with WWHD_ROOM_LOAD_TRACE, room_load_trace.h). In short:
// - a kind's points follow its CPU time in a logic step: about 25 us of the game thread on an M3 Max for one point (a pot),
//   up to 55 for two, about 100 to 300 for four;
// - a kind that takes more than one of the game's shared tables (256 collision models, 256 bodies, 256 attack shapes) has at
//   least as many points as it takes entries (floor spikes and a shutter: 2 collision models each);
// - a kind nobody has measured counts four, so a room holds as many of them as before there were points (16). That is also
//   why no kind counts more than four: a package made for "16 actors" keeps working whatever it placed.
#pragma once
#include <algorithm>
#include <map>
#include <string>

namespace room_budget {

inline constexpr unsigned kRoomPoints = 64;   // what one room's actors may take together
inline constexpr unsigned kHeaviest = 4;      // a kind that isn't listed
// The rooms loaded together (a room and those behind its doors and joins): all their actors run, and share the game's actor
// heap (10 MiB: an actor made when it is full crashes the game) and its tables of 256. 224 points stay under both: the
// worst kinds take about 43 KiB a point, and each point one table entry at most. Check warns above it.
inline constexpr unsigned kLoadedPoints = 224;

struct Kind {
    const char* actor;  // the manifest's name (mod stages and SDK v3 use the same)
    unsigned points;
};
// clang-format off
inline constexpr Kind kKinds[] = {
    // pieces that wait for Link
    {"pot", 1}, {"big_pot", 1}, {"barrel", 1}, {"crate", 1}, {"tree", 1}, {"chest", 1}, {"light", 1}, {"heat_shimmer", 1},
    {"crystal_switch", 1}, {"floor_switch", 1}, {"area_switch", 1}, {"and_switch", 1},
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
    void add(const std::string& actor, unsigned count = 1) { kinds[actor] += count, total += points(actor) * count; }
    bool over() const { return total > kRoomPoints; }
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
        return std::to_string(total) + " points of the " + std::to_string(kRoomPoints) + " a room holds (" + list + ")";
    }
};

}  // namespace room_budget
