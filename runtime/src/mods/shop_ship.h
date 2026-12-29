// Beedle's Shop Ship (and the other ships entered from the sea): the sea room the way out sails back to.
//
// Leaving the shop closed the game with the game's own assertion (d_stage.cpp:5179,
// "dComIfGp_getIkadaShipBeforeRoomId() >= 0 && dComIfGp_getIkadaShipBeforeRoomId() < 64"). Entering
// (025C38B8, the scene change of an exit: types 62 Obshop, 59 Abship) stores the sea room the ship is in
// (play +0x5D16, from the room of the collision Link touched) and the ship's position (+0x5D18, +0x5D20);
// leaving (type 61) sails back to that room of "sea". A room of -1 (the collision gave none) was kept, and
// the way out halted the game. While Link is inside such a ship the stored room is made sure of: where it
// isn't 0..63 it comes from the stored ship position on the 7x7 grid of sea rooms (100000 units each, room
// 1 at the north-west corner), as the fork does at the reading instruction (an instruction hook there would
// change the generated game code; this runs from the frame's mods service instead, interp.cpp).
//
// From Nycolazs/WindWakerHD-Android-Plus f9896fb and f001ff5 via GreenNaugahyde/ZeldaWWHDRecompAndroid
// v0.9.9 (db65d60, runtime/src/mods/shop_ship.cpp), MPL-2.0.
#pragma once
#include <cmath>
#include <cstdint>
#include <string_view>

namespace shop_ship {
// the sea room (1..49) of a position on the sea
inline uint8_t sea_room(double x, double z) {
    auto cell = [](double v) {
        if (!std::isfinite(v)) return 3;
        int k = (int)std::floor((v + 350000.0) / 100000.0);
        return k < 0 ? 0 : k > 6 ? 6 : k;
    };
    return (uint8_t)(1 + cell(x) + 7 * cell(z));
}
// the stages entered from a ship on the sea, whose way out reads the stored sea room
inline bool ship_stage(std::string_view stage) { return stage == "Obshop" || stage == "Abship"; }
// the room the way out will use: the stored one where valid, else the room of the stored ship position
inline bool repair(uint8_t stored, double x, double z, uint8_t& room) {
    if (stored < 64) return false;
    room = sea_room(x, z);
    return true;
}

// The submarines: each Abship room is one submarine, which never moves. Its ikadaS actor on the sea (params
// bits 4..7: the Abship room; bits 18..25: its ship id, 0 for every submarine) sits in one sea room. The way out
// (sea, start point -2: dStage_playerInit 025C1384) loads the stored sea room (play +0x5D16) and looks in it for
// the ikada_h / ikada_u / ikadaS actor whose ship id is the stored one (+0x5D17), to put Link beside it. A
// portable save state (portable_state.cpp) keeps the stage, room and Link, not these play fields, so after
// loading one in a submarine they were -1 / 0xFF: no such actor, and the game stopped with its own assertion
// (d_stage.cpp:0x6A3, "ikada_data != (0)"). Read from the sea rooms' ikadaS actors (stage files of title
// 0005000010143500). Abship room 3 has no submarine on the sea.
struct Submarine {
    uint8_t sea_room;  // 1..49; 0: no submarine
    uint8_t ship_id;   // the ikadaS actor's ship id (params bits 18..25)
    float x, z;        // the ikadaS actor's position
};
inline const Submarine* submarine(unsigned abship_room) {
    static const Submarine kSubs[8] = {
        {49, 0, 330600.0f, 330300.0f},   // 0
        {25, 0, -12700.0f, 18300.0f},    // 1
        {34, 0, 200100.0f, 99600.0f},    // 2
        {0, 0, 0.0f, 0.0f},              // 3: none
        {3, 0, -120300.0f, -308600.0f},  // 4
        {45, 0, -102100.0f, 287000.0f},  // 5
        {14, 0, 301100.0f, -180000.0f},  // 6
        {5, 0, 111500.0f, -325300.0f},   // 7
    };
    if (abship_room >= 8 || !kSubs[abship_room].sea_room) return nullptr;
    return &kSubs[abship_room];
}
// true where the stored ship differs from the submarine of that Abship room (it is to be set from the table)
inline bool submarine_repair(unsigned abship_room, uint8_t stored_room, uint8_t stored_id, const Submarine*& sub) {
    sub = submarine(abship_room);
    return sub && (stored_room != sub->sea_room || stored_id != sub->ship_id);
}
}  // namespace shop_ship
