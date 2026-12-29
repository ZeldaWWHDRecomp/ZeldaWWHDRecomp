// demo_model_joints.h: a demo model's data shared with an NPC (Ho Ho's head and back callbacks) has its joint
// callbacks taken off while the demo plays and put back afterwards.
#include "mods/demo_model_joints.h"
#include <cassert>
#include <cstdio>
#include <map>

struct Memory {
    std::map<uint32_t, uint32_t> words;
    uint32_t load32(uint32_t a) { return words.count(a) ? words[a] : 0; }
    void store32(uint32_t a, uint32_t v) { words[a] = v; }
};

int main() {
    using namespace demo_model_joints;
    Memory m;
    const uint32_t data = 0x10000000, joints = 0x10001000, nodeCallBack = 0x021E4E8C;
    m.store32(data + kJointCount, 19);
    m.store32(data + kJoints, joints);
    const uint32_t head = joints + 3 * kJointStride + kCallback, backbone = joints + 1 * kJointStride + kCallback;
    m.store32(head, nodeCallBack);
    m.store32(backbone, nodeCallBack);
    std::vector<Taken> taken;
    assert(quiet(m, data, taken) == 2 && m.load32(head) == 0 && m.load32(backbone) == 0);
    assert(taken == std::vector<Taken>({{backbone, nodeCallBack}, {head, nodeCallBack}}));
    // the NPC created while the demo plays sets them again: taken off again, remembered once
    m.store32(head, nodeCallBack);
    assert(quiet(m, data, taken) == 1 && m.load32(head) == 0 && taken.size() == 2);
    assert(quiet(m, data, taken) == 0);
    // the demo's actors gone: back as they were
    restore(m, taken);
    assert(m.load32(head) == nodeCallBack && m.load32(backbone) == nodeCallBack && taken.empty());
    // a word set to something else meanwhile is left as it is
    assert(quiet(m, data, taken) == 2);
    m.store32(head, 0x02000000);
    restore(m, taken);
    assert(m.load32(head) == 0x02000000 && m.load32(backbone) == nodeCallBack);
    // a model without callbacks (a Bokoblin), no data, or a count that is not a model's: nothing changes
    Memory plain;
    plain.store32(data + kJointCount, 40);
    plain.store32(data + kJoints, joints);
    assert(quiet(plain, data, taken) == 0 && taken.empty() && quiet(plain, 0, taken) == 0);
    plain.store32(data + kJointCount, 0x10000);
    plain.store32(joints + kCallback, nodeCallBack);
    assert(quiet(plain, data, taken) == 0 && plain.load32(joints + kCallback) == nodeCallBack);
    std::puts("demo model joints: ok");
    return 0;
}
