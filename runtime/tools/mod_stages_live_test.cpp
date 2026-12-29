// SPDX-License-Identifier: MPL-2.0
// Live rooms (mod_stages_live.h): the floor under Link in a rebuilt room, the plan for him, and a swap's steps.
#include <cassert>
#include <cstdio>

#include "mods/mod_stages_live.h"

using namespace mod_stages::live;

namespace {
// a square floor of two triangles at height y, from (x0, z0) to (x1, z1); `flip` winds them the other way
std::vector<Triangle> square(float x0, float z0, float x1, float z1, float y, bool flip = false) {
    Triangle a{Vec{x0, y, z0}, Vec{x1, y, z0}, Vec{x1, y, z1}}, b{Vec{x0, y, z0}, Vec{x1, y, z1}, Vec{x0, y, z1}};
    if (flip) std::swap(a[1], a[2]), std::swap(b[1], b[2]);
    return {a, b};
}

void test_floor_under() {
    float h = 0;
    auto floor = square(-1000, -1000, 1000, 1000, 1200);
    assert(floor_under(floor, 0, 1200, 0, kResnapUp, kResnapDown, h) && h == 1200);
    assert(floor_under(floor, 999, 1100, -999, kResnapUp, kResnapDown, h) && h == 1200);  // 1 m higher: set up onto it
    assert(!floor_under(floor, 0, 800, 0, kResnapUp, kResnapDown, h));                     // 4 m above his feet: too far
    assert(!floor_under(floor, 0, 1800, 0, kResnapUp, kResnapDown, h));                    // 6 m below: no floor near
    assert(!floor_under(floor, 1500, 1200, 0, kResnapUp, kResnapDown, h));                 // beside it
    auto flipped = square(-1000, -1000, 1000, 1000, 1200, true);
    assert(floor_under(flipped, 0, 1200, 0, kResnapUp, kResnapDown, h) && h == 1200);  // wound the other way round
    // two floors: the highest within reach (a bridge 2 m over the ground: he stood on the bridge)
    auto both = square(-1000, -1000, 1000, 1000, 1200);
    for (const auto& t : square(-200, -200, 200, 200, 1400)) both.push_back(t);
    assert(floor_under(both, 0, 1400, 0, kResnapUp, kResnapDown, h) && h == 1400);
    assert(floor_under(both, 500, 1400, 0, kResnapUp, kResnapDown, h) && h == 1200);
    // a wall is no floor
    std::vector<Triangle> wall{Triangle{Vec{0, 0, 0}, Vec{0, 2000, 0}, Vec{0, 0, 100}}};
    assert(!floor_under(wall, 0, 1000, 50, kResnapUp, kResnapDown, h));
    // a slope of 30 degrees is one, of 70 isn't
    std::vector<Triangle> slope{Triangle{Vec{-100, 0, -100}, Vec{100, 115.5f, -100}, Vec{100, 115.5f, 100}}};
    assert(floor_under(slope, 0, 100, 0, kResnapUp, kResnapDown, h) && h > 50 && h < 65);
    std::vector<Triangle> steep{Triangle{Vec{-100, 0, -100}, Vec{100, 550, -100}, Vec{100, 550, 100}}};
    assert(!floor_under(steep, 0, 300, 0, kResnapUp, kResnapDown, h));
}

void test_plan() {
    assert(plan(false, false) == Plan::Swap && plan(false, true) == Plan::Swap);
    assert(plan(true, true) == Plan::Resnap);
    assert(plan(true, false) == Plan::Delay);
}

Inputs in(uint8_t flags, int stay = 0, bool busy = false, bool floor_back = false) {
    Inputs i;
    i.flags = flags, i.stay = stay, i.busy = busy, i.floor_back = floor_back;
    return i;
}

// Link in room 0, room 2 swapped: delete, the room comes back, the world waits until it has settled
void test_swap_other_room() {
    Swap s(2, Plan::Swap);
    Actions a = s.step(in(kActive, 0, true));  // another room is being made: wait, no hold
    assert(!a.mark_delete && !a.hold && s.phase() == Phase::Waiting);
    a = s.step(in(kActive));
    assert(a.mark_delete && a.hold && s.phase() == Phase::Deleting);
    a = s.step(in(kActive | kDelete));  // its room scene deletes itself
    assert(a.hold && !a.load_rooms);
    a = s.step(in(0));  // gone: loadRoom makes it again
    assert(a.hold && a.load_rooms && s.phase() == Phase::Loading);
    a = s.step(in(kReload));
    assert(a.hold && !a.load_rooms);
    a = s.step(in(kActive));
    assert(a.hold && s.phase() == Phase::Settling);
    for (unsigned i = 1; i < kSettleSteps; i++) assert(s.step(in(kActive)).hold);
    a = s.step(in(kActive));
    assert(a.done && !a.hold && !a.resnap && s.phase() == Phase::Done);
    assert(!s.step(in(kActive)).hold);
}

// Link stands in the room and the rebuilt room has a floor under him: held until the game finds it, then set on it
void test_swap_resnap() {
    Swap s(0, Plan::Resnap);
    assert(s.step(in(kActive)).mark_delete);
    s.step(in(0));
    s.step(in(kActive));
    for (unsigned i = 0; i < kSettleSteps + 4; i++) {
        const Actions a = s.step(in(kActive, 0, false, false));  // its collision isn't there yet
        assert(a.hold && !a.resnap && !a.done);
    }
    const Actions a = s.step(in(kActive, 0, false, true));
    assert(a.resnap && a.done && !a.hold);
}

// no floor under Link in the rebuilt room: the swap waits until he is in another room, without holding anything
void test_swap_delay() {
    Swap s(0, Plan::Delay);
    for (int i = 0; i < 300; i++) {
        const Actions a = s.step(in(kActive, 0));
        assert(!a.mark_delete && !a.hold && !a.failed);
    }
    const Actions a = s.step(in(kActive, 1));  // he went into room 1
    assert(a.mark_delete && a.hold && s.plan() == Plan::Swap);
}

// a room that isn't loaded is not swapped (it loads rebuilt when Link comes near); a room the list lost isn't made again
void test_swap_not_loaded() {
    Swap s(3, Plan::Swap);
    const Actions a = s.step(in(0));
    assert(a.done && !a.mark_delete && !a.log.empty());
    Swap t(3, Plan::Swap);
    t.step(in(kActive));
    Inputs gone = in(0);
    gone.listed = false;
    const Actions b = t.step(gone);
    assert(b.done && !b.hold && !b.load_rooms && !b.log.empty());
}

// a room that never comes back: the world goes on after kMaxSteps (and the log says so)
void test_swap_timeout() {
    Swap s(2, Plan::Swap);
    s.step(in(kActive));
    s.step(in(0));
    Actions a;
    unsigned steps = 0;
    do a = s.step(in(0)), ++steps;
    while (!a.failed && steps < 1000);
    assert(a.failed && !a.hold && steps <= kMaxSteps + 1 && s.phase() == Phase::Failed);
    unsigned asks = 0;
    Swap t(2, Plan::Swap);
    t.step(in(kActive));
    t.step(in(0));
    for (int i = 0; i < 5; i++) asks += t.step(in(0)).load_rooms;  // not being made: loadRoom asked again each step
    assert(asks == 5);
}

void test_stamps() {
    std::vector<Stamp> a{{"m.json", 10, 1}, {"r.glb", 4000, 2}}, b = a;
    assert(!changed(a, b));
    b[1].time = 3;
    assert(changed(a, b));
}
}  // namespace

int main() {
    test_floor_under();
    test_plan();
    test_swap_other_room();
    test_swap_resnap();
    test_swap_delay();
    test_swap_not_loaded();
    test_swap_timeout();
    test_stamps();
    std::printf("mod_stages_live_test: ok\n");
    return 0;
}
