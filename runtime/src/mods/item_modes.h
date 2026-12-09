// SPDX-License-Identifier: MPL-2.0
// Item modes (docs/mod-sdk-v2.md "Item modes"): a mod item with "mode_of" is a mode of one of the game's items (v1: the
// Boomerang), as the Hero's Bow has its fire, ice and light arrows. Owning the mod item unlocks the mode; it is never in
// the bag. While Link aims the item (the Boomerang's ready pose), ZR (the game's spAction, GameCube R) says "Switch" (as for the arrows, which say "Switch Arrow") (the game's own label, as for the
// arrows) and switches: normal, then each unlocked mode in declaration order, then normal again. The item's icon (the
// item buttons, the item menu, the item ring) is the mode's own (item_icons.h: the game's icon tinted, the mod's picture
// over it) while a mode is on. The mod asks which mode is on (wwhd_item_mode_is) and does what the mode does.
//
// What a mode is set to lasts for the session, as the game keeps the arrow type (daArrow's l_keepType): a boot starts
// with the item's own mode; a lost unlock (the item taken, another save file) turns it back to normal.
#pragma once
#include <cstdint>
#include <string>

struct Cpu;

namespace item_modes {

inline constexpr uint8_t kBoomerang = 0x2D;          // dItemNo_BOOMERANG_e
inline constexpr uint16_t kBoomerangReady = 0x35;    // dRes_INDEX_LKANM_BCK_BOOMWAIT_e (the upper body's aim pose)
inline constexpr uint8_t kSwitch = 0x4A;             // the action status whose HD label is "Switch" (T_ACT_Command_26; 0x22 says "Switch Arrow")
inline constexpr uint8_t kTriggerR = 0x40;           // daPy_lk_c::mItemTrigger: spActionTrigger (the R lock: the GamePad's ZR)

// ---- pure parts (unit-tested) ----
// The next mode after `current` (0: the item's own) among `unlocked` (mode keys in declaration order): the next unlocked
// one, after the last back to 0; a current mode no longer unlocked goes back to 0.
inline uint16_t next(uint16_t current, const uint16_t* unlocked, unsigned count) {
    if (!count) return 0;
    if (!current) return unlocked[0];
    for (unsigned i = 0; i < count; i++)
        if (unlocked[i] == current) return i + 1 < count ? unlocked[i + 1] : 0;
    return 0;  // no longer unlocked
}

// ---- the port ----
// Game thread, after Link's execute (game_hooks.cpp): the R label and the switch while the item is aimed; the bag's tidy-up
// of mode items (story_items::tidy_modes) now and then.
void after_link(Cpu* c, uint32_t link);
// The item's mode now (its mode item's key, 0: its own)
uint16_t current(uint8_t game_item);
// The icon frame to show for a game item (hdMenuItem itemForSlot, the item ring): its mode's, or -1 for the game's own
int frame_for(uint32_t game_item);
// wwhd_item_mode_is: 1 when the mod's mode item `id` is the mode on, 0 when not, < 0 when `id` is no mode of the mod
int32_t mode_is(const std::string& mod, const std::string& id);
void set_game_calls(uint32_t (*call)(Cpu*, uint32_t, std::initializer_list<uint32_t>));
void reset();  // tests

}  // namespace item_modes
