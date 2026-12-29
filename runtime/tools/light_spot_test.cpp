// SPDX-License-Identifier: MPL-2.0
// light_spot::make: a mod's lens, spot and radius as the game's directed light of the Forsaken Fortress's searchlight
// (its apex 154 m behind the lens on the beam, a cone narrow enough to light a disc of the radius at the spot)
#include "mods/light_spot.h"
#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    using namespace light_spot;
    Spot s;
    // a lamp 30 m up, its spot 40 m away on the ground, a 4 m disc, warm white
    assert(make({0, 3000, 0}, {0, 0, 4000}, 400, 0xFFF0C8, s));
    const float len = 5000;  // 3-4-5
    assert(std::fabs(s.direction[1] + 0.6f) < 1e-5f && std::fabs(s.direction[2] - 0.8f) < 1e-5f && s.direction[0] == 0);
    // the apex on the beam's line, kBehind before the lens
    assert(std::fabs(s.apex[1] - (3000 + 0.6f * kBehind)) < 0.05f && std::fabs(s.apex[2] + 0.8f * kBehind) < 0.05f);
    // the cone's half angle gives the radius at the spot; it reaches past the spot
    assert(std::fabs(std::tan(s.inner) * (kBehind + len) - 400) < 0.05f && std::fabs(s.outer - (len + kBehind + kBeyond)) < 0.05f);
    assert(std::fabs(s.color[0] - 1) < 1e-6f && std::fabs(s.color[1] - 240 / 255.f) < 1e-6f && std::fabs(s.color[2] - 200 / 255.f) < 1e-6f && s.color[3] == 1);
    // the fortress's own spot (its width 0.0198 at about 50 m) is about 4 m across in radius: the same kind of number
    assert(std::fabs(std::tan(0.0198f) * (kBehind + 5000) - 404) < 5);
    // refused: the lens on the spot, too far, a radius out of range, not numbers
    Spot no;
    assert(!make({0, 0, 0}, {0, 0.5f, 0}, 400, 0, no) && !make({0, 0, 0}, {0, 0, 31000}, 400, 0, no));
    assert(!make({0, 3000, 0}, {0, 0, 4000}, 10, 0, no) && !make({0, 3000, 0}, {0, 0, 4000}, 6000, 0, no) && !make({0, NAN, 0}, {0, 0, 4000}, 400, 0, no));
    // the strength scales the light's colour (the game's light colour is in floats: above 1 lights more); 0.1..4
    Spot bright;
    assert(make({0, 3000, 0}, {0, 0, 4000}, 400, 0xFFF0C8, bright, 2.f) && std::fabs(bright.color[0] - 2) < 1e-6f &&
           std::fabs(bright.color[1] - 2 * 240 / 255.f) < 1e-5f && bright.color[3] == 1 && bright.inner == s.inner);
    assert(!make({0, 3000, 0}, {0, 0, 4000}, 400, 0, bright, 5.f) && !make({0, 3000, 0}, {0, 0, 4000}, 400, 0, bright, 0.05f) &&
           !make({0, 3000, 0}, {0, 0, 4000}, 400, 0, bright, NAN));
    std::puts("light_spot_test: ok");
    return 0;
}
