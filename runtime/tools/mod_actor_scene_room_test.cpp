// SPDX-License-Identifier: MPL-2.0
#include <cassert>
#include <cstdio>

#include "mods/mod_actor_scene_room.h"

int main() {
    using namespace mod_actor_scene_room;
    Rooms r;
    int room = -1;
    // never moved (a stage actor, or its room wasn't there): nothing to do
    assert(r.release(0x153, [](int) { return true; }, room) == Back::None && room == -1);
    // leased in room 14: back to room 14 while it is there
    r.moved(0x153, 14);
    assert(r.holds(0x153) && r.release(0x153, [](int n) { return n == 14; }, room) == Back::Room && room == 14 && !r.holds(0x153));
    // room 14 unloaded under the scene (the roc demo's sea room): deleted at the end, story_actors makes it again
    r.moved(0x154, 14);
    assert(r.release(0x154, [](int) { return false; }, room) == Back::Delete && room == 14 && r.size() == 0);
    // a state load forgets them
    r.moved(0x155, 3);
    r.clear();
    assert(!r.holds(0x155));
    std::puts("mod_actor_scene_room tests passed");
    return 0;
}
