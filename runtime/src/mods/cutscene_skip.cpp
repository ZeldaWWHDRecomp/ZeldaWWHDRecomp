// SPDX-License-Identifier: MPL-2.0
// Skip a cutscene (cutscene_skip.h, docs/cutscene-skip.md): the game side. While a skip runs, interp.cpp runs as many
// extra full logic steps per shown frame as fit (more_steps), the game's clock runs along with them (fast_forward.h
// fast_forward_skip: audio silent, no display wait), and the overlay covers the picture.
#include "cutscene_skip.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>

#include "cutscene_skip_host.h"
#include "fast_forward.h"
#include "guest_addr.h"
#include "mods.h"
#include "../game_clock.h"
#include "../input.h"
#include "../interp.h"
#include "../overlay/overlay.h"
#include "../runtime.h"

static_assert(mods::cutskip::kBtnA == input::kA && mods::cutskip::kBtnSkip == input::kPlus);

namespace mods {
namespace {
using namespace cutskip;
using clk = std::chrono::steady_clock;

std::atomic<bool> g_enabled{[] {
    const char* e = std::getenv("WWHD_MOD_CUTSCENE_SKIP");
    return e && *e && *e != '0';
}()};
// logic steps run per shown frame: as many as fit in this time
constexpr auto kFrameBudget = std::chrono::milliseconds(60);
constexpr double kStepSeconds = 1.0 / 30;

Machine g_machine;                      // game thread
clk::time_point g_frame_start;
unsigned g_frame_steps = 0;
uint64_t g_begin_step = 0;
clk::time_point g_begin_time;
std::mutex g_view_mu;
CutsceneSkipView g_view;
clk::time_point g_view_begin, g_view_end;  // (max: a skip runs)

double seconds() { return std::chrono::duration<double>(clk::now().time_since_epoch()).count(); }

// Changes whenever the event moves on: the playing event, each of its staffs' cut and timer, the demo's frame, the
// message shown. dEvent_manager_c is at gameInfo + 0x52C4 (decomp d_event_manager.h), l_demo at 101D5FE4 (d_demo.cpp).
uint64_t progress() {
    const uint32_t info = GD(0x1046F0B0), manager = info + 0x52C4;
    uint64_t h = 1469598103934665603ull;
    const auto add = [&](uint32_t v) { h = (h ^ v) * 1099511628211ull; };
    const auto object = [](uint32_t p) { return p >= mem::kMem2Start && p < mem::kMem2End; };
    const uint32_t event = ld32(manager + 0x53C), staffs = ld32(manager + 0x8);
    add(event);
    if (object(event) && object(staffs)) {
        const uint32_t n = ld32(event + 0x7C);
        for (uint32_t i = 0; i < n && i < 20; i++) {
            const uint32_t staff = staffs + ld32(event + 0x2C + 4 * i) * 0x50;
            if (!object(staff)) break;
            add(ld32(staff + 0x38));
            add(ld16(staff + 0x42));
        }
    }
    add(ld32(GD(0x101D5FE4) + 0x24));
    add(ld8(info + GI(0x5BB2)));
    add(ld8(info + GI(0x5BD2)));
    add(ld32(info + GI(0x5C30)));
    return h;
}

void publish(double now) {
    CutsceneSkipView v;
    v.skipping = g_machine.skipping();
    v.hint = g_machine.hint(now);
    v.hold = g_machine.hold(now);
    if (g_machine.notice(now)) v.notice = stop_text(g_machine.stop());
    v.scene_seconds = unsigned(double(step() - g_begin_step) * kStepSeconds);
    std::lock_guard<std::mutex> lk(g_view_mu);
    g_view = v;
    if (v.skipping) g_view_end = clk::time_point::max();
    else if (g_view_end == clk::time_point::max()) g_view_end = clk::now();
    g_view_begin = g_begin_time;
}
}  // namespace

bool cutscene_skip() { return g_enabled.load(); }
void set_cutscene_skip(bool on) {
    g_enabled = on;
    if (!on) fast_forward_skip(0);
}
bool cutscene_skipping() { return g_machine.skipping(); }

CutsceneSkipView cutscene_skip_view() {
    std::lock_guard<std::mutex> lk(g_view_mu);
    CutsceneSkipView v = g_view;
    const auto now = clk::now();
    const auto since = [&](clk::time_point t) { return std::chrono::duration<double>(now - t).count(); };
    if (g_view_begin == clk::time_point{}) return v;
    if (!v.skipping && since(g_view_end) > 1) return v;
    v.since_begin = since(g_view_begin);
    if (!v.skipping) v.since_end = since(g_view_end);
    return v;
}

void cutscene_skip_pad(input::PadState& p, bool repeat) {
    const bool was = g_machine.skipping();
    static bool wanted = false;  // the play context is read only while the option is on or a skip ends
    if (const bool want = cutscene_skip() || was; want != wanted) wanted = want, play_context_want(want);
    if (was && !fast_forward_skipping()) g_machine.cancel();  // a state was loaded, the focus went, the option is off
    const double now = seconds();
    static uint32_t press = 0;
    if (!repeat && (cutscene_skip() || was)) {
        In in;
        in.now = now;
        in.step = step();
        in.progress = progress();
        in.held = (p.buttons & kBtnSkip) != 0;
        in.blocked = overlay::blocks_input();
        press = g_machine.frame(play_context(), in);
    }
    if (g_machine.skipping()) {
        p = input::PadState{};
        p.buttons = press;
    } else if (g_machine.takes_button()) {
        p.buttons &= ~kBtnSkip;
    }
    if (g_machine.skipping() != was) {
        if (!was) {
            fast_forward_skip(2);
            g_frame_start = clk::now(), g_frame_steps = 0;
            g_begin_step = step();
            g_begin_time = clk::now();
            LOG("[skip] cutscene skip starts (step %llu)", (unsigned long long)g_begin_step);
        } else {
            const auto steps = step() - g_begin_step;
            LOG("[skip] cutscene skip ends (step %llu): %s; %llu steps in %.2f s", (unsigned long long)step(),
                g_machine.stop() == Stop::kDone ? "in play" : g_machine.stop() == Stop::kCancelled ? "cancelled" : stop_text(g_machine.stop()),
                (unsigned long long)steps, std::chrono::duration<double>(clk::now() - g_begin_time).count());
            fast_forward_skip(0);
        }
    }
    publish(now);
}

void cutscene_skip_frame() {
    if (!g_machine.skipping()) return;
    // the clock covers what the last shown frame ran, so sounds and streams end when the steps expect it; a little
    // more, as the game's own frame wait would otherwise hold it at the rate it has
    const auto now = clk::now();
    const double host = std::chrono::duration<double>(now - g_frame_start).count();
    const double rate = host > 0 ? 1.25 * (g_frame_steps + 1) * kStepSeconds / host : 2;
    fast_forward_skip_rate(unsigned(std::ceil(std::clamp(rate, 2.0, double(game_clock::kMaxRate)))));
    g_frame_start = now;
    g_frame_steps = 0;
}

bool cutscene_skip_more_steps() {
    // a press of A is one plain frame, so what it opens never sees it held
    if (!g_machine.skipping() || g_machine.pressing()) return false;
    const uint32_t info = GD(0x1046F0B0);
    if (!ld32(info + GI(kPlayer))) return false;  // a stage loads: its steps only wait for the loader and audio threads
    // the event is over and no stage change follows: the player's first steps are shown ones
    if (!ld8(info + GI(kEventMode)) && !ld8(info + GI(kNextStageEnable))) return false;
    if (!g_machine.may_run_unpainted(play_context(), step())) return false;
    if (g_frame_steps && clk::now() - g_frame_start >= kFrameBudget) return false;
    g_frame_steps++;
    return true;
}
}  // namespace mods
