// SPDX-License-Identifier: MPL-2.0
// Mod stages: what is in a pot (docs/mod-stages.md, "What pots hold"): the field "drops" of the pots and of the
// decorations that break. Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
//
// The game's breakable things (d_a_tsubo, d_a_stone, d_a_obj_movebox, d_a_obj_hcbh) have an item number in the low six
// bits of their parameter and give it to fopAcM_createItemFromTable (025D8120): below 0x20 that item; 0x20 to 0x3E a row of
// the game's item table (item_table.bin), one of its 16 entries at random; 0x3F nothing. For the rows 0x21 to 0x24 the game
// takes the one for Link's health (above 80 %, 41 to 80, 21 to 40, up to 20), whichever of the four is asked for. What Link
// can't use becomes a green rupee (check_itemno, getItemNoByLife), and Hero Mode's rules are the game's own.
#pragma once
#include <cstdint>
#include <iterator>
#include <string>

namespace mod_stages {

struct Drop {
    const char* name;    // the manifest's "drops"
    uint32_t number;     // the item number in the parameter
    const char* help;
};
inline constexpr Drop kDrops[] = {
    {"none", 0x3F, "Nothing (the default)"},
    {"random", 0x21, "By Link's health: hearts when he is weak, mostly nothing or a green rupee when he isn't"},
    {"supplies", 0x20, "A mix whatever his health: arrows, bombs, magic, a heart, a green rupee, or nothing (half of the time)"},
    {"heart", 0x00, "A heart (a green rupee at full health)"},
    {"rupee", 0x01, "A green rupee"},
    {"magic", 0x09, "A small magic jar (a green rupee without a magic meter)"},
    {"arrows", 0x10, "10 arrows (a green rupee without a bow)"},
    {"bombs", 0x0B, "5 bombs (a green rupee without bombs)"},
};
inline constexpr uint32_t kDropMask = 0x3F;

inline const Drop* drop(const std::string& name) {
    for (const auto& d : kDrops)
        if (name == d.name) return &d;
    return nullptr;
}
inline std::string drop_names() {
    std::string out;
    for (const auto& d : kDrops) out += (out.empty() ? "" : ", ") + std::string(d.name);
    return out;
}
// the things that can hold something: the pots, and the decorations that break with the game's item number
inline constexpr const char* kDropDecorations[] = {"water_jar", "barrel", "stool", "skull", "bucket", "rock", "crate", "pillar"};
inline bool can_hold(const std::string& actor, const std::string& variant) {
    if (actor == "pot" || actor == "big_pot") return true;
    if (actor != "decoration") return false;
    for (const char* d : kDropDecorations)
        if (variant == d) return true;
    return false;
}
// a thing's parameter with what it holds ("": as it is)
inline uint32_t with_drop(uint32_t params, const std::string& name) {
    const Drop* d = name.empty() ? nullptr : drop(name);
    return d ? (params & ~kDropMask) | d->number : params;
}

}  // namespace mod_stages
