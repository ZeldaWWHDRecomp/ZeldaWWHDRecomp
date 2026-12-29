#pragma once
// A demo's models from the game's archives ("model": {"archive", "file"}, the game's demo model actor daDemo00) share
// their model data (J3DModelData) with the game's own actors of that archive. An NPC sets joint callbacks on that
// shared data when it is created (Ho Ho's da_Npc_Ah_nodeCallBack turns his head and back), and they read the NPC
// from the model's user area: the demo's model has none, so its first calc crashed the game (null + 0x3B4). While
// such a demo plays, the callbacks of its models' data are taken off (the NPC of the archive, if there is one, then
// stops turning his head for the demo) and they are put back once the demo's actors are gone.
//
// J3DModelData: joint count +4, joints +8 (0x1C each, the callback at +8). `Memory` gives load32 / store32.
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace demo_model_joints {
inline constexpr uint32_t kJointCount = 4, kJoints = 8, kJointStride = 0x1C, kCallback = 8, kMaxJoints = 1024;

struct Taken {
    uint32_t at = 0, callback = 0;  // the joint's callback word and what it held
    bool operator==(const Taken&) const = default;
};

// Takes the joint callbacks off one model data; each taken one is remembered once (the first value seen).
template <class Memory>
unsigned quiet(Memory& m, uint32_t data, std::vector<Taken>& taken) {
    if (!data) return 0;
    const uint32_t count = m.load32(data + kJointCount), joints = m.load32(data + kJoints);
    if (!joints || count > kMaxJoints) return 0;
    unsigned n = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t at = joints + i * kJointStride + kCallback, callback = m.load32(at);
        if (!callback) continue;
        if (std::none_of(taken.begin(), taken.end(), [&](const Taken& t) { return t.at == at; })) taken.push_back({at, callback});
        m.store32(at, 0);
        ++n;
    }
    return n;
}
// Puts them back (where nothing else was set meanwhile) and forgets them.
template <class Memory>
void restore(Memory& m, std::vector<Taken>& taken) {
    for (const auto& t : taken)
        if (!m.load32(t.at)) m.store32(t.at, t.callback);
    taken.clear();
}
}  // namespace demo_model_joints
