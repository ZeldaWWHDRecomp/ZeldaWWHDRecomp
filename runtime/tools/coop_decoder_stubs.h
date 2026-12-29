// SPDX-License-Identifier: MPL-2.0
// What the game-side decoders of another player's data need of the port, for coop_guard_test and coop_fuzz_test.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "mods/coop_pose_wire.h"

namespace mods { void trace(const char*, ...) {} }
namespace interp {
bool mtx_to_quat(const float*, float* s, float* q) {
    s[0] = s[1] = s[2] = 1, q[0] = 1, q[1] = q[2] = q[3] = 0;
    return true;
}
}
namespace mods::coop {
// model 0 has a ten joint skeleton (a chain), so the local-joint form is decoded too
const std::vector<Bone>* skel_for(uint8_t k, size_t joints) {
    static const std::vector<Bone> sk = [] {
        std::vector<Bone> v(10);
        for (int i = 0; i < 10; i++) {
            v[i].parent = i - 1;
            v[i].local = {1, 0, 0, 1, 0, 1, 0, 2, 0, 0, 1, 3};
        }
        return v;
    }();
    return k == 0 && joints == sk.size() ? &sk : nullptr;
}
}
