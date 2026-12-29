// SPDX-License-Identifier: MPL-2.0
// Online co-op: what the pose's wire form (coop_pose_wire.cpp) and the game side (coop_pose.cpp) share. No game here,
// so the decoder of another player's poses is tested and fuzzed (runtime/tools/coop_fuzz_test.cpp).
#pragma once
#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "coop_pose.h"

namespace mods::coop {

using M34 = std::array<float, 12>;  // a 3x4 matrix, rows (rotation | translation)
inline void mul(const float* a, const float* b, float* o) {
    float r[12];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + (j == 3 ? a[i * 4 + 3] : 0);
    memcpy(o, r, sizeof r);
}
inline void rot_t(const float* a, float* o) {  // the rotation part transposed (its inverse), no translation
    const float r[12] = {a[0], a[4], a[8], 0, a[1], a[5], a[9], 0, a[2], a[6], a[10], 0};
    memcpy(o, r, sizeof r);
}

struct Bone {
    std::string key;  // the name, lower case
    int parent;
    M34 local{}, rest{};
    bool hang = false;
    float tip[3] = {};  // hang: towards the chain's end, in the bone's own frame
};
// the skeleton of Link's model k if it has `joints` joints, else nullptr (coop_pose.cpp; the tests' own)
const std::vector<Bone>* skel_for(uint8_t k, size_t joints);

}  // namespace mods::coop
