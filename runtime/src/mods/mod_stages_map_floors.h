// SPDX-License-Identifier: MPL-2.0
// Mod stages: the dungeon map's floors (mod_stages.cpp draws the map, mod_stages_map.cpp sets the game's page to
// them). Which floors get a button, where the game's buttons are, the game's floor numbers and the buttons' labels.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "mod_stages_manifest.h"
namespace mod_stages {

// The floors on the map's buttons, lowest first: the floors of the rooms the map shows (every room with the
// dungeon map; else the rooms Link has been in and the room he is in). At most five, the game's buttons: the
// highest five.
template <class Rooms>
std::vector<int> map_floors(const Rooms& rooms, bool have_map, const std::function<bool(unsigned)>& visited, int link_room) {
    std::vector<int> floors;
    for (const auto& r : rooms)
        if ((have_map || visited(r.room) || int(r.room) == link_room) && std::find(floors.begin(), floors.end(), r.floor) == floors.end())
            floors.push_back(r.floor);
    std::sort(floors.begin(), floors.end());
    if (floors.size() > 5) floors.erase(floors.begin(), floors.end() - 5);
    return floors;
}

// The game's floor buttons on its dungeon map page (layout DungeonMap_00, parts L_BtnFloor_00..04): stacked from
// the bottom, the lowest floor's at the bottom, whatever their count. Places in the GamePad's 854 x 480 units.
struct FloorButton { float x, y, w, h; };
constexpr float kFloorButtonX = 155, kFloorButtonW = 96, kFloorButtonH = 34, kFloorButtonGap = 46, kFloorButtonBottom = 345;
inline FloorButton floor_button(size_t i) { return {kFloorButtonX, kFloorButtonBottom - float(i) * kFloorButtonGap - kFloorButtonH / 2, kFloorButtonW, kFloorButtonH}; }
// the button at (x, y) (GamePad units) of `count`, -1 none
inline int floor_button_at(size_t count, float x, float y) {
    for (size_t i = 0; i < count && i < 5; ++i) {
        const FloorButton b = floor_button(i);
        if (x >= b.x && x < b.x + b.w && y >= b.y - 4 && y < b.y + b.h + 4) return int(i);
    }
    return -1;
}

// The game's floor numbers (dMap_GetFloorNo, hdDungeonMap_c): 0x80 is 1F, 0x81 2F, 0x7F B1, 0x7E B2. 10 is none
// and 0x85 the outdoor floor; floor_of_code gives 0 for those.
inline uint8_t floor_code(int floor) { return uint8_t(floor > 0 ? 0x7F + floor : 0x80 + floor); }
inline int floor_of_code(uint8_t code) {
    if (code >= 0x80 && code <= 0x84) return code - 0x7F;
    if (code >= 0x7B && code <= 0x7F) return int(code) - 0x80;
    return 0;
}
inline std::string floor_name(int f) { return f > 0 ? std::to_string(f) + "F" : "B" + std::to_string(-f); }

// A floor button's label as the game words it: the game's own text of the floor (its message labels name B2..4F,
// `game_text` gives the text of a name such as "B2", "" if none), else the game's text of a floor on the same side
// (B2 below ground, 1F above) with its number replaced (B3, 5F), else the English name.
inline std::string floor_label(int f, const std::function<std::string(const std::string&)>& game_text) {
    const std::string own = floor_name(f);
    if (f >= -2 && f <= 4 && f != 0) {
        std::string t = game_text(own);
        if (!t.empty()) return t;
    }
    const std::string model_name = f < 0 ? "B2" : "1F", model = game_text(model_name);
    const char digit = f < 0 ? '2' : '1';
    size_t at = std::string::npos, digits = 0;
    for (size_t i = 0; i < model.size(); ++i)
        if (std::isdigit((unsigned char)model[i])) {
            if (at == std::string::npos) at = i;
            ++digits;
        }
    if (model.empty() || digits != 1 || model[at] != digit) return own;
    std::string out = model;
    out[at] = char('0' + (f < 0 ? -f : f));
    return out;
}

// Whether a stage door's mark belongs on a floor: a door between two rooms is on both rooms' floors.
template <class Rooms>
bool door_on_floor(const Rooms& rooms, const Door& d, int floor) {
    for (const auto& r : rooms)
        if ((r.room == d.a || r.room == d.b) && r.floor == floor) return true;
    return false;
}

}  // namespace mod_stages
