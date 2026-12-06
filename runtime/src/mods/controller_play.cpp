// SPDX-License-Identifier: MPL-2.0
// Controls that depend on whether Link plays (P6 of the controls plan; idea from the GreenNaugahyde
// Android fork, reimplemented):
//   - pad_play_rules: Menu confirm / Menu back outside play (issue #858, input_map::MenuGate);
//     L and d-pad down by the game's state (input_map::play_buttons): in play an
//     input that jumps (Jump anywhere or the moon jump on) presses no L unless "L turns the GamePad
//     page" is on, and an input shared by a game button and L or d-pad down presses only one of them;
//   - Zoom while holding (issue #688, camera_zoom_hold.h): with Look up and down, whether the zoom button is held
//     (camera.cpp asks camera_zoom_held), and on L its press held back in play until it is let go (a tap turns
//     the GamePad page then, a zoom does not);
//   - the on-screen Jump and Moon jump buttons (context_buttons.h jump_buttons): which show, and
//     their presses (input::set_touch_virtual), for android/.../TouchControls.java.
// Both read the PlayContext (play_context.h), which this file therefore always wants.
#include <atomic>
#include <cstdlib>
#include <mutex>

#include "camera_zoom_hold.h"
#include "context_buttons.h"
#include "mods.h"
#include "play_context.h"
#include "../input.h"
#include "../input_map.h"
#include "../runtime.h"

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace mods {
namespace {
void want_context() {
    static const bool wanted = (play_context_want(true), true);
    (void)wanted;
}
std::atomic<bool> g_zoom_held{false}, g_zoom_used{false};
}  // namespace

bool camera_zoom_held() { return g_zoom_held.load(std::memory_order_relaxed); }
void camera_zoom_used() { g_zoom_used.store(true, std::memory_order_relaxed); }

void pad_play_rules(input::PadState& p) {
    want_context();
    static std::mutex mu;
    static input_map::Mapping m;
    static uint32_t gen = 0;
    const bool in_play = play_context().has(playctx::kInPlay);
    std::lock_guard<std::mutex> lk(mu);  // VPAD and KPAD reads may come from two guest threads
    if (const uint32_t g = input_map::generation(); g != gen) {
        m = input_map::current();
        gen = g;
    }
    // Menu confirm / Menu back (issue #858): outside play the menus' A and B come from their own inputs
    // (input_map::menu_buttons); a button held across the change between the two is held back until let go
    {
        static input_map::MenuGate gate;
        input_map::set_menu_context(!in_play);  // the button pictures follow the menu bindings outside play
        const uint32_t was = p.buttons;
        p.buttons = gate.apply(p, in_play);
        if (trace_on() && p.buttons != was) trace("menu buttons: %04X -> %04X (%s)", was, p.buttons, in_play ? "in play" : "menus");
        p.menu_on = p.menu_off = 0;
    }
    const uint32_t before = p.buttons;
    // the virtual inputs that act: Jump while Jump anywhere is on, the moon jump while its cheat is on, the
    // slow walk always (issue #626)
    const uint32_t acting = (jump_anywhere() ? p.virt & input::kVirtJump : 0) |
                            (infinite(kMoonJump) ? p.virt & input::kVirtMoonJump : 0) | (p.virt & input::kVirtSlowWalk);
    p.buttons = input_map::play_buttons(m, p.buttons, in_play, acting);
    // Zoom while holding (issue #688): the VPAD and KPAD reads see the same host input in a step, so one state
    {
        static camera_zoom_hold::State zoom;
        const bool look = camera_stick_pitch();
        const bool was = zoom.held;
        p.buttons = camera_zoom_hold::filter(zoom, camera_zoom_hold(), look, in_play, before, p.buttons, p.ry,
                                             g_zoom_used.exchange(false, std::memory_order_relaxed), step());
        g_zoom_held.store(zoom.held, std::memory_order_relaxed);
        if (zoom.held != was && trace_on()) trace("zoom hold: %s", zoom.held ? "held (the stick zooms)" : "let go");
        if (trace_on() && (p.buttons & ~before & input::kL)) trace("zoom hold: L tap to the game (no zoom while held)");
    }
    // debug: WWHD_PLAY_RULES_LOG=1 logs each change of what the rules hold back
    static const bool log = getenv("WWHD_PLAY_RULES_LOG") != nullptr;
    static uint32_t last = 0;
    if (log && (before & ~p.buttons) != last) {
        last = before & ~p.buttons;
        LOG("[controls] %s: held back %04X of %04X", in_play ? "in play" : "not in play", last, before);
    }
}

uint32_t jump_touch_buttons() {
    want_context();
    if (context_touch_aim_latched()) return 0;  // aim-only: an item is held out by a tap
    return ctxbtn::jump_buttons(play_context(), jump_anywhere(), infinite(kMoonJump));
}
}  // namespace mods

#ifdef __ANDROID__
// which of the on-screen Jump (1) and Moon jump (2) buttons show now (polled with nativeTouchState)
extern "C" JNIEXPORT jint JNICALL Java_org_wwhdrecomp_wwhd_TouchControls_nativeJumpButtons(JNIEnv*, jclass) {
    return (jint)mods::jump_touch_buttons();
}
// the on-screen Jump / Moon jump buttons held (input::kVirt* bits): they never press a game button
extern "C" JNIEXPORT void JNICALL Java_org_wwhdrecomp_wwhd_TouchControls_nativeSetVirtual(JNIEnv*, jclass, jint bits) {
    input::set_touch_virtual(uint32_t(bits) & (input::kVirtJump | input::kVirtMoonJump));
}
#endif
