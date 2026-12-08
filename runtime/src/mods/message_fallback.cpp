// SPDX-License-Identifier: MPL-2.0
// A stand-in line for a message the game's text doesn't have (issue #740). Why and how: message_fallback.h.
#include "mods/message_fallback.h"

#include <cstdlib>
#include <cstring>
#include <set>

#include "guest_addr.h"
#include "runtime.h"

// The weak stand-ins only link a build whose hooks file leaves the hooks out (tools/recomp/hooks_message_fallback.txt);
// there nothing calls hook_025F50E8 / hook_0273A2E8.
extern "C" __attribute__((weak)) void f_025F50E8_orig(Cpu*) { fatal("message_fallback: getMessage 025F50E8 is not hooked in this build"); }
extern "C" __attribute__((weak)) void f_0273A2E8_orig(Cpu*) { fatal("message_fallback: MSBT text 0273A2E8 is not hooked in this build"); }

namespace mods::message_fallback {
namespace {
const uint32_t kGetText = GC(0x0273A2E8);           // MSBT: text of a label index (msbt, index)
const uint32_t kTextLengthReturn = GC(0x0273A340);  // its call in the MSBT text length (the label check)
const uint32_t kSafeStringVt = GD(0x100E0AE4);      // sead::SafeString's vtable
// the lookup's result (hdMsgResMgr getMessage's out): +8 the message set (0: not found), +0x118 the label index
constexpr uint32_t kOutSet = 0x8, kOutLabelIndex = 0x118;
constexpr uint32_t kBufferBytes = 0x200, kLabelAt = 0x180;  // our host-only guest buffer: the text, then the label

bool enabled() {
    static const bool on = [] {
        const char* e = getenv("WWHD_MESSAGE_FALLBACK");
        return !e || atoi(e) != 0;
    }();
    return on;
}
uint32_t g_buffer = 0;  // host_alloc'd (not part of save states: a loaded state never points at stale text)
struct StandIn {
    bool armed = false;
    uint32_t msbt = 0, index = 0;  // the stand-in's entry while it is shown
    std::string label;             // the stand-in's label
} g_stand_in;
std::set<std::string> g_logged;

std::string cstr(uint32_t p, size_t max = 64) {
    std::string s;
    for (size_t i = 0; p && i < max; ++i) {
        const char ch = char(ld8(p + uint32_t(i)));
        if (!ch) break;
        s += ch;
    }
    return s;
}
}  // namespace
}  // namespace mods::message_fallback

// getMessage(manager, out, set name, label): a numeric label no set has gets a stand-in message
extern "C" void hook_025F50E8(Cpu* c) {
    using namespace mods::message_fallback;
    const uint32_t manager = c->r[3], out = c->r[4], name = c->r[5], label = c->r[6], lr = c->lr;
    f_025F50E8_orig(c);
    if (!enabled() || !out) return;
    static const bool trace = getenv("WWHD_MESSAGE_FALLBACK_LOG") != nullptr;
    if (trace) LOG("[msgfb] getMessage %s set %08X idx %u lr %08X armed %d", label ? cstr(ld32(label)).c_str() : "-", ld32(out + kOutSet), ld32(out + kOutLabelIndex), lr, g_stand_in.armed);
    const std::string wanted = label ? cstr(ld32(label)) : std::string();
    if (ld32(out + kOutSet)) {
        // Another message: the stand-in's own text again. The window looks the stand-in up again by the label the
        // lookup gave it, and layout texts come and go meanwhile; those keep the stand-in line. Another numeric
        // label (the next message) ends it. (A real Green Rupee message right after a missing one, with no other
        // message between, would show the stand-in line too: rare, and only text.)
        if (g_stand_in.armed && numeric(wanted) && wanted != g_stand_in.label) g_stand_in.armed = false;
        return;
    }
    if (!numeric(wanted)) return;  // a layout text's label: the game also asks for ones that don't exist
    if (!g_buffer) g_buffer = mem::host_alloc(kBufferBytes, 16);
    const uint32_t key = g_buffer + kLabelAt;  // our label: sead::SafeString {text, vtable}, then the text
    for (const char* stand_in : kStandIns) {
        const size_t n = strlen(stand_in);
        for (size_t i = 0; i <= n; i++) st8(key + 0x10 + uint32_t(i), i < n ? uint8_t(stand_in[i]) : 0);
        st32(key, key + 0x10), st32(key + 4, kSafeStringVt);
        Cpu again = *c;
        again.r[3] = manager, again.r[4] = out, again.r[5] = name, again.r[6] = key, again.lr = lr;
        f_025F50E8_orig(&again);
        const uint32_t set = ld32(out + kOutSet);
        if (!set) continue;
        const uint32_t msbt = ld32(set), index = ld32(out + kOutLabelIndex);
        // the stand-in's own text, for its leading codes (getText while not armed: the game's text)
        g_stand_in.armed = false;
        const uint32_t original = guest_call(c, kGetText, {msbt, index});
        std::vector<uint8_t> head;
        for (uint32_t i = 0; original && i < kPrefixRoom; i++) head.push_back(ld8(original + i));
        const std::vector<uint8_t> line = text(head);
        for (size_t i = 0; i < line.size() && i < kLabelAt; i++) st8(g_buffer + uint32_t(i), line[i]);
        g_stand_in = {true, msbt, index, stand_in};
        if (g_logged.size() < 256 && g_logged.insert(wanted).second)
            LOG("[text] message %s is missing from the game's text (a text mod's or seed's pack without it?): "
                "showing a stand-in line (with %s's box) so the event goes on (#740; lookup from %08X)",
                wanted.c_str(), stand_in, lr);
        return;
    }
    if (g_logged.size() < 256 && g_logged.insert(wanted).second)
        LOG("[text] message %s is missing from the game's text, and no stand-in message is there either (lookup from %08X)",
            wanted.c_str(), lr);
}

// text(msbt, index): the stand-in line while the stand-in is shown. The message manager's check that a label has
// text (setWithLabel -> text length) keeps the game's text.
extern "C" void hook_0273A2E8(Cpu* c) {
    using namespace mods::message_fallback;
    static const bool trace = getenv("WWHD_MESSAGE_FALLBACK_LOG") != nullptr;
    if (trace && g_stand_in.armed) LOG("[msgfb] getText %08X %u lr %08X (stand-in %08X %u)", c->r[3], c->r[4], c->lr, g_stand_in.msbt, g_stand_in.index);
    if (g_stand_in.armed && c->lr != kTextLengthReturn && c->r[3] == g_stand_in.msbt && c->r[4] == g_stand_in.index) {
        c->r[3] = g_buffer;
        return;
    }
    f_0273A2E8_orig(c);
}
