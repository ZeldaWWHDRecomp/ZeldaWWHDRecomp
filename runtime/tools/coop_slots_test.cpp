// SPDX-License-Identifier: MPL-2.0
// Which strangers get the free player numbers (mods/coop_slots.h), without the game: the nearest ones by tier and
// distance whatever order they were told in; a holder keeps its number unless another is clearly nearer and it has
// held it a while; nearly equal distances never swap.
#include "mods/coop_slots.h"

#include <algorithm>
#include <cstdio>
#include <random>
#include <set>

using namespace mods::coop::slots;

static int g_fail = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c), g_fail++; \
    } while (0)

static std::set<uint16_t> picked(const std::vector<Candidate>& all, size_t n) {
    const auto v = pick(all, n);
    const std::set<uint16_t> s(v.begin(), v.end());
    CHECK(s.size() == v.size());  // (no one twice)
    return s;
}
using Ids = std::set<uint16_t>;

int main() {
    // told of far first, near later: the near ones get the numbers
    std::vector<Candidate> c;
    for (uint16_t i = 1; i <= 60; i++) c.push_back({i, i <= 48 ? kMid : kFar, 6000.f + i});
    for (uint16_t i = 101; i <= 108; i++) c.push_back({i, kNear, 300.f});
    Ids s = picked(c, 31);
    CHECK(s.size() == 31);
    for (uint16_t i = 101; i <= 108; i++) CHECK(s.count(i));
    for (uint16_t i = 1; i <= 23; i++) CHECK(s.count(i));  // (then the nearest of the rest)
    // ... also when the far ones hold every number already
    for (int i = 0; i < 31; i++) c[(size_t)i].held = true, c[(size_t)i].held_ms = kHoldMs;
    s = picked(c, 31);
    for (uint16_t i = 101; i <= 108; i++) CHECK(s.count(i));
    // ... but not before the holders had their time
    for (int i = 0; i < 31; i++) c[(size_t)i].held_ms = kHoldMs - 1;
    s = picked(c, 31);
    for (uint16_t i = 101; i <= 108; i++) CHECK(!s.count(i));
    // a little nearer does not displace, clearly nearer does
    c = {{1, kNear, 500.f, true, kHoldMs}, {2, kNear, 460.f}};
    CHECK(picked(c, 1) == Ids{1});
    c[1].dist = 300.f;
    CHECK(picked(c, 1) == Ids{2});
    c = {{1, kNear, 60.f, true, kHoldMs}, {2, kNear, 20.f}};  // (within the margin)
    CHECK(picked(c, 1) == Ids{1});
    // a better tier displaces at any distance; a worse one never
    c = {{1, kMid, 100.f, true, kHoldMs}, {2, kNear, 2000.f}};
    CHECK(picked(c, 1) == Ids{2});
    c = {{1, kNear, 2000.f, true, kHoldMs}, {2, kMid, 100.f}};
    CHECK(picked(c, 1) == Ids{1});
    // the worst holder is the one displaced
    c = {{1, kNear, 900.f, true, kHoldMs}, {2, kNear, 100.f, true, kHoldMs}, {3, kNear, 200.f}};
    CHECK(picked(c, 2) == (Ids{2, 3}));
    // fewer numbers than holders (a party grew): the nearest holders stay
    c = {{1, kNear, 900.f, true, 0}, {2, kNear, 100.f, true, 0}, {3, kNear, 500.f, true, 0}};
    CHECK(picked(c, 2) == (Ids{2, 3}));
    CHECK(picked(c, 0).empty());
    CHECK(picked({}, 31).empty());
    // a crowd at nearly one distance, jittering: after the first pick nothing changes
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> d(540.f, 560.f);
    c.clear();
    for (uint16_t i = 1; i <= 100; i++) c.push_back({i, kNear, d(rng)});
    const Ids first = picked(c, 31);
    int changes = 0;
    for (int round = 0; round < 200; round++) {
        for (Candidate& x : c) x.dist = d(rng), x.held = first.count(x.sid), x.held_ms = kHoldMs;
        changes += picked(c, 31) != first;
    }
    CHECK(changes == 0);
    // random: always full, no one twice, and no unpicked one clearly nearer than a picked one that was not held
    for (int round = 0; round < 2000; round++) {
        c.clear();
        const size_t n = rng() % 80, free = rng() % 40;
        for (uint16_t i = 1; i <= n; i++) {
            const bool held = rng() % 3 == 0;
            c.push_back({i, uint8_t(rng() % 4), float(rng() % 3000), held, held ? uint32_t(rng() % 4000) : 0});
        }
        const Ids p = picked(c, free);
        CHECK(p.size() == std::min(n, free));
        for (const Candidate& a : c)
            for (const Candidate& b : c)
                if (!p.count(a.sid) && p.count(b.sid) && !b.held) CHECK(!better(a, b));
    }
    if (g_fail) return fprintf(stderr, "%d failed\n", g_fail), 1;
    puts("coop_slots_test: ok");
    return 0;
}
