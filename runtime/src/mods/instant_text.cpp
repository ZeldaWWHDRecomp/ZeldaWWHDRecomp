// SPDX-License-Identifier: MPL-2.0
// Instant text (Gameplay mods, off by default): message boxes show their whole text at once, as the TWWHD
// Randomizer's "Instant text boxes", but switched while playing and without changing any game file.
// No pauses in texts (its own switch, off by default): the waits written into the texts are left out.
// Off, neither reads nor writes anything of the game's.
//
// From GreenNaugahyde/ZeldaWWHDRecompAndroid db65d60 (MPL-2.0), mods/instant_text.cpp; reworked to need no hooks
// of its own (the game code stays as devel generates it).
//
// Instant text: every message window (talk, item get / event, scroll, sequence, message only) shows the message
// manager's (*0x101F4B5C) +0x14, its message text work (HdMsgText, d/hd_msg_text.h in the decompilation). Its byte
// +0x696 is the draw type: 0 types letter by letter, 1 shows the text at once (the game sets it from the message's
// attribute, or from the text's own instant on / off tags 025FB148 / 025FB15C). Every logic step, before and after
// the processes execute, the byte is set to 1 while a message runs (the play's message status, +0x5BB2, is not 0),
// so the typing step (026014C8 and its readers 025FAA80, 026017A4) sees it; a new message clears it (hdMsgText init)
// and the next step sets it again. That alone is not enough: a text's own "instant off" tag (0E 0001 0001 0000,
// e.g. after the first line of every item-get message) clears the byte again in the middle of laying out the box,
// and the rest types letter by letter. So those tags become "instant on" in the message files (below). The fork set
// the byte at the typing step's instruction 026014F4 (after every character); the randomizer's B-skip reads and its
// arrow-wait patches need instruction hooks and are not part of this (docs/settings-page.md).
//
// No pauses in texts: the wait code 0E 0001 0006 0002 <frames> gets 0 frames in every message file (MSBT) in
// memory (msbt_waits.h). The box is laid out from the file's text on each frame, so this also acts on a message
// already on screen. The files (both switches) are found by a scan of MEM2 for "MsgStdBn" on a thread of its own
// (about a second on a Mac) when a switch goes on (or the game starts with it), and when a new message starts and
// the last scan is at least kRescanSeconds ago (a new place loads its message files). The game's values are kept
// and written back when the switch goes off (where the file still holds what the scan made there).
// (Until #753 both waited for the manager's +0x94C to read 1, which is only the talk window: item-get, event and
// scroll messages kept typing, and the files were first scanned at a talk.)
// WWHD_INSTANT_TEXT_LOG=1 logs each message seen and how far it is typed after 1, 2, 4 ... 64 steps.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "cutscene_skip_host.h"
#include "guest_addr.h"
#include "mods.h"
#include "msbt_waits.h"
#include "../runtime.h"

namespace mods {
namespace {
bool env_on(const char* n) {
    const char* e = std::getenv(n);
    return e && std::atoi(e) != 0;
}
std::atomic<bool> g_instant{env_on("WWHD_MOD_INSTANT_TEXT")};
std::atomic<bool> g_no_pauses{env_on("WWHD_MOD_NO_TEXT_PAUSES")};
const bool kLog = env_on("WWHD_INSTANT_TEXT_LOG");

constexpr uint32_t kMessage = 0x14;        // its message text work (HdMsgText)
constexpr uint32_t kWindow = 0x94C;        // which window shows it (the log only)
constexpr uint32_t kDrawType = 0x696;      // HdMsgText: 0 letter by letter, 1 at once
constexpr int64_t kRescanSeconds = 20;

std::atomic<bool> g_scanning{false};
std::atomic<int64_t> g_last_scan{-1000000};  // steady seconds
std::atomic<bool> g_found{false};              // the last scan found message files (not yet at the game's start)
std::mutex g_mu;
std::unordered_map<uint32_t, msbt::Saved> g_patched;  // file address -> what changed there and the game's values

int64_t now_s() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool guest_ptr(uint32_t a) { return a >= mem::kMem2Start && a < mem::kMem2End; }

// the next "MsgStdBn" in [p, end), or null: memchr for its first letter, then the rest (memmem isn't on Windows)
const uint8_t* find_magic(const uint8_t* p, const uint8_t* end) {
    while (size_t(end - p) >= sizeof msbt::kMagic) {
        p = static_cast<const uint8_t*>(std::memchr(p, msbt::kMagic[0], size_t(end - p) - sizeof msbt::kMagic + 1));
        if (!p) return nullptr;
        if (!std::memcmp(p, msbt::kMagic, sizeof msbt::kMagic)) return p;
        ++p;
    }
    return nullptr;
}
// what the switches that are on change in the message files
uint8_t kinds() {
    return uint8_t((g_no_pauses.load(std::memory_order_relaxed) ? msbt::kWaits : 0) |
                   (g_instant.load(std::memory_order_relaxed) ? msbt::kInstantOff : 0));
}
void scan() {
    const auto t0 = std::chrono::steady_clock::now();
    int files = 0, changed = 0;
    {
        std::lock_guard<std::mutex> l(g_mu);
        const uint32_t lo = mem::kMem2Start, hi = mem::kMem2End;
        uint8_t* base = mem::ptr(lo);
        const size_t len = hi - lo;
        const uint8_t* p = base;
        while (kinds()) {
            p = find_magic(p, base + len);
            if (!p) break;
            const uint32_t a = lo + uint32_t(p - base);
            p += 8;
            if (a & 3) continue;
            uint8_t* file = mem::ptr(a);
            const size_t avail = hi - a;
            if (!msbt::file_size(file, avail)) continue;
            files++;
            msbt::Saved& saved = g_patched[a];
            changed += msbt::patch(file, avail, saved, kinds());
        }
    }
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    g_found = files > 0;
    LOG("[mods] texts: %d message files, %d waits set to 0 / instant-off tags made instant-on (%lld ms)", files,
        changed, ms);
}

// the game's values back for what a switch that went off changed
void restore(uint8_t kinds) {
    std::lock_guard<std::mutex> l(g_mu);
    int n = 0;
    for (auto it = g_patched.begin(); it != g_patched.end();) {
        n += msbt::restore(mem::ptr(it->first), mem::kMem2End - it->first, it->second, kinds);
        it = it->second.empty() ? g_patched.erase(it) : std::next(it);
    }
    if (n) LOG("[mods] texts: %d %s back", n, kinds == msbt::kWaits ? "waits" : "instant-off tags");
}

void start_scan() {
    if (g_scanning.exchange(true)) return;
    g_last_scan = now_s();
    std::thread([] {
        if (kinds()) scan();
        g_scanning = false;
    }).detach();
}

// a switch changed: on, the files are patched at the next step; off, its changes go back
void switch_changed(bool on, uint8_t kind) {
    if (on) {
        g_last_scan = -1000000;
        return;
    }
    std::thread([kind] {
        while (g_scanning.load()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        restore(kind);
    }).detach();
}
}  // namespace

bool instant_text() { return g_instant.load(std::memory_order_relaxed); }
void set_instant_text(bool on) {
    if (g_instant.exchange(on) == on) return;
    LOG("[mods] instant text %s", on ? "on" : "off");
    switch_changed(on, msbt::kInstantOff);
}
bool no_text_pauses() { return g_no_pauses.load(std::memory_order_relaxed); }
void set_no_text_pauses(bool on) {
    if (g_no_pauses.exchange(on) == on) return;
    LOG("[mods] no pauses in texts %s", on ? "on" : "off");
    switch_changed(on, msbt::kWaits);
}

// interp.cpp's fpcEx_Handler hook, before and after the processes' execute (full logic passes only)
void instant_text_step() {
    const bool instant = instant_text(), pauses = no_text_pauses();
    const bool at_once = instant || cutscene_skipping();
    if (!at_once && !pauses && !kLog) return;  // (the log also reports an unchanged game)
    const uint32_t manager = ld32(GD(0x101F4B5C));  // the message manager (hdMsgManager_l)
    if (!guest_ptr(manager)) return;
    // a switch went on (or the game started with it): the message files now, not at the next message's start, so
    // that message (often the first item-get or talk) is changed as well
    // (a scan that found no files yet, at the game's start, is tried again every 2 s)
    if ((instant || pauses) && !g_scanning.load(std::memory_order_relaxed)) {
        const int64_t last = g_last_scan.load(std::memory_order_relaxed);
        if (last < 0 || (!g_found.load(std::memory_order_relaxed) && now_s() - last >= 2)) start_scan();
    }
    // a message runs: the play's message status (dComIfGp +0x5BB2, fopMsgM_getStatus) is not 0. Every message
    // window (talk, item get / event, scroll, sequence, message only) shows the manager's +0x14; the manager's
    // +0x94C is only which window (0 event / item get, 1 talk, ...: d_mesg_routing.h), not whether one runs.
    if (!ld8(GD(0x1046F0B0) + GI(0x5BB2))) return;
    const uint32_t msg = manager + kMessage;
    if (kLog) {  // each message: its number, then the characters laid out after 1, 2, 4, ... 64 steps
        static uint32_t last = ~0u, steps = 0;
        static bool second = false;  // (called twice a step)
        const uint32_t number = ld32(msg + 0x11C);  // HdMsgText::mMessageNumber
        if (number != last) {
            last = number, steps = 0, second = false;
            LOG("[instant-text] message %u starts: window %u, draw type %u", number, ld32(manager + kWindow),
                ld8(msg + kDrawType));
        }
        if ((second = !second) && ++steps <= 64 && !(steps & (steps - 1)))
            LOG("[instant-text] message %u after %u steps: %u characters, typed up to %u, draw type %u", number, steps,
                ld32(msg + 0x63C), ld32(msg + 0x654), ld8(msg + kDrawType));  // HdMsgText mCharacterIndex, mLayoutLimit
    }
    if (at_once && ld8(msg + kDrawType) != 1) st8(msg + kDrawType, 1);
    // a new message (not every step of a long talk) may come from files loaded since the last scan
    static uint32_t scanned_for = ~0u;
    const uint32_t number = ld32(msg + 0x11C);
    if ((instant || pauses) && number != scanned_for && !g_scanning.load(std::memory_order_relaxed) &&
        now_s() - g_last_scan.load(std::memory_order_relaxed) >= kRescanSeconds) {
        scanned_for = number;
        start_scan();
    }
}

}  // namespace mods
