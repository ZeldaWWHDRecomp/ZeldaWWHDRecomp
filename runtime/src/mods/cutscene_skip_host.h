// SPDX-License-Identifier: MPL-2.0
// Skipping cutscenes: what the runtime calls (cutscene_skip.cpp; the rules are cutscene_skip.h).
#pragma once
#include <atomic>
namespace input { struct PadState; }
namespace mods {
bool cutscene_skip();  // the option (Settings > Mods)
void set_cutscene_skip(bool on);
bool cutscene_skipping();  // game thread
// game thread, each pad read: the hold on +, and what the game gets while a skip runs
void cutscene_skip_pad(input::PadState& p, bool repeat);
// game thread, start of each shown frame, and before each extra step of it
void cutscene_skip_frame();
bool cutscene_skip_more_steps();
// a step of a skip that nothing paints is running (any thread)
inline std::atomic<bool> g_unpainted_step{false};
inline bool unpainted_step() { return g_unpainted_step.load(std::memory_order_relaxed); }
inline void set_unpainted_step(bool on) { g_unpainted_step.store(on, std::memory_order_relaxed); }
// what the overlay shows (any thread)
struct CutsceneSkipView {
    bool skipping = false, hint = false;
    double since_begin = -1;  // seconds since the skip began; -1 before the first and long after the last
    double since_end = -1;    // seconds since it ended; -1 while it runs
    unsigned scene_seconds = 0;  // of the scene, run so far
    float hold = 0;           // 0..1
    const char* notice = "";  // why the last skip stopped early
};
CutsceneSkipView cutscene_skip_view();
}  // namespace mods
