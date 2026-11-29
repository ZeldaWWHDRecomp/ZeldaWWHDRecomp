// cheapib b1 (cheapib_b1.h): the registers a captured call wrote. A replayed call leaves gx2's register file as the
// executed call left it: every register it wrote (ALU constants, context, resource, sampler and program registers),
// with its value after the call. A call that cannot be replayed (executed after replayed ones in the same in-between)
// then inherits the same register state as when every call executes. Only ALU constants were kept before; a GamePad
// call executed after replayed calls drew with registers the replayed calls should have set, and the GamePad picture
// stayed black for the step (issue #720).
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace cheapib::b1 {

class WrittenRegs {
public:
    static constexpr uint32_t kRegs = 0x10000;  // (gx2::kNumRegs)
    // FIRST .. FIRST + N (clipped to the register file)
    void mark(uint32_t first, uint32_t n) {
        if (first >= kRegs) return;
        const uint32_t end = n > kRegs - first ? kRegs : first + n;
        for (uint32_t r = first; r < end;) {
            const uint32_t w = r / 64, upto = std::min(end, (w + 1) * 64);
            const uint32_t lo = r % 64, count = upto - r;
            const uint64_t bits = count == 64 ? ~0ull : ((1ull << count) - 1) << lo;
            if (!bits_[w]) words_.push_back(w);
            bits_[w] |= bits;
            r = upto;
        }
    }
    bool test(uint32_t r) const { return r < kRegs && ((bits_[r / 64] >> (r % 64)) & 1); }
    bool empty() const { return words_.empty(); }
    // only the words set are cleared (a call writes a few hundred registers of 64K)
    void reset() {
        for (uint32_t w : words_) bits_[w] = 0;
        words_.clear();
    }
    // appends the marked registers as runs (register, count, their values in REGS), in register order, each run as
    // long as possible
    void append_runs(const uint32_t* regs, std::vector<uint32_t>& out) {
        std::sort(words_.begin(), words_.end());
        uint32_t r = 0;
        for (uint32_t w : words_) {
            r = std::max(r, w * 64);
            while (r < (w + 1) * 64) {
                if (!test(r)) { r++; continue; }
                uint32_t j = r;
                while (j < kRegs && test(j)) j++;  // (a run may continue into the next words)
                out.push_back(r);
                out.push_back(j - r);
                out.insert(out.end(), regs + r, regs + j);
                r = j;
            }
        }
    }

private:
    std::array<uint64_t, kRegs / 64> bits_{};
    std::vector<uint32_t> words_;
};

}  // namespace cheapib::b1
