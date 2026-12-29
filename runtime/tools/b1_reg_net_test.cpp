// cheapib b1's net register writes of a captured call (runtime/src/cheapib/b1_reg_net.h, issue #720): the runs hold
// exactly the registers marked (ALU constants and every other register), with their values, in register order, each
// as long as possible; reset forgets them.
#include "cheapib/b1_reg_net.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using cheapib::b1::WrittenRegs;

// the runs as (register -> value), checking order and maximality
static std::vector<int64_t> decode(const std::vector<uint32_t>& runs) {
    std::vector<int64_t> got(WrittenRegs::kRegs, -1);
    int64_t lastEnd = -2;
    for (size_t i = 0; i < runs.size();) {
        assert(i + 2 <= runs.size());
        const uint32_t first = runs[i], n = runs[i + 1];
        assert(n > 0 && first + n <= WrittenRegs::kRegs && i + 2 + n <= runs.size());
        assert(int64_t(first) > lastEnd);  // in order, and not adjacent to the run before (maximal)
        for (uint32_t k = 0; k < n; k++) got[first + k] = runs[i + 2 + k];
        lastEnd = first + n;
        i += 2 + n;
    }
    return got;
}

int main() {
    std::vector<uint32_t> regs(WrittenRegs::kRegs);
    for (uint32_t r = 0; r < regs.size(); r++) regs[r] = r * 2654435761u;
    auto w = std::make_unique<WrittenRegs>();
    // empty
    std::vector<uint32_t> runs;
    w->append_runs(regs.data(), runs);
    assert(runs.empty() && w->empty());
    // a context register, an ALU constant run across a 64-register word, the last register, a write clipped at the end
    w->mark(0xA10E, 1);
    w->mark(0xC03E, 5);
    w->mark(0xFFFF, 1);
    w->mark(0xFFF0, 100);
    w->mark(0x20000, 4);  // (outside: ignored)
    w->append_runs(regs.data(), runs);
    const std::vector<uint32_t> want = {0xA10E, 1, regs[0xA10E], 0xC03E, 5, regs[0xC03E], regs[0xC03F], regs[0xC040],
                                        regs[0xC041], regs[0xC042], 0xFFF0, 16};
    assert(runs.size() == want.size() + 16);
    for (size_t i = 0; i < want.size(); i++) assert(runs[i] == want[i]);
    for (uint32_t k = 0; k < 16; k++) assert(runs[want.size() + k] == regs[0xFFF0 + k]);
    // overlapping and adjacent marks merge into one run, also over whole words
    w->reset();
    assert(w->empty() && !w->test(0xA10E));
    runs.clear();
    w->mark(0x1000, 64);
    w->mark(0x1040, 64);
    w->mark(0x0FF0, 20);
    w->append_runs(regs.data(), runs);
    assert(runs.size() == 2 + 0x90 && runs[0] == 0x0FF0 && runs[1] == 0x90);
    // random marks against a plain model
    std::mt19937 rng(720);
    for (int round = 0; round < 200; round++) {
        w->reset();
        std::vector<bool> model(WrittenRegs::kRegs);
        const int marks = 1 + rng() % 60;
        for (int m = 0; m < marks; m++) {
            const uint32_t first = rng() % WrittenRegs::kRegs, n = 1 + rng() % (rng() % 4 ? 8 : 300);
            w->mark(first, n);
            for (uint32_t r = first; r < first + n && r < WrittenRegs::kRegs; r++) model[r] = true;
        }
        for (uint32_t r = 0; r < WrittenRegs::kRegs; r++) regs[r] = rng();
        runs.clear();
        w->append_runs(regs.data(), runs);
        const auto got = decode(runs);
        for (uint32_t r = 0; r < WrittenRegs::kRegs; r++) {
            assert(w->test(r) == model[r]);
            assert(got[r] == (model[r] ? int64_t(regs[r]) : -1));
        }
    }
    std::puts("b1_reg_net: ok");
    return 0;
}
