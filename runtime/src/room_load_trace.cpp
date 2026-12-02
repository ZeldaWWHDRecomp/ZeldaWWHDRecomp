// SPDX-License-Identifier: MPL-2.0
// WWHD_ROOM_LOAD_TRACE (room_load_trace.h). One "win" line per 30 logic steps, then one "prof" line per process profile:
//   win step=.. stage=.. room=.. actors=<live> in_room=<live in Link's room> at= tg= co= all= (colliders set in one step,
//       the highest; the game's tables hold 256, 768, 256 and 1280) bg= (collision models; 256) lights= (200)
//       exec_ms= draw_ms= (host CPU per logic step / per drawn pass) thread_ms= (the whole game thread per logic step) wall_ms= (time per logic step: with WWHD_UNCAPPED=1 the frame time)
//   heap <name> free=<bytes>                      (the game heaps, the resource heaps and their parents, each once)
//   prof <profile> n=<live> exec_us= draw_us=     (per logic step / per pass, all of the profile together)
#include "room_load_trace.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "guest_addr.h"
#include "mods/guest_heap_query.h"

namespace interp { uint64_t logic_steps(); bool hold_pass(); }
namespace game_hooks { uint64_t pass(); }

namespace room_load_trace {
namespace {
FILE* g_out = [] {
    const char* p = getenv("WWHD_ROOM_LOAD_TRACE");
    return p && *p ? fopen(p, "w") : nullptr;
}();
constexpr uint32_t kWindow = 30;
struct Cost { double exec = 0, draw = 0; };
std::map<unsigned, Cost> g_cost;
struct Frame { double start, children; };
std::vector<Frame> g_stack;  // (the game thread's only)
double g_exec = 0, g_draw = 0, g_thread = 0;
std::chrono::steady_clock::time_point g_wall;
uint64_t g_first_step = 0, g_first_pass = 0;
uint32_t g_at = 0, g_tg = 0, g_co = 0, g_all = 0;

double cpu_ms() {
#ifdef CLOCK_THREAD_CPUTIME_ID
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6;
#else
    return double(std::clock()) * 1e3 / CLOCKS_PER_SEC;
#endif
}
bool ok(uint32_t a, uint32_t bytes = 4) { return !(a & 3) && a >= mem::kMem2Start && a <= mem::kMem2End - bytes; }
uint32_t call(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args) {
    Cpu k = *c;
    return guest_call(&k, fn, args);
}
void report(Cpu* c, uint64_t steps, uint64_t passes) {
    const uint32_t play = GD(0x1046F0B0), link = ld32(play + GI(0x5B34));
    char stage[9] = {};
    std::memcpy(stage, mem::ptr(play + 0x5134), 8);
    const int room = ok(link, 0x330) ? int(int8_t(ld8(link + 0x326))) : -1;
    std::map<unsigned, unsigned> live;
    unsigned actors = 0, here = 0, guard = 0;
    for (uint32_t n = ld32(GD(0x101F3328)); ok(n, 0x14) && guard++ < 8192; n = ld32(n + 8)) {  // g_fopAcTg_Queue
        const uint32_t a = ld32(n + 0xC);
        if (!ok(a, 0x3AC)) continue;
        ++actors, ++live[ld16(a + 8)];
        if (int(int8_t(ld8(a + 0x326))) == room) ++here;
    }
    unsigned bg = 0, lights = 0;
    for (unsigned i = 0; i < 256; ++i) bg += ld32(play + 0x12A0 + i * 0x14 + 4) & 1;
    for (unsigned i = 0; i < 200; ++i) lights += ld32(GD(0x10475A68) + 0x470 + i * 4) != 0;
    const double now = cpu_ms();
    fprintf(g_out, "win step=%llu stage=%s room=%d actors=%u in_room=%u at=%u tg=%u co=%u all=%u bg=%u lights=%u exec_ms=%.3f draw_ms=%.3f thread_ms=%.3f wall_ms=%.3f\n",
            (unsigned long long)interp::logic_steps(), stage, room, actors, here, g_at, g_tg, g_co, g_all, bg, lights, g_exec / double(steps),
            g_draw / double(std::max<uint64_t>(passes, 1)), (now - g_thread) / double(steps),
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_wall).count() / double(steps));
    std::set<uint32_t> seen;
    auto heap = [&](const char* what, uint32_t h) {
        for (unsigned up = 0; up < 6 && ok(h, 0x28) && seen.insert(h).second; ++up, h = ld32(h + 0x24)) {
            const uint32_t name = ld32(h + 0x10);
            fprintf(g_out, "heap %s%.*s:%.24s %08X free=%u size=%u\n", what, int(up), "^^^^^^", ok(name & ~3u) || (name >= 0x10000000u && name < 0x50000000u) ? (const char*)mem::ptr(name) : "?",
                    h, guest_heap::free_size(c, h, call), guest_heap::size(c, h, call));
        }
    };
    heap("game0", call(c, GC(0x025E2F64), {0}));
    heap("game1", call(c, GC(0x025E2F64), {1}));
    heap("archive", call(c, GC(0x025E3268), {}));
    heap("zelda", call(c, GC(0x025EE048), {}));
    for (uint32_t slot : {0u, 4u}) {  // dRes_control_c: one of the two words is the control, the other its disposer
        const uint32_t control = ld32(GD(0x101F4F28) + slot);
        if (!ok(control, 0x2130) || !ok(ld32(control + 0x2040), 0x28)) continue;
        const char* names[] = {"res", "obj_parent", "stage_parent", "obj", "stage"};
        for (unsigned i = 0; i < 5; ++i) heap(names[i], ld32(control + 0x203C + i * 4));
        break;
    }
    for (const auto& [p, n] : live) {
        const Cost& k = g_cost[p];
        fprintf(g_out, "prof %u n=%u exec_us=%.1f draw_us=%.1f\n", p, n, k.exec * 1e3 / double(steps), k.draw * 1e3 / double(std::max<uint64_t>(passes, 1)));
    }
    fflush(g_out);
    g_cost.clear();
    g_exec = g_draw = 0, g_at = g_tg = g_co = g_all = 0, g_thread = cpu_ms(), g_wall = std::chrono::steady_clock::now();
}
}  // namespace
bool on() { return g_out != nullptr; }

Scope::Scope(Cpu* cpu, uint32_t proc, bool is_draw) : c(cpu), process(proc), active(on()), draw(is_draw) {
    if (!active) return;
    if (g_stack.empty() && !draw && !interp::hold_pass()) {
        const uint64_t step = interp::logic_steps(), pass = game_hooks::pass();
        if (!g_first_step || step < g_first_step) g_first_step = step, g_first_pass = pass, g_thread = cpu_ms(), g_wall = std::chrono::steady_clock::now();
        if (step >= g_first_step + kWindow) report(c, step - g_first_step, pass - g_first_pass), g_first_step = step, g_first_pass = pass;
    }
    g_stack.push_back({cpu_ms(), 0});
}
Scope::~Scope() {
    if (!active || g_stack.empty()) return;
    const double all = cpu_ms() - g_stack.back().start, own = all - g_stack.back().children;
    g_stack.pop_back();
    if (!g_stack.empty()) g_stack.back().children += all;
    if (g_stack.empty()) (draw ? g_draw : g_exec) += all;
    Cost& k = g_cost[ok(process, 0xF4) ? ld16(process + 8) : 0xFFFFu];
    (draw ? k.draw : k.exec) += own;
    if (!draw) {  // the colliders set so far in this step (cCcS::Move in the scene's draw empties the tables)
        const uint32_t cc = GD(0x1046F0B0) + GI(0x4EA4);  // mCcS (0x26A4) mObjAtCount
        g_at = std::max(g_at, ld32(cc)), g_tg = std::max(g_tg, ld32(cc + 4)), g_co = std::max(g_co, ld32(cc + 8)), g_all = std::max(g_all, ld32(cc + 12));
    }
}
}  // namespace room_load_trace
