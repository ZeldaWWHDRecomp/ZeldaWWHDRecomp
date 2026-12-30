// SPDX-License-Identifier: MPL-2.0
// The Tingle Bottle without Miiverse (issue #859): see tingle_bottle.h.
#include "mods/tingle_bottle.h"

#include <chrono>

#include "guest_addr.h"
#ifndef __ANDROID__
#include "mods/bottles.h"
#endif
#include "mods/packages.h"
#include "mods/play_context.h"
#include "runtime.h"

// The builds whose hook list has 023EF7CC and 0203C118 call these hooks; without it nothing calls them.
extern "C" __attribute__((weak)) void f_023EF7CC_orig(Cpu*) { fatal("tingle_bottle: checkNewItemChange 023EF7CC is not hooked in this build"); }
extern "C" __attribute__((weak)) void f_02036474_orig(Cpu*) { fatal("tingle_bottle: the JPEG decode request 02036474 is not hooked in this build"); }
extern "C" __attribute__((weak)) void f_0203C118_orig(Cpu*) { fatal("tingle_bottle: OpMgr post 0203C118 is not hooked in this build"); }

namespace {
bool miiverse_available() {
#ifdef __ANDROID__
    return false;
#else
    return mods::bottles::active();
#endif
}
const uint32_t kGameInfo = GD(0x1046F0B0);       // g_dComIfG_gameInfo
const uint32_t kSelectItem = kGameInfo + GI(0x5BBB);  // play.mSelectItem[5]: the item on each button
const uint32_t kEventRunning = kGameInfo + GI(0x5292);  // the event manager's "an event runs" byte
const uint32_t kSeStartSystem = GC(0x025E1988);  // mDoAud_seStartSystem(id)
}  // namespace

namespace {
// the notice (and, for an item use, the game's "can't use it" sound), once per use: a held button or a second press
// while it shows adds none. In the Picto Box's menu that sound would cut the music: the notice alone there.
void say_why(Cpu* c, bool sound, bool album) {
    using namespace mods::tingle_bottle;
    static bool shown;
    static uint64_t last;
    const uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!notice_due(now, last, shown)) return;
    if (sound) {
        Cpu call = *c;
        guest_call(&call, kSeStartSystem, {kRefuseSound});
    }
    mods::packages::post_toast(kLine, true, album);  // the middle of the screen: the press did nothing else
    if (!shown) LOG("[tingle-bottle] a Tingle Bottle letter without Miiverse: refused");
    shown = true, last = now;
}
}  // namespace

// daPy_lk_c::checkNewItemChange(this, btn): the Tingle Bottle is refused before its Miiverse event is ordered.
// Returns 1 as the game does when it can't order that event (the press is used, Link does nothing).
extern "C" void hook_023EF7CC(Cpu* c) {
    using namespace mods::tingle_bottle;
    const uint32_t button = c->r[4] & 0xFF;
    if (!refuse(button, button < kButtons ? ld8(kSelectItem + button) : 0, ld8(kEventRunning) != 0,
                miiverse_available()))
        return f_023EF7CC_orig(c);
    say_why(c, true, false);
    c->r[3] = 1;
}

// The Miiverse operation manager's post (OpMgr, USA 0203C118): a Tingle Bottle letter sent from the Picto Box's
// pictographs (the menu's send, 026C6A78) comes here without the item use above. The game goes on as before (the
// post is made and never gets an answer); the notice says why nothing is sent.
extern "C" void hook_0203C118(Cpu* c) {
    if (!miiverse_available()) {
        static const bool wanted = (mods::play_context_want(true), true);  // the notice goes when the album closes
        (void)wanted;
        say_why(c, false, true);
    }
    f_0203C118_orig(c);
}

// The game's JPEG decoder thread, asked to decode a picture (0 while it is busy). The Miiverse thread storing a
// received bottle (OliveOperationMgr) asks and then busy-waits: the decoder has the higher
// priority and on the console runs at once, on the same core. The port's scheduler does not switch there, so the
// wait would never end; this thread gives up the core until the picture is done. Other callers are unchanged.
extern "C" void hook_02036474(Cpu* c) {
    const uint32_t manager = c->r[3];
#ifdef __ANDROID__
    const bool bottle = false;
#else
    const bool bottle = mods::bottles::on_download_thread();  // (not by c->lr: decompiled callers don't set it)
#endif
    f_02036474_orig(c);
    if (!bottle) return;
    const auto nap = [] { threads::park_sleep_until(std::chrono::steady_clock::now() + std::chrono::milliseconds(1)); };
    if (!c->r[3]) return nap();  // busy: the game asks again
    for (int i = 0; i < 5000 && !ld8(manager + 0x18); i++) nap();  // done (OperationJpegJob +0x18)
}
