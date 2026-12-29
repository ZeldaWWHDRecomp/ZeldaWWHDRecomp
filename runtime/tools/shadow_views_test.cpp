// cheapib's shadow prepass bookkeeping (runtime/src/cheapib/shadow_views.h, issue #745): a replayed in-between paints
// pass 2 again only for layers painted in its step whose view moved; a repaint is noted with the new view, so the
// next in-between with the same view does nothing; drawShadowPass's choice of view.
#include "cheapib/shadow_views.h"
#include <cassert>
#include <cstdio>
#include <map>

using namespace cheapib::shadow;

static View view(float tx) {
    View v{};
    v[0] = 0x3F800000u;  // 1.0f
    uint32_t bits;
    memcpy(&bits, &tx, 4);
    v[3] = bits;
    return v;
}

int main() {
    // drawShadowPass's view
    assert(layer_view(0x3B000000, 0xC0, 0x47000000, 0x104A2098) == 0x3B000084);
    assert(layer_view(0x3B000000, 0x1C0, 0, 0x104A2098) == 0x3B000084);
    assert(layer_view(0x3B000000, 0x40, 0x47000000, 0x104A2098) == 0x47000000);
    assert(layer_view(0x3B000000, 0x80, 0, 0x104A2098) == 0x104A2098);

    Views v;
    std::map<uint32_t, View> now;
    auto of = [&](uint32_t layer) { return now.at(layer); };
    const uint32_t tv = 0x3B5A3B9C, drc = 0x3B700000;

    // nothing painted yet: nothing to do
    assert(v.plan(10, of).empty() && v.passes == 1);

    // the logic pass of step 10 paints both layers
    now[tv] = view(1.0f);
    now[drc] = view(5.0f);
    v.note(tv, 10, now[tv]);
    v.note(drc, 10, now[drc]);
    assert(v.size() == 2 && v.noted == 2);

    // an in-between whose camera did not move: no repaint
    auto todo = v.plan(10, of);
    assert(todo.empty() && v.same == 2);

    // the TV camera moved: only the TV layer is painted again
    now[tv] = view(1.5f);
    todo = v.plan(10, of);
    assert(todo.size() == 1 && todo[0] == tv);
    // the repaint (through the hook) notes the new view; the same view again needs nothing
    v.note(tv, 10, now[tv]);
    assert(v.plan(10, of).empty());
    assert(v.get(tv)->view == view(1.5f) && v.get(tv)->step == 10);

    // a layer last painted in an earlier step is not touched (its lists are not the replayed ones)
    v.note(drc, 9, now[drc]);
    now[drc] = view(6.0f);
    v.reset_counters();
    todo = v.plan(10, of);
    assert(todo.empty() && v.stale == 1 && v.same == 1);

    // the next logic step paints again: both in play
    v.note(tv, 11, now[tv]);
    v.note(drc, 11, now[drc]);
    now[tv] = view(2.0f);
    now[drc] = view(7.0f);
    todo = v.plan(11, of);
    assert(todo.size() == 2);

    // a full table is reset rather than grown
    for (uint32_t k = 0; k < Views::kMaxLayers + 3; k++) v.note(0x40000000 + 0x100 * k, 12, view(0.0f));
    assert(v.size() <= Views::kMaxLayers);

    printf("shadow_views: ok\n");
    return 0;
}
