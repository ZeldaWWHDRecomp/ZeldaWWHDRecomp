// SPDX-License-Identifier: MPL-2.0
// Which strangers get the player numbers the party leaves free (coop_net_server.cpp's remap). The server tells of far
// more players than a game shows (near, mid and far tiers), in no useful order: the numbers go to the nearest ones, by
// the tier first and then the distance, and a holder keeps its number until another one is clearly nearer.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mods::coop::slots {

constexpr uint8_t kNear = 0, kMid = 1, kUnknown = 2, kFar = 3;  // (unknown: told of, no pose yet)
// a holder is displaced by one of its own tier only when that one is this much nearer (a fraction of the holder's
// distance, and at least kMargin units), and only after it held the number this long
constexpr float kNearer = 0.8f, kMargin = 50.f;
constexpr uint32_t kHoldMs = 2000;

struct Candidate {
    uint16_t sid = 0;
    uint8_t rank = kUnknown;
    float dist = 0;
    bool held = false;     // has a number now
    uint32_t held_ms = 0;  // ... since this long
};

inline bool better(const Candidate& a, const Candidate& b) {
    if (a.rank != b.rank) return a.rank < b.rank;
    if (a.dist != b.dist) return a.dist < b.dist;
    return a.sid < b.sid;
}

// the `free` candidates that get a number (in no particular order); every sid at most once in `all`
inline std::vector<uint16_t> pick(std::vector<Candidate> all, size_t free) {
    std::sort(all.begin(), all.end(), better);
    std::vector<Candidate> in, out;  // both best first
    for (const Candidate& c : all) (c.held ? in : out).push_back(c);
    while (in.size() > free) out.insert(std::upper_bound(out.begin(), out.end(), in.back(), better), in.back()), in.pop_back();
    size_t next = 0;
    while (in.size() < free && next < out.size()) in.insert(std::upper_bound(in.begin(), in.end(), out[next], better), out[next]), ++next;
    // the worst holders give way to clearly nearer ones
    size_t worst = in.size();
    for (; next < out.size() && worst > 0; ++next) {
        const Candidate& c = out[next];
        size_t i = worst;
        while (i > 0) {
            const Candidate& h = in[i - 1];
            const bool clearly = c.rank < h.rank || (c.rank == h.rank && c.dist < h.dist * kNearer && c.dist < h.dist - kMargin);
            if (clearly && (!h.held || h.held_ms >= kHoldMs)) break;
            --i;
        }
        if (!i) continue;
        in[i - 1] = c;
        in[i - 1].held = false;  // (a newcomer: not displaced again in this round, being among the best left)
        worst = i - 1;
    }
    std::vector<uint16_t> ids;
    for (const Candidate& c : in) ids.push_back(c.sid);
    return ids;
}

}  // namespace mods::coop::slots
