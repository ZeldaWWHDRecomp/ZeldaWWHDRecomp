// SPDX-License-Identifier: MPL-2.0
// randomizer_settings.h: the six pages' table, the two list pages (starting gear, excluded locations) and the summary of a seed's settings the game's Settings > Randomizer
// shows under its permalink (from setup's describe_settings in seeds.json).
#include "randomizer_settings.h"
#include <cassert>
#include <set>
#include <string>
#include <vector>

using namespace rando_settings;

int main() {
    // every setting once, on six pages
    std::set<std::string> names;
    size_t rows = 0;
    for (const Page& p : kPages)
        for (size_t i = 0; i < p.count; i++, rows++) names.insert(p.rows[i].name);
    assert(std::size(kPages) == 6 && names.size() == rows);
    assert(label("Dungeon Small Keys") == "Small keys" && label("Unknown Thing") == "Unknown Thing");

    // then the two list pages: starting gear, excluded locations
    assert(kPageCount == 8 && std::string(page_title(0)) == "Where items can be" &&
           std::string(page_title(4)) == "Hearts and spoils" && std::string(page_title(6)) == "Starting gear" &&
           std::string(page_title(7)) == "Excluded locations");
    assert(is_gear_page(6) && !is_gear_page(5) && is_excluded_page(7) && !is_excluded_page(6));
    assert(label("Starting Gear") == "Starting gear" && label("Excluded Locations") == "Excluded locations");
    std::vector<GearItem> gear = {{"Progressive Sword", "Equipment", 0, 4}, {"Progressive Shield", "Equipment", 1, 2},
                                  {"Progressive Bow", "Items", 2, 3}, {"Ballad of Gales", "Songs", 1, 1}};
    assert(gear_text(gear) == "Progressive Shield, Progressive Bow x2, Ballad of Gales");
    assert(gear_text({}) == "nothing" && gear_text({{"Telescope", "Items", 0, 1}}) == "nothing");
    assert((groups(gear) == std::vector<std::string>{"Equipment", "Items", "Songs"}));
    std::vector<Location> locs = {{"Dragon Roost Cavern - First Room Chest", "Dragon Roost Cavern", false},
                                  {"Windfall Island - Jail - Tingle", "Windfall Island", true},
                                  {"Dragon Roost Cavern - Boarded Up Chest", "Dragon Roost Cavern", false}};
    assert((groups(locs) == std::vector<std::string>{"Dragon Roost Cavern", "Windfall Island"}));
    assert(matches("Windfall Island - Jail - Tingle", "tINGLE") && matches("x", "") && !matches("Windfall", "roost"));

    // entrances in a few words
    assert(entrances({}) == "not randomized");
    assert(entrances({{"Randomize Dungeon Entrances", 1}}) == "dungeons");
    assert(entrances({{"Randomize Dungeon Entrances", 1}, {"Randomize Cave Entrances", 1}, {"Mix Dungeons", 1}}) ==
           "dungeons, caves; mixed");
    std::map<std::string, int> full = {{"Randomize Dungeon Entrances", 1}, {"Randomize Boss Entrances", 1},
                                       {"Randomize Miniboss Entrances", 1}, {"Randomize Cave Entrances", 2},
                                       {"Randomize Door Entrances", 1},     {"Randomize Misc Entrances", 1},
                                       {"Mix Caves", 1},                    {"Decouple Entrances", 1},
                                       {"Random Start Island", 1}};
    assert(entrances(full) == "full (every kind); mixed, decoupled; random starting island");
    assert(entrances({{"Mix Dungeons", 1}, {"Decouple Entrances", 1}}) == "not randomized");  // (nothing to mix)

    // a seed setup has not described yet
    auto lines = summary(Description{});
    assert(lines.size() == 1 && lines[0].find("permalink") != std::string::npos);

    // a preset
    Description d;
    d.known = true, d.preset = d.closest = "standard";
    lines = summary(d);
    assert(lines.size() == 2 && lines[0] == "Settings: Standard (the preset)." && lines[1] == "Entrances: not randomized.");

    // a permalink with the entrance randomizer and keysanity
    d.preset.clear();
    d.values = full;
    d.changed = {{"Dungeon Small Keys", "Keysanity"}, {"Randomize Dungeon Entrances", "on"}, {"Decouple Entrances", "on"}};
    lines = summary(d);
    assert(lines.size() == 3);
    assert(lines[0].rfind("Settings: custom", 0) == 0 && lines[0].find("closest to Standard") != std::string::npos);
    assert(lines[1] == "Entrances: full (every kind); mixed, decoupled; random starting island.");
    assert(lines[2] == "Changed from Standard: Small keys: Keysanity.");

    // many differences: the first few
    d.changed.clear();
    for (const char* n : {"Progress Mail", "Progress Minigames", "Progress Free Gifts", "Progress Misc", "Progress Obscure"})
        d.changed.emplace_back(n, "on");
    lines = summary(d, 3);
    assert(lines[2] == "Changed from Standard: Mail: on, Minigames: on, Free gifts: on and 2 more (the spoiler log lists them all).");
    return 0;
}
