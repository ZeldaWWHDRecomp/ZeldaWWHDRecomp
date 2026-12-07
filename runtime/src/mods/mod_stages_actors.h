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
    // the parameter byte the path's number goes into (-1: the word's low 16 bits, as the lava's; 3: a Wizzrobe's; 2: a
    // Bokoblin's patrol)
    int path_byte = -1;
    bool path_loop = false;  // the path goes round (the room path table's closed flag)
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

// The enemies a stage's room holds (the game's own actors, created from the room's table as the game's rooms create
// theirs). chuchu, bokoblin, keese and darknut take SDK v3's audited variants (story_enemy_variants.h); armos, peahat
// and wizzrobe are decoded here from the decomp (wwhd_src d/actor); and three variants are the mod stages' own, for a
// guest mod that changes the enemy (docs/mod-stages.md "Enemy variants for guest mods"): the game sees the base
// variant's actor and word, and the port tells the guest mod which variant a placed actor is (actor_tag).
inline bool stage_enemy(const std::string& a) {
    return a == "chuchu" || a == "bokoblin" || a == "keese" || a == "darknut" || a == "armos" || a == "peahat" || a == "wizzrobe";
}
struct StageVariant {
    const char* kind;
    const char* name;
    const char* base;  // the game variant it is placed as ("" the kind has no variants of its own here)
    const char* label;
    const char* help;
};
inline constexpr StageVariant kStageVariants[] = {
    {"armos", "armos", "", "Armos", "The stone Armos: it wakes when Link comes near (and in its line of sight), hops after him and is beaten from behind."},
    {"peahat", "peahat", "", "Peahat", "The flying Peahat: it hovers where it is placed and dives at Link when he comes near."},
    {"peahat", "star_gyre", "peahat",
     "Star Gyre (guest mod)", "A Peahat marked for the guest mod that makes it a Star Gyre (its word's byte 3 is 0x47, which the game never reads). Without that mod it is an ordinary Peahat."},
    {"wizzrobe", "red", "", "Wizzrobe", "The red Wizzrobe: it appears and vanishes around where it was placed (or at the points of its path) and casts fire at Link."},
    {"wizzrobe", "astromancer", "red", "Astromancer (guest mod)", "A red Wizzrobe the guest mod that makes the Astromancer finds by its tag. Without that mod it is an ordinary red Wizzrobe."},
    {"chuchu", "rime", "green", "Rime ChuChu (guest mod)", "A green ChuChu the guest mod that makes the Rime ChuChu finds by its tag. Without that mod it is an ordinary green ChuChu."},
};
// the variant of a kind of this table ("" the kind's first), or nullptr
inline const StageVariant* stage_variant(const std::string& kind, const std::string& name) {
    for (const auto& v : kStageVariants)
        if (kind == v.kind && (name.empty() || name == v.name)) return &v;
    return nullptr;
}
// The marker a Star Gyre's Peahat carries in its word's byte 3 (d_a_ph reads bytes 0..2 only; checked in daPH_Create
// and everywhere else the file reads its parameters).
inline constexpr uint32_t kStarGyreMarker = 0x47;
// a variant's name as the guest mods' tag gives it: the manifest's, or the kind's default ("green" for a chuchu)
inline std::string variant_tag(const std::string& actor, const std::string& variant) {
    if (!variant.empty()) return variant;
    if (const story_enemy_variants::Variant* v = story_enemy_variants::find(actor, "")) return v->name;
    if (const StageVariant* v = stage_variant(actor, "")) return v->name;
    return {};
}
// a metre range of an enemy's field as its parameter byte (100 units a step; 0xFF: the game's default)
inline uint32_t metres_byte(double m) { return m > 0 ? uint32_t(std::clamp(std::lround(m), 1L, 25L)) : 0xFFu; }

// The fortress's catch events a searchlight orders by name (d_a_obj_search modeFind), and their shape in the builder
// (stage_events.search_event: find, with Link in a barrel, with his back to a wall).
inline constexpr std::pair<const char*, const char*> kSearchCatchEvents[] = {
    {"find", "Search_Light_Find"}, {"barrel", "Search_Light_Find_With_Barrel"}, {"wall", "Search_Light_Find_Wall"}};

// the kinds, for messages
inline constexpr const char* kKinds =
    "chuchu, bokoblin, keese, darknut, armos, peahat, wizzrobe, searchlight, pot, big_pot, tree, chest, lava, heat_shimmer, crystal_switch, floor_switch, torch, light, "
    "and_switch, area_switch, fire, lava_flame, decoration or ambient";

// `actor`/`variant` -> the native entry; a chest's `flag` is its chest bit (0..31); `fields` an enemy's own fields
// (wake radius, notice ranges, switches with their numbers given). False with a reason.
inline bool native_actor(const std::string& actor, const std::string& variant, const std::string& item, unsigned flag, NativeActor& out,
                         std::string& why, double size_x = 0, double size_z = 0, const PuzzleFields* fields = nullptr) {
    out = NativeActor{};
    out.tag = "ACTR";
    static const PuzzleFields none;
    const PuzzleFields& f = fields ? *fields : none;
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
    if (!stage_enemy(actor) && actor != "searchlight") return why = "\"" + actor + "\" is not an actor a stage's room can hold (" + kKinds + "; the gates: shutter, big_gate, drop_ladder, rising_stairs or light_bridge)", false;
    auto variants_of = [&](const std::string& kind) {
        std::string list;
        for (const auto& v : kStageVariants)
            if (kind == v.kind) list += (list.empty() ? "" : ", ") + std::string(v.name);
        return list;
    };
    if (actor == "armos") {
        // amos2 (daAM2_Create): type p & 0xFF (0xFF -> 0), the radius it wakes in (p >> 8) & 0xFF in 100 units (0xFF or 0:
        // 600), starts inactive (p >> 16) & 0xFF, its switch (p >> 24) & 0xFF: inactive (1) it sleeps until the switch is
        // on; active (0) with the switch on it isn't created. SDK v3's adapter row Armos proves the word 0xFF00FF00.
        if (!variant.empty() && variant != "armos") return why = "armos has no variants", false;
        const uint32_t radius = metres_byte(f.wake_radius);
        const bool sleeps = f.wakes_on.given();
        out.name = "amos2";
        out.params = (sleeps ? f.wakes_on.value & 0xFFu : 0xFFu) << 24 | (sleeps ? 1u : 0u) << 16 | radius << 8 | 0x00u;
        return true;
    }
    if (actor == "peahat") {
        // p_hat (daPH_Create): type p & 0xFF (0 the Peahat; 1 the Seahat, which attacks only while Link sails: not offered),
        // its notice ranges (p >> 8) & 0xFF across and (p >> 16) & 0xFF up or down, in 100 units (0xFF: 10 m and 5 m); it
        // flies back home once Link is the first range + 8 m from it. Byte 3 is never read: a Star Gyre's marker.
        const StageVariant* v = stage_variant(actor, variant);
        if (!v) return why = "peahat: unknown variant \"" + variant + "\" (" + variants_of(actor) + ")", false;
        const uint32_t marker = std::string(v->name) == "star_gyre" ? kStarGyreMarker : 0xFFu;
        out.name = "p_hat";
        out.params = marker << 24 | metres_byte(f.notice_height) << 16 | metres_byte(f.notice) << 8 | 0x00u;
        return true;
    }
    if (actor == "searchlight") {
        // The Forsaken Fortress's searchlight (Search, d_a_obj_search; its archive is the game's own, loaded on any stage):
        // the lamp with its housing, the beam and the lit spot. Parameter word: kind (p >> 24): the spot's width, and a
        // switch that stops it when the room is entered (stops_on; otherwise one never set, which also gives the
        // fortress's narrow spot); its room path (p >> 16) & 0xFF, swept from point to point; control (p >> 8) and type
        // p & 0xFF the fortress's own (0xFF: scale 1). The switch it turns on when it finds Link is angle x's high byte:
        // with one it never orders the fortress's events (its light-up, the catch and the jail), it sets the switch.
        // Link is found after 15 steps in the beam, not within 20 m of the lamp, and not while he stands still in a barrel.
        // With "caught" instead of a switch (angle x 0xFFFF) it catches Link as in the fortress: it plays the fortress's catch
        // event (kSearchCatchEvents, written into the stage's event list) and, when that ends, its stage change; the port
        // sends him to the "caught" place instead of the fortress's jail (mod_stages::SearchCatch).
        if (!variant.empty()) return why = "searchlight: no variants", false;
        if (f.sets.given() == f.caught)
            return why = "a searchlight needs one of \"sets\" (the switch it turns on when it finds Link) or \"caught\" (the place its catch sends him)", false;
        const uint32_t kind = f.stops_on.given() ? f.stops_on.value & 0xFFu : kNeverSwitch;
        out.name = "Search";
        out.params = kind << 24 | 0xFFu << 16 | 0xFFFFu;
        out.angle_x = f.caught ? uint16_t(0xFFFF) : uint16_t((f.sets.value & 0xFFu) << 8 | 0xFFu);
        if (!f.path.empty()) {
            for (const auto& q : f.path) out.path.push_back({q[0], q[1], q[2], 0});
            out.path_byte = 2;
            out.path_loop = f.path_closed;
        }
        return true;
    }
    if (actor == "wizzrobe") {
        // wiz_r (d_a_wz create): type p & 0xFF (0 the red one; the summoners need the port's summon pools: not in mod
        // stages), the switch its defeat sets (p >> 8) & 0xFF (none), the switch it appears on (p >> 16) & 0xFF (0xFF at
        // once), its room path (p >> 24) & 0xFF (0xFF none): it blinks to the path's points at random
        const StageVariant* v = stage_variant(actor, variant);
        if (!v) return why = "wizzrobe: unknown variant \"" + variant + "\" (" + variants_of(actor) + ")", false;
        const uint32_t appears = f.appears_on.given() ? f.appears_on.value & 0xFFu : 0xFFu;
        out.name = "wiz_r";
        const uint32_t dead = f.sets.given() ? f.sets.value & 0xFFu : 0xFFu;  // its death switch (d_a_wz mDisableSpawnOnDeathSwitch)
        out.params = 0xFFu << 24 | appears << 16 | dead << 8 | 0x00u;
        if (!f.path.empty()) {
            for (const auto& q : f.path) out.path.push_back({q[0], q[1], q[2], 0});
            out.path_byte = 3;
        }
        return true;
    }
    // chuchu, bokoblin, keese and darknut: SDK v3's variants, and the rime chuchu (placed as the green one)
    const StageVariant* own = stage_variant(actor, variant);
    const std::string game_variant = own && !variant.empty() ? own->base : variant;
    const story_enemy_variants::Variant* v = story_enemy_variants::find(actor, game_variant);
    if (!v) {
        std::string list = story_enemy_variants::names(actor);
        if (!variants_of(actor).empty()) list += " or " + variants_of(actor);
        return why = actor + ": unknown variant \"" + variant + "\" (" + list + ")", false;
    }
    out.params = v->params;
    out.angle_x = v->angle_x;
    const std::string name = v->name;
    if (actor == "chuchu")
        out.name = name == "red" ? "c_red" : name == "blue" ? "c_blue" : name == "yellow" ? "c_kiiro" : name == "black" ? "c_black" : "c_green";
    else if (actor == "bokoblin") {
        out.name = "Bk";
        // d_a_bk create: type p & 0xF, the distance it sees Link at (p >> 8) & 0xFF (tens of units, 0xFF: its own), its room
        // path (p >> 16) & 0xFF (0xFF: none). With a path it is a patrol, type 0: it walks the path (d_a_bk jyunkai), turns
        // round at the ends or goes round a closed path, fights Link when it sees him and goes back to its path, as the
        // Forsaken Fortress's guards (their type 6 is the lookout that stands at the path's points).
        if (f.sight > 0) out.params = (out.params & ~0xFF00u) | (uint32_t(std::lround(f.sight * 10)) & 0xFFu) << 8;
        if (!f.path.empty()) {
            out.params = (out.params & ~0x000Fu) | 0x00FF0000u;
            for (const auto& q : f.path) out.path.push_back({q[0], q[1], q[2], 0});
            out.path_byte = 2;
            out.path_loop = f.path_closed;
        }
    }
    else if (actor == "keese")
        out.name = name == "fire" ? "Fkeeth" : "keeth";
    else
        out.name = "Tn";
    return true;
}

}  // namespace mod_stages
