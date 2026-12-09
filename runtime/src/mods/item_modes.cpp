// SPDX-License-Identifier: MPL-2.0
// Item modes (item_modes.h).
#include "item_modes.h"

#include <initializer_list>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>

#include "guest_addr.h"
#include "runtime.h"
#include "story_item_buttons.h"
#include "story_items.h"

namespace item_modes {

namespace {
std::mutex g_mu;
std::map<uint8_t, uint16_t> g_current;  // game item -> its mode now
uint32_t (*g_call)(Cpu*, uint32_t, std::initializer_list<uint32_t>) = nullptr;
const uint32_t kSeStartSystem = GC(0x025E1988);  // mDoAud_seStartSystem(id)
constexpr uint32_t kSeFrost = 0x69DB;            // JA_SE_OBJ_ICE_ARW_EFF: a mode on (the ice arrow's own sound)
constexpr uint32_t kSeNormal = 0x883;            // JA_SE_ITEM_TARGET_OUT: back to the item's own (the bow's click)
constexpr uint32_t kUpperAnime = 0x5868 + 2 * 0x10;  // daPy_lk_c::m_anm_heap_upper[UPPER_MOVE2_e].mIdx
constexpr uint32_t kItemTrigger = 0x690D;         // daPy_lk_c::mItemTrigger
uint32_t game_info() { return GD(0x1046F0B0); }   // g_dComIfG_gameInfo (play at +0x12A0)
const uint32_t kRStatus = GI(0x5BB5);              // play.mRStatus (dComIfG_play_c +0x4915)

std::vector<uint16_t> unlocked(uint8_t game_item) {
    std::vector<uint16_t> out;
    for (const story_items::Item& it : story_items::modes_of(game_item))
        if (story_items::count(it.key)) out.push_back(it.key);
    return out;
}
}  // namespace

void set_game_calls(uint32_t (*call)(Cpu*, uint32_t, std::initializer_list<uint32_t>)) { g_call = call; }

uint16_t current(uint8_t game_item) {
    std::lock_guard lock(g_mu);
    const auto it = g_current.find(game_item);
    return it == g_current.end() ? 0 : it->second;
}

void after_link(Cpu* c, uint32_t link) {
    static unsigned tidy = 0;
    if (++tidy % 30 == 1) story_items::tidy_modes();
    if (story_items::modes_of(kBoomerang).empty()) return;
    const std::vector<uint16_t> open = unlocked(kBoomerang);
    uint16_t now = current(kBoomerang);
    if (now && std::find(open.begin(), open.end(), now) == open.end()) {  // its unlock is gone (the item taken, another file)
        std::lock_guard lock(g_mu);
        g_current[kBoomerang] = now = 0;
    }
    static const bool trace = std::getenv("WWHD_ITEM_MODES_TRACE") != nullptr;  // debug: Link's upper pose and procedure on a change
    if (trace && link) {
        static uint32_t last = ~0u;
        const uint32_t now_state = uint32_t(ld16(link + kUpperAnime)) << 16 | ld16(link + 0x65F0 + 0x0C) ;
        if (now_state != last) LOG("[items] modes trace: upper pose %04X, trigger %02X, unlocked %zu", unsigned(now_state >> 16), unsigned(ld8(link + kItemTrigger)), open.size());
        last = now_state;
    }
    // a mode just unlocked (a chest, a quest, an old save's item converted) is selected once, so the player has it on at
    // once; later the player's choice stands (the save's kRecordItemModeSelected)
    for (const uint16_t key : open)
        if (story_items::first_unlock(key)) {
            {
                std::lock_guard lock(g_mu);
                g_current[kBoomerang] = now = key;
            }
            story_item_buttons::refresh_item_icons();
            const auto it = story_items::find(key);
            LOG("[items] the Boomerang's mode: %s (just unlocked)", it ? (it->mod + ":" + it->id).c_str() : "?");
        }
    if (open.empty() || !link || ld16(link + kUpperAnime) != kBoomerangReady) return;
    st8(game_info() + kRStatus, kSwitch);  // ZR: "Switch", as the bow's "Switch Arrow" while it aims with magic arrows
    if (!(ld8(link + kItemTrigger) & kTriggerR)) return;
    const uint16_t to = next(now, open.data(), unsigned(open.size()));
    {
        std::lock_guard lock(g_mu);
        g_current[kBoomerang] = to;
    }
    if (g_call && c) {
        Cpu call = *c;
        g_call(&call, kSeStartSystem, {to ? kSeFrost : kSeNormal});
    }
    story_item_buttons::refresh_item_icons();
    const auto it = to ? story_items::find(to) : std::nullopt;
    LOG("[items] the Boomerang's mode: %s", it ? (it->mod + ":" + it->id).c_str() : "its own");
}

int frame_for(uint32_t game_item) {
    if (game_item > 0xFF) return -1;
    const uint16_t key = current(uint8_t(game_item));
    const int f = key ? story_items::frame(key) : -1;
    static const bool trace = std::getenv("WWHD_ITEM_MODES_TRACE") != nullptr;
    if (trace && game_item == kBoomerang) LOG("[items] modes trace: icon of the Boomerang asked: frame %d", f);
    return f;
}

int32_t mode_is(const std::string& mod, const std::string& id) {
    const std::optional<story_items::Item> it = story_items::find(mod, id);
    if (!it || !it->mode_of) return story_items::kResultInvalid;
    return current(it->mode_of) == it->key && story_items::count(it->key) ? 1 : 0;
}

void reset() {
    std::lock_guard lock(g_mu);
    g_current.clear();
}

}  // namespace item_modes
