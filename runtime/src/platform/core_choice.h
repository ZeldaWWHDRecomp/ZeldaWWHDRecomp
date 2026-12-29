// SPDX-License-Identifier: MPL-2.0
// Android: "Keep off the fastest cores" (Settings > Graphics, off by default, #810). Without it the game, render and
// record threads are kept ON the fastest cores (perf_hint.cpp), and as a new thread inherits the cores of the thread
// that started it, so are most of the threads they start. With it the whole game keeps off them: the three frame
// threads run on the performance cores below the fastest ones, every other thread on any core but the fastest.
//
// Here the rules, without any system call, so core_choice_test checks them on every computer; core_choice.cpp
// reads the cores from the kernel and moves the threads.
//
// Which cores are the fastest comes from the kernel's cpu_capacity (how much work a core does at its highest clock,
// 1024 for the fastest) and, where it isn't there or says the same for every core, from cpuinfo_max_freq. Cores with
// the same figures are one group; the fastest group is left free. What is left must be able to carry the game: the
// slowest group counts as small cores unless it does at least kPerformanceShare of the fastest group's work. A
// Snapdragon 8 Elite (2 fastest + 6 at about 80 %) has no small cores, a Snapdragon 720G (2 + 6 at about a third) has
// nothing else. The clock alone can't tell those two apart (the slower ones run at about 80 % of the fastest ones' clock
// on both), so with the clock only, the slowest group counts as performance cores from kPerformanceKHz on, above the
// clocks of phones' small cores.
//
// Idea from the Nycolazs Android fork (Nycolazs/WindWakerHD-Android-Plus, MPL-2.0), its "CPU cores" option's
// "Performance cores"; own implementation.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace core_choice {
using Mask = uint64_t;  // a bit per core; phones have at most 10

struct Core {
    long capacity = 0;  // cpu_capacity, 0: not readable
    long max_khz = 0;   // cpuinfo_max_freq, 0: not readable (also while the core is offline)
};

enum class State {
    kUsable,
    kUnreadable,  // some core's figures can't be read: none is guessed, as it could be the fastest
    kOneKind,     // all cores are equally fast
    kOnlySmall,   // fewer than two performance cores besides the fastest ones
};

struct Layout {
    State state = State::kUnreadable;
    Mask fastest = 0;  // left free
    Mask frame = 0;    // game, render and record threads
    Mask rest = 0;     // every other thread: all cores but the fastest
    Mask all = 0;
    bool usable() const { return state == State::kUsable; }
};

constexpr double kPerformanceShare = 0.6;
constexpr long kPerformanceKHz = 2'500'000;
constexpr int kFrameCores = 2;  // at least, as perf_hint.cpp's fastest_cores: one core for all three threads is too few

inline int count(Mask m) {
    int n = 0;
    for (; m; m &= m - 1) n++;
    return n;
}

inline Layout layout(const std::vector<Core>& cores) {
    Layout l;
    if (cores.empty() || cores.size() > 64) return l;
    auto all_have = [&](long Core::* f) { return std::all_of(cores.begin(), cores.end(), [&](const Core& c) { return c.*f > 0; }); };
    auto all_same = [&](long Core::* f) { return std::all_of(cores.begin(), cores.end(), [&](const Core& c) { return c.*f == cores[0].*f; }); };
    const bool capacity = all_have(&Core::capacity) && !all_same(&Core::capacity);
    if (!capacity && !all_have(&Core::max_khz)) return l;
    const auto speed = capacity ? &Core::capacity : &Core::max_khz;
    long best = 0, slowest = cores[0].*speed;
    for (const Core& c : cores) best = std::max(best, c.*speed), slowest = std::min(slowest, c.*speed);
    const bool small = capacity ? slowest < best * kPerformanceShare : slowest < kPerformanceKHz;
    for (size_t i = 0; i < cores.size(); i++) {
        const Mask bit = Mask(1) << i;
        const long v = cores[i].*speed;
        l.all |= bit;
        if (v == best) l.fastest |= bit;
        else if (v != slowest || !small) l.frame |= bit;
    }
    l.rest = l.all & ~l.fastest;
    l.state = !l.rest ? State::kOneKind : count(l.frame) < kFrameCores ? State::kOnlySmall : State::kUsable;
    return l;
}

// The cores a thread should have while the option is on; `now` (what it has) when they are fine. `pinned` is the set
// perf_hint.cpp keeps the frame threads on without the option.
//   Frame threads: the performance cores, or fewer of them if the system allows fewer.
//   Others: what they have without the fastest cores. A thread with exactly a frame thread's cores inherited them,
//   it didn't choose them: it gets all cores but the fastest.
inline Mask wanted(const Layout& l, bool frame_thread, Mask now, Mask pinned) {
    if (!l.usable()) return now;
    if (frame_thread) return now && !(now & ~l.frame) ? now : l.frame;
    if (now == pinned || now == l.frame || !(now & ~l.fastest)) return l.rest;
    return now & ~l.fastest;
}

// "0-5", "2,4-6"; "none" for no core
inline std::string names(Mask m) {
    std::string s;
    for (int i = 0; i < 64; i++) {
        if (!(m >> i & 1)) continue;
        int end = i;
        while (end < 63 && (m >> (end + 1) & 1)) end++;
        if (!s.empty()) s += ',';
        s += std::to_string(i);
        if (end > i) s += '-' + std::to_string(end);
        i = end;
    }
    return s.empty() ? "none" : s;
}

// the line under the setting
inline std::string status(const Layout& l, bool on) {
    switch (l.state) {
        case State::kUsable: {
            const int n = count(l.fastest);
            return (on ? "On: the game keeps off the " : "This device: leaves the ") + std::string(n == 1 ? "fastest core" : "fastest cores") + " (" +
                   names(l.fastest) + ")" + (on ? " and runs" : " free and runs the game") + " on cores " + names(l.frame) + ".";
        }
        case State::kOneKind: return "Does nothing here: all cores of this device are equally fast.";
        case State::kOnlySmall: return "Not available here: besides its fastest cores this device has only small ones, too slow for the game.";
        default: return "Not available here: the system doesn't say how fast the cores are.";
    }
}

// core_choice.cpp, Android only (nothing calls them elsewhere)
bool env_override();       // WWHD_AVOID_FASTEST_CORES=0/1 wins over the saved setting
bool chosen();
void choose(bool on);      // applies at once, from any thread; on a device where it can't, it is only remembered
std::string device_status(bool& available);  // the line under the setting; available: whether it can do anything here
void frame_thread(bool add);  // the calling thread starts (after perf_hint.cpp placed it) or stops making frames
}  // namespace core_choice
