// SPDX-License-Identifier: MPL-2.0
// Mod stages: the game's actors a stage's rooms may hold (docs/mod-stages.md, "Actors"). They are written into
// the room's own data (room.dzr), so the game creates them as it creates its own: no story system and no
// package dependency. A manifest names a kind and a variant, as SDK v3 actors do (the enemies' variants are
// story_enemy_variants.h's); the stage actor name and parameter word the game reads are the port's.
// Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "mod_stages_puzzle.h"
#include "story_enemy_variants.h"

namespace mod_stages {

// one entry of a room's actor tables: ACTR (actors) or TRES (chests); the three rotation words as the table
// stores them (x, y, z; y is the heading, the builder writes it from the actor's angle)
struct NativeActor {
    std::string tag, name;
    uint32_t params = 0;
    uint16_t angle_x = 0, angle_z = 0x00FF;
    bool scalable = false;  // the game's scaled-actor table (SCOB) can hold it with a size: the large tree
    // a scaled entry (SCOB, 0x24 bytes): its three scale bytes (tenths)
    bool scaled = false;
    uint8_t scale[3] = {10, 10, 10};
    // a room path the actor reads (the builder writes it into the room's path table and gives the actor its number in
    // the parameter word's low 16 bits): points x, y, z and their fourth argument byte
    std::vector<std::array<double, 4>> path;
};

// The game's trees: the variants of the stage actor "tree" (their models, collision, sway and cutting are the
// game's own). "small" and its groups are the islands' small trees, "bushy" a round bushy one, "large" the big
// leafy tree (it can be scaled 0.5 to 1.5), "palm" the palm tree.
struct TreeKind {
    const char* variant;
    const char* name;
    uint32_t params;
    bool scalable;
};
inline constexpr TreeKind kTrees[] = {
    {"small", "swood", 0x00000010u, false},    // one small tree
    {"small_3", "swood", 0x00000013u, false},  // a group of three
    {"small_5", "swood", 0x00000017u, false},  // a group of five
    {"bushy", "woodb", 0x00000000u, false},
    {"large", "lwood", 0xFFFFFFFFu, true},
    {"palm", "Oyashi", 0xFFFFFFFFu, false},
};
inline constexpr double kTreeScaleMin = 0.5, kTreeScaleMax = 1.5;

// The game's lava and its heat. "lava" is the game's magma floor (the actor the game's lava rooms place, "magma": its
// moving dark crust drawn at the actor's height over an area of its scale, as in Dragon Roost Cavern, the lava caves
// and Fire Mountain). Its bright yellow glow is the floor's "balls": glowing domes that rise and sink through the
// crust (d_magma.cpp dMagma_ballPath_c), placed at random around the points of a room path whose number is the
// actor's parameter word (path point argument 3: how far round each point, in 100 units; the first point's, times 4,
// is the number of domes per point). Without a path (the word 0xFFFFFF00: path -256, 256 domes, which the game's
// byte count makes none) there is no glow; the port writes a path over the floor's area (lava_path). The floor is half
// 50 units per scale step wide on each axis, always along the x and z axes (the game ignores its angle): a `size`
// (game units, x and z) takes size / 100 steps. "heat_shimmer" is Dragon Roost's heat haze ("YkgrON", on, no path).
inline constexpr uint32_t kLavaParams = 0x00000000u, kHeatShimmerParams = 0x0010FF00u;
inline constexpr double kLavaStep = 100;  // game units of a lava floor's width per scale step
inline uint8_t lava_scale(double size) {
    const double steps = size / kLavaStep;
    return uint8_t(steps < 1 ? 1 : steps > 255 ? 255 : int(steps + 0.5));
}
// The glow's path over a lava floor of `size` (x, z) at `x, y, z`: points on a grid, about one glowing dome per 300 x
// 300 units (4 per point, 4 to 240 in all), each scattered round its point over its grid cell. The last point is a
// copy of the first: the game never picks a path's last point.
inline constexpr double kLavaDomeArea = 300.0 * 300.0;
inline std::vector<std::array<double, 4>> lava_path(double x, double y, double z, double size_x, double size_z) {
    const double area = size_x * size_z;
    const int domes = int(std::clamp(area / kLavaDomeArea, 4.0, 236.0));
    const int points = std::max(1, (domes + 3) / 4);
    // a grid of about `points` cells with the floor's aspect ratio
    int nx = std::max(1, int(std::lround(std::sqrt(points * size_x / size_z)))), nz = std::max(1, (points + nx - 1) / nx);
    while (nx * nz > 59) nz > 1 ? --nz : --nx;
    const double cx = size_x / nx, cz = size_z / nz;
    const double spread = std::clamp(std::round(std::max(cx, cz) / 200.0), 1.0, 25.0);
    std::vector<std::array<double, 4>> out;
    for (int i = 0; i < nx; ++i)
        for (int k = 0; k < nz; ++k)
            out.push_back({x - size_x / 2 + cx * (i + 0.5), y, z - size_z / 2 + cz * (k + 0.5), spread});
    out[0][3] = 1;  // the number of domes per point (1 * 4)
    out.push_back(out[0]);
    return out;
}

// The chest items: the game's item number and the chest it comes in (the game's small chest for a small key,
// the larger one for the map and compass, the big one for the boss key).
struct ChestItem {
    const char* item;
    uint8_t number;
    const char* chest;
    uint8_t shape;
};
inline constexpr ChestItem kChestItems[] = {
    {"small_key", 0x15, "takara2", 0},
    {"map", 0x4C, "takara", 1},
    {"compass", 0x4D, "takara", 1},
    {"boss_key", 0x4E, "takara4", 3},
    {"heart_container", 0x08, "takara4", 3},  // raises Link's hearts for good, in the player's own save
};
inline const ChestItem* chest_item(const std::string& item) {
    for (const auto& c : kChestItems)
        if (item == c.item) return &c;
    // the other game items (mod_stages_puzzle.h kGameItems), in the chest of their kind
    static const char* const kChestBy[4] = {"takara2", "takara", "takara3", "takara4"};
    static thread_local ChestItem other;
    if (const GameItem* g = game_item(item)) return other = {g->item, g->number, kChestBy[g->shape], g->shape}, &other;
    return nullptr;
}

// the kinds, for messages
inline constexpr const char* kKinds =
    "chuchu, bokoblin, keese, darknut, pot, big_pot, tree, chest, lava, heat_shimmer, crystal_switch, floor_switch, torch, light, and_switch, "
    "area_switch, fire or lava_flame";

// `actor`/`variant` -> the native entry; a chest's `flag` is its chest bit (0..31). False with a reason.
inline bool native_actor(const std::string& actor, const std::string& variant, const std::string& item, unsigned flag, NativeActor& out,
                         std::string& why, double size_x = 0, double size_z = 0) {
    out = NativeActor{};
    out.tag = "ACTR";
    if (actor == "lava" || actor == "heat_shimmer") {
        if (!variant.empty()) return why = actor + " has no variants", false;
        if (actor == "heat_shimmer") return out.name = "YkgrON", out.params = kHeatShimmerParams, true;
        if (!(size_x > 0) || !(size_z > 0)) return why = "lava needs its size (x and z, game units)", false;
        out.tag = "SCOB", out.name = "magma", out.params = kLavaParams, out.scaled = true;
        out.scale[0] = lava_scale(size_x), out.scale[1] = 10, out.scale[2] = lava_scale(size_z);
        out.angle_z = 0;
        // the glow's path (the actor's position is added by the caller: here round the origin)
        out.path = lava_path(0, 0, 0, out.scale[0] * kLavaStep, out.scale[2] * kLavaStep);
        return true;
    }
    if (actor == "chest") {
        const ChestItem* c = chest_item(item);
        if (!c) return why = "a chest holds small_key, map, compass, boss_key, heart_container or one of the game's items: " + game_item_names(), false;
        if (flag > 31) return why = "a stage has at most 32 chests", false;
        out.tag = "TRES";
        out.name = c->chest;
        out.params = 0xFF000000u | uint32_t(c->shape) << 20 | uint32_t(flag) << 7;  // no switch, the chest's flag
        out.angle_z = uint16_t(c->number << 8 | 0xFF);                                // the item, no opening switch
        return true;
    }
    if (actor == "tree") {
        const std::string v = variant.empty() ? "small" : variant;
        for (const auto& t : kTrees)
            if (v == t.variant) return out.name = t.name, out.params = t.params, out.scalable = t.scalable, true;
        return why = "tree: unknown variant \"" + variant + "\" (small, small_3, small_5, bushy, large, palm)", false;
    }
    if (!variant.empty() && (actor == "pot" || actor == "big_pot")) return why = actor + " has no variants", false;
    if (actor == "pot") return out.name = "kotubo", out.params = 0x707FFF3Fu, true;
    if (actor == "big_pot") return out.name = "ootubo1", out.params = 0x717FFF3Fu, true;
    if (actor != "chuchu" && actor != "bokoblin" && actor != "keese" && actor != "darknut")
        return why = "\"" + actor + "\" is not an actor a stage's room can hold (" + kKinds + ")", false;
    const story_enemy_variants::Variant* v = story_enemy_variants::find(actor, variant);
    if (!v) return why = actor + ": unknown variant \"" + variant + "\" (" + story_enemy_variants::names(actor) + ")", false;
    out.params = v->params;
    out.angle_x = v->angle_x;
    const std::string name = v->name;
    if (actor == "chuchu")
        out.name = name == "red" ? "c_red" : name == "blue" ? "c_blue" : name == "yellow" ? "c_kiiro" : name == "black" ? "c_black" : "c_green";
    else if (actor == "bokoblin")
        out.name = "Bk";
    else if (actor == "keese")
        out.name = name == "fire" ? "Fkeeth" : "keeth";
    else
        out.name = "Tn";
    return true;
}

}  // namespace mod_stages
