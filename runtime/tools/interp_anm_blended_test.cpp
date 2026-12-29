// Frame interpolation's list of blended material animators (runtime/src/interp_anm_blended.h): the
// settle before the next logic step gets what was drawn since the last one, and nothing once a step
// ran without a settle (interpolation paused: the animators may be freed meanwhile, #1112).
#include "interp_anm_blended.h"
#include <cassert>
#include <cstdio>

int main() {
    interp::AnmBlended b;
    assert(b.empty() && b.take(0).empty());
    // drawn blended after step 5, settled before step 6
    b.push(0x48133784, 5);
    b.push(0x4528CF3C, 5);
    auto l = b.take(5);
    assert(l.size() == 2 && l[0] == 0x48133784 && l[1] == 0x4528CF3C && b.empty());
    assert(b.take(5).empty());  // (taken once)
    // drawn after step 7, then interpolation paused: steps 8..20 run without a settle; resumed before 21
    b.push(0x48133784, 7);
    assert(!b.empty());
    assert(b.take(20).empty() && b.empty());  // dropped, never handed to the settle
    // a list left over from step 7 is replaced by the first push of a later step
    b.push(0x11111110, 7);
    b.push(0x22222220, 30);
    l = b.take(30);
    assert(l.size() == 1 && l[0] == 0x22222220);
    // a save state load / fast forward clears it
    b.push(0x33333330, 31);
    b.clear();
    assert(b.empty() && b.take(31).empty());
    // capped at kMax per step
    for (size_t i = 0; i < interp::AnmBlended::kMax + 10; i++) b.push(0x40000000 + 4 * uint32_t(i), 40);
    assert(b.take(40).size() == interp::AnmBlended::kMax);
    std::puts("interp_anm_blended_test: all ok");
    return 0;
}
