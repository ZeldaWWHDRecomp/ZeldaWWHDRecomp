// Sparse context restoration. Blocks never written are zero in every context.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace gx2 {
template <size_t Words, size_t BlockWords = 256>
class RegisterBlocks {
    std::array<bool, (Words + BlockWords - 1) / BlockWords> touched{};
    std::vector<uint32_t> blocks;
public:
    void touch(size_t first, size_t count) {
        if (!count || first >= Words || count > Words - first) return;
        const size_t b0 = first / BlockWords, b1 = (first + count - 1) / BlockWords;
        if (b0 == b1) {
            if (!touched[b0]) { touched[b0] = true; blocks.push_back(uint32_t(b0)); }
            return;
        }
        for (size_t b = b0; b <= b1; ++b)
            if (!touched[b]) { touched[b] = true; blocks.push_back(uint32_t(b)); }
    }
    void include(const uint32_t* regs) {
        for (size_t i = 0; i < Words; ++i) if (regs[i]) touch(i, 1);
    }
    void save(uint32_t* shadow, const uint32_t* regs) const {
        for (size_t b : blocks) {
            size_t first = b * BlockWords, n = std::min(BlockWords, Words - first);
            memcpy(shadow + first, regs + first, n * sizeof(uint32_t));
        }
    }
    // Compare before copying, including zeros from a newly initialized context.
    // The predicate uses the renderer's existing shader relevance rules.
    // copied(first, regs + first, count): after each block it changed (register_forward.h)
    template <class Relevant, class Copied>
    bool restore(uint32_t* regs, const uint32_t* shadow, Relevant relevant, Copied copied) const {
        bool shader = false;
        for (size_t b : blocks) {
            size_t first = b * BlockWords, n = std::min(BlockWords, Words - first);
            if (!memcmp(regs + first, shadow + first, n * sizeof(uint32_t))) continue;
            if (!shader)
                for (size_t i = first; i < first + n; ++i)
                    if (regs[i] != shadow[i] && relevant(uint32_t(i), regs[i], shadow[i])) { shader = true; break; }
            memcpy(regs + first, shadow + first, n * sizeof(uint32_t));
            copied(uint32_t(first), regs + first, uint32_t(n));
        }
        return shader;
    }
    template <class Relevant>
    bool restore(uint32_t* regs, const uint32_t* shadow, Relevant relevant) const {
        return restore(regs, shadow, relevant, [](uint32_t, const uint32_t*, uint32_t) {});
    }
};
} // namespace gx2
