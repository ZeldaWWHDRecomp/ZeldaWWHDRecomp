// The ships' way back to the sea (mods/shop_ship.h): the sea room of a position on the 7x7 grid, the stages it
// applies to, and that a valid stored room is kept.
#include "mods/shop_ship.h"
#include <cassert>
#include <cmath>
int main() {
    using namespace shop_ship;
    // room 1 is the north-west corner, rooms count west to east, then north to south, 100000 units each
    assert(sea_room(-350000, -350000) == 1);
    assert(sea_room(-250001, -350000) == 1 && sea_room(-250000, -350000) == 2);
    assert(sea_room(349999, -350000) == 7);
    assert(sea_room(-350000, -250000) == 8);
    assert(sea_room(0, 0) == 25);  // the middle square
    assert(sea_room(349999, 349999) == 49);
    // off the grid: the nearest edge square; no number at all: the middle
    assert(sea_room(-1e7, -1e7) == 1 && sea_room(1e7, 1e7) == 49);
    assert(sea_room(NAN, 0) == 25 && sea_room(INFINITY, -INFINITY) == 25);
    // the ships entered from the sea
    assert(ship_stage("Obshop") && ship_stage("Abship"));
    assert(!ship_stage("sea") && !ship_stage("Obshops") && !ship_stage("") && !ship_stage("obshop"));
    // a stored room 0..63 stays; -1 (0xFF) and other invalid ones come from the position
    uint8_t room = 99;
    assert(!repair(0, 0, 0, room) && room == 99);
    assert(!repair(13, 0, 0, room) && !repair(63, 0, 0, room) && room == 99);
    assert(repair(0xFF, 0, 0, room) && room == 25);
    assert(repair(64, -350000, -350000, room) && room == 1);
    assert(repair(0x80, 349999, 349999, room) && room == 49);
    // the submarines: Abship rooms 0..7 except 3, each in its sea room (its position in that room), ship id 0
    const unsigned kSeaOf[8] = {49, 25, 34, 0, 3, 45, 14, 5};
    for (unsigned r = 0; r < 8; ++r) {
        const Submarine* s = submarine(r);
        if (!kSeaOf[r]) {
            assert(!s);
            continue;
        }
        assert(s && s->sea_room == kSeaOf[r] && s->ship_id == 0);
        assert(sea_room(s->x, s->z) == s->sea_room);
    }
    assert(!submarine(8) && !submarine(63));
    // after a state load in submarine 5 the stored room was 0: set from the table; the right one stays
    const Submarine* sub = nullptr;
    assert(submarine_repair(5, 0, 0, sub) && sub && sub->sea_room == 45);
    assert(submarine_repair(5, 0xFF, 0xFF, sub) && sub->sea_room == 45 && sub->ship_id == 0);
    // the right room with another ship id (the halt after the first fix, which stored id 1) is set too
    assert(submarine_repair(5, 45, 1, sub));
    assert(!submarine_repair(5, 45, 0, sub) && sub);
    assert(!submarine_repair(3, 0, 0, sub) && !sub);
}
