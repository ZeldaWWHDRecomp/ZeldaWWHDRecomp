// SPDX-License-Identifier: MPL-2.0
// Android's "Keep off the fastest cores" (platform/core_choice.h, core_mover.h): which cores are left free on the core
// layouts of real phones, and what happens to the game's threads, on a simulated system.
// The clocks are the chips' published ones; the capacities are worked out from the capacity-dmips-mhz of the Linux
// kernel's or the maker's device tree where there is one, otherwise rounded assumptions of the right size. No phone
// was read for them.
#include "platform/core_mover.h"

#include <cassert>
#include <cstdio>

using namespace core_choice;

static std::vector<Core> chip(std::initializer_list<std::pair<int, Core>> groups) {
    std::vector<Core> r;
    for (const auto& [n, core] : groups) r.insert(r.end(), size_t(n), core);
    return r;
}
static std::vector<Core> without(std::vector<Core> c, long Core::* field) {
    for (Core& core : c) core.*field = 0;
    return c;
}
static void expect(const char* name, const std::vector<Core>& cores, State state, const char* fastest, const char* frame) {
    const Layout l = layout(cores);
    std::printf("%-44s fastest %-6s frame %-6s %s\n", name, names(l.fastest).c_str(), names(l.frame).c_str(), status(l, true).c_str());
    assert(l.state == state);
    if (state != State::kUsable) return;
    assert(names(l.fastest) == fastest && names(l.frame) == frame);
    assert(!(l.fastest & l.rest) && (l.fastest | l.rest) == l.all && !(l.frame & ~l.rest) && count(l.frame) >= 2);
}

static const std::vector<Core> elite = chip({{6, {791, 3532800}}, {2, {1024, 4320000}}});
static const std::vector<Core> gen3 = chip({{2, {301, 2265600}}, {3, {740, 2956800}}, {2, {789, 3148800}}, {1, {1024, 3302400}}});
static const std::vector<Core> sd720g = chip({{6, {320, 1804800}}, {2, {1024, 2323200}}});

static void layouts() {
    const State ok = State::kUsable;
    // two fastest + six performance cores, no small ones (the phone of #810)
    expect("Snapdragon 8 Elite", elite, ok, "6-7", "0-5");
    expect("Snapdragon 8 Elite, clocks only", without(elite, &Core::capacity), ok, "6-7", "0-5");
    expect("Snapdragon 8 Elite, no clocks", without(elite, &Core::max_khz), ok, "6-7", "0-5");
    expect("Snapdragon 8 Elite, all capacities 1024", chip({{6, {1024, 3532800}}, {2, {1024, 4320000}}}), ok, "6-7", "0-5");
    // one fastest core, performance cores in one or two steps, small cores
    expect("Snapdragon 8 Gen 3", gen3, ok, "7", "2-6");
    expect("Snapdragon 8 Gen 3, clocks only", without(gen3, &Core::capacity), ok, "7", "2-6");
    expect("Snapdragon 8 Gen 2", chip({{3, {270, 2016000}}, {4, {810, 2803200}}, {1, {1024, 3187200}}}), ok, "7", "3-6");
    expect("Snapdragon 865", chip({{4, {277, 1804800}}, {3, {871, 2419200}}, {1, {1024, 2841600}}}), ok, "7", "4-6");
    // the middle cores have less than kPerformanceShare, but aren't the smallest (4 + 2 + 2)
    expect("Tensor G1", chip({{4, {160, 1803000}}, {2, {498, 2253000}}, {2, {1024, 2802000}}}), ok, "6-7", "4-5");
    // no small cores, the slowest group is a middle one
    expect("Dimensity 9300", chip({{4, {470, 2000000}}, {3, {880, 2850000}}, {1, {1024, 3250000}}}), ok, "7", "4-6");
    // the fastest first in the numbering
    expect("fastest cores first", chip({{2, {1024, 4320000}}, {6, {791, 3532800}}}), ok, "0-1", "2-7");
    // a big and a small group: nothing is left for the game without the big one
    expect("Snapdragon 720G", sd720g, State::kOnlySmall, "", "");
    expect("Snapdragon 720G, clocks only", without(sd720g, &Core::capacity), State::kOnlySmall, "", "");
    expect("Snapdragon 845 (4 + 4)", chip({{4, {385, 1766400}}, {4, {1024, 2803200}}}), State::kOnlySmall, "", "");
    expect("one performance core left", chip({{6, {300, 2000000}}, {1, {800, 2800000}}, {1, {1024, 3200000}}}), State::kOnlySmall, "", "");
    // nothing to choose
    expect("eight equal cores", chip({{8, {1024, 2000000}}}), State::kOneKind, "", "");
    expect("two equal groups (4 + 4)", chip({{4, {1024, 3000000}}, {4, {1024, 3000000}}}), State::kOneKind, "", "");
    // unreadable: all of it, or one core (offline) that might be the fastest
    expect("unreadable", chip({{8, {}}}), State::kUnreadable, "", "");
    expect("no cores", {}, State::kUnreadable, "", "");
    auto offline = without(gen3, &Core::capacity);
    offline[7].max_khz = 0;
    expect("fastest core offline, clocks only", offline, State::kUnreadable, "", "");
    offline = gen3;
    offline[7].max_khz = 0;  // cpu_capacity stays readable
    expect("fastest core offline, capacities", offline, ok, "7", "2-6");
    offline = gen3;
    offline[7].capacity = 0;  // falls back to the clocks, never mixes the two
    expect("one capacity missing", offline, ok, "7", "2-6");
}

static void rules() {
    const Layout l = layout(gen3);
    const Mask pinned = 0b11100000;  // 8 Gen 3 without the option: the fastest core and the next step
    assert(wanted(l, true, pinned, pinned) == l.frame);
    assert(wanted(l, true, l.all, pinned) == l.frame);
    assert(wanted(l, true, l.frame, pinned) == l.frame);
    assert(wanted(l, true, 0b00001100, pinned) == 0b00001100);   // the system allows fewer: left alone
    assert(wanted(l, true, 0b00001111, pinned) == l.frame);      // small cores among them
    assert(wanted(l, false, pinned, pinned) == l.rest);          // inherited from the game thread
    assert(wanted(l, false, l.frame, pinned) == l.rest);         // inherited since the option is on
    assert(wanted(l, false, l.all, pinned) == l.rest);
    assert(wanted(l, false, 0b00000011, pinned) == 0b00000011);  // a thread kept on the small cores stays there
    assert(wanted(l, false, 0b10000000, pinned) == l.rest);      // only the fastest core
    const Layout none = layout(sd720g);
    for (Mask m : {Mask(0xC0), Mask(0xFF), Mask(0x3F)}) assert(wanted(none, true, m, 0xC0) == m && wanted(none, false, m, 0xC0) == m);
    assert(names(0) == "none" && names(0b1) == "0" && names(0b1011) == "0-1,3" && names(~Mask(0)) == "0-63");
}

// threads with their cores; a new thread inherits its starter's, as on Linux
struct Simulated {
    std::map<int, Mask> cores;
    Mask allowed = ~Mask(0);  // the system's cpuset
    int refuse = 0;           // errno for every change
    std::vector<int> threads() const {
        std::vector<int> r;
        for (const auto& [t, m] : cores) r.push_back(t);
        return r;
    }
    Mask cores_of(int t) const { return cores.count(t) ? cores.at(t) & allowed : 0; }
    int give_cores(int t, Mask m) {
        if (refuse) return refuse;
        if (!cores.count(t)) return ESRCH;
        if (!(m & allowed)) return EINVAL;
        cores[t] = m;
        return 0;
    }
    void start(int t, int by) { cores[t] = cores.at(by); }
};

enum { kUi = 1, kGame = 10, kRender, kRecord, kAudio, kCompile, kSmall, kLate };
static Mover<Simulated> running(const std::vector<Core>& cores, Mask pinned) {
    Mover<Simulated> m;
    m.layout = layout(cores);
    m.pinned = pinned;
    m.sys.cores[kUi] = m.layout.all;
    m.sys.cores[kGame] = pinned;      // perf_hint.cpp
    m.sys.start(kRender, kGame);
    m.sys.start(kRecord, kRender);
    m.sys.start(kAudio, kGame);       // these inherit the fastest cores today
    m.sys.start(kCompile, kRender);
    m.sys.cores[kSmall] = 0b11;       // some library's thread with cores of its own
    m.frame_threads = {kGame, kRender, kRecord};
    return m;
}

static void threads_move_and_return() {
    for (const auto& [cores, pinned] : {std::pair{elite, Mask(0xC0)}, std::pair{gen3, Mask(0xE0)}}) {
        Mover m = running(cores, pinned);
        const auto start = m.sys.cores;
        auto r = m.sweep();
        assert(r.frame_moved == 3 && r.others_moved == 3 && !r.refused && r.frame_now == m.layout.frame);
        for (const auto& [t, c] : m.sys.cores) assert(!(c & m.layout.fastest));
        assert(m.sys.cores[kGame] == m.layout.frame && m.sys.cores[kAudio] == m.layout.rest && m.sys.cores[kSmall] == 0b11);
        // nothing to do the next time
        r = m.sweep();
        assert(!r.frame_moved && !r.others_moved);
        // a thread started later inherits the game thread's cores and gets all but the fastest
        m.sys.start(kLate, kGame);
        m.sweep();
        assert(m.sys.cores[kLate] == m.layout.rest);
        // the system gives everything back when the game returns to the foreground
        for (auto& [t, c] : m.sys.cores) c = m.layout.all;
        r = m.sweep();
        assert(r.frame_moved == 3 && r.frame_now == m.layout.frame);
        m.sys.cores[kSmall] = 0b11;
        // off: exactly as before; the late thread gets every core
        assert(m.restore() == 0);
        assert(m.sys.cores[kLate] == m.layout.all);
        m.sys.cores.erase(kLate);
        for (const auto& [t, c] : start) if (t != kSmall) assert(m.sys.cores[t] == c);
        assert(m.before.empty());
        // and on again
        assert(m.sweep().frame_moved == 3);
    }
}

static void background_and_refusal() {
    Mover m = running(gen3, 0xE0);
    const auto start = m.sys.cores;
    // in the background the system allows the small cores only: refused, and done later
    m.sys.allowed = 0b11;
    auto r = m.sweep();
    assert(r.refused == 0 && r.frame_moved == 0);  // (masks with none of the allowed cores read as none)
    for (auto& [t, c] : m.sys.cores) c = m.layout.all;
    r = m.sweep();
    assert(r.refused == 3 && r.error == EINVAL);
    m.sys.allowed = ~Mask(0);
    r = m.sweep();
    assert(!r.refused && r.frame_now == m.layout.frame);
    // a system that lets nobody choose: nothing changes, and it is reported
    m = running(gen3, 0xE0);
    m.sys.refuse = EPERM;
    r = m.sweep();
    assert(r.refused == 3 && r.error == EPERM && m.sys.cores == start && m.before.empty());
    m.restore();
    assert(m.sys.cores == start);
    // a thread that ended is forgotten (its number may come back for another one)
    m = running(gen3, 0xE0);
    m.sweep();
    assert(m.before.count(kAudio));
    m.sys.cores.erase(kAudio);
    m.sweep();
    assert(!m.before.count(kAudio));
}

int main() {
    layouts();
    rules();
    threads_move_and_return();
    background_and_refusal();
    std::puts("core choice: ok");
}
