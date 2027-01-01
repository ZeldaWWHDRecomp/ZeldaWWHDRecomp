// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_progress_fields.h (bound_ok) and coop_item_ids.h (item_ok).
//
// The values another player may put into this game's save data: counts within the game's ranges and item numbers the
// slot can hold. Anything else is refused, as it would index the game's tables. Plain data, used by the merge
// (coop_layout.cpp), the check of the host's world at a join (coop_join_check.h) and the server's team store.
// Offsets are dSv_save_c's (coop_layout.h).
#pragma once
#include <cstdint>

namespace mods::coop::bounds {

constexpr uint16_t kSelectEquip = 0x00E, kInventory = 0x03C, kInventorySlots = 21, kMemory = 0x380, kMemSize = 0x24,
                   kStages = 16, kKeyNum = 0x20;
constexpr uint8_t kNone = 0xFF;

// A count at off (big-endian, `size` bytes): max life (quarter hearts) at most 20 hearts, wallet size 0..2, max magic
// none, single or double, arrows' and bombs' maxima at most 99, a stage's small keys at most 15. Other fields: true
inline bool count_ok(uint16_t off, uint8_t size, const uint8_t* v) {
    uint32_t x = 0;
    for (int i = 0; i < size && i < 4; i++) x = x << 8 | v[i];
    if (off == 0x000) return x <= 80;
    if (off == 0x012) return x <= 2;
    if (off == 0x013) return x == 0 || x == 16 || x == 32;
    if (off >= 0x06E && off <= 0x070) return x <= 99;
    if (off >= kMemory && off < kMemory + kStages * kMemSize && (off - kMemory) % kMemSize == kKeyNum) return x <= 15;
    return true;
}

// true: v may go into save data byte `off` (bytes that are not an item number: always true). An inventory slot is not
// emptied (kNone) by another player: in play only bottles are; the equipment may be (the sword is taken in the Forsaken
// Fortress). The numbers are the tww decomp's dItemNo_ values, the same in the HD game
inline bool item_ok(uint16_t off, uint8_t v) {
    const bool slot = off >= kInventory && off < kInventory + kInventorySlots;
    if (v == kNone) return !slot || (off - kInventory >= 14 && off - kInventory <= 17);
    if (slot) {
        switch (off - kInventory) {
        case 0: return v == 0x20;                                   // telescope
        case 1: return v == 0x78 || v == 0x77;                      // sail; the HD swift sail
        case 2: return v == 0x22;                                   // Wind Waker
        case 3: return v == 0x25;                                   // grappling hook
        case 4: return v == 0x24;                                   // spoils bag
        case 5: return v == 0x2D;                                   // boomerang
        case 6: return v == 0x34;                                   // Deku leaf
        case 7: return v == 0x21;                                   // Tingle tuner (HD: the Tingle bottle)
        case 8: return v == 0x23 || v == 0x26;                      // picto box, deluxe
        case 9: return v == 0x29;                                   // iron boots
        case 10: return v == 0x2A;                                  // magic armor
        case 11: return v == 0x2C;                                  // bait bag
        case 12: return v == 0x27 || v == 0x35 || v == 0x36;        // bow; with fire and ice arrows; with light arrows
        case 13: return v == 0x31;                                  // bomb bag
        case 14: case 15: case 16: case 17: return v >= 0x50 && v <= 0x59;  // bottles
        case 18: return v == 0x30;                                  // delivery bag
        case 19: return v == 0x2F;                                  // hookshot
        case 20: return v == 0x33;                                  // skull hammer
        }
    }
    if (off == kSelectEquip) return v == 0x38 || v == 0x39 || v == 0x3A || v == 0x3E;  // sword, master swords 1-3
    if (off == kSelectEquip + 1) return v == 0x3B || v == 0x3C;                        // shield, mirror shield
    if (off == kSelectEquip + 2) return v == 0x28;                                     // power bracelets
    return true;
}

// true: item number `got` is a better one of the item `have` that save data byte `off` holds. The game puts an upgrade
// where the item is: the sword and shield in their equipment bytes, the Swift Sail (a lower number than the sail's),
// the Deluxe Picto Box and the fire, ice and light arrows' bow in their inventory slots
inline bool upgrade(uint16_t off, uint8_t have, uint8_t got) {
    if (off == kSelectEquip || off == kSelectEquip + 1) return got != kNone && got > have && item_ok(off, got);
    switch (off - kInventory) {
    case 1: return have == 0x78 && got == 0x77;
    case 8: return have == 0x23 && got == 0x26;
    case 12: return got > have && item_ok(off, have) && item_ok(off, got);
    }
    return false;
}

// a shared field's new value: its count in range and each of its item numbers one that byte can hold (0xFF, an empty
// slot, passes: the merge never writes it)
inline bool value_ok(uint16_t off, uint8_t size, const uint8_t* v) {
    if (!count_ok(off, size, v)) return false;
    for (int b = 0; b < size; b++)
        if (v[b] != kNone && !item_ok((uint16_t)(off + b), v[b])) return false;
    return true;
}

}  // namespace mods::coop::bounds
