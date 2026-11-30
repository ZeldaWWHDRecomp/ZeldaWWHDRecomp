// SPDX-License-Identifier: MPL-2.0
// Mod stages: the dungeon map's floors (mod_stages.cpp draws the map). Which floors get a button, where the
// buttons are, and which floor the map shows, as on the game's own dungeon map page (hdDungeonMap_c): the map
// opens on Link's floor, follows him when he changes floor or room (its updateDisplayedFloor), and a floor
// button shows that floor until then.
#pragma once
#include <algorithm>
#include <functional>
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

// The floor buttons, drawn by the port (the game's own buttons are its template dungeon's floors): `count`
// buttons stacked in the left column, the lowest at the bottom, centred on the game's button column. Places in
// the GamePad's 854 x 480 units.
struct FloorButton { float x, y, w, h; };
constexpr float kFloorButtonX = 157, kFloorButtonW = 96, kFloorButtonH = 34, kFloorButtonGap = 46, kFloorButtonsMid = 265;
inline FloorButton floor_button(size_t count, size_t i) {
    const float top = kFloorButtonsMid + (float(count) - 1) / 2 * kFloorButtonGap - float(i) * kFloorButtonGap - kFloorButtonH / 2;
    return {kFloorButtonX, top, kFloorButtonW, kFloorButtonH};
}
// the button at (x, y) (GamePad units), -1 none
inline int floor_button_at(size_t count, float x, float y) {
    for (size_t i = 0; i < count && i < 5; ++i) {
        const FloorButton b = floor_button(count, i);
        if (x >= b.x && x < b.x + b.w && y >= b.y - 4 && y < b.y + b.h + 4) return int(i);
    }
    return -1;
}

// The floor the map shows. update() each frame the map page is drawn (closed: shown false); press() for a floor
// button. Floor 0 is none (there is no floor 0: 1F and up, B1 and down).
struct MapFloorView {
    bool open = false;
    int link_floor = 0, link_room = -1;
    int shown = 0;
    int pending_button = -1;  // a press since the last update
    int pending_step = 0;     // the D-pad since the last update: +1 a floor up, -1 down

    // the floor to draw: Link's when the page opens and whenever he changes floor or room (the game's
    // updateDisplayedFloor), else the floor last chosen with a button. A floor without a button now (its
    // rooms not shown) falls back to Link's.
    int update(bool page_shown, int floor_of_link, int room_of_link, const std::vector<int>& floors) {
        if (!page_shown) {
            open = false, pending_button = -1, pending_step = 0, shown = 0;
            return 0;
        }
        if (!open || floor_of_link != link_floor || room_of_link != link_room) shown = floor_of_link;
        open = true, link_floor = floor_of_link, link_room = room_of_link;
        if (pending_button >= 0 && pending_button < int(floors.size())) shown = floors[size_t(pending_button)];
        if (std::find(floors.begin(), floors.end(), shown) == floors.end()) shown = floor_of_link;
        if (pending_step) {
            const auto at = std::find(floors.begin(), floors.end(), shown);
            if (at != floors.end()) {
                const int i = std::clamp(int(at - floors.begin()) + pending_step, 0, int(floors.size()) - 1);
                shown = floors[size_t(i)];
            }
        }
        pending_button = -1, pending_step = 0;
        return shown;
    }
    // a floor button (0 the lowest): taken at the next update (an unused button does nothing)
    void press(int button) {
        if (open && button >= 0) pending_button = button;
    }
    // the floor above (+1) or below (-1) the one shown, at the next update (none past the top or bottom)
    void step(int dir) {
        if (open) pending_step = dir > 0 ? 1 : dir < 0 ? -1 : 0;
    }
};

// Whether a stage door's mark belongs on a floor: a door between two rooms is on both rooms' floors.
template <class Rooms>
bool door_on_floor(const Rooms& rooms, const Door& d, int floor) {
    for (const auto& r : rooms)
        if ((r.room == d.a || r.room == d.b) && r.floor == floor) return true;
    return false;
}

}  // namespace mod_stages
