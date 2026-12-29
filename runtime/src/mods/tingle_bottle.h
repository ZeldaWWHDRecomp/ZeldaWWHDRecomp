// SPDX-License-Identifier: MPL-2.0
// The Tingle Bottle without Miiverse (issue #859; tingle_bottle.cpp).
//
// Using the Tingle Bottle (item 0x21) from X, Y or R makes daPy_lk_c::checkNewItemChange (USA 023EF7CC) order the
// letter-writing event, which sends the letter through Miiverse. The port stubs Miiverse (hle/system_stubs.cpp:
// nn_olv::Initialize fails), so the event never gets an answer and, to the player, nothing happens.
// hook_023EF7CC refuses that use before the event is ordered: the game's "can't use it" sound and a notice say why.
// A letter sent with a pictograph from the Picto Box's album goes straight to the Miiverse post (OpMgr, USA 0203C118):
// hook_0203C118 shows the same notice there (no sound: in that menu it would cut the music), and the notice goes
// when the album closes. The bottle stays where it is and the save is not touched. Hooked on the USA, EU and JP
// builds (tools/recomp/hooks_tingle_bottle.txt).
//
// The notice is the port's (centred, larger), not the game's message window: a box there needs an event that holds
// Link while it is open, and the port has no helper for one at this point. English only for now (translations
// welcome).
#pragma once
#include <cstdint>

namespace mods::tingle_bottle {

inline constexpr uint8_t kItem = 0x21;  // Tingle Bottle (dItem_data: the item number in the button's slot)
inline constexpr char kLine[] = "Tingle Bottles need Miiverse, which is no longer available.";
inline constexpr uint32_t kRefuseSound = 0x883;  // JA_SE_ITEM_TARGET_OUT, the game's "can't use it"
inline constexpr uint32_t kButtons = 5;          // mSelectItem[5]: X, Y, Z (R), and two more slots

// Miiverse answers (nn_olv): never in the port. A Miiverse replacement would make this true, and the bottle would
// work as on the console again.
inline bool miiverse_available() { return false; }

// Refuse the use of the item on that button: the Tingle Bottle, when no event runs (an event already running makes
// the game itself do nothing) and Miiverse doesn't answer.
inline bool refuse(uint32_t button, uint8_t item, bool event_running) {
    return button < kButtons && item == kItem && !event_running && !miiverse_available();
}

// One notice per use: a press shows it, and holding the button (or pressing again while it shows) adds no other
// one for `quiet_ms` milliseconds.
inline bool notice_due(uint64_t now_ms, uint64_t last_ms, bool shown_before, uint64_t quiet_ms = 3000) {
    return !shown_before || now_ms - last_ms >= quiet_ms;
}

}  // namespace mods::tingle_bottle
