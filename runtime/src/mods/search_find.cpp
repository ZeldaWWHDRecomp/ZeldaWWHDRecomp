// SPDX-License-Identifier: MPL-2.0
#include "search_find.h"
#include "guest_addr.h"
#include "mod_stages.h"
#include "runtime.h"
#include <cmath>
#include <cstdlib>
#include <mutex>

namespace search_find {
namespace {
// HD (d_a_obj_search.cpp's externals): dComIfGp_getPlay, fopAcM_orderOtherEvent2, the event manager's getMyStaffId,
// endCheckOld, cutEnd and getEventIdx, mDoAud_bgmStop (the alarm, started as an SE), dComIfGp_setNextStage
const uint32_t kGetPlay = GC(0x025200D4), kOrder = GC(0x025D77DC), kStaff = GC(0x02542D88), kEndCheck = GC(0x0254457C),
               kCutEnd = GC(0x02543280), kEventIdx = GC(0x02543F10), kSeStop = GC(0x025E1AE0), kNextStage = GC(0x0252012C);
constexpr const char* kNames[3] = {"Search_Light_Find", "Search_Light_Find_With_Barrel", "Search_Light_Find_Wall"};
constexpr uint32_t kAlarm = 0x834;
// dComIfGp_getPlay gives g_dComIfG_gameInfo (its play +0x12A0): the event manager +0x52C4, the player +0x5B34 (GI: moved in
// the Japanese build), Link's status words +0x5CD8
// Link: his place +0x314, his demo (daPy_demo_c) +0x420 (type +0, param0 +8, mode +0x10), his grab offset +0x3CC
// an actor's event info +0xF8 (command u16), its process id +4
constexpr uint32_t kDemo = 0x420, kGrabOffset = 0x3CC, kEventCommand = 0xF8;

enum class Phase { Idle, Ordering, Event };
std::mutex g_mu;
Phase g_phase = Phase::Idle;
Request g_req;
unsigned g_steps = 0;
int16_t g_yaw = 0;
const char* g_name = kNames[0];

uint32_t call(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args) {
    Cpu k = *c;
    return guest_call(&k, fn, args);
}
uint32_t g_scratch = 0;  // 64 bytes of runtime guest memory (configure): the names the game's calls read
uint32_t scratch_string(const char* s) {
    const uint32_t at = g_scratch;
    size_t i = 0;
    for (; s[i] && i < 0x3F; ++i) st8(at + uint32_t(i), uint8_t(s[i]));
    st8(at + uint32_t(i), 0);
    return at;
}
bool lamp_alive() { return g_req.lamp >= 0x10000000 && g_req.lamp < 0x50000000 && ld32(g_req.lamp + 4) == g_req.pid; }
void finish(const char* why) {
    LOG("[search_find] %s", why);
    g_phase = Phase::Idle;
}
}  // namespace

void configure(uint32_t scratch) { g_scratch = scratch; }
bool active() {
    std::lock_guard l(g_mu);
    return g_phase != Phase::Idle;
}

bool start(Cpu* c, const Request& r, std::string& why) {
    std::lock_guard l(g_mu);
    if (!g_scratch) return why = "not configured", false;
    if (g_phase != Phase::Idle) return why = "a catch is already running", false;
    const uint32_t play = call(c, kGetPlay, {});
    if (!play || !ld32(play + GI(0x5B34))) return why = "Link is not in the world", false;
    // the stage's event list needs the fortress's catch events (a caught searchlight or "search_events": true builds them):
    // without them the game would run a nameless event that never ends
    const uint32_t evm = play + GI(0x52C4);
    for (const char* n : kNames)
        if (int16_t(call(c, kEventIdx, {evm, scratch_string(n), 255})) < 0)
            return why = std::string("the stage has no ") + n + " event (\"search_events\": true)", false;
    g_req = r;
    g_phase = Phase::Ordering, g_steps = 0;
    g_yaw = int16_t(ld16(ld32(play + GI(0x5B34)) + 0x32A));
    LOG("[search_find] the lamp %08X catches Link: he goes to %s room %u point %u", r.lamp, r.stage.c_str(), r.room, r.point);
    return true;
}

void tick(Cpu* c) {
    std::lock_guard l(g_mu);
    if (g_phase == Phase::Idle) return;
    if (!lamp_alive()) return finish("the lamp is gone: the catch stops");
    const uint32_t play = call(c, kGetPlay, {}), link = play ? ld32(play + GI(0x5B34)) : 0;
    if (!link) return finish("Link is gone: the catch stops");
    const uint32_t evm = play + GI(0x52C4), status = ld32(play + GI(0x5CD8));
    if (g_phase == Phase::Ordering) {
        if (ld16(g_req.lamp + kEventCommand) == 2) {
            g_phase = Phase::Event;
            LOG("[search_find] the lamp's event %s runs (after %u steps)", g_name, g_steps);
        } else {
            if (++g_steps > 90) return finish("the catch event was not taken in 3 s (another event runs, or the stage has no catch events: \"search_events\": true)");
            // the game's choice: in a barrel, with his back to a wall, or plain (modeFind)
            g_name = u32_as_f32(ld32(link + kGrabOffset)) < 0.f ? kNames[1] : (status & 1) ? kNames[2] : kNames[0];
            call(c, kOrder, {g_req.lamp, scratch_string(g_name), 1, 0xFFFF});
            return;
        }
    }
    // the event: ends when its cuts are done (endCheckOld): the alarm stops and the stage changes, to the mod's place
    for (const char* n : kNames)
        if (call(c, kEndCheck, {evm, scratch_string(n)}) & 0xFF) {
            call(c, kSeStop, {kAlarm, 20});
            Cpu k = *c;
            k.f[1].ps0 = k.f[1].ps1 = 0.0;
            guest_call(&k, kNextStage, {scratch_string("majroom"), 0, 0, 0xFFFFFFFFu, 0, 1, 0});
            // rewrite the game's own request to the mod's place (the layer, the wipe and the request stay the game's)
            mod_stages::rewrite_next_stage(g_req.stage, g_req.room, g_req.point);
            return finish("the catch event ended: Link goes to the lamp's place");
        }
    static const bool trace = std::getenv("WWHD_SEARCH_FIND_TRACE") != nullptr;
    if (trace && (++g_steps % 30) == 0)
        LOG("[search_find] in the event: step %u, lamp command %u, staff %d, event id %d", g_steps, unsigned(ld16(g_req.lamp + kEventCommand)),
            int32_t(call(c, kStaff, {evm, scratch_string("Search"), 0, 0})), int(int16_t(ld16(g_req.lamp + kEventCommand + 4))));
    // Link turns to the lens (modeFind: demo type 3, then 2 once he faces it), unless he is in a state that keeps him
    if (!(status & 1) && !(status & 0x100)) {
        st16(link + kDemo, 3);
        st32(link + kDemo + 8, 0);
        const double dx = double(g_req.lens[0]) - u32_as_f32(ld32(link + 0x314)), dz = double(g_req.lens[2]) - u32_as_f32(ld32(link + 0x31C));
        const int16_t want = int16_t(std::lround(std::atan2(dx, dz) * 32768.0 / 3.14159265358979323846));
        g_yaw = add_calc_angle(g_yaw, want, 4, 0x400);
        const uint32_t turn = ld32(ld32(link + 0xB4) + 0x114);  // daPy_py_c's virtual +0x114: his place and angle
        if (turn) call(c, turn, {link, link + 0x314, uint32_t(uint16_t(g_yaw))});
        if (distance_angle(want, g_yaw) < 0x500) st16(link + kDemo, 2), st32(link + kDemo + 0x10, 1);
    }
    call(c, kCutEnd, {evm, call(c, kStaff, {evm, scratch_string("Search"), 0, 0})});
}

}  // namespace search_find
