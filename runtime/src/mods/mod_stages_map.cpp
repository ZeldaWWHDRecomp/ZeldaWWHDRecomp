// SPDX-License-Identifier: MPL-2.0
// Mod stages: the dungeon map (mod_stages.h). The game's GamePad map coordinator is followed through its
// updateMapKind (hdMapDisplayCoordinator_c): which view it shows, so the port can draw a mod stage's map.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "guest_addr.h"
#include "runtime.h"
#include "mod_stages.h"
#include "mod_stages_map_floors.h"
#include "story_lyt_text.h"

extern "C" void f_026876F4_orig(Cpu* c);

namespace mod_stages_map {
uint32_t g_coordinator = 0;  // the game's map coordinator (its last updateMapKind)
bool trace() {
    static const bool on = [] { const char* e = getenv("WWHD_MOD_STAGE_MAP_TRACE"); return e && *e == '1'; }();
    return on;
}
}  // namespace mod_stages_map

using namespace mod_stages_map;

// hdMapDisplayCoordinator_c::updateMapKind(self)
extern "C" void hook_026876F4(Cpu* c) {
    const uint32_t self = c->r[3];
    f_026876F4_orig(c);
    if (!self) return;
    g_coordinator = self;
    if (!trace()) return;
    static uint32_t last[12] = {};
    const uint32_t now[12] = {ld32(self + 0x50), ld32(self + 0x54), ld8(self + 0x59), ld32(self + 0x5C), ld32(self + 0x60), ld32(self + 0x64),
                              ld8(self + 0x68), ld8(self + 0x69), ld32(self + 0x6C), ld32(self + 0x70), ld8(self + 0x74), ld32(self + 0x10 + 8)};
    if (!memcmp(now, last, sizeof now)) return;
    memcpy(last, now, sizeof now);
    LOG("[mod-stages] map coordinator %08X: kind %d/%d interior %u detected %u mode %u prev %u opened %u visible %u input %u flags %08X link %u state %08X",
        self, int(now[0]), int(now[1]), now[2], now[3], now[4], now[5], now[6], now[7], now[8], now[9], now[10], now[11]);
}

// ---- the game's dungeon map page on a mod stage --------------------------------------------------------------
// hdDungeonMap_c (decomp d/hd_screen_dungeon_map_part1/2.cpp) draws the floor buttons (layout BtnFloor_00, two to
// five of them), Link's face beside his floor's button, the boss icon beside the boss's (with the compass) and the
// dungeon's name on the banner, all from the template dungeon's data. On a mod stage with a map these hooks give
// them the stage's floors (mod_stages::dungeon_map_floors): the buttons' count and labels (the game's own text
// panes, so the game's font and its own words for the floors), Link's floor, the boss floor, the title; the
// template's floor plan and markers are hidden (the port draws the stage's, mod_stages.cpp draw_map). The game's
// own floor input doesn't reach a mod stage's page (it goes to the template's map), so draw_map takes the touches
// and the D-pad and sets the page's floor shown, which the buttons highlight as the game's input does. Floor i of
// the stage's list is the game's floor number mFirstFloor + i, so floors with gaps (B1 and 2F, no 1F) still get
// one button each.

namespace mod_stages_map {
uint32_t g_page = 0;  // the dungeon map page drawn last (hdDungeonMap_c)
namespace {
// hdDungeonMap_c fields (decomp include/d/hd_screen_dungeon_map.h)
constexpr uint32_t kMapPane = 0x54;         // N_DungeonMapFloor_00: the template's floor plan and its markers
constexpr uint32_t kCaption = 0x64;         // T_DungeonName_00: the banner's text pane
constexpr uint32_t kFloorPanes = 0x68;      // the floor buttons' panes (8)
constexpr uint32_t kFloorLabels = 0x88;     // the floor buttons' T_Floor_00 text panes (5), the lowest first
constexpr uint32_t kBossMarker = 0xB8;      // mpPlayerMarker: the marker whose floor the boss icon follows
constexpr uint32_t kMarkerFloor = 0x50 + 0x39;
constexpr uint32_t kMarkerVisible = 0x50 + 0x3B;
constexpr uint32_t kSelectedFloor = 0x31C;  // Link's floor (his face's button)
constexpr uint32_t kRoom = 0x31D;
constexpr uint32_t kBossVisible = 0x3FC + 2;  // mMapData.mPlayerVisible: the boss icon shows
constexpr uint32_t kFloorCount = 0x3FC + 0xC;  // mMapData.mBossCount: the number of floor buttons
constexpr uint32_t kFirstFloor = 0x91F;
constexpr uint32_t kPaneFlags = 0x44;       // pane flags: 1 visible, 0x10 matrix to update
const uint32_t kFloorChildIndex = GC(0x02656394);  // hdDungeonMap_c::floorChildIndex(floor): its button's pane

std::map<uint32_t, bool> g_plan_hidden;  // pages whose template plan we hid (shown again off mod stages)

bool floors_of(mod_stages::DungeonMapFloors& f) { return mod_stages::dungeon_map_floors(f) && !f.floors.empty(); }
int index_of(const std::vector<int>& floors, int floor) {
    for (size_t i = 0; i < floors.size(); ++i)
        if (floors[i] == floor) return int(i);
    return -1;
}
// the button count the game is given: at least two (its page has no one-button state; the second is hidden)
uint32_t button_count(size_t floors) { return uint32_t(std::clamp<size_t>(floors, 2, 5)); }
void set_pane_visible(uint32_t pane, bool on) {
    if (!pane) return;
    const uint8_t f = ld8(pane + kPaneFlags), want = on ? (f | 1) : (f & 0xFE);
    if (f != want) st8(pane + kPaneFlags, want | 0x10);
}
// a stage with one floor: the game's second button (it has no one-button page) hidden
void hide_spare_button(Cpu* c, uint32_t self, size_t floors) {
    if (floors != 1) return;
    const uint32_t index = guest_call(c, kFloorChildIndex, {self, uint32_t(ld8(self + kFirstFloor) + 1)});
    if (index < 8) set_pane_visible(ld32(self + kFloorPanes + 4 * index), false);
    set_pane_visible(ld32(self + kFloorLabels + 4), false);
}
// the page seen (draw_map reads its floor shown); on a mod stage without the template's floor plan, which shows
// again on the game's own dungeons
void page_seen(Cpu* c, uint32_t self, const mod_stages::DungeonMapFloors* f) {
    g_page = self;
    const uint32_t plan = ld32(self + kMapPane);
    if (f) {
        set_pane_visible(plan, false);
        g_plan_hidden[self] = true;
        hide_spare_button(c, self, f->floors.size());
    } else if (g_plan_hidden.count(self)) {
        set_pane_visible(plan, true);
        g_plan_hidden.erase(self);
    }
}
}  // namespace
}  // namespace mod_stages_map

extern "C" void f_026598CC_orig(Cpu* c);
extern "C" void f_02655040_orig(Cpu* c);
extern "C" void f_026564D4_orig(Cpu* c);
extern "C" void f_02657B48_orig(Cpu* c);
extern "C" void f_0265739C_orig(Cpu* c);

// hdDungeonMap_c::refreshFloorLabels(self): the floor buttons' count and labels, set when the page opens
extern "C" void hook_026598CC(Cpu* c) {
    const uint32_t self = c->r[3];
    mod_stages::DungeonMapFloors f;
    if (!self) return f_026598CC_orig(c);
    if (!floors_of(f)) {
        page_seen(c, self, nullptr);
        return f_026598CC_orig(c);
    }
    const uint8_t first = mod_stages::floor_code(f.floors[0]);
    st8(self + kFirstFloor, first);
    st32(self + kFloorCount, button_count(f.floors.size()));
    f_026598CC_orig(c);  // the layout's button positions for that count, each button's floor number
    for (size_t i = 0; i < f.floors.size() && i < 5; ++i) {
        const uint32_t label = ld32(self + kFloorLabels + 4 * i);
        set_pane_visible(label, true);
        story_lyt_text::set_text(c, label, mod_stages::map_floor_label(f.floors[i]));
    }
    page_seen(c, self, &f);
    if (trace()) {
        std::string names;
        for (int fl : f.floors) names += " " + mod_stages::map_floor_label(fl);
        LOG("[mod-stages] map page %08X: %zu floor buttons:%s (first %02X)", self, f.floors.size(), names.c_str(), first);
    }
}

// hdDungeonMap_c::updateLinkedFloor(self): Link's floor (where his face goes) and room
extern "C" void hook_02655040(Cpu* c) {
    const uint32_t self = c->r[3];
    f_02655040_orig(c);
    mod_stages::DungeonMapFloors f;
    if (!self) return;
    if (!floors_of(f)) return page_seen(c, self, nullptr);
    page_seen(c, self, &f);
    const int i = index_of(f.floors, f.link_floor);
    st8(self + kSelectedFloor, i < 0 ? 10 : uint8_t(ld8(self + kFirstFloor) + i));
    st8(self + kRoom, uint8_t(int8_t(f.link_room)));
}

// hdDungeonMap_c::updatePlayerFloorPane(self): the boss icon beside the boss's floor button, with the compass
extern "C" void hook_026564D4(Cpu* c) {
    const uint32_t self = c->r[3];
    mod_stages::DungeonMapFloors f;
    const bool mod = self && floors_of(f);
    if (mod) {
        const int i = f.boss_floor ? index_of(f.floors, f.boss_floor) : -1;
        if (const uint32_t marker = ld32(self + kBossMarker)) st8(marker + kMarkerFloor, i < 0 ? 10 : uint8_t(ld8(self + kFirstFloor) + i));
        st8(self + kBossVisible, i >= 0);
    }
    f_026564D4_orig(c);
    if (self) page_seen(c, self, mod ? &f : nullptr);  // (after the game's code: page_seen may call the game)
}

// hdDungeonMap_c::updateCaption(self): the banner's text; on a mod stage its map title
extern "C" void hook_02657B48(Cpu* c) {
    const uint32_t self = c->r[3];
    f_02657B48_orig(c);
    mod_stages::DungeonMapFloors f;
    if (self && floors_of(f) && !f.title.empty()) story_lyt_text::set_text(c, ld32(self + kCaption), f.title);
}

// hdDungeonMap_c::updateMarkers(self): the template's markers (Link, the boss, chests, doors, ... placed by the
// template's floor plan) hidden on a mod stage; the port draws the stage's
extern "C" void hook_0265739C(Cpu* c) {
    const uint32_t self = c->r[3];
    f_0265739C_orig(c);
    mod_stages::DungeonMapFloors f;
    if (!self || !floors_of(f)) return;
    auto hide = [&](uint32_t marker) {
        if (marker) st8(marker + kMarkerVisible, 0);
    };
    for (uint32_t o = 0xB8; o <= 0xD4; o += 4) hide(ld32(self + o));  // Link, his partner, the boss, items
    const struct { uint32_t list, count, max; } groups[] = {{0xD8, 0x2EC, 64}, {0x1D8, 0x2F0, 32}, {0x258, 0x2F4, 16}, {0x298, 0x2F8, 16}};
    for (const auto& g : groups) {
        const uint32_t n = std::min<uint32_t>(ld32(self + g.count), g.max);
        for (uint32_t i = 0; i < n; ++i) hide(ld32(self + g.list + 4 * i));
    }
}
