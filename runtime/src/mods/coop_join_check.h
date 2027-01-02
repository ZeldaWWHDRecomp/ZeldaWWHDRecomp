// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_join_check.h.
//
// Online co-op: the host's world as a guest takes it at a join (coop_sync's kJoinState), checked before it is loaded.
// No game here: tested in runtime/tools/coop_guard_test.cpp, fuzzed in coop_fuzz_test.cpp.
#pragma once
#include <string>

#include "../portable_state.h"
#include "coop_bounds.h"
#include "coop_guard.h"
#include "coop_layout.h"

namespace mods::coop::guard {

// true: the host's portable state (as pstate::read took it) may be loaded here: a stage this game has, a room 0..63, a
// layer -1..15, Link's place (and the boat's) in the world, its save data's counts in the game's ranges. An item number
// a slot can't hold is emptied (the save data sealed again) rather than the join refused
template <class StageKnown> bool join_ok(pstate::State& s, StageKnown stage_known, std::string& why) {
    if (!stage_known(s.stage)) return why = "a stage this game doesn't have", false;
    if (!room_ok(s.room) || !room_ok(s.start_room)) return why = "a room out of range", false;
    if (s.layer < -1 || s.layer > 15) return why = "a layer out of range", false;
    if (!place_ok(s.pos) || (s.has_ship && !place_ok(s.ship_pos))) return why = "a place out of the world", false;
    if (s.savedata.size() < layout::kCardPacked) return why = "no save data", false;
    // (the save data is the card's packed block: the offsets below are dSv_save_c's, so it is unpacked first)
    const std::vector<uint8_t> image = layout::unpack_card(s.savedata.data());
    const uint8_t* sv = image.data();
    bool ok = bounds::count_ok(0x000, 2, sv) && bounds::count_ok(0x012, 1, sv + 0x012) && bounds::count_ok(0x013, 1, sv + 0x013);
    for (uint16_t o = 0x06E; o <= 0x070; o++) ok &= bounds::count_ok(o, 1, sv + o);
    for (uint16_t st = 0; st < bounds::kStages; st++) {
        const uint16_t o = bounds::kMemory + st * bounds::kMemSize + bounds::kKeyNum;
        ok &= bounds::count_ok(o, 1, sv + o);
    }
    if (!ok) return why = "save data out of the game's ranges", false;
    bool emptied = false;  // (written back into the block: the item bytes lie before its first missing padding)
    auto empty_bad = [&](uint16_t o) {
        if (sv[o] != bounds::kNone && !bounds::item_ok(o, sv[o])) s.savedata[o] = bounds::kNone, emptied = true;
    };
    for (uint16_t o = bounds::kSelectEquip; o < bounds::kSelectEquip + 3; o++) empty_bad(o);
    for (uint16_t o = bounds::kInventory; o < bounds::kInventory + bounds::kInventorySlots; o++) empty_bad(o);
    if (emptied) pstate::seal_savedata(s.savedata);
    return true;
}

}  // namespace mods::coop::guard
