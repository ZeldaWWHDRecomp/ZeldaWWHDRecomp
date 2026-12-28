#pragma once
// Frame interpolation (interp_fx.cpp): the material animators drawn at a blended frame since the last
// logic step, which fx_anm_settle evaluates at the step's exact frame before the next step's logic.
//
// The list only holds while no logic step ran in between: the settle runs at the start of a logic pass
// only while interpolation is on, but the game's logic steps go on while it is off (paused by the
// device's heat or frame-rate guard, perf_hint.cpp, or switched off in Settings). Those steps delete
// actors and rooms (fpcDt) and free their animators and resources, so a list carried over to the
// first settle after interpolation comes back points into freed memory (#1112: crashes in the key
// animator 027DF40C at guest 0, 4 and wild addresses, each right after "frame interpolation on").
// Each list is tagged with the logic step it was drawn in; a step that ran without a settle drops it.
#include <cstdint>
#include <vector>

namespace interp {
class AnmBlended {
public:
    static constexpr size_t kMax = 4096;
    // an animator drawn at a blended frame; `step`: the logic steps run so far
    void push(uint32_t anm, uint64_t step) {
        if (step != step_) list_.clear(), step_ = step;
        if (list_.size() < kMax) list_.push_back(anm);
    }
    // the settle before logic step `step` + 1: the animators drawn since step `step`, none when a step
    // ran since they were drawn (the list is emptied either way)
    std::vector<uint32_t> take(uint64_t step) {
        std::vector<uint32_t> out;
        out.swap(list_);
        if (step != step_) out.clear();
        return out;
    }
    void clear() { list_.clear(); }
    bool empty() const { return list_.empty(); }

private:
    std::vector<uint32_t> list_;
    uint64_t step_ = 0;
};
}  // namespace interp
